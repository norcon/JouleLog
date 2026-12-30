#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

#include "logfile.h"
#include "pins.h"
#include "record.h"

#define ROTATE_BYTES  (64ULL * 1024 * 1024)
#define MIN_FREE      (512ULL * 1024 * 1024)  // a tenth on small cards
#define STOP_FREE     (1024 * 1024)

static const char *TAG = "log";
static sdmmc_card_t *card;
static int fd = -1;
static char path[40];
static uint64_t bytes;

static void power(bool on)
{
    gpio_set_level(PIN_SD_ON, !on);
    gpio_set_direction(PIN_SD_ON, GPIO_MODE_OUTPUT);
}

static bool mount(bool format_unreadable)
{
    power(false);
    vTaskDelay(pdMS_TO_TICKS(100));
    power(true);
    vTaskDelay(pdMS_TO_TICKS(100));

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    spi_bus_config_t bus = { .mosi_io_num = PIN_SD_CMD, .miso_io_num = PIN_SD_DATA0,
                             .sclk_io_num = PIN_SD_CLK, .quadwp_io_num = -1,
                             .quadhd_io_num = -1, .max_transfer_sz = 8192 };
    if (spi_bus_initialize(host.slot, &bus, SDSPI_DEFAULT_DMA) != ESP_OK) {
        power(false);
        return false;
    }
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = PIN_SD_DATA3;
    slot.host_id = host.slot;
    // format only on explicit request, the card may hold data
    esp_vfs_fat_sdmmc_mount_config_t mc = { .format_if_mount_failed = format_unreadable, .max_files = 4,
                                            .allocation_unit_size = 32 * 1024 };
    esp_err_t err = esp_vfs_fat_sdspi_mount("/sd", &host, &slot, &mc, &card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "card not usable: %s", esp_err_to_name(err));
        card = NULL;
        spi_bus_free(host.slot);
        power(false);
        return false;
    }
    return true;
}

// numbers of our own logs: highest and oldest
static void scan(unsigned *newest, unsigned *oldest)
{
    *newest = 0;
    *oldest = 0;
    DIR *d = opendir(LOG_DIR);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        unsigned n;
        int end = 0;
        if (sscanf(e->d_name, "L%7u.JLG%n", &n, &end) != 1 || end != 12 || e->d_name[end]) continue;
        if (n > *newest) *newest = n;
        if (!*oldest || n < *oldest) *oldest = n;
    }
    closedir(d);
}

// deletes only our own logs, oldest first
static void make_room(void)
{
    uint64_t total, avail;
    while (esp_vfs_fat_info("/sd", &total, &avail) == ESP_OK
           && avail < (total / 10 < MIN_FREE ? total / 10 : MIN_FREE)) {
        unsigned newest, oldest;
        scan(&newest, &oldest);
        if (!oldest) return;
        char old[40];
        snprintf(old, sizeof old, LOG_DIR "/L%07u.JLG", oldest);
        ESP_LOGW(TAG, "card almost full, deleting %s", old);
        if (unlink(old)) return;
    }
}

static bool new_file(void)
{
    mkdir(LOG_DIR, 0777);
    make_room();
    uint64_t total, avail;
    if (esp_vfs_fat_info("/sd", &total, &avail) != ESP_OK || avail < STOP_FREE) {
        ESP_LOGE(TAG, "card full or not readable");
        return false;
    }
    unsigned newest, oldest;
    scan(&newest, &oldest);
    snprintf(path, sizeof path, LOG_DIR "/L%07u.JLG", newest + 1);
    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        ESP_LOGE(TAG, "%s: %s", path, strerror(errno));
        return false;
    }
    bytes = 8;
    if (write(fd, LOG_MAGIC, 8) != 8 || fsync(fd) != 0) {
        close(fd);
        fd = -1;
        unlink(path);
        return false;
    }
    return true;
}

bool logfile_open(void)
{
    if (!card && !mount(false)) return false;
    if (fd < 0 && !new_file()) {
        logfile_close();
        return false;
    }
    return true;
}

bool logfile_format(void)
{
    logfile_close();
    bool ok;
    if (mount(false)) {
        ok = esp_vfs_fat_sdcard_format("/sd", card) == ESP_OK;
    } else {
        ok = mount(true);  // unknown file system, e.g. exFAT
    }
    logfile_close();
    return ok;
}

bool logfile_write(const void *data, size_t len)
{
    if (fd < 0) return false;
    if (write(fd, data, len) != (ssize_t)len) return false;
    bytes += len;
    // rotate only at record boundaries
    if (bytes >= ROTATE_BYTES && (bytes - 8) % sizeof(record_t) == 0) {
        close(fd);
        fd = -1;
        return new_file();
    }
    return true;
}

bool logfile_sync(void) { return fd >= 0 && fsync(fd) == 0; }

void logfile_close(void)
{
    if (fd >= 0) close(fd);
    fd = -1;
    if (card) {
        int slot = card->host.slot;
        esp_vfs_fat_sdcard_unmount("/sd", card);
        spi_bus_free(slot);
        card = NULL;
    }
    gpio_reset_pin(PIN_SD_DATA3);
    power(false);
}

const char *logfile_path(void) { return path; }
uint64_t logfile_bytes(void) { return bytes; }
