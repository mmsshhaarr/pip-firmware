/*
 * «Полёт PIP»: PIP (два глаза в круглом тельце) падает вниз,
 * касание экрана подбрасывает его вверх. Навстречу едут колонны
 * с просветами — пролети сквозь просвет, не задев колонну и край экрана.
 * С каждым очком колонны едут чуть быстрее, а просветы чуть уже.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "esp_random.h"
#include "game_util.h"

#define TICK_MS     20
#define HERO_X      150.0f       /* где летит PIP по горизонтали */
#define HERO_D      52           /* тельце */
#define HERO_R      22.0f        /* радиус для столкновений (чуть меньше тельца) */
#define EYE_W       16
#define EYE_H       22
#define PUPIL_D     10
#define GRAVITY     1250.0f      /* px/с² */
#define FLAP_V      (-390.0f)    /* скорость после взмаха, px/с */
#define MAX_FALL    520.0f
#define COLS        3
#define COL_W       58
#define COL_GAP_X   220.0f       /* расстояние между колоннами */
#define GAP_START   170.0f       /* высота просвета в начале */
#define GAP_MIN     122.0f
#define SPEED_START 125.0f       /* px/с */
#define SPEED_MAX   215.0f
#define EDGE_R      226.0f       /* дальше от центра — PIP «ударился» о край */
#define STARS       14

typedef enum { ST_READY, ST_PLAY, ST_FALL, ST_OVER } state_t;

typedef struct {
    lv_obj_t *top, *bot;
    float x, gap_y, gap_h;
    bool scored;
} col_t;

static lv_obj_t *s_hero, *s_eye[2], *s_pupil[2], *s_score, *s_banner;
static lv_obj_t *s_star[STARS];
static float s_star_x[STARS], s_star_y[STARS], s_star_v[STARS];
static col_t s_col[COLS];
static lv_timer_t *s_tick;
static state_t s_state;
static float s_y, s_vy, s_speed, s_bob;
static int s_score_v, s_best;
static uint32_t s_over_at;

static float frand(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.0f;
}

static lv_obj_t *col_rect(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_radius(o, 16, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x3A2E8C), 0);
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(0x7D6BF2), 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_width(o, 3, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(0xB9AEFF), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

/* Высота просвета и скорость растут вместе со счётом */
static float cur_gap(void)
{
    return fmaxf(GAP_MIN, GAP_START - s_score_v * 2.5f);
}

static void col_new(col_t *c, float x)
{
    c->x = x;
    c->gap_h = cur_gap();
    /* центр просвета — так, чтобы у HERO_X он целиком помещался в круг экрана */
    float lim = 105.0f - (c->gap_h - GAP_MIN) * 0.3f;
    c->gap_y = GU_C + frand(-lim, lim);
    c->scored = false;
}

static void col_draw(col_t *c)
{
    int x = (int)lroundf(c->x - COL_W / 2.0f);
    int top_h = (int)lroundf(c->gap_y - c->gap_h / 2);
    int bot_y = (int)lroundf(c->gap_y + c->gap_h / 2);
    /* колонны уходят за край экрана, скругления видны только у просвета */
    lv_obj_set_size(c->top, COL_W, top_h + 20);
    lv_obj_set_pos(c->top, x, -20);
    lv_obj_set_size(c->bot, COL_W, PIP_SCREEN_SIZE - bot_y + 20);
    lv_obj_set_pos(c->bot, x, bot_y);
}

static void hero_draw(void)
{
    gu_place(s_hero, HERO_X, s_y, HERO_D);
    /* зрачки смотрят туда, куда летим */
    float k = fmaxf(-1.0f, fminf(1.0f, s_vy / 400.0f));
    int py = (EYE_H - PUPIL_D) / 2 + (int)lroundf(k * (EYE_H - PUPIL_D) / 2.0f);
    for (int i = 0; i < 2; i++) lv_obj_set_pos(s_pupil[i], EYE_W - PUPIL_D - 1, py);
}

static void hero_mood(bool crashed)
{
    uint32_t pc = crashed ? 0xFF453A : 0x000000;
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_bg_color(s_pupil[i], lv_color_hex(pc), 0);
        lv_obj_set_height(s_eye[i], crashed ? EYE_H / 2 : EYE_H);
    }
}

static void reset_game(void)
{
    s_y = GU_C;
    s_vy = 0;
    s_speed = SPEED_START;
    s_score_v = 0;
    s_bob = 0;
    lv_label_set_text(s_score, "0");
    for (int i = 0; i < COLS; i++) {
        col_new(&s_col[i], PIP_SCREEN_SIZE + 60 + i * COL_GAP_X);
        col_draw(&s_col[i]);
    }
    hero_mood(false);
    hero_draw();
}

static void flap(void)
{
    s_vy = FLAP_V;
    pip_sound_tone(700, 25);
}

static void crash(void)
{
    s_state = ST_FALL;
    s_vy = fminf(s_vy, -150.0f);         /* маленький «отскок» перед падением */
    hero_mood(true);
    pip_sound_tone(300, 90);
    pip_sound_tone(180, 260);
}

static void game_over(void)
{
    s_state = ST_OVER;
    s_over_at = lv_tick_get();
    pip_pet_do(PIP_PET_GAME, NULL);      /* поиграли — PIP веселее */
    char buf[112];
    if (s_score_v > s_best) {
        s_best = s_score_v;
        pip_store_set("flight_best", s_best);
        pip_sound_tone(660, 80);
        pip_sound_tone(880, 80);
        pip_sound_tone(1320, 160);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%d\nКоснись — ещё раз", s_score_v);
    } else {
        snprintf(buf, sizeof(buf), "Конец полёта\nСчёт %d, рекорд %d\nКоснись — ещё раз", s_score_v, s_best);
    }
    gu_banner_show(s_banner, buf);
}

static void stars_move(float dt, float speed)
{
    for (int i = 0; i < STARS; i++) {
        s_star_x[i] -= speed * s_star_v[i] * dt;
        if (s_star_x[i] < -6) {
            s_star_x[i] += PIP_SCREEN_SIZE + 12;
            s_star_y[i] = frand(40, PIP_SCREEN_SIZE - 40);
        }
        gu_place(s_star[i], s_star_x[i], s_star_y[i], 4);
    }
}

static bool hits_col(const col_t *c)
{
    float l = c->x - COL_W / 2.0f, r = c->x + COL_W / 2.0f;
    float gt = c->gap_y - c->gap_h / 2, gb = c->gap_y + c->gap_h / 2;
    /* ближайшая к центру PIP точка каждого прямоугольника */
    float nx = fmaxf(l, fminf(HERO_X, r));
    if (fabsf(nx - HERO_X) > HERO_R) return false;
    float ny_top = fminf(s_y, gt), ny_bot = fmaxf(s_y, gb);
    return hypotf(nx - HERO_X, ny_top - s_y) < HERO_R || hypotf(nx - HERO_X, ny_bot - s_y) < HERO_R;
}

static void tick(lv_timer_t *t)
{
    float dt = TICK_MS / 1000.0f;

    if (s_state == ST_READY || s_state == ST_OVER) {
        /* PIP парит на месте и ждёт */
        stars_move(dt, 30);
        if (s_state == ST_READY) {
            s_bob += dt * 3.0f;
            s_y = GU_C + sinf(s_bob) * 10;
            s_vy = cosf(s_bob) * 60;
            hero_draw();
        }
        return;
    }

    s_vy = fminf(MAX_FALL, s_vy + GRAVITY * dt);
    s_y += s_vy * dt;

    if (s_state == ST_FALL) {             /* врезался — падает вниз за край */
        hero_draw();
        if (s_y > PIP_SCREEN_SIZE + HERO_D) game_over();
        return;
    }

    stars_move(dt, s_speed);
    for (int i = 0; i < COLS; i++) {
        col_t *c = &s_col[i];
        c->x -= s_speed * dt;
        if (c->x < -COL_W) {
            /* ставим за самой дальней колонной */
            float far = 0;
            for (int j = 0; j < COLS; j++) far = fmaxf(far, s_col[j].x);
            col_new(c, far + COL_GAP_X);
        }
        col_draw(c);
        if (!c->scored && c->x + COL_W / 2.0f < HERO_X - HERO_R) {
            c->scored = true;
            s_score_v++;
            s_speed = fminf(SPEED_MAX, s_speed + 3.0f);
            lv_label_set_text_fmt(s_score, "%d", s_score_v);
            pip_sound_tone(990, 40);
            pip_sound_tone(1320, 60);
        }
    }
    hero_draw();

    if (hypotf(HERO_X - GU_C, s_y - GU_C) > EDGE_R - HERO_R) {
        crash();
        return;
    }
    for (int i = 0; i < COLS; i++) {
        if (hits_col(&s_col[i])) {
            crash();
            return;
        }
    }
}

static void start_game(void)
{
    reset_game();
    gu_banner_hide(s_banner);
    s_state = ST_PLAY;
    flap();
}

static void touch_cb(lv_event_t *e)
{
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state == ST_PLAY) {
            flap();
        } else if (s_state == ST_READY) {
            start_game();
        } else if (s_state == ST_OVER && lv_tick_elaps(s_over_at) > 700) {
            /* пауза, чтобы случайный тап сразу после проигрыша не начинал заново */
            start_game();
        }
        break;
    case LV_EVENT_GESTURE:
        gu_swipe_back(e, s_state == ST_READY || s_state == ST_OVER);
        break;
    default:
        break;
    }
}

static void flight_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x05050F), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    for (int i = 0; i < STARS; i++) {
        s_star[i] = gu_dot(scr, 4, i % 3 ? 0x3A3A55 : 0x8080A8);
        s_star_x[i] = frand(0, PIP_SCREEN_SIZE);
        s_star_y[i] = frand(40, PIP_SCREEN_SIZE - 40);
        s_star_v[i] = i % 3 ? 0.25f : 0.5f;   /* дальние звёзды медленнее */
    }
    for (int i = 0; i < COLS; i++) {
        s_col[i].top = col_rect(scr);
        s_col[i].bot = col_rect(scr);
    }
    s_score = pip_label(scr, &pip_font_44, 0x6A6A80, "0");
    lv_obj_align(s_score, LV_ALIGN_TOP_MID, 0, 34);


    /* PIP: тёмное круглое тельце с бирюзовой обводкой и двумя глазами */
    s_hero = gu_dot(scr, HERO_D, 0x101820);
    lv_obj_set_style_border_width(s_hero, 3, 0);
    lv_obj_set_style_border_color(s_hero, lv_color_hex(0x40E0D0), 0);
    for (int i = 0; i < 2; i++) {
        s_eye[i] = lv_obj_create(s_hero);
        lv_obj_remove_style_all(s_eye[i]);
        lv_obj_set_size(s_eye[i], EYE_W, EYE_H);
        lv_obj_set_style_radius(s_eye[i], 6, 0);
        lv_obj_set_style_bg_opa(s_eye[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s_eye[i], lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_clip_corner(s_eye[i], true, 0);
        lv_obj_remove_flag(s_eye[i], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(s_eye[i], LV_ALIGN_LEFT_MID, i ? 26 : 6, -1);
        s_pupil[i] = gu_dot(s_eye[i], PUPIL_D, 0x000000);
    }

    s_banner = gu_banner(scr);
    gu_touch_layer(scr, touch_cb);

    s_best = (int)pip_store_get("flight_best", 0);
    s_state = ST_READY;
    reset_game();
    char buf[128];
    snprintf(buf, sizeof(buf), "Полёт PIP\nТапай — PIP взлетит\nРекорд: %d", s_best);
    gu_banner_show(s_banner, buf);
    /* табличка внизу, чтобы был виден PIP */
    lv_obj_align(s_banner, LV_ALIGN_CENTER, 0, 112);
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void flight_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

extern const lv_image_dsc_t icon_flight;

const pip_app_t flight_app = {
    .name = "Полёт",
    .icon = LV_SYMBOL_UP,
    .color = 0x5E5CE6,
    .image = &icon_flight,
    .create = flight_create,
    .destroy = flight_destroy,
};
