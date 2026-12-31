/*
 * «Пинг-понг по ободу»: мяч вылетает из центра, ракетка ездит по краю круга.
 * Ведите ракетку пальцем по краю экрана (или наклоняйте часы).
 * С каждым отбитым мячом он быстрее, а ракетка короче. Три жизни.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "esp_random.h"
#include "game_util.h"

#define TICK_MS     16
#define FIELD_R     200.0f       /* радиус, по которому ездит ракетка (середина её толщины) */
#define PAD_W       16           /* толщина ракетки */
#define BALL_D      20
#define LIVES       3
#define DEG         (180.0f / (float)M_PI)

typedef enum { ST_READY, ST_SERVE, ST_PLAY, ST_OVER } state_t;

static lv_obj_t *s_pad, *s_ball, *s_score, *s_lives, *s_banner;
static lv_timer_t *s_tick;
static state_t s_state;
static float s_pa, s_half;           /* угол ракетки и половина её ширины, рад */
static float s_bx, s_by, s_vx, s_vy, s_speed;
static int s_score_v, s_best, s_lives_v;
static uint32_t s_serve_at, s_last_touch;
static float s_ref[3];
static int s_drawn[2] = {-1000, -1000};

static void draw_pad(void)
{
    int a = (int)lroundf(s_pa * DEG), h = (int)lroundf(s_half * DEG);
    if (a == s_drawn[0] && h == s_drawn[1]) return;
    s_drawn[0] = a;
    s_drawn[1] = h;
    int start = ((a - h) % 360 + 360) % 360, end = ((a + h) % 360 + 360) % 360;
    lv_arc_set_angles(s_pad, start, end);
}

static void draw_lives(void)
{
    char buf[32] = "";
    for (int i = 0; i < s_lives_v; i++) strcat(buf, PIP_SYMBOL_HEART " ");
    lv_label_set_text(s_lives, buf);
}

static void serve(void)
{
    s_bx = s_by = GU_C;
    s_vx = s_vy = 0;
    gu_place(s_ball, s_bx, s_by, BALL_D);
    s_state = ST_SERVE;
    s_serve_at = lv_tick_get() + 900;
}

static void new_game(void)
{
    float w[3];
    if (!pip_imu_read(s_ref, w)) memset(s_ref, 0, sizeof(s_ref));
    s_score_v = 0;
    s_lives_v = LIVES;
    s_speed = 150;
    s_half = 26 / DEG;
    lv_label_set_text(s_score, "0");
    draw_lives();
    draw_pad();
    gu_banner_hide(s_banner);
    serve();
}

static void game_over(void)
{
    s_state = ST_OVER;
    pip_pet_do(PIP_PET_GAME, NULL);   /* поиграли — PIP веселее */
    char buf[96];
    if (s_score_v > s_best) {
        s_best = s_score_v;
        pip_store_set("pong_best", s_best);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%d\nКоснись — ещё раз", s_score_v);
        pip_sound_tone(523, 100);
        pip_sound_tone(659, 100);
        pip_sound_tone(784, 220);
    } else {
        snprintf(buf, sizeof(buf), "Конец игры\nСчёт %d, рекорд %d\nКоснись — ещё раз", s_score_v, s_best);
    }
    gu_banner_show(s_banner, buf);
}

static void bounce(float off)
{
    float r = hypotf(s_bx - GU_C, s_by - GU_C);
    float nx = (s_bx - GU_C) / r, ny = (s_by - GU_C) / r;
    /* отражение от края + «подкрутка»: чем дальше от середины ракетки, тем сильнее отклонение */
    float dot = s_vx * nx + s_vy * ny;
    float rx = s_vx - 2 * dot * nx, ry = s_vy - 2 * dot * ny;
    float rot = off * 0.55f, c = cosf(rot), s = sinf(rot);
    float vx = rx * c - ry * s, vy = rx * s + ry * c;
    float len = hypotf(vx, vy);
    if (len < 1 || (vx * nx + vy * ny) / len > -0.35f) {
        /* почти по касательной — направим внутрь круга */
        float a = atan2f(-ny, -nx) + off * 0.6f;
        vx = cosf(a);
        vy = sinf(a);
        len = 1;
    }
    s_speed = fminf(520, s_speed * 1.06f);
    s_vx = vx / len * s_speed;
    s_vy = vy / len * s_speed;
    float rin = FIELD_R - PAD_W / 2 - BALL_D / 2 - 1;
    s_bx = GU_C + nx * rin;
    s_by = GU_C + ny * rin;
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    float dt = TICK_MS / 1000.0f;

    /* наклон двигает ракетку, если палец давно не касался экрана */
    if (now - s_last_touch > 800) {
        float a[3], w[3];
        if (pip_imu_read(a, w)) {
            float gx = a[1] - s_ref[1], gy = a[0] - s_ref[0];
            if (hypotf(gx, gy) > 0.15f) {
                float d = gu_wrap(atan2f(gy, gx) - s_pa), maxd = 7.0f * dt;
                s_pa = gu_wrap(s_pa + fmaxf(-maxd, fminf(maxd, d)));
            }
        }
    }
    draw_pad();

    if (s_state == ST_SERVE && now >= s_serve_at) {
        float a = (float)(esp_random() % 3600) / 10.0f / DEG;
        s_vx = cosf(a) * s_speed;
        s_vy = sinf(a) * s_speed;
        s_state = ST_PLAY;
        pip_sound_tone(440, 40);
    }
    if (s_state != ST_PLAY) return;

    for (int step = 0; step < 2; step++) {
        s_bx += s_vx * dt / 2;
        s_by += s_vy * dt / 2;
        float dx = s_bx - GU_C, dy = s_by - GU_C, r = hypotf(dx, dy);
        bool outward = dx * s_vx + dy * s_vy > 0;
        if (outward && r >= FIELD_R - PAD_W / 2 - BALL_D / 2 && r < FIELD_R + PAD_W / 2) {
            float diff = gu_wrap(atan2f(dy, dx) - s_pa);
            float reach = s_half + (BALL_D / 2.0f) / FIELD_R;
            if (fabsf(diff) <= reach) {
                bounce(diff / reach);
                s_score_v++;
                lv_label_set_text_fmt(s_score, "%d", s_score_v);
                s_half = fmaxf(12 / DEG, s_half - 0.6f / DEG);   /* ракетка понемногу короче */
                pip_sound_tone(880 + (s_score_v % 8) * 40, 35);
            }
        }
        if (r > FIELD_R + 40) {                 /* промах */
            s_lives_v--;
            draw_lives();
            pip_sound_tone(196, 260);
            if (s_lives_v <= 0) {
                game_over();
                return;
            }
            serve();
            return;
        }
    }
    gu_place(s_ball, s_bx, s_by, BALL_D);
}

static void touch_cb(lv_event_t *e)
{
    float dx, dy;
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state == ST_READY || s_state == ST_OVER) {
            new_game();
            break;
        }
        if (gu_touch_point(&dx, &dy) && hypotf(dx, dy) > 30) s_pa = atan2f(dy, dx);
        s_last_touch = lv_tick_get();
        break;
    case LV_EVENT_PRESSING:
        if (gu_touch_point(&dx, &dy) && hypotf(dx, dy) > 30) s_pa = atan2f(dy, dx);
        s_last_touch = lv_tick_get();
        break;
    case LV_EVENT_GESTURE:
        gu_swipe_back(e, s_state == ST_READY || s_state == ST_OVER);
        break;
    default:
        break;
    }
}

static void pong_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    gu_ring(scr, (int)(FIELD_R + PAD_W / 2) * 2 + 10, 2, 0x26262C);
    s_score = pip_label(scr, &pip_font_44, 0x34343C, "0");
    lv_obj_align(s_score, LV_ALIGN_CENTER, 0, -70);
    s_lives = pip_label(scr, &pip_font_20, 0xFF3D7F, "");
    lv_obj_align(s_lives, LV_ALIGN_CENTER, 0, 70);

    s_pad = gu_arc(scr, (int)FIELD_R, PAD_W, 0x0A84FF, true);
    s_ball = gu_dot(scr, BALL_D, 0xFFD60A);
    s_banner = gu_banner(scr);
    gu_touch_layer(scr, touch_cb);

    s_best = (int)pip_store_get("pong_best", 0);
    s_pa = (float)M_PI / 2;            /* внизу */
    s_half = 26 / DEG;
    s_drawn[0] = s_drawn[1] = -1000;
    s_lives_v = LIVES;
    s_last_touch = 0;
    memset(s_ref, 0, sizeof(s_ref));
    float w[3];
    pip_imu_read(s_ref, w);
    draw_pad();
    draw_lives();
    s_bx = s_by = GU_C;
    gu_place(s_ball, s_bx, s_by, BALL_D);
    s_state = ST_READY;
    char buf[128];
    snprintf(buf, sizeof(buf), "Пинг-понг\nВеди ракетку пальцем по краю\nРекорд: %d\nКоснись — старт", s_best);
    gu_banner_show(s_banner, buf);
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void pong_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

extern const lv_image_dsc_t icon_pong;

const pip_app_t pong_app = {
    .name = "Пинг-понг",
    .icon = LV_SYMBOL_REFRESH,
    .color = 0x0A84FF,
    .image = &icon_pong,
    .create = pong_create,
    .destroy = pong_destroy,
};
