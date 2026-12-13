/*
 * Bluetooth LE HID-мышь на стеке Bluedroid и компоненте esp_hid (ESP-IDF).
 * Основано на официальном примере ESP-IDF examples/bluetooth/esp_hid_device.
 */
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_bt_defs.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_hidd.h"
#include "esp_hidd_gatts.h"
#include "ble_mouse.h"

static const char *TAG = "ble_mouse";

#define RID_MOUSE    1
#define RID_CONSUMER 2
#define RID_KEYBOARD 3

/* Описание HID-отчётов: мышь (ID 1) + мультимедийные клавиши (ID 2). */
static const uint8_t k_report_map[] = {
    /* --- Мышь --- */
    0x05, 0x01,       // Usage Page (Generic Desktop)
    0x09, 0x02,       // Usage (Mouse)
    0xA1, 0x01,       // Collection (Application)
    0x85, RID_MOUSE,  //   Report ID (1)
    0x09, 0x01,       //   Usage (Pointer)
    0xA1, 0x00,       //   Collection (Physical)
    0x05, 0x09,       //     Usage Page (Button)
    0x19, 0x01,       //     Usage Minimum (1)
    0x29, 0x03,       //     Usage Maximum (3)
    0x15, 0x00,       //     Logical Minimum (0)
    0x25, 0x01,       //     Logical Maximum (1)
    0x95, 0x03,       //     Report Count (3)
    0x75, 0x01,       //     Report Size (1)
    0x81, 0x02,       //     Input (Data,Var,Abs)
    0x95, 0x01,       //     Report Count (1)
    0x75, 0x05,       //     Report Size (5)
    0x81, 0x03,       //     Input (Const) — выравнивание
    0x05, 0x01,       //     Usage Page (Generic Desktop)
    0x09, 0x30,       //     Usage (X)
    0x09, 0x31,       //     Usage (Y)
    0x09, 0x38,       //     Usage (Wheel)
    0x15, 0x81,       //     Logical Minimum (-127)
    0x25, 0x7F,       //     Logical Maximum (127)
    0x75, 0x08,       //     Report Size (8)
    0x95, 0x03,       //     Report Count (3)
    0x81, 0x06,       //     Input (Data,Var,Rel)
    0xC0,             //   End Collection
    0xC0,             // End Collection

    /* --- Consumer Control: громкость, Назад, Домой --- */
    0x05, 0x0C,       // Usage Page (Consumer)
    0x09, 0x01,       // Usage (Consumer Control)
    0xA1, 0x01,       // Collection (Application)
    0x85, RID_CONSUMER, // Report ID (2)
    0x15, 0x00,       //   Logical Minimum (0)
    0x26, 0xFF, 0x03, //   Logical Maximum (0x3FF)
    0x19, 0x00,       //   Usage Minimum (0)
    0x2A, 0xFF, 0x03, //   Usage Maximum (0x3FF)
    0x75, 0x10,       //   Report Size (16)
    0x95, 0x01,       //   Report Count (1)
    0x81, 0x00,       //   Input (Data,Array,Abs)
    0xC0,             // End Collection

    /* --- Клавиатура (ID 3): стрелки, Enter, Esc — для пульта --- */
    0x05, 0x01,       // Usage Page (Generic Desktop)
    0x09, 0x06,       // Usage (Keyboard)
    0xA1, 0x01,       // Collection (Application)
    0x85, RID_KEYBOARD, // Report ID (3)
    0x05, 0x07,       //   Usage Page (Keyboard)
    0x19, 0xE0,       //   Usage Minimum (Left Control)
    0x29, 0xE7,       //   Usage Maximum (Right GUI)
    0x15, 0x00,       //   Logical Minimum (0)
    0x25, 0x01,       //   Logical Maximum (1)
    0x75, 0x01,       //   Report Size (1)
    0x95, 0x08,       //   Report Count (8)
    0x81, 0x02,       //   Input (Data,Var,Abs) — модификаторы
    0x95, 0x01,       //   Report Count (1)
    0x75, 0x08,       //   Report Size (8)
    0x81, 0x01,       //   Input (Const) — резерв
    0x95, 0x05,       //   Report Count (5)
    0x75, 0x01,       //   Report Size (1)
    0x05, 0x08,       //   Usage Page (LEDs)
    0x19, 0x01,       //   Usage Minimum (Num Lock)
    0x29, 0x05,       //   Usage Maximum (Kana)
    0x91, 0x02,       //   Output (Data,Var,Abs)
    0x95, 0x01,       //   Report Count (1)
    0x75, 0x03,       //   Report Size (3)
    0x91, 0x01,       //   Output (Const)
    0x95, 0x06,       //   Report Count (6)
    0x75, 0x08,       //   Report Size (8)
    0x15, 0x00,       //   Logical Minimum (0)
    0x25, 0x65,       //   Logical Maximum (101)
    0x05, 0x07,       //   Usage Page (Keyboard)
    0x19, 0x00,       //   Usage Minimum (0)
    0x29, 0x65,       //   Usage Maximum (101)
    0x81, 0x00,       //   Input (Data,Array,Abs)
    0xC0,             // End Collection
};

static esp_hid_raw_report_map_t s_maps[] = {
    {.data = k_report_map, .len = sizeof(k_report_map)},
};

static esp_hid_device_config_t s_hid_cfg = {
    .vendor_id = 0x16C0,
    .product_id = 0x05DF,
    .version = 0x0100,
    .device_name = BLE_MOUSE_NAME,
    .manufacturer_name = "PIP",
    .serial_number = "0001",
    .report_maps = s_maps,
    .report_maps_len = 1,
};

static esp_hidd_dev_t *s_dev;
static volatile bool s_started;
static volatile bool s_connected;
static uint8_t s_buttons;
typedef enum { EV_BUTTONS, EV_CLICK, EV_CONSUMER, EV_KEY } hid_ev_type_t;
typedef struct {
    hid_ev_type_t type;
    uint16_t value;
} hid_ev_t;

static QueueHandle_t s_queue;
static void hid_tx_task(void *arg);
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int s_pend_dx, s_pend_dy, s_pend_wheel;   /* движение, ждущее отправки */

static esp_ble_adv_params_t s_adv_params = {
    .adv_int_min = 0x20,
    .adv_int_max = 0x30,
    .adv_type = ADV_TYPE_IND,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
    .channel_map = ADV_CHNL_ALL,
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
};

static void adv_start(void)
{
    esp_ble_gap_start_advertising(&s_adv_params);
}

static ble_mouse_gap_hook_t s_gap_hook;

void ble_mouse_set_gap_hook(ble_mouse_gap_hook_t hook)
{
    s_gap_hook = hook;
}

static void gap_cb(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    /* Bluedroid допускает только один обработчик GAP: события поиска
     * (сканирование для «Ленты») пересылаем дальше. */
    if (s_gap_hook) s_gap_hook((int)event, param);
    switch (event) {
    case ESP_GAP_BLE_SEC_REQ_EVT:
        esp_ble_gap_security_rsp(param->ble_security.ble_req.bd_addr, true);
        break;
    case ESP_GAP_BLE_NC_REQ_EVT:
        esp_ble_confirm_reply(param->ble_security.key_notif.bd_addr, true);
        break;
    case ESP_GAP_BLE_AUTH_CMPL_EVT:
        if (param->ble_security.auth_cmpl.success) {
            ESP_LOGI(TAG, "paired/encrypted OK");
            /* Попросить у ТВ короткий интервал связи (7,5–15 мс) — курсор плавнее */
            esp_ble_conn_update_params_t cp = {
                .min_int = 6, .max_int = 12, .latency = 0, .timeout = 400,
            };
            memcpy(cp.bda, param->ble_security.auth_cmpl.bd_addr, sizeof(esp_bd_addr_t));
            esp_ble_gap_update_conn_params(&cp);
        } else {
            ESP_LOGW(TAG, "pairing failed: 0x%x", param->ble_security.auth_cmpl.fail_reason);
        }
        break;
    default:
        break;
    }
}

static void hidd_cb(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    switch ((esp_hidd_event_t)id) {
    case ESP_HIDD_START_EVENT:
        ESP_LOGI(TAG, "HID started, advertising as '%s'", BLE_MOUSE_NAME);
        adv_start();
        break;
    case ESP_HIDD_CONNECT_EVENT:
        ESP_LOGI(TAG, "connected");
        s_connected = true;
        break;
    case ESP_HIDD_DISCONNECT_EVENT:
        ESP_LOGI(TAG, "disconnected");
        s_connected = false;
        s_buttons = 0;
        taskENTER_CRITICAL(&s_mux);
        s_pend_dx = s_pend_dy = s_pend_wheel = 0;
        taskEXIT_CRITICAL(&s_mux);
        adv_start();
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------
 * Фильтр событий GATT-сервера. Bluedroid сообщает серверу о КАЖДОМ
 * соединении, в том числе о тех, где часы сами подключились к чужому
 * устройству (например, к контроллеру LED-ленты). Компонент esp_hidd
 * принял бы такое соединение за телевизор: стал бы шифровать его, а при
 * отключении ленты решил бы, что отключился ТВ. Поэтому соединения,
 * где мы — центральное устройство (link_role 0), до HID не доходят.
 * ------------------------------------------------------------------ */
#define CENTRAL_PEERS 4
static esp_bd_addr_t s_central_peer[CENTRAL_PEERS];
static uint8_t s_central_n, s_central_next;

static bool is_central_peer(const uint8_t *bda)
{
    for (int i = 0; i < s_central_n; i++) {
        if (memcmp(s_central_peer[i], bda, sizeof(esp_bd_addr_t)) == 0) return true;
    }
    return false;
}

static void gatts_cb(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if, esp_ble_gatts_cb_param_t *param)
{
    if (event == ESP_GATTS_CONNECT_EVT && param->connect.link_role == 0) {
        if (!is_central_peer(param->connect.remote_bda)) {
            memcpy(s_central_peer[s_central_next], param->connect.remote_bda, sizeof(esp_bd_addr_t));
            s_central_next = (s_central_next + 1) % CENTRAL_PEERS;
            if (s_central_n < CENTRAL_PEERS) s_central_n++;
        }
        return;
    }
    if (event == ESP_GATTS_DISCONNECT_EVT && is_central_peer(param->disconnect.remote_bda)) return;
    esp_hidd_gatts_event_handler(event, gatts_if, param);
}

static esp_err_t setup_gap(void)
{
    /* 16-битный UUID службы HID (0x1812) в 128-битной записи */
    static uint8_t hid_uuid128[] = {
        0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
        0x00, 0x10, 0x00, 0x00, 0x12, 0x18, 0x00, 0x00,
    };
    esp_ble_adv_data_t adv = {
        .set_scan_rsp = false,
        .include_name = true,
        .include_txpower = false,
        .min_interval = 0x0006,
        .max_interval = 0x0010,
        .appearance = ESP_HID_APPEARANCE_MOUSE,
        .service_uuid_len = sizeof(hid_uuid128),
        .p_service_uuid = hid_uuid128,
        .flag = ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT,
    };
    /* «Just Works»: у часов нет клавиатуры для ввода PIN — пара без кода */
    esp_ble_auth_req_t auth = ESP_LE_AUTH_REQ_SC_BOND;
    esp_ble_io_cap_t iocap = ESP_IO_CAP_NONE;
    uint8_t init_key = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    uint8_t rsp_key = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    uint8_t key_size = 16;
    esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth, 1);
    esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &iocap, 1);
    esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &init_key, 1);
    esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &rsp_key, 1);
    esp_ble_gap_set_security_param(ESP_BLE_SM_MAX_KEY_SIZE, &key_size, 1);
    esp_ble_gap_set_device_name(BLE_MOUSE_NAME);
    return esp_ble_gap_config_adv_data(&adv);
}

static volatile bool s_starting, s_forget_pending, s_failed;
static void forget_now(void);

/* Запуск Bluetooth занимает 1–2 секунды и требует большого стека, поэтому
 * идёт в своей задаче: экран приложения открывается сразу и пишет
 * «Bluetooth запускается…», пока стек не поднимется. */
static void bt_start_sync(void)
{
    esp_err_t err;
    ESP_LOGI(TAG, "bt start: internal free %u (largest %u), dma free %u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA));
    esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if ((err = esp_bt_controller_init(&bt_cfg)) != ESP_OK ||
        (err = esp_bt_controller_enable(ESP_BT_MODE_BLE)) != ESP_OK ||
        (err = esp_bluedroid_init()) != ESP_OK ||
        (err = esp_bluedroid_enable()) != ESP_OK) {
        ESP_LOGE(TAG, "bluetooth init failed: %s", esp_err_to_name(err));
        s_failed = true;
        return;
    }
    esp_ble_gap_register_callback(gap_cb);
    if ((err = setup_gap()) != ESP_OK) {
        ESP_LOGE(TAG, "gap setup failed: %s", esp_err_to_name(err));
    }
    esp_ble_gatts_register_callback(gatts_cb);
    err = esp_hidd_dev_init(&s_hid_cfg, ESP_HID_TRANSPORT_BLE, hidd_cb, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "hid init failed: %s", esp_err_to_name(err));
        s_failed = true;
        return;
    }
    s_queue = xQueueCreate(16, sizeof(hid_ev_t));
    xTaskCreate(hid_tx_task, "hid_tx", 4096, NULL, 6, NULL);
    s_started = true;
    ESP_LOGI(TAG, "bt started: internal free %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

static void bt_start_task(void *arg)
{
    bt_start_sync();
    if (s_started && s_forget_pending) forget_now();
    s_forget_pending = false;
    s_starting = false;
    vTaskDelete(NULL);
}

void ble_mouse_start(void)
{
    if (s_started || s_starting || s_failed) return;
    s_starting = true;
    if (xTaskCreatePinnedToCore(bt_start_task, "bt_start", 8192, NULL, 5, NULL, 0) != pdPASS) {
        ESP_LOGE(TAG, "no memory for bt_start task");
        s_starting = false;
    }
}

bool ble_mouse_starting(void)
{
    return s_starting;
}

bool ble_mouse_failed(void)
{
    return s_failed;
}

bool ble_mouse_started(void)
{
    return s_started;
}

bool ble_mouse_connected(void)
{
    return s_connected;
}

/* ------------------------------------------------------------------
 * Отправка отчётов. Все вызовы Bluetooth делает ОДИН поток hid_tx:
 * если телевизор принимает данные медленно, ждёт только он, а экран
 * (поток LVGL) и гироскоп никогда не блокируются.
 * ------------------------------------------------------------------ */

#define TX_PERIOD_MS 15   /* не чаще ~66 отчётов движения в секунду */

static void send_mouse_report(int8_t dx, int8_t dy, int8_t wheel)
{
    uint8_t r[4] = {s_buttons, (uint8_t)dx, (uint8_t)dy, (uint8_t)wheel};
    esp_hidd_dev_input_set(s_dev, 0, RID_MOUSE, r, sizeof(r));
}

static void send_consumer_report(uint16_t usage)
{
    uint8_t r[2] = {usage & 0xFF, usage >> 8};
    esp_hidd_dev_input_set(s_dev, 0, RID_CONSUMER, r, sizeof(r));
}

static int clamp127(int v)
{
    return v > 127 ? 127 : (v < -127 ? -127 : v);
}

static void hid_tx_task(void *arg)
{
    hid_ev_t ev;
    for (;;) {
        if (xQueueReceive(s_queue, &ev, pdMS_TO_TICKS(TX_PERIOD_MS)) == pdTRUE) {
            if (!s_connected) continue;
            switch (ev.type) {
            case EV_BUTTONS:
                s_buttons = (uint8_t)ev.value;
                send_mouse_report(0, 0, 0);
                break;
            case EV_CLICK:
                s_buttons |= (uint8_t)ev.value;
                send_mouse_report(0, 0, 0);
                vTaskDelay(pdMS_TO_TICKS(25));
                s_buttons &= ~(uint8_t)ev.value;
                send_mouse_report(0, 0, 0);
                break;
            case EV_CONSUMER:
                send_consumer_report(ev.value);
                vTaskDelay(pdMS_TO_TICKS(40));
                send_consumer_report(0);
                break;
            case EV_KEY: {
                uint8_t k[8] = {0, 0, (uint8_t)ev.value, 0, 0, 0, 0, 0};
                esp_hidd_dev_input_set(s_dev, 0, RID_KEYBOARD, k, sizeof(k));
                vTaskDelay(pdMS_TO_TICKS(40));
                memset(k, 0, sizeof(k));
                esp_hidd_dev_input_set(s_dev, 0, RID_KEYBOARD, k, sizeof(k));
                break;
            }
            }
            continue;
        }
        /* накопленное движение — одним отчётом */
        int dx, dy, wh;
        taskENTER_CRITICAL(&s_mux);
        dx = clamp127(s_pend_dx);
        dy = clamp127(s_pend_dy);
        wh = clamp127(s_pend_wheel);
        s_pend_dx -= dx;
        s_pend_dy -= dy;
        s_pend_wheel -= wh;
        taskEXIT_CRITICAL(&s_mux);
        if ((dx || dy || wh) && s_connected) send_mouse_report(dx, dy, wh);
    }
}

static void post(hid_ev_type_t type, uint16_t value)
{
    if (!s_queue || !s_connected) return;
    hid_ev_t ev = {.type = type, .value = value};
    xQueueSend(s_queue, &ev, 0);   /* без ожидания: при переполнении событие теряется */
}

void ble_mouse_move(int8_t dx, int8_t dy, int8_t wheel)
{
    if (!s_connected) return;
    taskENTER_CRITICAL(&s_mux);
    /* не копим бесконечно, если ТВ не успевает */
    if (s_pend_dx > -400 && s_pend_dx < 400) s_pend_dx += dx;
    if (s_pend_dy > -400 && s_pend_dy < 400) s_pend_dy += dy;
    s_pend_wheel += wheel;
    taskEXIT_CRITICAL(&s_mux);
}

void ble_mouse_buttons(uint8_t buttons)
{
    post(EV_BUTTONS, buttons);
}

void ble_mouse_click(uint8_t button)
{
    post(EV_CLICK, button);
}

void ble_mouse_consumer(uint16_t usage)
{
    post(EV_CONSUMER, usage);
}

void ble_mouse_key(uint8_t keycode)
{
    post(EV_KEY, keycode);
}

static void forget_now(void)
{
    int n = esp_ble_get_bond_device_num();
    if (n <= 0) return;
    esp_ble_bond_dev_t *list = calloc(n, sizeof(esp_ble_bond_dev_t));
    if (!list) return;
    if (esp_ble_get_bond_device_list(&n, list) == ESP_OK) {
        for (int i = 0; i < n; i++) esp_ble_remove_bond_device(list[i].bd_addr);
    }
    free(list);
}

void ble_mouse_forget_all(void)
{
    if (s_started) {
        forget_now();
        return;
    }
    /* Bluetooth ещё не запущен — забудем пары сразу после запуска */
    s_forget_pending = true;
    ble_mouse_start();
}
