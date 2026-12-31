#include <stdlib.h>
#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"

#include "form.h"
#include "settings.h"

void settings_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        if (nvs_flash_erase() == ESP_OK) nvs_flash_init();
    }
}

void settings_load(settings_t *s)
{
    memset(s, 0, sizeof *s);
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READONLY, &h) != ESP_OK) return;
    char stored[320];  // the largest block ever stored had 295 bytes
    size_t n = sizeof stored;
    // one blob: stored completely or not at all
    if (nvs_get_blob(h, "cfg", stored, &n) == ESP_OK) settings_unpack(s, stored, n);
    nvs_close(h);
}

bool settings_save(const settings_t *s)
{
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_blob(h, "cfg", s, sizeof *s) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
