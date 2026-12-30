#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_https_ota.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "ota.h"
#include "version.h"

#ifndef OTA_URL
#define OTA_URL "https://github.com/norcon/JouleLog/releases/latest/download/joulelog.bin"
#endif

static ota_status_t status;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static atomic_bool running;  // one check, download or upload at a time
static volatile bool restart;

static void set_state(int state, int percent)
{
    taskENTER_CRITICAL(&lock);
    status.state = state;
    status.percent = percent;
    taskEXIT_CRITICAL(&lock);
}

static bool claim(void)
{
    bool idle = false;
    return !restart && atomic_compare_exchange_strong(&running, &idle, true);
}

// returns the state to show afterwards
static int download(bool install)
{
    esp_http_client_config_t http = {
        .url = OTA_URL,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
        // GitHub redirects to a very long address
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
    };
    esp_https_ota_config_t config = { .http_config = &http };
    esp_https_ota_handle_t h = NULL;
    if (esp_https_ota_begin(&config, &h) != ESP_OK) return OTA_FAILED;

    esp_app_desc_t next;
    if (esp_https_ota_get_img_desc(h, &next) != ESP_OK
        || strcmp(next.project_name, esp_app_get_description()->project_name)) {
        esp_https_ota_abort(h);
        return OTA_FAILED;
    }
    taskENTER_CRITICAL(&lock);
    memcpy(status.latest, next.version, sizeof status.latest - 1);
    taskEXIT_CRITICAL(&lock);
    bool newer = version_newer(status.latest, esp_app_get_description()->version);
    printf("update: latest release %s, %s\n", status.latest, newer ? "newer" : "nothing to do");
    if (!newer || !install) {
        esp_https_ota_abort(h);
        return newer ? OTA_AVAILABLE : OTA_CURRENT;
    }

    set_state(OTA_INSTALLING, 0);
    esp_err_t err;
    while ((err = esp_https_ota_perform(h)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
        int size = esp_https_ota_get_image_size(h);
        if (size > 0) set_state(OTA_INSTALLING, (int)(100LL * esp_https_ota_get_image_len_read(h) / size));
    }
    if (err != ESP_OK || !esp_https_ota_is_complete_data_received(h)) {
        esp_https_ota_abort(h);
        return OTA_FAILED;
    }
    // checks the image and makes it the next one to boot
    return esp_https_ota_finish(h) == ESP_OK ? OTA_DONE : OTA_FAILED;
}

static void task(void *arg)
{
    int state = download(arg != NULL);
    set_state(state, state == OTA_DONE ? 100 : 0);
    if (state == OTA_FAILED) printf("update failed\n");
    if (state == OTA_DONE) {
        printf("update installed\n");
        restart = true;
    }
    running = false;
    vTaskDelete(NULL);
}

bool ota_start(bool install)
{
    if (!claim()) return false;
    set_state(install ? OTA_INSTALLING : OTA_CHECKING, 0);
    if (xTaskCreate(task, "ota", 8192, install ? (void *)1 : NULL, 3, NULL) != pdPASS) {
        set_state(OTA_FAILED, 0);
        running = false;
    }
    return true;
}

static const char *receive(httpd_req_t *req)
{
    const esp_partition_t *target = esp_ota_get_next_update_partition(NULL);
    if (!target) return "No space for updates";
    if (req->content_len == 0 || req->content_len > target->size) return "Not a JouleLog firmware file";
    esp_ota_handle_t h;
    if (esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK)
        return "Cannot update now, try again in a minute";

    static char buf[4096];
    size_t got = 0;
    int timeouts = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, buf, sizeof buf);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) continue;
        if (n <= 0 || esp_ota_write(h, buf, n) != ESP_OK) {
            esp_ota_abort(h);
            return "Upload failed";
        }
        timeouts = 0;
        got += n;
        set_state(OTA_INSTALLING, (int)(100ULL * got / req->content_len));
    }
    esp_app_desc_t next;
    if (esp_ota_end(h) != ESP_OK || esp_ota_get_partition_description(target, &next) != ESP_OK
        || strcmp(next.project_name, esp_app_get_description()->project_name))
        return "Not a JouleLog firmware file";
    return esp_ota_set_boot_partition(target) == ESP_OK ? NULL : "Installation failed";
}

const char *ota_upload(httpd_req_t *req)
{
    if (!claim()) return "Update already running";
    set_state(OTA_INSTALLING, 0);
    const char *error = receive(req);
    set_state(error ? OTA_IDLE : OTA_DONE, error ? 0 : 100);
    if (!error) restart = true;
    running = false;
    return error;
}

void ota_status(ota_status_t *out)
{
    taskENTER_CRITICAL(&lock);
    *out = status;
    taskEXIT_CRITICAL(&lock);
}

// a check alone does not write anything and must not interrupt logging
bool ota_busy(void)
{
    ota_status_t s;
    ota_status(&s);
    return s.state == OTA_INSTALLING || s.state == OTA_DONE;
}

bool ota_restart_requested(void) { return restart; }
