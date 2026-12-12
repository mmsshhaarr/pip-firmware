/* Приложение «Уровень»: пузырёк показывает наклон часов (проверка гироскопа). */
#include <math.h>
#include "pip_os.h"

static lv_obj_t *s_bubble;
static lv_obj_t *s_angles;
static lv_timer_t *s_timer;
static float s_fx, s_fy;

static void tick(lv_timer_t *t)
{
    float a[3], w[3];
    if (!pip_imu_read(a, w)) {
        lv_label_set_text(s_angles, "Гироскоп не найден");
        return;
    }
    /* Ось X датчика — к верхнему краю экрана, Y — к левому (см. пример Waveshare).
     * roll — наклон влево/вправо, pitch — вперёд/назад, в градусах. */
    float roll = atan2f(-a[1], a[2]) * 57.2958f;
    float pitch = atan2f(a[0], a[2]) * 57.2958f;
    s_fx += 0.25f * (a[0] - s_fx);
    s_fy += 0.25f * (a[1] - s_fy);
    int r = 160;   /* радиус хода пузырька */
    /* пузырёк всплывает к приподнятому краю */
    int x = (int)(-s_fy * r), y = (int)(-s_fx * r);
    float d = sqrtf((float)(x * x + y * y));
    if (d > r) {
        x = (int)(x * r / d);
        y = (int)(y * r / d);
    }
    lv_obj_align(s_bubble, LV_ALIGN_CENTER, x, y);
    bool level = fabsf(roll) < 1.5f && fabsf(pitch) < 1.5f;
    lv_obj_set_style_bg_color(s_bubble, lv_color_hex(level ? 0x34C759 : 0xFFD60A), 0);
    lv_label_set_text_fmt(s_angles, "X %+.1f°   Y %+.1f°", roll, pitch);
}

static void level_create(lv_obj_t *scr)
{
    for (int i = 0; i < 3; i++) {
        lv_obj_t *c = lv_obj_create(scr);
        int sz = 120 + i * 120;
        lv_obj_set_size(c, sz, sz);
        lv_obj_center(c);
        lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(c, lv_color_hex(0x444444), 0);
        lv_obj_set_style_border_width(c, 2, 0);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    }
    s_bubble = lv_obj_create(scr);
    lv_obj_set_size(s_bubble, 64, 64);
    lv_obj_set_style_radius(s_bubble, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_bubble, 0, 0);
    lv_obj_remove_flag(s_bubble, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(s_bubble);

    s_angles = pip_label(scr, &pip_font_20, 0xFFFFFF, "");
    lv_obj_align(s_angles, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_t *t = pip_label(scr, &pip_font_20, 0x8AB4F8, "Уровень");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);

    s_fx = s_fy = 0;
    s_timer = lv_timer_create(tick, 30, NULL);
}

static void level_destroy(void)
{
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
}

const pip_app_t level_app = {
    .name = "Уровень",
    .icon = PIP_SYMBOL_CROSSHAIRS,
    .color = 0x00A86B,
    .create = level_create,
    .destroy = level_destroy,
};
