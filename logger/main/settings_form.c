#include <string.h>

#include "form.h"
#include "settings.h"

void settings_unpack(settings_t *s, const void *stored, size_t size)
{
    if (size < sizeof *s) return;
    memcpy(s, stored, sizeof *s);
    s->ssid[sizeof s->ssid - 1] = 0;
    s->pass[sizeof s->pass - 1] = 0;
}

const char *settings_from_form(settings_t *s, const char *body)
{
    settings_t n = *s;
    char pass[65];
    if (!form_field(body, "ssid", n.ssid, sizeof n.ssid)) return "Invalid network name (32 characters max)";
    if (!form_field(body, "pass", pass, sizeof pass)) return "Invalid Wi-Fi password";

    // a stored password is only kept for the same network
    if (pass[0]) strcpy(n.pass, pass);
    else if (strcmp(n.ssid, s->ssid)) n.pass[0] = 0;

    size_t len = strlen(n.pass);
    if (len && len < 8) return "Wi-Fi password needs at least 8 characters";
    *s = n;
    return NULL;
}
