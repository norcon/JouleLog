/*
 * Signal definitions for car software 2026.26.6.5 from
 * https://github.com/talas9/tesla-can-signal-db, MIT License, Copyright (c) 2026 Mohammed Talas
 * Parts of the layout match model3dbc, https://github.com/joshwardell/model3dbc,
 * MIT License, Copyright (c) 2019 Josh Wardell. License texts: ../../THIRD_PARTY.md
 */
#include <stdbool.h>
#include <string.h>

#include "tesla.h"
#include "timeutil.h"

typedef struct {
    uint16_t id;
    uint8_t out, start, bits;
    bool is_signed;
    uint8_t mux_bits;          // 0: not multiplexed, otherwise selector width from bit 0
    uint8_t mux;
    float scale, offset;
    float min, max;            // values outside are treated as invalid
} signal_t;

static const signal_t signals[] = {
    { 0x292, T_SOC,           10, 10, false, 0, 0, 0.1f,           0,     0,     102 },
    { 0x132, T_PACK_V,         0, 16, false, 0, 0, 0.01f,          0,   100,     500 },
    { 0x132, T_PACK_A,        16, 16, true,  0, 0, 0.1f,           0, -2000,    2000 },
    { 0x257, T_SPEED,         12, 12, false, 0, 0, 0.08f,        -40,   -40,     285 },
    { 0x118, T_GEAR,          21,  3, false, 0, 0, 1,              0,     1,       4 },
    { 0x118, T_PEDAL,         32,  8, false, 0, 0, 0.4f,           0,     0,     100 },
    { 0x266, T_REAR_KW,        0, 11, true,  0, 0, 0.5f,           0,  -500,     500 },
    { 0x2E5, T_FRONT_KW,       0, 11, true,  0, 0, 0.5f,           0,  -500,     500 },
    { 0x332, T_TEMP_MAX,      16,  8, false, 2, 0, 0.5f,         -40,   -39,      87 },
    { 0x332, T_TEMP_MIN,      24,  8, false, 2, 0, 0.5f,         -40,   -39,      87 },
    { 0x332, T_CELL_MAX,       2, 12, false, 2, 1, 0.002f,         0,     1,       5 },
    { 0x332, T_CELL_MIN,      16, 12, false, 2, 1, 0.002f,         0,     1,       5 },
    { 0x352, T_FULL_KWH,      16, 16, false, 2, 0, 0.02f,          0,    10,     120 },
    { 0x352, T_REMAIN_KWH,    32, 16, false, 2, 0, 0.02f,          0,     0,     120 },
    { 0x261, T_LV_VOLT,        3, 14, false, 3, 3, 0.005443676f,   0,     5,      18 },
    { 0x261, T_LV_AMP,        16, 16, true,  3, 1, 0.005f,         0,  -160,     160 },
    { 0x3B6, T_ODO_KM,         0, 32, false, 0, 0, 0.001f,         0,     1, 2000000 },
    { 0x321, T_AMBIENT,       24,  8, false, 0, 0, 0.5f,         -40,   -39,      80 },
    { 0x321, T_COOLANT,        0, 10, false, 0, 0, 0.125f,       -40,   -39,      80 },
    { 0x312, T_PACK_TEMP_MIN, 32, 10, false, 2, 0, 0.2f,         -40,   -39,      90 },
    { 0x312, T_PACK_TEMP_MAX, 43, 11, false, 2, 0, 0.1f,         -40,   -39,      90 },
    { 0x2B4, T_DCDC_V,         0, 13, false, 0, 0, 0.01f,          0,     5,      18 },
    { 0x2B4, T_DCDC_A,        32, 13, true,  0, 0, 0.1f,           0,  -400,     400 },
    { 0x3D2, T_KWH_OUT,        0, 32, false, 0, 0, 0.001f,         0,     1, 1000000 },
    { 0x3D2, T_KWH_IN,        32, 32, false, 0, 0, 0.001f,         0,     1, 1000000 },
    { 0x252, T_MAX_REGEN,      0, 16, false, 0, 0, 0.01f,          0,     0,     400 },
    { 0x252, T_MAX_DISCHARGE, 16, 16, false, 0, 0, 0.013f,         0,     0,     800 },
    { 0x33A, T_RANGE_KM,       0, 10, false, 0, 0, 1.609344f,      0,     0,     960 },
    { 0x33A, T_WH_KM,         10, 10, false, 0, 0, 0.621371f,      0,    10,     600 },
};

static struct {
    float value;
    uint32_t at;
    bool set;
} values[T_COUNT];

static void store(int i, float v, uint32_t now_ms)
{
    values[i].value = v;
    values[i].at = now_ms;
    values[i].set = true;
}

void tesla_frame(uint32_t id, const uint8_t *data, uint8_t len, uint32_t now_ms)
{
    uint64_t word = 0;
    if (len > 8) len = 8;
    for (int i = 0; i < len; i++) word |= (uint64_t)data[i] << (8 * i);

    for (size_t k = 0; k < sizeof signals / sizeof *signals; k++) {
        const signal_t *s = &signals[k];
        if (s->id != id || s->start + s->bits > 8 * len) continue;
        if (s->mux_bits && (word & ((1u << s->mux_bits) - 1)) != s->mux) continue;
        uint64_t raw = (word >> s->start) & ((1ULL << s->bits) - 1);
        int64_t num = (int64_t)raw;
        if (s->is_signed && (raw >> (s->bits - 1))) num -= 1LL << s->bits;
        float v = (float)num * s->scale + s->offset;
        if (v < s->min || v > s->max) {
            values[s->out].set = false;
            continue;
        }
        store(s->out, v, now_ms);
        if (s->id == 0x132 && s->out == T_PACK_A && values[T_PACK_V].set)
            store(T_PACK_KW, values[T_PACK_V].value * v / 1000, now_ms);
    }
}

int tesla_get(int index, uint32_t now_ms, float *value)
{
    if (!values[index].set || age_ms(now_ms, values[index].at) > 5000) return 0;
    *value = values[index].value;
    return 1;
}
