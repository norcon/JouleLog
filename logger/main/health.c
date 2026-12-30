#include "esp_attr.h"

#include "health.h"

#define MAGIC 0x7EA4B007u

// survives restarts and deep sleep, but not power loss
static RTC_NOINIT_ATTR uint32_t magic, total, in_a_row;
static esp_reset_reason_t reason;

void health_boot(void)
{
    reason = esp_reset_reason();
    if (magic != MAGIC || reason == ESP_RST_POWERON) {
        magic = MAGIC;
        total = in_a_row = 0;
    }
    if (reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT
        || reason == ESP_RST_WDT) {
        total++;
        in_a_row++;
    }
}

void health_stable(void) { in_a_row = 0; }
bool health_safe_mode(void) { return in_a_row >= 3; }
uint32_t health_crashes(void) { return total; }
esp_reset_reason_t health_reset_reason(void) { return reason; }
