/*
 * «Снежная битва»: брат против сестры. Выбираешь, за кого играешь, второй
 * становится соперником (им управляют часы). Ты внизу, соперник наверху,
 * посередине — снежные укрытия, через арену пролетают подарки.
 *
 * Управление: наклоняй часы — герой бегает по своей половине; коснись
 * экрана — бросок снежка в ту сторону. Без гироскопа (или если так выбрано)
 * — веди пальцем по нижней половине, касайся верхней — бросок.
 * Снежков в руках 4, новые лепятся сами.
 *
 * Попади снежком в подарок — получишь его: веер, скорострел, шапку-щит или
 * сердечко. Попадания копят суперсилу (дуга внизу); когда полна — держи палец:
 *   Сестра — «Метель»: веер из пяти снежков;
 *   Брат   — «Глыба»: огромный снежок, ломает укрытия и бьёт за двоих.
 * У каждого 5 сердечек. Выиграл раунд — следующий соперник шустрее.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "esp_random.h"
#include "game_util.h"
#include "siblings_art.h"

#define TICK_MS      20
#define N_BALL       20
#define N_FX         24
#define N_FORT       3
#define SCALE        3
#define OUTLINE      2
#define SPR_W        (ART_W * SCALE + 2 * OUTLINE)
#define SPR_H        (ART_H * SCALE + 2 * OUTLINE)
#define HP_MAX       5
#define AMMO_MAX     4
#define AMMO_TIME    0.55f
#define SUPER_NEED   3
#define POWER_TIME   9.0f
#define P_Y_MIN      300.0f      /* зона игрока (центр рисунка) */
#define P_Y_MAX      372.0f
#define E_Y_MIN      96.0f       /* зона соперника */
#define E_Y_MAX      166.0f
#define HIT_W        20.0f
#define HIT_H        34.0f
#define MID_Y        233.0f

typedef enum { ST_SELECT, ST_PLAY, ST_ROUND, ST_OVER } state_t;
typedef enum { PW_NONE, PW_FAN, PW_FAST, PW_HAT, PW_HEART, PW_KINDS } power_t;
enum { SIDE_ME, SIDE_AI };

typedef struct {
    lv_obj_t *o;
    bool on;
    int side, dmg, d;
    bool big;
    float x, y, vx, vy, life, len;
} ball_t;

typedef struct {
    lv_obj_t *o;
    bool on;
    float x, y, vx, vy, t, life;
} fx_t;

typedef struct {
    lv_obj_t *o;
    float x, y, hp, respawn;
} fort_t;

typedef struct {
    lv_obj_t *img, *hat;
    float x, y, vx, tx, ty;
    int hp, ammo, super_v, power;
    float ammo_t, power_t, flash, cool, think;
    bool hat_on;
} fighter_t;

static const char *const HERO_NAME[2] = { "Сестра", "Брат" };
static const char *const HERO_SUPER[2] = { "Метель", "Глыба" };
static const char *const HERO_KEY[2] = { "snow_best_s", "snow_best_b" };
static const char *const PW_TEXT[PW_KINDS] = { "", "3", ">>", "Ш", PIP_SYMBOL_HEART };
static const char *const PW_NAME[PW_KINDS] = { "", "Веер!", "Скорострел!", "Шапка-щит!", "+1 сердце" };
static const uint32_t PW_COLOR[PW_KINDS] = { 0, 0xFF9F0A, 0x64D2FF, 0x30D158, 0xFF375F };

static lv_image_dsc_t *s_img[2], *s_img_up[2], *s_img_big[2];

static lv_obj_t *s_me_hp, *s_ai_hp, *s_score_lbl, *s_round_lbl, *s_msg, *s_banner, *s_hint;
static lv_obj_t *s_super_arc, *s_ammo[AMMO_MAX], *s_gift, *s_gift_lbl;
static lv_obj_t *s_sel, *s_sel_best[2], *s_sel_hint, *s_play_layer;
static fighter_t s_me, s_ai;
static ball_t s_ball[N_BALL];
static fx_t s_fx[N_FX];
static fort_t s_fort[N_FORT];

static lv_timer_t *s_tick;
static state_t s_state;
static int s_who, s_best[2], s_round, s_score_v, s_gift_kind;
static uint32_t s_last_ms, s_over_at, s_msg_until;
static float s_round_t, s_gift_t, s_gift_x, s_gift_vx, s_tilt0[2], s_drag_fx, s_drag_fy, s_drag_sx, s_drag_sy;
static bool s_gift_on, s_tilt, s_dragging;

/* ---------- мелочи ---------- */

static float frand(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.0f;
}

static lv_obj_t *rect(lv_obj_t *parent, int w, int h, int radius, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *image(lv_obj_t *parent, const lv_image_dsc_t *d)
{
    lv_obj_t *o = lv_image_create(parent);
    if (d) lv_image_set_src(o, d);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static float half_chord(float y, float pad)
{
    float dy = fabsf(y - GU_C), r = GU_C - pad;
    return dy >= r ? 0 : sqrtf(r * r - dy * dy);
}

static void show_msg(const char *text, uint32_t color, uint32_t ms)
{
    lv_label_set_text(s_msg, text);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(color), 0);
    show(s_msg, true);
    lv_obj_move_foreground(s_msg);
    s_msg_until = lv_tick_get() + ms;
}

static void hearts(lv_obj_t *l, int n)
{
    char buf[40] = "";
    for (int i = 0; i < n && i < HP_MAX + 2; i++) strcat(buf, PIP_SYMBOL_HEART);
    lv_label_set_text(l, buf);
}

static void hud_update(void)
{
    hearts(s_me_hp, s_me.hp);
    hearts(s_ai_hp, s_ai.hp);
    lv_label_set_text_fmt(s_score_lbl, "%d", s_score_v);
    lv_label_set_text_fmt(s_round_lbl, "%s, раунд %d", HERO_NAME[1 - s_who], s_round);
    for (int i = 0; i < AMMO_MAX; i++)
        lv_obj_set_style_bg_opa(s_ammo[i], i < s_me.ammo ? LV_OPA_COVER : LV_OPA_20, 0);
    lv_arc_set_angles(s_super_arc, 135 - 90 * s_me.super_v / SUPER_NEED, 135);
    lv_obj_set_style_arc_color(s_super_arc,
                               lv_color_hex(s_me.super_v >= SUPER_NEED ? 0xFFD60A
                                            : s_who == HERO_SIS ? 0xFF9FC8 : 0x8FC8FF), LV_PART_INDICATOR);
}

/* ---------- эффекты ---------- */

static void puff(float x, float y, int n, uint32_t color, float speed)
{
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < N_FX; i++) {
            fx_t *f = &s_fx[i];
            if (f->on) continue;
            float a = frand(0, 2 * (float)M_PI), v = frand(0.4f, 1.0f) * speed;
            f->on = true;
            f->x = x;
            f->y = y;
            f->vx = cosf(a) * v;
            f->vy = sinf(a) * v - speed * 0.3f;
            f->t = 0;
            f->life = frand(0.3f, 0.55f);
            lv_obj_set_style_bg_color(f->o, lv_color_hex(color), 0);
            show(f->o, true);
            break;
        }
    }
}

static void fx_step(float dt)
{
    for (int i = 0; i < N_FX; i++) {
        fx_t *f = &s_fx[i];
        if (!f->on) continue;
        f->t += dt;
        if (f->t >= f->life) {
            f->on = false;
            show(f->o, false);
            continue;
        }
        f->vy += 500 * dt;
        f->x += f->vx * dt;
        f->y += f->vy * dt;
        lv_obj_set_style_opa(f->o, (lv_opa_t)(255 * (1 - f->t / f->life)), 0);
        gu_place(f->o, f->x, f->y, 7);
    }
}

/* ---------- снежки ---------- */

static void ball_add(int side, float x, float y, float ang, float speed, bool big)
{
    for (int i = 0; i < N_BALL; i++) {
        ball_t *b = &s_ball[i];
        if (b->on) continue;
        b->on = true;
        b->side = side;
        b->big = big;
        b->dmg = big ? 2 : 1;
        b->d = big ? 34 : 16;
        b->x = x;
        b->y = y;
        b->vx = cosf(ang) * speed;
        b->vy = sinf(ang) * speed;
        b->life = 0;
        b->len = 0;
        lv_obj_set_size(b->o, b->d, b->d);
        show(b->o, true);
        return;
    }
}

static float ball_speed(fighter_t *f, int side)
{
    float v = side == SIDE_ME ? 430 : 300 + 25 * fminf(s_round, 10);
    if ((side == SIDE_ME && s_who == HERO_BRO) || (side == SIDE_AI && s_who == HERO_SIS)) v *= 1.12f;
    if (f->power == PW_FAST) v *= 1.45f;
    return v;
}

/* Бросок из точки героя под углом ang */
static void throw_ball(fighter_t *f, int side, float ang)
{
    if (f->ammo <= 0 || f->cool > 0) return;
    f->ammo--;
    f->cool = f->power == PW_FAST ? 0.12f : 0.25f;
    float v = ball_speed(f, side);
    float y0 = f->y + (side == SIDE_ME ? -30 : 30);
    ball_add(side, f->x, y0, ang, v, false);
    if (f->power == PW_FAN) {
        ball_add(side, f->x, y0, ang - 0.28f, v, false);
        ball_add(side, f->x, y0, ang + 0.28f, v, false);
    }
    if (side == SIDE_ME) {
        pip_sound_tone(900, 25);
        hud_update();
    } else {
        pip_sound_tone(600, 20);
    }
}

static void super_throw(fighter_t *f, int side, int hero)
{
    if (f->super_v < SUPER_NEED) return;
    f->super_v = 0;
    float ang = side == SIDE_ME ? -(float)M_PI / 2 : (float)M_PI / 2;
    float y0 = f->y + (side == SIDE_ME ? -34 : 34);
    if (hero == HERO_SIS) {
        for (int k = -2; k <= 2; k++) ball_add(side, f->x, y0, ang + k * 0.22f, 470, false);
    } else {
        fighter_t *t = side == SIDE_ME ? &s_ai : &s_me;
        ball_add(side, f->x, y0, atan2f(t->y - y0, t->x - f->x), 520, true);
    }
    pip_sound_tone(500, 40);
    pip_sound_tone(800, 40);
    pip_sound_tone(1200, 80);
    if (side == SIDE_ME) {
        show_msg(HERO_SUPER[hero], 0xFFD60A, 900);
        hud_update();
    } else {
        show_msg(hero == HERO_SIS ? "Метель летит!" : "Глыба летит!", 0xFF9FC8, 900);
    }
}

static void give_power(fighter_t *f, int side, int kind)
{
    if (kind == PW_HEART) {
        if (f->hp < HP_MAX + 1) f->hp++;
    } else if (kind == PW_HAT) {
        f->hat_on = true;
    } else {
        f->power = kind;
        f->power_t = POWER_TIME;
    }
    show(f->hat, f->hat_on);
    char buf[48];
    snprintf(buf, sizeof(buf), "%s%s", side == SIDE_ME ? "" : "Соперник: ", PW_NAME[kind]);
    show_msg(buf, PW_COLOR[kind], 1100);
    pip_sound_tone(1046, 50);
    pip_sound_tone(1568, 90);
    hud_update();
}

static void fighter_draw(fighter_t *f, int hero, bool moving)
{
    const void *src = moving ? s_img_up[hero] : s_img[hero];
    if (lv_image_get_src(f->img) != src) lv_image_set_src(f->img, src);
    lv_obj_set_pos(f->img, (int)lroundf(f->x) - SPR_W / 2, (int)lroundf(f->y) - SPR_H / 2);
    lv_obj_set_style_image_recolor_opa(f->img, f->flash > 0 ? LV_OPA_60 : LV_OPA_TRANSP, 0);
    if (f->hat_on) lv_obj_set_pos(f->hat, (int)lroundf(f->x) - 22, (int)lroundf(f->y) - SPR_H / 2 - 6);
}

static void round_over(bool won);

static void hit_fighter(fighter_t *f, int side, ball_t *b)
{
    puff(b->x, b->y, b->big ? 10 : 6, 0xFFFFFF, b->big ? 260 : 170);
    if (f->hat_on) {
        f->hat_on = false;
        show(f->hat, false);
        pip_sound_tone(300, 50);
        return;
    }
    f->hp -= b->dmg;
    f->flash = 0.3f;
    fighter_t *thrower = side == SIDE_ME ? &s_ai : &s_me;
    if (thrower->super_v < SUPER_NEED) thrower->super_v++;
    if (side == SIDE_AI) {
        s_score_v += 10 * b->dmg;
        pip_sound_tone(1200, 40);
        pip_sound_tone(1500, 50);
        if (thrower->super_v >= SUPER_NEED) show_msg("Супер готов!\nДержи палец", 0xFFD60A, 1300);
        else show_msg("Попал!", 0xFFFFFF, 500);
    } else {
        pip_sound_tone(260, 90);
    }
    hud_update();
    if (f->hp <= 0) round_over(side == SIDE_AI);
}

static bool fort_block(ball_t *b)
{
    for (int i = 0; i < N_FORT; i++) {
        fort_t *f = &s_fort[i];
        if (f->hp <= 0) continue;
        if (fabsf(b->x - f->x) < 40 + b->d / 2 && fabsf(b->y - f->y) < 14 + b->d / 2) {
            f->hp -= b->big ? 4 : 1;
            puff(b->x, b->y, 4, 0xF4F8FF, 140);
            pip_sound_tone(200, 30);
            if (f->hp <= 0) {
                f->respawn = 7;
                show(f->o, false);
                puff(f->x, f->y, 8, 0xF4F8FF, 220);
            } else {
                lv_obj_set_height(f->o, 12 + (int)(6 * f->hp));
                lv_obj_set_y(f->o, (int)(f->y + 14) - lv_obj_get_height(f->o));
            }
            return !b->big;    /* глыба пробивает укрытие насквозь */
        }
    }
    return false;
}

static void balls_step(float dt)
{
    for (int i = 0; i < N_BALL; i++) {
        ball_t *b = &s_ball[i];
        if (!b->on) continue;
        b->x += b->vx * dt;
        b->y += b->vy * dt;
        b->life += dt;
        bool gone = b->y < -20 || b->y > PIP_SCREEN_SIZE + 20 || hypotf(b->x - GU_C, b->y - GU_C) > GU_C + 10;
        if (!gone && fort_block(b)) gone = true;
        if (!gone && s_gift_on && fabsf(b->x - s_gift_x) < 24 && fabsf(b->y - MID_Y) < 24) {
            s_gift_on = false;
            show(s_gift, false);
            puff(s_gift_x, MID_Y, 8, PW_COLOR[s_gift_kind], 200);
            give_power(b->side == SIDE_ME ? &s_me : &s_ai, b->side, s_gift_kind);
            gone = true;
        }
        fighter_t *t = b->side == SIDE_ME ? &s_ai : &s_me;
        if (!gone && fabsf(b->x - t->x) < HIT_W + b->d / 2 && fabsf(b->y - t->y) < HIT_H + b->d / 2) {
            b->on = false;
            show(b->o, false);
            hit_fighter(t, b->side == SIDE_ME ? SIDE_AI : SIDE_ME, b);
            if (s_state != ST_PLAY) return;
            continue;
        }
        if (gone) {
            b->on = false;
            show(b->o, false);
            continue;
        }
        /* снежок чуть «дышит» — будто летит по дуге */
        int d = b->d + (int)(5 * sinf(fminf(b->life * 3.2f, (float)M_PI)));
        lv_obj_set_size(b->o, d, d);
        gu_place(b->o, b->x, b->y, d);
    }
}

/* ---------- соперник ---------- */

static void ai_step(float dt)
{
    fighter_t *a = &s_ai;
    float lvl = fminf(s_round, 10);
    float speed = 120 + 22 * lvl;

    /* увернуться от летящего снежка */
    a->think -= dt;
    if (a->think <= 0) {
        a->think = frand(0.25f, 0.6f) - 0.02f * lvl;
        a->tx = GU_C + frand(-120, 120);
        a->ty = frand(E_Y_MIN, E_Y_MAX);
        if (frand(0, 1) < 0.35f + 0.06f * lvl) a->tx = s_me.x + frand(-60, 60);   /* встать напротив */
        for (int i = 0; i < N_BALL; i++) {
            ball_t *b = &s_ball[i];
            if (!b->on || b->side != SIDE_ME || b->vy >= 0) continue;
            float tt = (a->y - b->y) / b->vy;
            if (tt <= 0 || tt > 0.9f) continue;
            float hx = b->x + b->vx * tt;
            if (fabsf(hx - a->x) < 40 && frand(0, 1) < 0.45f + 0.07f * lvl) {
                a->tx = a->x + (hx > a->x ? -90 : 90);
                break;
            }
        }
    }
    float hc = half_chord(a->y - SPR_H / 2, 26);
    a->tx = fmaxf(GU_C - hc, fminf(GU_C + hc, a->tx));
    float dx = a->tx - a->x, dy = a->ty - a->y, dist = hypotf(dx, dy);
    if (dist > 2) {
        float st = fminf(dist, speed * dt);
        a->x += dx / dist * st;
        a->y += dy / dist * st;
    }

    /* бросок с упреждением */
    a->ammo_t -= dt;
    if (a->ammo_t <= 0) {
        a->ammo_t = frand(0.85f, 1.4f) / (1 + 0.15f * lvl);
        float v = ball_speed(a, SIDE_AI);
        float tt = (s_me.y - a->y) / v;
        float lead = s_me.vx * tt * fminf(1, 0.3f + 0.08f * lvl);
        float aimx = s_me.x + lead + frand(-34, 34) / (1 + 0.2f * lvl);
        a->ammo = 1;
        a->cool = 0;
        throw_ball(a, SIDE_AI, atan2f(s_me.y - (a->y + 30), aimx - a->x));
    }
    if (a->super_v >= SUPER_NEED && frand(0, 1) < dt * 0.5f) super_throw(a, SIDE_AI, 1 - s_who);
}

/* ---------- раунды ---------- */

static void forts_reset(void)
{
    static const float fx[N_FORT] = { -120, 0, 120 };
    for (int i = 0; i < N_FORT; i++) {
        fort_t *f = &s_fort[i];
        f->x = GU_C + fx[i] + (i == 1 ? frand(-30, 30) : 0);
        f->y = MID_Y + (i == 1 ? 0 : 6);
        f->hp = 4;
        f->respawn = 0;
        lv_obj_set_height(f->o, 36);
        lv_obj_set_pos(f->o, (int)(f->x - 40), (int)(f->y + 14) - 36);
        show(f->o, true);
    }
}

static void clear_balls(void)
{
    for (int i = 0; i < N_BALL; i++) {
        s_ball[i].on = false;
        show(s_ball[i].o, false);
    }
    s_gift_on = false;
    show(s_gift, false);
}

static void round_start(void)
{
    clear_balls();
    forts_reset();
    s_me.hp = s_ai.hp = HP_MAX;
    s_me.x = s_ai.x = GU_C;
    s_me.y = (P_Y_MIN + P_Y_MAX) / 2;
    s_ai.y = (E_Y_MIN + E_Y_MAX) / 2;
    s_me.ammo = AMMO_MAX;
    s_ai.ammo_t = 1.5f;
    s_ai.think = 0;
    s_me.power = s_ai.power = PW_NONE;
    s_me.hat_on = s_ai.hat_on = false;
    show(s_me.hat, false);
    show(s_ai.hat, false);
    s_me.flash = s_ai.flash = 0;
    s_gift_t = 4;
    s_dragging = false;
    if (s_tilt) {
        float a[3], w[3];
        if (pip_imu_read(a, w)) {
            s_tilt0[0] = a[1];
            s_tilt0[1] = a[0];
        }
    }
    hud_update();
    char buf[40];
    snprintf(buf, sizeof(buf), "Раунд %d!", s_round);
    show_msg(buf, 0xFFFFFF, 1200);
    pip_sound_tone(523, 60);
    pip_sound_tone(784, 100);
    s_state = ST_PLAY;
}

static void round_over(bool won)
{
    clear_balls();
    if (won) {
        s_score_v += 100 + 20 * s_me.hp;
        s_round++;
        s_state = ST_ROUND;
        s_round_t = 1.8f;
        show_msg("Победа в раунде!", 0xFFD60A, 1700);
        pip_sound_tone(784, 80);
        pip_sound_tone(988, 80);
        pip_sound_tone(1318, 160);
        puff(s_ai.x, s_ai.y, 16, 0xFFD60A, 280);
        hud_update();
        return;
    }
    s_state = ST_OVER;
    s_over_at = lv_tick_get();
    pip_pet_do(PIP_PET_GAME, NULL);
    show(s_msg, false);
    char buf[160];
    if (s_score_v > s_best[s_who]) {
        s_best[s_who] = s_score_v;
        pip_store_set(HERO_KEY[s_who], s_score_v);
        pip_sound_tone(660, 80);
        pip_sound_tone(880, 80);
        pip_sound_tone(1320, 160);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%d\nРаундов выиграно: %d\nКоснись — ещё раз", s_score_v, s_round - 1);
    } else {
        pip_sound_tone(400, 90);
        pip_sound_tone(260, 160);
        snprintf(buf, sizeof(buf), "%s %s!\nСчёт %d, рекорд %d\nКоснись — ещё раз", HERO_NAME[1 - s_who],
                 s_who == HERO_SIS ? "победил" : "победила", s_score_v, s_best[s_who]);
    }
    gu_banner_show(s_banner, buf);
    show(s_hint, true);
    lv_obj_move_foreground(s_hint);
}

/* ---------- кадр ---------- */

static void me_step(float dt)
{
    float ox = s_me.x;
    if (s_tilt) {
        float a[3], w[3];
        if (pip_imu_read(a, w)) {
            float x = a[1] - s_tilt0[0], y = a[0] - s_tilt0[1];
            if (fabsf(x) < 0.03f) x = 0;
            if (fabsf(y) < 0.03f) y = 0;
            float sp = s_who == HERO_SIS ? 330 : 290;   /* сестра шустрее */
            s_me.x += fmaxf(-1, fminf(1, x * 3)) * sp * dt;
            s_me.y += fmaxf(-1, fminf(1, y * 3)) * sp * 0.6f * dt;
        }
    }
    s_me.y = fmaxf(P_Y_MIN, fminf(P_Y_MAX, s_me.y));
    float hc = half_chord(s_me.y + SPR_H / 2, 24);
    s_me.x = fmaxf(GU_C - hc, fminf(GU_C + hc, s_me.x));
    s_me.vx = s_me.vx * 0.8f + (s_me.x - ox) / fmaxf(dt, 0.001f) * 0.2f;

    if (s_me.ammo < AMMO_MAX) {
        s_me.ammo_t -= dt;
        if (s_me.ammo_t <= 0) {
            s_me.ammo++;
            s_me.ammo_t = AMMO_TIME;
            hud_update();
        }
    } else {
        s_me.ammo_t = AMMO_TIME;
    }
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    float dt = fminf(0.04f, (now - s_last_ms) / 1000.0f);
    s_last_ms = now;
    if (!lv_obj_has_flag(s_msg, LV_OBJ_FLAG_HIDDEN) && (int32_t)(now - s_msg_until) > 0)
        show(s_msg, false);
    fx_step(dt);
    if (s_state == ST_ROUND) {
        s_round_t -= dt;
        if (s_round_t <= 0) round_start();
        return;
    }
    if (s_state != ST_PLAY) return;

    fighter_t *fs[2] = { &s_me, &s_ai };
    for (int i = 0; i < 2; i++) {
        fighter_t *f = fs[i];
        if (f->cool > 0) f->cool -= dt;
        if (f->flash > 0) f->flash -= dt;
        if (f->power != PW_NONE) {
            f->power_t -= dt;
            if (f->power_t <= 0) f->power = PW_NONE;
        }
    }
    float ax = s_ai.x, ay = s_ai.y, mx = s_me.x, my = s_me.y;
    me_step(dt);
    ai_step(dt);
    if (s_state != ST_PLAY) return;
    balls_step(dt);
    if (s_state != ST_PLAY) return;

    for (int i = 0; i < N_FORT; i++) {
        fort_t *f = &s_fort[i];
        if (f->hp > 0 || (f->respawn -= dt) > 0) continue;
        f->hp = 4;
        lv_obj_set_height(f->o, 36);
        lv_obj_set_pos(f->o, (int)(f->x - 40), (int)(f->y + 14) - 36);
        show(f->o, true);
    }

    /* подарок летит поперёк арены */
    if (!s_gift_on) {
        s_gift_t -= dt;
        if (s_gift_t <= 0) {
            s_gift_t = frand(5, 8);
            s_gift_on = true;
            s_gift_kind = 1 + esp_random() % (PW_KINDS - 1);
            s_gift_vx = (esp_random() % 2 ? 1 : -1) * frand(80, 120);
            s_gift_x = s_gift_vx > 0 ? 20 : PIP_SCREEN_SIZE - 20;
            lv_obj_set_style_bg_color(s_gift, lv_color_hex(PW_COLOR[s_gift_kind]), 0);
            lv_label_set_text(s_gift_lbl, PW_TEXT[s_gift_kind]);
            show(s_gift, true);
        }
    } else {
        s_gift_x += s_gift_vx * dt;
        if (s_gift_x < 0 || s_gift_x > PIP_SCREEN_SIZE) {
            s_gift_on = false;
            show(s_gift, false);
        } else {
            gu_place(s_gift, s_gift_x, MID_Y - 26 + 5 * sinf(s_gift_x * 0.05f), 36);
        }
    }

    fighter_draw(&s_me, s_who, hypotf(s_me.x - mx, s_me.y - my) > 1.5f || s_me.cool > 0);
    fighter_draw(&s_ai, 1 - s_who, hypotf(s_ai.x - ax, s_ai.y - ay) > 1.5f || s_ai.cool > 0);
}

/* ---------- экраны и касания ---------- */

static void sel_update(void)
{
    for (int i = 0; i < 2; i++) lv_label_set_text_fmt(s_sel_best[i], "Рекорд %d", s_best[i]);
    lv_label_set_text(s_sel_hint, !pip_imu_ok() ? "Веди пальцем внизу, касайся — бросок"
                                  : s_tilt ? "Управление: наклон\nДержи палец — сменить"
                                           : "Управление: пальцем\nДержи палец — сменить");
}

static void show_select(void)
{
    s_state = ST_SELECT;
    clear_balls();
    gu_banner_hide(s_banner);
    show(s_hint, false);
    show(s_msg, false);
    show(s_play_layer, false);
    sel_update();
    show(s_sel, true);
}

static void start_game(int who)
{
    s_who = who;
    show(s_sel, false);
    gu_banner_hide(s_banner);
    show(s_hint, false);
    show(s_play_layer, true);
    lv_image_set_src(s_me.img, s_img[who]);
    lv_image_set_src(s_ai.img, s_img[1 - who]);
    s_round = 1;
    s_score_v = 0;
    s_me.super_v = s_ai.super_v = 0;
    s_last_ms = lv_tick_get();
    round_start();
    fighter_draw(&s_me, s_who, false);
    fighter_draw(&s_ai, 1 - s_who, false);
}

static void throw_at(float dx, float dy)
{
    float tx = GU_C + dx, ty = GU_C + dy;
    if (ty > s_me.y - 40) {     /* касание ниже героя — кидаем прямо в соперника */
        tx = s_ai.x;
        ty = s_ai.y;
    }
    throw_ball(&s_me, SIDE_ME, atan2f(ty - (s_me.y - 30), tx - s_me.x));
}

static void touch_cb(lv_event_t *e)
{
    float dx, dy;
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state != ST_PLAY || !gu_touch_point(&dx, &dy)) break;
        if (s_tilt) {
            throw_at(dx, dy);           /* с наклоном бросок — сразу по касанию */
        } else if (dy > 0) {
            s_dragging = true;          /* нижняя половина — бежать за пальцем */
            s_drag_fx = dx;
            s_drag_fy = dy;
            s_drag_sx = s_me.x;
            s_drag_sy = s_me.y;
        }
        break;
    case LV_EVENT_PRESSING:
        if (s_state == ST_PLAY && s_dragging && gu_touch_point(&dx, &dy)) {
            s_me.x = s_drag_sx + (dx - s_drag_fx) * 1.3f;
            s_me.y = s_drag_sy + (dy - s_drag_fy) * 1.0f;
        }
        break;
    case LV_EVENT_RELEASED:
        s_dragging = false;
        break;
    case LV_EVENT_LONG_PRESSED:
        if (s_state == ST_SELECT && pip_imu_ok()) {
            s_tilt = !s_tilt;
            pip_store_set("snow_tilt", s_tilt);
            pip_sound_tone(990, 50);
            sel_update();
        } else if (s_state == ST_PLAY) {
            super_throw(&s_me, SIDE_ME, s_who);
        }
        break;
    case LV_EVENT_SHORT_CLICKED:
        if (s_state == ST_SELECT) {
            if (gu_touch_point(&dx, &dy)) start_game(dx < 0 ? HERO_SIS : HERO_BRO);
        } else if (s_state == ST_PLAY && !s_tilt && gu_touch_point(&dx, &dy) && dy < 0) {
            throw_at(dx, dy);           /* без наклона: касание верхней половины — бросок */
        } else if (s_state == ST_OVER && lv_tick_elaps(s_over_at) > 800) {
            start_game(s_who);
        }
        break;
    case LV_EVENT_GESTURE: {
        lv_indev_t *in = lv_indev_active();
        if (!in || lv_indev_get_gesture_dir(in) != LV_DIR_RIGHT) break;
        if (s_state == ST_SELECT) {
            lv_indev_wait_release(in);
            pip_app_close();
        } else if (s_state == ST_OVER) {
            lv_indev_wait_release(in);
            show_select();
        }
        break;
    }
    default:
        break;
    }
}

static bool snow_back(void)
{
    if (s_state == ST_SELECT) return false;
    show_select();
    return true;
}

static void build_select(lv_obj_t *scr)
{
    s_sel = lv_obj_create(scr);
    lv_obj_remove_style_all(s_sel);
    lv_obj_set_size(s_sel, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_set_style_bg_color(s_sel, lv_color_hex(0x0E1A36), 0);
    lv_obj_set_style_bg_opa(s_sel, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_sel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = pip_label(s_sel, &pip_font_28, 0xBFE4FF, "Снежная битва");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t *q = pip_label(s_sel, &pip_font_20, 0xC8D4F0, "Кем играешь?");
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 72);
    lv_obj_t *vs = pip_label(s_sel, &pip_font_28, 0xFFD60A, "VS");
    lv_obj_align(vs, LV_ALIGN_CENTER, 0, -24);

    for (int i = 0; i < 2; i++) {
        int cx = i == HERO_SIS ? -92 : 92;
        lv_obj_t *pad = gu_dot(s_sel, 146, i == HERO_SIS ? 0x3A2E52 : 0x1E3354);
        lv_obj_align(pad, LV_ALIGN_CENTER, cx, -24);
        lv_obj_t *im = image(s_sel, s_img_big[i]);
        lv_obj_align(im, LV_ALIGN_CENTER, cx, -30);
        lv_obj_t *n = pip_label(s_sel, &pip_font_28, 0xFFFFFF, HERO_NAME[i]);
        lv_obj_align(n, LV_ALIGN_CENTER, cx, 68);
        lv_obj_t *p = pip_label(s_sel, &pip_font_20, i == HERO_SIS ? 0xFF9FC8 : 0x8FC8FF,
                                i == HERO_SIS ? "Шустрая\nсупер: Метель" : "Сильный бросок\nсупер: Глыба");
        lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(p, LV_ALIGN_TOP_MID, cx, PIP_CENTER + 86);
        s_sel_best[i] = pip_label(s_sel, &pip_font_20, 0x8A8AA8, "");
        lv_obj_align(s_sel_best[i], LV_ALIGN_CENTER, cx, -118);
    }
    s_sel_hint = pip_label(s_sel, &pip_font_20, 0x7A86A8, "");
    lv_obj_set_style_text_align(s_sel_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_sel_hint, LV_ALIGN_BOTTOM_MID, 0, -36);
}

static lv_obj_t *make_hat(lv_obj_t *parent)
{
    /* шапка-щит: зелёная с белым помпоном */
    lv_obj_t *h = lv_obj_create(parent);
    lv_obj_remove_style_all(h);
    lv_obj_set_size(h, 44, 26);
    lv_obj_remove_flag(h, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *cap = rect(h, 40, 16, 8, 0x30D158);
    lv_obj_align(cap, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_t *band = rect(h, 44, 6, 3, 0xF4F8FF);
    lv_obj_align(band, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_t *pom = gu_dot(h, 12, 0xF4F8FF);
    lv_obj_align(pom, LV_ALIGN_TOP_MID, 0, 0);
    show(h, false);
    return h;
}

static void snow_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x7F9CC8), 0);
    lv_obj_set_style_bg_grad_color(scr, lv_color_hex(0xC4D6EE), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    for (int h = 0; h < 2; h++) {
        if (!s_img[h]) s_img[h] = img_from_art(h == HERO_SIS ? ART_SIS : ART_BRO, SCALE, OUTLINE);
        if (!s_img_up[h]) s_img_up[h] = img_from_art(h == HERO_SIS ? ART_SIS_UP : ART_BRO_UP, SCALE, OUTLINE);
        if (!s_img_big[h]) s_img_big[h] = img_from_art(h == HERO_SIS ? ART_SIS : ART_BRO, 5, 3);
    }

    /* всё игровое — на своём слое, чтобы разом прятать на экране выбора */
    s_play_layer = lv_obj_create(scr);
    lv_obj_remove_style_all(s_play_layer);
    lv_obj_set_size(s_play_layer, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_remove_flag(s_play_layer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *L = s_play_layer;

    lv_obj_t *ai_name = pip_label(L, &pip_font_20, 0x2A3A60, "");
    lv_obj_align(ai_name, LV_ALIGN_TOP_MID, 0, 50);

    /* разделительная линия из точек */
    for (int i = 0; i < 13; i++) {
        lv_obj_t *d = gu_dot(L, 6, 0xFFFFFF);
        lv_obj_set_style_bg_opa(d, LV_OPA_50, 0);
        gu_place(d, 30 + i * 34, MID_Y, 6);
    }
    for (int i = 0; i < N_FORT; i++) {
        s_fort[i].o = rect(L, 80, 36, 14, 0xF4F8FF);
        lv_obj_set_style_bg_grad_color(s_fort[i].o, lv_color_hex(0xB8CCEA), 0);
        lv_obj_set_style_bg_grad_dir(s_fort[i].o, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_width(s_fort[i].o, 3, 0);
        lv_obj_set_style_border_color(s_fort[i].o, lv_color_hex(0x6E8CBA), 0);
    }

    s_gift = gu_dot(L, 36, 0xFF9F0A);
    lv_obj_set_style_border_width(s_gift, 3, 0);
    lv_obj_set_style_border_color(s_gift, lv_color_hex(0xFFFFFF), 0);
    s_gift_lbl = pip_label(s_gift, &pip_font_20, 0x101014, "");
    lv_obj_center(s_gift_lbl);
    show(s_gift, false);

    s_ai.img = image(L, s_img[1]);
    s_me.img = image(L, s_img[0]);
    lv_obj_set_style_image_recolor(s_ai.img, lv_color_hex(0xFF3040), 0);
    lv_obj_set_style_image_recolor(s_me.img, lv_color_hex(0xFF3040), 0);
    s_ai.hat = make_hat(L);
    s_me.hat = make_hat(L);

    for (int i = 0; i < N_BALL; i++) {
        s_ball[i].o = gu_dot(L, 15, 0xFFFFFF);
        lv_obj_set_style_border_width(s_ball[i].o, 3, 0);
        lv_obj_set_style_border_color(s_ball[i].o, lv_color_hex(0x34507E), 0);
        show(s_ball[i].o, false);
    }
    for (int i = 0; i < N_FX; i++) {
        s_fx[i].o = gu_dot(L, 7, 0xFFFFFF);
        show(s_fx[i].o, false);
    }

    /* табло: сердечки соперника сверху, мои снизу, счёт и раунд по бокам */
    s_ai_hp = pip_label(L, &pip_font_20, 0xFF375F, "");
    lv_obj_align(s_ai_hp, LV_ALIGN_TOP_MID, 0, 22);
    s_me_hp = pip_label(L, &pip_font_20, 0xFF375F, "");
    lv_obj_align(s_me_hp, LV_ALIGN_BOTTOM_MID, 0, -16);
    s_score_lbl = pip_label(L, &pip_font_20, 0x1A2A50, "0");
    lv_obj_align(s_score_lbl, LV_ALIGN_LEFT_MID, 16, -22);
    s_round_lbl = ai_name;
    for (int i = 0; i < AMMO_MAX; i++) {
        s_ammo[i] = gu_dot(L, 12, 0xFFFFFF);
        lv_obj_set_style_border_width(s_ammo[i], 2, 0);
        lv_obj_set_style_border_color(s_ammo[i], lv_color_hex(0x5A7AA8), 0);
        lv_obj_align(s_ammo[i], LV_ALIGN_BOTTOM_MID, -27 + i * 18, -44);
    }
    s_super_arc = gu_arc(L, 222, 8, 0xFF9FC8, true);
    lv_arc_set_bg_angles(s_super_arc, 45, 135);
    lv_obj_set_style_arc_opa(s_super_arc, LV_OPA_30, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_super_arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_super_arc, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(s_super_arc, true, LV_PART_MAIN);

    s_msg = pip_label(L, &pip_font_28, 0xFFFFFF, "");
    lv_obj_set_style_text_align(s_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(s_msg, lv_color_hex(0x0E1A36), 0);
    lv_obj_set_style_bg_opa(s_msg, LV_OPA_70, 0);
    lv_obj_set_style_radius(s_msg, 14, 0);
    lv_obj_set_style_pad_hor(s_msg, 12, 0);
    lv_obj_set_style_pad_ver(s_msg, 4, 0);
    lv_obj_align(s_msg, LV_ALIGN_CENTER, 0, 0);
    show(s_msg, false);

    s_banner = gu_banner(scr);
    gu_banner_hide(s_banner);
    s_hint = pip_label(scr, &pip_font_20, 0x1A2A50, "Свайп вправо — другой герой");
    lv_obj_align(s_hint, LV_ALIGN_CENTER, 0, 120);
    show(s_hint, false);

    build_select(scr);
    gu_touch_layer(scr, touch_cb);

    for (int i = 0; i < 2; i++) s_best[i] = (int)pip_store_get(HERO_KEY[i], 0);
    s_tilt = pip_imu_ok() && pip_store_get("snow_tilt", 1);
    show_select();
    s_last_ms = lv_tick_get();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void snow_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

const pip_app_t snowfight_app = {
    .name = "Снежки",
    .icon = LV_SYMBOL_SHUFFLE,
    .color = 0x64D2FF,
    .create = snow_create,
    .destroy = snow_destroy,
    .on_back = snow_back,
};
