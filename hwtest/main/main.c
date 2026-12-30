#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "driver/twai.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

#include "pins.h"

#define GNSS_UART   UART_NUM_1
#define IMU_WHOAMI  0x70

static i2c_master_dev_handle_t imu;

static void delay_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

static void result(const char *name, bool ok, const char *detail)
{
    printf("[%s] %-6s %s\n", ok ? " OK " : "FAIL", name, detail);
}

static void output(int pin, int level, gpio_mode_t mode)
{
    gpio_set_level(pin, level);
    gpio_config_t c = { .pin_bit_mask = 1ULL << pin, .mode = mode };
    ESP_ERROR_CHECK(gpio_config(&c));
}

static void board_init(void)
{
    output(PIN_CAN_TERM_EN, 0, GPIO_MODE_OUTPUT);
    output(PIN_CAN_TX, 1, GPIO_MODE_OUTPUT);
    output(PIN_CAN_STB, 1, GPIO_MODE_OUTPUT);
    output(PIN_CAN_SHDN, 1, GPIO_MODE_OUTPUT);
    output(PIN_GNSS_ON, 1, GPIO_MODE_OUTPUT);
    output(PIN_SD_ON, 1, GPIO_MODE_OUTPUT);
    output(PIN_BUZZER, 1, GPIO_MODE_OUTPUT);
    // open drain: the button on this pin pulls straight to ground
    output(PIN_STATUS_LED, 1, GPIO_MODE_INPUT_OUTPUT_OD);
    gpio_config_t in = { .pin_bit_mask = 1ULL << PIN_BOOT, .mode = GPIO_MODE_INPUT,
                         .pull_up_en = GPIO_PULLUP_ENABLE };
    ESP_ERROR_CHECK(gpio_config(&in));
}

static void test_led_buzzer(void)
{
    printf("LED blinks three times, buzzer beeps three times\n");
    ledc_timer_config_t t = { .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0,
                              .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 4000,
                              .clk_cfg = LEDC_AUTO_CLK };
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ledc_channel_config_t ch = { .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
                                 .timer_sel = LEDC_TIMER_0, .gpio_num = PIN_BUZZER,
                                 .duty = 0, .flags.output_invert = 1 };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
    for (int i = 0; i < 3; i++) {
        gpio_set_level(PIN_STATUS_LED, 0);
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 512);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
        delay_ms(150);
        gpio_set_level(PIN_STATUS_LED, 1);
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
        delay_ms(250);
    }
}

static esp_err_t imu_read(uint8_t reg, uint8_t *buf, size_t n)
{
    return i2c_master_transmit_receive(imu, &reg, 1, buf, n, 100);
}

static esp_err_t imu_write(uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return i2c_master_transmit(imu, b, 2, 100);
}

static bool imu_accel(float g[3])
{
    uint8_t b[6];
    if (imu_read(0x28, b, 6) != ESP_OK) return false;
    for (int i = 0; i < 3; i++)
        g[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8) * 0.000061f;  // range ±2 g
    return true;
}

static void test_imu(void)
{
    char msg[96];
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t bc = { .i2c_port = I2C_NUM_0, .sda_io_num = PIN_I2C_SDA,
                                   .scl_io_num = PIN_I2C_SCL, .clk_source = I2C_CLK_SRC_DEFAULT,
                                   .glitch_ignore_cnt = 7 };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));

    int addr = 0;
    for (int a = 0x6A; a <= 0x6B && !addr; a++)
        if (i2c_master_probe(bus, a, 100) == ESP_OK) addr = a;
    if (!addr) { result("IMU", false, "no answer at 0x6A/0x6B"); return; }

    i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                               .device_address = addr, .scl_speed_hz = 400000 };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &imu));

    uint8_t id = 0;
    imu_read(0x0F, &id, 1);
    imu_write(0x17, 0x00);  // acceleration ±2 g
    imu_write(0x10, 0x06);  // 120 Hz
    delay_ms(100);
    float g[3] = { 0 };
    bool read = imu_accel(g);
    float len = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
    snprintf(msg, sizeof msg, "address 0x%02X, ID 0x%02X, magnitude %.2f g", addr, id, len);
    result("IMU", read && id == IMU_WHOAMI && len > 0.85f && len < 1.15f, msg);
}

static void test_sd(void)
{
    char msg[96];
    const char *path = "/sd/hwtest.tmp";
    const char *text = "joulelog hwtest";

    delay_ms(100);
    gpio_set_level(PIN_SD_ON, 0);
    delay_ms(100);

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    spi_bus_config_t bus = { .mosi_io_num = PIN_SD_CMD, .miso_io_num = PIN_SD_DATA0,
                             .sclk_io_num = PIN_SD_CLK, .quadwp_io_num = -1,
                             .quadhd_io_num = -1, .max_transfer_sz = 4096 };
    ESP_ERROR_CHECK(spi_bus_initialize(host.slot, &bus, SDSPI_DEFAULT_DMA));
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = PIN_SD_DATA3;
    slot.host_id = host.slot;
    // never format, the card may hold data
    esp_vfs_fat_sdmmc_mount_config_t mc = { .format_if_mount_failed = false, .max_files = 2 };
    sdmmc_card_t *card;
    esp_err_t err = esp_vfs_fat_sdspi_mount("/sd", &host, &slot, &mc, &card);
    if (err != ESP_OK) {
        snprintf(msg, sizeof msg, "not readable (%s), card inserted and FAT32?", esp_err_to_name(err));
        result("SD", false, msg);
    } else {
        bool ok = false;
        // do not overwrite an existing file of the same name
        FILE *f = fopen(path, "wx");
        if (f) {
            ok = fputs(text, f) >= 0;
            ok = fclose(f) == 0 && ok;
            char back[32] = { 0 };
            f = fopen(path, "r");
            ok = ok && f && fgets(back, sizeof back, f) && strcmp(back, text) == 0;
            if (f) fclose(f);
            unlink(path);
        }
        snprintf(msg, sizeof msg, "%llu MB, write/read %s",
                 (unsigned long long)card->csd.capacity * card->csd.sector_size / (1024 * 1024),
                 ok ? "ok" : "failed");
        result("SD", ok, msg);
        esp_vfs_fat_sdcard_unmount("/sd", card);
    }
    spi_bus_free(host.slot);
    gpio_reset_pin(PIN_SD_DATA3);
    output(PIN_SD_ON, 1, GPIO_MODE_OUTPUT);
}

// returns the next NMEA line with a valid checksum
static bool gnss_line(char *line, size_t size, int timeout_ms)
{
    static size_t n;
    int64_t end = esp_timer_get_time() + timeout_ms * 1000LL;
    while (esp_timer_get_time() < end) {
        char c;
        if (uart_read_bytes(GNSS_UART, &c, 1, pdMS_TO_TICKS(20)) != 1) continue;
        if (c == '$') n = 0;
        if (c != '\n') {
            if (c != '\r' && n < size - 1) line[n++] = c;
            continue;
        }
        line[n] = 0;
        n = 0;
        char *star = strchr(line, '*');
        if (line[0] != '$' || !star) continue;
        uint8_t sum = 0;
        for (char *p = line + 1; p < star; p++) sum ^= (uint8_t)*p;
        if (strtol(star + 1, NULL, 16) == sum) return true;
    }
    return false;
}

static void test_gnss(void)
{
    char msg[96], line[100];
    uart_config_t uc = { .baud_rate = 9600, .data_bits = UART_DATA_8_BITS,
                         .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
                         .source_clk = UART_SCLK_DEFAULT };
    ESP_ERROR_CHECK(uart_driver_install(GNSS_UART, 2048, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(GNSS_UART, &uc));
    gpio_set_level(PIN_GNSS_ON, 0);
    ESP_ERROR_CHECK(uart_set_pin(GNSS_UART, PIN_MCU_TO_GNSS, PIN_GNSS_TO_MCU, -1, -1));

    int count = 0;
    int64_t end = esp_timer_get_time() + 5000000;
    while (esp_timer_get_time() < end)
        if (gnss_line(line, sizeof line, 500) && ++count <= 3) printf("       %s\n", line);
    snprintf(msg, sizeof msg, "%d valid NMEA sentences in 5 s", count);
    result("GPS", count > 0, msg);
}

static void test_can(void)
{
    char msg[96];
    gpio_set_level(PIN_CAN_SHDN, 0);
    gpio_set_level(PIN_CAN_STB, 0);
    delay_ms(20);

    twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(PIN_CAN_TX, PIN_CAN_RX, TWAI_MODE_LISTEN_ONLY);
    twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
    twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    esp_err_t err = twai_driver_install(&g, &t, &f);
    if (err == ESP_OK) err = twai_start();
    if (err != ESP_OK) {
        result("CAN", false, esp_err_to_name(err));
    } else {
        int idle = gpio_get_level(PIN_CAN_RX);
        int frames = 0;
        twai_message_t m;
        int64_t end = esp_timer_get_time() + 3000000;
        while (esp_timer_get_time() < end)
            if (twai_receive(&m, pdMS_TO_TICKS(100)) == ESP_OK) frames++;
        twai_status_info_t s;
        twai_get_status_info(&s);
        snprintf(msg, sizeof msg, "RX %s, %d frames at 500 kbit/s, %lu bus errors",
                 idle || frames ? "high" : "stuck low?", frames, (unsigned long)s.bus_error_count);
        // without a car this only shows that RX is not stuck
        result("CAN", idle || frames, msg);
        twai_stop();
    }
    if (err == ESP_OK) twai_driver_uninstall();
    gpio_set_level(PIN_CAN_STB, 1);
    gpio_set_level(PIN_CAN_SHDN, 1);
}

static void monitor_loop(void)
{
    char line[100];
    int sats = 0, fix = 0, boot_old = 1, sw3_old = 1, tick = 0;
    printf("\ncontinuous mode, buttons SW2/SW3 are reported\n");
    for (;;) {
        if (gnss_line(line, sizeof line, 50) && strlen(line) > 6 && !strncmp(line + 3, "GGA", 3)) {
            // field 6: fix quality, field 7: satellites
            char *p = line;
            for (int field = 1; p && field <= 7; field++) {
                p = strchr(p, ',');
                if (!p) break;
                p++;
                if (field == 6) fix = atoi(p);
                if (field == 7) sats = atoi(p);
            }
        }
        int boot = gpio_get_level(PIN_BOOT);
        int sw3 = gpio_get_level(PIN_STATUS_LED);
        if (!boot && boot_old) printf("button SW2 (BOOT) pressed\n");
        if (!sw3 && sw3_old) printf("button SW3 pressed\n");
        boot_old = boot;
        sw3_old = sw3;

        if (++tick >= 20) {
            tick = 0;
            float g[3];
            printf("GPS fix=%d sat=%d", fix, sats);
            if (imu && imu_accel(g)) printf(" | a = %+.2f %+.2f %+.2f g", g[0], g[1], g[2]);
            printf("\n");
            // short flash as a sign of life, then release
            gpio_set_level(PIN_STATUS_LED, 0);
            delay_ms(30);
            gpio_set_level(PIN_STATUS_LED, 1);
            delay_ms(10);  // the capacitor on the pin charges slowly through 10k
        }
    }
}

void app_main(void)
{
    board_init();
    delay_ms(2000);
    printf("\n=== Teaky V5 hardware test ===\n");
    test_led_buzzer();
    test_imu();
    test_sd();
    test_gnss();
    test_can();
    printf("=== tests finished ===\n");
    monitor_loop();
}
