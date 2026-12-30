#include <string.h>

#include "freertos/FreeRTOS.h"
#include "nvs.h"

#include "tripstore.h"

// a copy for other tasks; trips.c itself is only used by the main loop
static trip_t shared[TRIPS_KEPT];
static int count;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

static void publish(void)
{
    trip_t copy[TRIPS_KEPT];
    int n = trips_list(copy, TRIPS_KEPT);
    taskENTER_CRITICAL(&lock);
    memcpy(shared, copy, n * sizeof *copy);
    count = n;
    taskEXIT_CRITICAL(&lock);
}

void tripstore_load(void)
{
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READONLY, &h) != ESP_OK) return;
    trip_t stored[TRIPS_KEPT];
    size_t size = sizeof stored;
    if (nvs_get_blob(h, "trips", stored, &size) == ESP_OK && size % sizeof *stored == 0) {
        trips_restore(stored, size / sizeof *stored);
        publish();
    }
    nvs_close(h);
}

void tripstore_save(void)
{
    publish();
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READWRITE, &h) != ESP_OK) return;
    if (count && nvs_set_blob(h, "trips", shared, count * sizeof *shared) == ESP_OK) nvs_commit(h);
    nvs_close(h);
}

int tripstore_list(trip_t *out, int max)
{
    taskENTER_CRITICAL(&lock);
    int n = count < max ? count : max;
    memcpy(out, shared, n * sizeof *out);
    taskEXIT_CRITICAL(&lock);
    return n;
}
