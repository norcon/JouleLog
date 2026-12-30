#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "form.h"
#include "ha.h"
#include "settings.h"

int main(void)
{
    char out[16];
    assert(form_field("a=1&ssid=My+Net%21", "ssid", out, sizeof out) && !strcmp(out, "My Net!"));
    assert(!form_field("xssid=1", "ssid", out, sizeof out));
    assert(!form_field("ssid=%4", "ssid", out, sizeof out));
    assert(!form_field("ssid=%00", "ssid", out, sizeof out));
    assert(!form_field("ssid=0123456789012345", "ssid", out, sizeof out));

    settings_t s = { .port = 1883 };
    assert(!settings_from_form(&s, "ssid=home&pass=secret123&host=10.0.0.2&port=1883&user=u&mqttpass=pw"));
    // an empty password keeps the stored one
    assert(!settings_from_form(&s, "ssid=home&pass=&host=10.0.0.2&port=1883&user=u&mqttpass="));
    assert(!strcmp(s.pass, "secret123") && !strcmp(s.mqtt_pass, "pw"));
    // different broker: the old password is not sent there
    assert(!settings_from_form(&s, "ssid=home&pass=&host=10.0.0.3&port=1883&user=u&mqttpass="));
    assert(!s.mqtt_pass[0]);
    assert(settings_from_form(&s, "ssid=home&pass=short&host=&port=1883&user=&mqttpass="));
    assert(settings_from_form(&s, "ssid=home&pass=&host=mqtt://x&port=1883&user=&mqttpass="));
    assert(settings_from_form(&s, "ssid=home&pass=&host=x&port=0&user=&mqttpass="));
    assert(!strcmp(s.host, "10.0.0.3"));

    char topic[96], json[2048];
    for (int i = 0; i < HA_SENSORS; i++) {
        ha_config(topic, sizeof topic, json, 768, i, "joulelog_abcdef");
        printf("%s\n%s\n", topic, json);
    }
    bool known[T_COUNT];
    float values[T_COUNT];
    for (int i = 0; i < T_COUNT; i++) { known[i] = true; values[i] = -1234567.0f; }
    values[T_GEAR] = 4;
    ha_state(json, sizeof json, known, values);
    printf("state\n%s\n", json);
    return 0;
}
