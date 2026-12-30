#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LOG_DIR "/sd/joulelog"

bool logfile_open(void);            // power the card, start a new file
bool logfile_write(const void *data, size_t len);
bool logfile_sync(void);
// erases the whole card; may take a while. The card is powered off afterwards.
bool logfile_format(void);
void logfile_close(void);           // close the file, power off the card
const char *logfile_path(void);
uint64_t logfile_bytes(void);       // size of the current file
