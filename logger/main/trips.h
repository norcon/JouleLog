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

// call about once a second; true if a record has just been completed
bool trips_update(uint32_t now_ms, uint32_t unix_s);
// close whatever is running, before sleeping or restarting; true as above
bool trips_finish(uint32_t now_ms);
// newest first; returns the number of records
int trips_list(trip_t *out, int max);
void trips_restore(const trip_t *records, int count);  // newest first
