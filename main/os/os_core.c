/*
 * Ядро PIP OS: домашний экран (часы + кольцо приложений), запуск/закрытие
 * приложений, жесты, кнопки, автоматическое выключение экрана.
 */
#include <time.h>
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

static void build_home(void)
{
    s_home = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_home, lv_color_black(), 0);
    lv_obj_remove_flag(s_home, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_home, screen_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);

    s_status = pip_label(s_home, &pip_font_20, 0xB0B0B0, "");
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 36);

    s_clock = pip_label(s_home, &pip_font_clock, 0xFFFFFF, "--:--");
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 72);

    s_date = pip_label(s_home, &pip_font_20, 0x8AB4F8, "");
    lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 182);

    /* Приложения — карусель в нижней половине круга: листайте влево/вправо */
    lv_obj_t *car = lv_obj_create(s_home);
    lv_obj_remove_style_all(car);   /* без рамок и полос прокрутки темы */
    lv_obj_set_size(car, PIP_SCREEN_SIZE, 200);
    lv_obj_set_pos(car, 0, 228);
    const int item_w = 140;
    lv_obj_set_style_pad_hor(car, (PIP_SCREEN_SIZE - item_w) / 2, 0);
    lv_obj_set_style_pad_column(car, 6, 0);
    lv_obj_set_flex_flow(car, LV_FLEX_FLOW_ROW);
    lv_obj_set_scroll_dir(car, LV_DIR_HOR);
    lv_obj_set_scroll_snap_x(car, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(car, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(car, LV_OBJ_FLAG_SCROLL_ONE);

    for (size_t i = 0; i < pip_apps_count; i++) {
        const pip_app_t *app = pip_apps[i];
        lv_obj_t *item = lv_obj_create(car);
        lv_obj_remove_style_all(item);
        lv_obj_set_size(item, item_w, 190);
        lv_obj_remove_flag(item, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(item, LV_OBJ_FLAG_EVENT_BUBBLE);

        lv_obj_t *b = pip_round_button(item, 110, app->color, app->icon, &pip_font_icons);
        lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 8);
        lv_obj_add_flag(b, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
        lv_obj_add_event_cb(b, app_icon_cb, LV_EVENT_SHORT_CLICKED, (void *)app);
        lv_obj_t *l = pip_label(item, &pip_font_20, 0xD0D0D0, app->name);
        lv_obj_align_to(l, b, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);
    }

    update_home();
    lv_screen_load(s_home);
}

/* ------------------------------------------------------------------ */
/* Периодические задачи (в потоке LVGL)                               */
/* ------------------------------------------------------------------ */

static void tick_fast(lv_timer_t *t)
{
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
    if (s_screen_on && timeout && !s_keep_awake && idle_ms > timeout * 1000U) {
        screen_off();
    } else if (!s_screen_on && idle_ms < 150) {
        pip_screen_wake();   /* коснулись экрана */
    }
}

static void tick_slow(lv_timer_t *t)
{
    if (lv_screen_active() == s_home) update_home();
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
    bsp_display_unlock();
}
