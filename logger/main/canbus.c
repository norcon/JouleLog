#include "driver/gpio.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "canbus.h"
#include "pins.h"

static can_sink_t sink;
static SemaphoreHandle_t stopped;
static volatile bool run;
static volatile uint32_t restarts, bus_errors, lost;

static void output(int pin, int level)
{
    gpio_set_level(pin, level);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
}

static bool driver_start(void)
{
    // listen only, nothing is ever sent
    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(PIN_CAN_TX, PIN_CAN_RX, TWAI_MODE_LISTEN_ONLY);
    // room for about a third of a second, the task stalls while the flash is busy
    g.rx_queue_len = 768;
    g.intr_flags |= ESP_INTR_FLAG_IRAM;
    twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    if (twai_driver_install(&g, &t, &f) != ESP_OK) return false;
    if (twai_start() != ESP_OK) {
        twai_driver_uninstall();
        return false;
    }
    return true;
}

static void can_task(void *arg)
{
    bool up = false;
    TickType_t checked = 0;
    uint32_t errors_before = 0, lost_before = 0;
    esp_task_wdt_add(NULL);
    while (run) {
        esp_task_wdt_reset();
        if (!up) {
            up = driver_start();
            if (!up) vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        twai_message_t m;
        esp_err_t err = twai_receive(&m, pdMS_TO_TICKS(100));
        if (err == ESP_OK) sink(&m);

        if (err == ESP_OK && xTaskGetTickCount() - checked < pdMS_TO_TICKS(500)) continue;
        checked = xTaskGetTickCount();
        twai_status_info_t s;
        bool ok = twai_get_status_info(&s) == ESP_OK && s.state == TWAI_STATE_RUNNING;
        if (ok) {
            bus_errors = errors_before + s.bus_error_count;
            lost = lost_before + s.rx_missed_count + s.rx_overrun_count;
        } else {
            errors_before = bus_errors;
            lost_before = lost;
            twai_stop();
            twai_driver_uninstall();
            up = false;
            restarts++;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
    if (up) {
        twai_stop();
        twai_driver_uninstall();
    }
    esp_task_wdt_delete(NULL);
    xSemaphoreGive(stopped);
    vTaskDelete(NULL);
}

void canbus_start(can_sink_t s)
{
    sink = s;
    output(PIN_CAN_TERM_EN, 0);  // the vehicle bus is already terminated
    output(PIN_CAN_TX, 1);
    output(PIN_CAN_SHDN, 0);
    output(PIN_CAN_STB, 0);
    stopped = xSemaphoreCreateBinary();
    run = true;
    xTaskCreate(can_task, "can", 4096, NULL, 10, NULL);
}

void canbus_stop(void)
{
    run = false;
    xSemaphoreTake(stopped, pdMS_TO_TICKS(3000));
    // transceiver in standby: it still signals bus activity on RX
    gpio_set_level(PIN_CAN_STB, 1);
}

uint32_t canbus_restarts(void) { return restarts; }
uint32_t canbus_bus_errors(void) { return bus_errors; }
uint32_t canbus_lost(void) { return lost; }
