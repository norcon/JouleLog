#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "settings.h"

void homenet_prepare(const settings_t *c);                 // before esp_wifi_start
void homenet_run(const settings_t *c, const uint8_t *mac); // connects and publishes, does not return
bool homenet_status(char *ip, size_t size);                // true: MQTT connected
void homenet_offline(void);                                // before going to sleep
