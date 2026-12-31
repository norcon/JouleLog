#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/temperature_sensor.h"
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"

#include "canbus.h"
#include "health.h"
#include "homenet.h"
#include "logfile.h"
#include "ota.h"
#include "pins.h"
#include "record.h"
#include "sensors.h"
#include "tesla.h"
#include "timeutil.h"
#include "trips.h"
#include "tripstore.h"
#include "web.h"

#define BUFFER_BYTES   (112 * 1024)  // a bit over 1 s at full bus load
#define CHUNK_BYTES    (455 * 18)   // just under 8 KiB, always whole records
#define IDLE_SLEEP_S   60           // bus quiet: go to sleep
#define SPURIOUS_S     15           // woken up but no frame
#define STUCK_RETRY_S  300          // RX stuck low: only check now and then
#define STABLE_S       60

static RingbufHandle_t ring;
static atomic_uint frames, lost_buffer, bus_bits;
static atomic_uint last_frame_ms;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void push(uint8_t kind, uint32_t id, const void *data, uint8_t len)
{
    record_t r = { .t = (uint32_t)(esp_timer_get_time() / 100), .id = id,
                   .kind = kind, .len = len };
    memcpy(r.data, data, len > 8 ? 8 : len);
    if (!ring || xRingbufferSend(ring, &r, sizeof r, 0) != pdTRUE) lost_buffer++;
}

static void sensor_sink(uint8_t kind, const void *data, uint8_t len) { push(kind, 0, data, len); }

static void on_frame(const twai_message_t *m)
{
    uint8_t len = m->rtr ? 0 : (m->data_length_code > 8 ? 8 : m->data_length_code);
    uint32_t id = m->identifier | (m->extd ? 1u << 31 : 0) | (m->rtr ? 1u << 30 : 0);
    push(REC_CAN, id, m->data, len);
    stats_frame(m->identifier, m->extd, m->data, len);
    if (!m->extd && !m->rtr) tesla_frame(m->identifier, m->data, len, now_ms());
    // frame without stuff bits, so the real load is slightly higher
    bus_bits += (m->extd ? 67 : 47) + 8 * len;
    last_frame_ms = now_ms();
    frames++;
}

static void output(int pin, int level, gpio_mode_t mode)
{
    gpio_set_level(pin, level);
    gpio_config_t c = { .pin_bit_mask = 1ULL << pin, .mode = mode };
    gpio_config(&c);
}

static void blink(void)
{
    gpio_set_level(PIN_STATUS_LED, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_STATUS_LED, 1);
    vTaskDelay(pdMS_TO_TICKS(10));  // the capacitor on the pin charges slowly
}

// drops whole records; a partial one stays, or everything after it would be shifted
static void drop_records(uint8_t *chunk, size_t *fill)
{
    size_t whole = *fill - *fill % sizeof(record_t);
    memmove(chunk, chunk + whole, *fill - whole);
    *fill -= whole;
}

static void set_watchdog(uint32_t timeout_ms)
{
    esp_task_wdt_config_t c = { .timeout_ms = timeout_ms, .idle_core_mask = 1, .trigger_panic = true };
    esp_task_wdt_reconfigure(&c);
}

#ifdef BENCH
// synthetic load like a full 500 kbit bus, to test the write path and Wi-Fi
static volatile bool bench_run = true;
static volatile uint32_t bench_sent;

static void bench_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    uint32_t seq = 0;
    while (bench_run) {
        for (int i = 0; i < 45; i++) {
            twai_message_t m = { .identifier = 0x100 + (seq % 640), .data_length_code = 8 };
            uint32_t d[2] = { seq, ~seq };
            memcpy(m.data, d, 8);
            on_frame(&m);
            seq++;
        }
        bench_sent = seq;
        vTaskDelayUntil(&last, pdMS_TO_TICKS(10));
    }
    vTaskDelete(NULL);
}

static void bench_verify(void)
{
    FILE *f = fopen(logfile_path(), "rb");
    char magic[8];
    record_t r;
    uint32_t next = 0, bad = 0;
    if (f && fread(magic, 1, 8, f) == 8 && !memcmp(magic, LOG_MAGIC, 8)) {
        while (fread(&r, sizeof r, 1, f) == 1) {
            esp_task_wdt_reset();
            if (r.kind != REC_CAN) continue;
            uint32_t d[2];
            memcpy(d, r.data, 8);
            if (d[1] != ~d[0] || d[0] != next) bad++;
            next = d[0] + 1;
        }
    }
    if (f) fclose(f);
    printf("BENCH: sent %" PRIu32 ", read up to %" PRIu32 ", gaps %" PRIu32
           ", buffer full %u\n", bench_sent, next, bad, (unsigned)lost_buffer);
}
#endif

static void go_to_sleep(void)
{
    printf("going to sleep\n");
    canbus_stop();
    homenet_offline();
    web_stop();
    sensors_gnss_off();
    gpio_set_level(PIN_STATUS_LED, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_reset_pin(PIN_CAN_RX);
    gpio_set_direction(PIN_CAN_RX, GPIO_MODE_INPUT);
    gpio_pullup_en(PIN_CAN_RX);

    // with RX stuck low the board would wake up again immediately, forever
    int low = 0;
    for (int i = 0; i < 100 && !gpio_get_level(PIN_CAN_RX); i++, low++) vTaskDelay(pdMS_TO_TICKS(10));
    bool stuck = low == 100;
    if (stuck || esp_sleep_enable_ext1_wakeup_io(1ULL << PIN_CAN_RX, ESP_EXT1_WAKEUP_ANY_LOW) != ESP_OK)
        esp_sleep_enable_timer_wakeup(STUCK_RETRY_S * 1000000ULL);
#ifdef SLEEPTEST
    esp_sleep_enable_timer_wakeup(10 * 1000000ULL);
#endif
    esp_deep_sleep_start();
}

void app_main(void)
{
    output(PIN_BUZZER, 1, GPIO_MODE_OUTPUT);
    output(PIN_SD_ON, 1, GPIO_MODE_OUTPUT);
    output(PIN_GNSS_ON, 1, GPIO_MODE_OUTPUT);
    output(PIN_STATUS_LED, 1, GPIO_MODE_INPUT_OUTPUT_OD);  // the button is on the same pin

    health_boot();
    bool safe = health_safe_mode();
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    printf("boot: reason %d, crashes %" PRIu32 "%s\n", health_reset_reason(), health_crashes(),
           safe ? ", safe mode" : "");

    ring = xRingbufferCreate(BUFFER_BYTES, RINGBUF_TYPE_BYTEBUF);
    if (!ring) esp_restart();

    last_frame_ms = now_ms();
    canbus_start(on_frame);
    // safe mode after repeated crashes: CAN and card only
    if (!safe) sensors_start(sensor_sink);

    // from here on the main loop has to check in regularly
    esp_task_wdt_add(NULL);
    bool card = logfile_open();
    uint32_t sd_errors = 0;
    if (!safe) web_start();
    // after web_start, which sets up the flash storage
    if (!safe) tripstore_load();
#ifdef BENCH
    xTaskCreate(bench_task, "bench", 4096, NULL, 9, NULL);
#endif

    temperature_sensor_handle_t tsens = NULL;
    temperature_sensor_config_t tc = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    if (temperature_sensor_install(&tc, &tsens) != ESP_OK || temperature_sensor_enable(tsens) != ESP_OK)
        tsens = NULL;

    // firmware and flash size do not change at run time
    uint32_t app_bytes = 0, app_space = 0, flash_bytes = 0;
    const esp_partition_t *app = esp_ota_get_running_partition();
    if (app) {
        app_space = app->size;
        esp_partition_pos_t pos = { .offset = app->address, .size = app->size };
        esp_image_metadata_t meta;
        if (esp_image_get_metadata(&pos, &meta) == ESP_OK) app_bytes = meta.image_len;
    }
    esp_flash_get_size(NULL, &flash_bytes);
    uint32_t idle_before = ulTaskGetIdleRunTimeCounter();
    int64_t cpu_since = esp_timer_get_time();
    float cpu_percent = 0;

    static uint8_t chunk[CHUNK_BYTES];
    size_t fill = 0;
    uint64_t free_bytes = 0, total_bytes = 0;
    uint32_t last_frames = 0, retry_ms = 10000;
    int64_t start = esp_timer_get_time(), last_sync = start, last_status = start;
    int64_t last_retry = start, last_blink = start, last_web = start, last_free = 0, pressed = 0;
    bool paused = false, handled = false;
    int64_t usb_seen = start;

    // a freshly installed firmware has to prove itself, or the old one comes back
    esp_ota_img_states_t ota_state;
    bool unproven = app && esp_ota_get_state_partition(app, &ota_state) == ESP_OK
                    && ota_state == ESP_OTA_IMG_PENDING_VERIFY;
    if (unproven) printf("new firmware, on probation for %d s\n", STABLE_S);

    for (;;) {
        esp_task_wdt_reset();
        // no logging during an update: writing the flash stalls everything
        bool updating = ota_busy();
        size_t got = 0;
        uint8_t *p = xRingbufferReceiveUpTo(ring, &got, pdMS_TO_TICKS(50), CHUNK_BYTES - fill);
        if (p) {
            memcpy(chunk + fill, p, got);
            fill += got;
            vRingbufferReturnItem(ring, p);
        }
        int64_t now = esp_timer_get_time();
        bool sync_due = now - last_sync > 2000000;

        // write full blocks at once, the rest at the next sync
        size_t whole = fill - fill % sizeof(record_t);
        bool failed = false;
        if (fill == CHUNK_BYTES || (sync_due && whole)) {
            if (card) failed = !logfile_write(chunk, whole);
            memmove(chunk, chunk + whole, fill - whole);
            fill -= whole;
        }
        if (sync_due) {
            if (card && !failed) failed = !logfile_sync();
            last_sync = now;
        }
        if (failed) {
            printf("SD error, remounting the card\n");
            sd_errors++;
            logfile_close();
            card = false;
            last_retry = now;
        }
        if (updating && card) {
            if (fill >= sizeof(record_t)) logfile_write(chunk, fill - fill % sizeof(record_t));
            logfile_close();
            card = false;
            drop_records(chunk, &fill);
            retry_ms = 1000;
        }
        if (!card && !paused && !updating && now - last_retry > retry_ms * 1000LL) {
            card = logfile_open();
            // without a card retry less often, at most once a minute
            retry_ms = card ? 10000 : (retry_ms < 60000 ? retry_ms * 2 : 60000);
            last_retry = esp_timer_get_time();
        }

        // LED: flash while logging, fast blinking without card, off when paused
        if (!paused && now - last_blink > (card ? 2000000 : 200000)) {
            last_blink = now;
            blink();
        }

        if (now - start > STABLE_S * 1000000LL) {
            health_stable();
            if (unproven) {
                esp_ota_mark_app_valid_cancel_rollback();
                unproven = false;
                printf("new firmware confirmed\n");
            }
        }

        int idle_s = (int)(age_ms(now_ms(), last_frame_ms) / 1000);
        bool woken = cause == ESP_SLEEP_WAKEUP_EXT1 || cause == ESP_SLEEP_WAKEUP_TIMER;
        int limit = frames || !woken ? IDLE_SLEEP_S : SPURIOUS_S;
        // stay awake with a computer attached, otherwise flashing is impossible.
        // Detection may drop out briefly, so only a full minute without a computer counts.
        if (usb_serial_jtag_is_connected()) usb_seen = now;
        bool usb = now - usb_seen < IDLE_SLEEP_S * 1000000LL && usb_seen != start;

        // share of time not spent in the idle task
        if (now - cpu_since >= 2000000) {
            uint32_t idle_now = ulTaskGetIdleRunTimeCounter();
            float busy = 100 - 100.0f * (uint32_t)(idle_now - idle_before) / (now - cpu_since);
            cpu_percent = busy < 0 ? 0 : (busy > 100 ? 100 : busy);
            idle_before = idle_now;
            cpu_since = now;
        }

        if (now - last_web > 500000 && !safe) {
            sensor_values_t where;
            sensors_get(&where);
            if (trips_update(now_ms(), where.valid ? where.unix_s : 0)) tripstore_save();
            else if (trips_checkpoint(now_ms())) tripstore_checkpoint();
        }

        if (now - last_web > 500000) {
            web_state_t w = { .frames = frames, .bus_errors = canbus_bus_errors(),
                              .lost = canbus_lost() + lost_buffer, .bits = bus_bits, .card = card,
                              .uptime_s = (uint32_t)(now / 1000000),
                              .wake = cause == ESP_SLEEP_WAKEUP_EXT1 ? "CAN bus" :
                                      cause == ESP_SLEEP_WAKEUP_TIMER ? "Timer" : "Power on/reset",
                              .version = esp_app_get_description()->version,
                              .idle_s = idle_s,
                              .sleep_in_s = usb ? -1 : (limit > idle_s ? limit - idle_s : 0),
                              .crashes = health_crashes(), .sd_errors = sd_errors,
                              .can_restarts = canbus_restarts(),
                              .min_heap = esp_get_minimum_free_heap_size(),
                              .reset_reason = health_reset_reason(), .paused = paused, .safe_mode = safe,
                              .heap_free = esp_get_free_heap_size(),
                              .heap_total = heap_caps_get_total_size(MALLOC_CAP_DEFAULT),
                              .app_bytes = app_bytes, .app_space = app_space,
                              .flash_bytes = flash_bytes, .cpu_percent = cpu_percent };
            if (card) {
                if (!last_free || now - last_free > 30000000) {
                    if (esp_vfs_fat_info("/sd", &total_bytes, &free_bytes) != ESP_OK)
                        total_bytes = free_bytes = 0;
                    last_free = now;
                }
                snprintf(w.file, sizeof w.file, "%s", logfile_path() + sizeof LOG_DIR);
                w.file_bytes = logfile_bytes();
                w.free_bytes = free_bytes;
                w.total_bytes = total_bytes;
            } else {
                last_free = 0;
            }
            if (tsens) temperature_sensor_get_celsius(tsens, &w.chip_c);
            sensors_get(&w.sensors);
            web_update(&w);
            last_web = now;
        }

        if (now - last_status > 5000000) {
            uint32_t lost[2] = { canbus_lost(), lost_buffer };
            push(REC_LOST, 0, lost, sizeof lost);
            sensor_values_t v;
            sensors_get(&v);
            printf("%" PRIu32 " frames/s | %s %llu KiB | lost %" PRIu32 "/%" PRIu32
                   " | bus errors %" PRIu32 " | sats %d | heap %" PRIu32 "/%" PRIu32 " | stack %u | CPU %.0f %%\n",
                   (uint32_t)((frames - last_frames) / 5), card ? logfile_path() : "no card",
                   card ? (unsigned long long)(logfile_bytes() / 1024) : 0ULL,
                   lost[0], lost[1], canbus_bus_errors(), v.satellites,
                   esp_get_free_heap_size(), esp_get_minimum_free_heap_size(),
                   (unsigned)uxTaskGetStackHighWaterMark(NULL), cpu_percent);
            last_frames = frames;
            last_status = now;
        }

        // hold SW3 for two seconds: pause logging (to remove the card) or resume
        if (gpio_get_level(PIN_STATUS_LED)) {
            pressed = 0;
            handled = false;
        } else if (!pressed) {
            pressed = now;
        } else if (!handled && now - pressed > 2000000) {
            handled = true;
            paused = !paused;
            if (paused) {
                if (card && fill >= sizeof(record_t)) logfile_write(chunk, fill - fill % sizeof(record_t));
                logfile_close();
                card = false;
                drop_records(chunk, &fill);
            } else {
                retry_ms = 10000;
                card = logfile_open();
                last_retry = esp_timer_get_time();
            }
            printf("logging %s\n", paused ? "paused" : "resumed");
        }

        if (web_format_requested()) {
            printf("formatting the card\n");
            // depending on the card this takes longer than the watchdog allows
            esp_task_wdt_delete(NULL);
            set_watchdog(120000);  // the idle task does not get to run for a long time either
            bool ok = logfile_format();
            set_watchdog(CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000);
            esp_task_wdt_add(NULL);
            printf("format %s\n", ok ? "done" : "failed");
            web_format_done(ok);
            drop_records(chunk, &fill);
            card = !paused && logfile_open();
            retry_ms = 10000;
            last_free = 0;
            last_retry = esp_timer_get_time();
            last_frame_ms = now_ms();  // do not fall asleep right afterwards
            continue;
        }

        // restart cleanly after the settings were saved or an update was installed
        if (web_restart_requested() || ota_restart_requested()) {
            // saving settings shows that the new firmware works
            if (unproven && web_restart_requested()) esp_ota_mark_app_valid_cancel_rollback();
            if (!safe && trips_finish(now_ms())) tripstore_save();
            if (card && fill >= sizeof(record_t)) logfile_write(chunk, fill - fill % sizeof(record_t));
            logfile_close();
            canbus_stop();
            vTaskDelay(pdMS_TO_TICKS(1000));  // let the response reach the browser
            esp_restart();
        }

        bool idle = idle_s >= limit && !usb && !updating && !unproven;
#ifdef SLEEPTEST
        idle = now - start > 8000000;
#endif
#ifdef BENCH
        if (card && now - start > 30000000) {
            bench_run = false;
            vTaskDelay(pdMS_TO_TICKS(50));
            while ((p = xRingbufferReceiveUpTo(ring, &got, 0, CHUNK_BYTES - fill))) {
                memcpy(chunk + fill, p, got);
                fill += got;
                vRingbufferReturnItem(ring, p);
                whole = fill - fill % sizeof(record_t);
                logfile_write(chunk, whole);
                memmove(chunk, chunk + whole, fill - whole);
                fill -= whole;
                esp_task_wdt_reset();
            }
            whole = fill - fill % sizeof(record_t);
            if (whole) logfile_write(chunk, whole);
            logfile_sync();
            bench_verify();
            remove(logfile_path());
            logfile_close();
            printf("BENCH done\n");
            esp_task_wdt_delete(NULL);
            vTaskDelay(portMAX_DELAY);
        }
        idle = false;
#endif
#ifdef FAULT_CRASH
        // test: crash shortly after boot, safe mode from the third time on
        if (!safe && now - start > 4000000) abort();
#endif
#ifdef FAULT_HANG
        // test: hanging main loop, the watchdog has to restart
        if (health_reset_reason() != ESP_RST_TASK_WDT && now - start > 4000000) for (;;) { }
#endif
        if (idle) {
            if (card && fill >= sizeof(record_t)) logfile_write(chunk, fill - fill % sizeof(record_t));
            logfile_close();
            if (!safe && trips_finish(now_ms())) tripstore_save();
            go_to_sleep();
        }
    }
}
