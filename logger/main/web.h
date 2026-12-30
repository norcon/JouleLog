#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "sensors.h"

// called by the CAN task for every frame
void stats_frame(uint32_t id, bool extended, const uint8_t *data, uint8_t len);

typedef struct {
    uint32_t frames, bus_errors, lost;
    uint32_t bits;               // estimated bus bits, for the load
    int idle_s, sleep_in_s;      // sleep_in_s < 0: stays awake (computer connected)
    bool card;
    char file[24];
    uint64_t file_bytes, free_bytes, total_bytes;
    uint32_t heap_free, heap_total, app_bytes, app_space, flash_bytes;
    float cpu_percent;
    uint32_t uptime_s;
    const char *wake, *version;
    float chip_c;
    sensor_values_t sensors;
    uint32_t crashes, sd_errors, can_restarts, min_heap;
    int reset_reason;
    bool paused, safe_mode;
} web_state_t;

void web_start(void);
void web_stop(void);
bool web_restart_requested(void);  // after changed settings
bool web_format_requested(void);    // true until web_format_done() is called
void web_format_done(bool ok);
void web_update(const web_state_t *state);
void web_snapshot(web_state_t *state);
