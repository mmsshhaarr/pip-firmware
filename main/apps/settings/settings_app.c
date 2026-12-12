/* Приложение «Настройки». Прокручиваемый список, вписанный в круг. */
#include "esp_system.h"
#include "esp_log.h"
#include "pip_os.h"
#include "../tvmouse/ble_mouse.h"

static lv_obj_t *s_list;
static lv_obj_t *s_timeout_btn_label;
static lv_obj_t *s_tz_btn_label;
static lv_obj_t *s_wifi_label;
static lv_timer_t *s_timer;

static const uint16_t k_timeouts[] = {15, 30, 60, 120, 300, 0};

static lv_obj_t *section(const char *title)
{
    lv_obj_t *l = pip_label(s_list, &pip_font_20, 0x8AB4F8, title);
    lv_obj_set_style_pad_top(l, 14, 0);
    return l;
}

static lv_obj_t *row_button(const char *text, uint32_t color, lv_event_cb_t cb, lv_obj_t **label_out)
{
    lv_obj_t *b = lv_button_create(s_list);
    lv_obj_set_size(b, lv_pct(100), 56);
    lv_obj_set_style_radius(b, 28, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = pip_label(b, &pip_font_20, 0xFFFFFF, text);
    lv_obj_center(l);
    if (label_out) *label_out = l;
    return b;
}

static lv_obj_t *row_switch(const char *text, bool on, lv_event_cb_t cb)
{
    lv_obj_t *row = lv_obj_create(s_list);
    lv_obj_set_size(row, lv_pct(100), 56);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *l = pip_label(row, &pip_font_20, 0xFFFFFF, text);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -8, 0);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return sw;
}

static lv_obj_t *row_slider(int min, int max, int val, lv_event_cb_t cb)
{
    lv_obj_t *s = lv_slider_create(s_list);
    lv_obj_set_width(s, lv_pct(88));
    lv_obj_set_style_margin_ver(s, 12, 0);
    lv_slider_set_range(s, min, max);
    lv_slider_set_value(s, val, LV_ANIM_OFF);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s, cb, LV_EVENT_RELEASED, NULL);
    /* движение пальцем по ползунку — не жест «назад» */
    lv_obj_remove_flag(s, LV_OBJ_FLAG_GESTURE_BUBBLE);
    return s;
}

/* ---------- обработчики ---------- */

static void brightness_cb(lv_event_t *e)
{
    lv_obj_t *s = lv_event_get_target_obj(e);
    pip_settings()->brightness = (uint8_t)lv_slider_get_value(s);
    pip_settings_apply_brightness();
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) pip_settings_save();
}

static void update_timeout_label(void)
{
    uint16_t t = pip_settings()->screen_timeout_s;
    if (t == 0) lv_label_set_text(s_timeout_btn_label, "Экран: не гаснет");
    else if (t < 60) lv_label_set_text_fmt(s_timeout_btn_label, "Экран гаснет: %u с", t);
    else lv_label_set_text_fmt(s_timeout_btn_label, "Экран гаснет: %u мин", t / 60);
}

static void timeout_cb(lv_event_t *e)
{
    pip_settings_t *st = pip_settings();
    size_t n = sizeof(k_timeouts) / sizeof(k_timeouts[0]);
    size_t i = 0;
    while (i < n && k_timeouts[i] != st->screen_timeout_s) i++;
    st->screen_timeout_s = k_timeouts[(i + 1) % n];
    pip_settings_save();
    update_timeout_label();
}

static void update_tz_label(void)
{
    lv_label_set_text(s_tz_btn_label, pip_timezones[pip_settings()->tz_index].label);
}

static void tz_cb(lv_event_t *e)
{
    pip_settings_t *st = pip_settings();
    st->tz_index = (st->tz_index + 1) % pip_timezones_count;
    pip_settings_save();
    pip_time_apply_tz();
    update_tz_label();
}

static void update_wifi_label(void)
{
    char ip[20];
    if (pip_net_connected()) {
        pip_net_ip_str(ip, sizeof(ip));
        lv_label_set_text_fmt(s_wifi_label, LV_SYMBOL_WIFI " %s\nIP %s", pip_net_ssid(), ip);
    } else if (pip_net_has_credentials()) {
        lv_label_set_text_fmt(s_wifi_label, "Подключение к «%s»…", pip_net_ssid());
    } else {
        lv_label_set_text(s_wifi_label,
                          "Wi-Fi не настроен.\nПодключите часы к компьютеру и на странице "
                          "прошивки нажмите «Connect to Wi-Fi».");
    }
}

static void wifi_forget_cb(lv_event_t *e)
{
    pip_net_forget();
    update_wifi_label();
    pip_toast("Wi-Fi забыт");
}

static void mouse_speed_cb(lv_event_t *e)
{
    lv_obj_t *s = lv_event_get_target_obj(e);
    pip_settings()->mouse_speed = (uint8_t)lv_slider_get_value(s);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) pip_settings_save();
}

static void inv_x_cb(lv_event_t *e)
{
    pip_settings()->mouse_invert_x = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    pip_settings_save();
}

static void inv_y_cb(lv_event_t *e)
{
    pip_settings()->mouse_invert_y = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    pip_settings_save();
}

static void forget_tv_cb(lv_event_t *e)
{
    ble_mouse_forget_all();
    pip_toast("Пары Bluetooth удалены");
}

static void restart_cb(lv_event_t *e)
{
    esp_restart();
}

static void poweroff_confirm_cb(lv_event_t *e)
{
    pip_power_off();
}

static void poweroff_cb(lv_event_t *e)
{
    lv_obj_t *mb = lv_msgbox_create(NULL);
    lv_obj_set_width(mb, 320);
    lv_msgbox_add_text(mb, "Выключить часы?\nВключение — кнопкой PWR.");
    lv_obj_t *yes = lv_msgbox_add_footer_button(mb, "Да");
    lv_obj_add_event_cb(yes, poweroff_confirm_cb, LV_EVENT_CLICKED, NULL);
    lv_msgbox_add_close_button(mb);
}

static void refresh_cb(lv_timer_t *t)
{
    update_wifi_label();
}

static void settings_create(lv_obj_t *scr)
{
    lv_obj_t *title = pip_label(scr, &pip_font_28, 0xFFFFFF, "Настройки");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 28);

    s_list = lv_obj_create(scr);
    lv_obj_set_size(s_list, 340, 466 - 80);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 75);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_style_pad_bottom(s_list, 140, 0);
    lv_obj_set_style_pad_row(s_list, 10, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);

    const pip_settings_t *st = pip_settings();

    section(PIP_SYMBOL_SUN "  Яркость");
    row_slider(5, 100, st->brightness, brightness_cb);
    row_button("", 0x2A2A2A, timeout_cb, &s_timeout_btn_label);
    update_timeout_label();

    section(PIP_SYMBOL_CLOCK "  Часовой пояс");
    row_button("", 0x2A2A2A, tz_cb, &s_tz_btn_label);
    update_tz_label();

    section(LV_SYMBOL_WIFI "  Wi-Fi");
    s_wifi_label = pip_label(s_list, &pip_font_20, 0xD0D0D0, "");
    lv_obj_set_width(s_wifi_label, lv_pct(95));
    lv_label_set_long_mode(s_wifi_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_wifi_label, LV_TEXT_ALIGN_CENTER, 0);
    update_wifi_label();
    row_button("Забыть сеть", 0x2A2A2A, wifi_forget_cb, NULL);

    section(PIP_SYMBOL_TV "  ТВ-мышь");
    pip_label(s_list, &pip_font_20, 0xB0B0B0, "Скорость курсора");
    row_slider(1, 10, st->mouse_speed, mouse_speed_cb);
    row_switch("Инверсия X", st->mouse_invert_x, inv_x_cb);
    row_switch("Инверсия Y", st->mouse_invert_y, inv_y_cb);
    row_button(LV_SYMBOL_BLUETOOTH " Забыть телевизоры", 0x2A2A2A, forget_tv_cb, NULL);

    section(LV_SYMBOL_POWER "  Питание");
    row_button(LV_SYMBOL_REFRESH " Перезагрузить", 0x2A2A2A, restart_cb, NULL);
    row_button(LV_SYMBOL_POWER " Выключить", 0x8B1E1E, poweroff_cb, NULL);

    s_timer = lv_timer_create(refresh_cb, 1000, NULL);
}

static void settings_destroy(void)
{
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
}

const pip_app_t settings_app = {
    .name = "Настройки",
    .icon = LV_SYMBOL_SETTINGS,
    .color = 0x5F6368,
    .create = settings_create,
    .destroy = settings_destroy,
};
