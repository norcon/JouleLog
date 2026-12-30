#pragma once
#include <stdint.h>

// same order as the list in page.html
enum {
    T_SOC, T_PACK_V, T_PACK_A, T_PACK_KW, T_SPEED, T_GEAR, T_PEDAL, T_REAR_KW, T_FRONT_KW,
    T_TEMP_MAX, T_TEMP_MIN, T_CELL_MAX, T_CELL_MIN, T_FULL_KWH, T_REMAIN_KWH, T_LV_VOLT,
    T_ODO_KM, T_AMBIENT, T_COOLANT, T_PACK_TEMP_MIN, T_PACK_TEMP_MAX, T_DCDC_V, T_DCDC_A, T_LV_AMP,
    T_KWH_OUT, T_KWH_IN, T_MAX_REGEN, T_MAX_DISCHARGE, T_RANGE_KM, T_WH_KM, T_COUNT
};

// now_ms: any monotonic time, only used to expire old values
void tesla_frame(uint32_t id, const uint8_t *data, uint8_t len, uint32_t now_ms);
// returns 0 if the value is missing or older than 5 s
int tesla_get(int index, uint32_t now_ms, float *value);
