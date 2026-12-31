#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "homenet.h"

static volatile bool wifi_up;
static volatile uint32_t address;

static void on_wifi(void *arg, esp_event_base_t base, int32_t event, void *data)
{
    if (base == IP_EVENT && event == IP_EVENT_STA_GOT_IP) {
        address = ((ip_event_got_ip_t *)data)->ip_info.ip.addr;
        wifi_up = true;
        printf("home Wi-Fi connected, page http://" IPSTR "/\n", IP2STR(&((ip_event_got_ip_t *)data)->ip_info.ip));
    } else if (base == WIFI_EVENT && event == WIFI_EVENT_STA_DISCONNECTED) {
        // once per reason, the retries would repeat it
        static uint8_t reported;
        uint8_t reason = ((wifi_event_sta_disconnected_t *)data)->reason;
        if (reason != reported) printf("home Wi-Fi not connected, reason %u\n", reason);
        reported = reason;
        wifi_up = false;
        address = 0;
    }
}

void homenet_prepare(const settings_t *c)
{
    esp_netif_create_default_wifi_sta();
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);
    // depending on the model, WPA3 routers require one or the other SAE method
    wifi_config_t cfg = { .sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH };
    // both fields may be full without a terminating zero
    memcpy(cfg.sta.ssid, c->ssid, strnlen(c->ssid, sizeof cfg.sta.ssid));
    memcpy(cfg.sta.password, c->pass, strnlen(c->pass, sizeof cfg.sta.password));
    if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK) printf("home Wi-Fi: invalid configuration\n");
}

void homenet_run(void)
{
    TickType_t tried = 0;
    int wait_s = 0;
    for (;;) {
        TickType_t now = xTaskGetTickCount();
        if (wifi_up) {
            wait_s = 5;
        } else if (now - tried >= pdMS_TO_TICKS(wait_s * 1000)) {
            // back off, every scan briefly disturbs our own AP
            esp_wifi_connect();
            tried = now;
            wait_s = wait_s < 5 ? 5 : (wait_s < 60 ? wait_s * 2 : 60);
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void homenet_ip(char *ip, size_t size)
{
    esp_ip4_addr_t a = { .addr = address };
    if (a.addr) snprintf(ip, size, IPSTR, IP2STR(&a));
    else ip[0] = 0;
}
