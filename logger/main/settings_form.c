#include <stdlib.h>
#include <string.h>

#include "form.h"
#include "settings.h"

const char *settings_from_form(settings_t *s, const char *body)
{
    settings_t n = *s;
    char port[8], pass[65], mqtt_pass[65];
    if (!form_field(body, "ssid", n.ssid, sizeof n.ssid)) return "Invalid network name (32 characters max)";
    if (!form_field(body, "pass", pass, sizeof pass)) return "Invalid Wi-Fi password";
    if (!form_field(body, "host", n.host, sizeof n.host)) return "Invalid broker address";
    if (!form_field(body, "port", port, sizeof port)) return "Invalid port";
    if (!form_field(body, "user", n.user, sizeof n.user)) return "Invalid user";
    if (!form_field(body, "mqttpass", mqtt_pass, sizeof mqtt_pass)) return "Invalid MQTT password";

    long p = strtol(port, NULL, 10);
    if (p < 1 || p > 65535) return "Invalid port";
    n.port = (uint16_t)p;
    if (strpbrk(n.host, "/:@ ")) return "Broker as name or IP only, without mqtt:// and port";

    // a stored password is only kept for the same network and broker
    if (pass[0]) strcpy(n.pass, pass);
    else if (strcmp(n.ssid, s->ssid)) n.pass[0] = 0;
    if (mqtt_pass[0]) strcpy(n.mqtt_pass, mqtt_pass);
    else if (strcmp(n.host, s->host) || strcmp(n.user, s->user)) n.mqtt_pass[0] = 0;

    size_t len = strlen(n.pass);
    if (len && len < 8) return "Wi-Fi password needs at least 8 characters";
    *s = n;
    return NULL;
}
