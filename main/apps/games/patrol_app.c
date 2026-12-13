/*
 * «Звёздный патруль»: кораблик внизу круглого экрана летит вверх сквозь
 * космос и стреляет сам. Навстречу летят астероиды (большие раскалываются
 * на маленькие) и вражеские истребители, которые отстреливаются.
 * Из сбитых врагов выпадают капсулы:
 *   В — веер (5 пуль разом),  Л — луч (сплошной лазер),
 *   Р — ракеты (сами находят цель),  Щ — щит,  ♥ — лишняя жизнь.
 * Каждые 25 секунд — новый уровень: врагов больше, они быстрее.
 * Каждый третий уровень заканчивается боем с крейсером.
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
#define N_PB         30       /* пули игрока */
#define N_RK         6        /* ракеты */
#define N_AST        10       /* астероиды */
#define N_FIG        6        /* истребители */
#define N_EB         18       /* вражеские пули */
#define N_PU         3        /* капсулы с оружием */
#define N_FX         10       /* вспышки взрывов */
#define SHIP_R       14.0f    /* радиус попадания по кораблю (меньше рисунка — так честнее) */
#define SHIP_MIN_Y   190.0f   /* выше корабль не поднимается */
#define FIELD_R      205.0f   /* корабль держится внутри этого круга */
#define FIG_R        20.0f
#define LEVEL_TIME   25.0f
#define WEAPON_TIME  12.0f
#define SHIELD_TIME  9.0f
#define LIVES_START  3
#define LIVES_MAX    5
#define EDGE_ARC_R   226

typedef enum { ST_READY, ST_PLAY, ST_DEAD, ST_OVER } state_t;
typedef enum { W_BASIC, W_SPREAD, W_LASER, W_ROCKET, PU_SHIELD, PU_LIFE, PU_KINDS } kind_t;

typedef struct {
    lv_obj_t *o;
    bool on;
    float x, y, vx, vy;
    float hp, t;
    int kind, d;
    int w, h;            /* размер картинки — для расстановки по центру */
} ent_t;

static const uint32_t PU_COLOR[PU_KINDS] = {
    0xFFD60A, 0xFF9F0A, 0x64D2FF, 0xFF6B3D, 0x30D158, 0xFF375F,
};
static const char *const PU_TEXT[PU_KINDS] = {
    "", "В", "Л", "Р", "Щ", PIP_SYMBOL_HEART,
};
static const char *const W_NAME[PU_KINDS] = {
    "", "Веер!", "Луч!", "Ракеты!", "Щит!", "+1 жизнь",
};

static lv_obj_t *s_ship, *s_flame, *s_shield_ring, *s_laser, *s_laser_glow;
static lv_obj_t *s_score, *s_lives, *s_level_lbl, *s_msg, *s_banner, *s_hint;
static lv_obj_t *s_warc, *s_boss_bar;
static lv_obj_t *s_star[STARS];
static float s_star_x[STARS], s_star_y[STARS], s_star_v[STARS];

static ent_t s_pb[N_PB], s_rk[N_RK], s_ast[N_AST], s_fig[N_FIG], s_eb[N_EB], s_pu[N_PU], s_fx[N_FX];

static struct {
    lv_obj_t *o;
    bool on;
    float x, y, hp, hp_max, t, fire_t, aim_t;
} s_boss;

static lv_timer_t *s_tick;
static state_t s_state;
static uint32_t s_last_ms, s_over_at, s_msg_until;
static float s_px, s_py;              /* корабль */
static float s_fire_t, s_rocket_t, s_invuln, s_shield, s_weapon_t, s_dead_t;
static float s_lvl_t, s_ast_t, s_fig_t, s_bob, s_laser_snd;
static int s_weapon, s_lives_v, s_level, s_score_v, s_best;
static bool s_tilt;                   /* управление наклоном */
static float s_tilt0[2];              /* «ноль» наклона, снятый при старте */
static float s_drag_fx, s_drag_fy, s_drag_sx, s_drag_sy;
static bool s_dragging;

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

static lv_obj_t *box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void ent_on(ent_t *e, float x, float y)
{
    e->on = true;
    e->x = x;
    e->y = y;
    e->vx = e->vy = 0;
    e->t = 0;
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

static void show_msg(const char *text, uint32_t color, uint32_t ms)
{
    lv_label_set_text(s_msg, text);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(color), 0);
    lv_obj_remove_flag(s_msg, LV_OBJ_FLAG_HIDDEN);
    s_msg_until = lv_tick_get() + ms;
}

static void hud_update(void)
{
    lv_label_set_text_fmt(s_score, "%d", s_score_v);
    char buf[48] = "";
    for (int i = 0; i < s_lives_v && i < LIVES_MAX; i++) strcat(buf, PIP_SYMBOL_HEART " ");
    lv_label_set_text(s_lives, buf);
    lv_label_set_text_fmt(s_level_lbl, "Уровень %d", s_level);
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

static void drop_powerup(float x, float y, bool sure)
{
    if (!sure && frand(0, 1) > 0.28f) return;
    ent_t *e = pool_get(s_pu, N_PU);
    if (!e) return;
    /* жизнь выпадает реже, щит — пореже оружия */
    float r = frand(0, 1);
    int k = r < 0.26f ? W_SPREAD : r < 0.50f ? W_LASER : r < 0.74f ? W_ROCKET : r < 0.90f ? PU_SHIELD : PU_LIFE;
    if (k == PU_LIFE && s_lives_v >= LIVES_MAX) k = PU_SHIELD;
    ent_on(e, fmaxf(70, fminf(PIP_SCREEN_SIZE - 70, x)), y);
    e->kind = k;
    e->vy = 85;
    lv_obj_set_style_bg_color(e->o, lv_color_hex(PU_COLOR[k]), 0);
    lv_label_set_text(lv_obj_get_child(e->o, 0), PU_TEXT[k]);
    ent_place(e);
}

static void take_powerup(int k)
{
    pip_sound_tone(880, 50);
    pip_sound_tone(1175, 50);
    pip_sound_tone(1568, 90);
    show_msg(W_NAME[k], PU_COLOR[k], 1000);
    add_score(20);
    if (k == PU_SHIELD) {
        s_shield = SHIELD_TIME;
    } else if (k == PU_LIFE) {
        if (s_lives_v < LIVES_MAX) s_lives_v++;
        hud_update();
    } else {
        s_weapon = k;
        s_weapon_t = WEAPON_TIME;
        lv_obj_set_style_arc_color(s_warc, lv_color_hex(PU_COLOR[k]), LV_PART_INDICATOR);
    }
}

/* ---------- враги ---------- */

static float diff_speed(void) { return 1.0f + 0.08f * (s_level - 1); }

static void spawn_asteroid(bool big, float x, float y, float vx)
{
    ent_t *e = pool_get(s_ast, N_AST);
    if (!e) return;
    ent_on(e, x, y);
    e->kind = big;
    e->d = big ? (int)frand(50, 60) : (int)frand(26, 34);
    e->hp = big ? 4 + s_level / 3 : 1 + (s_level >= 4);
    e->vx = vx;
    e->vy = (big ? frand(70, 105) : frand(95, 140)) * diff_speed();
    lv_obj_set_size(e->o, e->d, e->d);
    e->w = e->h = e->d;
    /* кратеры — пропорционально размеру */
    lv_obj_t *c1 = lv_obj_get_child(e->o, 0), *c2 = lv_obj_get_child(e->o, 1);
    int d1 = e->d / 4, d2 = e->d / 5;
    lv_obj_set_size(c1, d1, d1);
    lv_obj_set_pos(c1, e->d / 5, e->d / 4);
    lv_obj_set_size(c2, d2, d2);
    lv_obj_set_pos(c2, e->d / 2 + 1, e->d / 2);
    lv_obj_set_style_bg_color(e->o, lv_color_hex(big ? 0x6E5A48 : 0x7C6A58), 0);
    ent_place(e);
}

static void spawn_fighter(void)
{
    ent_t *e = pool_get(s_fig, N_FIG);
    if (!e) return;
    float x = GU_C + frand(-130, 130);
    ent_on(e, x, -30);
    e->kind = (int)(esp_random() % 2);      /* 0 — летит змейкой, 1 — ныряет к игроку */
    e->hp = 2 + s_level / 3;
    e->vy = frand(85, 115) * diff_speed();
    e->d = (int)x;                          /* исходная x — центр «змейки» */
    e->vx = frand(1.4f, 2.4f);              /* частота змейки */
    e->t = frand(0, 6.28f);
    ent_place(e);
}

static void enemy_fire(float x, float y, float vx, float vy)
{
    ent_t *b = pool_get(s_eb, N_EB);
    if (!b) return;
    ent_on(b, x, y);
    b->vx = vx;
    b->vy = vy;
    ent_place(b);
}

static void aimed_fire(float x, float y, float speed)
{
    float dx = s_px - x, dy = s_py - y, l = fmaxf(1, hypotf(dx, dy));
    enemy_fire(x, y, dx / l * speed, dy / l * speed);
}

static void boss_start(void)
{
    s_boss.on = true;
    s_boss.x = GU_C;
    s_boss.y = -60;
    s_boss.t = 0;
    s_boss.hp_max = s_boss.hp = 45 + 15 * s_level;
    s_boss.fire_t = 2.0f;
    s_boss.aim_t = 3.0f;
    lv_obj_remove_flag(s_boss.o, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_boss_bar, LV_OBJ_FLAG_HIDDEN);
    show_msg("Крейсер!", 0xFF453A, 1800);
    pip_sound_tone(220, 160);
    pip_sound_tone(165, 160);
    pip_sound_tone(220, 160);
    pip_sound_tone(165, 300);
}

static void level_up(void)
{
    s_level++;
    s_lvl_t = 0;
    hud_update();
    char buf[32];
    snprintf(buf, sizeof(buf), "Уровень %d", s_level);
    show_msg(buf, 0xFFFFFF, 1600);
    pip_sound_tone(660, 70);
    pip_sound_tone(880, 70);
    pip_sound_tone(1320, 120);
}

/* Урон врагу; true — враг уничтожен */
static bool hit_asteroid(ent_t *e, float dmg)
{
    e->hp -= dmg;
    if (e->hp > 0) return false;
    ent_off(e);
    boom(e->x, e->y, e->d + 24, 0xFFB340);
    if (e->kind) {      /* большой раскалывается на два маленьких */
        add_score(25);
        spawn_asteroid(false, e->x - 10, e->y, -60);
        spawn_asteroid(false, e->x + 10, e->y, 60);
        drop_powerup(e->x, e->y, false);
        pip_sound_tone(140, 90);
    } else {
        add_score(10);
        pip_sound_tone(260, 40);
    }
    return true;
}

static bool hit_fighter(ent_t *e, float dmg)
{
    e->hp -= dmg;
    if (e->hp > 0) return false;
    ent_off(e);
    boom(e->x, e->y, 70, 0xFF6B3D);
    add_score(50);
    drop_powerup(e->x, e->y, false);
    pip_sound_tone(200, 60);
    pip_sound_tone(120, 120);
    return true;
}

static void boss_kill(void)
{
    s_boss.on = false;
    lv_obj_add_flag(s_boss.o, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_boss_bar, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 5; i++)
        boom(s_boss.x + frand(-70, 70), s_boss.y + frand(-25, 25), (int)frand(60, 110), i % 2 ? 0xFF453A : 0xFFD60A);
    add_score(500);
    drop_powerup(s_boss.x, s_boss.y, true);
    pip_sound_tone(300, 80);
    pip_sound_tone(200, 80);
    pip_sound_tone(120, 250);
    level_up();
}

static bool hit_boss(float dmg)
{
    s_boss.hp -= dmg;
    lv_obj_set_width(s_boss_bar, LV_MAX(2, (int)(200 * s_boss.hp / s_boss.hp_max)));
    if (s_boss.hp > 0) return false;
    boss_kill();
    return true;
}

/* Попала ли точка (x, y) с запасом r в крейсер */
static bool in_boss(float x, float y, float r)
{
    if (!s_boss.on) return false;
    return fabsf(x - s_boss.x) < 80 + r && fabsf(y - s_boss.y) < 28 + r;
}

/* Попадание снаряда в точке (x, y): кого задело — тому урон */
static bool projectile_hit(float x, float y, float dmg)
{
    for (int i = 0; i < N_AST; i++) {
        ent_t *a = &s_ast[i];
        if (a->on && hypotf(a->x - x, a->y - y) < a->d / 2.0f + 3) {
            hit_asteroid(a, dmg);
            return true;
        }
    }
    for (int i = 0; i < N_FIG; i++) {
        ent_t *f = &s_fig[i];
        if (f->on && hypotf(f->x - x, f->y - y) < FIG_R + 3) {
            hit_fighter(f, dmg);
            return true;
        }
    }
    if (in_boss(x, y, 3)) {
        hit_boss(dmg);
        return true;
    }
    return false;
}

/* ---------- игрок ---------- */

static void ship_draw(void)
{
    lv_obj_set_pos(s_ship, (int)lroundf(s_px) - 22, (int)lroundf(s_py) - 26);
    bool show = s_state != ST_DEAD && s_state != ST_OVER;
    /* после попадания корабль мигает */
    if (show && s_invuln > 0 && ((int)(s_invuln * 10) & 1)) show = false;
    if (show) lv_obj_remove_flag(s_ship, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_ship, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_height(s_flame, 8 + (int)(esp_random() % 9));
    if (s_shield > 0 && show) {
        lv_obj_remove_flag(s_shield_ring, LV_OBJ_FLAG_HIDDEN);
        /* в последние 2 секунды щит мигает — скоро кончится */
        lv_opa_t op = s_shield < 2 && ((int)(s_shield * 8) & 1) ? LV_OPA_30 : LV_OPA_COVER;
        lv_obj_set_style_border_opa(s_shield_ring, op, 0);
        gu_place(s_shield_ring, s_px, s_py, 74);
    } else {
        lv_obj_add_flag(s_shield_ring, LV_OBJ_FLAG_HIDDEN);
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
    hud_update();
    boom(s_px, s_py, 90, 0x40E0D0);
    pip_sound_tone(400, 60);
    pip_sound_tone(150, 220);
    s_weapon = W_BASIC;
    s_weapon_t = 0;
    lv_obj_add_flag(s_laser, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_laser_glow, LV_OBJ_FLAG_HIDDEN);
    if (s_lives_v <= 0) {
        s_state = ST_DEAD;
        s_dead_t = 0;
        boom(s_px, s_py, 130, 0xFFD60A);
        return;
    }
    s_invuln = 2.0f;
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

static void player_fire(float dt)
{
    s_fire_t -= dt;
    s_rocket_t -= dt;
    if (s_weapon == W_LASER) return;      /* луч считается отдельно */
    if (s_fire_t <= 0) {
        if (s_weapon == W_SPREAD) {
            for (int i = -2; i <= 2; i++) {
                float a = i * 0.16f;
                fire_bullet(s_px + i * 4, s_py - 26, sinf(a) * 600, -cosf(a) * 600);
            }
            s_fire_t = 0.22f;
        } else {
            fire_bullet(s_px, s_py - 28, 0, -640);
            s_fire_t = 0.17f;
        }
    }
    if (s_weapon == W_ROCKET && s_rocket_t <= 0) {
        for (int side = -1; side <= 1; side += 2) {
            ent_t *r = pool_get(s_rk, N_RK);
            if (!r) break;
            ent_on(r, s_px + side * 18, s_py - 6);
            r->vx = side * 120;
            r->vy = -260;
            ent_place(r);
        }
        s_rocket_t = 0.55f;
        pip_sound_tone(520, 25);
    }
}

/* Ближайшая к точке цель (для ракет); false — целей нет */
static bool nearest_target(float x, float y, float *tx, float *ty)
{
    float best = 1e9f;
    for (int i = 0; i < N_AST; i++) {
        ent_t *a = &s_ast[i];
        float d = hypotf(a->x - x, a->y - y);
        if (a->on && a->y > 0 && a->y < y && d < best) { best = d; *tx = a->x; *ty = a->y; }
    }
    for (int i = 0; i < N_FIG; i++) {
        ent_t *f = &s_fig[i];
        /* истребители — в приоритете: считаем их «ближе» */
        float d = hypotf(f->x - x, f->y - y) * 0.6f;
        if (f->on && f->y > 0 && f->y < y && d < best) { best = d; *tx = f->x; *ty = f->y; }
    }
    if (s_boss.on && s_boss.y > 0) {
        float d = hypotf(s_boss.x - x, s_boss.y - y) * 0.6f;
        if (d < best) { best = d; *tx = s_boss.x; *ty = s_boss.y; }
    }
    return best < 1e8f;
}

static void laser_step(float dt)
{
    if (s_weapon != W_LASER || s_state != ST_PLAY) {
        lv_obj_add_flag(s_laser, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_laser_glow, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    int top = 0, h = (int)s_py - 26 - top;
    int w = 6 + (int)(esp_random() % 3);
    lv_obj_remove_flag(s_laser, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_laser_glow, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(s_laser, w, h);
    lv_obj_set_pos(s_laser, (int)s_px - w / 2, top);
    lv_obj_set_size(s_laser_glow, 22, h);
    lv_obj_set_pos(s_laser_glow, (int)s_px - 11, top);
    /* луч прожигает всё на своей линии */
    float dmg = 9.0f * dt;
    for (int i = 0; i < N_AST; i++) {
        ent_t *a = &s_ast[i];
        if (a->on && a->y < s_py && a->y > -10 && fabsf(a->x - s_px) < a->d / 2.0f + 6) hit_asteroid(a, dmg);
    }
    for (int i = 0; i < N_FIG; i++) {
        ent_t *f = &s_fig[i];
        if (f->on && f->y < s_py && f->y > -10 && fabsf(f->x - s_px) < FIG_R + 6) hit_fighter(f, dmg);
    }
    if (s_boss.on && s_boss.y > 0 && fabsf(s_boss.x - s_px) < 86) hit_boss(dmg);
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

static void spawn_step(float dt)
{
    if (s_boss.on) {
        /* во время боя с крейсером — только редкие маленькие астероиды */
        s_ast_t -= dt;
        if (s_ast_t <= 0) {
            spawn_asteroid(false, GU_C + frand(-150, 150), -30, frand(-30, 30));
            s_ast_t = 3.0f;
        }
        return;
    }
    s_lvl_t += dt;
    if (s_lvl_t >= LEVEL_TIME) {
        /* ждём, пока экран очистится от истребителей, потом — новый уровень или крейсер */
        bool busy = false;
        for (int i = 0; i < N_FIG; i++) busy |= s_fig[i].on;
        if (!busy) {
            if (s_level % 3 == 0) boss_start();
            else level_up();
        }
        return;
    }
    s_ast_t -= dt;
    if (s_ast_t <= 0) {
        bool big = frand(0, 1) < 0.35f + 0.03f * s_level;
        spawn_asteroid(big, GU_C + frand(-140, 140), -35, frand(-35, 35));
        s_ast_t = fmaxf(0.45f, 1.5f - 0.11f * s_level) * frand(0.7f, 1.3f);
    }
    s_fig_t -= dt;
    if (s_fig_t <= 0) {
        spawn_fighter();
        s_fig_t = fmaxf(1.0f, 4.2f - 0.35f * s_level) * frand(0.7f, 1.3f);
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
        if (b->y < -20 || off_screen(b->x, b->y, 10) || projectile_hit(b->x, b->y, 1)) {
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
        float tx = 0, ty = 0;
        if (r->t > 0.12f && nearest_target(r->x, r->y, &tx, &ty)) {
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
        if (projectile_hit(r->x, r->y, 3)) {
            boom(r->x, r->y, 40, 0xFF9F0A);
            ent_off(r);
            continue;
        }
        ent_place(r);
    }
    /* астероиды */
    for (int i = 0; i < N_AST; i++) {
        ent_t *a = &s_ast[i];
        if (!a->on) continue;
        a->x += a->vx * dt;
        a->y += a->vy * dt;
        if (a->y > 40 && off_screen(a->x, a->y, a->d)) {
            ent_off(a);
            continue;
        }
        ent_place(a);
        float d = hypotf(a->x - s_px, a->y - s_py);
        if (s_shield > 0 && d < 37 + a->d / 2.0f) {
            hit_asteroid(a, 99);
        } else if (d < SHIP_R + a->d / 2.0f - 3) {
            hit_asteroid(a, 99);
            player_hit();
        }
    }
    /* истребители */
    for (int i = 0; i < N_FIG; i++) {
        ent_t *f = &s_fig[i];
        if (!f->on) continue;
        f->t += dt;
        f->y += f->vy * dt;
        if (f->kind == 0) {
            f->x = f->d + sinf(f->t * f->vx) * 60;
        } else {
            /* «ныряльщик» плавно смещается к игроку */
            f->x += fmaxf(-70, fminf(70, s_px - f->x)) * dt;
        }
        float fire_every = fmaxf(0.9f, 2.4f - 0.15f * s_level);
        if (f->y > 30 && f->y < s_py - 80 && fmodf(f->t, fire_every) < dt) aimed_fire(f->x, f->y + 18, 200 * diff_speed());
        if (f->y > PIP_SCREEN_SIZE + 30) {
            ent_off(f);
            continue;
        }
        ent_place(f);
        float d = hypotf(f->x - s_px, f->y - s_py);
        if (s_shield > 0 && d < 37 + FIG_R) {
            hit_fighter(f, 99);
        } else if (d < SHIP_R + FIG_R - 4) {
            hit_fighter(f, 99);
            player_hit();
        }
    }
    /* крейсер */
    if (s_boss.on) {
        s_boss.t += dt;
        if (s_boss.y < 125) s_boss.y += 60 * dt;
        float hc = half_chord(s_boss.y, 30) - 82;
        s_boss.x = GU_C + sinf(s_boss.t * 0.8f) * fmaxf(0, fminf(110, hc));
        lv_obj_set_pos(s_boss.o, (int)s_boss.x - 85, (int)s_boss.y - 34);
        if (s_boss.y >= 120) {
            s_boss.fire_t -= dt;
            s_boss.aim_t -= dt;
            if (s_boss.fire_t <= 0) {
                for (int k = -2; k <= 2; k++) {
                    float a = k * 0.28f;
                    enemy_fire(s_boss.x, s_boss.y + 30, sinf(a) * 170, cosf(a) * 170);
                }
                s_boss.fire_t = fmaxf(1.0f, 1.8f - 0.05f * s_level);
            }
            if (s_boss.aim_t <= 0) {
                aimed_fire(s_boss.x - 60, s_boss.y + 20, 230);
                aimed_fire(s_boss.x + 60, s_boss.y + 20, 230);
                s_boss.aim_t = 1.3f;
            }
        }
    }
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
        float d = hypotf(b->x - s_px, b->y - s_py);
        if (s_shield > 0 && d < 38) {
            ent_off(b);
        } else if (d < SHIP_R + 3) {
            ent_off(b);
            player_hit();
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
        if (hypotf(p->x - s_px, p->y - s_py) < 38) {
            ent_off(p);
            take_powerup(p->kind);
        }
    }
}

static void clear_all(void)
{
    ent_t *pools[] = { s_pb, s_rk, s_ast, s_fig, s_eb, s_pu, s_fx };
    int ns[] = { N_PB, N_RK, N_AST, N_FIG, N_EB, N_PU, N_FX };
    for (int p = 0; p < 7; p++)
        for (int i = 0; i < ns[p]; i++) ent_off(&pools[p][i]);
    s_boss.on = false;
    lv_obj_add_flag(s_boss.o, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_boss_bar, LV_OBJ_FLAG_HIDDEN);
}

static void game_over(void)
{
    s_state = ST_OVER;
    s_over_at = lv_tick_get();
    pip_pet_do(PIP_PET_GAME, NULL);
    lv_obj_add_flag(s_msg, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_warc, LV_OBJ_FLAG_HIDDEN);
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
        lv_obj_add_flag(s_msg, LV_OBJ_FLAG_HIDDEN);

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
        s_px += fmaxf(-1, fminf(1, x * 2.5f)) * 330 * dt;
        s_py += fmaxf(-1, fminf(1, y * 2.5f)) * 330 * dt;
        ship_clamp();
    }

    if (s_invuln > 0) s_invuln -= dt;
    if (s_shield > 0) s_shield -= dt;
    if (s_weapon != W_BASIC) {
        s_weapon_t -= dt;
        if (s_weapon_t <= 0) {
            s_weapon = W_BASIC;
            pip_sound_tone(500, 40);
            pip_sound_tone(350, 60);
        }
    }
    /* дуга по краю экрана показывает, сколько осталось действовать оружию */
    if (s_weapon != W_BASIC) {
        lv_obj_remove_flag(s_warc, LV_OBJ_FLAG_HIDDEN);
        lv_arc_set_angles(s_warc, 0, (int)(360 * s_weapon_t / WEAPON_TIME));
    } else {
        lv_obj_add_flag(s_warc, LV_OBJ_FLAG_HIDDEN);
    }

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
    lv_obj_remove_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
}

static void start_game(void)
{
    clear_all();
    gu_banner_hide(s_banner);
    lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    s_px = GU_C;
    s_py = 360;
    s_weapon = W_BASIC;
    s_weapon_t = s_shield = s_invuln = 0;
    s_fire_t = s_rocket_t = 0;
    s_lives_v = LIVES_START;
    s_level = 1;
    s_score_v = 0;
    s_lvl_t = 0;
    s_ast_t = 0.8f;
    s_fig_t = 4.0f;
    s_dragging = false;
    if (s_tilt) tilt_read(&s_tilt0[0], &s_tilt0[1]);
    hud_update();
    show_msg("Уровень 1", 0xFFFFFF, 1400);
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

/* ---------- построение экрана ---------- */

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
    lv_obj_t *tips[2];
    for (int i = 0; i < 2; i++) {
        tips[i] = rect(s, 5, 14, 2, 0x40E0D0);
        lv_obj_align(tips[i], LV_ALIGN_TOP_LEFT, i ? 39 : 0, 16);
    }
    lv_obj_t *tail = rect(s, 22, 7, 3, 0x1FA89A);
    lv_obj_align(tail, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *body = rect(s, 12, 46, 6, 0xE8F4F8);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *cab = rect(s, 6, 10, 3, 0x0A84FF);
    lv_obj_align(cab, LV_ALIGN_TOP_MID, 0, 9);
    return s;
}

static lv_obj_t *make_fighter(lv_obj_t *parent)
{
    /* вражеский истребитель: красный, носом вниз, с «клыками» */
    lv_obj_t *s = box(parent, 44, 44);
    lv_obj_t *wing = rect(s, 44, 12, 4, 0x8E1B1B);
    lv_obj_align(wing, LV_ALIGN_TOP_MID, 0, 10);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *fang = rect(s, 6, 16, 3, 0xFF453A);
        lv_obj_align(fang, LV_ALIGN_TOP_LEFT, i ? 32 : 6, 16);
    }
    lv_obj_t *body = rect(s, 14, 40, 7, 0xFF453A);
    lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_t *eye = rect(s, 8, 8, 4, 0xFFD60A);
    lv_obj_align(eye, LV_ALIGN_TOP_MID, 0, 26);
    return s;
}

static lv_obj_t *make_boss(lv_obj_t *parent)
{
    lv_obj_t *s = box(parent, 170, 68);
    lv_obj_t *wing = rect(s, 170, 26, 12, 0x5A1414);
    lv_obj_align(wing, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_set_style_border_width(wing, 3, 0);
    lv_obj_set_style_border_color(wing, lv_color_hex(0xFF453A), 0);
    lv_obj_t *hull = rect(s, 70, 60, 22, 0x8E1B1B);
    lv_obj_align(hull, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_border_width(hull, 3, 0);
    lv_obj_set_style_border_color(hull, lv_color_hex(0xFF6B3D), 0);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *gun = rect(s, 10, 22, 4, 0xFF9F0A);
        lv_obj_align(gun, LV_ALIGN_TOP_LEFT, i ? 140 : 20, 38);
    }
    lv_obj_t *core = gu_dot(s, 22, 0xFFD60A);
    lv_obj_align(core, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_set_style_border_width(core, 4, 0);
    lv_obj_set_style_border_color(core, lv_color_hex(0xFF453A), 0);
    return s;
}

static void patrol_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x03030C), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    for (int i = 0; i < STARS; i++) {
        s_star[i] = gu_dot(scr, 3, i % 3 ? 0x34344E : 0x9090B8);
        s_star_x[i] = frand(20, PIP_SCREEN_SIZE - 20);
        s_star_y[i] = frand(0, PIP_SCREEN_SIZE);
        s_star_v[i] = i % 3 ? 0.35f : 0.8f;      /* дальние звёзды медленнее */
    }

    s_laser_glow = rect(scr, 22, 10, 11, 0x64D2FF);
    lv_obj_set_style_bg_opa(s_laser_glow, LV_OPA_30, 0);
    s_laser = rect(scr, 6, 10, 3, 0xE6FAFF);
    lv_obj_add_flag(s_laser, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_laser_glow, LV_OBJ_FLAG_HIDDEN);

    for (int i = 0; i < N_PU; i++) {
        s_pu[i].o = gu_dot(scr, 34, 0xFFFFFF);
        lv_obj_set_style_border_width(s_pu[i].o, 3, 0);
        lv_obj_set_style_border_color(s_pu[i].o, lv_color_hex(0xFFFFFF), 0);
        lv_obj_t *l = pip_label(s_pu[i].o, &pip_font_20, 0x000000, "");
        lv_obj_center(l);
        s_pu[i].w = s_pu[i].h = 34;
        ent_off(&s_pu[i]);
    }
    for (int i = 0; i < N_AST; i++) {
        s_ast[i].o = gu_dot(scr, 40, 0x6E5A48);
        lv_obj_set_style_border_width(s_ast[i].o, 3, 0);
        lv_obj_set_style_border_color(s_ast[i].o, lv_color_hex(0xA08C76), 0);
        for (int k = 0; k < 2; k++) gu_dot(s_ast[i].o, 8, 0x4A3C30);
        ent_off(&s_ast[i]);
    }
    for (int i = 0; i < N_FIG; i++) {
        s_fig[i].o = make_fighter(scr);
        s_fig[i].w = s_fig[i].h = 44;
        ent_off(&s_fig[i]);
    }
    s_boss.o = make_boss(scr);
    lv_obj_add_flag(s_boss.o, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < N_EB; i++) {
        s_eb[i].o = gu_dot(scr, 10, 0xFF375F);
        s_eb[i].w = s_eb[i].h = 10;
        lv_obj_set_style_border_width(s_eb[i].o, 2, 0);
        lv_obj_set_style_border_color(s_eb[i].o, lv_color_hex(0xFFB3C1), 0);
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
        lv_obj_set_style_border_width(s_rk[i].o, 3, 0);
        lv_obj_set_style_border_color(s_rk[i].o, lv_color_hex(0xFFD60A), 0);
        ent_off(&s_rk[i]);
    }
    for (int i = 0; i < N_FX; i++) {
        s_fx[i].o = gu_dot(scr, 10, 0xFFB340);
        lv_obj_set_style_border_width(s_fx[i].o, 6, 0);
        ent_off(&s_fx[i]);
    }

    s_ship = make_ship(scr);
    s_shield_ring = gu_dot(scr, 74, 0x30D158);
    lv_obj_set_style_bg_opa(s_shield_ring, LV_OPA_10, 0);
    lv_obj_set_style_border_width(s_shield_ring, 3, 0);
    lv_obj_set_style_border_color(s_shield_ring, lv_color_hex(0x30D158), 0);
    lv_obj_add_flag(s_shield_ring, LV_OBJ_FLAG_HIDDEN);

    /* табло: счёт, уровень, жизни; дуга оружия по краю */
    s_warc = gu_arc(scr, EDGE_ARC_R, 6, 0xFFD60A, true);
    lv_arc_set_rotation(s_warc, 270);
    lv_obj_add_flag(s_warc, LV_OBJ_FLAG_HIDDEN);
    s_score = pip_label(scr, &pip_font_28, 0xC8C8E0, "0");
    lv_obj_align(s_score, LV_ALIGN_TOP_MID, 0, 22);
    s_level_lbl = pip_label(scr, &pip_font_20, 0x6A6A88, "");
    lv_obj_align(s_level_lbl, LV_ALIGN_TOP_MID, 0, 56);
    s_lives = pip_label(scr, &pip_font_20, 0xFF375F, "");
    lv_obj_align(s_lives, LV_ALIGN_BOTTOM_MID, 0, -18);
    s_boss_bar = rect(scr, 200, 6, 3, 0xFF453A);
    lv_obj_align(s_boss_bar, LV_ALIGN_TOP_LEFT, (PIP_SCREEN_SIZE - 200) / 2, 84);
    lv_obj_add_flag(s_boss_bar, LV_OBJ_FLAG_HIDDEN);
    s_msg = pip_label(scr, &pip_font_28, 0xFFFFFF, "");
    lv_obj_align(s_msg, LV_ALIGN_CENTER, 0, -30);
    lv_obj_add_flag(s_msg, LV_OBJ_FLAG_HIDDEN);

    s_banner = gu_banner(scr);
    s_hint = pip_label(scr, &pip_font_20, 0x9A9AB8, "");
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_hint, LV_ALIGN_CENTER, 0, 62);
    gu_touch_layer(scr, touch_cb);

    s_best = (int)pip_store_get("patrol_best", 0);
    s_tilt = pip_imu_ok() && pip_store_get("patrol_tilt", 0);
    s_state = ST_READY;
    s_px = GU_C;
    s_py = 360;
    s_lives_v = LIVES_START;
    s_level = 1;
    s_score_v = 0;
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
