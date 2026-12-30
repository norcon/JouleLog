#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char ssid[33], pass[65];
    char host[65], user[65], mqtt_pass[65];
    uint16_t port;
} settings_t;

void settings_init(void);
void settings_load(settings_t *s);
bool settings_save(const settings_t *s);
// applies the form fields; returns NULL or an error message
const char *settings_from_form(settings_t *s, const char *body);
