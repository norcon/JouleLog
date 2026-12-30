#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "pins.h"
#include "sensors.h"

#define GNSS_UART UART_NUM_1

static record_sink_t out;
static i2c_master_dev_handle_t imu;
static sensor_values_t now;  // for display only
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool gnss_wanted;

static bool imu_configure(void)
{
    const uint8_t range[2] = { 0x17, 0x00 };  // ±2 g
    const uint8_t rate[2] = { 0x10, 0x06 };   // 120 Hz
    return i2c_master_transmit(imu, range, 2, 100) == ESP_OK
        && i2c_master_transmit(imu, rate, 2, 100) == ESP_OK;
}

static bool imu_start(void)
{
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t bc = { .i2c_port = I2C_NUM_0, .sda_io_num = PIN_I2C_SDA,
                                   .scl_io_num = PIN_I2C_SCL, .clk_source = I2C_CLK_SRC_DEFAULT,
                                   .glitch_ignore_cnt = 7 };
    if (i2c_new_master_bus(&bc, &bus) != ESP_OK) return false;
    i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                               .device_address = 0x6A, .scl_speed_hz = 400000 };
    return i2c_master_bus_add_device(bus, &dc, &imu) == ESP_OK;
}

static void imu_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();
    int failures = 0;
    bool configured = imu_configure();
    for (;;) {
        // after errors retry less often and configure the sensor again
        vTaskDelayUntil(&last, pdMS_TO_TICKS(failures > 20 ? 5000 : 100));
        if (!configured) configured = imu_configure();
        uint8_t reg = 0x28, b[6];
        if (!configured || i2c_master_transmit_receive(imu, &reg, 1, b, 6, 100) != ESP_OK) {
            now.accel_ok = false;
            if (++failures % 20 == 0) configured = false;
            continue;
        }
        failures = 0;
        out(REC_ACCEL, b, 6);
        for (int i = 0; i < 3; i++)
            now.g[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8) * 0.000061f;
        now.accel_ok = true;
    }
}

static int two(const char *p) { return (p[0] - '0') * 10 + p[1] - '0'; }

// days since 1970-01-01
static int32_t days(int y, int m, int d)
{
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

// NMEA "ddmm.mmmm" to degrees * 1e7
static int32_t degrees(const char *v, const char *hemi)
{
    double raw = atof(v);
    int deg = (int)(raw / 100);
    double val = deg + (raw - deg * 100) / 60.0;
    if (*hemi == 'S' || *hemi == 'W') val = -val;
    return (int32_t)lround(val * 1e7);
}

static void sentence(char *line)
{
    char *star = strchr(line, '*');
    if (line[0] != '$' || !star) return;
    uint8_t sum = 0;
    for (char *p = line + 1; p < star; p++) sum ^= (uint8_t)*p;
    if (strtol(star + 1, NULL, 16) != sum) return;
    *star = 0;

    const char *f[20];
    int n = 0;
    for (char *p = line; p && n < 20; ) {
        f[n++] = p;
        p = strchr(p, ',');
        if (p) *p++ = 0;
    }
    if (strlen(f[0]) != 6) return;

    if (!strcmp(f[0] + 3, "GGA") && n > 7) {
        now.fix = atoi(f[6]);
        now.satellites = atoi(f[7]);
    } else if (!strcmp(f[0] + 3, "RMC") && n > 2 && f[2][0] != 'A') {
        now.valid = false;
    } else if (!strcmp(f[0] + 3, "RMC") && n > 9
               && strlen(f[1]) >= 6 && strlen(f[9]) == 6) {
        struct __attribute__((packed)) { uint32_t unix_s; uint16_t ms; } t;
        t.unix_s = (uint32_t)days(2000 + two(f[9] + 4), two(f[9] + 2), two(f[9])) * 86400u
                   + two(f[1]) * 3600 + two(f[1] + 2) * 60 + two(f[1] + 4);
        t.ms = f[1][6] == '.' ? (uint16_t)(atof(f[1] + 6) * 1000) : 0;
        out(REC_TIME, &t, sizeof t);
        int32_t pos[2] = { degrees(f[3], f[4]), degrees(f[5], f[6]) };
        out(REC_POS, pos, sizeof pos);
        struct __attribute__((packed)) { uint16_t speed; uint8_t sats, fix; } m =
            { (uint16_t)(atof(f[7]) * 185.2), (uint8_t)now.satellites, (uint8_t)now.fix };
        out(REC_MOTION, &m, sizeof m);
        taskENTER_CRITICAL(&lock);
        now.unix_s = t.unix_s;
        now.lat = pos[0] / 1e7;
        now.lon = pos[1] / 1e7;
        now.kmh = m.speed / 100.0f;
        now.valid = true;
        taskEXIT_CRITICAL(&lock);
    }
}

static void gnss_power_cycle(void)
{
    gpio_set_level(PIN_GNSS_ON, 1);
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (gnss_wanted) gpio_set_level(PIN_GNSS_ON, 0);
}

static void gnss_task(void *arg)
{
    char line[100];
    size_t n = 0;
    TickType_t heard = xTaskGetTickCount();
    for (;;) {
        char buf[64];
        int got = uart_read_bytes(GNSS_UART, buf, sizeof buf, pdMS_TO_TICKS(100));
        if (got < 0) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            got = 0;
        }
        for (int i = 0; i < got; i++) {
            char c = buf[i];
            if (c == '$') n = 0;
            if (c == '\n') {
                line[n] = 0;
                n = 0;
                if (line[0] == '$') heard = xTaskGetTickCount();
                sentence(line);
            } else if (c != '\r' && n < sizeof line - 1) {
                line[n++] = c;
            }
        }
        // the receiver sends every second; restart it if it goes quiet
        if (gnss_wanted && xTaskGetTickCount() - heard > pdMS_TO_TICKS(30000)) {
            now.valid = false;
            now.satellites = 0;
            gnss_power_cycle();
            heard = xTaskGetTickCount();
        }
    }
}

void sensors_start(record_sink_t sink)
{
    out = sink;
    uart_config_t uc = { .baud_rate = 9600, .data_bits = UART_DATA_8_BITS,
                         .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
                         .source_clk = UART_SCLK_DEFAULT };
    if (uart_driver_install(GNSS_UART, 2048, 0, 0, NULL, 0) == ESP_OK
        && uart_param_config(GNSS_UART, &uc) == ESP_OK
        && uart_set_pin(GNSS_UART, PIN_MCU_TO_GNSS, PIN_GNSS_TO_MCU, -1, -1) == ESP_OK) {
        gnss_wanted = true;
        gpio_set_level(PIN_GNSS_ON, 0);
        gpio_set_direction(PIN_GNSS_ON, GPIO_MODE_OUTPUT);
        xTaskCreate(gnss_task, "gnss", 4096, NULL, 4, NULL);
    }
    if (imu_start()) xTaskCreate(imu_task, "imu", 3072, NULL, 4, NULL);
}

void sensors_gnss_off(void)
{
    gnss_wanted = false;
    gpio_set_level(PIN_GNSS_ON, 1);
}

void sensors_get(sensor_values_t *values)
{
    taskENTER_CRITICAL(&lock);
    *values = now;
    taskEXIT_CRITICAL(&lock);
}
