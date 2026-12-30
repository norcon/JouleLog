#pragma once
#include <stdbool.h>
#include <stddef.h>

// password of the device's own Wi-Fi, kept across updates
void password_load(char *out, size_t size);
bool password_valid(const char *password);
bool password_save(const char *password);
