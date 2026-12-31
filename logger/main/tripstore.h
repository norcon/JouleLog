#pragma once
#include <stdbool.h>

#include "trips.h"

// keeps the records in flash and hands copies to the web server
void tripstore_load(void);
void tripstore_save(void);
// stores only the running sessions
void tripstore_checkpoint(void);
int tripstore_list(trip_t *out, int max);
