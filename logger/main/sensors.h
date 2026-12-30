#pragma once
#include <stdbool.h>
#include "record.h"

typedef void (*record_sink_t)(uint8_t kind, const void *data, uint8_t len);

// powers GPS and passes GPS and sensor values to sink
void sensors_start(record_sink_t sink);
void sensors_gnss_off(void);

typedef struct {
    int satellites, fix;      // fix: quality from GGA, 0 = no position
    bool valid;               // position, speed and time are current
    double lat, lon;
    float kmh;
    uint32_t unix_s;          // UTC
    bool accel_ok;
    float g[3];
} sensor_values_t;

void sensors_get(sensor_values_t *values);
