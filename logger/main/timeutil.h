#pragma once
#include <stdint.h>

// Age of a time stamp in ms. Another task may set "then" after "now" was read;
// that yields 0 instead of a huge number caused by wrap-around.
static inline uint32_t age_ms(uint32_t now, uint32_t then)
{
    int32_t d = (int32_t)(now - then);
    return d > 0 ? (uint32_t)d : 0;
}
