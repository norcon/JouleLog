#include <string.h>

#include "tesla.h"
#include "timeutil.h"
#include "trips.h"

#define DRIVE_END_MS  120000  // parked, or no data from the car, for this long
#define CHARGE_END_MS  60000
#define MIN_KM   0.1f
#define MIN_KWH  0.1f
#define CHECKPOINT_MS  10000
#define MIN_AWAY_KWH  0.5f  // charged while the device had no power

// the last known value of everything a record is made of; below 0: never seen
typedef struct { float odo, out, in, soc; } reading_t;

typedef struct {
    bool active;
    uint32_t started_ms, seen_ms;  // seen: last time the condition was true
    uint32_t start_unix;
    reading_t from, to;
    uint8_t kind;
} session_t;

static reading_t last = { -1, -1, -1, -1 };
static session_t drive, charge;
static trip_t records[TRIPS_KEPT];
static int count;
static bool running, stopped;  // driving or charging right now, and just no longer
static uint32_t checkpoint_ms;
static trip_mark_t before, saved;  // before: from the last run, not yet compared
static bool compare, have_saved;
static uint32_t seen_unix;

static void read_value(int index, uint32_t now_ms, float *into)
{
    float v;
    if (tesla_get(index, now_ms, &v)) *into = v;
}

// a counter may first show up after the start
static void fill(float *from, float to) { if (*from < 0) *from = to; }

static float delta(float from, float to) { return from >= 0 && to > from ? to - from : 0; }

static void begin(session_t *s, uint32_t now_ms, uint32_t unix_s, uint8_t kind)
{
    memset(s, 0, sizeof *s);
    s->active = true;
    s->started_ms = s->seen_ms = now_ms;
    s->start_unix = unix_s;
    s->from = s->to = last;
    s->kind = kind;
}

static void follow(session_t *s, uint32_t unix_s, uint32_t now_ms)
{
    fill(&s->from.odo, last.odo);
    fill(&s->from.out, last.out);
    fill(&s->from.in, last.in);
    fill(&s->from.soc, last.soc);
    s->to = last;
    // GPS may find the time only during the trip
    if (!s->start_unix && unix_s) s->start_unix = unix_s - age_ms(now_ms, s->started_ms) / 1000;
}

// the figures of one record as values for the web page
static void show(const trip_t *t)
{
    if (t->kind == TRIP_DRIVE) {
        float net = t->kwh_out - t->kwh_in;
        tesla_set(T_TRIP_KM, t->km);
        tesla_set(T_TRIP_KWH, net);
        // too short a distance gives meaningless consumption figures
        if (t->km >= 1) tesla_set(T_TRIP_PER100, net / t->km * 100);
    } else {
        tesla_set(T_LASTCHG_KWH, t->kwh_in);
    }
}

// false if too little happened to be worth keeping
static bool make(const session_t *s, trip_t *t)
{
    *t = (trip_t){ .start = s->start_unix, .seconds = age_ms(s->seen_ms, s->started_ms) / 1000,
                   .km = delta(s->from.odo, s->to.odo), .kwh_out = delta(s->from.out, s->to.out),
                   .kwh_in = delta(s->from.in, s->to.in), .soc_start = s->from.soc,
                   .soc_end = s->to.soc, .kind = s->kind };
    return s->kind == TRIP_DRIVE ? t->km >= MIN_KM : t->kwh_in >= MIN_KWH;
}

static void add(const trip_t *t)
{
    memmove(records + 1, records, (TRIPS_KEPT - 1) * sizeof *records);
    records[0] = *t;
    if (count < TRIPS_KEPT) count++;
    show(t);
}

static bool end(session_t *s)
{
    s->active = false;
    trip_t t;
    if (!make(s, &t)) return false;
    add(&t);
    return true;
}

void trips_set_mark(const trip_mark_t *mark)
{
    before = saved = *mark;
    compare = have_saved = true;
    seen_unix = mark->unix_s;
}

static bool known(void) { return last.odo >= 0 && last.in >= 0 && last.soc >= 0; }

bool trips_mark(trip_mark_t *out)
{
    // the old mark must survive until it has been compared
    if (compare || !known()) return false;
    *out = saved = (trip_mark_t){ .unix_s = seen_unix, .odo = last.odo, .kwh_in = last.in, .soc = last.soc };
    have_saved = true;
    return true;
}

static bool mark_changed(void)
{
    if (compare || !known()) return false;
    return !have_saved || last.odo - saved.odo >= MIN_KM || last.in - saved.kwh_in >= MIN_KWH
           || last.soc - saved.soc >= 1 || saved.soc - last.soc >= 1;
}

// The car cuts the power of the diagnostic connector when it is locked, also while charging.
static bool charged_meanwhile(void)
{
    if (!compare || !known()) return false;
    compare = false;
    float moved = last.odo - before.odo, added = last.in - before.kwh_in;
    // after driving, the energy may as well come from recuperation
    if (moved >= MIN_KM || moved <= -MIN_KM || added < MIN_AWAY_KWH) return false;
    // start: when the car was last seen before; no duration
    add(&(trip_t){ .start = before.unix_s, .kwh_in = added, .soc_start = before.soc,
                   .soc_end = last.soc, .kind = TRIP_CHARGE });
    return true;
}

int trips_open(trip_t *out)
{
    int n = 0;
    if (drive.active && make(&drive, &out[n])) n++;
    if (charge.active && make(&charge, &out[n])) n++;
    return n;
}

void trips_recover(const trip_t *open, int n)
{
    for (int i = 0; i < n; i++) add(&open[i]);
}

bool trips_checkpoint(uint32_t now_ms)
{
    bool due = stopped || ((drive.active || charge.active || mark_changed())
                           && age_ms(now_ms, checkpoint_ms) >= CHECKPOINT_MS);
    if (due) {
        checkpoint_ms = now_ms;
        stopped = false;
    }
    return due;
}

bool trips_update(uint32_t now_ms, uint32_t unix_s)
{
    read_value(T_ODO_KM, now_ms, &last.odo);
    read_value(T_KWH_OUT, now_ms, &last.out);
    read_value(T_KWH_IN, now_ms, &last.in);
    read_value(T_SOC, now_ms, &last.soc);

    float gear, hv, type;
    bool moving = tesla_get(T_GEAR, now_ms, &gear) && (gear == 2 || gear == 4);  // R or D
    bool charging = tesla_get(T_HV_STATE, now_ms, &hv) && (hv == 4 || hv == 5);
    if (unix_s) seen_unix = unix_s;
    bool done = charged_meanwhile();

    if (running && !moving && !charging) stopped = true;
    running = moving || charging;

    if (moving) {
        if (!drive.active) begin(&drive, now_ms, unix_s, TRIP_DRIVE);
        drive.seen_ms = now_ms;
    }
    if (charging) {
        if (!charge.active) begin(&charge, now_ms, unix_s, TRIP_CHARGE);
        charge.seen_ms = now_ms;
        if (hv == 5) charge.kind = TRIP_CHARGE_DC;
        else if (tesla_get(T_CHG_TYPE, now_ms, &type) && type == 2) charge.kind = TRIP_CHARGE_AC;
    }
    if (drive.active) {
        follow(&drive, unix_s, now_ms);
        if (age_ms(now_ms, drive.seen_ms) > DRIVE_END_MS) done |= end(&drive);
    }
    if (charge.active) {
        follow(&charge, unix_s, now_ms);
        if (age_ms(now_ms, charge.seen_ms) > CHARGE_END_MS) done |= end(&charge);
    }
    return done;
}

bool trips_finish(uint32_t now_ms)
{
    (void)now_ms;
    bool done = false;
    if (drive.active) done |= end(&drive);
    if (charge.active) done |= end(&charge);
    return done;
}

int trips_list(trip_t *out, int max)
{
    int n = count < max ? count : max;
    memcpy(out, records, n * sizeof *out);
    return n;
}

void trips_restore(const trip_t *stored, int n)
{
    count = n < TRIPS_KEPT ? n : TRIPS_KEPT;
    memcpy(records, stored, count * sizeof *records);
    // oldest first, so the newest trip and charge win
    for (int i = count - 1; i >= 0; i--) show(&records[i]);
}
