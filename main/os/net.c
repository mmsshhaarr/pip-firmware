/*
 * Wi-Fi (клиент) и синхронизация времени по интернету (SNTP).
 * Логин/пароль Wi-Fi хранит сам драйвер Wi-Fi во flash-памяти.
 * Задать их можно со страницы прошивки (Improv Wi-Fi, см. improv.c).
 */
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "pip_os.h"

static const char *TAG = "net";

#define BIT_GOT_IP   BIT0
#define BIT_FAILED   BIT1

static EventGroupHandle_t s_events;
static esp_netif_t *s_netif;
static char s_ssid[33];
static bool s_sntp_started;
static esp_timer_handle_t s_retry_timer;
static int s_retry_delay_s = 2;
static bool s_manual;            /* идёт подключение из Improv — не мешаем */

static void retry_cb(void *arg)
{
    esp_wifi_connect();
}

static void start_sntp(void)
{
    if (s_sntp_started) return;
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&cfg);
    s_sntp_started = true;
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (pip_net_has_credentials()) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_events, BIT_GOT_IP);
        xEventGroupSetBits(s_events, BIT_FAILED);
        if (!s_manual && pip_net_has_credentials()) {
            /* переподключение с нарастающей паузой: 2, 4, 8 … 60 с */
            esp_timer_stop(s_retry_timer);
            esp_timer_start_once(s_retry_timer, (uint64_t)s_retry_delay_s * 1000000ULL);
            s_retry_delay_s = s_retry_delay_s * 2 > 60 ? 60 : s_retry_delay_s * 2;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "got IP " IPSTR, IP2STR(&e->ip_info.ip));
        s_retry_delay_s = 2;
        xEventGroupClearBits(s_events, BIT_FAILED);
        xEventGroupSetBits(s_events, BIT_GOT_IP);
        start_sntp();
    }
}

void pip_time_apply_tz(void)
{
    const pip_settings_t *s = pip_settings();
    setenv("TZ", pip_timezones[s->tz_index].posix, 1);
    tzset();
}

bool pip_time_valid(void)
{
    time_t now = time(NULL);
    return now > 1700000000;   /* позже ноября 2023 — значит, время уже синхронизировано */
}

void pip_net_init(void)
{
    pip_time_apply_tz();
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_netif = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(s_netif, "pip-os");

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);

    const esp_timer_create_args_t targs = {.callback = retry_cb, .name = "wifi_retry"};
    esp_timer_create(&targs, &s_retry_timer);

    esp_wifi_set_mode(WIFI_MODE_STA);
    wifi_config_t wc = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &wc) == ESP_OK) {
        strlcpy(s_ssid, (const char *)wc.sta.ssid, sizeof(s_ssid));
    }
    /* Экономия энергии Wi-Fi; Bluetooth при этом продолжает работать. */
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "wifi started, saved network: '%s'", s_ssid);
}

bool pip_net_connected(void)
{
    return s_events && (xEventGroupGetBits(s_events) & BIT_GOT_IP);
}

bool pip_net_has_credentials(void)
{
    return s_ssid[0] != 0;
}

const char *pip_net_ssid(void)
{
    return s_ssid;
}

void pip_net_ip_str(char *buf, size_t len)
{
    esp_netif_ip_info_t ip;
    if (pip_net_connected() && esp_netif_get_ip_info(s_netif, &ip) == ESP_OK) {
        snprintf(buf, len, IPSTR, IP2STR(&ip.ip));
    } else {
        strlcpy(buf, "—", len);
    }
}

bool pip_net_connect_blocking(const char *ssid, const char *pass, int timeout_ms)
{
    s_manual = true;
    esp_timer_stop(s_retry_timer);
    esp_wifi_disconnect();
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, pass, sizeof(wc.sta.password));
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    esp_wifi_set_config(WIFI_IF_STA, &wc);
    strlcpy(s_ssid, ssid, sizeof(s_ssid));
    xEventGroupClearBits(s_events, BIT_GOT_IP | BIT_FAILED);
    esp_wifi_connect();

    bool ok = false;
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (esp_timer_get_time() < deadline) {
        EventBits_t b = xEventGroupWaitBits(s_events, BIT_GOT_IP | BIT_FAILED, pdTRUE, pdFALSE,
                                            pdMS_TO_TICKS(500));
        if (b & BIT_GOT_IP) {
            xEventGroupSetBits(s_events, BIT_GOT_IP);
            ok = true;
            break;
        }
        if (b & BIT_FAILED) {
            esp_wifi_connect();   /* роутер мог не ответить с первого раза */
        }
    }
    s_manual = false;
    if (!ok) ESP_LOGW(TAG, "connect to '%s' failed", ssid);
    return ok;
}

void pip_net_forget(void)
{
    esp_timer_stop(s_retry_timer);
    s_manual = true;
    esp_wifi_disconnect();
    wifi_config_t wc = {0};
    esp_wifi_set_config(WIFI_IF_STA, &wc);
    s_ssid[0] = 0;
    s_manual = false;
}
