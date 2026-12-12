/*
 * Приложение «ТВ-мышь»: часы становятся Bluetooth-мышью для телевизора,
 * курсор двигается поворотами руки (гироскоп).
 *
 *   Поворот влево/вправо  → курсор влево/вправо
 *   Наклон вверх/вниз     → курсор вверх/вниз
 *   Тап по кругу          → клик (пока палец на экране, курсор замирает)
 *   Свайп вверх/вниз      → прокрутка колесом
 *   Долгое нажатие        → удерживать кнопку (перетаскивание), курсор двигается
 *   Кнопки: Назад, Домой, Пауза курсора, Громкость −/+
 *   Выход: кнопка BOOT
 *
 * Работает в любой ориентации: горизонталь берётся относительно силы тяжести,
 * поэтому часы можно держать экраном вверх или экраном к себе.
 */
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "pip_os.h"
#include "ble_mouse.h"

static const char *TAG = "tvmouse";

/* ---------- общее состояние (UI ↔ поток гироскопа) ---------- */
static volatile bool s_running;
static volatile bool s_task_alive;
static volatile bool s_touching;     /* палец на круге — курсор стоит */
static volatile bool s_paused;       /* пауза курсора кнопкой */
static volatile bool s_calibrating;
static volatile bool s_recenter = true;  /* запомнить текущее положение как «центр» */

/* ---------- UI ---------- */
static lv_obj_t *s_status;
static lv_obj_t *s_pad;
static lv_obj_t *s_pad_label;
static lv_obj_t *s_pause_btn;
static lv_timer_t *s_ui_timer;

/* состояние жеста на круге */
static lv_point_t s_start;
static int32_t s_last_y;
static int32_t s_scroll_acc;
static bool s_moved;
static bool s_scrolling;
static bool s_dragging;

/* ------------------------------------------------------------------ */
/* Поток гироскопа: 100 раз в секунду превращает поворот руки в dx/dy */
/* ------------------------------------------------------------------ */

#define LOOP_MS        10
#define DEADZONE_DPS   1.5f
#define STILL_DPS      3.0f
#define TILT_DEADZONE_DEG 3.0f

static float apply_deadzone(float v)
{
    if (fabsf(v) < DEADZONE_DPS) return 0.0f;
    return v > 0 ? v - DEADZONE_DPS : v + DEADZONE_DPS;
}

static void motion_task(void *arg)
{
    float a[3], w[3];
    float bias[3] = {0, 0, 0};
    float g[3] = {0, 0, 1};
    float acc_x = 0, acc_y = 0;
    float g0[3] = {0, 0, 1};

    /* 1) Калибровка нуля гироскопа: ~1 с, часы лучше не трогать */
    s_calibrating = true;
    int n = 0;
    float sum[3] = {0, 0, 0};
    for (int i = 0; i < 100 && s_running; i++) {
        if (pip_imu_read(a, w)) {
            for (int k = 0; k < 3; k++) {
                sum[k] += w[k];
                g[k] = a[k];
            }
            n++;
        }
        vTaskDelay(pdMS_TO_TICKS(LOOP_MS));
    }
    if (n > 0) for (int k = 0; k < 3; k++) bias[k] = sum[k] / n;
    ESP_LOGI(TAG, "gyro bias: %.2f %.2f %.2f", bias[0], bias[1], bias[2]);
    s_calibrating = false;

    /* 2) Основной цикл */
    TickType_t last = xTaskGetTickCount();
    while (s_running) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(LOOP_MS));
        if (!pip_imu_read(a, w)) continue;

        /* сила тяжести (сглаженная) — чтобы знать, где «верх» */
        for (int k = 0; k < 3; k++) g[k] += 0.05f * (a[k] - g[k]);
        float gn = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
        if (gn < 0.3f) continue;

        for (int k = 0; k < 3; k++) w[k] -= bias[k];

        /* медленная подстройка нуля, когда часы лежат неподвижно */
        float an = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (fabsf(w[0]) < STILL_DPS && fabsf(w[1]) < STILL_DPS && fabsf(w[2]) < STILL_DPS &&
            fabsf(an - 1.0f) < 0.05f) {
            for (int k = 0; k < 3; k++) bias[k] += 0.01f * w[k];
        }

        /* Оси датчика относительно экрана (как в примере Waveshare 04_Immersive_block):
         * ось X датчика смотрит к верхнему краю экрана, ось Y — к левому.
         * R — «вправо по экрану» в координатах датчика = (0, -1, 0). */
        /* поворот вокруг вертикали (рыскание) и наклон вокруг оси «вправо» */
        float yaw = (w[0] * g[0] + w[1] * g[1] + w[2] * g[2]) / gn;
        float pitch = -w[1];   /* ω · R */
        float gu[3] = {g[0] / gn, g[1] / gn, g[2] / gn};

        if (s_recenter) {               /* запомнить «нулевое» положение для режима наклона */
            for (int k = 0; k < 3; k++) g0[k] = gu[k];
            s_recenter = false;
        }

        if (s_touching || s_paused || !ble_mouse_connected()) {
            acc_x = acc_y = 0;
            continue;
        }

        const pip_settings_t *st = pip_settings();
        if (st->mouse_mode == 2) {      /* режим «Палец»: курсор ведёт сенсорный круг */
            acc_x = acc_y = 0;
            continue;
        }
        float dx, dy;
        if (st->mouse_mode == 1) {
            /* ---- Наклон: как джойстик. Чем сильнее наклон от исходного
             * положения, тем быстрее едет курсор. Руку поднимать не нужно. ---- */
            /* вектор поворота от g0 к текущей «вертикали» (малые углы) */
            float v[3] = {g0[1] * gu[2] - g0[2] * gu[1],
                          g0[2] * gu[0] - g0[0] * gu[2],
                          g0[0] * gu[1] - g0[1] * gu[0]};
            /* наклон вокруг оси R (вверх-вниз) и вокруг оси R × g0 (влево-вправо) */
            float ax_[3] = {-g0[2], 0.0f, g0[0]};
            float an2 = sqrtf(ax_[0] * ax_[0] + ax_[2] * ax_[2]);
            float horiz = an2 > 0.3f ? -(v[0] * ax_[0] + v[2] * ax_[2]) / an2 : 0.0f;
            float vert = v[1];     /* −(v · R) */
            float hx = asinf(fmaxf(-1.0f, fminf(1.0f, horiz))) * 57.3f;
            float vy = asinf(fmaxf(-1.0f, fminf(1.0f, vert))) * 57.3f;
            float kt = 0.1f * st->mouse_speed;
            float tx = fabsf(hx) > TILT_DEADZONE_DEG ? powf(fabsf(hx) - TILT_DEADZONE_DEG, 1.3f) : 0.0f;
            float ty = fabsf(vy) > TILT_DEADZONE_DEG ? powf(fabsf(vy) - TILT_DEADZONE_DEG, 1.3f) : 0.0f;
            dx = (hx > 0 ? tx : -tx) * kt;
            dy = (vy > 0 ? ty : -ty) * kt;
        } else {
            /* ---- Поворот руки (гироскоп) ---- */
            yaw = apply_deadzone(yaw);
            pitch = apply_deadzone(pitch);
            float k = 5.0f * st->mouse_speed;          /* пикселей на градус */
            float speed = sqrtf(yaw * yaw + pitch * pitch);
            float accel = 0.6f + fminf(speed / 150.0f, 1.0f);  /* медленно — точно, быстро — далеко */
            float dt = LOOP_MS / 1000.0f;
            /* опускаете верхний край — курсор вниз */
            dx = -yaw * dt * k * accel;
            dy = -pitch * dt * k * accel;
        }
        if (st->mouse_invert_x) dx = -dx;
        if (st->mouse_invert_y) dy = -dy;

        acc_x += dx;
        acc_y += dy;
        int ix = (int)acc_x, iy = (int)acc_y;
        if (ix || iy) {
            if (ix > 127) ix = 127;
            if (ix < -127) ix = -127;
            if (iy > 127) iy = 127;
            if (iy < -127) iy = -127;
            acc_x -= ix;
            acc_y -= iy;
            ble_mouse_move((int8_t)ix, (int8_t)iy, 0);
        }
    }
    s_task_alive = false;
    vTaskDelete(NULL);
}

/* ------------------------------------------------------------------ */
/* Сенсорный круг                                                     */
/* ------------------------------------------------------------------ */

/* Режим «Палец»: круг работает как тачпад ноутбука */
static lv_point_t s_last;
static float s_fx, s_fy;

static void touchpad_event(lv_event_code_t code, lv_point_t p)
{
    switch (code) {
    case LV_EVENT_PRESSED:
        s_start = s_last = p;
        s_fx = s_fy = 0;
        s_moved = s_dragging = false;
        break;
    case LV_EVENT_PRESSING: {
        int32_t sx = p.x - s_start.x, sy = p.y - s_start.y;
        if (!s_moved && (sx * sx + sy * sy) > 10 * 10) s_moved = true;
        if (s_moved || s_dragging) {
            const pip_settings_t *st = pip_settings();
            float k = 0.5f * st->mouse_speed;            /* скорость 5 → 2.5 пикселя ТВ на пиксель */
            float dx = (p.x - s_last.x) * k, dy = (p.y - s_last.y) * k;
            float sp = sqrtf(dx * dx + dy * dy);
            if (sp > 12) { dx *= 1.5f; dy *= 1.5f; }      /* быстрое движение — дальше */
            if (st->mouse_invert_x) dx = -dx;
            if (st->mouse_invert_y) dy = -dy;
            s_fx += dx;
            s_fy += dy;
            int ix = (int)s_fx, iy = (int)s_fy;
            if (ix || iy) {
                ix = ix > 127 ? 127 : (ix < -127 ? -127 : ix);
                iy = iy > 127 ? 127 : (iy < -127 ? -127 : iy);
                s_fx -= ix;
                s_fy -= iy;
                ble_mouse_move((int8_t)ix, (int8_t)iy, 0);
            }
        }
        s_last = p;
        break;
    }
    case LV_EVENT_LONG_PRESSED:
        if (!s_moved) {                       /* долгое нажатие — зажать кнопку и тащить */
            s_dragging = true;
            ble_mouse_buttons(MOUSE_BTN_LEFT);
            lv_obj_set_style_bg_color(s_pad, lv_color_hex(0x1A3A6B), 0);
        }
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        if (s_dragging) {
            ble_mouse_buttons(0);
            lv_obj_set_style_bg_color(s_pad, lv_color_hex(0x1C1C1E), 0);
        } else if (!s_moved && code == LV_EVENT_RELEASED) {
            ble_mouse_click(MOUSE_BTN_LEFT);
        }
        s_dragging = false;
        break;
    default:
        break;
    }
}

static void pad_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t p = {0};
    if (indev) lv_indev_get_point(indev, &p);
    if (pip_settings()->mouse_mode == 2) {
        touchpad_event(code, p);
        return;
    }

    switch (code) {
    case LV_EVENT_PRESSED:
        s_start = p;
        s_last_y = p.y;
        s_scroll_acc = 0;
        s_moved = s_scrolling = s_dragging = false;
        s_touching = true;
        break;
    case LV_EVENT_PRESSING: {
        int32_t dx = p.x - s_start.x, dy = p.y - s_start.y;
        if (!s_moved && (dx * dx + dy * dy) > 18 * 18) {
            s_moved = true;
            s_scrolling = !s_dragging && LV_ABS(dy) > LV_ABS(dx);
        }
        if (s_scrolling) {
            s_scroll_acc += p.y - s_last_y;
            while (s_scroll_acc >= 28) {      /* палец вниз — прокрутка вверх */
                ble_mouse_move(0, 0, 1);
                s_scroll_acc -= 28;
            }
            while (s_scroll_acc <= -28) {     /* палец вверх — прокрутка вниз */
                ble_mouse_move(0, 0, -1);
                s_scroll_acc += 28;
            }
        }
        s_last_y = p.y;
        break;
    }
    case LV_EVENT_LONG_PRESSED:
        if (!s_moved) {
            s_dragging = true;
            s_touching = false;               /* курсор снова двигается */
            ble_mouse_buttons(MOUSE_BTN_LEFT);
            lv_obj_set_style_bg_color(s_pad, lv_color_hex(0x1A3A6B), 0);
        }
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        if (s_dragging) {
            ble_mouse_buttons(0);
            lv_obj_set_style_bg_color(s_pad, lv_color_hex(0x1C1C1E), 0);
        } else if (!s_moved && code == LV_EVENT_RELEASED) {
            ble_mouse_click(MOUSE_BTN_LEFT);
        }
        s_dragging = false;
        s_touching = false;
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Кнопки                                                             */
/* ------------------------------------------------------------------ */

static void consumer_cb(lv_event_t *e)
{
    uint16_t usage = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
    ble_mouse_consumer(usage);
}

static lv_obj_t *s_mode_label;

static void update_mode_label(void)
{
    static const char *const k_modes[] = {
        PIP_SYMBOL_HAND " Поворот", PIP_SYMBOL_CROSSHAIRS " Наклон", PIP_SYMBOL_POINTER " Палец",
    };
    uint8_t m = pip_settings()->mouse_mode;
    lv_label_set_text(s_mode_label, k_modes[m < 3 ? m : 0]);
}

static void mode_cb(lv_event_t *e)
{
    pip_settings_t *st = pip_settings();
    st->mouse_mode = (st->mouse_mode + 1) % 3;     /* Поворот → Наклон → Палец */
    pip_settings_save();
    s_recenter = true;
    update_mode_label();
}

static void pause_cb(lv_event_t *e)
{
    s_paused = !s_paused;
    if (!s_paused) s_recenter = true;
    lv_obj_set_style_bg_color(s_pause_btn, lv_color_hex(s_paused ? 0xC77700 : 0x2A2A2A), 0);
}

static lv_obj_t *small_btn(lv_obj_t *scr, int x, int y, const char *sym, lv_event_cb_t cb, void *ud)
{
    lv_obj_t *b = pip_round_button(scr, 66, 0x2A2A2A, sym, &pip_font_28);
    lv_obj_set_pos(b, x - 33, y - 33);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}

/* ------------------------------------------------------------------ */
/* Обновление надписей                                                */
/* ------------------------------------------------------------------ */

static void ui_tick(lv_timer_t *t)
{
    if (!ble_mouse_started()) {
        lv_obj_set_style_text_color(s_status, lv_color_hex(0xFF9F0A), 0);
        lv_label_set_text(s_status, ble_mouse_failed() ? LV_SYMBOL_WARNING " Bluetooth не запустился"
                                                       : LV_SYMBOL_BLUETOOTH " Bluetooth запускается…");
        return;
    }
    if (ble_mouse_connected()) {
        lv_obj_set_style_text_color(s_status, lv_color_hex(0x34C759), 0);
        lv_label_set_text(s_status, LV_SYMBOL_BLUETOOTH " Подключено к ТВ");
        if (s_calibrating) lv_label_set_text(s_pad_label, "Калибровка…\nне двигайте часы");
        else if (s_paused) lv_label_set_text(s_pad_label, "Курсор на паузе");
        else if (pip_settings()->mouse_mode == 2)
            lv_label_set_text(s_pad_label, "Водите пальцем\nТап — клик\nДолго — перетащить");
        else lv_label_set_text(s_pad_label, "Тап — клик\nСвайп — прокрутка\nДолго — перетащить");
    } else {
        lv_obj_set_style_text_color(s_status, lv_color_hex(0xFF9F0A), 0);
        lv_label_set_text(s_status, LV_SYMBOL_BLUETOOTH " Ждём телевизор…");
        lv_label_set_text(s_pad_label,
                          "На ТВ откройте\nсписок Bluetooth-\nустройств и выберите\n«" BLE_MOUSE_NAME "»");
    }
}

/* ------------------------------------------------------------------ */
/* Жизненный цикл приложения                                          */
/* ------------------------------------------------------------------ */

static void tvmouse_create(lv_obj_t *scr)
{
    ble_mouse_start();
    pip_keep_awake(true);   /* экран не гаснет, пока открыта мышь */

    s_status = pip_label(scr, &pip_font_20, 0xFF9F0A, "");
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 28);

    /* Переключатель режима: «Поворот» руки или «Наклон» (джойстик) */
    lv_obj_t *mb = lv_button_create(scr);
    lv_obj_set_size(mb, 170, 42);
    lv_obj_align(mb, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_radius(mb, 21, 0);
    lv_obj_set_style_bg_color(mb, lv_color_hex(0x2A2A2A), 0);
    lv_obj_add_event_cb(mb, mode_cb, LV_EVENT_CLICKED, NULL);
    s_mode_label = pip_label(mb, &pip_font_20, 0xFFFFFF, "");
    lv_obj_center(s_mode_label);
    update_mode_label();

    /* Большой сенсорный круг в центре */
    s_pad = lv_obj_create(scr);
    lv_obj_set_size(s_pad, 236, 236);
    lv_obj_align(s_pad, LV_ALIGN_CENTER, 0, -4);
    lv_obj_set_style_radius(s_pad, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_pad, lv_color_hex(0x1C1C1E), 0);
    lv_obj_set_style_border_color(s_pad, lv_color_hex(0x3D7BFD), 0);
    lv_obj_set_style_border_width(s_pad, 2, 0);
    lv_obj_remove_flag(s_pad, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_pad, LV_OBJ_FLAG_GESTURE_BUBBLE);   /* свайпы — для прокрутки */
    lv_obj_add_flag(s_pad, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_pad, pad_cb, LV_EVENT_ALL, NULL);

    s_pad_label = pip_label(s_pad, &pip_font_20, 0xC8C8C8, "");
    lv_obj_set_style_text_align(s_pad_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(s_pad_label);
    lv_obj_remove_flag(s_pad_label, LV_OBJ_FLAG_CLICKABLE);

    /* Громкость — слева и справа от круга */
    small_btn(scr, 52, 215, LV_SYMBOL_VOLUME_MID, consumer_cb, (void *)(uintptr_t)CC_VOLUME_DOWN);
    small_btn(scr, 414, 215, LV_SYMBOL_VOLUME_MAX, consumer_cb, (void *)(uintptr_t)CC_VOLUME_UP);

    /* Нижний ряд: Назад, Домой, Пауза */
    small_btn(scr, 148, 392, PIP_SYMBOL_UNDO, consumer_cb, (void *)(uintptr_t)CC_AC_BACK);
    small_btn(scr, 233, 410, LV_SYMBOL_HOME, consumer_cb, (void *)(uintptr_t)CC_AC_HOME);
    s_pause_btn = small_btn(scr, 318, 392, LV_SYMBOL_PAUSE, pause_cb, NULL);

    s_paused = false;
    s_touching = false;
    s_recenter = true;
    s_running = true;
    s_task_alive = true;
    if (xTaskCreate(motion_task, "air_mouse", 4096, NULL, 5, NULL) != pdPASS) {
        s_running = false;
        s_task_alive = false;
    }
    s_ui_timer = lv_timer_create(ui_tick, 300, NULL);
    ui_tick(s_ui_timer);
}

static void tvmouse_destroy(void)
{
    s_running = false;
    for (int i = 0; i < 50 && s_task_alive; i++) vTaskDelay(pdMS_TO_TICKS(10));
    if (s_ui_timer) lv_timer_delete(s_ui_timer);
    s_ui_timer = NULL;
    if (s_dragging) ble_mouse_buttons(0);
    s_dragging = false;
    pip_keep_awake(false);
    /* Bluetooth не выключаем: ТВ останется «сопряжён», повторный вход — мгновенный */
}

const pip_app_t tvmouse_app = {
    .name = "ТВ-мышь",
    .icon = PIP_SYMBOL_TV,
    .color = 0x3D7BFD,
    .create = tvmouse_create,
    .destroy = tvmouse_destroy,
};
