#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "form.h"
#include "settings.h"

int main(void)
{
    char out[16];
    assert(form_field("a=1&ssid=My+Net%21", "ssid", out, sizeof out) && !strcmp(out, "My Net!"));
    assert(!form_field("xssid=1", "ssid", out, sizeof out));
    assert(!form_field("ssid=%4", "ssid", out, sizeof out));
    assert(!form_field("ssid=%00", "ssid", out, sizeof out));
    assert(!form_field("ssid=0123456789012345", "ssid", out, sizeof out));

    settings_t s = { 0 };
    assert(!settings_from_form(&s, "ssid=home&pass=secret123"));
    // an empty password keeps the stored one
    assert(!settings_from_form(&s, "ssid=home&pass="));
    assert(!strcmp(s.pass, "secret123"));
    // another network: the old password is not used there
    assert(!settings_from_form(&s, "ssid=other&pass="));
    assert(!s.pass[0]);
    assert(settings_from_form(&s, "ssid=home&pass=short"));
    assert(!strcmp(s.ssid, "other"));

    // the block stored by older versions was longer; the Wi-Fi settings must survive
    char old[295] = { 0 };
    strcpy(old, "home");
    strcpy(old + 33, "secret123");
    strcpy(old + 98, "10.0.0.2");
    settings_t u = { 0 };
    settings_unpack(&u, old, sizeof old);
    assert(!strcmp(u.ssid, "home") && !strcmp(u.pass, "secret123"));
    return 0;
}
