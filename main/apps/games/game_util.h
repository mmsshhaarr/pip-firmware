/*
 * Мелкие помощники для игр: кружки, надпись-«табличка», слой касаний.
 */
#pragma once
#include <math.h>
#include "pip_os.h"

#define GU_C ((float)PIP_CENTER)

/* Сплошной кружок диаметром d */
static inline lv_obj_t *gu_dot(lv_obj_t *parent, int d, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

/* Поставить объект размером d центром в точку (x, y) */
static inline void gu_place(lv_obj_t *o, float x, float y, int d)
{
    lv_obj_set_pos(o, (int)lroundf(x) - d / 2, (int)lroundf(y) - d / 2);
}

/* Кольцо (окружность-рамка) диаметром d по центру экрана */
static inline lv_obj_t *gu_ring(lv_obj_t *parent, int d, int width, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(o, width, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(o);
    return o;
}

/* Дуга по центру экрана: радиус r (по середине толщины), толщина w */
static inline lv_obj_t *gu_arc(lv_obj_t *parent, int r, int w, uint32_t color, bool rounded)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_remove_style_all(a);
    lv_obj_set_size(a, 2 * r + w, 2 * r + w);
    lv_obj_center(a);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_arc_set_rotation(a, 0);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, w, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(a, rounded, LV_PART_INDICATOR);
    return a;
}

/* Табличка с текстом посередине экрана (старт / конец игры) */
static inline lv_obj_t *gu_banner(lv_obj_t *parent)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 330, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(box, 28, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x101014), 0);
    lv_obj_set_style_pad_all(box, 18, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(box);
    lv_obj_t *l = pip_label(box, &pip_font_28, 0xFFFFFF, "");
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    return box;
}

static inline void gu_banner_show(lv_obj_t *box, const char *text)
{
    lv_label_set_text(lv_obj_get_child(box, 0), text);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(box);
}

static inline void gu_banner_hide(lv_obj_t *box)
{
    lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);
}

/* Прозрачный слой касаний на весь экран. Свайпы с него не уходят в ОС
 * (иначе палец, ведущий ракетку, «закрывал» бы игру) — их обрабатывает cb. */
static inline lv_obj_t *gu_touch_layer(lv_obj_t *scr, lv_event_cb_t cb)
{
    lv_obj_t *l = lv_obj_create(scr);
    lv_obj_remove_style_all(l);
    lv_obj_set_size(l, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_set_pos(l, 0, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(l, cb, LV_EVENT_ALL, NULL);
    return l;
}

/* Точка касания относительно центра экрана; false — касания нет */
static inline bool gu_touch_point(float *dx, float *dy)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) return false;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    *dx = p.x - GU_C;
    *dy = p.y - GU_C;
    return true;
}

/* Свайп вправо со слоя касаний — выйти из игры (если сейчас можно) */
static inline void gu_swipe_back(lv_event_t *e, bool allowed)
{
    lv_indev_t *in = lv_indev_active();
    if (allowed && in && lv_indev_get_gesture_dir(in) == LV_DIR_RIGHT) {
        lv_indev_wait_release(in);
        pip_app_close();
    }
}

/* Обернуть угол в диапазон −π..π */
static inline float gu_wrap(float a)
{
    while (a > (float)M_PI) a -= 2 * (float)M_PI;
    while (a < -(float)M_PI) a += 2 * (float)M_PI;
    return a;
}
