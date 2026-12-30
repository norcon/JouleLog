#pragma once
#include <stdbool.h>
#include <stddef.h>

// field from application/x-www-form-urlencoded; false if missing, too long or invalid
bool form_field(const char *body, const char *name, char *out, size_t size);
void json_escape(char *out, size_t size, const char *in);
