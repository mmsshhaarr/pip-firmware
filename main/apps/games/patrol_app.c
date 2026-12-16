/*
 * «Звёздный патруль»: кораблик внизу круглого экрана летит вверх сквозь
 * космос и стреляет сам. Игра идёт по секторам, в каждом — свои
 * препятствия, свои враги и свой босс:
 *   1. Пояс астероидов — астероиды (большие раскалываются), истребители;
 *      босс «Крейсер».
 *   2. Минное поле — мины (взрываются кольцом пуль), стаи дронов;
 *      босс «Улей» (крутит спираль пуль и выпускает дронов).
 *   3. Ледяная туманность — ледяные осколки, снайперы (мигают глазом перед
 *      выстрелом); босс «Близнецы» (двое, второй после гибели первого злится).
 *   4. Огненный сектор — лазерные ворота (сбей опору!), камикадзе;
 *      босс «Страж» (глаз с прицельным лучом).
 *   5. Чёрная дыра — гравитационные воронки тянут корабль, бронированные
 *      танки (обычные пули почти не берут); босс «Флагман» (две фазы).
 * В каждом секторе 3 уровня по 25 секунд, третий кончается боссом. После
 * пятого босса — следующий «круг»: всё то же, но враги крепче и быстрее.
 * С каждым уровнем враги быстрее, крепче, стреляют чаще и их больше.
 *
 * Оружие (капсулы из сбитых врагов): Б — бластер, В — веер, Л — луч,
 * Р — ракеты, П — плазма (пробивает насквозь), М — молния (бьёт цепочкой).
 * Та же капсула ещё раз или «+» — уровень оружия (до III). Щ — щит,
 * ♥ — жизнь. Попадание по кораблю снимает один уровень оружия.
 *
 * Управление: ведите пальцем в любом месте экрана (корабль повторяет
 * движение пальца) или наклоном часов — переключается долгим нажатием
 * на стартовом экране.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "esp_random.h"
#include "game_util.h"

#define TICK_MS      20
#define STARS        18
#define N_PB         36       /* пули игрока */
#define N_RK         8        /* ракеты */
#define N_PZ         6        /* сгустки плазмы */
#define N_ZAP        4        /* звенья молнии */
#define ZAP_PTS      6
#define N_OB         12       /* препятствия */
#define N_EN         12       /* враги */
#define N_GATE       2        /* лазерные ворота */
#define N_EB         40       /* вражеские пули */
#define N_PU         3        /* капсулы */
#define N_FX         12       /* вспышки взрывов */
#define SHIP_R       14.0f    /* радиус попадания по кораблю (меньше рисунка — так честнее) */
#define SHIP_MIN_Y   190.0f   /* выше корабль не поднимается */
#define FIELD_R      205.0f   /* корабль держится внутри этого круга */
#define LEVEL_TIME   25.0f
#define SHIELD_TIME  9.0f
#define LIVES_START  3
#define LIVES_MAX    5
#define WLVL_MAX     3
#define EDGE_ARC_R   226
#define N_ZONES      5
#define EN_SKINS     5

typedef enum { ST_READY, ST_PLAY, ST_DEAD, ST_OVER } state_t;

/* оружие и капсулы: первые W_COUNT — виды оружия */
enum { W_BLASTER, W_SPREAD, W_LASER, W_ROCKET, W_PLASMA, W_ZAP, W_COUNT };
enum { PU_POWER = W_COUNT, PU_SHIELD, PU_LIFE, PU_KINDS };

/* враги */
enum { E_ZIG, E_DIVER, E_DRONE, E_SNIPER, E_KAMI, E_TANK, E_KINDS };
/* препятствия */
enum { O_BIG, O_SMALL, O_MINE, O_ICE };
/* боссы */
enum { B_CRUISER, B_HIVE, B_TWINS, B_EYE, B_FLAG, B_KINDS };

typedef struct {
    lv_obj_t *o;
    bool on;
    float x, y, vx, vy;
    float hp, t, a, b, c;   /* a, b, c — для поведения */
    int kind, d, st;
    int w, h;               /* размер картинки — для расстановки по центру */
    uint32_t mask;          /* плазма: кого уже задела */
} ent_t;

static const uint32_t PU_COLOR[PU_KINDS] = {
    0xFFD60A, 0xFF9F0A, 0x64D2FF, 0xFF6B3D, 0xBF5AF2, 0xE8E8FF, 0xFFFFFF, 0x30D158, 0xFF375F,
};
static const char *const PU_TEXT[PU_KINDS] = {
    "Б", "В", "Л", "Р", "П", "М", "+", "Щ", PIP_SYMBOL_HEART,
};
static const char *const W_NAME[W_COUNT] = {
    "Бластер", "Веер", "Луч", "Ракеты", "Плазма", "Молния",
};
static const char *const ROMAN[WLVL_MAX + 1] = { "", "I", "II", "III" };

static const int E_SKIN[E_KINDS] = { 0, 0, 1, 2, 3, 4 };
static const float E_R[E_KINDS] = { 20, 20, 15, 20, 17, 24 };
static const float E_HP[E_KINDS] = { 2, 2, 1, 3, 2, 7 };
static const int E_SCORE[E_KINDS] = { 50, 50, 30, 80, 60, 120 };

static const struct {
    const char *name;
    uint32_t bg;
} ZONE[N_ZONES] = {
    { "Пояс астероидов", 0x03030C },
    { "Минное поле", 0x0C0308 },
    { "Ледяная туманность", 0x020A14 },
    { "Огненный сектор", 0x120602 },
    { "Чёрная дыра", 0x07020F },
};
static const char *const BOSS_NAME[B_KINDS] = { "Крейсер!", "Улей!", "Близнецы!", "Страж!", "Флагман!" };
static const float BOSS_HP[B_KINDS] = { 50, 70, 38, 80, 120 };

typedef struct {
    lv_obj_t *o;
    bool on;
    float x, y, hp, hw, hh;
    int w, h;
} bpart_t;

typedef struct {
    lv_obj_t *pa, *pb, *beam, *glow;
    bool on;
    float y, cx, hw, ha, hb, t, amp;
} gate_t;

static lv_obj_t *s_scr;
static lv_obj_t *s_ship, *s_flame, *s_shield_ring, *s_laser, *s_laser_glow;
static lv_obj_t *s_score, *s_lives, *s_level_lbl, *s_wlbl, *s_msg, *s_banner, *s_hint;
static lv_obj_t *s_warc, *s_boss_bar;
static lv_obj_t *s_star[STARS];
static float s_star_x[STARS], s_star_y[STARS], s_star_v[STARS];

static ent_t s_pb[N_PB], s_rk[N_RK], s_pz[N_PZ], s_ob[N_OB], s_en[N_EN], s_eb[N_EB], s_pu[N_PU], s_fx[N_FX];
static lv_obj_t *s_en_skin[N_EN][EN_SKINS], *s_en_eye[N_EN];
static lv_obj_t *s_zap[N_ZAP];
static lv_point_precise_t s_zap_pts[N_ZAP][ZAP_PTS];
static float s_zap_vis;
static gate_t s_gate[N_GATE];

static struct {
    lv_obj_t *o, *ring;
    bool on;
    float x, y, t;
} s_hole;

/* босс: до двух частей (у «Близнецов» их две) */
static lv_obj_t *s_bobj[B_KINDS + 1], *s_eye_iris, *s_hive_core;
static lv_obj_t *s_beam, *s_beam_warn;
static lv_point_precise_t s_beam_pts[2], s_warn_pts[2];
static struct {
    bool on, ready, rage;
    int type, beam_st;
    float t, fire_t, aim_t, spec_t, hp_max, ang, beam_t, beam_a, mt;
    bpart_t p[2];
} s_bs;

static lv_timer_t *s_tick;
static state_t s_state;
static uint32_t s_last_ms, s_over_at, s_msg_until;
static float s_px, s_py;              /* корабль */
static float s_fire_t, s_rocket_t, s_invuln, s_shield, s_dead_t;
static float s_lvl_t, s_ob_t, s_en_t, s_sp_t, s_bob, s_laser_snd;
static int s_weapon, s_wlvl, s_lives_v, s_level, s_score_v, s_best;
static bool s_tilt;                   /* управление наклоном */
static float s_tilt0[2];              /* «ноль» наклона, снятый при старте */
static float s_drag_fx, s_drag_fy, s_drag_sx, s_drag_sy;
static bool s_dragging;

/* ---------- мелочи ---------- */

static float frand(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.0f;
}

static float clampf(float v, float lo, float hi) { return fmaxf(lo, fminf(hi, v)); }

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

static lv_obj_t *box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void border(lv_obj_t *o, int w, uint32_t color)
{
    lv_obj_set_style_border_width(o, w, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(color), 0);
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void ent_on(ent_t *e, float x, float y)
{
    e->on = true;
    e->x = x;
    e->y = y;
    e->vx = e->vy = 0;
    e->t = e->a = e->b = e->c = 0;
    e->st = 0;
    e->mask = 0;
    lv_obj_remove_flag(e->o, LV_OBJ_FLAG_HIDDEN);
}

static void ent_off(ent_t *e)
{
    e->on = false;
    lv_obj_add_flag(e->o, LV_OBJ_FLAG_HIDDEN);
}

static ent_t *pool_get(ent_t *a, int n)
{
    for (int i = 0; i < n; i++)
        if (!a[i].on) return &a[i];
    return NULL;
}

static int pool_count(const ent_t *a, int n)
{
    int c = 0;
    for (int i = 0; i < n; i++) c += a[i].on;
    return c;
}

static void ent_place(ent_t *e)
{
    lv_obj_set_pos(e->o, (int)lroundf(e->x) - e->w / 2, (int)lroundf(e->y) - e->h / 2);
}

/* Вышел ли объект за пределы видимого круга (с запасом m) */
static bool off_screen(float x, float y, float m)
{
    return y > PIP_SCREEN_SIZE + m || y < -m - 40 || x < -m || x > PIP_SCREEN_SIZE + m ||
           (y > GU_C && hypotf(x - GU_C, y - GU_C) > GU_C + m);
}

/* Половина ширины круглого экрана на высоте y (минус отступ pad) */
static float half_chord(float y, float pad)
{
    float dy = fabsf(y - GU_C), r = GU_C - pad;
    return dy >= r ? 0 : sqrtf(r * r - dy * dy);
}

/* Ломаная линия lv_line по точкам экрана: объект ставим в угол рамки,
 * чтобы LVGL перерисовывал только её, а не весь экран */
static void line_set(lv_obj_t *l, lv_point_precise_t *pts, const float *xs, const float *ys, int n)
{
    float mx = xs[0], my = ys[0];
    for (int i = 1; i < n; i++) {
        mx = fminf(mx, xs[i]);
        my = fminf(my, ys[i]);
    }
    int pad = 8;
    for (int i = 0; i < n; i++) {
        pts[i].x = (lv_value_precise_t)(xs[i] - mx + pad);
        pts[i].y = (lv_value_precise_t)(ys[i] - my + pad);
    }
    lv_obj_set_pos(l, (int)mx - pad, (int)my - pad);
    lv_line_set_points(l, pts, n);
}

static lv_obj_t *make_line(lv_obj_t *parent, int w, uint32_t color, lv_opa_t opa)
{
    lv_obj_t *l = lv_line_create(parent);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_line_width(l, w, 0);
    lv_obj_set_style_line_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_line_opa(l, opa, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
    return l;
}

/* ---------- сложность ---------- */

static int zone(void) { return ((s_level - 1) / 3) % N_ZONES; }
static int loop_n(void) { return (s_level - 1) / (3 * N_ZONES); }
/* скорость врагов и пуль */
static float diff_speed(void) { return fminf(2.0f, 1.0f + 0.05f * (s_level - 1)); }
/* прочность врагов */
static float hpk(void) { return 1.0f + 0.12f * (s_level - 1); }
/* множитель пауз между выстрелами и появлениями (меньше — чаще) */
static float pace(void) { return fmaxf(0.45f, 1.0f - 0.04f * (s_level - 1)); }
static float bullet_speed(float base) { return fminf(340, base * diff_speed()); }

static void show_msg(const char *text, uint32_t color, uint32_t ms)
{
    lv_label_set_text(s_msg, text);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(color), 0);
    lv_obj_remove_flag(s_msg, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(s_msg, LV_ALIGN_CENTER, 0, -30);
    s_msg_until = lv_tick_get() + ms;
}

static void weapon_hud(void)
{
    lv_obj_set_style_arc_color(s_warc, lv_color_hex(PU_COLOR[s_weapon]), LV_PART_INDICATOR);
    lv_arc_set_angles(s_warc, 0, 120 * s_wlvl - 4);
    lv_label_set_text_fmt(s_wlbl, "%s %s", W_NAME[s_weapon], ROMAN[s_wlvl]);
    lv_obj_set_style_text_color(s_wlbl, lv_color_hex(PU_COLOR[s_weapon]), 0);
}

static void hud_update(void)
{
    lv_label_set_text_fmt(s_score, "%d", s_score_v);
    char buf[48] = "";
    for (int i = 0; i < s_lives_v && i < LIVES_MAX; i++) strcat(buf, PIP_SYMBOL_HEART " ");
    lv_label_set_text(s_lives, buf);
    lv_label_set_text_fmt(s_level_lbl, "Уровень %d", s_level);
    weapon_hud();
}

static void add_score(int v)
{
    s_score_v += v;
    lv_label_set_text_fmt(s_score, "%d", s_score_v);
}

/* ---------- взрывы ---------- */

static void boom(float x, float y, int size, uint32_t color)
{
    ent_t *e = pool_get(s_fx, N_FX);
    if (!e) return;
    ent_on(e, x, y);
    e->d = size;
    lv_obj_set_style_border_color(e->o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(e->o, lv_color_hex(color), 0);
}

static void fx_step(float dt)
{
    for (int i = 0; i < N_FX; i++) {
        ent_t *e = &s_fx[i];
        if (!e->on) continue;
        e->t += dt;
        float k = e->t / 0.4f;
        if (k >= 1) {
            ent_off(e);
            continue;
        }
        int d = (int)(e->d * (0.3f + 0.7f * k));
        lv_obj_set_size(e->o, d, d);
        lv_obj_set_style_border_width(e->o, LV_MAX(2, (int)(8 * (1 - k))), 0);
        lv_obj_set_style_bg_opa(e->o, (lv_opa_t)(120 * (1 - k) * (1 - k)), 0);
        lv_obj_set_style_opa(e->o, (lv_opa_t)(255 * (1 - k)), 0);
        gu_place(e->o, e->x, e->y, d);
    }
}

/* ---------- капсулы ---------- */

static void spawn_powerup(float x, float y, int k)
{
    ent_t *e = pool_get(s_pu, N_PU);
    if (!e) return;
    if (k == PU_LIFE && s_lives_v >= LIVES_MAX) k = PU_SHIELD;
    ent_on(e, clampf(x, 70, PIP_SCREEN_SIZE - 70), y);
    e->kind = k;
    e->vy = 85;
    lv_obj_set_style_bg_color(e->o, lv_color_hex(PU_COLOR[k]), 0);
    lv_label_set_text(lv_obj_get_child(e->o, 0), PU_TEXT[k]);
    ent_place(e);
}

static int random_powerup(void)
{
    float r = frand(0, 1);
    return r < 0.16f ? W_SPREAD : r < 0.29f ? W_LASER : r < 0.42f ? W_ROCKET : r < 0.55f ? W_PLASMA
         : r < 0.68f ? W_ZAP : r < 0.84f ? PU_POWER : r < 0.95f ? PU_SHIELD : PU_LIFE;
}

static void drop_powerup(float x, float y, float chance)
{
    if (frand(0, 1) < chance) spawn_powerup(x, y, random_powerup());
}

static void take_powerup(int k)
{
    pip_sound_tone(880, 50);
    pip_sound_tone(1175, 50);
    pip_sound_tone(1568, 90);
    add_score(20);
    char buf[40];
    if (k == PU_SHIELD) {
        s_shield = SHIELD_TIME;
        show_msg("Щит!", PU_COLOR[k], 1000);
    } else if (k == PU_LIFE) {
        if (s_lives_v < LIVES_MAX) s_lives_v++;
        hud_update();
        show_msg("+1 жизнь", PU_COLOR[k], 1000);
    } else {
        if (k == PU_POWER || k == s_weapon) {
            if (s_wlvl < WLVL_MAX) s_wlvl++;
            else add_score(100);
        } else {
            s_weapon = k;
        }
        snprintf(buf, sizeof(buf), "%s %s!", W_NAME[s_weapon], ROMAN[s_wlvl]);
        show_msg(buf, PU_COLOR[s_weapon], 1000);
        weapon_hud();
    }
}

/* ---------- вражеские пули ---------- */

static void enemy_fire(float x, float y, float vx, float vy)
{
    ent_t *b = pool_get(s_eb, N_EB);
    if (!b) return;
    ent_on(b, x, y);
    b->vx = vx;
    b->vy = vy;
    ent_place(b);
}

static void aimed_fire(float x, float y, float speed, float spread)
{
    float a = atan2f(s_px - x, s_py - y) + spread;
    enemy_fire(x, y, sinf(a) * speed, cosf(a) * speed);
}

static void fan_fire(float x, float y, int n, float step, float speed)
{
    for (int k = 0; k < n; k++) {
        float a = (k - (n - 1) / 2.0f) * step;
        enemy_fire(x, y, sinf(a) * speed, cosf(a) * speed);
    }
}

static void ring_fire(float x, float y, int n, float speed, float a0)
{
    for (int k = 0; k < n; k++) {
        float a = a0 + k * 2 * (float)M_PI / n;
        enemy_fire(x, y, sinf(a) * speed, cosf(a) * speed);
    }
}

/* ---------- препятствия ---------- */

static void ob_spawn(int kind, float x, float y, float vx)
{
    ent_t *e = pool_get(s_ob, N_OB);
    if (!e) return;
    ent_on(e, x, y);
    e->kind = kind;
    e->vx = vx;
    lv_obj_t *o = e->o;
    for (int i = 0; i < 7; i++) show(lv_obj_get_child(o, i), false);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    if (kind == O_BIG || kind == O_SMALL) {
        bool big = kind == O_BIG;
        e->d = big ? (int)frand(50, 60) : (int)frand(26, 34);
        e->hp = big ? 3.5f * hpk() : 1.0f + 0.5f * (s_level >= 5) * hpk();
        e->vy = (big ? frand(70, 105) : frand(95, 140)) * diff_speed();
        e->w = e->h = e->d;
        lv_obj_set_size(o, e->d, e->d);
        lv_obj_set_style_bg_color(o, lv_color_hex(big ? 0x6E5A48 : 0x7C6A58), 0);
        border(o, 3, 0xA08C76);
        /* кратеры — пропорционально размеру */
        lv_obj_t *c1 = lv_obj_get_child(o, 0), *c2 = lv_obj_get_child(o, 1);
        int d1 = e->d / 4, d2 = e->d / 5;
        lv_obj_set_size(c1, d1, d1);
        lv_obj_set_pos(c1, e->d / 5, e->d / 4);
        lv_obj_set_size(c2, d2, d2);
        lv_obj_set_pos(c2, e->d / 2 + 1, e->d / 2);
        show(c1, true);
        show(c2, true);
    } else if (kind == O_MINE) {
        e->d = 34;
        e->hp = 2.0f * hpk();
        e->vy = frand(45, 70) * diff_speed();
        e->w = e->h = e->d;
        lv_obj_set_size(o, e->d, e->d);
        lv_obj_set_style_bg_color(o, lv_color_hex(0x4A0E18), 0);
        border(o, 3, 0xFF453A);
        for (int i = 2; i < 7; i++) show(lv_obj_get_child(o, i), true);
    } else {   /* ледяной осколок */
        e->d = 18;
        e->hp = 1.0f * hpk();
        e->vy = frand(190, 250) * diff_speed();
        e->w = 14;
        e->h = 34;
        lv_obj_set_size(o, e->w, e->h);
        lv_obj_set_style_radius(o, 7, 0);
        lv_obj_set_style_bg_color(o, lv_color_hex(0xCFF4FF), 0);
        border(o, 3, 0x64D2FF);
    }
    ent_place(e);
}

static void ob_kill(ent_t *e)
{
    ent_off(e);
    switch (e->kind) {
    case O_BIG:     /* большой раскалывается на два маленьких */
        boom(e->x, e->y, e->d + 24, 0xFFB340);
        add_score(25);
        ob_spawn(O_SMALL, e->x - 10, e->y, -60);
        ob_spawn(O_SMALL, e->x + 10, e->y, 60);
        drop_powerup(e->x, e->y, 0.25f);
        pip_sound_tone(140, 90);
        break;
    case O_SMALL:
        boom(e->x, e->y, e->d + 24, 0xFFB340);
        add_score(10);
        pip_sound_tone(260, 40);
        break;
    case O_MINE:    /* мина рвётся кольцом пуль — стреляй издалека */
        boom(e->x, e->y, 90, 0xFF453A);
        add_score(30);
        ring_fire(e->x, e->y, 8 + 2 * loop_n(), bullet_speed(130), frand(0, 1));
        drop_powerup(e->x, e->y, 0.12f);
        pip_sound_tone(110, 140);
        break;
    default:
        boom(e->x, e->y, 40, 0x64D2FF);
        add_score(15);
        pip_sound_tone(1400, 30);
        break;
    }
}

/* ---------- лазерные ворота и чёрная дыра ---------- */

static void gate_spawn(void)
{
    for (int g = 0; g < N_GATE; g++) {
        gate_t *G = &s_gate[g];
        if (G->on) continue;
        G->on = true;
        G->y = -20;
        G->cx = GU_C + frand(-50, 50);
        G->hw = frand(75, 105);
        G->amp = frand(25, 55);
        G->t = frand(0, 6.28f);
        G->ha = G->hb = 5.0f * hpk();
        show(G->pa, true);
        show(G->pb, true);
        show(G->beam, true);
        show(G->glow, true);
        return;
    }
}

static void gate_off(gate_t *G)
{
    G->on = false;
    show(G->pa, false);
    show(G->pb, false);
    show(G->beam, false);
    show(G->glow, false);
}

static float gate_x(const gate_t *G, int side)
{
    return G->cx + sinf(G->t * 0.9f) * G->amp + (side ? G->hw : -G->hw);
}

static void gate_kill(gate_t *G)
{
    boom(gate_x(G, 0), G->y, 60, 0xFF9F0A);
    boom(gate_x(G, 1), G->y, 60, 0xFF9F0A);
    gate_off(G);
    add_score(60);
    drop_powerup(G->cx, G->y, 0.3f);
    pip_sound_tone(180, 80);
    pip_sound_tone(110, 140);
}

static void hole_spawn(void)
{
    if (s_hole.on) return;
    s_hole.on = true;
    s_hole.x = GU_C + frand(-90, 90);
    s_hole.y = -60;
    s_hole.t = 0;
    show(s_hole.o, true);
    show(s_hole.ring, true);
}

static void hole_off(void)
{
    s_hole.on = false;
    show(s_hole.o, false);
    show(s_hole.ring, false);
}

/* ---------- враги ---------- */

static ent_t *en_spawn(int kind, float x, float y)
{
    ent_t *e = pool_get(s_en, N_EN);
    if (!e) return NULL;
    ent_on(e, x, y);
    e->kind = kind;
    e->hp = E_HP[kind] * hpk();
    e->d = 0;
    if (kind == E_SNIPER) lv_obj_set_style_bg_color(s_en_eye[e - s_en], lv_color_hex(0x0A3A12), 0);
    for (int i = 0; i < EN_SKINS; i++) show(s_en_skin[e - s_en][i], i == E_SKIN[kind]);
    lv_obj_set_style_opa(e->o, LV_OPA_COVER, 0);
    float ds = diff_speed();
    switch (kind) {
    case E_ZIG:
        e->vy = frand(85, 115) * ds;
        e->a = x;                         /* центр «змейки» */
        e->b = frand(1.4f, 2.4f);         /* частота */
        e->t = frand(0, 6.28f);
        e->c = frand(0.6f, 1.6f);
        break;
    case E_DIVER:
        e->vy = frand(90, 120) * ds;
        e->c = frand(0.6f, 1.6f);
        break;
    case E_DRONE:
        e->vy = 110 * ds;
        e->a = x;
        e->c = frand(1.0f, 4.0f);
        break;
    case E_SNIPER:
        e->vy = 90;
        e->a = frand(85, 135);            /* где остановиться */
        e->c = 1.4f;
        break;
    case E_KAMI:
        e->vy = 130 * ds;
        e->a = frand(90, 150);
        break;
    case E_TANK:
        e->vy = 42 * ds;
        e->c = 1.5f;
        break;
    }
    ent_place(e);
    return e;
}

static void drone_wave(float cx)
{
    int n = 4 + LV_MIN(3, s_level / 4);
    for (int i = 0; i < n; i++) {
        ent_t *e = en_spawn(E_DRONE, cx, -30 - i * 36);
        if (!e) break;
        e->b = -i * 0.55f;                /* каждый следующий повторяет путь первого */
    }
}

static void en_kill(ent_t *e)
{
    ent_off(e);
    boom(e->x, e->y, e->kind == E_TANK ? 90 : e->kind == E_DRONE ? 50 : 70, e->kind == E_DRONE ? 0xBF5AF2 : 0xFF6B3D);
    add_score(E_SCORE[e->kind]);
    drop_powerup(e->x, e->y, e->kind == E_TANK ? 0.5f : e->kind == E_DRONE ? 0.1f : 0.22f);
    pip_sound_tone(200, 60);
    pip_sound_tone(120, 120);
}

/* ---------- босс ---------- */

static void boss_bar_update(void)
{
    float hp = 0;
    for (int i = 0; i < 2; i++)
        if (s_bs.p[i].on) hp += fmaxf(0, s_bs.p[i].hp);
    lv_obj_set_width(s_boss_bar, LV_MAX(2, (int)(200 * hp / s_bs.hp_max)));
}

static void boss_start(void)
{
    int type = zone();
    memset(&s_bs.p, 0, sizeof(s_bs.p));
    s_bs.on = true;
    s_bs.ready = s_bs.rage = false;
    s_bs.type = type;
    s_bs.t = s_bs.mt = 0;
    s_bs.fire_t = 2.0f;
    s_bs.aim_t = 2.6f;
    s_bs.spec_t = 4.0f;
    s_bs.ang = 0;
    s_bs.beam_st = 0;
    float hp = (BOSS_HP[type] + (type == B_TWINS ? 8 : 12) * s_level) * (1 + 0.3f * loop_n());
    static const int W[B_KINDS] = { 170, 130, 100, 124, 220 }, H[B_KINDS] = { 68, 130, 56, 124, 92 };
    static const float HW[B_KINDS] = { 80, 60, 46, 58, 100 }, HH[B_KINDS] = { 28, 60, 24, 58, 36 };
    int parts = type == B_TWINS ? 2 : 1;
    for (int i = 0; i < parts; i++) {
        bpart_t *p = &s_bs.p[i];
        p->o = s_bobj[type + i + (type > B_TWINS)];   /* у Близнецов два рисунка */
        p->on = true;
        p->x = GU_C + (i ? 80 : -80) * (parts - 1);
        p->y = -70;
        p->hp = hp;
        p->w = W[type];
        p->h = H[type];
        p->hw = HW[type];
        p->hh = HH[type];
        show(p->o, true);
    }
    s_bs.hp_max = hp * parts;
    boss_bar_update();
    show(s_boss_bar, true);
    show(s_level_lbl, false);    /* на его месте — полоска прочности босса */
    show_msg(BOSS_NAME[type], 0xFF453A, 1800);
    pip_sound_tone(220, 160);
    pip_sound_tone(165, 160);
    pip_sound_tone(220, 160);
    pip_sound_tone(165, 300);
}

static void beam_hide(void)
{
    show(s_beam, false);
    show(s_beam_warn, false);
}

static void level_up(void)
{
    int old_zone = zone();
    s_level++;
    s_lvl_t = 0;
    s_sp_t = 4.0f;
    hud_update();
    char buf[64];
    if (zone() != old_zone) {
        lv_obj_set_style_bg_color(s_scr, lv_color_hex(ZONE[zone()].bg), 0);
        if (zone() == 0)
            snprintf(buf, sizeof(buf), "Круг %d!\nВраги сильнее", loop_n() + 1);
        else
            snprintf(buf, sizeof(buf), "Уровень %d\n%s", s_level, ZONE[zone()].name);
        show_msg(buf, 0xFFFFFF, 2400);
    } else {
        snprintf(buf, sizeof(buf), "Уровень %d", s_level);
        show_msg(buf, 0xFFFFFF, 1600);
    }
    pip_sound_tone(660, 70);
    pip_sound_tone(880, 70);
    pip_sound_tone(1320, 120);
}

static void boss_kill(void)
{
    s_bs.on = false;
    beam_hide();
    show(s_boss_bar, false);
    show(s_level_lbl, true);
    float x = s_bs.p[0].x, y = s_bs.p[0].y;
    for (int i = 0; i < 6; i++)
        boom(x + frand(-80, 80), y + frand(-30, 30), (int)frand(60, 120), i % 2 ? 0xFF453A : 0xFFD60A);
    add_score(500 + 150 * s_bs.type + 300 * loop_n());
    spawn_powerup(x - 50, y, PU_POWER);
    spawn_powerup(x + 50, y, random_powerup());
    pip_sound_tone(300, 80);
    pip_sound_tone(200, 80);
    pip_sound_tone(120, 250);
    level_up();
}

static void boss_part_hit(int i, float dmg)
{
    bpart_t *p = &s_bs.p[i];
    if (!p->on) return;
    p->hp -= dmg;
    if (p->hp <= 0) {
        p->on = false;
        show(p->o, false);
        if (!s_bs.p[0].on && !s_bs.p[1].on) {
            /* убит последний — общий взрыв от его места */
            s_bs.p[0].x = p->x;
            s_bs.p[0].y = p->y;
            boss_kill();
            return;
        }
        boom(p->x, p->y, 120, 0xFFD60A);
        s_bs.rage = true;
        show_msg("Ярость!", 0xFF453A, 1200);
        pip_sound_tone(150, 200);
    }
    boss_bar_update();
}

static bool boss_round(void) { return s_bs.type == B_HIVE || s_bs.type == B_EYE; }

static bool boss_part_test(int i, float x, float y, float r)
{
    const bpart_t *p = &s_bs.p[i];
    if (!s_bs.on || !p->on) return false;
    if (boss_round()) return hypotf(x - p->x, y - p->y) < p->hw + r;
    return fabsf(x - p->x) < p->hw + r && fabsf(y - p->y) < p->hh + r;
}

/* ---------- цели: общий список для пуль, луча, ракет, плазмы, молнии ---------- */

#define T_OB   N_EN
#define T_GATE (N_EN + N_OB)
#define T_BOSS (T_GATE + 2 * N_GATE)
#define NT     (T_BOSS + 2)

static bool target_get(int i, float *x, float *y, float *r)
{
    if (i < T_OB) {
        ent_t *e = &s_en[i];
        if (!e->on) return false;
        *x = e->x; *y = e->y; *r = E_R[e->kind];
    } else if (i < T_GATE) {
        ent_t *e = &s_ob[i - T_OB];
        if (!e->on) return false;
        *x = e->x; *y = e->y; *r = e->d / 2.0f;
    } else if (i < T_BOSS) {
        gate_t *G = &s_gate[(i - T_GATE) / 2];
        if (!G->on) return false;
        *x = gate_x(G, (i - T_GATE) & 1); *y = G->y; *r = 15;
    } else {
        bpart_t *p = &s_bs.p[i - T_BOSS];
        if (!s_bs.on || !p->on) return false;
        *x = p->x; *y = p->y; *r = p->hw;
    }
    return *y > -15;
}

static bool target_test(int i, float x, float y, float r)
{
    if (i >= T_BOSS) return boss_part_test(i - T_BOSS, x, y, r);
    float tx, ty, tr;
    if (!target_get(i, &tx, &ty, &tr)) return false;
    if (i >= T_OB && i < T_GATE && s_ob[i - T_OB].kind == O_ICE)
        return fabsf(x - tx) < 7 + r && fabsf(y - ty) < 17 + r;
    return hypotf(tx - x, ty - y) < tr + r;
}

/* heavy — ракеты, плазма, молния, луч: пробивают броню танков */
static void target_damage(int i, float dmg, bool heavy)
{
    if (i < T_OB) {
        ent_t *e = &s_en[i];
        if (!e->on) return;
        if (e->kind == E_TANK && !heavy) dmg *= 0.35f;
        e->hp -= dmg;
        if (e->hp <= 0) en_kill(e);
    } else if (i < T_GATE) {
        ent_t *e = &s_ob[i - T_OB];
        if (!e->on) return;
        e->hp -= dmg;
        if (e->hp <= 0) ob_kill(e);
    } else if (i < T_BOSS) {
        gate_t *G = &s_gate[(i - T_GATE) / 2];
        if (!G->on) return;
        float *hp = (i - T_GATE) & 1 ? &G->hb : &G->ha;
        *hp -= dmg;
        if (*hp <= 0) gate_kill(G);
    } else {
        boss_part_hit(i - T_BOSS, dmg);
    }
}

/* Попадание снаряда в точке (x, y): первая задетая цель получает урон */
static bool projectile_hit(float x, float y, float r, float dmg, bool heavy)
{
    for (int i = 0; i < NT; i++) {
        if (target_test(i, x, y, r)) {
            target_damage(i, dmg, heavy);
            return true;
        }
    }
    return false;
}

/* Ближайшая цель выше точки; враги и босс в приоритете. -1 — целей нет */
static int nearest_target(float x, float y, float maxd, uint32_t skip)
{
    float best = maxd;
    int bi = -1;
    for (int i = 0; i < NT; i++) {
        float tx, ty, tr;
        if ((skip >> i) & 1 || !target_get(i, &tx, &ty, &tr) || ty > y + 20) continue;
        float d = hypotf(tx - x, ty - y);
        if (i < T_OB || i >= T_BOSS) d *= 0.6f;
        if (d < best) { best = d; bi = i; }
    }
    return bi;
}

/* ---------- игрок ---------- */

static void ship_draw(void)
{
    lv_obj_set_pos(s_ship, (int)lroundf(s_px) - 22, (int)lroundf(s_py) - 26);
    bool vis = s_state != ST_DEAD && s_state != ST_OVER;
    /* после попадания корабль мигает */
    if (vis && s_invuln > 0 && ((int)(s_invuln * 10) & 1)) vis = false;
    show(s_ship, vis);
    lv_obj_set_height(s_flame, 8 + (int)(esp_random() % 9));
    if (s_shield > 0 && vis) {
        show(s_shield_ring, true);
        /* в последние 2 секунды щит мигает — скоро кончится */
        lv_opa_t op = s_shield < 2 && ((int)(s_shield * 8) & 1) ? LV_OPA_30 : LV_OPA_COVER;
        lv_obj_set_style_border_opa(s_shield_ring, op, 0);
        gu_place(s_shield_ring, s_px, s_py, 74);
    } else {
        show(s_shield_ring, false);
    }
}

static void ship_clamp(void)
{
    s_py = fmaxf(SHIP_MIN_Y, s_py);
    float dx = s_px - GU_C, dy = s_py - GU_C, d = hypotf(dx, dy);
    if (d > FIELD_R) {
        s_px = GU_C + dx * FIELD_R / d;
        s_py = GU_C + dy * FIELD_R / d;
    }
}

static void player_hit(void)
{
    if (s_invuln > 0 || s_state != ST_PLAY) return;
    if (s_shield > 0) return;
    s_lives_v--;
    boom(s_px, s_py, 90, 0x40E0D0);
    pip_sound_tone(400, 60);
    pip_sound_tone(150, 220);
    /* оружие теряет один уровень; с первого — обратно к бластеру */
    if (s_wlvl > 1) s_wlvl--;
    else s_weapon = W_BLASTER;
    hud_update();
    if (s_lives_v <= 0) {
        s_state = ST_DEAD;
        s_dead_t = 0;
        boom(s_px, s_py, 130, 0xFFD60A);
        return;
    }
    s_invuln = 2.0f;
}

/* Корабль касается круга (x, y, r)? Щит сбивает всё, что в него влетело */
static int ship_touch(float x, float y, float r)
{
    float d = hypotf(x - s_px, y - s_py);
    if (s_shield > 0 && d < 37 + r) return 2;
    return d < SHIP_R + r - 3 ? 1 : 0;
}

static void fire_bullet(float x, float y, float vx, float vy)
{
    ent_t *b = pool_get(s_pb, N_PB);
    if (!b) return;
    ent_on(b, x, y);
    b->vx = vx;
    b->vy = vy;
    ent_place(b);
}

static void blaster(void)
{
    if (s_wlvl == 1) {
        fire_bullet(s_px, s_py - 28, 0, -640);
    } else if (s_wlvl == 2) {
        fire_bullet(s_px - 7, s_py - 26, 0, -640);
        fire_bullet(s_px + 7, s_py - 26, 0, -640);
    } else {
        fire_bullet(s_px, s_py - 28, 0, -660);
        fire_bullet(s_px - 12, s_py - 22, -70, -630);
        fire_bullet(s_px + 12, s_py - 22, 70, -630);
    }
}

static void zap_fire(void)
{
    int chain = 1 + s_wlvl;
    float fx = s_px, fy = s_py - 28;
    uint32_t used = 0;
    int n = 0;
    for (int k = 0; k < chain && k < N_ZAP; k++) {
        int i = nearest_target(fx, fy, k ? 170 : 300, used);
        if (i < 0) break;
        float tx, ty, tr;
        target_get(i, &tx, &ty, &tr);
        /* ломаная-молния от предыдущей точки к цели */
        float xs[ZAP_PTS], ys[ZAP_PTS];
        float dx = tx - fx, dy = ty - fy, l = fmaxf(1, hypotf(dx, dy));
        for (int p = 0; p < ZAP_PTS; p++) {
            float u = (float)p / (ZAP_PTS - 1), j = (p == 0 || p == ZAP_PTS - 1) ? 0 : frand(-12, 12);
            xs[p] = fx + dx * u - dy / l * j;
            ys[p] = fy + dy * u + dx / l * j;
        }
        line_set(s_zap[k], s_zap_pts[k], xs, ys, ZAP_PTS);
        show(s_zap[k], true);
        used |= 1u << i;
        target_damage(i, 2.0f + 0.5f * s_wlvl, true);
        fx = tx;
        fy = ty;
        n++;
    }
    if (n) {
        s_zap_vis = 0.1f;
        pip_sound_tone(2200 + esp_random() % 400, 20);
    } else {
        fire_bullet(s_px, s_py - 28, 0, -640);    /* целей нет — обычный выстрел */
    }
}

static void player_fire(float dt)
{
    s_fire_t -= dt;
    s_rocket_t -= dt;
    if (s_weapon == W_LASER) return;      /* луч считается отдельно */
    if (s_fire_t <= 0) {
        switch (s_weapon) {
        case W_SPREAD: {
            int n = 1 + 2 * s_wlvl;
            for (int i = 0; i < n; i++) {
                float a = (i - (n - 1) / 2.0f) * 0.15f;
                fire_bullet(s_px + (i - n / 2) * 3, s_py - 26, sinf(a) * 600, -cosf(a) * 600);
            }
            s_fire_t = 0.22f;
            break;
        }
        case W_PLASMA: {
            int n = s_wlvl == 3 ? 2 : 1;
            for (int i = 0; i < n; i++) {
                ent_t *p = pool_get(s_pz, N_PZ);
                if (!p) break;
                ent_on(p, s_px + (n == 2 ? (i ? 10 : -10) : 0), s_py - 30);
                p->vx = n == 2 ? (i ? 50 : -50) : 0;
                p->vy = -340;
                p->d = 14 + 4 * s_wlvl;
                p->w = p->h = p->d;
                lv_obj_set_size(p->o, p->d, p->d);
                ent_place(p);
            }
            s_fire_t = s_wlvl == 1 ? 0.45f : s_wlvl == 2 ? 0.36f : 0.34f;
            pip_sound_tone(330, 30);
            break;
        }
        case W_ZAP:
            zap_fire();
            s_fire_t = 0.36f;
            break;
        default:     /* бластер; с ракетами тоже стреляет бластер первого уровня */
            if (s_weapon == W_ROCKET) fire_bullet(s_px, s_py - 28, 0, -640);
            else blaster();
            s_fire_t = 0.17f;
            break;
        }
    }
    if (s_weapon == W_ROCKET && s_rocket_t <= 0) {
        int pairs = s_wlvl == 3 ? 2 : 1;
        for (int k = 0; k < pairs; k++)
            for (int side = -1; side <= 1; side += 2) {
                ent_t *r = pool_get(s_rk, N_RK);
                if (!r) break;
                ent_on(r, s_px + side * (18 + 8 * k), s_py - 6 + 8 * k);
                r->vx = side * (120 + 80 * k);
                r->vy = -260;
                ent_place(r);
            }
        s_rocket_t = s_wlvl == 1 ? 0.6f : s_wlvl == 2 ? 0.4f : 0.5f;
        pip_sound_tone(520, 25);
    }
}

static void laser_step(float dt)
{
    if (s_weapon != W_LASER || s_state != ST_PLAY) {
        show(s_laser, false);
        show(s_laser_glow, false);
        return;
    }
    int top = 0, h = (int)s_py - 26 - top;
    int w = 3 + 3 * s_wlvl + (int)(esp_random() % 3);
    int gw = 14 + 6 * s_wlvl;
    show(s_laser, true);
    show(s_laser_glow, true);
    lv_obj_set_size(s_laser, w, h);
    lv_obj_set_pos(s_laser, (int)s_px - w / 2, top);
    lv_obj_set_size(s_laser_glow, gw, h);
    lv_obj_set_pos(s_laser_glow, (int)s_px - gw / 2, top);
    /* луч прожигает всё на своей линии */
    float dmg = (6.0f + 3.0f * s_wlvl) * dt;
    for (int i = 0; i < NT; i++) {
        float tx, ty, tr;
        if (!target_get(i, &tx, &ty, &tr) || ty > s_py) continue;
        if (fabsf(tx - s_px) < tr + gw / 2.0f - 4) target_damage(i, dmg, true);
    }
    s_laser_snd -= dt;
    if (s_laser_snd <= 0) {
        pip_sound_tone(1600 + esp_random() % 300, 15);
        s_laser_snd = 0.25f;
    }
}

/* ---------- шаг игры ---------- */

static void stars_move(float dt, float speed)
{
    for (int i = 0; i < STARS; i++) {
        s_star_y[i] += speed * s_star_v[i] * dt;
        if (s_star_y[i] > PIP_SCREEN_SIZE + 6) {
            s_star_y[i] -= PIP_SCREEN_SIZE + 12;
            s_star_x[i] = frand(20, PIP_SCREEN_SIZE - 20);
        }
        gu_place(s_star[i], s_star_x[i], s_star_y[i], 3);
    }
}

static int count_kind(int kind)
{
    int c = 0;
    for (int i = 0; i < N_EN; i++) c += s_en[i].on && s_en[i].kind == kind;
    return c;
}

/* Какого врага выпустить в этом секторе */
static int pick_enemy(void)
{
    static const uint8_t W[N_ZONES][E_KINDS] = {
        /* ZIG DIVER DRONE SNIPER KAMI TANK */
        { 55, 45, 0, 0, 0, 0 },
        { 30, 25, 45, 0, 0, 0 },
        { 0, 30, 35, 35, 0, 0 },
        { 25, 0, 0, 35, 40, 0 },
        { 0, 0, 20, 25, 20, 35 },
    };
    int w[E_KINDS], sum = 0;
    for (int k = 0; k < E_KINDS; k++) {
        w[k] = W[zone()][k];
        if (loop_n() > 0) w[k] += k == E_TANK ? 15 : 8;   /* на следующих кругах — все вперемешку */
        if ((k == E_SNIPER || k == E_TANK) && count_kind(k) >= 2) w[k] = 0;
        sum += w[k];
    }
    int r = (int)(esp_random() % (uint32_t)LV_MAX(1, sum));
    for (int k = 0; k < E_KINDS; k++) {
        if (r < w[k]) return k;
        r -= w[k];
    }
    return E_ZIG;
}

static void spawn_enemy(void)
{
    int k = pick_enemy();
    if (k == E_DRONE) {
        drone_wave(GU_C + frand(-40, 40));
        s_en_t *= 1.5f;
        return;
    }
    float x;
    if (k == E_SNIPER) {
        float hc = half_chord(110, 70);
        x = GU_C + frand(-hc, hc);
    } else {
        x = GU_C + frand(-130, 130);
    }
    en_spawn(k, x, -30);
}

static void spawn_obstacle(void)
{
    int z = zone();
    /* на следующих кругах в любом секторе бывают «чужие» препятствия */
    if (loop_n() > 0 && frand(0, 1) < 0.25f) z = (int)(esp_random() % N_ZONES);
    float x = GU_C + frand(-140, 140);
    switch (z) {
    case 0:
        ob_spawn(frand(0, 1) < 0.35f + 0.03f * s_level ? O_BIG : O_SMALL, x, -35, frand(-35, 35));
        break;
    case 1:
        if (frand(0, 1) < 0.6f) ob_spawn(O_MINE, x, -30, frand(-20, 20));
        else ob_spawn(O_SMALL, x, -30, frand(-35, 35));
        break;
    case 2: {
        int n = 2 + (int)(esp_random() % 3);
        for (int i = 0; i < n; i++) ob_spawn(O_ICE, GU_C + frand(-150, 150), -30 - i * 50, frand(-50, 50));
        break;
    }
    case 3:
        ob_spawn(O_SMALL, x, -30, frand(-35, 35));
        break;
    default:
        ob_spawn(frand(0, 1) < 0.5f ? O_MINE : O_BIG, x, -35, frand(-25, 25));
        break;
    }
}

static void spawn_step(float dt)
{
    if (s_bs.on) {
        /* во время боя с боссом — редкие мелкие препятствия своего сектора */
        s_ob_t -= dt;
        if (s_ob_t <= 0) {
            if (zone() == 0) ob_spawn(O_SMALL, GU_C + frand(-150, 150), -30, frand(-30, 30));
            else if (zone() == 2) ob_spawn(O_ICE, GU_C + frand(-150, 150), -30, frand(-40, 40));
            s_ob_t = 3.0f;
        }
        return;
    }
    s_lvl_t += dt;
    if (s_lvl_t >= LEVEL_TIME) {
        /* ждём, пока экран очистится от врагов, потом — новый уровень или босс */
        if (!pool_count(s_en, N_EN) && !s_gate[0].on && !s_gate[1].on) {
            if (s_level % 3 == 0) boss_start();
            else level_up();
        }
        return;
    }
    static const float OB_EVERY[N_ZONES] = { 1.4f, 1.7f, 1.5f, 2.4f, 1.8f };
    s_ob_t -= dt;
    if (s_ob_t <= 0) {
        spawn_obstacle();
        s_ob_t = fmaxf(0.45f, OB_EVERY[zone()] * pace()) * frand(0.7f, 1.3f);
    }
    s_en_t -= dt;
    if (s_en_t <= 0) {
        s_en_t = fmaxf(0.9f, 4.0f * pace()) * frand(0.7f, 1.3f);
        spawn_enemy();
    }
    /* особые препятствия: ворота и чёрные дыры */
    s_sp_t -= dt;
    if (s_sp_t <= 0) {
        if (zone() == 3 || (loop_n() > 0 && zone() == 1)) {
            gate_spawn();
            s_sp_t = fmaxf(3.5f, 7.0f * pace()) * frand(0.8f, 1.2f);
        } else if (zone() == 4 || (loop_n() > 0 && zone() == 2)) {
            hole_spawn();
            s_sp_t = fmaxf(6.0f, 11.0f * pace());
        } else {
            s_sp_t = 5;
        }
    }
}

static void en_step(float dt)
{
    float fk = pace();
    for (int i = 0; i < N_EN; i++) {
        ent_t *f = &s_en[i];
        if (!f->on) continue;
        f->t += dt;
        f->c -= dt;
        bool gone = false;
        switch (f->kind) {
        case E_ZIG:
            f->y += f->vy * dt;
            f->x = f->a + sinf(f->t * f->b) * 60;
            break;
        case E_DIVER:      /* плавно смещается к игроку */
            f->y += f->vy * dt;
            f->x += clampf(s_px - f->x, -70, 70) * dt;
            break;
        case E_DRONE: {
            f->y += f->vy * dt;
            float amp = fminf(110, fmaxf(0, half_chord(f->y, 40) - 10));
            f->x = f->a + sinf(f->t * 1.7f + f->b) * amp;
            break;
        }
        case E_SNIPER:
            if (f->st == 0) {
                f->y += f->vy * dt;
                if (f->y >= f->a) f->st = 1;
            } else if (f->st == 1) {
                /* перед выстрелом глаз мигает белым — пора уходить с линии */
                bool warn = f->c < 0.6f && ((int)(f->c * 12) & 1);
                lv_obj_set_style_bg_color(s_en_eye[i], lv_color_hex(warn ? 0xFFFFFF : 0x0A3A12), 0);
                if (f->c <= 0) {
                    aimed_fire(f->x, f->y + 22, bullet_speed(330), 0);
                    pip_sound_tone(1800, 30);
                    f->c = 1.8f * fk;
                    if (++f->d >= 3) f->st = 2;
                }
            } else {
                f->y -= 110 * dt;          /* отстрелялся — улетает назад */
                gone = f->y < -40;
            }
            break;
        case E_KAMI:
            if (f->st == 0) {
                f->y += f->vy * dt;
                if (f->y >= f->a) {
                    f->st = 1;
                    f->c = 0.7f;
                }
            } else if (f->st == 1) {
                lv_obj_set_style_opa(f->o, ((int)(f->c * 14) & 1) ? LV_OPA_50 : LV_OPA_COVER, 0);
                f->x += frand(-2, 2);
                if (f->c <= 0) {
                    float dx = s_px - f->x, dy = s_py - f->y, l = fmaxf(1, hypotf(dx, dy));
                    float sp = 380 * fminf(1.5f, diff_speed());
                    f->vx = dx / l * sp;
                    f->vy = dy / l * sp;
                    f->st = 2;
                    lv_obj_set_style_opa(f->o, LV_OPA_COVER, 0);
                    pip_sound_tone(700, 40);
                }
            } else {
                f->x += f->vx * dt;
                f->y += f->vy * dt;
                gone = off_screen(f->x, f->y, 30);
            }
            break;
        case E_TANK:
            f->y += f->vy * dt;
            f->x += sinf(f->t * 0.8f) * 20 * dt;
            if (f->c <= 0 && f->y > 30 && f->y < s_py - 90) {
                fan_fire(f->x, f->y + 26, 3, 0.3f, bullet_speed(170));
                f->c = 2.2f * fk;
            }
            break;
        }
        /* обычная стрельба по игроку */
        if ((f->kind == E_ZIG || f->kind == E_DIVER || f->kind == E_DRONE) && f->c <= 0) {
            if (f->y > 30 && f->y < s_py - 80) aimed_fire(f->x, f->y + 18, bullet_speed(200), 0);
            f->c = (f->kind == E_DRONE ? 3.5f : fmaxf(0.9f, 2.4f - 0.1f * s_level)) * frand(0.8f, 1.2f);
        }
        if (gone || f->y > PIP_SCREEN_SIZE + 30) {
            ent_off(f);
            continue;
        }
        ent_place(f);
        int t = ship_touch(f->x, f->y, E_R[f->kind]);
        if (t) {
            en_kill(f);
            if (t == 1) player_hit();
        }
    }
}

static void ob_step(float dt)
{
    for (int i = 0; i < N_OB; i++) {
        ent_t *a = &s_ob[i];
        if (!a->on) continue;
        a->t += dt;
        if (s_hole.on) {      /* чёрная дыра притягивает камни */
            float dx = s_hole.x - a->x, dy = s_hole.y - a->y, d = fmaxf(30, hypotf(dx, dy));
            if (d < 170) {
                a->vx += dx / d * 90 * dt;
                a->vy += dy / d * 40 * dt;
            }
        }
        a->x += a->vx * dt;
        a->y += a->vy * dt;
        if (a->y > 40 && off_screen(a->x, a->y, a->d)) {
            ent_off(a);
            continue;
        }
        if (a->kind == O_MINE)      /* мина мигает огоньком */
            lv_obj_set_style_bg_color(lv_obj_get_child(a->o, 6),
                                      lv_color_hex(((int)(a->t * 4) & 1) ? 0xFF453A : 0x5A0F1A), 0);
        ent_place(a);
        int t = ship_touch(a->x, a->y, a->kind == O_ICE ? 9 : a->d / 2.0f);
        if (t) {
            ob_kill(a);
            if (t == 1) player_hit();
        }
    }
}

static void gate_step(float dt)
{
    for (int g = 0; g < N_GATE; g++) {
        gate_t *G = &s_gate[g];
        if (!G->on) continue;
        G->t += dt;
        G->y += 60 * diff_speed() * dt;
        if (G->y > PIP_SCREEN_SIZE + 30) {
            gate_off(G);
            continue;
        }
        float xa = gate_x(G, 0), xb = gate_x(G, 1);
        gu_place(G->pa, xa, G->y, 28);
        gu_place(G->pb, xb, G->y, 28);
        int bw = (int)(xb - xa) - 20;
        lv_obj_set_size(G->beam, bw, 6);
        lv_obj_set_pos(G->beam, (int)xa + 10, (int)G->y - 3);
        lv_obj_set_size(G->glow, bw, 18);
        lv_obj_set_pos(G->glow, (int)xa + 10, (int)G->y - 9);
        lv_obj_set_style_bg_opa(G->glow, (lv_opa_t)(50 + 40 * sinf(G->t * 12)), 0);
        if (s_state != ST_PLAY) continue;
        bool on_beam = s_px > xa && s_px < xb && fabsf(s_py - G->y) < 6 + SHIP_R;
        bool on_pylon = hypotf(s_px - xa, s_py - G->y) < 14 + SHIP_R || hypotf(s_px - xb, s_py - G->y) < 14 + SHIP_R;
        if ((on_beam || on_pylon) && s_shield <= 0) player_hit();
    }
}

static void hole_step(float dt)
{
    if (!s_hole.on) return;
    s_hole.t += dt;
    s_hole.y += 32 * diff_speed() * dt;
    if (s_hole.y > PIP_SCREEN_SIZE + 70) {
        hole_off();
        return;
    }
    gu_place(s_hole.o, s_hole.x, s_hole.y, 44);
    int rd = 110 + (int)(10 * sinf(s_hole.t * 5));
    lv_obj_set_size(s_hole.ring, rd, rd);
    gu_place(s_hole.ring, s_hole.x, s_hole.y, rd);
    if (s_state != ST_PLAY) return;
    /* притяжение: двигаем и корабль, и «якорь» пальца — иначе палец бы его не чувствовал */
    float dx = s_hole.x - s_px, dy = s_hole.y - s_py, d = fmaxf(30, hypotf(dx, dy));
    float f = fminf(190, 15000 / d) * dt;
    s_px += dx / d * f;
    s_py += dy / d * f;
    s_drag_sx += dx / d * f;
    s_drag_sy += dy / d * f;
    ship_clamp();
    if (d < 20 + SHIP_R && s_shield <= 0) player_hit();
}

/* ---------- боссы ---------- */

static float boss_hc(float y, float half_w) { return clampf(half_chord(y, 30) - half_w, 0, 120); }

/* луч Стража: в объекты lv_line и проверка попадания */
static void beam_draw(lv_obj_t *l, lv_point_precise_t *pts, float ox, float oy, float a)
{
    float xs[2] = { ox, ox + sinf(a) * 480 }, ys[2] = { oy, oy + cosf(a) * 480 };
    line_set(l, pts, xs, ys, 2);
    show(l, true);
}

static bool beam_hits(float ox, float oy, float a)
{
    float vx = s_px - ox, vy = s_py - oy;
    float along = vx * sinf(a) + vy * cosf(a);
    float perp = fabsf(vx * cosf(a) - vy * sinf(a));
    return along > 0 && perp < 7 + SHIP_R * 0.8f;
}

static void approach_angle(float *a, float target, float speed)
{
    float d = gu_wrap(target - *a);
    *a += clampf(d, -speed, speed);
}

static void boss_step(float dt)
{
    if (!s_bs.on) return;
    s_bs.t += dt;
    float fk = pace() * (s_bs.rage ? 0.6f : 1.0f);
    bpart_t *p = &s_bs.p[0];
    float target_y = s_bs.type == B_HIVE ? 135 : 120;

    /* выход на позицию */
    if (!s_bs.ready) {
        for (int i = 0; i < 2; i++) {
            if (!s_bs.p[i].on) continue;
            s_bs.p[i].y += 70 * dt;
            if (s_bs.type == B_TWINS) s_bs.p[i].x = GU_C + (i ? 1 : -1) * fminf(110, boss_hc(target_y, 50));
        }
        if (p->y >= target_y) s_bs.ready = true;
    } else {
        s_bs.fire_t -= dt;
        s_bs.aim_t -= dt;
        s_bs.spec_t -= dt;
        switch (s_bs.type) {
        case B_CRUISER:
            p->x = GU_C + sinf(s_bs.t * 0.8f) * boss_hc(p->y, 82);
            if (s_bs.fire_t <= 0) {
                fan_fire(p->x, p->y + 30, 5, 0.28f, bullet_speed(170));
                s_bs.fire_t = 1.8f * fk;
            }
            if (s_bs.aim_t <= 0) {
                aimed_fire(p->x - 60, p->y + 20, bullet_speed(230), 0);
                aimed_fire(p->x + 60, p->y + 20, bullet_speed(230), 0);
                s_bs.aim_t = 1.3f * fk;
            }
            break;
        case B_HIVE:
            p->x = GU_C + sinf(s_bs.t * 0.5f) * fminf(80, boss_hc(p->y, 62));
            p->y = target_y + sinf(s_bs.t * 1.0f) * 12;
            /* две крутящиеся спирали пуль */
            if (s_bs.fire_t <= 0) {
                s_bs.ang += 0.45f;
                ring_fire(p->x, p->y, 2, bullet_speed(130), s_bs.ang);
                s_bs.fire_t = 0.17f / fmaxf(0.7f, fk);
            }
            if (s_bs.spec_t <= 0) {
                if (pool_count(s_en, N_EN) < 7) {
                    for (int k = -1; k <= 1; k++) {
                        ent_t *e = en_spawn(E_DRONE, p->x + k * 40, p->y + 40);
                        if (e) e->b = k * 1.2f;
                    }
                }
                s_bs.spec_t = 5.0f * fk;
            }
            {
                int cd = 30 + (int)(8 * sinf(s_bs.t * 6));
                lv_obj_set_size(s_hive_core, cd, cd);
                lv_obj_center(s_hive_core);
            }
            break;
        case B_TWINS: {
            s_bs.mt += dt * (s_bs.rage ? 1.5f : 1.0f);
            float s = sinf(s_bs.mt * 0.9f), c = cosf(s_bs.mt * 0.9f);
            /* летают навстречу друг другу, крест-накрест */
            for (int i = 0; i < 2; i++) {
                bpart_t *q = &s_bs.p[i];
                if (!q->on) continue;
                q->y = target_y + (i ? -s : s) * 25;
                q->x = GU_C + (i ? c : -c) * fminf(110, boss_hc(q->y, 50));
            }
            if (s_bs.aim_t <= 0) {
                /* стреляют по очереди тройкой в игрока */
                static int who;
                who ^= 1;
                bpart_t *q = &s_bs.p[s_bs.p[who].on ? who : !who];
                for (int k = -1; k <= 1; k++) aimed_fire(q->x, q->y + 24, bullet_speed(220), k * 0.16f);
                s_bs.aim_t = 1.1f * fk;
            }
            if (s_bs.fire_t <= 0) {
                for (int i = 0; i < 2; i++)
                    if (s_bs.p[i].on) fan_fire(s_bs.p[i].x, s_bs.p[i].y + 24, 3, 0.35f, bullet_speed(160));
                s_bs.fire_t = 2.4f * fk;
            }
            break;
        }
        case B_EYE: {
            p->x = GU_C + sinf(s_bs.t * 0.6f) * fminf(60, boss_hc(p->y, 60));
            float ox = p->x, oy = p->y + 40;
            float to_player = atan2f(s_px - ox, s_py - oy);
            /* зрачок смотрит на игрока */
            lv_obj_set_pos(s_eye_iris, 40 + (int)(sinf(to_player) * 18), 40 + (int)(cosf(to_player) * 18));
            if (s_bs.beam_st == 0) {
                if (s_bs.fire_t <= 0) {
                    ring_fire(ox, p->y, 12, bullet_speed(140), s_bs.t);
                    s_bs.fire_t = 2.8f * fk;
                }
                if (s_bs.aim_t <= 0) {
                    aimed_fire(ox, oy, bullet_speed(240), 0);
                    s_bs.aim_t = 1.5f * fk;
                }
                if (s_bs.spec_t <= 0) {
                    s_bs.beam_st = 1;
                    s_bs.beam_t = 1.1f;
                    s_bs.beam_a = to_player;
                    pip_sound_tone(900, 60);
                }
            } else if (s_bs.beam_st == 1) {
                /* прицел: тонкая линия догоняет игрока */
                approach_angle(&s_bs.beam_a, to_player, 1.6f * dt);
                beam_draw(s_beam_warn, s_warn_pts, ox, oy, s_bs.beam_a);
                s_bs.beam_t -= dt;
                if (s_bs.beam_t <= 0) {
                    s_bs.beam_st = 2;
                    s_bs.beam_t = 1.3f;
                    show(s_beam_warn, false);
                    pip_sound_tone(140, 250);
                }
            } else {
                /* луч: медленно ведёт за игроком — уходи быстро */
                approach_angle(&s_bs.beam_a, to_player, 0.35f * dt);
                beam_draw(s_beam, s_beam_pts, ox, oy, s_bs.beam_a);
                lv_obj_set_style_line_width(s_beam, 10 + (int)(esp_random() % 5), 0);
                if (s_state == ST_PLAY && s_shield <= 0 && beam_hits(ox, oy, s_bs.beam_a)) player_hit();
                s_bs.beam_t -= dt;
                if (s_bs.beam_t <= 0) {
                    s_bs.beam_st = 0;
                    show(s_beam, false);
                    s_bs.spec_t = 4.0f * fk;
                    s_bs.fire_t = 0.8f;
                }
            }
            break;
        }
        default: {     /* Флагман: при половине прочности — вторая фаза */
            bool phase2 = p->hp < s_bs.hp_max * 0.5f;
            if (phase2 && !s_bs.rage) {
                s_bs.rage = true;
                show_msg("Флагман в ярости!", 0xFF453A, 1400);
                pip_sound_tone(150, 250);
            }
            p->x = GU_C + sinf(s_bs.t * (phase2 ? 1.0f : 0.7f)) * fminf(90, boss_hc(p->y, 105));
            if (s_bs.fire_t <= 0) {
                fan_fire(p->x, p->y + 36, 7, 0.22f, bullet_speed(170));
                s_bs.fire_t = 2.0f * fk;
            }
            if (s_bs.aim_t <= 0) {
                aimed_fire(p->x - 80, p->y + 20, bullet_speed(240), 0);
                aimed_fire(p->x + 80, p->y + 20, bullet_speed(240), 0);
                s_bs.aim_t = 1.2f * fk;
            }
            if (phase2) {
                s_bs.ang += dt * 3.0f;
                if (fmodf(s_bs.t, 0.25f) < dt) enemy_fire(p->x, p->y, sinf(s_bs.ang) * bullet_speed(140), cosf(s_bs.ang) * bullet_speed(140));
                if (s_bs.spec_t <= 0) {
                    if (count_kind(E_KAMI) < 2) en_spawn(E_KAMI, p->x + frand(-90, 90), p->y);
                    s_bs.spec_t = 3.5f * fk;
                }
            }
            break;
        }
        }
    }
    for (int i = 0; i < 2; i++) {
        bpart_t *q = &s_bs.p[i];
        if (!q->on) continue;
        lv_obj_set_pos(q->o, (int)q->x - q->w / 2, (int)q->y - q->h / 2);
        /* таран о корпус босса */
        if (s_state == ST_PLAY && boss_part_test(i, s_px, s_py, SHIP_R - 4) && s_shield <= 0) player_hit();
    }
}

static void move_all(float dt)
{
    /* пули игрока */
    for (int i = 0; i < N_PB; i++) {
        ent_t *b = &s_pb[i];
        if (!b->on) continue;
        b->x += b->vx * dt;
        b->y += b->vy * dt;
        if (b->y < -20 || off_screen(b->x, b->y, 10) || projectile_hit(b->x, b->y, 3, 1, false)) {
            ent_off(b);
            continue;
        }
        ent_place(b);
    }
    /* ракеты: поворачивают к ближайшей цели */
    for (int i = 0; i < N_RK; i++) {
        ent_t *r = &s_rk[i];
        if (!r->on) continue;
        r->t += dt;
        int ti = r->t > 0.12f ? nearest_target(r->x, r->y, 1e9f, 0) : -1;
        float tx, ty, tr;
        if (ti >= 0 && target_get(ti, &tx, &ty, &tr)) {
            float dx = tx - r->x, dy = ty - r->y, l = fmaxf(1, hypotf(dx, dy));
            r->vx += (dx / l * 520 - r->vx) * fminf(1, 5.0f * dt);
            r->vy += (dy / l * 520 - r->vy) * fminf(1, 5.0f * dt);
        } else {
            r->vy -= 600 * dt;
        }
        r->x += r->vx * dt;
        r->y += r->vy * dt;
        if (r->t > 3 || r->y < -30 || off_screen(r->x, r->y, 20)) {
            ent_off(r);
            continue;
        }
        if (projectile_hit(r->x, r->y, 4, 3, true)) {
            boom(r->x, r->y, 40, 0xFF9F0A);
            ent_off(r);
            continue;
        }
        ent_place(r);
    }
    /* плазма: летит насквозь, каждую цель бьёт один раз */
    for (int i = 0; i < N_PZ; i++) {
        ent_t *p = &s_pz[i];
        if (!p->on) continue;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        if (p->y < -30 || off_screen(p->x, p->y, 20)) {
            ent_off(p);
            continue;
        }
        for (int k = 0; k < NT; k++) {
            if ((p->mask >> k) & 1 || !target_test(k, p->x, p->y, p->d / 2.0f)) continue;
            p->mask |= 1u << k;
            target_damage(k, 3.0f, true);
            boom(p->x, p->y, 30, 0xBF5AF2);
        }
        ent_place(p);
    }
    ob_step(dt);
    en_step(dt);
    gate_step(dt);
    hole_step(dt);
    boss_step(dt);
    /* вражеские пули */
    for (int i = 0; i < N_EB; i++) {
        ent_t *b = &s_eb[i];
        if (!b->on) continue;
        b->x += b->vx * dt;
        b->y += b->vy * dt;
        if (off_screen(b->x, b->y, 10)) {
            ent_off(b);
            continue;
        }
        ent_place(b);
        int t = ship_touch(b->x, b->y, 6);
        if (t) {
            ent_off(b);
            if (t == 1) player_hit();
        }
    }
    /* капсулы */
    for (int i = 0; i < N_PU; i++) {
        ent_t *p = &s_pu[i];
        if (!p->on) continue;
        p->t += dt;
        p->y += p->vy * dt;
        p->x += sinf(p->t * 3) * 30 * dt;
        if (off_screen(p->x, p->y, 20)) {
            ent_off(p);
            continue;
        }
        ent_place(p);
        if (s_state == ST_PLAY && hypotf(p->x - s_px, p->y - s_py) < 38) {
            ent_off(p);
            take_powerup(p->kind);
        }
    }
    /* молния гаснет быстро */
    if (s_zap_vis > 0) {
        s_zap_vis -= dt;
        if (s_zap_vis <= 0)
            for (int k = 0; k < N_ZAP; k++) show(s_zap[k], false);
    }
}

static void clear_all(void)
{
    ent_t *pools[] = { s_pb, s_rk, s_pz, s_ob, s_en, s_eb, s_pu, s_fx };
    int ns[] = { N_PB, N_RK, N_PZ, N_OB, N_EN, N_EB, N_PU, N_FX };
    for (int p = 0; p < 8; p++)
        for (int i = 0; i < ns[p]; i++) ent_off(&pools[p][i]);
    for (int g = 0; g < N_GATE; g++) gate_off(&s_gate[g]);
    hole_off();
    s_bs.on = false;
    for (int i = 0; i <= B_KINDS; i++) show(s_bobj[i], false);
    show(s_boss_bar, false);
    show(s_level_lbl, true);
    beam_hide();
    for (int k = 0; k < N_ZAP; k++) show(s_zap[k], false);
    show(s_laser, false);
    show(s_laser_glow, false);
}

static void game_over(void)
{
    s_state = ST_OVER;
    s_over_at = lv_tick_get();
    pip_pet_do(PIP_PET_GAME, NULL);
    show(s_msg, false);
    show(s_warc, false);
    show(s_wlbl, false);
    clear_all();                      /* табличка — на чистом звёздном небе */
    char buf[128];
    if (s_score_v > s_best) {
        s_best = s_score_v;
        pip_store_set("patrol_best", s_best);
        pip_sound_tone(660, 80);
        pip_sound_tone(880, 80);
        pip_sound_tone(1320, 160);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%d\nУровень %d\nКоснись — ещё раз", s_score_v, s_level);
    } else {
        snprintf(buf, sizeof(buf), "Корабль сбит\nСчёт %d, рекорд %d\nУровень %d\nКоснись — ещё раз",
                 s_score_v, s_best, s_level);
    }
    gu_banner_show(s_banner, buf);
}

static void tilt_read(float *x, float *y)
{
    float a[3], w[3];
    *x = *y = 0;
    if (!pip_imu_read(a, w)) return;
    /* ось X датчика — к верху экрана, Y — к левому краю */
    *x = a[1];
    *y = a[0];
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    float dt = fminf(0.05f, (now - s_last_ms) / 1000.0f);
    s_last_ms = now;

    if (!lv_obj_has_flag(s_msg, LV_OBJ_FLAG_HIDDEN) && (int32_t)(now - s_msg_until) > 0)
        show(s_msg, false);

    if (s_state == ST_READY) {
        stars_move(dt, 60);
        s_bob += dt * 2.5f;
        s_py = 360 + sinf(s_bob) * 6;
        ship_draw();
        return;
    }
    if (s_state == ST_OVER) {
        stars_move(dt, 40);
        fx_step(dt);
        return;
    }

    float speed = 140 * diff_speed();
    stars_move(dt, speed);
    fx_step(dt);

    if (s_state == ST_DEAD) {
        /* обломки разлетаются, враги летят дальше — потом табличка */
        s_dead_t += dt;
        ship_draw();
        move_all(dt);
        if (s_dead_t > 1.4f) game_over();
        return;
    }

    if (s_tilt) {
        float x, y;
        tilt_read(&x, &y);
        x -= s_tilt0[0];
        y -= s_tilt0[1];
        if (fabsf(x) < 0.04f) x = 0;
        if (fabsf(y) < 0.04f) y = 0;
        s_px += clampf(x * 2.5f, -1, 1) * 330 * dt;
        s_py += clampf(y * 2.5f, -1, 1) * 330 * dt;
        ship_clamp();
    }

    if (s_invuln > 0) s_invuln -= dt;
    if (s_shield > 0) s_shield -= dt;

    spawn_step(dt);
    player_fire(dt);
    laser_step(dt);
    move_all(dt);
    ship_draw();
}

/* ---------- старт и управление ---------- */

static void ready_text(void)
{
    char buf[160];
    snprintf(buf, sizeof(buf), "Звёздный патруль\nРекорд: %d\nКоснись — старт", s_best);
    gu_banner_show(s_banner, buf);
    lv_obj_align(s_banner, LV_ALIGN_CENTER, 0, -50);
    lv_label_set_text(s_hint, !pip_imu_ok() ? "Веди пальцем — корабль стреляет сам"
                              : s_tilt ? "Управление: наклон\nДержи палец — сменить"
                                       : "Управление: пальцем\nДержи палец — сменить");
    show(s_hint, true);
}

static void start_game(void)
{
    clear_all();
    gu_banner_hide(s_banner);
    show(s_hint, false);
    s_px = GU_C;
    s_py = 360;
    s_weapon = W_BLASTER;
    s_wlvl = 1;
    s_shield = s_invuln = 0;
    s_fire_t = s_rocket_t = 0;
    s_lives_v = LIVES_START;
    s_level = 1;
    s_score_v = 0;
    s_lvl_t = 0;
    s_ob_t = 0.8f;
    s_en_t = 4.0f;
    s_sp_t = 4.0f;
    s_dragging = false;
    if (s_tilt) tilt_read(&s_tilt0[0], &s_tilt0[1]);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(ZONE[0].bg), 0);
    show(s_warc, true);
    show(s_wlbl, true);
    hud_update();
    char buf[48];
    snprintf(buf, sizeof(buf), "Уровень 1\n%s", ZONE[0].name);
    show_msg(buf, 0xFFFFFF, 1800);
    s_state = ST_PLAY;
    s_last_ms = lv_tick_get();
    pip_sound_tone(523, 60);
    pip_sound_tone(784, 100);
}

static void touch_cb(lv_event_t *e)
{
    float dx, dy;
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state == ST_PLAY && gu_touch_point(&dx, &dy)) {
            /* корабль повторяет движение пальца — палец не закрывает корабль */
            s_drag_fx = dx;
            s_drag_fy = dy;
            s_drag_sx = s_px;
            s_drag_sy = s_py;
            s_dragging = true;
        }
        break;
    case LV_EVENT_PRESSING:
        if (s_state == ST_PLAY && !s_tilt && s_dragging && gu_touch_point(&dx, &dy)) {
            s_px = s_drag_sx + (dx - s_drag_fx) * 1.3f;
            s_py = s_drag_sy + (dy - s_drag_fy) * 1.3f;
            ship_clamp();
            /* упёрлись в край — переносим «якорь», чтобы корабль сразу шёл назад */
            s_drag_sx = s_px - (dx - s_drag_fx) * 1.3f;
            s_drag_sy = s_py - (dy - s_drag_fy) * 1.3f;
        }
        break;
    case LV_EVENT_RELEASED:
        s_dragging = false;
        break;
    case LV_EVENT_LONG_PRESSED:
        if (s_state == ST_READY && pip_imu_ok()) {
            s_tilt = !s_tilt;
            pip_store_set("patrol_tilt", s_tilt);
            pip_sound_tone(990, 50);
            ready_text();
        }
        break;
    case LV_EVENT_SHORT_CLICKED:
        if (s_state == ST_READY) {
            start_game();
        } else if (s_state == ST_OVER && lv_tick_elaps(s_over_at) > 800) {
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

/* ---------- построение экрана: корабли ---------- */

static lv_obj_t *make_ship(lv_obj_t *parent)
{
    /* свой кораблик: бирюзовые крылья, белый корпус, оранжевое пламя */
    lv_obj_t *s = box(parent, 44, 52);
    s_flame = rect(s, 8, 12, 4, 0xFF9F0A);
    lv_obj_align(s_flame, LV_ALIGN_TOP_MID, 0, 44);
    lv_obj_set_style_bg_grad_color(s_flame, lv_color_hex(0xFFE066), 0);
    lv_obj_set_style_bg_grad_dir(s_flame, LV_GRAD_DIR_VER, 0);
    lv_obj_t *wing = rect(s, 44, 12, 5, 0x1FA89A);
    lv_obj_align(wing, LV_ALIGN_TOP_MID, 0, 24);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *tip = rect(s, 5, 14, 2, 0x40E0D0);
        lv_obj_align(tip, LV_ALIGN_TOP_LEFT, i ? 39 : 0, 16);
    }
    lv_obj_t *tail = rect(s, 22, 7, 3, 0x1FA89A);
    lv_obj_align(tail, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *body = rect(s, 12, 46, 6, 0xE8F4F8);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *cab = rect(s, 6, 10, 3, 0x0A84FF);
    lv_obj_align(cab, LV_ALIGN_TOP_MID, 0, 9);
    return s;
}

/* Враг: контейнер 52×52 с пятью «обликами», виден один */
static void make_enemy(lv_obj_t *parent, int idx)
{
    lv_obj_t *s = box(parent, 52, 52);
    s_en[idx].o = s;
    s_en[idx].w = s_en[idx].h = 52;
    lv_obj_t *k;

    /* 0: истребитель — красный, носом вниз, с «клыками» */
    k = s_en_skin[idx][0] = box(s, 52, 52);
    lv_obj_t *wing = rect(k, 44, 12, 4, 0x8E1B1B);
    lv_obj_align(wing, LV_ALIGN_TOP_MID, 0, 14);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *fang = rect(k, 6, 16, 3, 0xFF453A);
        lv_obj_align(fang, LV_ALIGN_TOP_LEFT, i ? 36 : 10, 20);
    }
    lv_obj_t *body = rect(k, 14, 40, 7, 0xFF453A);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_t *eye = rect(k, 8, 8, 4, 0xFFD60A);
    lv_obj_align(eye, LV_ALIGN_TOP_MID, 0, 30);

    /* 1: дрон — фиолетовый жук с прозрачными крылышками */
    k = s_en_skin[idx][1] = box(s, 52, 52);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *w = rect(k, 16, 22, 8, 0xE0B0FF);
        lv_obj_set_style_bg_opa(w, LV_OPA_50, 0);
        lv_obj_align(w, LV_ALIGN_CENTER, i ? 13 : -13, -6);
    }
    lv_obj_t *db = gu_dot(k, 24, 0xBF5AF2);
    border(db, 2, 0xE0B0FF);
    lv_obj_center(db);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *de = gu_dot(k, 6, 0xFFFFFF);
        lv_obj_align(de, LV_ALIGN_CENTER, i ? 5 : -5, 4);
    }

    /* 2: снайпер — зелёный, с длинным стволом и глазом-прицелом */
    k = s_en_skin[idx][2] = box(s, 52, 52);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *pod = rect(k, 10, 26, 4, 0x1E6B34);
        lv_obj_align(pod, LV_ALIGN_TOP_LEFT, i ? 36 : 6, 6);
    }
    lv_obj_t *sw = rect(k, 40, 8, 3, 0x1E6B34);
    lv_obj_align(sw, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_t *sb = rect(k, 18, 32, 8, 0x30D158);
    lv_obj_align(sb, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_t *barrel = rect(k, 4, 18, 2, 0xB4FFB4);
    lv_obj_align(barrel, LV_ALIGN_TOP_MID, 0, 33);
    s_en_eye[idx] = gu_dot(k, 10, 0x0A3A12);
    border(s_en_eye[idx], 2, 0xB4FFB4);
    lv_obj_align(s_en_eye[idx], LV_ALIGN_TOP_MID, 0, 14);

    /* 3: камикадзе — оранжевая стрелка остриём вниз */
    k = s_en_skin[idx][3] = box(s, 52, 52);
    lv_obj_t *kt = rect(k, 40, 10, 4, 0xC2410C);
    lv_obj_align(kt, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_t *k1 = rect(k, 26, 14, 5, 0xFF9F0A);
    lv_obj_align(k1, LV_ALIGN_TOP_MID, 0, 16);
    lv_obj_t *k2 = rect(k, 14, 12, 5, 0xFFB340);
    lv_obj_align(k2, LV_ALIGN_TOP_MID, 0, 28);
    lv_obj_t *k3 = rect(k, 6, 10, 3, 0xFFE066);
    lv_obj_align(k3, LV_ALIGN_TOP_MID, 0, 38);

    /* 4: танк — тяжёлый синий корпус и щит спереди (снизу) */
    k = s_en_skin[idx][4] = box(s, 52, 52);
    lv_obj_t *th = rect(k, 46, 30, 9, 0x1E3A8A);
    border(th, 3, 0x64D2FF);
    lv_obj_align(th, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_t *tt = gu_dot(k, 18, 0x0A84FF);
    lv_obj_align(tt, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_t *sh = rect(k, 50, 6, 3, 0x9AE6FF);
    lv_obj_align(sh, LV_ALIGN_TOP_MID, 0, 42);

    for (int i = 0; i < EN_SKINS; i++) show(s_en_skin[idx][i], false);
}

static lv_obj_t *make_cruiser(lv_obj_t *parent)
{
    lv_obj_t *s = box(parent, 170, 68);
    lv_obj_t *wing = rect(s, 170, 26, 12, 0x5A1414);
    lv_obj_align(wing, LV_ALIGN_TOP_MID, 0, 14);
    border(wing, 3, 0xFF453A);
    lv_obj_t *hull = rect(s, 70, 60, 22, 0x8E1B1B);
    lv_obj_align(hull, LV_ALIGN_TOP_MID, 0, 0);
    border(hull, 3, 0xFF6B3D);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *gun = rect(s, 10, 22, 4, 0xFF9F0A);
        lv_obj_align(gun, LV_ALIGN_TOP_LEFT, i ? 140 : 20, 38);
    }
    lv_obj_t *core = gu_dot(s, 22, 0xFFD60A);
    lv_obj_align(core, LV_ALIGN_TOP_MID, 0, 24);
    border(core, 4, 0xFF453A);
    return s;
}

static lv_obj_t *make_hive(lv_obj_t *parent)
{
    lv_obj_t *s = gu_dot(parent, 130, 0x2E0F40);
    border(s, 5, 0xBF5AF2);
    for (int i = 0; i < 6; i++) {
        float a = i * (float)M_PI / 3;
        lv_obj_t *cell = gu_dot(s, 22, 0x5B2A86);
        border(cell, 2, 0xE0B0FF);
        lv_obj_set_pos(cell, 65 - 11 + (int)(cosf(a) * 38), 65 - 11 + (int)(sinf(a) * 38));
    }
    lv_obj_t *ring = gu_dot(s, 50, 0x3A1450);
    border(ring, 3, 0xE0B0FF);
    lv_obj_center(ring);
    s_hive_core = gu_dot(s, 30, 0xFF375F);
    lv_obj_center(s_hive_core);
    return s;
}

static lv_obj_t *make_twin(lv_obj_t *parent, uint32_t color, uint32_t dark)
{
    lv_obj_t *s = box(parent, 100, 56);
    lv_obj_t *wing = rect(s, 100, 18, 9, dark);
    border(wing, 2, color);
    lv_obj_align(wing, LV_ALIGN_TOP_MID, 0, 12);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *fin = rect(s, 8, 24, 3, color);
        lv_obj_align(fin, LV_ALIGN_TOP_LEFT, i ? 86 : 6, 20);
    }
    lv_obj_t *body = rect(s, 32, 56, 14, color);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *eye = gu_dot(s, 14, 0xFFFFFF);
    border(eye, 3, dark);
    lv_obj_align(eye, LV_ALIGN_TOP_MID, 0, 30);
    return s;
}

static lv_obj_t *make_eye(lv_obj_t *parent)
{
    lv_obj_t *s = gu_dot(parent, 124, 0x2A0A0A);
    border(s, 6, 0xFF453A);
    lv_obj_t *white = gu_dot(s, 92, 0xF2E6E6);
    lv_obj_center(white);
    s_eye_iris = gu_dot(s, 44, 0xFF9F0A);
    border(s_eye_iris, 4, 0xC2410C);
    lv_obj_set_pos(s_eye_iris, 40, 40);
    lv_obj_t *pupil = gu_dot(s_eye_iris, 16, 0x000000);
    lv_obj_center(pupil);
    return s;
}

static lv_obj_t *make_flagship(lv_obj_t *parent)
{
    lv_obj_t *s = box(parent, 220, 92);
    lv_obj_t *wing = rect(s, 220, 30, 12, 0x2C2C3A);
    border(wing, 3, 0xFF453A);
    lv_obj_align(wing, LV_ALIGN_TOP_MID, 0, 24);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *gun = rect(s, 10, 24, 4, 0xFF9F0A);
        lv_obj_align(gun, LV_ALIGN_TOP_LEFT, i < 2 ? 12 + i * 28 : 170 + (i - 2) * 28, 48);
    }
    lv_obj_t *hull = rect(s, 100, 84, 24, 0x3A3A4A);
    border(hull, 3, 0xC8C8E0);
    lv_obj_align(hull, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *bridge = rect(s, 40, 14, 6, 0x64D2FF);
    lv_obj_align(bridge, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_t *core = gu_dot(s, 28, 0xFFD60A);
    border(core, 4, 0xFF453A);
    lv_obj_align(core, LV_ALIGN_TOP_MID, 0, 40);
    return s;
}

static void patrol_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    s_scr = scr;
    lv_obj_set_style_bg_color(scr, lv_color_hex(ZONE[0].bg), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    for (int i = 0; i < STARS; i++) {
        s_star[i] = gu_dot(scr, 3, i % 3 ? 0x34344E : 0x9090B8);
        s_star_x[i] = frand(20, PIP_SCREEN_SIZE - 20);
        s_star_y[i] = frand(0, PIP_SCREEN_SIZE);
        s_star_v[i] = i % 3 ? 0.35f : 0.8f;      /* дальние звёзды медленнее */
    }

    /* чёрная дыра — под всем остальным */
    s_hole.ring = gu_dot(scr, 110, 0xBF5AF2);
    lv_obj_set_style_bg_opa(s_hole.ring, LV_OPA_10, 0);
    border(s_hole.ring, 3, 0x7D3CB5);
    s_hole.o = gu_dot(scr, 44, 0x000000);
    border(s_hole.o, 4, 0xBF5AF2);
    hole_off();

    s_laser_glow = rect(scr, 22, 10, 11, 0x64D2FF);
    lv_obj_set_style_bg_opa(s_laser_glow, LV_OPA_30, 0);
    s_laser = rect(scr, 6, 10, 3, 0xE6FAFF);
    show(s_laser, false);
    show(s_laser_glow, false);

    for (int g = 0; g < N_GATE; g++) {
        gate_t *G = &s_gate[g];
        G->glow = rect(scr, 100, 18, 9, 0xFF453A);
        G->beam = rect(scr, 100, 6, 3, 0xFFB3A8);
        G->pa = rect(scr, 28, 28, 7, 0x8E1B1B);
        G->pb = rect(scr, 28, 28, 7, 0x8E1B1B);
        border(G->pa, 4, 0xFF9F0A);
        border(G->pb, 4, 0xFF9F0A);
        gate_off(G);
    }

    for (int i = 0; i < N_PU; i++) {
        s_pu[i].o = gu_dot(scr, 34, 0xFFFFFF);
        border(s_pu[i].o, 3, 0xFFFFFF);
        lv_obj_t *l = pip_label(s_pu[i].o, &pip_font_20, 0x000000, "");
        lv_obj_center(l);
        s_pu[i].w = s_pu[i].h = 34;
        ent_off(&s_pu[i]);
    }
    for (int i = 0; i < N_OB; i++) {
        lv_obj_t *o = s_ob[i].o = gu_dot(scr, 40, 0x6E5A48);
        for (int k = 0; k < 2; k++) gu_dot(o, 8, 0x4A3C30);                 /* 0–1: кратеры */
        for (int k = 0; k < 4; k++) {                                       /* 2–5: заклёпки мины */
            lv_obj_t *b = gu_dot(o, 6, 0xFF9F0A);
            lv_obj_align(b, LV_ALIGN_CENTER, k == 0 ? -10 : k == 1 ? 10 : 0, k == 2 ? -10 : k == 3 ? 10 : 0);
        }
        lv_obj_t *core = gu_dot(o, 10, 0xFF453A);                          /* 6: огонёк мины */
        lv_obj_center(core);
        ent_off(&s_ob[i]);
    }
    for (int i = 0; i < N_EN; i++) {
        make_enemy(scr, i);
        ent_off(&s_en[i]);
    }
    s_bobj[B_CRUISER] = make_cruiser(scr);
    s_bobj[B_HIVE] = make_hive(scr);
    s_bobj[B_TWINS] = make_twin(scr, 0xFF9F0A, 0x7A3A00);
    s_bobj[B_TWINS + 1] = make_twin(scr, 0x64D2FF, 0x0A3A6A);
    /* второй близнец занимает слот B_EYE в массиве — сдвигаем Стража и Флагмана */
    s_bobj[B_EYE + 1] = make_eye(scr);
    s_bobj[B_FLAG + 1] = make_flagship(scr);
    for (int i = 0; i <= B_KINDS; i++) show(s_bobj[i], false);
    s_beam_warn = make_line(scr, 2, 0xFF6B6B, LV_OPA_70);
    s_beam = make_line(scr, 12, 0xFF453A, LV_OPA_COVER);
    for (int i = 0; i < N_EB; i++) {
        s_eb[i].o = gu_dot(scr, 10, 0xFF375F);
        s_eb[i].w = s_eb[i].h = 10;
        border(s_eb[i].o, 2, 0xFFB3C1);
        ent_off(&s_eb[i]);
    }
    for (int i = 0; i < N_PB; i++) {
        s_pb[i].o = rect(scr, 4, 14, 2, 0xFFE066);
        s_pb[i].w = 4;
        s_pb[i].h = 14;
        ent_off(&s_pb[i]);
    }
    for (int i = 0; i < N_RK; i++) {
        s_rk[i].o = gu_dot(scr, 10, 0xFF6B3D);
        s_rk[i].w = s_rk[i].h = 10;
        border(s_rk[i].o, 3, 0xFFD60A);
        ent_off(&s_rk[i]);
    }
    for (int i = 0; i < N_PZ; i++) {
        s_pz[i].o = gu_dot(scr, 18, 0xF0D0FF);
        s_pz[i].w = s_pz[i].h = 18;
        border(s_pz[i].o, 4, 0xBF5AF2);
        ent_off(&s_pz[i]);
    }
    for (int k = 0; k < N_ZAP; k++) s_zap[k] = make_line(scr, 3, 0xE8E8FF, LV_OPA_COVER);
    for (int i = 0; i < N_FX; i++) {
        s_fx[i].o = gu_dot(scr, 10, 0xFFB340);
        lv_obj_set_style_border_width(s_fx[i].o, 6, 0);
        ent_off(&s_fx[i]);
    }

    s_ship = make_ship(scr);
    s_shield_ring = gu_dot(scr, 74, 0x30D158);
    lv_obj_set_style_bg_opa(s_shield_ring, LV_OPA_10, 0);
    border(s_shield_ring, 3, 0x30D158);
    show(s_shield_ring, false);

    /* табло: счёт, уровень, жизни, оружие; дуга по краю — уровень оружия */
    s_warc = gu_arc(scr, EDGE_ARC_R, 6, 0xFFD60A, true);
    lv_arc_set_rotation(s_warc, 270);
    show(s_warc, false);
    s_score = pip_label(scr, &pip_font_28, 0xC8C8E0, "0");
    lv_obj_align(s_score, LV_ALIGN_TOP_MID, 0, 22);
    s_level_lbl = pip_label(scr, &pip_font_20, 0x6A6A88, "");
    lv_obj_align(s_level_lbl, LV_ALIGN_TOP_MID, 0, 56);
    s_lives = pip_label(scr, &pip_font_20, 0xFF375F, "");
    lv_obj_align(s_lives, LV_ALIGN_BOTTOM_MID, 0, -18);
    s_wlbl = pip_label(scr, &pip_font_20, 0xFFD60A, "");
    lv_obj_align(s_wlbl, LV_ALIGN_BOTTOM_MID, 0, -44);
    show(s_wlbl, false);
    s_boss_bar = rect(scr, 200, 6, 3, 0xFF453A);
    lv_obj_align(s_boss_bar, LV_ALIGN_TOP_LEFT, (PIP_SCREEN_SIZE - 200) / 2, 64);
    show(s_boss_bar, false);
    s_msg = pip_label(scr, &pip_font_28, 0xFFFFFF, "");
    lv_obj_set_style_text_align(s_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_msg, LV_ALIGN_CENTER, 0, -30);
    show(s_msg, false);

    s_banner = gu_banner(scr);
    s_hint = pip_label(scr, &pip_font_20, 0x9A9AB8, "");
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_hint, LV_ALIGN_CENTER, 0, 62);
    gu_touch_layer(scr, touch_cb);

    s_best = (int)pip_store_get("patrol_best", 0);
    s_tilt = pip_imu_ok() && pip_store_get("patrol_tilt", 0);
    s_state = ST_READY;
    s_bs.on = false;
    s_px = GU_C;
    s_py = 360;
    s_lives_v = LIVES_START;
    s_level = 1;
    s_score_v = 0;
    s_weapon = W_BLASTER;
    s_wlvl = 1;
    hud_update();
    ship_draw();
    ready_text();
    s_last_ms = lv_tick_get();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void patrol_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

const pip_app_t patrol_app = {
    .name = "Патруль",
    .icon = LV_SYMBOL_GPS,
    .color = 0x0A84FF,
    .create = patrol_create,
    .destroy = patrol_destroy,
};
