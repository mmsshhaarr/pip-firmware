/*
 * Приложение «Лента»: управление Bluetooth LED-лентой (LotusLamp X / ELK-BLEDOM / MELK).
 *
 *   кольцо цветных кружков — выбрать цвет;
 *   кнопка в центре — включить/выключить;
 *   ползунки — яркость и скорость эффекта;
 *   «Эффект» — перебор встроенных эффектов контроллера;
 *   надпись сверху: касание — другой вариант протокола (если лента не реагирует),
 *                   долгое нажатие — забыть ленту и искать заново.
 *
 * Важно: контроллер держит только одно подключение — если на телефоне открыт
 * LotusLamp X, часы ленту не увидят.
 */
#include <math.h>
#include "pip_os.h"
#include "led_ble.h"

extern const pip_app_t ledstrip_app;

static lv_obj_t *s_status, *s_power, *s_fx_btn, *s_fx_label, *s_bright, *s_speed;
static lv_obj_t *s_dots[11];
static lv_timer_t *s_timer;
static int s_on = -1;          /* -1 — неизвестно, 0 — выключена, 1 — включена */
static int s_fx = -1;          /* текущий эффект, -1 — сплошной цвет */
static int s_sel = -1;         /* выбранный цветной кружок */
static led_state_t s_shown = (led_state_t)-1;
static uint32_t s_shown_ok = UINT32_MAX;
static const char *s_title;    /* «Лампа диван»; NULL — показывать имя из эфира */

static const uint32_t k_colors[11] = {
    0xFF0000, 0xFF4000, 0xFFB000, 0x80FF00, 0x00FF20, 0x00FFD0,
    0x0060FF, 0x6000FF, 0xD000FF, 0xFF0070, 0xFFFFFF,
};

static bool ready(void)
{
    return led_ble_state() == LED_ST_READY;
}

static void show_power(void)
{
    uint32_t c = s_on == 1 ? 0x30D158 : (s_on == 0 ? 0x8B1E1E : 0x48484A);
    lv_obj_set_style_bg_color(s_power, lv_color_hex(c), 0);
}

static void ensure_on(void)
{
    if (s_on != 1) {
        led_ble_power(true);
        s_on = 1;
        show_power();
    }
}

static bool need_ready(void)
{
    if (ready()) return true;
    pip_toast("Лента ещё не подключена");
    return false;
}

static void power_cb(lv_event_t *e)
{
    if (!need_ready()) return;
    s_on = s_on == 1 ? 0 : 1;
    led_ble_power(s_on == 1);
    show_power();
}

static void select_dot(int i)
{
    for (int k = 0; k < 11; k++) {
        lv_obj_set_style_border_width(s_dots[k], k == i ? 5 : 0, 0);
    }
    s_sel = i;
}

static void color_cb(lv_event_t *e)
{
    if (!need_ready()) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    uint32_t c = k_colors[i];
    ensure_on();
    led_ble_color((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
    select_dot(i);
    s_fx = -1;
    lv_label_set_text(s_fx_label, "Эффект");
}

static void fx_cb(lv_event_t *e)
{
    if (!need_ready()) return;
    int n = led_ble_effect_count();
    if (n <= 0) return;
    s_fx = (s_fx + 1) % n;
    ensure_on();
    led_ble_effect(s_fx);
    led_ble_speed((uint8_t)lv_slider_get_value(s_speed));
    lv_label_set_text(s_fx_label, led_ble_effect_name(s_fx));
    select_dot(-1);
}

static void bright_cb(lv_event_t *e)
{
    int v = lv_slider_get_value(s_bright);
    if (ready()) led_ble_brightness((uint8_t)v);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) pip_store_set("led_br", v);
}

static void speed_cb(lv_event_t *e)
{
    int v = lv_slider_get_value(s_speed);
    if (ready()) led_ble_speed((uint8_t)v);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) pip_store_set("led_sp", v);
}

/* Касание надписи — другой вариант протокола */
static void status_click_cb(lv_event_t *e)
{
    if (!ready()) return;
    led_ble_next_dialect();
    s_fx = -1;
    lv_label_set_text(s_fx_label, "Эффект");
    static char msg[48];
    lv_snprintf(msg, sizeof(msg), "Протокол: %s", led_ble_dialect_name());
    pip_toast(msg);
    s_shown = (led_state_t)-1;   /* перерисовать надпись */
}

/* Долгое нажатие — забыть ленту и искать заново */
static void status_long_cb(lv_event_t *e)
{
    led_ble_forget();
    s_on = -1;
    show_power();
    pip_toast("Ищу ленту заново");
}

static void tick(lv_timer_t *t)
{
    led_state_t st = led_ble_state();
    uint32_t ok, err;
    led_ble_stats(&ok, &err);
    if (st == LED_ST_READY && s_shown == LED_ST_READY && ok != s_shown_ok) {
        /* обновить счётчик отправленных команд */
        s_shown_ok = ok;
        lv_label_set_text_fmt(s_status, "%s\n%s, команд %u%s", s_title ? s_title : led_ble_name(),
                              led_ble_dialect_name(), (unsigned)ok, err ? ", есть ошибки" : "");
        return;
    }
    if (st == s_shown) return;
    s_shown = st;
    uint32_t color = 0x9A9AA0;
    switch (st) {
    case LED_ST_IDLE:
    case LED_ST_BT_START:
        lv_label_set_text(s_status, "Запуск Bluetooth…");
        break;
    case LED_ST_SCANNING:
        lv_label_set_text_fmt(s_status, "Ищу\n%s…", s_title ? s_title : "ленту");
        break;
    case LED_ST_CONNECTING:
        lv_label_set_text_fmt(s_status, "Подключаюсь\n%s", led_ble_name());
        break;
    case LED_ST_READY:
        lv_label_set_text_fmt(s_status, LV_SYMBOL_BLUETOOTH " %s\n%s", s_title ? s_title : led_ble_name(),
                              led_ble_dialect_name());
        s_shown_ok = UINT32_MAX;
        color = 0x30D158;
        /* применить сохранённую яркость сразу после подключения */
        led_ble_brightness((uint8_t)lv_slider_get_value(s_bright));
        if (led_ble_on_after_connect()) {
            s_on = 1;
            show_power();
        }
        break;
    case LED_ST_NOT_FOUND: {
        lv_label_set_text(s_status, "Ленты не видно.\nЗакройте LotusLamp X");
        color = 0xFF9F0A;
        break;
    }
    case LED_ST_FAILED:
        lv_label_set_text(s_status, "Bluetooth\nне запустился");
        color = 0xFF453A;
        break;
    }
    lv_obj_set_style_text_color(s_status, lv_color_hex(color), 0);
    lv_opa_t opa = st == LED_ST_READY ? LV_OPA_COVER : LV_OPA_50;
    lv_obj_set_style_opa(s_power, opa, 0);
    lv_obj_set_style_opa(s_fx_btn, opa, 0);
}

static lv_obj_t *slider(lv_obj_t *scr, int x, int y, int w, int val, lv_event_cb_t cb, uint32_t color)
{
    lv_obj_t *s = lv_slider_create(scr);
    lv_obj_set_width(s, w);
    lv_obj_set_pos(s, x - w / 2, y - 8);
    lv_slider_set_range(s, 1, 100);
    lv_slider_set_value(s, val, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(color), LV_PART_KNOB);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, NULL);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_GESTURE_BUBBLE);   /* движение по ползунку — не «назад» */
    lv_obj_set_ext_click_area(s, 14);
    return s;
}

static void ledstrip_create(lv_obj_t *scr)
{
    const int c = PIP_CENTER;
    pip_keep_awake(true);
    led_ble_begin();
    s_on = -1;
    s_fx = -1;
    s_sel = -1;
    s_shown = (led_state_t)-1;

    /* Кольцо цветов: снизу оставлен промежуток для ползунка скорости */
    const float r = 182;
    for (int i = 0; i < 11; i++) {
        float ang = (140.0f + i * 26.0f) * (float)M_PI / 180.0f;
        int x = c + (int)(r * cosf(ang)), y = c + (int)(r * sinf(ang));
        lv_obj_t *b = pip_round_button(scr, 54, k_colors[i], "", &pip_font_20);
        lv_obj_set_pos(b, x - 27, y - 27);
        lv_obj_set_style_border_color(b, lv_color_hex(i == 10 ? 0x3D7BFD : 0xFFFFFF), 0);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_add_event_cb(b, color_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_dots[i] = b;
    }

    s_status = pip_label(scr, &pip_font_20, 0x9A9AA0, "");
    lv_obj_set_width(s_status, 250);
    lv_obj_set_style_text_align(s_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_DOT);
    lv_obj_align(s_status, LV_ALIGN_CENTER, 0, -112);
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(s_status, 10);
    lv_obj_add_event_cb(s_status, status_click_cb, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(s_status, status_long_cb, LV_EVENT_LONG_PRESSED, NULL);

    s_power = pip_round_button(scr, 92, 0x48484A, LV_SYMBOL_POWER, &pip_font_28);
    lv_obj_set_pos(s_power, c - 46, c - 40 - 46);
    lv_obj_add_event_cb(s_power, power_cb, LV_EVENT_CLICKED, NULL);

    /* Яркость */
    lv_obj_t *sun = pip_label(scr, &pip_font_20, 0xFFD60A, PIP_SYMBOL_SUN);
    lv_obj_align(sun, LV_ALIGN_CENTER, -128, 40);
    s_bright = slider(scr, c + 14, c + 40, 220, (int)pip_store_get("led_br", 80), bright_cb, 0xFFD60A);

    /* Эффекты */
    s_fx_btn = lv_button_create(scr);
    lv_obj_set_size(s_fx_btn, 200, 50);
    lv_obj_set_pos(s_fx_btn, c - 100, c + 78);
    lv_obj_set_style_radius(s_fx_btn, 25, 0);
    lv_obj_set_style_bg_color(s_fx_btn, lv_color_hex(0x3B2A55), 0);
    lv_obj_set_style_shadow_width(s_fx_btn, 0, 0);
    lv_obj_add_event_cb(s_fx_btn, fx_cb, LV_EVENT_CLICKED, NULL);
    s_fx_label = pip_label(s_fx_btn, &pip_font_20, 0xFFFFFF, "Эффект");
    lv_label_set_long_mode(s_fx_label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_fx_label, 180);
    lv_obj_set_style_text_align(s_fx_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_fx_label);

    /* Скорость эффекта */
    s_speed = slider(scr, c, c + 158, 150, (int)pip_store_get("led_sp", 50), speed_cb, 0xBF5AF2);
    lv_obj_t *sl = pip_label(scr, &pip_font_20, 0x9A9AA0, "скорость");
    lv_obj_align(sl, LV_ALIGN_CENTER, 0, 188);

    tick(NULL);
    s_timer = lv_timer_create(tick, 300, NULL);
}

/* Открыть экран управления для конкретного устройства (экран «Дом») */
void ledstrip_open(const char *title, const char *ble_prefix, int dialect)
{
    s_title = title;
    led_ble_set_target(ble_prefix, dialect);
    pip_app_open(&ledstrip_app);
}

static void ledstrip_destroy(void)
{
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
    led_ble_end();
    pip_keep_awake(false);
}

const pip_app_t ledstrip_app = {
    .name = "Лента",
    .icon = PIP_SYMBOL_SUN,
    .color = 0xD02EA0,
    .create = ledstrip_create,
    .destroy = ledstrip_destroy,
};
