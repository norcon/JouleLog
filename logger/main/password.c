#include <stdio.h>
#include <string.h>

#include "esp_random.h"
#include "nvs.h"

#include "password.h"

// optional: a password of your own for local builds, see secrets.example.h
#if __has_include("secrets.h")
#include "secrets.h"
#endif

bool password_valid(const char *password)
{
    size_t n = strlen(password);
    return n >= 8 && n <= 63;
}

static bool store(const char *password, uint8_t generated)
{
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_str(h, "appass", password) == ESP_OK && nvs_set_u8(h, "apgen", generated) == ESP_OK
              && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}

bool password_save(const char *password) { return password_valid(password) && store(password, 0); }

#ifndef AP_PASSWORD
// without look-alike characters; call with the radio on, for real random numbers
static void generate(char *out, size_t len)
{
    static const char set[] = "abcdefghijkmnpqrstuvwxyz23456789";
    for (size_t i = 0; i < len; i++) out[i] = set[esp_random() % (sizeof set - 1)];
    out[len] = 0;
}
#endif

void password_load(char *out, size_t size)
{
    char stored[65] = "";
    uint8_t generated = 0;
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READONLY, &h) == ESP_OK) {
        size_t n = sizeof stored;
        if (nvs_get_str(h, "appass", stored, &n) != ESP_OK) stored[0] = 0;
        nvs_get_u8(h, "apgen", &generated);
        nvs_close(h);
    }
    if (!password_valid(stored)) {
#ifdef AP_PASSWORD
        _Static_assert(sizeof AP_PASSWORD > 8, "the password in secrets.h needs at least 8 characters");
        snprintf(stored, sizeof stored, "%s", AP_PASSWORD);
#else
        generate(stored, 12);
        generated = 1;
#endif
        store(stored, generated);
    }
    // a generated password has to be readable somewhere: on the serial console
    if (generated) printf("Wi-Fi password: %s\n", stored);
    snprintf(out, size, "%s", stored);
}
