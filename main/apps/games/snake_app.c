/*
 * «Змейка по кругу»: змейка ползёт по круглой арене, повернуть её можно
 * наклоном часов (или пальцем: она ползёт туда, где палец).
 * Съела яблоко — стала длиннее и быстрее. Нельзя врезаться в край и в себя.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "game_util.h"

#define TICK_MS    25
#define ARENA_R    205.0f          /* радиус арены */
#define HEAD_D     26
#define SEG_D      20
#define SPACING    12.0f           /* расстояние между звеньями */
#define SEG_MAX    96
#define START_LEN  6
#define GROW       3               /* звеньев за яблоко */
#define FOOD_D     22
#define HIST       2048            /* история положений головы */
#define TURN_RATE  4.5f            /* рад/с при сильном наклоне */

typedef enum { ST_READY, ST_PLAY, ST_OVER } state_t;
typedef struct { float x, y; } pt_t;

static lv_obj_t *s_seg[SEG_MAX], *s_head, *s_eye[2], *s_food, *s_score, *s_banner;
static lv_timer_t *s_tick;
static pt_t *s_hist;               /* в PSRAM */
static int s_hist_head, s_hist_n;
static float s_x, s_y, s_dir, s_speed;
static int s_len, s_score_v, s_best;
static float s_fx, s_fy;
static float s_ref[3];
static state_t s_state;
static bool s_touch;
static float s_tx, s_ty;
static uint32_t s_t;

static float frand(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.0f;
}

static void hist_push(float x, float y)
{
    s_hist_head = (s_hist_head + 1) % HIST;
    s_hist[s_hist_head] = (pt_t){x, y};
    if (s_hist_n < HIST) s_hist_n++;
}

/* Расставить звенья вдоль пройденного пути */
static void layout_segments(void)
{
    int idx = s_hist_head, left = s_hist_n - 1;
    pt_t prev = s_hist[idx];
    float acc = 0, want = SPACING;
    int k = 0;
    while (k < s_len && left > 0) {
        int ni = (idx - 1 + HIST) % HIST;
        pt_t p = s_hist[ni];
        float d = hypotf(p.x - prev.x, p.y - prev.y);
        while (k < s_len && acc + d >= want) {
            float f = d > 0 ? (want - acc) / d : 0;
            gu_place(s_seg[k], prev.x + (p.x - prev.x) * f, prev.y + (p.y - prev.y) * f, SEG_D);
            lv_obj_remove_flag(s_seg[k], LV_OBJ_FLAG_HIDDEN);
            k++;
            want += SPACING;
        }
        acc += d;
        prev = p;
        idx = ni;
        left--;
    }
    for (; k < SEG_MAX; k++) lv_obj_add_flag(s_seg[k], LV_OBJ_FLAG_HIDDEN);
}

static void place_head(void)
{
    gu_place(s_head, s_x, s_y, HEAD_D);
    /* глазки смотрят по ходу движения */
    float c = cosf(s_dir), s = sinf(s_dir);
    for (int i = 0; i < 2; i++) {
        float side = i ? 6.0f : -6.0f;
        float ex = HEAD_D / 2 + c * 5 - s * side, ey = HEAD_D / 2 + s * 5 + c * side;
        lv_obj_set_pos(s_eye[i], (int)ex - 4, (int)ey - 4);
    }
}

static void place_food(void)
{
    for (int tries = 0; tries < 20; tries++) {
        float a = frand(0, 2 * (float)M_PI), r = sqrtf(frand(0, 1)) * (ARENA_R - 30);
        s_fx = GU_C + cosf(a) * r;
        s_fy = GU_C + sinf(a) * r;
        if (hypotf(s_fx - s_x, s_fy - s_y) > 70) break;
    }
    gu_place(s_food, s_fx, s_fy, FOOD_D);
}

static void reset_game(void)
{
    s_x = GU_C;
    s_y = GU_C + 60;
    s_dir = -(float)M_PI / 2;          /* вверх */
    s_speed = 85;
    s_len = START_LEN;
    s_score_v = 0;
    s_hist_n = 0;
    s_hist_head = 0;
    /* «хвост» уже вытянут вниз за головой */
    for (int i = (int)(SEG_MAX * SPACING / 2); i >= 0; i--) hist_push(s_x, s_y + i * 2.0f);
    lv_label_set_text(s_score, "0");
    place_food();
    place_head();
    layout_segments();
}

static void game_over(void)
{
    s_state = ST_OVER;
    pip_pet_do(PIP_PET_GAME, NULL);   /* поиграли — PIP веселее */
    pip_sound_tone(330, 120);
    pip_sound_tone(220, 120);
    pip_sound_tone(150, 320);
    char buf[96];
    if (s_score_v > s_best) {
        s_best = s_score_v;
        pip_store_set("snake_best", s_best);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%d\nКоснись — ещё раз", s_score_v);
    } else {
        snprintf(buf, sizeof(buf), "Конец игры\nСчёт %d, рекорд %d\nКоснись — ещё раз", s_score_v, s_best);
    }
    gu_banner_show(s_banner, buf);
}

static void tick(lv_timer_t *t)
{
    s_t += TICK_MS;
    /* яблоко «дышит» */
    int fd = FOOD_D + (int)(sinf(s_t / 160.0f) * 3);
    lv_obj_set_size(s_food, fd & ~1, fd & ~1);
    gu_place(s_food, s_fx, s_fy, fd & ~1);
    if (s_state != ST_PLAY) return;

    float dt = TICK_MS / 1000.0f;
    float target = s_dir, power = 0;
    if (s_touch) {                          /* палец: ползём к нему */
        float dx = GU_C + s_tx - s_x, dy = GU_C + s_ty - s_y;
        if (hypotf(dx, dy) > 20) {
            target = atan2f(dy, dx);
            power = 1;
        }
    } else {
        float a[3], w[3];
        if (pip_imu_read(a, w)) {
            /* оси датчика: X — к верху экрана, Y — к левому краю → вниз по склону */
            float gx = a[1] - s_ref[1], gy = a[0] - s_ref[0];
            float m = hypotf(gx, gy);
            if (m > 0.07f) {
                target = atan2f(gy, gx);
                power = fminf(1.0f, m / 0.3f);
            }
        }
    }
    float diff = gu_wrap(target - s_dir), maxd = TURN_RATE * power * dt;
    s_dir = gu_wrap(s_dir + fmaxf(-maxd, fminf(maxd, diff)));

    s_x += cosf(s_dir) * s_speed * dt;
    s_y += sinf(s_dir) * s_speed * dt;
    hist_push(s_x, s_y);
    place_head();
    layout_segments();

    /* яблоко */
    if (hypotf(s_x - s_fx, s_y - s_fy) < (HEAD_D + FOOD_D) / 2.0f) {
        s_score_v++;
        s_len = s_len + GROW > SEG_MAX ? SEG_MAX : s_len + GROW;
        s_speed = fminf(200, s_speed + 5);
        lv_label_set_text_fmt(s_score, "%d", s_score_v);
        pip_sound_tone(660, 40);
        pip_sound_tone(990, 70);
        place_food();
    }
    /* край арены */
    if (hypotf(s_x - GU_C, s_y - GU_C) > ARENA_R - HEAD_D / 2) {
        game_over();
        return;
    }
    /* сама в себя: звенья начиная с 4-го */
    for (int k = 3; k < s_len; k++) {
        if (lv_obj_has_flag(s_seg[k], LV_OBJ_FLAG_HIDDEN)) break;
        float sx = lv_obj_get_x(s_seg[k]) + SEG_D / 2, sy = lv_obj_get_y(s_seg[k]) + SEG_D / 2;
        if (hypotf(s_x - sx, s_y - sy) < (HEAD_D + SEG_D) * 0.33f) {
            game_over();
            return;
        }
    }
}

static void start_game(void)
{
    float w[3];
    if (!pip_imu_read(s_ref, w)) memset(s_ref, 0, sizeof(s_ref));   /* «ровно» = как держат сейчас */
    reset_game();
    gu_banner_hide(s_banner);
    s_state = ST_PLAY;
    pip_sound_tone(520, 60);
    pip_sound_tone(780, 80);
}

static void touch_cb(lv_event_t *e)
{
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state != ST_PLAY) {
            start_game();
            break;
        }
        s_touch = gu_touch_point(&s_tx, &s_ty);
        break;
    case LV_EVENT_PRESSING:
        s_touch = s_state == ST_PLAY && gu_touch_point(&s_tx, &s_ty);
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        s_touch = false;
        break;
    case LV_EVENT_GESTURE:
        gu_swipe_back(e, s_state != ST_PLAY);
        break;
    default:
        break;
    }
}

static void snake_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    s_hist = heap_caps_malloc(HIST * sizeof(pt_t), MALLOC_CAP_SPIRAM);
    if (!s_hist) {
        pip_label(scr, &pip_font_20, 0xFF453A, "Нет памяти");
        return;
    }
    gu_ring(scr, (int)(ARENA_R * 2) + 8, 4, 0x1F5130);
    s_score = pip_label(scr, &pip_font_44, 0x2A2A30, "0");
    lv_obj_align(s_score, LV_ALIGN_TOP_MID, 0, 70);

    s_food = gu_dot(scr, FOOD_D, 0xFF453A);
    for (int i = SEG_MAX - 1; i >= 0; i--) {
        s_seg[i] = gu_dot(scr, SEG_D, (i / 2) % 2 ? 0x1E9E48 : 0x34C759);
        lv_obj_add_flag(s_seg[i], LV_OBJ_FLAG_HIDDEN);
    }
    s_head = gu_dot(scr, HEAD_D, 0x5BE37D);
    for (int i = 0; i < 2; i++) {
        s_eye[i] = gu_dot(s_head, 8, 0xFFFFFF);
        lv_obj_t *p = gu_dot(s_eye[i], 4, 0x000000);
        lv_obj_center(p);
    }
    s_banner = gu_banner(scr);
    gu_touch_layer(scr, touch_cb);

    s_best = (int)pip_store_get("snake_best", 0);
    s_state = ST_READY;
    s_touch = false;
    reset_game();
    char buf[128];
    snprintf(buf, sizeof(buf), "Змейка\nНаклоняй часы или веди пальцем\nРекорд: %d\nКоснись — старт", s_best);
    gu_banner_show(s_banner, buf);
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void snake_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    free(s_hist);
    s_hist = NULL;
    pip_keep_awake(false);
}

extern const lv_image_dsc_t icon_snake;

const pip_app_t snake_app = {
    .name = "Змейка",
    .icon = LV_SYMBOL_SHUFFLE,
    .color = 0x2E9E4F,
    .image = &icon_snake,
    .create = snake_create,
    .destroy = snake_destroy,
};
