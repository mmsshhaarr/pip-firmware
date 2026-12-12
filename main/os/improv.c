/*
 * Improv Wi-Fi по USB (https://www.improv-wifi.com/serial/).
 * Страница прошивки (ESP Web Tools) после записи прошивки предлагает
 * «Connect to Wi-Fi»: браузер присылает сюда имя сети и пароль.
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_chip_info.h"
#include "pip_os.h"

static const char *TAG = "improv";

enum { T_STATE = 0x01, T_ERROR = 0x02, T_RPC = 0x03, T_RPC_RESULT = 0x04 };
enum { ST_READY = 0x02, ST_PROVISIONING = 0x03, ST_PROVISIONED = 0x04 };
enum { ERR_NONE = 0x00, ERR_INVALID = 0x01, ERR_UNKNOWN_CMD = 0x02, ERR_CONNECT = 0x03 };
enum { CMD_WIFI = 0x01, CMD_STATE = 0x02, CMD_INFO = 0x03, CMD_SCAN = 0x04 };

static void send_packet(uint8_t type, const uint8_t *data, uint8_t len)
{
    uint8_t buf[11 + 256];
    memcpy(buf, "IMPROV", 6);
    buf[6] = 1;          /* версия протокола */
    buf[7] = type;
    buf[8] = len;
    memcpy(&buf[9], data, len);
    uint8_t sum = 0;
    for (int i = 0; i < 9 + len; i++) sum += buf[i];
    buf[9 + len] = sum;
    buf[10 + len] = '\n';
    usb_serial_jtag_write_bytes(buf, 11 + len, pdMS_TO_TICKS(100));
}

static void send_state(uint8_t st)
{
    send_packet(T_STATE, &st, 1);
}

static void send_error(uint8_t err)
{
    send_packet(T_ERROR, &err, 1);
}

/* Результат RPC: [команда, длина, (len, строка)…] */
static void send_result(uint8_t cmd, const char *const *strs, int n)
{
    uint8_t d[250];
    int pos = 2;
    for (int i = 0; i < n; i++) {
        size_t l = strlen(strs[i]);
        if (pos + 1 + l > sizeof(d)) break;
        d[pos++] = (uint8_t)l;
        memcpy(&d[pos], strs[i], l);
        pos += l;
    }
    d[0] = cmd;
    d[1] = (uint8_t)(pos - 2);
    send_packet(T_RPC_RESULT, d, (uint8_t)pos);
}

static uint8_t current_state(void)
{
    return pip_net_connected() ? ST_PROVISIONED : ST_READY;
}

static void handle_rpc(const uint8_t *d, uint8_t len)
{
    if (len < 2 || d[1] != len - 2) {
        send_error(ERR_INVALID);
        return;
    }
    uint8_t cmd = d[0];
    const uint8_t *p = &d[2];
    uint8_t plen = d[1];

    switch (cmd) {
    case CMD_WIFI: {
        if (plen < 2 || p[0] + 2 > plen) {
            send_error(ERR_INVALID);
            return;
        }
        char ssid[33] = {0}, pass[65] = {0};
        uint8_t sl = p[0];
        uint8_t pl = p[1 + sl];
        if (sl > 32 || pl > 64 || 2 + sl + pl > plen) {
            send_error(ERR_INVALID);
            return;
        }
        memcpy(ssid, &p[1], sl);
        memcpy(pass, &p[2 + sl], pl);
        ESP_LOGI(TAG, "wifi settings received for '%s'", ssid);
        send_state(ST_PROVISIONING);
        if (pip_net_connect_blocking(ssid, pass, 20000)) {
            send_state(ST_PROVISIONED);
            send_result(CMD_WIFI, NULL, 0);
        } else {
            send_error(ERR_CONNECT);
            send_state(ST_READY);
        }
        break;
    }
    case CMD_STATE:
        send_state(current_state());
        if (pip_net_connected()) send_result(CMD_STATE, NULL, 0);
        break;
    case CMD_INFO: {
        const char *info[] = {PIP_OS_NAME, PIP_OS_VERSION, "ESP32-S3", "PIP"};
        send_result(CMD_INFO, info, 4);
        break;
    }
    case CMD_SCAN: {
        wifi_scan_config_t sc = {0};
        if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
            uint16_t n = 20;
            wifi_ap_record_t *aps = calloc(n, sizeof(wifi_ap_record_t));
            if (aps && esp_wifi_scan_get_ap_records(&n, aps) == ESP_OK) {
                for (int i = 0; i < n; i++) {
                    if (!aps[i].ssid[0]) continue;
                    char rssi[8];
                    snprintf(rssi, sizeof(rssi), "%d", aps[i].rssi);
                    const char *r[] = {(const char *)aps[i].ssid, rssi,
                                       aps[i].authmode == WIFI_AUTH_OPEN ? "NO" : "YES"};
                    send_result(CMD_SCAN, r, 3);
                }
            }
            free(aps);
        }
        send_result(CMD_SCAN, NULL, 0);   /* пустой ответ = конец списка */
        break;
    }
    default:
        send_error(ERR_UNKNOWN_CMD);
        break;
    }
}

static void improv_task(void *arg)
{
    static const uint8_t hdr[] = "IMPROV";
    uint8_t buf[300];
    int pos = 0;
    for (;;) {
        uint8_t c;
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) != 1) continue;
        if (pos < 6) {
            if (c == hdr[pos]) {
                buf[pos++] = c;
            } else {
                pos = (c == hdr[0]) ? 1 : 0;
                if (pos) buf[0] = c;
            }
            continue;
        }
        buf[pos++] = c;
        if (pos >= 9) {
            uint8_t len = buf[8];
            if (pos == 9 + len + 1) {
                uint8_t sum = 0;
                for (int i = 0; i < 9 + len; i++) sum += buf[i];
                if (sum == buf[9 + len] && buf[6] == 1 && buf[7] == T_RPC) {
                    handle_rpc(&buf[9], len);
                } else if (sum != buf[9 + len]) {
                    send_error(ERR_INVALID);
                }
                pos = 0;
            }
        }
        if (pos >= (int)sizeof(buf)) pos = 0;
    }
}

void pip_improv_start(void)
{
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size = 512;
    cfg.tx_buffer_size = 1024;
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) {
        ESP_LOGE(TAG, "usb_serial_jtag driver install failed");
        return;
    }
    usb_serial_jtag_vfs_use_driver();   /* лог тоже идёт через драйвер */
    xTaskCreate(improv_task, "improv", 4096, NULL, 3, NULL);
}
