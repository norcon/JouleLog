#pragma once
#include <stdint.h>

// file format: 8 byte header "JOULOG1\n", then fixed size records (little endian)
#define LOG_MAGIC "JOULOG1\n"

enum {
    REC_CAN = 0,     // id: bit 31 = extended, bit 30 = RTR
    REC_TIME = 1,    // uint32 unix time, uint16 milliseconds
    REC_POS = 2,     // int32 latitude, int32 longitude (degrees * 1e7)
    REC_MOTION = 3,  // uint16 km/h * 100, uint8 satellites, uint8 fix
    REC_ACCEL = 4,   // int16 x, y, z (0.061 mg per step)
    REC_LOST = 5,    // uint32 lost in the CAN driver, uint32 lost in the buffer
};

typedef struct __attribute__((packed)) {
    uint32_t t;      // 100 us since boot
    uint32_t id;
    uint8_t kind;
    uint8_t len;
    uint8_t data[8];
} record_t;

_Static_assert(sizeof(record_t) == 18, "record size");
