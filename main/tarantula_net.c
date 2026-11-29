#include "tarantula_net.h"
#include "tarantula_storage.h"
#include "tarantula_wifi_list.h"

#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "tarantula_net";
static const char *PORTAL_AP_SSID = "Tarantula-Nest";

#define NET_HTTP_MAX_BODY   1024
#define SCAN_AP_MAX         12
#define WIFI_GOT_IP_BIT     BIT0
#define WIFI_FAIL_BIT       BIT1

typedef enum {
    NET_CMD_SYNC = 1,
    NET_CMD_PORTAL_START,
    NET_CMD_PORTAL_STOP,
    NET_CMD_PORTAL_RECONNECT,
    NET_CMD_PORTAL_CLEAR,
    NET_CMD_PORTAL_SCAN,
    NET_CMD_PORTAL_CONNECT_MRU,
} net_cmd_t;

static QueueHandle_t s_cmd_q;
static SemaphoreHandle_t s_mutex;
static EventGroupHandle_t s_wifi_eg;
static tarantula_net_status_t s_status;

static bool s_netif_ready;
static bool s_event_loop_ready;

/* Runtime Wi-Fi & SoftAP Captive Portal ownership */
static esp_netif_t *s_sta_netif;
static esp_netif_t *s_ap_netif;
static esp_event_handler_instance_t s_wifi_handler;
static esp_event_handler_instance_t s_ip_handler;
static wifi_config_t s_sta_config;
static bool s_wifi_initialized;
static bool s_wifi_started;
static bool s_wifi_handler_registered;
static bool s_ip_handler_registered;

static volatile bool s_portal_active;
static volatile bool s_dns_running;
static SemaphoreHandle_t s_dns_done;
static httpd_handle_t s_httpd;
static bool s_wifi_connecting;
static bool s_wifi_got_ip;
static uint8_t s_ap_clients;

static tarantula_scan_ap_t s_scan_aps[SCAN_AP_MAX];
static size_t s_scan_count;

static void status_lock(void)
{
    if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY);
}

static void status_unlock(void)
{
    if (s_mutex) xSemaphoreGive(s_mutex);
}

static void send_cmd(net_cmd_t cmd)
{
    if (!s_cmd_q) return;
    uint8_t c = (uint8_t)cmd;
    (void)xQueueSend(s_cmd_q, &c, 0);
}

static void refresh_saved_summary(void)
{
    tarantula_wifi_list_t list;
    tarantula_storage_load_wifi_list(&list);
    status_lock();
    s_status.saved_wifi_count = list.count;
    s_status.has_saved_wifi = (list.count > 0u);
    if (list.count > 0u && s_status.ssid[0] == '\0') {
        snprintf(s_status.ssid, sizeof(s_status.ssid), "%.32s", list.items[0].ssid);
    } else if (list.count == 0u) {
        s_status.ssid[0] = '\0';
        s_status.ip[0] = '\0';
    }
    status_unlock();
    memset(&list, 0, sizeof(list));
}

static esp_err_t ensure_network_services(void)
{
    esp_err_t err = tarantula_storage_init();
    if (err != ESP_OK) return err;
    if (!s_netif_ready) {
        err = esp_netif_init();
        if (err != ESP_OK) return err;
        s_netif_ready = true;
    }
    if (!s_event_loop_ready) {
        err = esp_event_loop_create_default();
        if (err != ESP_OK) return err;
        s_event_loop_ready = true;
    }
    return ESP_OK;
}

static void wifi_event_cb(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    if (id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
        ESP_LOGW(TAG, "Wi-Fi 断开, reason=%u", ev->reason);
        s_wifi_connecting = false;
        s_wifi_got_ip = false;
        if (s_portal_active) {
            status_lock();
            s_status.ip[0] = '\0';
            s_status.blufi_state = (s_ap_clients > 0u) ? NET_BLUFI_BLE_CONNECTED : NET_BLUFI_ADVERTISING;
            snprintf(s_status.status_text, sizeof(s_status.status_text),
                     "连接失败(码%u)，请核对2.4G密码", (unsigned)ev->reason);
            status_unlock();
        } else if (s_wifi_eg) {
            xEventGroupSetBits(s_wifi_eg, WIFI_FAIL_BIT);
        }
    } else if (id == WIFI_EVENT_AP_STACONNECTED) {
        s_ap_clients++;
        if (s_portal_active && !s_wifi_got_ip && !s_wifi_connecting) {
            status_lock();
            s_status.blufi_state = NET_BLUFI_BLE_CONNECTED;
            snprintf(s_status.status_text, sizeof(s_status.status_text),
                     "手机已连热点，请打开 192.168.4.1");
            status_unlock();
        }
    } else if (id == WIFI_EVENT_AP_STADISCONNECTED) {
        if (s_ap_clients > 0u) s_ap_clients--;
        if (s_portal_active && s_ap_clients == 0u && !s_wifi_got_ip && !s_wifi_connecting) {
            status_lock();
            s_status.blufi_state = NET_BLUFI_ADVERTISING;
            snprintf(s_status.status_text, sizeof(s_status.status_text),
                     "热点 %s 就绪", PORTAL_AP_SSID);
            status_unlock();
        }
    }
}

static void ip_event_cb(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    if (id != IP_EVENT_STA_GOT_IP) return;
    ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
    s_wifi_connecting = false;
    s_wifi_got_ip = true;

    status_lock();
    snprintf(s_status.ip, sizeof(s_status.ip), IPSTR, IP2STR(&ev->ip_info.ip));
    snprintf(s_status.ssid, sizeof(s_status.ssid), "%.32s", (const char *)s_sta_config.sta.ssid);
    if (s_portal_active) {
        s_status.blufi_state = NET_BLUFI_WIFI_CONNECTED;
        snprintf(s_status.status_text, sizeof(s_status.status_text),
                 "已联网 %s", s_status.ip);
    }
    status_unlock();

    if (!s_portal_active && s_wifi_eg) {
        xEventGroupSetBits(s_wifi_eg, WIFI_GOT_IP_BIT);
    }
}

static void wifi_teardown(void)
{
    if (s_wifi_started) {
        esp_wifi_scan_stop();
        esp_wifi_disconnect();
        esp_wifi_stop();
        s_wifi_started = false;
    }
    if (s_ip_handler_registered) {
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_handler);
        s_ip_handler_registered = false;
    }
    if (s_wifi_handler_registered) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_handler);
        s_wifi_handler_registered = false;
    }
    if (s_wifi_initialized) {
        esp_wifi_deinit();
        s_wifi_initialized = false;
    }
    if (s_sta_netif) {
        esp_netif_destroy_default_wifi(s_sta_netif);
        s_sta_netif = NULL;
    }
    if (s_ap_netif) {
        esp_netif_destroy_default_wifi(s_ap_netif);
        s_ap_netif = NULL;
    }
    memset(&s_sta_config, 0, sizeof(s_sta_config));
    s_wifi_connecting = false;
    s_wifi_got_ip = false;
    s_ap_clients = 0u;
}

static esp_err_t wifi_setup_common(bool enable_ap)
{
    esp_err_t err = ensure_network_services();
    if (err != ESP_OK) return err;

    s_sta_netif = esp_netif_create_default_wifi_sta();
    if (!s_sta_netif) return ESP_ERR_NO_MEM;
    if (enable_ap) {
        s_ap_netif = esp_netif_create_default_wifi_ap();
        if (!s_ap_netif) return ESP_ERR_NO_MEM;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) return err;
    s_wifi_initialized = true;

    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_cb, NULL, &s_wifi_handler);
    if (err != ESP_OK) return err;
    s_wifi_handler_registered = true;

    err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, ip_event_cb, NULL, &s_ip_handler);
    if (err != ESP_OK) return err;
    s_ip_handler_registered = true;

    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) return err;

    if (enable_ap) {
        err = esp_wifi_set_mode(WIFI_MODE_APSTA);
        if (err != ESP_OK) return err;

        wifi_config_t ap_cfg = { 0 };
        size_t slen = strlen(PORTAL_AP_SSID);
        memcpy(ap_cfg.ap.ssid, PORTAL_AP_SSID, slen);
        ap_cfg.ap.ssid_len = (uint8_t)slen;
        ap_cfg.ap.channel = 6;
        ap_cfg.ap.max_connection = 2;
        ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
        err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
        if (err != ESP_OK) return err;
    } else {
        err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err != ESP_OK) return err;
    }

    err = esp_wifi_start();
    if (err == ESP_OK) s_wifi_started = true;
    return err;
}

static void run_ap_scan_locked(void)
{
    if (!s_wifi_started) return;
    if (s_wifi_connecting) {
        esp_wifi_disconnect();
        s_wifi_connecting = false;
        vTaskDelay(pdMS_TO_TICKS(150));
    }

    wifi_scan_config_t sc = { 0 };
    sc.show_hidden = false;
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) {
        return;
    }

    uint16_t ap_num = 16;
    wifi_ap_record_t *recs = calloc(ap_num, sizeof(wifi_ap_record_t));
    if (!recs) return;

    if (esp_wifi_scan_get_ap_records(&ap_num, recs) == ESP_OK) {
        status_lock();
        s_scan_count = 0u;
        for (uint16_t i = 0; i < ap_num && s_scan_count < SCAN_AP_MAX; ++i) {
            if (recs[i].ssid[0] == '\0') continue;
            /* Deduplicate SSIDs (keep strongest RSSI since IDF returns RSSI-sorted) */
            bool dup = false;
            for (size_t j = 0; j < s_scan_count; ++j) {
                if (strcmp(s_scan_aps[j].ssid, (const char *)recs[i].ssid) == 0) {
                    dup = true;
                    break;
                }
            }
            if (dup) continue;
            snprintf(s_scan_aps[s_scan_count].ssid, sizeof(s_scan_aps[s_scan_count].ssid),
                     "%.32s", (const char *)recs[i].ssid);
            s_scan_aps[s_scan_count].rssi = recs[i].rssi;
            s_scan_count++;
        }
        status_unlock();
    }
    free(recs);
}

static void start_sta_connect_cred(const char *ssid, const char *password)
{
    if (!s_wifi_started || !ssid || ssid[0] == '\0') return;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(80));

    memset(&s_sta_config, 0, sizeof(s_sta_config));
    size_t sl = strnlen(ssid, sizeof(s_sta_config.sta.ssid) - 1u);
    size_t pl = password ? strnlen(password, sizeof(s_sta_config.sta.password) - 1u) : 0u;
    memcpy(s_sta_config.sta.ssid, ssid, sl);
    s_sta_config.sta.ssid[sl] = '\0';
    if (pl > 0u) {
        memcpy(s_sta_config.sta.password, password, pl);
        s_sta_config.sta.password[pl] = '\0';
    }
    s_sta_config.sta.threshold.authmode = (pl > 0u) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    s_sta_config.sta.pmf_cfg.capable = true;
    s_sta_config.sta.pmf_cfg.required = false;

    s_wifi_got_ip = false;
    s_wifi_connecting = true;
    status_lock();
    snprintf(s_status.ssid, sizeof(s_status.ssid), "%.32s", ssid);
    s_status.ip[0] = '\0';
    if (s_portal_active) {
        s_status.blufi_state = NET_BLUFI_WIFI_CONNECTING;
        snprintf(s_status.status_text, sizeof(s_status.status_text), "正在连接 %s...", ssid);
    }
    status_unlock();

    if (esp_wifi_set_config(WIFI_IF_STA, &s_sta_config) != ESP_OK || esp_wifi_connect() != ESP_OK) {
        s_wifi_connecting = false;
        if (s_portal_active) {
            status_lock();
            s_status.blufi_state = NET_BLUFI_FAILED;
            snprintf(s_status.status_text, sizeof(s_status.status_text), "启动 Wi-Fi 连接失败");
            status_unlock();
        }
    }
}

/* ---------------- Captive Portal DNS Server (UDP 53 -> 192.168.4.1) ---------------- */
static void dns_portal_task(void *arg)
{
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        if (s_dns_done) xSemaphoreGive(s_dns_done);
        vTaskDelete(NULL);
        return;
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct timeval tv = { .tv_sec = 0, .tv_usec = 250000 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in bind_addr = { 0 };
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons(53);
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) == 0) {
        uint8_t buf[256];
        while (s_dns_running) {
            struct sockaddr_in client = { 0 };
            socklen_t clen = sizeof(client);
            int n = recvfrom(sock, buf, sizeof(buf) - 16, 0, (struct sockaddr *)&client, &clen);
            if (n < 12) continue;

            /* Build minimal RFC1035 A-record answer pointing to 192.168.4.1 */
            buf[2] = 0x81; /* QR=1, RD=1 */
            buf[3] = 0x80; /* RA=1, NOERROR */
            buf[6] = 0x00; buf[7] = 0x01; /* ANCOUNT = 1 */
            buf[8] = 0x00; buf[9] = 0x00;
            buf[10] = 0x00; buf[11] = 0x00;

            static const uint8_t ans[16] = {
                0xC0, 0x0C,             /* Pointer to query name */
                0x00, 0x01,             /* TYPE = A */
                0x00, 0x01,             /* CLASS = IN */
                0x00, 0x00, 0x00, 0x3C, /* TTL = 60s */
                0x00, 0x04,             /* RDLENGTH = 4 */
                192, 168, 4, 1,         /* 192.168.4.1 */
            };
            if (n + (int)sizeof(ans) <= (int)sizeof(buf)) {
                memcpy(buf + n, ans, sizeof(ans));
                (void)sendto(sock, buf, (size_t)n + sizeof(ans), 0,
                             (struct sockaddr *)&client, clen);
            }
        }
    }

    close(sock);
    if (s_dns_done) xSemaphoreGive(s_dns_done);
    vTaskDelete(NULL);
}

/* ---------------- SoftAP Captive Portal HTTP Server (192.168.4.1) ---------------- */
static void html_escape(const char *src, char *dst, size_t dst_size)
{
    size_t out = 0u;
    if (!dst || dst_size == 0u) return;
    for (size_t i = 0u; src && src[i] != '\0' && out + 7u < dst_size; ++i) {
        char c = src[i];
        if (c == '&') { memcpy(dst + out, "&amp;", 5); out += 5; }
        else if (c == '<') { memcpy(dst + out, "&lt;", 4); out += 4; }
        else if (c == '>') { memcpy(dst + out, "&gt;", 4); out += 4; }
        else if (c == '"') { memcpy(dst + out, "&quot;", 6); out += 6; }
        else if (c == '\'') { memcpy(dst + out, "&#39;", 5); out += 5; }
        else dst[out++] = c;
    }
    dst[out] = '\0';
}

static bool extract_form_field(const char *body, const char *key, char *out, size_t out_size)
{
    if (!body || !key || !out || out_size == 0u) return false;
    out[0] = '\0';
    size_t klen = strlen(key);
    const char *p = body;
    while (*p) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            const char *v = p + klen + 1;
            const char *end = strchr(v, '&');
            size_t raw_len = end ? (size_t)(end - v) : strlen(v);
            char raw[196];
            if (raw_len >= sizeof(raw)) raw_len = sizeof(raw) - 1u;
            memcpy(raw, v, raw_len);
            raw[raw_len] = '\0';
            tarantula_url_decode(raw, out, out_size);
            return true;
        }
        const char *next = strchr(p, '&');
        if (!next) break;
        p = next + 1;
    }
    return false;
}

static esp_err_t http_redirect_root(httpd_req_t *req)
{
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t portal_root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    tarantula_net_status_t st;
    tarantula_net_get_status(&st);

    tarantula_wifi_list_t list;
    tarantula_storage_load_wifi_list(&list);

    tarantula_scan_ap_t aps[SCAN_AP_MAX];
    size_t ap_cnt = 0u;
    status_lock();
    ap_cnt = s_scan_count;
    if (ap_cnt > SCAN_AP_MAX) ap_cnt = SCAN_AP_MAX;
    memcpy(aps, s_scan_aps, ap_cnt * sizeof(aps[0]));
    status_unlock();

    httpd_resp_sendstr_chunk(req,
        "<!doctype html><html><head><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>毛足蛛 Wi-Fi 配网</title><style>"
        "body{font-family:-apple-system,sans-serif;background:#F8F2E6;color:#4A382C;margin:0;padding:16px}"
        ".card{background:#FFFCF6;border:1.5px solid #BCA68E;border-radius:14px;padding:14px;margin-bottom:12px}"
        "h2{margin:0 0 6px;font-size:18px}h3{margin:0 0 8px;font-size:15px}"
        ".sub{color:#806C5C;font-size:13px;margin:0 0 8px}"
        ".st{background:#ECF4E8;border:1px solid #6C9E72;color:#44704A;padding:8px 10px;border-radius:10px;font-size:13px}"
        "input{width:100%;box-sizing:border-box;padding:10px;margin:6px 0 10px;border:1px solid #BCA68E;border-radius:10px;font-size:15px}"
        "button,.btn{background:#DA763E;color:#fff;border:0;border-radius:10px;padding:10px 14px;font-size:15px;cursor:pointer;text-decoration:none;display:inline-block}"
        ".btn2{background:#6C9E72;font-size:13px;padding:6px 10px}.del{background:#B86452;font-size:12px;padding:4px 10px}"
        ".ap{display:inline-block;background:#F4EADC;border:1px solid #BCA68E;border-radius:16px;padding:5px 10px;margin:4px 4px 0 0;font-size:13px;cursor:pointer}"
        ".row{display:flex;justify-content:space-between;align-items:center;padding:6px 0;border-bottom:1px dashed #E6DAC8}"
        "</style></head><body><div class=card><h2>《毛足蛛 · 丝绒小窝》Wi-Fi 配网</h2>"
        "<p class=sub>仅支持 2.4GHz Wi-Fi · 最多记住 5 组，家里/办公室自动切换</p>");

    char esc[192];
    char line[608];
    html_escape(st.status_text[0] ? st.status_text : "热点配网就绪", esc, sizeof(esc));
    snprintf(line, sizeof(line), "<div class=st>当前状态：%s%s%s</div></div>",
             esc, st.ip[0] ? " · IP: " : "", st.ip);
    httpd_resp_sendstr_chunk(req, line);

    /* Form card */
    httpd_resp_sendstr_chunk(req,
        "<div class=card><h3>添加 / 连接 2.4G Wi-Fi</h3>"
        "<form method=POST action=/save>"
        "<label>Wi-Fi 名称 (SSID)</label><input id=s name=ssid required maxlength=32 placeholder='点下方列表或手动输入'>"
        "<label>Wi-Fi 密码</label><input name=pass type=password maxlength=64 placeholder='无密码可留空'>"
        "<button type=submit style='width:100%'>保存并测试连接</button></form></div>");

    /* Nearby 2.4G APs card */
    httpd_resp_sendstr_chunk(req,
        "<div class=card><div style='display:flex;justify-content:space-between;align-items:center'>"
        "<h3 style='margin:0'>附近 2.4G Wi-Fi</h3><a class='btn btn2' href=/scan>刷新扫描</a></div><div>");
    if (ap_cnt == 0u) {
        httpd_resp_sendstr_chunk(req, "<p class=sub>暂无扫描结果，请点右上角刷新</p>");
    } else {
        for (size_t i = 0; i < ap_cnt; ++i) {
            html_escape(aps[i].ssid, esc, sizeof(esc));
            snprintf(line, sizeof(line),
                     "<span class=ap onclick=\"document.getElementById('s').value=this.dataset.s\" data-s=\"%s\">%s (%d)</span>",
                     esc, esc, (int)aps[i].rssi);
            httpd_resp_sendstr_chunk(req, line);
        }
    }
    httpd_resp_sendstr_chunk(req, "</div></div>");

    /* Saved Wi-Fi list (up to 5, never prints passwords!) */
    snprintf(line, sizeof(line), "<div class=card><h3>已记住的 Wi-Fi (%u/5)</h3>", (unsigned)list.count);
    httpd_resp_sendstr_chunk(req, line);
    if (list.count == 0u) {
        httpd_resp_sendstr_chunk(req, "<p class=sub>尚未保存任何 Wi-Fi</p>");
    } else {
        for (uint8_t i = 0; i < list.count; ++i) {
            html_escape(list.items[i].ssid, esc, sizeof(esc));
            snprintf(line, sizeof(line),
                     "<div class=row><span>%u. %s</span>"
                     "<form method=POST action=/del style='margin:0'>"
                     "<input type=hidden name=ssid value=\"%s\">"
                     "<button class=del type=submit>删除</button></form></div>",
                     (unsigned)(i + 1u), esc, esc);
            httpd_resp_sendstr_chunk(req, line);
        }
    }
    memset(&list, 0, sizeof(list));
    httpd_resp_sendstr_chunk(req,
        "<p class=sub style='margin-top:8px'>配网完成后，在设备上「长按确定键」退出热点并立即同步时间与天气。</p>"
        "</div></body></html>");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t portal_save_post_handler(httpd_req_t *req)
{
    char body[256] = { 0 };
    int total = req->content_len;
    if (total <= 0 || total >= (int)sizeof(body)) {
        return http_redirect_root(req);
    }
    int r = httpd_req_recv(req, body, (size_t)total);
    if (r <= 0) return http_redirect_root(req);
    body[r] = '\0';

    char ssid[33] = { 0 };
    char pass[65] = { 0 };
    if (extract_form_field(body, "ssid", ssid, sizeof(ssid)) && ssid[0] != '\0') {
        extract_form_field(body, "pass", pass, sizeof(pass));
        tarantula_storage_save_wifi(ssid, pass);
        refresh_saved_summary();
        send_cmd(NET_CMD_PORTAL_CONNECT_MRU);
    }
    memset(pass, 0, sizeof(pass));
    memset(body, 0, sizeof(body));
    return http_redirect_root(req);
}

static esp_err_t portal_del_post_handler(httpd_req_t *req)
{
    char body[128] = { 0 };
    int total = req->content_len;
    if (total > 0 && total < (int)sizeof(body)) {
        int r = httpd_req_recv(req, body, (size_t)total);
        if (r > 0) {
            body[r] = '\0';
            char ssid[33] = { 0 };
            if (extract_form_field(body, "ssid", ssid, sizeof(ssid)) && ssid[0] != '\0') {
                tarantula_wifi_list_t list;
                tarantula_storage_load_wifi_list(&list);
                if (tarantula_wifi_list_remove(&list, ssid)) {
                    tarantula_storage_save_wifi_list(&list);
                }
                memset(&list, 0, sizeof(list));
                refresh_saved_summary();
            }
        }
    }
    return http_redirect_root(req);
}

static esp_err_t portal_scan_get_handler(httpd_req_t *req)
{
    send_cmd(NET_CMD_PORTAL_SCAN);
    vTaskDelay(pdMS_TO_TICKS(150));
    return http_redirect_root(req);
}

static esp_err_t portal_404_handler(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, "Redirecting to Wi-Fi setup...", HTTPD_RESP_USE_STRLEN);
}

static void portal_stop_all(void)
{
    s_portal_active = false;
    if (s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
    if (s_dns_running) {
        s_dns_running = false;
        if (s_dns_done) {
            xSemaphoreTake(s_dns_done, pdMS_TO_TICKS(1500));
        }
    }
    if (s_dns_done) {
        vSemaphoreDelete(s_dns_done);
        s_dns_done = NULL;
    }
    wifi_teardown();
    status_lock();
    s_status.blufi_state = NET_BLUFI_OFF;
    status_unlock();
    refresh_saved_summary();
}

static void portal_start_all(void)
{
    if (s_portal_active) return;
    s_portal_active = true;
    status_lock();
    s_status.blufi_state = NET_BLUFI_STARTING;
    snprintf(s_status.status_text, sizeof(s_status.status_text), "正在开启配网热点...");
    status_unlock();

    ESP_LOGI(TAG, "SoftAP portal starting (free_heap=%lu largest=%lu)",
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

    esp_err_t err = wifi_setup_common(true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SoftAP Wi-Fi setup failed: %s", esp_err_to_name(err));
        portal_stop_all();
        status_lock();
        s_status.blufi_state = NET_BLUFI_FAILED;
        snprintf(s_status.status_text, sizeof(s_status.status_text), "热点启动失败(%d)", (int)err);
        status_unlock();
        return;
    }

    /* Initial 2.4G scan before connecting STA */
    run_ap_scan_locked();

    /* Start Captive Portal DNS server */
    s_dns_done = xSemaphoreCreateBinary();
    s_dns_running = true;
    if (!s_dns_done || xTaskCreate(dns_portal_task, "portal_dns", 3072, NULL, 4, NULL) != pdPASS) {
        s_dns_running = false;
    }

    /* Start HTTP server on port 80 */
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 5632;
    err = httpd_start(&s_httpd, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTPD start failed: %s", esp_err_to_name(err));
        portal_stop_all();
        status_lock();
        s_status.blufi_state = NET_BLUFI_FAILED;
        snprintf(s_status.status_text, sizeof(s_status.status_text), "网页服务失败(%d)", (int)err);
        status_unlock();
        return;
    }

    static const httpd_uri_t u_root = { .uri = "/",     .method = HTTP_GET,  .handler = portal_root_get_handler };
    static const httpd_uri_t u_save = { .uri = "/save", .method = HTTP_POST, .handler = portal_save_post_handler };
    static const httpd_uri_t u_del  = { .uri = "/del",  .method = HTTP_POST, .handler = portal_del_post_handler };
    static const httpd_uri_t u_scan = { .uri = "/scan", .method = HTTP_GET,  .handler = portal_scan_get_handler };
    httpd_register_uri_handler(s_httpd, &u_root);
    httpd_register_uri_handler(s_httpd, &u_save);
    httpd_register_uri_handler(s_httpd, &u_del);
    httpd_register_uri_handler(s_httpd, &u_scan);
    httpd_register_err_handler(s_httpd, HTTPD_404_NOT_FOUND, portal_404_handler);

    refresh_saved_summary();
    status_lock();
    s_status.blufi_state = NET_BLUFI_ADVERTISING;
    snprintf(s_status.status_text, sizeof(s_status.status_text), "热点 %s 已开启", PORTAL_AP_SSID);
    status_unlock();

    ESP_LOGI(TAG, "SoftAP portal ready: SSID=%s IP=192.168.4.1 (free_heap=%lu)",
             PORTAL_AP_SSID, (unsigned long)esp_get_free_heap_size());
}

/* ---------------- Lightweight Plain HTTP Weather & SNTP Sync ---------------- */
static int http_get_bounded(const char *url, char *buf, size_t max_len)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 4500,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return -1;

    int total = -1;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        int content_len = esp_http_client_fetch_headers(client);
        int status = esp_http_client_get_status_code(client);
        if (status == 200 && content_len <= (int)max_len * 2) {
            int pos = 0;
            while (pos < (int)max_len - 1) {
                int r = esp_http_client_read(client, buf + pos, (int)max_len - 1 - pos);
                if (r <= 0) break;
                pos += r;
            }
            buf[pos] = '\0';
            total = pos;
        }
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return total;
}

static bool extract_json_float(const char *json, const char *key, float *out_val)
{
    const char *p = strstr(json, key);
    if (!p) return false;
    p += strlen(key);
    while (*p == ' ' || *p == ':' || *p == '\"') p++;
    char *end = NULL;
    float v = strtof(p, &end);
    if (end == p) return false;
    *out_val = v;
    return true;
}

static weather_kind_t wmo_to_weather(int code)
{
    if (code < 0 || code <= 1) return WEATHER_CLEAR;
    if (code <= 3) return WEATHER_CLOUDY;
    if (code == 45 || code == 48) return WEATHER_FOG;
    if (code >= 51 && code <= 57) return WEATHER_DRIZZLE;
    if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return WEATHER_RAIN;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return WEATHER_SNOW;
    if (code >= 95 && code <= 99) return WEATHER_THUNDER;
    return WEATHER_WINDY;
}

static void run_short_sync(void)
{
    if (s_portal_active) return;

    tarantula_wifi_list_t list;
    tarantula_storage_load_wifi_list(&list);
    if (list.count == 0u) {
        status_lock();
        s_status.has_saved_wifi = false;
        s_status.saved_wifi_count = 0u;
        s_status.sync_in_progress = false;
        snprintf(s_status.status_text, sizeof(s_status.status_text), "未配网 · 请进热点配网");
        status_unlock();
        return;
    }

    status_lock();
    s_status.has_saved_wifi = true;
    s_status.saved_wifi_count = list.count;
    s_status.sync_in_progress = true;
    snprintf(s_status.status_text, sizeof(s_status.status_text), "扫描并匹配已存 Wi-Fi...");
    status_unlock();

    if (!s_wifi_eg) s_wifi_eg = xEventGroupCreate();
    if (wifi_setup_common(false) != ESP_OK || !s_wifi_eg) {
        wifi_teardown();
        memset(&list, 0, sizeof(list));
        status_lock();
        s_status.sync_in_progress = false;
        snprintf(s_status.status_text, sizeof(s_status.status_text), "Wi-Fi 启动失败");
        status_unlock();
        return;
    }

    /* 1. Active scan to automatically select strongest nearby saved Wi-Fi (Home vs Office) */
    run_ap_scan_locked();
    int best = tarantula_wifi_list_match_best(&list, s_scan_aps, s_scan_count);

    uint8_t order[TARANTULA_WIFI_MAX];
    uint8_t order_cnt = 0u;
    if (best >= 0 && best < (int)list.count) {
        order[order_cnt++] = (uint8_t)best;
    }
    for (uint8_t i = 0; i < list.count; ++i) {
        if ((int)i == best) continue;
        order[order_cnt++] = i;
    }

    int connected_idx = -1;
    for (uint8_t k = 0; k < order_cnt; ++k) {
        uint8_t idx = order[k];
        xEventGroupClearBits(s_wifi_eg, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT);
        start_sta_connect_cred(list.items[idx].ssid, list.items[idx].password);
        EventBits_t bits = xEventGroupWaitBits(s_wifi_eg, WIFI_GOT_IP_BIT | WIFI_FAIL_BIT,
                                               pdTRUE, pdFALSE, pdMS_TO_TICKS(9000));
        if ((bits & WIFI_GOT_IP_BIT) != 0) {
            connected_idx = (int)idx;
            break;
        }
    }

    if (connected_idx < 0) {
        wifi_teardown();
        memset(&list, 0, sizeof(list));
        status_lock();
        s_status.sync_in_progress = false;
        snprintf(s_status.status_text, sizeof(s_status.status_text), "未连上已存 Wi-Fi");
        status_unlock();
        return;
    }

    if (connected_idx > 0) {
        tarantula_wifi_list_promote(&list, (uint8_t)connected_idx);
        tarantula_storage_save_wifi_list(&list);
    }
    memset(&list, 0, sizeof(list));

    /* 2. SNTP time sync (China CST-8) */
    setenv("TZ", "CST-8", 1);
    tzset();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "cn.pool.ntp.org");
    esp_sntp_setservername(2, "pool.ntp.org");
    esp_sntp_init();

    time_t now = 0;
    for (int i = 0; i < 20; ++i) {
        time(&now);
        if (now > 1700000000LL) break;
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    esp_sntp_stop();

    struct tm tm_now = { 0 };
    bool sntp_ok = (now > 1700000000LL);
    if (sntp_ok) {
        localtime_r(&now, &tm_now);
    }

    /* 3. Geo + Open-Meteo plain HTTP weather (bounded 1 KB buffer) */
    char body[NET_HTTP_MAX_BODY];
    float lat = 31.23f, lon = 121.47f;
    if (http_get_bounded("http://ip-api.com/json/?fields=status,lat,lon", body, sizeof(body)) > 0) {
        float tmp_lat = 0.0f, tmp_lon = 0.0f;
        if (extract_json_float(body, "\"lat\"", &tmp_lat) &&
            extract_json_float(body, "\"lon\"", &tmp_lon)) {
            lat = tmp_lat;
            lon = tmp_lon;
        }
    }

    char weather_url[160];
    snprintf(weather_url, sizeof(weather_url),
             "http://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&current=weather_code,temperature_2m",
             (double)lat, (double)lon);

    bool weather_ok = false;
    weather_kind_t wk = WEATHER_CLEAR;
    int8_t temp_c = 18;
    if (http_get_bounded(weather_url, body, sizeof(body)) > 0) {
        const char *cur = strstr(body, "\"current\"");
        const char *search = cur ? cur : body;
        float code_f = 0.0f, temp_f = 18.0f;
        if (extract_json_float(search, "\"weather_code\"", &code_f)) {
            wk = wmo_to_weather((int)(code_f + 0.5f));
            weather_ok = true;
        }
        if (extract_json_float(search, "\"temperature_2m\"", &temp_f)) {
            if (temp_f < -40.0f) temp_f = -40.0f;
            if (temp_f > 55.0f) temp_f = 55.0f;
            temp_c = (int8_t)(temp_f >= 0 ? (temp_f + 0.5f) : (temp_f - 0.5f));
        }
    }

    /* Immediately shut down Wi-Fi radio to free heap & save battery */
    wifi_teardown();

    status_lock();
    s_status.sync_in_progress = false;
    if (sntp_ok) {
        s_status.synced_unix = (int64_t)now;
        s_status.synced_month = (uint8_t)(tm_now.tm_mon + 1);
        s_status.synced_hour = (uint8_t)tm_now.tm_hour;
        s_status.synced_minute = (uint8_t)tm_now.tm_min;
        s_status.pending_apply = true;
    }
    if (weather_ok) {
        s_status.weather_ok = true;
        s_status.synced_weather = (uint8_t)wk;
        s_status.synced_temp_c = temp_c;
        s_status.pending_apply = true;
    }
    if (sntp_ok || weather_ok) {
        snprintf(s_status.status_text, sizeof(s_status.status_text), "已同步 · %s %d℃",
                 tarantula_weather_name(wk), (int)temp_c);
    } else {
        snprintf(s_status.status_text, sizeof(s_status.status_text), "校时未成功，稍后重试");
    }
    status_unlock();
}

static void net_task(void *arg)
{
    (void)arg;
    uint8_t cmd = 0;
    for (;;) {
        if (xQueueReceive(s_cmd_q, &cmd, portMAX_DELAY) == pdTRUE) {
            switch ((net_cmd_t)cmd) {
            case NET_CMD_SYNC:
                run_short_sync();
                break;
            case NET_CMD_PORTAL_START:
                portal_start_all();
                break;
            case NET_CMD_PORTAL_STOP:
                portal_stop_all();
                break;
            case NET_CMD_PORTAL_SCAN:
                if (s_portal_active && s_wifi_started) {
                    run_ap_scan_locked();
                }
                break;
            case NET_CMD_PORTAL_CONNECT_MRU:
            case NET_CMD_PORTAL_RECONNECT:
                if (s_portal_active && s_wifi_started) {
                    tarantula_wifi_list_t list;
                    tarantula_storage_load_wifi_list(&list);
                    if (list.count > 0u) {
                        int pick = (cmd == NET_CMD_PORTAL_CONNECT_MRU)
                                 ? 0 : tarantula_wifi_list_match_best(&list, s_scan_aps, s_scan_count);
                        if (pick < 0) pick = 0;
                        start_sta_connect_cred(list.items[pick].ssid, list.items[pick].password);
                    } else {
                        status_lock();
                        snprintf(s_status.status_text, sizeof(s_status.status_text), "请先在网页添加 Wi-Fi");
                        status_unlock();
                    }
                    memset(&list, 0, sizeof(list));
                } else if (!s_portal_active) {
                    portal_start_all();
                }
                break;
            case NET_CMD_PORTAL_CLEAR:
                tarantula_storage_clear_wifi();
                if (s_portal_active && s_wifi_started) {
                    esp_wifi_disconnect();
                    memset(&s_sta_config, 0, sizeof(s_sta_config));
                    s_wifi_connecting = false;
                    s_wifi_got_ip = false;
                }
                refresh_saved_summary();
                status_lock();
                s_status.blufi_state = s_portal_active ? NET_BLUFI_ADVERTISING : NET_BLUFI_OFF;
                snprintf(s_status.status_text, sizeof(s_status.status_text), "已清空全部已存 Wi-Fi");
                status_unlock();
                break;
            }
        }
    }
}

esp_err_t tarantula_net_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    s_cmd_q = xQueueCreate(8, sizeof(uint8_t));
    if (!s_mutex || !s_cmd_q) return ESP_ERR_NO_MEM;

    refresh_saved_summary();
    status_lock();
    if (s_status.saved_wifi_count > 0u) {
        snprintf(s_status.status_text, sizeof(s_status.status_text),
                 "已存 %u/5 组 Wi-Fi", (unsigned)s_status.saved_wifi_count);
    } else {
        snprintf(s_status.status_text, sizeof(s_status.status_text), "未配网 · 可热点配网");
    }
    status_unlock();

    if (xTaskCreate(net_task, "tarantula_net", 5632, NULL, 4, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void tarantula_net_request_sync(void)     { send_cmd(NET_CMD_SYNC); }
void tarantula_net_enter_blufi(void)      { send_cmd(NET_CMD_PORTAL_START); }
void tarantula_net_exit_blufi(void)       { send_cmd(NET_CMD_PORTAL_STOP); }
void tarantula_net_blufi_reconnect(void)  { send_cmd(NET_CMD_PORTAL_RECONNECT); }
void tarantula_net_blufi_clear_wifi(void) { send_cmd(NET_CMD_PORTAL_CLEAR); }

void tarantula_net_get_status(tarantula_net_status_t *out)
{
    if (!out) return;
    status_lock();
    *out = s_status;
    status_unlock();
}

void tarantula_net_clear_pending_apply(void)
{
    status_lock();
    s_status.pending_apply = false;
    status_unlock();
}
