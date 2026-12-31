/*
 * «Слизни»: пушка в центре, слизни ползут со всех сторон. Палец показывает,
 * куда стрелять, — огонь идёт сам. Подстреленные бонусы подбираются выстрелом.
 * За убитых копится заряд; когда кольцо вокруг пушки заполнится, коснись
 * пушки — волна снесёт всех вокруг. Каждая пятая волна — король слизней.
 */
#include "arcade.h"

#define N_EN     30
#define N_BUL    40
#define N_DROPS  5
#define TURRET_R 25.0f
#define SPAWN_R  252.0f
#define CHARGE   24

enum { E_GREEN, E_FAST, E_BIG, E_ARMOR, E_KING, E_COUNT };
enum { D_TRIPLE, D_RAPID, D_PIERCE, D_FREEZE, D_BOMB, D_LIFE, D_COUNT };

typedef struct { float speed, r, hp; int pts; uint32_t c; } kind_t;
static const kind_t KIND[E_COUNT] = {
    [E_GREEN] = { 34, 17, 2, 10, 0x4CD964 },
    [E_FAST]  = { 72, 13, 1, 15, 0x3FC8FF },
    [E_BIG]   = { 24, 27, 7, 30, 0xB45CFF },
    [E_ARMOR] = { 28, 19, 5, 25, 0xFF9F0A },
    [E_KING]  = { 13, 46, 60, 400, 0xFF3B7A },
};
static const uint32_t DROP_COL[D_COUNT] = { 0x40C8FF, 0xFFD60A, 0xB45CFF, 0x9FE8FF, 0xFF7A1A, 0xFF4D6A };
static const char *const DROP_CH[D_COUNT] = { "3", "Т", "П", "Л", "Б", PIP_SYMBOL_HEART };
static const char *const DROP_NAME[D_COUNT] = {
    "Тройной!", "Турбо!", "Насквозь!", "Лёд!", "Бум!", "+ жизнь",
};

typedef struct { float x, y, hp, hop, hit, born, kx, ky, t; int kind; bool on; } en_t;
typedef struct { float x, y, vx, vy; bool on, pierce; int last; } bul_t;
typedef struct { float x, y, t; int kind; bool on; } drop_t;

static en_t s_en[N_EN];
static bul_t s_bul[N_BUL];
static drop_t s_drop[N_DROPS];
static float s_aim, s_want, s_fire, s_pow[D_COUNT], s_spawn_t, s_wave_t, s_nova, s_hurt, s_recoil, s_time;
static int s_lives, s_wave, s_budget, s_charge, s_streak;
static bool s_boss_wave;

static bool init(void)
{
    memset(s_en, 0, sizeof(s_en));
    memset(s_bul, 0, sizeof(s_bul));
    memset(s_drop, 0, sizeof(s_drop));
    memset(s_pow, 0, sizeof(s_pow));
    s_aim = s_want = -AR_PI / 2;
    s_lives = 3;
    s_wave = s_budget = s_charge = s_streak = 0;
    s_wave_t = 0.5f;
    s_fire = s_nova = s_hurt = s_recoil = s_time = s_spawn_t = 0;
    ar_bg_begin();
    ar_bg_radial(0x1E3A26, 0x060E0A);
    for (int i = 0; i < 70; i++) {       /* трава, камешки, лужицы слизи */
        float a = ar_rnd(0, 6.28f), r = ar_rnd(50, 222), x = AR_C + r * cosf(a), y = AR_C + r * sinf(a);
        int k = i % 5;
        if (k < 3) {
            ar_line(x, y, x - 3, y - 7, 1.6f, 0x3B7A48);
            ar_line(x, y, x + 3, y - 6, 1.6f, 0x2F6A3E);
        } else if (k == 3) {
            ar_ellipse(x, y, 5, 3.5f, 0x4A5A52);
            ar_ellipse(x - 1, y - 1, 2.5f, 1.5f, 0x76877E);
        } else {
            ar_ellipse(x, y, 12, 6, 0x1C4A2A);
        }
    }
    ar_ring(AR_C, AR_C, 44, 2, 0x3C6B4B);
    ar_ring(AR_C, AR_C, 231, 3, 0x2C5A3A);
    ar_bg_end();
    return true;
}

static void nova(void)
{
    s_charge = 0;
    s_nova = 0.55f;
    ar_shake(12);
    ar_beep2(200, 120, 120);
    ar_title("Волна!", 0x9FE8FF);
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_UP) return;
    float dx = x - AR_C, dy = y - AR_C, d2 = dx * dx + dy * dy;
    if (d2 < 48 * 48) {
        if (ev == AR_DOWN && s_charge >= CHARGE) nova();
        return;
    }
    s_want = atan2f(dy, dx);
}

static en_t *spawn(int kind, float x, float y)
{
    for (int i = 0; i < N_EN; i++) {
        if (s_en[i].on) continue;
        float hp = KIND[kind].hp;
        if (kind == E_KING) hp += s_wave * 5;
        else hp += (int)(s_wave / 6) * (kind == E_FAST ? 0 : 1);
        s_en[i] = (en_t){ .x = x, .y = y, .hp = hp, .hop = ar_rnd(0, 6), .born = 0.25f, .kind = kind, .on = true };
        return &s_en[i];
    }
    return NULL;
}

static void next_wave(void)
{
    s_wave++;
    s_boss_wave = s_wave % 5 == 0;
    s_budget = 10 + s_wave * 4;
    if (s_budget > 80) s_budget = 80;
    s_spawn_t = 0.8f;
    char b[32];
    snprintf(b, sizeof(b), "Волна %d", s_wave);
    ar_title(s_boss_wave ? "Король слизней!" : b, s_boss_wave ? 0xFF3B7A : 0xFFFFFF);
    ar_beep2(500, 750, 80);
    if (s_boss_wave) {
        float a = ar_rnd(0, 6.28f);
        spawn(E_KING, AR_C + SPAWN_R * cosf(a), AR_C + SPAWN_R * sinf(a));
        s_budget /= 2;
    }
}

static void kill(en_t *e, bool scored)
{
    const kind_t *k = &KIND[e->kind];
    e->on = false;
    ar_burst(e->x, e->y, e->kind == E_KING ? 40 : 7, k->c, e->kind == E_KING ? 330 : 190);
    if (!scored) return;
    s_streak++;
    int mult = 1 + s_streak / 12;
    if (mult > 5) mult = 5;
    ar_score += k->pts * mult;
    if (s_charge < CHARGE && ++s_charge == CHARGE) {
        ar_title("Заряд готов!", 0x9FE8FF);
        ar_beep2(900, 1500, 50);
    }
    ar_beep(300 + ar_irnd(120), 25);
    if (e->kind == E_BIG) {              /* большой распадается на двух */
        for (int i = 0; i < 2; i++) {
            float a = ar_rnd(0, 6.28f);
            en_t *n = spawn(E_GREEN, e->x + 14 * cosf(a), e->y + 14 * sinf(a));
            if (n) {
                n->kx = 120 * cosf(a);
                n->ky = 120 * sinf(a);
            }
        }
    }
    if (e->kind == E_KING) {
        ar_shake(14);
        ar_jingle(true);
    }
    bool drop = e->kind == E_KING || ar_irnd(100) < (e->kind == E_ARMOR ? 22 : 9);
    float dx = e->x - AR_C, dy = e->y - AR_C;
    if (!drop || dx * dx + dy * dy > 205 * 205) return;
    for (int i = 0; i < N_DROPS; i++) {
        if (s_drop[i].on) continue;
        int d = e->kind == E_KING ? D_LIFE : ar_irnd(D_COUNT);
        if (d == D_LIFE && e->kind != E_KING && ar_irnd(3)) d = D_TRIPLE;
        s_drop[i] = (drop_t){ e->x, e->y, 7, d, true };
        break;
    }
}

static void hurt(en_t *e, float dmg, float kx, float ky)
{
    e->hp -= dmg;
    e->hit = 0.08f;
    float m = e->kind == E_KING ? 0.05f : e->kind == E_BIG ? 0.4f : 1;
    e->kx += kx * m;
    e->ky += ky * m;
    if (e->hp <= 0) kill(e, true);
}

static void take(drop_t *d)
{
    d->on = false;
    ar_pop(d->x, d->y, DROP_COL[d->kind], DROP_NAME[d->kind]);
    ar_beep2(880, 1320, 45);
    if (d->kind == D_LIFE) {
        if (s_lives < 5) s_lives++;
    } else if (d->kind == D_BOMB) {
        ar_shake(10);
        ar_burst(d->x, d->y, 24, 0xFF9F0A, 330);
        for (int i = 0; i < N_EN; i++) {
            en_t *e = &s_en[i];
            float dx = e->x - d->x, dy = e->y - d->y, l = sqrtf(dx * dx + dy * dy) + 1;
            if (e->on && l < 130) hurt(e, 6, dx / l * 200, dy / l * 200);
        }
    } else {
        s_pow[d->kind] = d->kind == D_FREEZE ? 5 : 8;
    }
}

static void shoot(float a)
{
    for (int i = 0; i < N_BUL; i++) {
        if (s_bul[i].on) continue;
        float c = cosf(a), s = sinf(a);
        s_bul[i] = (bul_t){ AR_C + 34 * c, AR_C + 34 * s, 540 * c, 540 * s, true, s_pow[D_PIERCE] > 0, -1 };
        return;
    }
}

static void step(float dt)
{
    s_time += dt;
    for (int i = 0; i < D_COUNT; i++) if (s_pow[i] > 0) s_pow[i] -= dt;
    if (s_hurt > 0) s_hurt -= dt;
    if (s_recoil > 0) s_recoil -= dt * 40;

    float da = ar_wrap(s_want - s_aim), turn = 16 * dt;
    s_aim = ar_wrap(s_aim + ar_clamp(da, -turn, turn));
    s_fire -= dt;
    if (s_fire <= 0) {
        s_fire = s_pow[D_RAPID] > 0 ? 0.085f : 0.15f;
        s_recoil = 5;
        shoot(s_aim);
        if (s_pow[D_TRIPLE] > 0) {
            shoot(s_aim - 0.2f);
            shoot(s_aim + 0.2f);
        }
    }

    /* волны */
    int alive = 0;
    for (int i = 0; i < N_EN; i++) alive += s_en[i].on;
    if (s_wave_t > 0) {
        s_wave_t -= dt;
        if (s_wave_t <= 0) next_wave();
    } else if (s_budget > 0) {
        s_spawn_t -= dt;
        if (s_spawn_t <= 0 && alive < N_EN - 6) {
            int r = ar_irnd(100), k = E_GREEN, cost = 1;
            if (s_wave >= 2 && r < 25) k = E_FAST;
            else if (s_wave >= 4 && r < 40) k = E_ARMOR, cost = 2;
            else if (s_wave >= 3 && r < 52) k = E_BIG, cost = 3;
            float a = ar_rnd(0, 6.28f);
            int group = k == E_FAST ? 2 + ar_irnd(2) : 1;
            for (int g = 0; g < group; g++)
                spawn(k, AR_C + (SPAWN_R + g * 16) * cosf(a + g * 0.16f), AR_C + (SPAWN_R + g * 16) * sinf(a + g * 0.16f));
            s_budget -= cost * group;
            s_spawn_t = ar_rnd(0.45f, 0.85f) * fmaxf(0.3f, 1.15f - s_wave * 0.07f);
        }
    } else if (!alive) {
        int bonus = 50 * s_wave;
        char b[32];
        snprintf(b, sizeof(b), "Отбито! +%d", bonus);
        ar_score += bonus;
        ar_title(b, 0x4CD964);
        s_wave_t = 1.6f;
    }

    float slow = s_pow[D_FREEZE] > 0 ? 0.3f : 1;
    float quick = 1 + fminf(s_wave * 0.045f, 0.9f);
    for (int i = 0; i < N_EN; i++) {
        en_t *e = &s_en[i];
        if (!e->on) continue;
        const kind_t *k = &KIND[e->kind];
        if (e->hit > 0) e->hit -= dt;
        if (e->born > 0) e->born -= dt;
        e->hop += dt * 6 * slow;
        float dx = AR_C - e->x, dy = AR_C - e->y, l = sqrtf(dx * dx + dy * dy) + 0.01f;
        /* движение скачками; быстрые ещё и виляют */
        float v = k->speed * quick * slow * (0.55f + 0.9f * fmaxf(0, sinf(e->hop)));
        float side = e->kind == E_FAST ? 0.7f * sinf(e->hop * 0.7f) : 0;
        e->x += (dx / l - dy / l * side) * v * dt + e->kx * dt;
        e->y += (dy / l + dx / l * side) * v * dt + e->ky * dt;
        e->kx *= 1 - fminf(1, 9 * dt);
        e->ky *= 1 - fminf(1, 9 * dt);
        if (e->kind == E_KING) {         /* король выплёвывает мелочь */
            e->t += dt * slow;
            if (e->t > 2.6f) {
                e->t = 0;
                float a = atan2f(dy, dx) + ar_rnd(-1.3f, 1.3f);
                en_t *n = spawn(E_FAST, e->x + 44 * cosf(a), e->y + 44 * sinf(a));
                if (n) {
                    n->kx = 160 * cosf(a);
                    n->ky = 160 * sinf(a);
                }
            }
        }
        if (l < TURRET_R + k->r * 0.8f) {
            bool king = e->kind == E_KING;
            if (king) {                  /* короля не убить касанием — отскакивает */
                e->kx = -dx / l * 900;
                e->ky = -dy / l * 900;
            } else {
                kill(e, false);
            }
            if (s_hurt <= 0) {
                s_lives--;
                s_hurt = 1.2f;
                s_streak = 0;
                ar_shake(10);
                ar_beep2(250, 150, 80);
                for (int q = 0; q < N_EN; q++) {      /* отбросить остальных */
                    en_t *o = &s_en[q];
                    if (!o->on || o == e) continue;
                    float ox = o->x - AR_C, oy = o->y - AR_C, ol = sqrtf(ox * ox + oy * oy) + 1;
                    o->kx += ox / ol * 420;
                    o->ky += oy / ol * 420;
                }
                if (s_lives <= 0) {
                    ar_burst(AR_C, AR_C, 40, 0x9FE8FF, 320);
                    ar_over();
                    return;
                }
            }
        }
    }

    if (s_nova > 0) {
        float r0 = 250 * (1 - s_nova / 0.55f);
        s_nova -= dt;
        float r1 = 250 * (1 - s_nova / 0.55f);
        for (int i = 0; i < N_EN; i++) {
            en_t *e = &s_en[i];
            if (!e->on) continue;
            float dx = e->x - AR_C, dy = e->y - AR_C, l = sqrtf(dx * dx + dy * dy) + 1;
            if (l >= r0 && l < r1 + 8) hurt(e, 14, dx / l * 250, dy / l * 250);
        }
    }

    for (int i = 0; i < N_BUL; i++) {
        bul_t *b = &s_bul[i];
        if (!b->on) continue;
        for (int k = 0; k < 2 && b->on; k++) {
            b->x += b->vx * dt / 2;
            b->y += b->vy * dt / 2;
            float dx = b->x - AR_C, dy = b->y - AR_C;
            if (dx * dx + dy * dy > 250 * 250) b->on = false;
            for (int q = 0; q < N_EN && b->on; q++) {
                en_t *e = &s_en[q];
                if (!e->on || q == b->last) continue;
                float ex = e->x - b->x, ey = e->y - b->y, rr = KIND[e->kind].r + 5;
                if (ex * ex + ey * ey > rr * rr) continue;
                bool shell = e->kind == E_ARMOR && e->hp > 2;
                hurt(e, shell && !b->pierce ? 0.6f : 1, b->vx * 0.1f, b->vy * 0.1f);
                ar_burst(b->x, b->y, 1, shell ? 0xFFFFFF : KIND[e->kind].c, 120);
                b->last = q;
                if (!b->pierce) b->on = false;
            }
            for (int q = 0; q < N_DROPS && b->on; q++) {
                drop_t *d = &s_drop[q];
                if (d->on && d->t < 6.6f && (d->x - b->x) * (d->x - b->x) + (d->y - b->y) * (d->y - b->y) < 22 * 22) {
                    take(d);
                    b->on = false;
                }
            }
        }
    }
    for (int i = 0; i < N_DROPS; i++)
        if (s_drop[i].on && (s_drop[i].t -= dt) <= 0) s_drop[i].on = false;
}

/* Слизень: приплюснутая капля с глазами, смотрящими на пушку */
static void slime(float x, float y, float r, uint32_t c, float hop, bool flash, float lookx, float looky)
{
    float j = sinf(hop), up = fmaxf(0, j) * r * 0.45f, sq = 1 + 0.18f * j;
    ar_alpha(0.35f);
    ar_ellipse(x, y + r * 0.75f, r * 0.95f, r * 0.35f, 0x000000);
    ar_alpha(1);
    y -= up;
    uint32_t body = flash ? 0xFFFFFF : c;
    ar_ellipse(x, y, r / sq + 1.5f, r * 0.86f * sq + 1.5f, ar_mix(c, 0x000000, 0.55f));
    ar_ellipse(x, y, r / sq, r * 0.86f * sq, body);
    ar_ellipse(x - r * 0.32f, y - r * 0.42f, r * 0.3f, r * 0.17f, ar_mix(c, 0xFFFFFF, 0.75f));
    float e = fmaxf(3.2f, r * 0.25f);
    for (int i = -1; i <= 1; i += 2) {
        ar_disc(x + i * r * 0.36f, y + r * 0.02f, e, 0xFFFFFF);
        ar_disc(x + i * r * 0.36f + lookx * e * 0.4f, y + r * 0.02f + looky * e * 0.4f, e * 0.55f, 0x101418);
    }
}

static void draw(void)
{
    for (int i = 0; i < N_DROPS; i++) {
        drop_t *d = &s_drop[i];
        if (!d->on || (d->t < 2 && fmodf(d->t, 0.3f) < 0.12f)) continue;
        float r = 15 + 1.5f * sinf(s_time * 7);
        ar_disc(d->x, d->y, r + 2.5f, 0xFFFFFF);
        ar_disc(d->x, d->y, r, DROP_COL[d->kind]);
        ar_text(d->x, d->y, &pip_font_20, d->kind == D_FREEZE || d->kind == D_RAPID ? 0x101418 : 0xFFFFFF, DROP_CH[d->kind]);
    }
    for (int i = 0; i < N_EN; i++) {
        en_t *e = &s_en[i];
        if (!e->on) continue;
        const kind_t *k = &KIND[e->kind];
        float dx = AR_C - e->x, dy = AR_C - e->y, l = sqrtf(dx * dx + dy * dy) + 1;
        uint32_t c = s_pow[D_FREEZE] > 0 ? ar_mix(k->c, 0xBFF0FF, 0.6f) : k->c;
        slime(e->x, e->y, k->r, c, e->hop, e->hit > 0, dx / l, dy / l);
        float up = fmaxf(0, sinf(e->hop)) * k->r * 0.45f;
        if (e->kind == E_ARMOR && e->hp > 2) {     /* каска */
            float hy = e->y - up - k->r * 0.45f;
            ar_ellipse(e->x, hy, k->r * 0.85f, k->r * 0.5f, 0x8E95A8);
            ar_ellipse(e->x - 5, hy - 3, 6, 3, 0xDDE2EE);
            ar_line(e->x - k->r, hy + 6, e->x + k->r, hy + 6, 4, 0x5A6072);
        }
        if (e->kind == E_KING) {
            float hy = e->y - up - k->r * 0.82f;
            for (int q = -1; q <= 1; q++) {
                ar_line(e->x + q * 16, hy + 6, e->x + q * 19, hy - 14, 9, 0xFFD60A);
                ar_disc(e->x + q * 19, hy - 17, 5, 0xFF3B30);
            }
            ar_rect(e->x, hy + 6, 50, 13, 4, 0xFFD60A);
            float hp = e->hp / (KIND[E_KING].hp + s_wave * 5);
            ar_rect(e->x, e->y + k->r + 14, 70, 8, 4, 0x20242C);
            if (hp > 0.05f) ar_rect(e->x - 35 * (1 - hp), e->y + k->r + 14, 70 * hp, 8, 4, 0xFF3B7A);
        }
    }
    for (int i = 0; i < N_BUL; i++) {
        bul_t *b = &s_bul[i];
        if (!b->on) continue;
        uint32_t c = b->pierce ? 0xD9A6FF : s_pow[D_RAPID] > 0 ? 0xFFE45A : 0x9FE8FF;
        ar_line(b->x - b->vx * 0.022f, b->y - b->vy * 0.022f, b->x, b->y, b->pierce ? 7 : 5, c);
        ar_disc(b->x, b->y, 3.2f, 0xFFFFFF);
    }
    if (s_nova > 0) {
        float r = 250 * (1 - s_nova / 0.55f);
        ar_alpha(0.7f);
        ar_ring(AR_C, AR_C, r, 14, 0x9FE8FF);
        ar_alpha(1);
        ar_ring(AR_C, AR_C, r, 5, 0xFFFFFF);
    }

    /* пушка */
    bool ready = s_charge >= CHARGE;
    if (ready) {
        ar_alpha(0.35f + 0.25f * sinf(s_time * 8));
        ar_disc(AR_C, AR_C, 45, 0x9FE8FF);
        ar_alpha(1);
    }
    if (ready) ar_ring(AR_C, AR_C, 38, 5, 0xFFFFFF);
    else if (s_charge) ar_arc(AR_C, AR_C, 38, 5, -AR_PI / 2, -AR_PI / 2 + 2 * AR_PI * s_charge / CHARGE, 0x40C8FF);
    if (s_hurt <= 0 || fmodf(s_hurt, 0.2f) < 0.1f) {
        float c = cosf(s_aim), s = sinf(s_aim), l = 38 - fmaxf(0, s_recoil);
        ar_disc(AR_C, AR_C, TURRET_R, 0x2B3646);
        ar_disc(AR_C, AR_C, TURRET_R - 4, 0x55688A);
        ar_line(AR_C, AR_C, AR_C + l * c, AR_C + l * s, 15, 0x1C2430);
        ar_line(AR_C, AR_C, AR_C + l * c, AR_C + l * s, 9, 0xC2D2EA);
        ar_disc(AR_C, AR_C, 11, ready ? 0xFFFFFF : 0xFFD60A);
    }
    ar_alpha(0.85f);
    ar_hud(30, s_lives);
    ar_alpha(1);
}

static void art(float x, float y, float t)
{
    slime(x, y + 14, 58, 0x4CD964, t * 5, false, sinf(t), 0.3f);
    slime(x - 64, y + 50, 20, 0x3FC8FF, t * 6 + 1, false, 0.7f, -0.5f);
    slime(x + 64, y + 48, 23, 0xB45CFF, t * 5.5f + 2.4f, false, -0.7f, -0.5f);
}

extern const ar_cover_t cover_slimes;

const arc_game_t arc_slimes = {
    .name = "Слизни",
    .how = "Палец — куда стрелять.\nСтреляй и по бонусам.\nКольцо полное — жми на пушку!",
    .key = "arc_slimes", .color = 0x4CD964,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_slimes,
};
