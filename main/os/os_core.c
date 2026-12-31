/*
 * Ядро PIP OS: домашний экран (часы + кольцо приложений), запуск/закрытие
 * приложений, жесты, кнопки, автоматическое выключение экрана.
 */
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"

static const char *TAG = "pip_os";

#define BOOT_BUTTON_GPIO GPIO_NUM_0   /* кнопка BOOT: «Назад» */

static lv_obj_t *s_home;
static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_status;
static lv_obj_t *s_app_screen;
static const pip_app_t *s_app;
static bool s_screen_on = true;
static bool s_keep_awake;
static bool s_boot_prev;
static bool s_ai_awake;          /* помощник слушает/отвечает — экран не гасить */

static void screen_loaded_cb(lv_event_t *e);

/* ------------------------------------------------------------------ */
/* Помощники                                                          */
/* ------------------------------------------------------------------ */

lv_obj_t *pip_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

lv_obj_t *pip_round_button(lv_obj_t *parent, int size, uint32_t color, const char *symbol,
                           const lv_font_t *font)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_label_set_text(l, symbol);
    lv_obj_center(l);
    return b;
}

static void toast_del_cb(lv_timer_t *t)
{
    lv_obj_delete((lv_obj_t *)lv_timer_get_user_data(t));
}

void pip_toast(const char *text)
{
    lv_obj_t *box = lv_obj_create(lv_layer_top());
    lv_obj_set_size(box, 300, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(box, 24, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x303030), 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_align(box, LV_ALIGN_BOTTOM_MID, 0, -70);
    lv_obj_t *l = pip_label(box, &pip_font_20, 0xFFFFFF, text);
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_timer_t *t = lv_timer_create(toast_del_cb, 2000, box);
    lv_timer_set_repeat_count(t, 1);
}

/* ------------------------------------------------------------------ */
/* Экран: яркость и автоотключение                                    */
/* ------------------------------------------------------------------ */

void pip_keep_awake(bool on)
{
    s_keep_awake = on;
}

bool pip_screen_is_on(void)
{
    return s_screen_on;
}

static void screen_off(void)
{
    if (!s_screen_on) return;
    s_screen_on = false;
    bsp_display_brightness_set(0);
}

void pip_screen_wake(void)
{
    lv_display_trigger_activity(NULL);
    if (s_screen_on) return;
    s_screen_on = true;
    pip_settings_apply_brightness();
    /* Касание, которым разбудили экран, не должно нажимать кнопки */
    lv_indev_t *indev = bsp_display_get_input_dev();
    if (indev) lv_indev_wait_release(indev);
}

/* ------------------------------------------------------------------ */
/* Приложения                                                         */
/* ------------------------------------------------------------------ */

const pip_app_t *pip_app_current(void)
{
    return s_app;
}

static void back_action(void)
{
    if (!s_app) return;
    if (s_app->on_back && s_app->on_back()) return;
    pip_app_close();
}

static void app_gesture_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_active();
    if (!indev) return;
    if (lv_indev_get_gesture_dir(indev) == LV_DIR_RIGHT) {
        lv_indev_wait_release(indev);
        back_action();
    }
}

void pip_app_open(const pip_app_t *app)
{
    if (s_app) pip_app_close();
    ESP_LOGI(TAG, "open app: %s", app->name);
    s_app = app;
    s_app_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_app_screen, lv_color_black(), 0);
    lv_obj_remove_flag(s_app_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_app_screen, app_gesture_cb, LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(s_app_screen, screen_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
    app->create(s_app_screen);
    lv_screen_load_anim(s_app_screen, LV_SCREEN_LOAD_ANIM_MOVE_LEFT, 200, 0, false);
}

void pip_app_close(void)
{
    if (!s_app) return;
    ESP_LOGI(TAG, "close app: %s", s_app->name);
    if (s_app->destroy) s_app->destroy();
    s_app = NULL;
    s_keep_awake = false;
    lv_obj_t *old = s_app_screen;
    s_app_screen = NULL;
    /* auto_del = true: экран приложения удалится после анимации */
    lv_screen_load_anim(s_home, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT, 200, 0, true);
    (void)old;
}

/* ------------------------------------------------------------------ */
/* Домашний экран                                                     */
/* ------------------------------------------------------------------ */

static const char *const k_wday[] = {"вс", "пн", "вт", "ср", "чт", "пт", "сб"};
static const char *const k_month[] = {"января", "февраля", "марта", "апреля", "мая", "июня",
                                      "июля", "августа", "сентября", "октября", "ноября", "декабря"};

static void update_home(void)
{
    if (pip_time_valid()) {
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        lv_label_set_text_fmt(s_clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
        lv_label_set_text_fmt(s_date, "%s, %d %s", k_wday[tm.tm_wday], tm.tm_mday, k_month[tm.tm_mon]);
    } else {
        lv_label_set_text(s_clock, "--:--");
        if (!pip_net_has_credentials()) lv_label_set_text(s_date, "время: нужен Wi-Fi");
        else if (!pip_net_connected()) lv_label_set_text_fmt(s_date, "нет связи с «%s»", pip_net_ssid());
        else lv_label_set_text(s_date, "синхронизация времени…");
    }

    pip_power_t p = pip_power_get();
    const char *bat = LV_SYMBOL_BATTERY_FULL;
    if (p.percent >= 0) {
        if (p.percent < 15) bat = LV_SYMBOL_BATTERY_EMPTY;
        else if (p.percent < 40) bat = LV_SYMBOL_BATTERY_1;
        else if (p.percent < 65) bat = LV_SYMBOL_BATTERY_2;
        else if (p.percent < 90) bat = LV_SYMBOL_BATTERY_3;
    }
    char pct[16] = "";
    if (p.percent >= 0) snprintf(pct, sizeof(pct), " %d%%", p.percent);
    lv_label_set_text_fmt(s_status, "%s%s%s%s",
                          pip_net_connected() ? LV_SYMBOL_WIFI "  " : "",
                          p.charging ? LV_SYMBOL_CHARGE " " : "",
                          p.battery ? bat : (p.usb ? LV_SYMBOL_USB : ""),
                          p.battery ? pct : "");
}

static void app_icon_cb(lv_event_t *e)
{
    const pip_app_t *app = (const pip_app_t *)lv_event_get_user_data(e);
    pip_app_open(app);
}

/* ---- «Лицо»: реакции на касание и движение ---- */
static const pip_emotion_t k_tap_reactions[] = {
    PIP_EMO_HAPPY, PIP_EMO_JOY, PIP_EMO_LOVE, PIP_EMO_WINK, PIP_EMO_SURPRISED, PIP_EMO_CONFUSED,
};
static int s_demo_emotion = -1;

static void face_mood(void);
static void care_refresh(void);

/* Касание глаз — погладить PIP (спящего — разбудить) */
static void face_click_cb(lv_event_t *e)
{
    bool was_sleeping = pip_pet_sleeping();
    const char *say = NULL;
    pip_emotion_t r = pip_pet_do(PIP_PET_STROKE, &say);
    if (!was_sleeping) {
        size_t n = sizeof(k_tap_reactions) / sizeof(k_tap_reactions[0]);
        r = k_tap_reactions[lv_rand(0, n - 1)];
    }
    pip_face_react(r, 2500);
    if (say) pip_toast(say);
    face_mood();
    care_refresh();
}

/* ---- Уход за PIP: панель снизу (смахнуть глаза вверх) ---- */
static lv_obj_t *s_care, *s_care_bar[PIP_PET_STAT_COUNT], *s_care_sleep_lbl, *s_care_say;
static uint32_t s_care_hide_at;

static void care_refresh(void)
{
    if (!s_care || lv_obj_has_flag(s_care, LV_OBJ_FLAG_HIDDEN)) return;
    for (int i = 0; i < PIP_PET_STAT_COUNT; i++)
        lv_bar_set_value(s_care_bar[i], (int)pip_pet_stat((pip_pet_stat_t)i), LV_ANIM_OFF);
    const char *t = pip_pet_sleeping() ? "Встать" : "Сон";
    if (strcmp(lv_label_get_text(s_care_sleep_lbl), t) != 0) lv_label_set_text(s_care_sleep_lbl, t);
}

static void care_show(bool show)
{
    if (show) {
        lv_obj_remove_flag(s_care, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_care_say, "");
        s_care_hide_at = lv_tick_get() + 10000;
        care_refresh();
    } else {
        lv_obj_add_flag(s_care, LV_OBJ_FLAG_HIDDEN);
    }
}

static void care_btn_cb(lv_event_t *e)
{
    pip_pet_action_t a = (pip_pet_action_t)(uintptr_t)lv_event_get_user_data(e);
    const char *say = NULL;
    pip_emotion_t r = pip_pet_do(a, &say);
    pip_face_react(r, 2500);
    lv_label_set_text(s_care_say, say ? say : "");
    s_care_hide_at = lv_tick_get() + 10000;
    face_mood();
    care_refresh();
}

static void face_tile_gesture_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) return;
    lv_dir_t d = lv_indev_get_gesture_dir(in);
    if (d == LV_DIR_TOP) care_show(true);
    else if (d == LV_DIR_BOTTOM) care_show(false);
}

static lv_obj_t *care_button(lv_obj_t *parent, int x, uint32_t color, const char *text, pip_pet_action_t a)
{
    lv_obj_t *b = pip_round_button(parent, 72, color, text, &pip_font_20);
    lv_obj_align(b, LV_ALIGN_TOP_MID, x, 66);
    lv_obj_add_event_cb(b, care_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)a);
    return b;
}

static void care_build(lv_obj_t *tile)
{
    static const char *const names[PIP_PET_STAT_COUNT] = {"Еда", "Радость", "Бодрость"};
    static const uint32_t colors[PIP_PET_STAT_COUNT] = {0xFF9F0A, 0xFF3D7F, 0x30D158};
    s_care = lv_obj_create(tile);
    lv_obj_remove_style_all(s_care);
    lv_obj_set_size(s_care, PIP_SCREEN_SIZE, 196);
    lv_obj_align(s_care, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(s_care, lv_color_hex(0x111114), 0);
    lv_obj_set_style_bg_opa(s_care, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_care, 40, 0);
    lv_obj_remove_flag(s_care, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_care, LV_OBJ_FLAG_CLICKABLE);   /* касания мимо кнопок не гладят глаза */
    for (int i = 0; i < PIP_PET_STAT_COUNT; i++) {
        int x = (i - 1) * 104;
        lv_obj_t *l = pip_label(s_care, &pip_font_20, 0x9A9AA0, names[i]);
        lv_obj_align(l, LV_ALIGN_TOP_MID, x, 12);
        s_care_bar[i] = lv_bar_create(s_care);
        lv_obj_set_size(s_care_bar[i], 84, 10);
        lv_obj_align(s_care_bar[i], LV_ALIGN_TOP_MID, x, 42);
        lv_bar_set_range(s_care_bar[i], 0, 100);
        lv_obj_set_style_bg_color(s_care_bar[i], lv_color_hex(0x2A2A30), LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_care_bar[i], lv_color_hex(colors[i]), LV_PART_INDICATOR);
    }
    care_button(s_care, -94, 0xC26A00, "Еда", PIP_PET_FEED);
    care_button(s_care, 0, 0xB0245A, "Игра", PIP_PET_PLAY);
    lv_obj_t *sb = care_button(s_care, 94, 0x3A3AA0, "Сон", PIP_PET_SLEEP);
    s_care_sleep_lbl = lv_obj_get_child(sb, 0);
    s_care_say = pip_label(s_care, &pip_font_20, 0xFFFFFF, "");
    lv_obj_align(s_care_say, LV_ALIGN_TOP_MID, 0, 146);
    lv_obj_add_flag(s_care, LV_OBJ_FLAG_HIDDEN);
}

static void face_demo_emotion(void)
{
    /* показать следующую эмоцию с подписью */
    s_demo_emotion = (s_demo_emotion + 1) % PIP_EMO_COUNT;
    pip_face_react((pip_emotion_t)s_demo_emotion, 4000);
    pip_toast(pip_emotion_name((pip_emotion_t)s_demo_emotion));
}

/* ---- Голосовой помощник: держите глаза — говорите, отпустите — ответ ---- */
static lv_obj_t *s_ai_box, *s_ai_text, *s_ai_bar;
static lv_obj_t *s_date_hint;
static uint32_t s_ai_seq;
static uint32_t s_ai_hide_at;    /* lv_tick, когда спрятать ответ; 0 — не прятать */
static bool s_ai_holding;
static bool s_ai_told;
static uint32_t s_ai_shown_at;   /* когда показали ответ — для автопрокрутки */

static void face_long_cb(lv_event_t *e)
{
    if (pip_pet_sleeping()) pip_pet_do(PIP_PET_SLEEP, NULL);   /* заговорили — проснулся */
    if (!pip_assistant_configured()) {
        face_demo_emotion();
        if (PIP_ENABLE_ASSISTANT && !s_ai_told) {
            s_ai_told = true;
            pip_toast("Чтобы говорить с PIP, настройте «Помощник» в приложениях");
        }
        return;
    }
    s_ai_holding = true;
    pip_assistant_listen_start();
}

static void face_release_cb(lv_event_t *e)
{
    if (!s_ai_holding) return;
    s_ai_holding = false;
    pip_assistant_listen_stop();
}

static void ai_box_click_cb(lv_event_t *e)
{
    pip_assistant_dismiss();
}

static void ai_show_box(bool show)
{
    if (show) {
        lv_obj_remove_flag(s_ai_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_date, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_date_hint, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_ai_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_date, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_date_hint, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ai_update(void)
{
    uint32_t seq;
    pip_assistant_state_t st = pip_assistant_state(&seq);
    if (st == PIP_AS_LISTENING) lv_bar_set_value(s_ai_bar, pip_assistant_level(), LV_ANIM_OFF);
    if (s_ai_hide_at && lv_tick_elaps(s_ai_hide_at) < 0x80000000U) {
        s_ai_hide_at = 0;
        pip_assistant_dismiss();
    }
    /* Длинный ответ сам медленно прокручивается вверх (палец может листать и сам) */
    if (st == PIP_AS_ANSWER && lv_tick_elaps(s_ai_shown_at) > 3000 &&
        lv_obj_get_scroll_bottom(s_ai_box) > 0 && !lv_obj_has_state(s_ai_box, LV_STATE_PRESSED)) {
        lv_obj_scroll_by(s_ai_box, 0, -1, LV_ANIM_OFF);
    }
    if (seq == s_ai_seq) return;
    s_ai_seq = seq;

    static char text[1024];
    pip_emotion_t emo;
    pip_assistant_result(text, sizeof(text), &emo);
    s_ai_hide_at = 0;
    lv_obj_set_style_text_color(s_ai_text, lv_color_hex(0xFFFFFF), 0);
    switch (st) {
    case PIP_AS_IDLE:
        ai_show_box(false);
        s_ai_awake = false;
        break;
    case PIP_AS_LISTENING:
        lv_label_set_text(s_ai_text, PIP_SYMBOL_MIC "  Слушаю… отпустите, когда закончите");
        lv_obj_remove_flag(s_ai_bar, LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(s_ai_bar, 0, LV_ANIM_OFF);
        ai_show_box(true);
        pip_face_react(PIP_EMO_SURPRISED, 15000);
        s_ai_awake = true;
        break;
    case PIP_AS_THINKING:
        lv_label_set_text(s_ai_text, "Думаю…");
        lv_obj_add_flag(s_ai_bar, LV_OBJ_FLAG_HIDDEN);
        ai_show_box(true);
        pip_face_react(PIP_EMO_CONFUSED, 60000);
        s_ai_awake = true;
        break;
    case PIP_AS_ANSWER:
    case PIP_AS_ERROR:
        lv_label_set_text(s_ai_text, text);
        if (st == PIP_AS_ERROR) lv_obj_set_style_text_color(s_ai_text, lv_color_hex(0xFFB340), 0);
        lv_obj_add_flag(s_ai_bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_scroll_to_y(s_ai_box, 0, LV_ANIM_OFF);
        s_ai_shown_at = lv_tick_get();
        ai_show_box(true);
        pip_face_react(emo, st == PIP_AS_ERROR ? 4000 : 10000);
        if (st == PIP_AS_ANSWER) pip_pet_do(PIP_PET_TALK, NULL);   /* поговорили — веселее */
        /* время на чтение: 20 с + 60 мс на символ, не больше 2 минут */
        uint32_t ms = 20000 + strlen(text) * 60;
        if (ms > 120000) ms = 120000;
        s_ai_hide_at = lv_tick_get() + ms;
        if (s_ai_hide_at == 0) s_ai_hide_at = 1;
        s_ai_awake = true;
        break;
    }
}

static void face_sensors(void)
{
    float a[3], w[3];
    if (!pip_imu_read(a, w)) return;
    /* Оси датчика: X — к верхнему краю экрана, Y — к левому.
     * Зрачки «скатываются» в сторону наклона. */
    pip_face_look(a[1] * 1.8f, a[0] * 1.8f);
    float g = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    static uint32_t s_shaken_at;
    if (fabsf(g - 1.0f) > 0.9f && lv_tick_elaps(s_shaken_at) > 3000) {   /* потрясли */
        s_shaken_at = lv_tick_get();
        pip_face_react(pip_pet_do(PIP_PET_SHAKE, NULL), 2500);
    }
}

/* Настроение глаз = самочувствие питомца (+ батарея). Если PIP чего-то хочет,
 * вместо даты написано, чего именно. */
static void face_mood(void)
{
    pip_power_t p = pip_power_get();
    const char *status = NULL;
    pip_emotion_t mood = pip_pet_mood(&status);
    if (p.battery && !p.charging && p.percent >= 0 && p.percent < 15) mood = PIP_EMO_SAD;
    else if (p.charging && mood == PIP_EMO_NEUTRAL) mood = PIP_EMO_HAPPY;
    pip_face_set_mood(mood);
    if (status) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s  " LV_SYMBOL_UP, status);
        lv_label_set_text(s_date, buf);
        lv_obj_set_style_text_color(s_date, lv_color_hex(0xFF9F0A), 0);
    } else {
        lv_obj_set_style_text_color(s_date, lv_color_hex(0x8AB4F8), 0);
    }
}

static lv_obj_t *s_tiles;
static lv_obj_t *s_tile_face;

/* Экран-сетка круглых значков (игры, приложения) */
static void build_grid(lv_obj_t *tile, const char *title_text, const pip_app_t *const *list, size_t n)
{
    lv_obj_t *title = pip_label(tile, &pip_font_20, 0x9A9AA0, title_text);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 26);
    lv_obj_t *grid = lv_obj_create(tile);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, 360, PIP_SCREEN_SIZE - 60);
    lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_pad_top(grid, 40, 0);
    lv_obj_set_style_pad_bottom(grid, 110, 0);
    lv_obj_set_style_pad_row(grid, 6, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_OFF);

    for (size_t i = 0; i < n; i++) {
        const pip_app_t *app = list[i];
        lv_obj_t *item = lv_obj_create(grid);
        lv_obj_remove_style_all(item);
        lv_obj_set_size(item, 116, 124);
        lv_obj_remove_flag(item, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(item, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_t *b;
        if (app->image) {
            b = lv_image_create(item);
            lv_image_set_src(b, app->image);
            lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
            lv_obj_set_style_image_recolor(b, lv_color_black(), LV_STATE_PRESSED);   /* нажали — темнее */
            lv_obj_set_style_image_recolor_opa(b, LV_OPA_40, LV_STATE_PRESSED);
            lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 0);
        } else {
            b = pip_round_button(item, 84, app->color, app->icon,
                                 app->icon_font ? app->icon_font : &pip_font_icons);
            lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 2);
        }
        lv_obj_add_event_cb(b, app_icon_cb, LV_EVENT_SHORT_CLICKED, (void *)app);
        lv_obj_t *l = pip_label(item, &pip_font_20, 0xD0D0D0, app->name);
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 94);
    }
}

static void build_home(void)
{
    s_home = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_home, lv_color_black(), 0);
    lv_obj_remove_flag(s_home, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_home, screen_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);

    /* Экраны листаются пальцем: 0 — часы с «лицом», 1 — дом, 2 — игры, 3 — приложения */
    s_tiles = lv_tileview_create(s_home);
    lv_obj_set_style_bg_opa(s_tiles, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(s_tiles, LV_SCROLLBAR_MODE_OFF);
    s_tile_face = lv_tileview_add_tile(s_tiles, 0, 0, LV_DIR_RIGHT);
    lv_obj_t *t_home = lv_tileview_add_tile(s_tiles, 1, 0, LV_DIR_LEFT | LV_DIR_RIGHT);
    lv_obj_t *t_games = lv_tileview_add_tile(s_tiles, 2, 0, LV_DIR_LEFT | LV_DIR_RIGHT);
    lv_obj_t *t_apps = lv_tileview_add_tile(s_tiles, 3, 0, LV_DIR_LEFT);

    /* ---- экран 1: лицо и часы ---- */
    lv_obj_t *face = pip_face_create(s_tile_face);
    lv_obj_add_flag(face, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(face, face_click_cb, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(face, face_long_cb, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_event_cb(face, face_release_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(face, face_release_cb, LV_EVENT_PRESS_LOST, NULL);

    s_clock = pip_label(s_tile_face, &pip_font_44, 0xFFFFFF, "--:--");
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 46);
    s_status = pip_label(s_tile_face, &pip_font_20, 0x9A9AA0, "");
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 18);
    s_date = pip_label(s_tile_face, &pip_font_20, 0x8AB4F8, "");
    lv_obj_align(s_date, LV_ALIGN_BOTTOM_MID, 0, -62);
    s_date_hint = pip_label(s_tile_face, &pip_font_20, 0x55555C, "дом и игры " LV_SYMBOL_RIGHT);
    lv_obj_align(s_date_hint, LV_ALIGN_BOTTOM_MID, 0, -30);

    /* Окошко помощника: «Слушаю…», «Думаю…» или ответ. Касание — спрятать. */
    s_ai_box = lv_obj_create(s_tile_face);
    lv_obj_remove_style_all(s_ai_box);
    lv_obj_set_size(s_ai_box, 296, 124);
    lv_obj_align(s_ai_box, LV_ALIGN_BOTTOM_MID, 0, -46);
    lv_obj_set_style_bg_color(s_ai_box, lv_color_hex(0x111114), 0);
    lv_obj_set_style_bg_opa(s_ai_box, LV_OPA_90, 0);
    lv_obj_set_style_radius(s_ai_box, 26, 0);
    lv_obj_set_style_pad_hor(s_ai_box, 14, 0);
    lv_obj_set_style_pad_ver(s_ai_box, 12, 0);
    lv_obj_set_style_pad_row(s_ai_box, 10, 0);
    lv_obj_set_flex_flow(s_ai_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_ai_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(s_ai_box, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_ai_box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(s_ai_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_ai_box, ai_box_click_cb, LV_EVENT_SHORT_CLICKED, NULL);
    s_ai_text = pip_label(s_ai_box, &pip_font_20, 0xFFFFFF, "");
    lv_obj_set_width(s_ai_text, lv_pct(100));
    lv_label_set_long_mode(s_ai_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_ai_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(s_ai_text, 3, 0);
    s_ai_bar = lv_bar_create(s_ai_box);
    lv_obj_set_size(s_ai_bar, 180, 10);
    lv_bar_set_range(s_ai_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ai_bar, lv_color_hex(0x333338), 0);
    lv_obj_set_style_bg_color(s_ai_bar, lv_color_hex(0x5E5CE6), LV_PART_INDICATOR);
    lv_obj_add_flag(s_ai_bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_ai_box, LV_OBJ_FLAG_HIDDEN);

    /* Уход за PIP-тамагочи: смахнуть глаза вверх */
    pip_pet_init();
    care_build(s_tile_face);
    lv_obj_add_event_cb(s_tile_face, face_tile_gesture_cb, LV_EVENT_GESTURE, NULL);

    /* ---- экраны 2–4: умный дом, игры, приложения ---- */
    pip_home_build(t_home);
    build_grid(t_games, "Игры", pip_games, pip_games_count);
    build_grid(t_apps, "Приложения", pip_apps, pip_apps_count);

    update_home();
    face_mood();
    lv_screen_load(s_home);
}

/* ------------------------------------------------------------------ */
/* Периодические задачи (в потоке LVGL)                               */
/* ------------------------------------------------------------------ */

static void tick_fast(lv_timer_t *t)
{
    ai_update();
    /* Кнопка BOOT (GPIO0, нажата = 0) — «Назад», заодно будит экран */
    bool boot = gpio_get_level(BOOT_BUTTON_GPIO) == 0;
    if (boot && !s_boot_prev) {
        if (!s_screen_on) pip_screen_wake();
        else back_action();
    }
    s_boot_prev = boot;

    /* Короткое нажатие PWR — выключить/включить экран, как на часах */
    if (pip_power_key_short_pressed()) {
        if (s_screen_on) screen_off();
        else pip_screen_wake();
    }

    /* Автоотключение экрана */
    uint32_t idle_ms = lv_display_get_inactive_time(NULL);
    uint16_t timeout = pip_settings()->screen_timeout_s;
    if (s_screen_on && timeout && !s_keep_awake && !s_ai_awake && idle_ms > timeout * 1000U) {
        screen_off();
    } else if (!s_screen_on && idle_ms < 150) {
        pip_screen_wake();   /* коснулись экрана */
    }
}

static void tick_slow(lv_timer_t *t)
{
    pip_pet_update();
    if (lv_screen_active() == s_home) {
        update_home();
        face_mood();
        care_refresh();
        if (s_care_hide_at && lv_tick_elaps(s_care_hide_at) < 0x80000000U) {
            s_care_hide_at = 0;
            care_show(false);
        }
        static bool s_hint_done;
        if (!s_hint_done && s_screen_on) {
            s_hint_done = true;
            if (!pip_store_get("pet_hint", 0)) {
                pip_store_set("pet_hint", 1);
                pip_toast("PIP теперь живой: смахни глаза вверх, чтобы покормить и поиграть");
            }
        }
    }
}

static void tick_face(lv_timer_t *t)
{
    if (s_screen_on && lv_screen_active() == s_home && lv_tileview_get_tile_active(s_tiles) == s_tile_face) {
        face_sensors();
    }
}

/* Контроллер AMOLED (CO5300) рисует только области с чётными координатами.
 * BSP это уже делает; дублируем для надёжности — иначе на экране остаются «полосы». */
static void round_area_cb(lv_event_t *e)
{
    lv_area_t *a = (lv_area_t *)lv_event_get_param(e);
    if (!a) return;
    a->x1 &= ~1;
    a->y1 &= ~1;
    a->x2 |= 1;
    a->y2 |= 1;
}

/* После смены экрана перерисовать его целиком — никаких «хвостов» от прошлого */
static void screen_loaded_cb(lv_event_t *e)
{
    lv_obj_invalidate(lv_event_get_target_obj(e));
}

void pip_os_start(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOOT_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);

    bsp_display_lock(-1);
    lv_display_t *disp = lv_display_get_default();
    lv_theme_t *th = lv_theme_default_init(disp, lv_color_hex(0x3D7BFD), lv_color_hex(0x00C2A8),
                                           true, &pip_font_20);
    lv_display_set_theme(disp, th);
    lv_display_add_event_cb(disp, round_area_cb, LV_EVENT_INVALIDATE_AREA, NULL);
    build_home();
    lv_timer_create(tick_fast, 50, NULL);
    lv_timer_create(tick_slow, 1000, NULL);
    lv_timer_create(tick_face, 100, NULL);
    bsp_display_unlock();
}
