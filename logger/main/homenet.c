#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"

#include "ha.h"
#include "homenet.h"
#include "sensors.h"
#include "tesla.h"
#include "web.h"

static esp_mqtt_client_handle_t mqtt;
static volatile bool wifi_up, mqtt_up, announce;
static volatile uint32_t address;
static char id[16], status_topic[40];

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

static void on_mqtt(void *arg, esp_event_base_t base, int32_t event, void *data)
{
    if (event == MQTT_EVENT_CONNECTED) {
        mqtt_up = true;
        announce = true;
    } else if (event == MQTT_EVENT_DISCONNECTED) {
        mqtt_up = false;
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

static void send(const char *topic, const char *json, int retain)
{
    // queued, does not block on the network
    esp_mqtt_client_enqueue(mqtt, topic, json, 0, 0, retain, true);
}

static void publish_discovery(void)
{
    char topic[96], json[768];
    for (int i = 0; i < HA_SENSORS; i++) {
        ha_config(topic, sizeof topic, json, sizeof json, i, id);
        send(topic, json, 1);
    }
    snprintf(topic, sizeof topic, "homeassistant/binary_sensor/%s/online/config", id);
    snprintf(json, sizeof json,
             "{\"name\":\"Online\",\"unique_id\":\"%s_online\",\"state_topic\":\"%s\",\"payload_on\":\"online\","
             "\"payload_off\":\"offline\",\"device_class\":\"connectivity\",\"device\":{\"identifiers\":[\"%s\"],\"name\":\"JouleLog\"}}",
             id, status_topic, id);
    send(topic, json, 1);
    snprintf(topic, sizeof topic, "homeassistant/device_tracker/%s/position/config", id);
    snprintf(json, sizeof json,
             "{\"name\":\"Position\",\"unique_id\":\"%s_position\",\"json_attributes_topic\":\"joulelog/%s/position\","
             "\"source_type\":\"gps\",\"device\":{\"identifiers\":[\"%s\"],\"name\":\"JouleLog\"}}",
             id, id, id);
    send(topic, json, 1);
    send(status_topic, "online", 1);
}

static void publish_values(void)
{
    static bool known[T_COUNT];
    static float last[T_COUNT];
    uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    bool any = false;
    for (int i = 0; i < T_COUNT; i++) {
        float v;
        if (tesla_get(i, ms, &v)) {
            last[i] = v;
            known[i] = true;
        }
        any |= known[i];
    }
    char topic[64], json[2048];
    if (any) {
        ha_state(json, sizeof json, known, last);
        snprintf(topic, sizeof topic, "joulelog/%s/state", id);
        send(topic, json, 1);
    }
    sensor_values_t v;
    sensors_get(&v);
    if (v.valid) {
        snprintf(json, sizeof json, "{\"latitude\":%.6f,\"longitude\":%.6f,\"gps_accuracy\":10}", v.lat, v.lon);
        snprintf(topic, sizeof topic, "joulelog/%s/position", id);
        send(topic, json, 1);
    }
}

void homenet_run(const settings_t *c, const uint8_t *mac)
{
    static settings_t cfg;  // the MQTT client keeps the pointers
    cfg = *c;
    snprintf(id, sizeof id, "joulelog_%02x%02x%02x", mac[3], mac[4], mac[5]);
    snprintf(status_topic, sizeof status_topic, "joulelog/%s/status", id);

    TickType_t tried = 0, sent = 0;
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
        if (wifi_up && !mqtt && cfg.host[0]) {
            esp_mqtt_client_config_t mc = {
                .broker.address = { .hostname = cfg.host, .port = cfg.port, .transport = MQTT_TRANSPORT_OVER_TCP },
                .credentials = { .username = cfg.user[0] ? cfg.user : NULL, .client_id = id,
                                 .authentication.password = cfg.mqtt_pass[0] ? cfg.mqtt_pass : NULL },
                .session.last_will = { .topic = status_topic, .msg = "offline", .retain = 1 },
                .buffer.size = 3072,
                .outbox.limit = 48 * 1024,
                .network.timeout_ms = 3000,  // does not block until the watchdog fires when going to sleep
            };
            mqtt = esp_mqtt_client_init(&mc);
            if (mqtt) {
                esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, on_mqtt, NULL);
                if (esp_mqtt_client_start(mqtt) != ESP_OK) {
                    esp_mqtt_client_destroy(mqtt);
                    mqtt = NULL;
                }
            }
        }
        if (mqtt_up && announce) {
            announce = false;
            publish_discovery();
            sent = 0;
        }
        if (mqtt_up && (!sent || now - sent >= pdMS_TO_TICKS(10000))) {
            publish_values();
            sent = now;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

bool homenet_status(char *ip, size_t size)
{
    esp_ip4_addr_t a = { .addr = address };
    if (a.addr) snprintf(ip, size, IPSTR, IP2STR(&a));
    else ip[0] = 0;
    return mqtt_up;
}

void homenet_offline(void)
{
    if (!mqtt_up) return;
    esp_mqtt_client_publish(mqtt, status_topic, "offline", 0, 0, 1);
    vTaskDelay(pdMS_TO_TICKS(200));
}
