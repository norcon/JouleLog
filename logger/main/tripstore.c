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

static void store_open(nvs_handle_t h)
{
    trip_t open[2];
    int n = trips_open(open);
    if (n) nvs_set_blob(h, "open", open, n * sizeof *open);
    else nvs_erase_key(h, "open");
    trip_mark_t mark;
    if (trips_mark(&mark)) nvs_set_blob(h, "mark", &mark, sizeof mark);
}

void tripstore_load(void)
{
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READONLY, &h) != ESP_OK) return;
    trip_t stored[TRIPS_KEPT];
    size_t size = sizeof stored;
    if (nvs_get_blob(h, "trips", stored, &size) == ESP_OK && size % sizeof *stored == 0)
        trips_restore(stored, size / sizeof *stored);
    trip_t open[2];
    size_t open_size = sizeof open;
    bool cut_off = nvs_get_blob(h, "open", open, &open_size) == ESP_OK && open_size % sizeof *open == 0;
    trip_mark_t mark;
    size_t mark_size = sizeof mark;
    if (nvs_get_blob(h, "mark", &mark, &mark_size) == ESP_OK && mark_size == sizeof mark)
        trips_set_mark(&mark);
    nvs_close(h);
    // the power was cut while driving or charging
    if (cut_off) trips_recover(open, open_size / sizeof *open);
    if (cut_off) tripstore_save();
    else publish();
}

void tripstore_save(void)
{
    publish();
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READWRITE, &h) != ESP_OK) return;
    if (count) nvs_set_blob(h, "trips", shared, count * sizeof *shared);
    store_open(h);
    nvs_commit(h);
    nvs_close(h);
}

void tripstore_checkpoint(void)
{
    nvs_handle_t h;
    if (nvs_open("joulelog", NVS_READWRITE, &h) != ESP_OK) return;
    store_open(h);
    nvs_commit(h);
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
