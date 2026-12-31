#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char ssid[33], pass[65];
} settings_t;

void settings_init(void);
void settings_load(settings_t *s);
bool settings_save(const settings_t *s);
// reads a stored block; older versions stored more fields after the ones used now
void settings_unpack(settings_t *s, const void *stored, size_t size);
// applies the form fields; returns NULL or an error message
const char *settings_from_form(settings_t *s, const char *body);
