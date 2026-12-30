#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "esp_timer.h"

#include "form.h"
#include "homenet.h"
#include "ota.h"
#include "password.h"
#include "settings.h"
#include "tesla.h"
#include "tripstore.h"
#include "web.h"

#define IDS  2048  // all 11 bit IDs
#define SEEN 512   // number of distinct IDs the page can show, a car bus has fewer

static uint16_t slot_of[IDS];  // 0: not seen yet, otherwise index into seen + 1
static uint16_t used;
static struct {
    uint32_t count;
    uint8_t len, data[8];
} seen[SEEN];
static web_state_t state;
static volatile bool restart_requested;
static volatile int format_state;  // 0 never, 1 running, 2 done, 3 failed
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

extern const char page_start[] asm("_binary_page_html_gz_start");
extern const char page_end[] asm("_binary_page_html_gz_end");

void stats_frame(uint32_t id, bool extended, const uint8_t *data, uint8_t len)
{
    if (extended || id >= IDS) return;  // only counts towards the total
    unsigned slot = slot_of[id];
    if (!slot) {
        if (used == SEEN) return;
        slot = slot_of[id] = ++used;
    }
    seen[slot - 1].len = len;
    memcpy(seen[slot - 1].data, data, len);
    seen[slot - 1].count++;
}

void web_snapshot(web_state_t *s)
{
    taskENTER_CRITICAL(&lock);
    *s = state;
    taskEXIT_CRITICAL(&lock);
}

void web_update(const web_state_t *s)
{
    taskENTER_CRITICAL(&lock);
    state = *s;
    taskEXIT_CRITICAL(&lock);
}

static esp_err_t page_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    return httpd_resp_send(req, page_start, page_end - page_start);
}

static esp_err_t status_get(httpd_req_t *req)
{
    char buf[2560];
    taskENTER_CRITICAL(&lock);
    const web_state_t st = state;
    taskEXIT_CRITICAL(&lock);
    const sensor_values_t *v = &st.sensors;
    httpd_resp_set_type(req, "application/json");
    int n = snprintf(buf, sizeof buf,
                     "{\"frames\":%" PRIu32 ",\"errors\":%" PRIu32 ",\"lost\":%" PRIu32
                     ",\"bits\":%" PRIu32 ",\"idle\":%d,\"sleepIn\":%d,\"card\":%s,\"file\":\"%s\""
                     ",\"fileBytes\":%llu,\"freeBytes\":%llu,\"uptime\":%" PRIu32
                     ",\"wake\":\"%s\",\"version\":\"%s\",\"chip\":%.0f"
                     ",\"sats\":%d,\"fix\":%d,\"valid\":%s,\"lat\":%.6f,\"lon\":%.6f"
                     ",\"kmh\":%.1f,\"time\":%" PRIu32 ",\"g\":",
                     st.frames, st.bus_errors, st.lost, st.bits, st.idle_s, st.sleep_in_s,
                     st.card ? "true" : "false", st.file,
                     (unsigned long long)st.file_bytes, (unsigned long long)st.free_bytes,
                     st.uptime_s, st.wake ? st.wake : "", st.version ? st.version : "", st.chip_c,
                     v->satellites, v->fix, v->valid ? "true" : "false", v->lat, v->lon,
                     v->kmh, v->unix_s);
    if (n > (int)sizeof buf - 400) return ESP_FAIL;  // room for the rest
    if (v->accel_ok)
        n += snprintf(buf + n, sizeof buf - n, "[%.2f,%.2f,%.2f]", v->g[0], v->g[1], v->g[2]);
    else
        n += snprintf(buf + n, sizeof buf - n, "null");
    n += snprintf(buf + n, sizeof buf - n,
                  ",\"crashes\":%" PRIu32 ",\"sdErrors\":%" PRIu32 ",\"canRestarts\":%" PRIu32
                  ",\"minHeap\":%" PRIu32 ",\"reset\":%d,\"paused\":%s,\"safe\":%s",
                  st.crashes, st.sd_errors, st.can_restarts, st.min_heap, st.reset_reason,
                  st.paused ? "true" : "false", st.safe_mode ? "true" : "false");
    char ip[16];
    bool mqtt = homenet_status(ip, sizeof ip);
    n += snprintf(buf + n, sizeof buf - n, ",\"homeIp\":\"%s\",\"mqtt\":%s,\"format\":%d", ip, mqtt ? "true" : "false", format_state);
    ota_status_t ota;
    ota_status(&ota);
    n += snprintf(buf + n, sizeof buf - n, ",\"ota\":%d,\"latest\":\"%s\",\"progress\":%d",
                  ota.state, ota.latest, ota.percent);
    n += snprintf(buf + n, sizeof buf - n, ",\"totalBytes\":%llu", (unsigned long long)st.total_bytes);
    n += snprintf(buf + n, sizeof buf - n,
                  ",\"heapFree\":%" PRIu32 ",\"heapTotal\":%" PRIu32 ",\"appBytes\":%" PRIu32
                  ",\"appSpace\":%" PRIu32 ",\"flashBytes\":%" PRIu32 ",\"cpu\":%.1f",
                  st.heap_free, st.heap_total, st.app_bytes, st.app_space, st.flash_bytes, st.cpu_percent);
    n += snprintf(buf + n, sizeof buf - n, ",\"tesla\":[");
    uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    for (int i = 0; i < T_COUNT; i++) {
        float value;
        if (tesla_get(i, ms, &value))
            n += snprintf(buf + n, sizeof buf - n, "%s%.3f", i ? "," : "", value);
        else
            n += snprintf(buf + n, sizeof buf - n, "%snull", i ? "," : "");
    }
    n += snprintf(buf + n, sizeof buf - n, "],\"ids\":[");
    // the ID list is the largest part and only needed for the CAN tab
    char query[16];
    bool list = httpd_req_get_url_query_str(req, query, sizeof query) == ESP_OK && !strcmp(query, "ids=1");
    const char *sep = "";
    for (int id = 0; list && id < IDS; id++) {
        unsigned slot = slot_of[id];
        if (!slot || !seen[slot - 1].count) continue;
        if (n > (int)sizeof buf - 64) {
            if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) return ESP_FAIL;
            n = 0;
        }
        n += snprintf(buf + n, sizeof buf - n, "%s[\"%03X\",%" PRIu32 ",\"", sep, id, seen[slot - 1].count);
        for (int i = 0; i < seen[slot - 1].len; i++)
            n += snprintf(buf + n, sizeof buf - n, "%02X", seen[slot - 1].data[i]);
        n += snprintf(buf + n, sizeof buf - n, "\"]");
        sep = ",";
    }
    n += snprintf(buf + n, sizeof buf - n, "]}");
    if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t trips_get(httpd_req_t *req)
{
    trip_t list[TRIPS_KEPT];
    int count = tripstore_list(list, TRIPS_KEPT);
    httpd_resp_set_type(req, "application/json");
    if (httpd_resp_send_chunk(req, "[", 1) != ESP_OK) return ESP_FAIL;
    for (int i = 0; i < count; i++) {
        const trip_t *t = &list[i];
        char row[200];
        int n = snprintf(row, sizeof row,
                         "%s{\"kind\":%d,\"start\":%" PRIu32 ",\"s\":%" PRIu32 ",\"km\":%.1f,"
                         "\"out\":%.2f,\"in\":%.2f,\"soc0\":%.0f,\"soc1\":%.0f}",
                         i ? "," : "", t->kind, t->start, t->seconds, t->km, t->kwh_out, t->kwh_in,
                         t->soc_start, t->soc_end);
        if (httpd_resp_send_chunk(req, row, n) != ESP_OK) return ESP_FAIL;
    }
    if (httpd_resp_send_chunk(req, "]", 1) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, NULL, 0);
}

// settings only via the device's own Wi-Fi, not from the home network
static bool from_own_ap(httpd_req_t *req)
{
    // without IPv6 both addresses are plain IPv4
    struct sockaddr_in addr;
    socklen_t len = sizeof addr;
    int fd = httpd_req_to_sockfd(req);
    if (getsockname(fd, (struct sockaddr *)&addr, &len) != 0 || addr.sin_addr.s_addr != inet_addr("192.168.4.1"))
        return false;
    // the peer must be in the AP network too, or a route from the home network would do
    len = sizeof addr;
    if (getpeername(fd, (struct sockaddr *)&addr, &len) != 0) return false;
    return (addr.sin_addr.s_addr & inet_addr("255.255.255.0")) == inet_addr("192.168.4.0");
}

static esp_err_t refuse(httpd_req_t *req)
{
    return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Only on the JouleLog Wi-Fi");
}

static esp_err_t config_get(httpd_req_t *req)
{
    if (!from_own_ap(req)) return refuse(req);
    settings_t c;
    settings_load(&c);
    char ssid[70], host[140], user[140], out[512];
    json_escape(ssid, sizeof ssid, c.ssid);
    json_escape(host, sizeof host, c.host);
    json_escape(user, sizeof user, c.user);
    // passwords are never returned
    snprintf(out, sizeof out,
             "{\"ssid\":\"%s\",\"host\":\"%s\",\"port\":%u,\"user\":\"%s\",\"hasPass\":%s,\"hasMqttPass\":%s}",
             ssid, host, (unsigned)c.port, user, c.pass[0] ? "true" : "false",
             c.mqtt_pass[0] ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, out);
}

static esp_err_t config_post(httpd_req_t *req)
{
    if (!from_own_ap(req)) return refuse(req);
    char body[700];
    if (req->content_len >= sizeof body)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Input too long");
    size_t got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n <= 0) return ESP_FAIL;
        got += n;
    }
    body[got] = 0;
    settings_t c;
    settings_load(&c);
    const char *error = settings_from_form(&c, body);
    // empty or missing: the password of our own Wi-Fi stays as it is
    char ap[65] = "";
    if (!error && strstr(body, "appass=") && !form_field(body, "appass", ap, sizeof ap))
        error = "Invalid JouleLog password";
    if (!error && ap[0] && !password_valid(ap)) error = "JouleLog password needs 8 to 63 characters";
    if (!error && !settings_save(&c)) error = "Saving failed";
    if (!error && ap[0] && !password_save(ap)) error = "Saving failed";
    if (error) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, error);
    httpd_resp_sendstr(req, "Saved, JouleLog is restarting");
    restart_requested = true;
    return ESP_OK;
}

static esp_err_t format_post(httpd_req_t *req)
{
    if (!from_own_ap(req)) return refuse(req);
    // the custom header keeps other web pages from triggering this
    char confirm[16];
    if (httpd_req_get_hdr_value_str(req, "X-JouleLog", confirm, sizeof confirm) != ESP_OK || strcmp(confirm, "format"))
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Confirmation missing");
    format_state = 1;
    return httpd_resp_sendstr(req, "Formatting started");
}

// the custom header keeps other web pages from triggering an update
static bool confirmed(httpd_req_t *req)
{
    char value[16];
    return httpd_req_get_hdr_value_str(req, "X-JouleLog", value, sizeof value) == ESP_OK && !strcmp(value, "update");
}

// from the home network too: the source is fixed, only our own releases can be installed
static esp_err_t ota_post(httpd_req_t *req)
{
    if (!confirmed(req)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Confirmation missing");
    bool install = req->user_ctx != NULL;
    if (!ota_start(install)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Update already running");
    return httpd_resp_sendstr(req, "Started");
}

// an uploaded file can be anything, so only via the device's own Wi-Fi
static esp_err_t upload_post(httpd_req_t *req)
{
    if (!from_own_ap(req)) return refuse(req);
    if (!confirmed(req)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Confirmation missing");
    const char *error = ota_upload(req);
    if (error) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, error);
    return httpd_resp_sendstr(req, "Installed, JouleLog is restarting");
}

#define TRY(call) do { esp_err_t e = (call); if (e != ESP_OK) { \
    printf("Wi-Fi off: %s (%s)\n", esp_err_to_name(e), #call); goto done; } } while (0)

static void start_task(void *arg)
{
    TRY(esp_netif_init());
    TRY(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    TRY(esp_wifi_init(&init));
    TRY(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    settings_t c;
    settings_load(&c);
    bool home = c.ssid[0];
    uint8_t mac[6];
    wifi_config_t cfg = { .ap = { .channel = 6, .max_connection = 2,
                                  .authmode = WIFI_AUTH_WPA2_PSK } };
    TRY(esp_wifi_set_mode(home ? WIFI_MODE_APSTA : WIFI_MODE_AP));
    TRY(esp_wifi_get_mac(WIFI_IF_AP, mac));
    cfg.ap.ssid_len = snprintf((char *)cfg.ap.ssid, sizeof cfg.ap.ssid, "joulelog-%02x%02x", mac[4], mac[5]);
    password_load((char *)cfg.ap.password, sizeof cfg.ap.password);
    TRY(esp_wifi_set_config(WIFI_IF_AP, &cfg));
    // set up the home network before starting; a failure there keeps our own AP
    if (home) homenet_prepare(&c);
    TRY(esp_wifi_start());

    httpd_handle_t server;
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 8192;
    hc.lru_purge_enable = true;
    hc.max_uri_handlers = 12;
    TRY(httpd_start(&server, &hc));
    const httpd_uri_t routes[] = {
        { .uri = "/", .method = HTTP_GET, .handler = page_get },
        { .uri = "/status", .method = HTTP_GET, .handler = status_get },
        { .uri = "/trips", .method = HTTP_GET, .handler = trips_get },
        { .uri = "/config", .method = HTTP_GET, .handler = config_get },
        { .uri = "/config", .method = HTTP_POST, .handler = config_post },
        { .uri = "/format", .method = HTTP_POST, .handler = format_post },
        { .uri = "/ota/check", .method = HTTP_POST, .handler = ota_post },
        { .uri = "/ota/install", .method = HTTP_POST, .handler = ota_post, .user_ctx = (void *)1 },
        { .uri = "/update", .method = HTTP_POST, .handler = upload_post },
    };
    for (size_t i = 0; i < sizeof routes / sizeof *routes; i++)
        TRY(httpd_register_uri_handler(server, &routes[i]));
    printf("Wi-Fi \"%s\", page http://192.168.4.1/\n", cfg.ap.ssid);

    if (home) homenet_run(&c, mac);  // does not return
done:
    vTaskDelete(NULL);
}

// in the background, so logging does not have to wait
void web_start(void)
{
    // without settings everything still works, just no home network
    settings_init();
    xTaskCreate(start_task, "webstart", 8192, NULL, 3, NULL);
}

bool web_restart_requested(void) { return restart_requested; }
bool web_format_requested(void) { return format_state == 1; }
void web_format_done(bool ok) { format_state = ok ? 2 : 3; }

void web_stop(void) { esp_wifi_stop(); }
