#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "settings.h"

void homenet_prepare(const settings_t *c);  // before esp_wifi_start
void homenet_run(void);                     // keeps the connection up, does not return
void homenet_ip(char *ip, size_t size);     // empty if not connected
