#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "record.h"

// Buffers records between the CAN side and the card. Data is only given up once the card
// has confirmed it, so after a write error it is written again to the next file.

#define WRITER_BYTES   (1820 * sizeof(record_t))  // 32 KiB
#define WRITER_CHUNK   (455 * sizeof(record_t))   // just under 8 KiB
#define WRITER_SYNC_MS 500  // about what is lost if the power is cut

size_t writer_space(void);
void writer_add(const void *data, size_t len);  // at most writer_space() bytes
// writes and syncs what is due; false on a card error. Only call with an open file.
bool writer_run(uint32_t now_ms);
bool writer_flush(void);  // writes and syncs all complete records
void writer_drop(void);   // gives up all complete records
