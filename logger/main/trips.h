#pragma once
#include <stdbool.h>
#include <stdint.h>

// trips and charging sessions, from the energy counters and odometer of the car

#define TRIPS_KEPT 20

enum { TRIP_DRIVE = 1, TRIP_CHARGE_AC = 2, TRIP_CHARGE_DC = 3, TRIP_CHARGE = 4 };

typedef struct {
    uint32_t start;        // unix time, 0 if unknown
    uint32_t seconds;
    float km;
    float kwh_out, kwh_in; // taken from and put into the battery
    float soc_start, soc_end;  // below 0: unknown
    uint8_t kind;
} trip_t;

// what the car showed when it was last seen, kept across power cuts
typedef struct {
    uint32_t unix_s;          // 0 if unknown
    float odo, kwh_in, soc;
} trip_mark_t;

// the mark stored before; energy added since then at the same place becomes a charging record
void trips_set_mark(const trip_mark_t *mark);
// false if there is nothing to store (yet)
bool trips_mark(trip_mark_t *out);
// call about once a second; true if a record has just been completed
bool trips_update(uint32_t now_ms, uint32_t unix_s);
// close whatever is running, before sleeping or restarting; true as above
bool trips_finish(uint32_t now_ms);
// The car may cut the power at any time, so running sessions are stored as well.
// True if they should be stored now: regularly, and as soon as driving or charging stops.
bool trips_checkpoint(uint32_t now_ms);
// the running sessions as records, at most 2
int trips_open(trip_t *out);
// adds sessions that were still open when the power was cut
void trips_recover(const trip_t *open, int count);
// newest first; returns the number of records
int trips_list(trip_t *out, int max);
void trips_restore(const trip_t *records, int count);  // newest first
