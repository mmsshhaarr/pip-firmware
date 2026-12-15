/*
 * LED-лента по Bluetooth LE: поиск, подключение (GATT-клиент Bluedroid) и
 * отправка команд контроллерам ELK-BLEDOM / MELK / LEDBLE (LotusLamp X и родственные).
 *
 * Все вызовы Bluetooth делает одна фоновая задача led_ble: экран (поток LVGL)
 * только запоминает, что нужно отправить, и никогда не ждёт радио.
 * Стек Bluetooth общий с ТВ-мышью (ble_mouse.c): он поднимается там же,
 * а события GAP (результаты поиска) приходят сюда через ble_mouse_set_gap_hook.
 */
#include <string.h>
#include <stdio.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_gap_ble_api.h"
#include "esp_gattc_api.h"
#include "esp_gatt_defs.h"
#include "pip_os.h"
#include "../tvmouse/ble_mouse.h"
#include "led_ble.h"

static const char *TAG = "led_ble";

#define LED_APP_ID 0x4C45   /* «LE» — номер нашего GATT-клиента */

/* ------------------------------------------------------------------
 * Варианты протокола. Все команды — 9 байт «7E … EF»:
 *   яркость/эффект/скорость — значение в байте 3, цвет — R,G,B в байтах 4..6.
 * ------------------------------------------------------------------ */
typedef struct {
    uint8_t code;
    const char *name;
} fx_t;

/* Встроенные эффекты обычных ELK-BLEDOM */
static const fx_t k_fx_elk[] = {
    {0x8A, "Радуга плавно"}, {0x88, "Радуга прыжки"}, {0x89, "RGB плавно"},
    {0x87, "RGB прыжки"},    {0x95, "Мигание"},       {0x8B, "Красное дыхание"},
    {0x8D, "Синее дыхание"}, {0x8C, "Зелёное дыхание"}, {0x90, "Фиолетовое дыхание"},
    {0x91, "Белое дыхание"},
};
/* MELK-OA10/OC10/OF10/OG10 (часто — неоновые и RGBIC-ленты) */
static const fx_t k_fx_melk_ox[] = {
    {0x00, "Авто"}, {0x10, "Радуга"}, {0x20, "Волна"}, {0x30, "Дыхание"},
    {0x40, "Стробоскоп"}, {0x80, "RGB прыжки"}, {0x90, "RGB плавно"},
};
/* Старые MELK */
static const fx_t k_fx_melk[] = {
    {0x00, "Все цвета"}, {0x05, "RGB плавно"}, {0x16, "Радуга плавно"},
    {0x0A, "Бегущий огонь"}, {0x10, "Быстрый бег"}, {0x01, "Красное дыхание"},
};

typedef struct {
    const char *name;
    uint8_t on[9], off[9], color[9], bright[9], effect[9], speed[9];
    bool handshake;      /* MELK: «приветствие» после подключения */
    uint16_t gap_ms;     /* пауза между командами */
    const fx_t *fx;
    uint8_t fx_n;
} dialect_t;

#define FX(a) a, (uint8_t)(sizeof(a) / sizeof(a[0]))

enum { D_CLASSIC = LED_DIALECT_ELK, D_07, D_DDM, D_MELK_OX = LED_DIALECT_MELK_OX, D_MELK, D_LEDBLE, D_COUNT };
_Static_assert(D_07 == 1 && D_MELK_OX == 3, "dialect numbers must match led_ble.h");

static const dialect_t k_dialects[D_COUNT] = {
    [D_CLASSIC] = {"ELK-BLEDOM",
        {0x7E, 0x00, 0x04, 0xF0, 0x00, 0x01, 0xFF, 0x00, 0xEF},
        {0x7E, 0x00, 0x04, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xEF},
        {0x7E, 0x00, 0x05, 0x03, 0, 0, 0, 0x00, 0xEF},
        {0x7E, 0x00, 0x01, 0, 0x00, 0x00, 0x00, 0x00, 0xEF},
        {0x7E, 0x00, 0x03, 0, 0x03, 0x00, 0x00, 0x00, 0xEF},
        {0x7E, 0x00, 0x02, 0, 0x00, 0x00, 0x00, 0x00, 0xEF},
        false, 60, FX(k_fx_elk)},
    [D_07] = {"ELK-BLEDOB",
        {0x7E, 0x07, 0x04, 0xFF, 0x00, 0x01, 0x02, 0x01, 0xEF},
        {0x7E, 0x07, 0x04, 0x00, 0x00, 0x00, 0x02, 0x01, 0xEF},
        {0x7E, 0x07, 0x05, 0x03, 0, 0, 0, 0x0A, 0xEF},
        {0x7E, 0x04, 0x01, 0, 0x01, 0xFF, 0x02, 0x01, 0xEF},
        {0x7E, 0x07, 0x03, 0, 0x03, 0xFF, 0xFF, 0x00, 0xEF},
        {0x7E, 0x07, 0x02, 0, 0x00, 0x00, 0x00, 0x00, 0xEF},
        false, 100, FX(k_fx_elk)},
    [D_DDM] = {"ELK-BLEDDM",
        {0x7E, 0x04, 0x04, 0xF0, 0x00, 0x01, 0xFF, 0x00, 0xEF},
        {0x7E, 0x04, 0x04, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xEF},
        {0x7E, 0x00, 0x05, 0x03, 0, 0, 0, 0x00, 0xEF},
        {0x7E, 0x04, 0x01, 0, 0xFF, 0x00, 0xFF, 0x00, 0xEF},
        {0x7E, 0x05, 0x03, 0, 0x03, 0xFF, 0xFF, 0x00, 0xEF},
        {0x7E, 0x04, 0x02, 0, 0xFF, 0xFF, 0xFF, 0x00, 0xEF},
        false, 300, FX(k_fx_elk)},
    [D_MELK_OX] = {"MELK-O",
        {0x7E, 0x04, 0x04, 0xF0, 0x00, 0x01, 0xFF, 0x00, 0xEF},
        {0x7E, 0x04, 0x04, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xEF},
        {0x7E, 0x00, 0x05, 0x03, 0, 0, 0, 0x00, 0xEF},
        {0x7E, 0x04, 0x01, 0, 0x01, 0xFF, 0xFF, 0x00, 0xEF},
        {0x7E, 0x05, 0x03, 0, 0x06, 0xFF, 0xFF, 0x00, 0xEF},
        {0x7E, 0x04, 0x02, 0, 0xFF, 0xFF, 0xFF, 0x00, 0xEF},
        true, 100, FX(k_fx_melk_ox)},
    [D_MELK] = {"MELK",
        {0x7E, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0xEF},
        {0x7E, 0x00, 0x04, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xEF},
        {0x7E, 0x00, 0x05, 0x03, 0, 0, 0, 0x00, 0xEF},
        {0x7E, 0x04, 0x01, 0, 0xFF, 0x00, 0xFF, 0x00, 0xEF},
        {0x7E, 0x05, 0x03, 0, 0x06, 0xFF, 0xFF, 0x00, 0xEF},
        {0x7E, 0x04, 0x02, 0, 0xFF, 0xFF, 0xFF, 0x00, 0xEF},
        true, 100, FX(k_fx_melk)},
    [D_LEDBLE] = {"LEDBLE",
        {0x7E, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0xEF},
        {0x7E, 0x00, 0x04, 0x00, 0x00, 0x00, 0xFF, 0x00, 0xEF},
        {0x7E, 0x00, 0x05, 0x03, 0, 0, 0, 0x00, 0xEF},
        {0x7E, 0x00, 0x01, 0, 0x00, 0x00, 0x00, 0x00, 0xEF},
        {0x7E, 0x00, 0x03, 0, 0x03, 0x00, 0x00, 0x00, 0xEF},
        {0x7E, 0x00, 0x02, 0, 0x00, 0x00, 0x00, 0x00, 0xEF},
        false, 60, FX(k_fx_elk)},
};

/* Имена, под которыми такие контроллеры видны в эфире */
static const char *const k_prefixes[] = {
    "ELK-", "ELK_", "MELK", "LEDBLE", "LED-", "BLEDOM", "JACKYLED", "XSL-", "LED LIGHT", "MOHUAN",
};

static int dialect_for_name(const char *n)
{
    if (!strncmp(n, "ELK-BLEDOB", 10) || !strncmp(n, "ELK-BLEDOM0E", 12)) return D_07;
    if (!strncmp(n, "ELK-BLEDDM", 10)) return D_DDM;
    if (!strncmp(n, "MELK-O", 6)) return D_MELK_OX;
    if (!strncmp(n, "MELK", 4)) return D_MELK;
    if (!strncmp(n, "LEDBLE", 6) || !strncmp(n, "LED-", 4)) return D_LEDBLE;
    return D_CLASSIC;
}

/* ------------------------------------------------------------------
 * Состояние
 * ------------------------------------------------------------------ */
#define EV_WANT       BIT0
#define EV_REG        BIT1
#define EV_SCAN_PARAM BIT2
#define EV_SCAN_DONE  BIT3
#define EV_OPEN       BIT4
#define EV_OPEN_FAIL  BIT5
#define EV_SEARCH     BIT6
#define EV_CLOSED     BIT7
#define EV_KICK       BIT8   /* есть новые команды */

static EventGroupHandle_t s_ev;
static volatile led_state_t s_state = LED_ST_IDLE;
static volatile bool s_connected;
static volatile bool s_restart;   /* «искать заново»: закрыть соединение и начать поиск */
static esp_gatt_if_t s_gattc_if = ESP_GATT_IF_NONE;
static uint16_t s_conn_id, s_handle;
static esp_gatt_write_type_t s_write_type = ESP_GATT_WRITE_TYPE_NO_RSP;
static const char *s_target_prefix;   /* искать только устройства с таким началом имени */
static int s_target_dialect = -1;     /* известный вариант протокола устройства, -1 — по имени */
static uint32_t s_writes_ok, s_writes_err;
static int s_dialect = D_CLASSIC;
static char s_name[24];

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

/* лучший кандидат последнего поиска (пишет поток Bluetooth) */
typedef struct {
    bool valid;
    bool saved;           /* это сохранённая лента */
    esp_bd_addr_t bda;
    esp_ble_addr_type_t type;
    int score;
    char name[24];
} cand_t;
static cand_t s_cand;
static esp_bd_addr_t s_saved_bda;
static bool s_has_saved;
static char s_seen[4][24];
static int s_seen_n;

/* команды, ждущие отправки (пишет поток LVGL) */
static struct {
    bool power_dirty, power;
    bool color_dirty;
    uint8_t r, g, b;
    bool fx_dirty;
    int fx;
    bool bright_dirty;
    uint8_t bright;
    bool speed_dirty;
    uint8_t speed;
} s_pend;

/* ------------------------------------------------------------------
 * Сохранение выбранной ленты (NVS через pip_store)
 * ------------------------------------------------------------------ */
static void load_saved(void)
{
    uint32_t a = pip_store_get("led_a", 0), b = pip_store_get("led_b", 0);
    s_has_saved = (b >> 24) == 1;
    if (s_has_saved) {
        s_saved_bda[0] = a; s_saved_bda[1] = a >> 8; s_saved_bda[2] = a >> 16; s_saved_bda[3] = a >> 24;
        s_saved_bda[4] = b; s_saved_bda[5] = b >> 8;
    }
}

static void save_bda(const uint8_t *bda, esp_ble_addr_type_t type)
{
    uint32_t a = bda[0] | (bda[1] << 8) | (bda[2] << 16) | ((uint32_t)bda[3] << 24);
    uint32_t b = bda[4] | (bda[5] << 8) | ((uint32_t)(type & 0xFF) << 16) | (1u << 24);
    pip_store_set("led_a", a);
    pip_store_set("led_b", b);
    memcpy(s_saved_bda, bda, 6);
    s_has_saved = true;
}

/* ------------------------------------------------------------------
 * Обработчики Bluetooth (поток BTC — только флаги, без ожиданий)
 * ------------------------------------------------------------------ */
static bool uuid16_listed(const uint8_t *adv, int len, uint16_t want)
{
    uint8_t l = 0;
    const esp_ble_adv_data_type types[] = {ESP_BLE_AD_TYPE_16SRV_CMPL, ESP_BLE_AD_TYPE_16SRV_PART};
    for (int t = 0; t < 2; t++) {
        uint8_t *p = esp_ble_resolve_adv_data_by_type((uint8_t *)adv, len, types[t], &l);
        for (int i = 0; p && i + 1 < l; i += 2) {
            if ((p[i] | (p[i + 1] << 8)) == want) return true;
        }
    }
    return false;
}

static void on_scan_result(struct ble_scan_result_evt_param *r)
{
    int len = r->adv_data_len + r->scan_rsp_len;
    uint8_t nl = 0;
    uint8_t *np = esp_ble_resolve_adv_data_by_type(r->ble_adv, len, ESP_BLE_AD_TYPE_NAME_CMPL, &nl);
    if (!np) np = esp_ble_resolve_adv_data_by_type(r->ble_adv, len, ESP_BLE_AD_TYPE_NAME_SHORT, &nl);
    char name[24] = "";
    if (np && nl) {
        int n = nl < (int)sizeof(name) - 1 ? nl : (int)sizeof(name) - 1;
        memcpy(name, np, n);
        name[n] = 0;
    }
    bool saved = s_has_saved && memcmp(r->bda, s_saved_bda, 6) == 0;
    int score = -1000;
    if (saved) {
        score = 1000;
    } else if (name[0] && s_target_prefix) {
        if (!strncasecmp(name, s_target_prefix, strlen(s_target_prefix))) score = r->rssi;
    } else if (name[0]) {
        for (size_t i = 0; i < sizeof(k_prefixes) / sizeof(k_prefixes[0]); i++) {
            if (!strncasecmp(name, k_prefixes[i], strlen(k_prefixes[i]))) {
                score = r->rssi;
                break;
            }
        }
    }
    /* без подходящего имени, но со службой 0xFFF0 — запасной вариант */
    if (score == -1000 && !s_target_prefix && uuid16_listed(r->ble_adv, len, 0xFFF0)) score = r->rssi - 40;

    taskENTER_CRITICAL(&s_mux);
    if (name[0] && s_seen_n < 4) {
        bool dup = false;
        for (int i = 0; i < s_seen_n; i++) dup |= !strncmp(s_seen[i], name, sizeof(s_seen[0]) - 1);
        if (!dup) {
            snprintf(s_seen[s_seen_n], sizeof(s_seen[0]), "%s", name);
            s_seen_n++;
        }
    }
    bool take = score > -1000 && (!s_cand.valid || score > s_cand.score);
    if (take) {
        s_cand.valid = true;
        s_cand.saved = saved;
        memcpy(s_cand.bda, r->bda, 6);
        s_cand.type = r->ble_addr_type;
        s_cand.score = score;
        if (name[0] || !s_cand.name[0]) strcpy(s_cand.name, name[0] ? name : "LED");
    } else if (s_cand.valid && memcmp(s_cand.bda, r->bda, 6) == 0 && name[0]) {
        strcpy(s_cand.name, name);   /* имя пришло в ответе на запрос сканирования */
    }
    taskEXIT_CRITICAL(&s_mux);
    if (name[0]) ESP_LOGI(TAG, "seen '%s' rssi %d%s", name, r->rssi, take ? " <- candidate" : "");
    if (saved) esp_ble_gap_stop_scanning();   /* нашли свою — дальше не ищем */
}

static void gap_hook(int event, void *p)
{
    esp_ble_gap_cb_param_t *param = (esp_ble_gap_cb_param_t *)p;
    switch ((esp_gap_ble_cb_event_t)event) {
    case ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT:
        xEventGroupSetBits(s_ev, EV_SCAN_PARAM);
        break;
    case ESP_GAP_BLE_SCAN_START_COMPLETE_EVT:
        if (param->scan_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
            ESP_LOGW(TAG, "scan start failed: %d", param->scan_start_cmpl.status);
            xEventGroupSetBits(s_ev, EV_SCAN_DONE);
        }
        break;
    case ESP_GAP_BLE_SCAN_RESULT_EVT:
        if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT) on_scan_result(&param->scan_rst);
        else if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_CMPL_EVT) xEventGroupSetBits(s_ev, EV_SCAN_DONE);
        break;
    case ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT:
        xEventGroupSetBits(s_ev, EV_SCAN_DONE);
        break;
    default:
        break;
    }
}

static bool is_target(const uint8_t *bda)
{
    return s_cand.valid && memcmp(bda, s_cand.bda, 6) == 0;
}

static void gattc_cb(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if, esp_ble_gattc_cb_param_t *param)
{
    switch (event) {
    case ESP_GATTC_REG_EVT:
        if (param->reg.app_id == LED_APP_ID && param->reg.status == ESP_GATT_OK) {
            s_gattc_if = gattc_if;
            xEventGroupSetBits(s_ev, EV_REG);
        }
        break;
    case ESP_GATTC_OPEN_EVT:
        if (!is_target(param->open.remote_bda)) break;
        if (param->open.status == ESP_GATT_OK) {
            s_conn_id = param->open.conn_id;
            s_connected = true;
            xEventGroupSetBits(s_ev, EV_OPEN);
        } else {
            ESP_LOGW(TAG, "open failed: %d", param->open.status);
            xEventGroupSetBits(s_ev, EV_OPEN_FAIL);
        }
        break;
    case ESP_GATTC_SEARCH_CMPL_EVT:
        if (s_connected && param->search_cmpl.conn_id == s_conn_id) xEventGroupSetBits(s_ev, EV_SEARCH);
        break;
    case ESP_GATTC_CLOSE_EVT:
        if (is_target(param->close.remote_bda)) {
            s_connected = false;
            xEventGroupSetBits(s_ev, EV_CLOSED | EV_OPEN_FAIL);
        }
        break;
    case ESP_GATTC_DISCONNECT_EVT:
        if (is_target(param->disconnect.remote_bda)) {
            ESP_LOGI(TAG, "disconnected, reason 0x%x", param->disconnect.reason);
            s_connected = false;
            xEventGroupSetBits(s_ev, EV_CLOSED | EV_OPEN_FAIL);
        }
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------
 * Фоновая задача
 * ------------------------------------------------------------------ */
static bool want(void)
{
    return xEventGroupGetBits(s_ev) & EV_WANT;
}

/* Ждать бит, пока приложение открыто. true — бит пришёл. */
static bool wait_bits(EventBits_t bits, int ms)
{
    while (ms > 0 && want()) {
        int step = ms < 100 ? ms : 100;
        EventBits_t got = xEventGroupWaitBits(s_ev, bits, pdTRUE, pdFALSE, pdMS_TO_TICKS(step));
        if (got & bits) return true;
        ms -= step;
    }
    return false;
}

static void write_frame(const uint8_t *f, int len)
{
    if (!s_connected) return;
    uint8_t buf[9];
    memcpy(buf, f, len);
    esp_err_t err = esp_ble_gattc_write_char(s_gattc_if, s_conn_id, s_handle, len, buf,
                                             s_write_type, ESP_GATT_AUTH_REQ_NONE);
    char hex[32] = "";
    for (int i = 0; i < len; i++) snprintf(hex + i * 3, sizeof(hex) - i * 3, "%02X ", f[i]);
    if (err == ESP_OK) {
        s_writes_ok++;
        ESP_LOGI(TAG, "tx %s(%s)", hex, s_write_type == ESP_GATT_WRITE_TYPE_NO_RSP ? "no-rsp" : "rsp");
    } else {
        s_writes_err++;
        ESP_LOGW(TAG, "tx %sfailed: %s", hex, esp_err_to_name(err));
    }
    vTaskDelay(pdMS_TO_TICKS(k_dialects[s_dialect].gap_ms));
}

static void send_value(const uint8_t *tpl, uint8_t v)
{
    uint8_t f[9];
    memcpy(f, tpl, 9);
    f[3] = v;
    write_frame(f, 9);
}

/* Отправить всё накопленное */
static void flush(void)
{
    const dialect_t *d = &k_dialects[s_dialect];
    for (;;) {
        bool p = false, pw = false, c = false, fx = false, br = false, sp = false;
        uint8_t r = 0, g = 0, b = 0, bright = 0, speed = 0;
        int fxi = 0;
        taskENTER_CRITICAL(&s_mux);
        if (s_pend.power_dirty) { p = true; pw = s_pend.power; s_pend.power_dirty = false; }
        else if (s_pend.color_dirty) { c = true; r = s_pend.r; g = s_pend.g; b = s_pend.b; s_pend.color_dirty = false; }
        else if (s_pend.fx_dirty) { fx = true; fxi = s_pend.fx; s_pend.fx_dirty = false; }
        else if (s_pend.bright_dirty) { br = true; bright = s_pend.bright; s_pend.bright_dirty = false; }
        else if (s_pend.speed_dirty) { sp = true; speed = s_pend.speed; s_pend.speed_dirty = false; }
        taskEXIT_CRITICAL(&s_mux);
        if (p) write_frame(pw ? d->on : d->off, 9);
        else if (c) {
            uint8_t f[9];
            memcpy(f, d->color, 9);
            f[4] = r; f[5] = g; f[6] = b;
            write_frame(f, 9);
        } else if (fx) {
            if (fxi >= 0 && fxi < d->fx_n) send_value(d->effect, d->fx[fxi].code);
        } else if (br) send_value(d->bright, bright);
        else if (sp) send_value(d->speed, speed);
        else break;
        if (!s_connected) break;
    }
}

static bool find_write_char(void)
{
    static const uint16_t uuids[] = {0xFFF3, 0xFFE1, 0xFFD9};
    for (size_t i = 0; i < sizeof(uuids) / sizeof(uuids[0]); i++) {
        esp_gattc_char_elem_t el;
        uint16_t count = 1;
        esp_bt_uuid_t u = {.len = ESP_UUID_LEN_16, .uuid.uuid16 = uuids[i]};
        if (esp_ble_gattc_get_char_by_uuid(s_gattc_if, s_conn_id, 1, 0xFFFF, u, &el, &count) == ESP_GATT_OK &&
            count > 0) {
            s_handle = el.char_handle;
            /* без ответа — если характеристика это умеет, иначе обычная запись */
            s_write_type = (el.properties & ESP_GATT_CHAR_PROP_BIT_WRITE_NR) ? ESP_GATT_WRITE_TYPE_NO_RSP
                                                                             : ESP_GATT_WRITE_TYPE_RSP;
            ESP_LOGI(TAG, "write char 0x%04X handle %u props 0x%02X", uuids[i], s_handle, el.properties);
            return true;
        }
    }
    return false;
}

static void scan(void)
{
    taskENTER_CRITICAL(&s_mux);
    memset(&s_cand, 0, sizeof(s_cand));
    s_seen_n = 0;
    taskEXIT_CRITICAL(&s_mux);
    static esp_ble_scan_params_t sp = {
        .scan_type = BLE_SCAN_TYPE_ACTIVE,
        .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
        .scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL,
        .scan_interval = 0x50,
        .scan_window = 0x30,
        .scan_duplicate = BLE_SCAN_DUPLICATE_DISABLE,
    };
    xEventGroupClearBits(s_ev, EV_SCAN_PARAM | EV_SCAN_DONE);
    esp_ble_gap_set_scan_params(&sp);
    if (!wait_bits(EV_SCAN_PARAM, 2000)) return;
    esp_ble_gap_start_scanning(5);
    if (!wait_bits(EV_SCAN_DONE, 7000)) {
        esp_ble_gap_stop_scanning();
        wait_bits(EV_SCAN_DONE, 1000);
    }
}

static void session(void)
{
    s_state = LED_ST_SCANNING;
    load_saved();
    scan();
    if (!want()) return;
    if (!s_cand.valid) {
        s_state = LED_ST_NOT_FOUND;
        wait_bits(EV_KICK, 3000);   /* подождать и искать снова */
        return;
    }
    s_state = LED_ST_CONNECTING;
    taskENTER_CRITICAL(&s_mux);
    snprintf(s_name, sizeof(s_name), "%s", s_cand.name);
    taskEXIT_CRITICAL(&s_mux);
    ESP_LOGI(TAG, "connecting to '%s'", s_name);
    xEventGroupClearBits(s_ev, EV_OPEN | EV_OPEN_FAIL | EV_SEARCH | EV_CLOSED);
    if (esp_ble_gattc_open(s_gattc_if, s_cand.bda, s_cand.type, true) != ESP_OK) {
        wait_bits(EV_KICK, 1000);
        return;
    }
    EventBits_t got = 0;
    for (int t = 0; t < 120 && want(); t++) {   /* до 12 с */
        got = xEventGroupWaitBits(s_ev, EV_OPEN | EV_OPEN_FAIL, pdTRUE, pdFALSE, pdMS_TO_TICKS(100));
        if (got) break;
    }
    if (!(got & EV_OPEN)) {
        ESP_LOGW(TAG, "connect failed");
        if (!got) esp_ble_gap_disconnect(s_cand.bda);
        return;
    }
    esp_ble_gattc_search_service(s_gattc_if, s_conn_id, NULL);
    if (!wait_bits(EV_SEARCH, 8000) || !find_write_char()) {
        ESP_LOGW(TAG, "no LED characteristic");
        goto close;
    }
    if (!s_cand.saved) save_bda(s_cand.bda, s_cand.type);
    uint32_t forced = pip_store_get("led_dia2", 0xFF);
    if (forced < D_COUNT) s_dialect = (int)forced;
    else if (s_target_dialect >= 0 && s_target_dialect < D_COUNT) s_dialect = s_target_dialect;
    else s_dialect = dialect_for_name(s_name);
    ESP_LOGI(TAG, "dialect %s", k_dialects[s_dialect].name);
    if (k_dialects[s_dialect].handshake) {
        static const uint8_t h1[] = {0x7E, 0x07, 0x83}, h2[] = {0x7E, 0x04, 0x04};
        /* как в elkbledom: секунда между кадрами «приветствия» */
        write_frame(h1, 3);
        vTaskDelay(pdMS_TO_TICKS(1000));
        write_frame(h2, 3);
        vTaskDelay(pdMS_TO_TICKS(1000));
        /* «7E 04 04» выключает MELK-ленту — сразу включаем обратно */
        write_frame(k_dialects[s_dialect].on, 9);
    }
    s_state = LED_ST_READY;
    s_restart = false;
    while (want() && s_connected && !s_restart) {
        flush();
        xEventGroupWaitBits(s_ev, EV_KICK, pdTRUE, pdFALSE, pdMS_TO_TICKS(200));
    }
close:
    if (s_connected) {
        esp_ble_gattc_close(s_gattc_if, s_conn_id);
        xEventGroupWaitBits(s_ev, EV_CLOSED, pdTRUE, pdFALSE, pdMS_TO_TICKS(1500));
        if (s_connected) esp_ble_gap_disconnect(s_cand.bda);
        s_connected = false;
    }
}

static void led_task(void *arg)
{
    bool registered = false;
    for (;;) {
        xEventGroupWaitBits(s_ev, EV_WANT, pdFALSE, pdFALSE, portMAX_DELAY);
        s_state = LED_ST_BT_START;
        ble_mouse_start();
        while (want() && !ble_mouse_started() && !ble_mouse_failed()) vTaskDelay(pdMS_TO_TICKS(100));
        if (!want()) { s_state = LED_ST_IDLE; continue; }
        if (ble_mouse_failed()) {
            s_state = LED_ST_FAILED;
            while (want()) vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (!registered) {
            ble_mouse_set_gap_hook(gap_hook);
            esp_ble_gattc_register_callback(gattc_cb);
            esp_ble_gattc_app_register(LED_APP_ID);
            registered = xEventGroupWaitBits(s_ev, EV_REG, pdTRUE, pdFALSE, pdMS_TO_TICKS(3000)) & EV_REG;
            if (!registered) {
                ESP_LOGE(TAG, "gattc register failed");
                s_state = LED_ST_FAILED;
                while (want()) vTaskDelay(pdMS_TO_TICKS(200));
                continue;
            }
        }
        while (want()) session();
        s_state = LED_ST_IDLE;
    }
}

/* ------------------------------------------------------------------
 * API для экрана
 * ------------------------------------------------------------------ */
void led_ble_begin(void)
{
    if (!s_ev) {
        s_ev = xEventGroupCreate();
        if (xTaskCreatePinnedToCore(led_task, "led_ble", 4096, NULL, 5, NULL, 0) != pdPASS) {
            ESP_LOGE(TAG, "no memory for led task");
            s_state = LED_ST_FAILED;
            return;
        }
    }
    xEventGroupSetBits(s_ev, EV_WANT);
}

void led_ble_end(void)
{
    if (s_ev) xEventGroupClearBits(s_ev, EV_WANT);
}

led_state_t led_ble_state(void)
{
    return s_state;
}

const char *led_ble_name(void)
{
    return s_name;
}

void led_ble_set_target(const char *name_prefix, int dialect)
{
    s_target_prefix = name_prefix;
    s_target_dialect = dialect;
}

void led_ble_stats(uint32_t *ok, uint32_t *err)
{
    *ok = s_writes_ok;
    *err = s_writes_err;
}

bool led_ble_on_after_connect(void)
{
    return k_dialects[s_dialect].handshake;
}

const char *led_ble_dialect_name(void)
{
    return k_dialects[s_dialect].name;
}

void led_ble_seen(char *buf, int n)
{
    buf[0] = 0;
    taskENTER_CRITICAL(&s_mux);
    for (int i = 0; i < s_seen_n; i++) {
        int used = strlen(buf);
        snprintf(buf + used, n - used, "%s%s", i ? ", " : "", s_seen[i]);
    }
    taskEXIT_CRITICAL(&s_mux);
}

void led_ble_forget(void)
{
    pip_store_set("led_b", 0);
    pip_store_set("led_dia2", 0xFF);
    s_has_saved = false;
    s_restart = true;      /* задача закроет соединение и начнёт поиск заново */
    if (s_ev) xEventGroupSetBits(s_ev, EV_KICK);
}

void led_ble_next_dialect(void)
{
    s_dialect = (s_dialect + 1) % D_COUNT;
    pip_store_set("led_dia2", s_dialect);
}

static void kick(void)
{
    if (s_ev) xEventGroupSetBits(s_ev, EV_KICK);
}

void led_ble_power(bool on)
{
    taskENTER_CRITICAL(&s_mux);
    s_pend.power_dirty = true;
    s_pend.power = on;
    taskEXIT_CRITICAL(&s_mux);
    kick();
}

void led_ble_color(uint8_t r, uint8_t g, uint8_t b)
{
    taskENTER_CRITICAL(&s_mux);
    s_pend.color_dirty = true;
    s_pend.fx_dirty = false;
    s_pend.r = r; s_pend.g = g; s_pend.b = b;
    taskEXIT_CRITICAL(&s_mux);
    kick();
}

void led_ble_brightness(uint8_t percent)
{
    if (percent < 1) percent = 1;
    if (percent > 100) percent = 100;
    taskENTER_CRITICAL(&s_mux);
    s_pend.bright_dirty = true;
    s_pend.bright = percent;
    taskEXIT_CRITICAL(&s_mux);
    kick();
}

void led_ble_speed(uint8_t percent)
{
    if (percent > 100) percent = 100;
    taskENTER_CRITICAL(&s_mux);
    s_pend.speed_dirty = true;
    s_pend.speed = percent;
    taskEXIT_CRITICAL(&s_mux);
    kick();
}

void led_ble_effect(int index)
{
    taskENTER_CRITICAL(&s_mux);
    s_pend.fx_dirty = true;
    s_pend.color_dirty = false;
    s_pend.fx = index;
    taskEXIT_CRITICAL(&s_mux);
    kick();
}

int led_ble_effect_count(void)
{
    return k_dialects[s_dialect].fx_n;
}

const char *led_ble_effect_name(int index)
{
    const dialect_t *d = &k_dialects[s_dialect];
    return (index >= 0 && index < d->fx_n) ? d->fx[index].name : "";
}
