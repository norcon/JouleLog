#include <assert.h>
#include <stdio.h>

#include "tesla.h"
#include "timeutil.h"
#include "trips.h"
#include "version.h"

int main(void)
{
    assert(age_ms(1000, 400) == 600);
    assert(age_ms(1000, 1001) == 0);          // frame arrived after the clock was read
    assert(age_ms(5, 0xFFFFFFF0u) == 21);     // counter wrap
    const unsigned char d[8] = { 0, 0x90 };
    float v;
    tesla_frame(0x292, d, 8, 2001);
    assert(tesla_get(T_SOC, 2000, &v));       // newer than "now" is not stale
    assert(tesla_get(T_SOC, 7001, &v));
    assert(!tesla_get(T_SOC, 7002, &v));
    // full pack 60.0 kWh (0x352 page 0), new 75.0 kWh (0x392 page 1), car reports 82.5 % (0x492)
    const unsigned char full[8] = { 0, 0, 0xB8, 0x0B };
    const unsigned char when_new[8] = { 1, 0, 0, 0, 0, 0xEE, 0x02 };
    const unsigned char soh[8] = { 0x39, 0x03 };
    tesla_frame(0x352, full, 8, 10000);
    tesla_frame(0x392, when_new, 8, 10000);
    tesla_frame(0x492, soh, 8, 10000);
    assert(tesla_get(T_FULL_KWH, 40000, &v) && v > 59.9f && v < 60.1f);
    assert(tesla_get(T_NEW_KWH, 40000, &v) && v > 74.9f && v < 75.1f);
    assert(tesla_get(T_SOH, 40000, &v) && v > 82.4f && v < 82.6f);
    assert(tesla_get(T_SOH_CALC, 40000, &v) && v > 79.9f && v < 80.1f);
    assert(!tesla_get(T_SOH_CALC, 200000, &v));
    // a trip: 10 km, 2.0 kWh out, 0.5 kWh back
    unsigned char odo[8] = { 0 }, energy[8] = { 0 }, gear_d[8] = { 0, 0, 4 << 5 }, gear_p[8] = { 0, 0, 1 << 5 };
    #define PUT32(p, x) do { unsigned u = (x); for (int k = 0; k < 4; k++) (p)[k] = u >> (8 * k); } while (0)
    uint32_t t = 500000;
    PUT32(odo, 1000000); PUT32(energy, 50000); PUT32(energy + 4, 40000);
    tesla_frame(0x3B6, odo, 8, t); tesla_frame(0x3D2, energy, 8, t); tesla_frame(0x118, gear_d, 8, t);
    assert(!trips_update(t, 1000));
    t += 600000;
    PUT32(odo, 1010000); PUT32(energy, 52000); PUT32(energy + 4, 40500);
    tesla_frame(0x3B6, odo, 8, t); tesla_frame(0x3D2, energy, 8, t); tesla_frame(0x118, gear_d, 8, t);
    assert(!trips_update(t, 1600));
    tesla_frame(0x118, gear_p, 8, t + 1000);
    assert(!trips_update(t + 1000, 1601));
    assert(trips_update(t + 130000, 1730));
    trip_t r[TRIPS_KEPT];
    assert(trips_list(r, TRIPS_KEPT) == 1 && r[0].kind == TRIP_DRIVE && r[0].start == 1000 && r[0].seconds == 600);
    assert(r[0].km > 9.99f && r[0].km < 10.01f && r[0].kwh_out > 1.99f && r[0].kwh_in < 0.51f);
    assert(tesla_get(T_TRIP_PER100, t + 9000000, &v) && v > 14.9f && v < 15.1f);

    // an AC charge of 3 kWh, closed because the device goes to sleep
    unsigned char hv[8] = { 0, 0, 0, 0, 0, 0, 0, 4 << 5 }, type[8] = { 0, 0, 0, 0, 0, 2 };
    t += 1000000;
    tesla_frame(0x212, hv, 8, t); tesla_frame(0x13D, type, 8, t);
    assert(!trips_update(t, 0));
    PUT32(energy + 4, 43500);
    tesla_frame(0x3D2, energy, 8, t + 1000); tesla_frame(0x212, hv, 8, t + 1000);
    assert(!trips_update(t + 1000, 0));
    assert(trips_finish(t + 2000));
    assert(trips_list(r, TRIPS_KEPT) == 2 && r[0].kind == TRIP_CHARGE_AC && r[0].start == 0);
    assert(r[0].kwh_in > 2.99f && r[0].kwh_in < 3.01f && r[1].kind == TRIP_DRIVE);
    // the power is cut after parking: the open session was due for storing and can be recovered
    unsigned char go[8] = { 0, 0, 4 << 5 }, park[8] = { 0, 0, 1 << 5 };
    t += 1000000;
    PUT32(odo, 1020000);
    tesla_frame(0x3B6, odo, 8, t); tesla_frame(0x118, go, 8, t);
    assert(!trips_update(t, 0));
    trips_checkpoint(t);
    PUT32(odo, 1025000);
    tesla_frame(0x3B6, odo, 8, t + 5000); tesla_frame(0x118, go, 8, t + 5000);
    assert(!trips_update(t + 5000, 0) && !trips_checkpoint(t + 5000));
    tesla_frame(0x118, park, 8, t + 11000);
    assert(!trips_update(t + 11000, 0) && trips_checkpoint(t + 11000));
    assert(!trips_checkpoint(t + 12000));
    trip_t open[2];
    assert(trips_open(open) == 1 && open[0].km > 4.99f && open[0].km < 5.01f);
    assert(trips_finish(t + 13000) && trips_open(open) == 0);
    trips_recover(r, 1);
    trip_t all[TRIPS_KEPT];
    assert(trips_list(all, TRIPS_KEPT) == 4 && all[0].kind == r[0].kind);
    // restored records bring back the values of the last trip and charge
    trips_restore(r, 2);
    assert(tesla_get(T_LASTCHG_KWH, 0, &v) && v > 2.99f);
    assert(tesla_get(T_TRIP_KM, 0, &v) && v > 9.99f);
    // a 7 byte motor power frame seen in a car must not be read as -255.5 kW
    const unsigned char rear7[7] = { 0x01, 0x1E, 0, 0, 0x4F, 0x01, 0 };
    tesla_frame(0x266, rear7, 7, 10000);
    assert(tesla_get(T_REAR_KW, 10000, &v) && v > 0.2f && v < 0.3f);
    // frames recorded while accelerating and while recuperating
    const unsigned char pull[7] = { 0xAE, 0xAE, 0x9F, 0x00, 0x11, 0x05, 0x03 };
    const unsigned char regen[7] = { 0x1A, 0x37, 0x1D, 0x06, 0x4F, 0x93, 0x0F };
    tesla_frame(0x266, pull, 7, 10000);
    assert(tesla_get(T_REAR_KW, 10000, &v) && v > 193.0f && v < 193.5f);
    tesla_frame(0x266, regen, 7, 10000);
    assert(tesla_get(T_REAR_KW, 10000, &v) && v > -27.5f && v < -27.0f);
    // front motor, same 7 byte layout; nothing from the rear may end up there
    assert(!tesla_get(T_FRONT_KW, 10000, &v));
    tesla_frame(0x2E5, pull, 7, 10000);
    assert(tesla_get(T_FRONT_KW, 10000, &v) && v > 193.0f && v < 193.5f);
    assert(version_newer("0.13.1", "0.13.0"));
    assert(version_newer("0.100.0", "0.99.9"));
    assert(!version_newer("0.13.0", "0.13.0"));
    assert(!version_newer("0.12.9", "0.13.0"));
    assert(!version_newer("junk", "0.13.0"));
    // charged while the device had no power: same odometer, more energy put in
    trip_mark_t mark = { .unix_s = 5000, .odo = 2000, .kwh_in = 100, .soc = 40 }, now;
    unsigned char soc[8] = { 0 };
    PUT32(soc, 800 << 10);
    PUT32(odo, 2000000); PUT32(energy, 60000); PUT32(energy + 4, 125000);
    t += 10000000;
    trips_set_mark(&mark);
    tesla_frame(0x3B6, odo, 8, t); tesla_frame(0x3D2, energy, 8, t); tesla_frame(0x292, soc, 8, t);
    assert(trips_update(t, 0));
    assert(trips_list(all, TRIPS_KEPT) == 3 && all[0].kind == TRIP_CHARGE && all[0].start == 5000);
    assert(all[0].seconds == 0 && all[0].kwh_in > 24.9f && all[0].kwh_in < 25.1f && all[0].soc_end > 79.9f);
    assert(trips_mark(&now) && now.kwh_in > 124.9f && !trips_update(t + 1000, 0));
    // the car has been driven in between: no record
    mark.odo = 1990; mark.kwh_in = 100;
    trips_set_mark(&mark);
    assert(!trips_mark(&now));  // not before the comparison
    assert(!trips_update(t + 2000, 0) && trips_list(all, TRIPS_KEPT) == 3);
    puts("time and version check ok");
    return 0;
}
