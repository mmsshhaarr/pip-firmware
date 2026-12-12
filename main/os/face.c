/*
 * «Лицо» PIP: два больших мультяшных глаза на чёрном AMOLED.
 * Каждый глаз = белый овал + чёрный зрачок + чёрные «веки» сверху и снизу.
 * Эмоция — это набор параметров (размер глаза, опускание и наклон верхнего
 * века, «улыбка» нижнего века, размер зрачка). Переход между эмоциями плавный,
 * глаза сами моргают и иногда поглядывают по сторонам.
 */
#include <math.h>
#include <string.h>
#include "esp_random.h"
#include "pip_os.h"

#define EYE_DX     96     /* расстояние от центра экрана до центра глаза */
#define LID_H      260    /* высота «века»-прямоугольника */
#define LOOP_MS    30

typedef struct {
    float w, h;        /* размер белка */
    float top;         /* насколько опущено верхнее веко, px */
    float ang;         /* наклон верхнего века, градусы (+ = внутренний край ниже, «злость») */
    float bot;         /* насколько поднято нижнее веко (полукруг — «улыбка»), px */
    float pupil;       /* диаметр зрачка */
} eye_shape_t;

typedef struct {
    eye_shape_t l, r;
    uint32_t pupil_color;
    const char *name;
} emotion_t;

#define EYE(w, h, t, a, b, p) {w, h, t, a, b, p}

static const emotion_t k_emotions[PIP_EMO_COUNT] = {
    [PIP_EMO_NEUTRAL]    = {EYE(136, 160, 0, 0, 0, 58),    EYE(136, 160, 0, 0, 0, 58),    0x000000, "Спокойствие"},
    [PIP_EMO_HAPPY]      = {EYE(146, 150, 0, 0, 62, 58),   EYE(146, 150, 0, 0, 62, 58),   0x000000, "Радость"},
    [PIP_EMO_JOY]        = {EYE(160, 140, 0, 0, 84, 50),   EYE(160, 140, 0, 0, 84, 50),   0x000000, "Восторг"},
    [PIP_EMO_SAD]        = {EYE(132, 150, 52, -22, 0, 56), EYE(132, 150, 52, -22, 0, 56), 0x000000, "Грусть"},
    [PIP_EMO_ANGRY]      = {EYE(140, 140, 56, 26, 10, 52), EYE(140, 140, 56, 26, 10, 52), 0x000000, "Злость"},
    [PIP_EMO_SURPRISED]  = {EYE(162, 196, 0, 0, 0, 40),    EYE(162, 196, 0, 0, 0, 40),    0x000000, "Удивление"},
    [PIP_EMO_SLEEPY]     = {EYE(140, 150, 96, 0, 18, 58),  EYE(140, 150, 92, 0, 18, 58),  0x000000, "Сонный"},
    [PIP_EMO_SUSPICIOUS] = {EYE(140, 150, 70, 6, 46, 54),  EYE(140, 150, 30, 0, 10, 54),  0x000000, "Подозрение"},
    [PIP_EMO_LOVE]       = {EYE(150, 168, 0, 0, 24, 84),   EYE(150, 168, 0, 0, 24, 84),   0xFF3D7F, "Любовь"},
    [PIP_EMO_SCARED]     = {EYE(124, 186, 0, -8, 0, 30),   EYE(124, 186, 0, -8, 0, 30),   0x000000, "Испуг"},
    [PIP_EMO_DIZZY]      = {EYE(140, 160, 20, 0, 20, 46),  EYE(140, 160, 20, 0, 20, 46),  0x000000, "Головокружение"},
    [PIP_EMO_WINK]       = {EYE(146, 150, 0, 0, 62, 58),   EYE(150, 150, 128, 0, 0, 58),  0x000000, "Подмигивание"},
    [PIP_EMO_CONFUSED]   = {EYE(120, 124, 26, -10, 0, 46), EYE(150, 176, 0, 0, 0, 58),    0x000000, "Недоумение"},
    [PIP_EMO_BORED]      = {EYE(136, 150, 58, 0, 0, 56),   EYE(136, 150, 58, 0, 0, 56),   0x000000, "Скука"},
};

typedef struct {
    lv_obj_t *white, *pupil, *lid_top, *lid_bot;
    eye_shape_t cur;
    int side;          /* -1 левый, +1 правый */
    int last[9];       /* что уже нарисовано — чтобы не перерисовывать зря */
    uint32_t last_color;
} eye_t;

static lv_obj_t *s_root;
static lv_obj_t *s_extra;       /* «?», «Zz», «♥» над глазами */
static eye_t s_eye[2];
static lv_timer_t *s_timer;
static pip_emotion_t s_mood = PIP_EMO_NEUTRAL;
static pip_emotion_t s_shown = PIP_EMO_NEUTRAL;
static uint32_t s_react_until;
static uint32_t s_next_blink, s_blink_end;
static uint32_t s_next_glance;
static float s_look_x, s_look_y, s_cur_lx, s_cur_ly, s_glance_x, s_glance_y;
static uint32_t s_look_set_ms;
static uint32_t s_t;

const char *pip_emotion_name(pip_emotion_t e)
{
    return e < PIP_EMO_COUNT ? k_emotions[e].name : "";
}

static uint32_t rnd(uint32_t lo, uint32_t hi)
{
    return lo + esp_random() % (hi - lo + 1);
}

static lv_obj_t *plain(lv_obj_t *parent, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_EVENT_BUBBLE);
    return o;
}

static void eye_build(eye_t *e, int side)
{
    e->side = side;
    e->white = plain(s_root, 0xFFFFFF);
    lv_obj_set_style_radius(e->white, 80, 0);
    lv_obj_set_style_clip_corner(e->white, true, 0);
    e->pupil = plain(e->white, 0x000000);
    lv_obj_set_style_radius(e->pupil, LV_RADIUS_CIRCLE, 0);
    e->lid_top = plain(e->white, 0x000000);
    e->lid_bot = plain(e->white, 0x000000);
    lv_obj_set_style_radius(e->lid_bot, LV_RADIUS_CIRCLE, 0);
    e->cur = k_emotions[PIP_EMO_NEUTRAL].l;
    memset(e->last, 0xFF, sizeof(e->last));
}

static float lerp(float a, float b, float k)
{
    return a + (b - a) * k;
}

static void eye_apply(eye_t *e, const eye_shape_t *t, float blink, float lx, float ly, uint32_t pcolor)
{
    const float k = 0.28f;
    e->cur.w = lerp(e->cur.w, t->w, k);
    e->cur.h = lerp(e->cur.h, t->h, k);
    e->cur.top = lerp(e->cur.top, t->top, k);
    e->cur.ang = lerp(e->cur.ang, t->ang, k);
    e->cur.bot = lerp(e->cur.bot, t->bot, k);
    e->cur.pupil = lerp(e->cur.pupil, t->pupil, k);

    int w = ((int)e->cur.w) & ~1, h = ((int)e->cur.h) & ~1;
    int p = ((int)e->cur.pupil) & ~1;
    float top = e->cur.top + (h - e->cur.top) * blink;
    int rot = (int)(e->cur.ang * 10.0f) * (e->side < 0 ? 1 : -1);
    int bot = (int)e->cur.bot;
    int now[9] = {w, h, p, (int)(lx * 40), (int)(ly * 40), (int)top, rot / 5, bot, 0};
    if (memcmp(now, e->last, sizeof(now)) == 0 && pcolor == e->last_color) return;
    memcpy(e->last, now, sizeof(now));
    e->last_color = pcolor;

    int cx = PIP_CENTER + e->side * EYE_DX;
    int cy = 240;
    lv_obj_set_size(e->white, w, h);
    lv_obj_set_pos(e->white, cx - w / 2, cy - h / 2);
    lv_obj_set_style_radius(e->white, (w < h ? w : h) / 2, 0);

    /* зрачок */
    float range_x = (w - p) / 2.0f - 6, range_y = (h - p) / 2.0f - 6;
    if (range_x < 0) range_x = 0;
    if (range_y < 0) range_y = 0;
    lv_obj_set_size(e->pupil, p, p);
    lv_obj_set_pos(e->pupil, (int)(w / 2 - p / 2 + lx * range_x), (int)(h / 2 - p / 2 + ly * range_y));
    lv_obj_set_style_bg_color(e->pupil, lv_color_hex(pcolor), 0);

    /* верхнее веко: прямоугольник, нижний край на высоте top, повёрнут вокруг центра нижнего края */
    int lw = w * 2;
    lv_obj_set_size(e->lid_top, lw, LID_H);
    lv_obj_set_pos(e->lid_top, w / 2 - lw / 2, (int)top - LID_H);
    lv_obj_set_style_transform_pivot_x(e->lid_top, lw / 2, 0);
    lv_obj_set_style_transform_pivot_y(e->lid_top, LID_H, 0);
    /* у левого глаза внутренний край — правый: «+» = по часовой */
    lv_obj_set_style_transform_rotation(e->lid_top, rot, 0);

    /* нижнее веко: большой чёрный круг снизу — даёт «улыбающиеся» глаза */
    int bw = (int)(w * 1.5f);
    lv_obj_set_size(e->lid_bot, bw, bw);
    lv_obj_set_pos(e->lid_bot, w / 2 - bw / 2, h - bot);
}

static void face_tick(lv_timer_t *tm)
{
    if (!s_root || lv_obj_get_screen(s_root) != lv_screen_active()) return;   /* не видно — не рисуем */
    s_t += LOOP_MS;
    uint32_t now = lv_tick_get();

    if (s_react_until && now > s_react_until) {
        s_react_until = 0;
        s_shown = s_mood;
    }
    const emotion_t *em = &k_emotions[s_shown];

    /* моргание */
    float blink = 0;
    if (now >= s_next_blink && !s_blink_end) {
        s_blink_end = now + 140;
    }
    if (s_blink_end) {
        if (now < s_blink_end) {
            blink = 1.0f;
        } else {
            s_blink_end = 0;
            s_next_blink = now + rnd(2000, 6000);
        }
    }
    if (s_shown == PIP_EMO_SLEEPY) blink = 0;   /* сонный и так почти закрыл глаза */

    /* взгляд: если давно не задавали — сами поглядываем по сторонам */
    float tx = s_look_x, ty = s_look_y;
    if (now - s_look_set_ms > 1500) {
        if (now >= s_next_glance) {
            bool center = rnd(0, 2) == 0;
            s_glance_x = center ? 0 : ((float)rnd(0, 200) - 100) / 100.0f;
            s_glance_y = center ? 0 : ((float)rnd(0, 140) - 70) / 100.0f;
            s_next_glance = now + rnd(1200, 4000);
        }
        tx = s_glance_x;
        ty = s_glance_y;
    }
    if (s_shown == PIP_EMO_DIZZY) {          /* зрачки ходят по кругу */
        float a = s_t / 180.0f;
        tx = cosf(a) * 0.8f;
        ty = sinf(a) * 0.8f;
    } else if (s_shown == PIP_EMO_BORED) {
        tx = 0.35f;
        ty = -0.9f;
    } else if (s_shown == PIP_EMO_SCARED) {  /* дрожь */
        tx += ((float)rnd(0, 20) - 10) / 100.0f;
    }
    s_cur_lx = lerp(s_cur_lx, tx, 0.25f);
    s_cur_ly = lerp(s_cur_ly, ty, 0.25f);

    eye_apply(&s_eye[0], &em->l, blink, s_cur_lx, s_cur_ly, em->pupil_color);
    eye_apply(&s_eye[1], &em->r, s_shown == PIP_EMO_WINK ? 0 : blink, s_cur_lx, s_cur_ly, em->pupil_color);

    /* значки над глазами */
    const char *extra = "";
    uint32_t ecol = 0xFFFFFF;
    if (s_shown == PIP_EMO_CONFUSED) extra = "?";
    else if (s_shown == PIP_EMO_SURPRISED) extra = "!";
    else if (s_shown == PIP_EMO_LOVE) {
        extra = PIP_SYMBOL_HEART;
        ecol = 0xFF3D7F;
    } else if (s_shown == PIP_EMO_SLEEPY) extra = "z Z";
    if (strcmp(lv_label_get_text(s_extra), extra) != 0) {
        lv_label_set_text(s_extra, extra);
        lv_obj_set_style_text_font(s_extra, s_shown == PIP_EMO_LOVE    ? &pip_font_icons
                                          : s_shown == PIP_EMO_SLEEPY ? &pip_font_28
                                                                      : &pip_font_44, 0);
    }
    lv_obj_set_style_text_color(s_extra, lv_color_hex(ecol), 0);
    lv_obj_align(s_extra, LV_ALIGN_TOP_MID, s_shown == PIP_EMO_SLEEPY ? 90 : 0,
                 112 + (int)(sinf(s_t / 300.0f) * 5));
}

static void root_delete_cb(lv_event_t *e)
{
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
    s_root = NULL;
}

lv_obj_t *pip_face_create(lv_obj_t *parent)
{
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_EVENT_BUBBLE);
    eye_build(&s_eye[0], -1);
    eye_build(&s_eye[1], +1);
    s_extra = pip_label(s_root, &pip_font_44, 0xFFFFFF, "");
    lv_obj_add_event_cb(s_root, root_delete_cb, LV_EVENT_DELETE, NULL);
    s_next_blink = lv_tick_get() + 1500;
    s_timer = lv_timer_create(face_tick, LOOP_MS, NULL);
    return s_root;
}

void pip_face_set_mood(pip_emotion_t e)
{
    if (e >= PIP_EMO_COUNT) return;
    s_mood = e;
    if (!s_react_until) s_shown = e;
}

void pip_face_react(pip_emotion_t e, uint32_t ms)
{
    if (e >= PIP_EMO_COUNT) return;
    s_shown = e;
    s_react_until = lv_tick_get() + ms;
}

void pip_face_look(float x, float y)
{
    s_look_x = fmaxf(-1, fminf(1, x));
    s_look_y = fmaxf(-1, fminf(1, y));
    s_look_set_ms = lv_tick_get();
}
