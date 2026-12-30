#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "tesla.h"

// Home Assistant discovery for sensor i; i < HA_SENSORS
#define HA_SENSORS T_COUNT
void ha_config(char *topic, size_t topic_size, char *json, size_t size, int i, const char *id);
// state with the known values; missing ones are left out
void ha_state(char *json, size_t size, const bool *known, const float *values);
