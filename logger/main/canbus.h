#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "driver/twai.h"

typedef void (*can_sink_t)(const twai_message_t *msg);

void canbus_start(can_sink_t sink);  // recovers from errors on its own
void canbus_stop(void);              // returns once nothing uses the driver anymore
uint32_t canbus_restarts(void);
uint32_t canbus_bus_errors(void);
uint32_t canbus_lost(void);
