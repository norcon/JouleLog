#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "esp_system.h"

// counts crashes; after several in a row only the essentials start
void health_boot(void);
void health_stable(void);            // ran without errors for a while
bool health_safe_mode(void);
uint32_t health_crashes(void);
esp_reset_reason_t health_reset_reason(void);
