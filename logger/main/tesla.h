#pragma once
#include <stdint.h>

// same order as the list in page.html
enum {
    T_SOC, T_PACK_V, T_PACK_A, T_PACK_KW, T_SPEED, T_GEAR, T_PEDAL, T_REAR_KW, T_FRONT_KW,
    T_TEMP_MAX, T_TEMP_MIN, T_CELL_MAX, T_CELL_MIN, T_FULL_KWH, T_REMAIN_KWH, T_LV_VOLT,
    T_ODO_KM, T_AMBIENT, T_COOLANT, T_PACK_TEMP_MIN, T_PACK_TEMP_MAX, T_DCDC_V, T_DCDC_A, T_LV_AMP,
    T_KWH_OUT, T_KWH_IN, T_MAX_REGEN, T_MAX_DISCHARGE, T_RANGE_KM, T_WH_KM,
    T_NEW_KWH, T_SOH, T_SOH_CALC,
    T_CELL_DIFF, T_AC_KWH, T_DC_KWH, T_REGEN_KWH, T_DRIVE_KWH, T_CHG_MIN, T_ISO_KOHM, T_CHG_TYPE,
    T_AC_STATE, T_AC_KW, T_CHG_CAP_KW, T_STATOR_1, T_STATOR_2, T_BRAKE, T_HV_STATE,
    T_TRIP_KM, T_TRIP_KWH, T_TRIP_PER100, T_LASTCHG_KWH, T_COUNT
};

// now_ms: any monotonic time, only used to expire old values
void tesla_frame(uint32_t id, const uint8_t *data, uint8_t len, uint32_t now_ms);
// returns 0 if the value is missing or outdated (5 s, longer for slowly sent battery data)
// for values the device computes itself; they do not expire
void tesla_set(int index, float value);
int tesla_get(int index, uint32_t now_ms, float *value);
