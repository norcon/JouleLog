#pragma once
#include <stdbool.h>

#include "esp_http_server.h"

enum { OTA_IDLE, OTA_CHECKING, OTA_CURRENT, OTA_AVAILABLE, OTA_INSTALLING, OTA_DONE, OTA_FAILED };

typedef struct {
    int state, percent;
    char latest[32];
} ota_status_t;

// look for a newer release, or install it; false if something is already running
bool ota_start(bool install);
// writes an uploaded firmware file; returns NULL or an error message
const char *ota_upload(httpd_req_t *req);
void ota_status(ota_status_t *status);
bool ota_busy(void);               // flash is being written, or a restart is due
bool ota_restart_requested(void);  // a new firmware is ready
