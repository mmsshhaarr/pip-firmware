/*
 * «Воронка»: корабль летает по краю экрана и сам стреляет вглубь воронки,
 * откуда поднимаются враги. Палец показывает, где быть кораблю. Кристаллы
 * с буквой усиливают пушку, каждая четвёртая волна — матка в центре.
 *
 * Глубина z: 0 — край экрана, 1 — дно воронки; радиус растёт к краю быстрее,
 * отсюда ощущение полёта.
 */
#include "arcade.h"

#define N_EN    22
#define N_SHOT  26
#define N_FOE   16
#define N_GEM   4
#define N_LINE  22
#define RIM     192.0f
#define SHIP_V  6.2f
#define REACH   0.72f                /* глубже пули не долетают: врагов видно, пока они поднимаются */

enum { E_DRONE, E_SWIRL, E_GUN, E_CRAWL, E_ROCK, E_QUEEN };
enum { G_TWIN, G_FAST, G_SHIELD, G_LIFE, G_KINDS };

typedef struct { float a, z, va, vz, hp, t, hit; int kind; bool on; } en_t;
typedef struct { float a, z, v; bool on; } shot_t;

typedef struct {
    en_t en[N_EN];
    shot_t shot[N_SHOT], foe[N_FOE];
    struct { float a, z; int kind; bool on; } gem[N_GEM];
    float star_a[N_LINE], star_z[N_LINE];
    float a, want, fire, twin, fast, shield, safe, spawn_t, wave_t, time, lean, base_a;
    int lives, wave, left, chain, mult, form;
    bool queen;
} st_t;
static st_t *g;

static const uint32_t COL[] = { 0x4CD964, 0xFF4FD8, 0xFF9F0A, 0xFF3B5A, 0x8E98AC, 0xB45CFF };
static const uint32_t GEM_C[] = { 0x40C8FF, 0xFFD60A, 0x30D158, 0xFF4D6A };
static const char *const GEM_S[] = { "2", "Т", "Щ", PIP_SYMBOL_HEART };
static const char *const GEM_N[] = { "Двойной!", "Турбо!", "Щит!", "+ жизнь" };

static float rad(float z) { return z >= 1 ? 12 : 12 + (RIM - 12) * (1 - z) * (1 - z); }
static float size(float z) { return 0.16f + 0.84f * (1 - z) * (1 - z * 0.6f); }

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->lives = 3;
    g->a = g->want = AR_PI / 2;
    g->wave_t = 0.6f;
    for (int i = 0; i < N_LINE; i++) {
        g->star_a[i] = ar_rnd(0, 6.28f);
        g->star_z[i] = ar_rnd(0, 1);
    }
    ar_bg_begin();
    ar_bg_radial(0x05030C, 0x1C1440);
    for (int i = 1; i < 7; i++) ar_ring(AR_C, AR_C, rad(1 - i / 6.5f), 1.2f + i * 0.2f, ar_mix(0x1A1440, 0x4A3CA0, i / 7.0f));
    for (int i = 0; i < 16; i++) {
        float a = i * AR_PI / 8;
        ar_line(AR_C + 20 * cosf(a), AR_C + 20 * sinf(a), AR_C + 226 * cosf(a), AR_C + 226 * sinf(a), 1.2f, 0x2A2060);
    }
    ar_disc(AR_C, AR_C, 13, 0x000000);
    ar_ring(AR_C, AR_C, 13, 2, 0x6A58D8);
    ar_bg_end();
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_UP) return;
    x -= AR_C;
    y -= AR_C;
    if (x * x + y * y > 30 * 30) g->want = atan2f(y, x);
}

static en_t *spawn(int kind, float a, float z)
{
    for (int i = 0; i < N_EN; i++) {
        if (g->en[i].on) continue;
        float q = 1 + fminf(g->wave * 0.05f, 0.8f);
        en_t e = { .a = a, .z = z, .kind = kind, .hp = 1, .on = true };
        switch (kind) {
        case E_DRONE: e.vz = 0.30f * q; break;
        case E_SWIRL: e.vz = 0.27f * q; e.va = (ar_irnd(2) ? 1 : -1) * 1.6f; break;
        case E_GUN:   e.vz = 0.22f * q; e.va = (ar_irnd(2) ? 1 : -1) * 0.5f; e.hp = 3; break;
        case E_CRAWL: e.vz = 0.34f * q; e.hp = 2; break;
        case E_ROCK:  e.vz = 0.20f * q; e.hp = 7; break;
        case E_QUEEN: e.vz = 0.12f; e.va = 0.5f; e.hp = 26 + g->wave * 3; break;
        }
        g->en[i] = e;
        return &g->en[i];
    }
    return NULL;
}

static void next_wave(void)
{
    char b[32];
    g->wave++;
    g->queen = g->wave % 4 == 0;
    g->left = 12 + (g->wave < 12 ? g->wave * 3 : 36);
    g->spawn_t = 0.7f;
    g->form = 0;
    snprintf(b, sizeof(b), "Волна %d", g->wave);
    ar_title(g->queen ? "Матка!" : b, g->queen ? 0xB45CFF : 0xFFFFFF);
    ar_beep2(500, 750, 80);
    if (g->queen) {
        spawn(E_QUEEN, ar_rnd(0, 6.28f), 1);
        g->left /= 3;
    }
}

static void polar(float a, float z, float *x, float *y)
{
    float r = rad(z);
    *x = AR_C + r * cosf(a);
    *y = AR_C + r * sinf(a);
}

static void hurt_ship(void)
{
    float x, y;
    if (g->safe > 0) return;
    polar(g->a, 0, &x, &y);
    g->safe = 1.6f;
    g->chain = 0;
    if (g->shield > 0) {
        g->shield = 0;
        ar_burst(x, y, 14, 0x30D158, 260);
        ar_beep2(600, 400, 60);
        return;
    }
    g->lives--;
    g->twin = g->fast = 0;
    ar_burst(x, y, 30, 0xFFB020, 320);
    ar_shake(12);
    ar_beep2(240, 120, 110);
    for (int i = 0; i < N_FOE; i++) g->foe[i].on = false;
    if (g->lives <= 0) ar_over();
}

static void kill(en_t *e)
{
    static const int PTS[] = { 10, 20, 40, 30, 50, 500 };
    float x, y;
    polar(e->a, e->z, &x, &y);
    e->on = false;
    g->chain++;
    int m = 1 + g->chain / 15;
    if (m > 5) m = 5;
    ar_score += PTS[e->kind] * m;
    ar_burst(x, y, e->kind == E_QUEEN ? 40 : 4 + (int)(8 * size(e->z)), COL[e->kind], e->kind == E_QUEEN ? 340 : 210);
    ar_beep(360 + ar_irnd(140), 22);
    if (g->chain % 15 == 0 && m <= 5 && g->chain <= 60) {
        char b[24];
        snprintf(b, sizeof(b), "Очки x%d", m);
        ar_pop(AR_C, AR_C - 40, 0xFFD60A, b);
    }
    if (e->kind == E_QUEEN) {
        ar_shake(14);
        ar_jingle(true);
        g->queen = false;
    }
    if (e->kind == E_QUEEN || ar_irnd(100) < (e->kind == E_GUN || e->kind == E_ROCK ? 30 : 6)) {
        for (int i = 0; i < N_GEM; i++) {
            if (g->gem[i].on) continue;
            int k = e->kind == E_QUEEN ? G_LIFE : ar_irnd(3);
            g->gem[i].a = e->a;
            g->gem[i].z = e->z;
            g->gem[i].kind = k;
            g->gem[i].on = true;
            break;
        }
    }
}

static void shoot(float a)
{
    for (int i = 0; i < N_SHOT; i++) {
        if (g->shot[i].on) continue;
        g->shot[i] = (shot_t){ a, 0.03f, 1.75f, true };
        return;
    }
}

static void foe_shot(float a, float z)
{
    for (int i = 0; i < N_FOE; i++) {
        if (g->foe[i].on) continue;
        g->foe[i] = (shot_t){ a, z, 0.42f + fminf(g->wave * 0.02f, 0.25f), true };
        return;
    }
}

static void step(float dt)
{
    g->time += dt;
    if (g->twin > 0) g->twin -= dt;
    if (g->fast > 0) g->fast -= dt;
    if (g->shield > 0) g->shield -= dt;
    if (g->safe > 0) g->safe -= dt;
    float d = ar_wrap(g->want - g->a), mv = ar_clamp(d, -SHIP_V * dt, SHIP_V * dt);
    g->a = ar_wrap(g->a + mv);
    g->lean += (ar_clamp(mv / dt * 0.1f, -0.5f, 0.5f) - g->lean) * fminf(1, dt * 12);

    for (int i = 0; i < N_LINE; i++) {
        g->star_z[i] -= dt * (0.25f + 0.5f * (1 - g->star_z[i]));
        if (g->star_z[i] < -0.1f) {
            g->star_z[i] = 1;
            g->star_a[i] = ar_rnd(0, 6.28f);
        }
    }

    g->fire -= dt;
    if (g->fire <= 0) {
        g->fire = g->fast > 0 ? 0.08f : 0.14f;
        if (g->twin > 0) {
            shoot(g->a - 0.09f);
            shoot(g->a + 0.09f);
        } else {
            shoot(g->a);
        }
    }

    int alive = 0;
    for (int i = 0; i < N_EN; i++) alive += g->en[i].on;
    if (g->wave_t > 0) {
        g->wave_t -= dt;
        if (g->wave_t <= 0) next_wave();
    } else if (g->left > 0) {
        g->spawn_t -= dt;
        if (g->spawn_t <= 0 && alive < N_EN - 3) {
            /* враги идут строем: цепочкой, веером или поодиночке */
            if (g->form <= 0) {
                g->form = 3 + ar_irnd(3);
                g->base_a = ar_rnd(-3.1f, 3.1f);
            }
            int w = g->wave, r = ar_irnd(100), k = E_DRONE;
            if (w >= 2 && r < 34) k = E_SWIRL;
            else if (w >= 3 && r < 46) k = E_GUN;
            else if (w >= 5 && r < 58) k = E_CRAWL;
            else if (w >= 2 && r < 64) k = E_ROCK;
            spawn(k, g->base_a + g->form * 0.42f, 1);
            g->form--;
            g->left--;
            g->spawn_t = (g->form > 0 ? 0.24f : 1.0f) * fmaxf(0.45f, 1.1f - w * 0.045f);
        }
    } else if (!alive) {
        int bonus = 50 * g->wave;
        char b[32];
        snprintf(b, sizeof(b), "Чисто! +%d", bonus);
        ar_score += bonus;
        ar_title(b, 0x4CD964);
        g->wave_t = 1.5f;
    }

    for (int i = 0; i < N_EN; i++) {
        en_t *e = &g->en[i];
        if (!e->on) continue;
        if (e->hit > 0) e->hit -= dt;
        e->t += dt;
        e->a = ar_wrap(e->a + e->va * dt);
        if (e->kind == E_QUEEN) {
            if (e->z > 0.5f) e->z -= e->vz * 1.6f * dt;
            if (e->t > 1.7f) {
                e->t = 0;
                e->va = -e->va * 1.02f;
                for (int q = -1; q <= 1; q++) foe_shot(e->a + q * 0.55f, e->z);
                if (ar_irnd(2)) spawn(E_SWIRL, e->a, e->z);
            }
            continue;
        }
        if (e->kind == E_GUN && e->z < 0.55f && e->hp > 0) {      /* висит и стреляет */
            e->z = 0.55f;
            if (e->t > 1.9f) {
                e->t = 0;
                foe_shot(e->a, e->z);
            }
            continue;
        }
        if (e->kind == E_CRAWL && e->z <= 0.001f) {              /* ползёт по краю к кораблю */
            e->z = 0;
            float to = ar_wrap(g->a - e->a);
            e->va = ar_clamp(to * 3, -1.15f, 1.15f);
            if (e->t > 100) e->t = 0;
            e->hp -= dt * 0.45f;                                  /* и сам выдыхается */
            if (e->hp <= 0) {
                e->on = false;
                continue;
            }
        } else {
            e->z -= e->vz * dt * (0.6f + 0.8f * (1 - e->z));
        }
        if (e->z < 0.09f && e->z > -0.08f && fabsf(ar_wrap(e->a - g->a)) < (e->kind == E_ROCK ? 0.22f : 0.17f)) {
            bool was = g->safe <= 0;
            hurt_ship();
            if (g->lives <= 0) return;
            if (was) e->on = false;
            continue;
        }
        if (e->z < -0.12f) {
            e->on = false;
            g->chain = 0;
        }
    }
    for (int i = 0; i < N_SHOT; i++) {
        shot_t *s = &g->shot[i];
        if (!s->on) continue;
        float z0 = s->z;
        s->z += s->v * dt;
        if (s->z > REACH) s->on = false;
        for (int k = 0; k < N_EN && s->on; k++) {
            en_t *e = &g->en[k];
            if (!e->on || e->z < z0 - 0.05f || e->z > s->z + 0.05f) continue;
            float r = rad(e->z), w = (e->kind == E_QUEEN ? 46 : e->kind == E_ROCK ? 24 : 21) * size(e->z) + 7;
            if (fabsf(ar_wrap(e->a - s->a)) * r > w) continue;
            s->on = false;
            e->hp -= 1;
            e->hit = 0.08f;
            if (e->hp <= 0) kill(e);
        }
    }
    for (int i = 0; i < N_FOE; i++) {
        shot_t *s = &g->foe[i];
        if (!s->on) continue;
        s->z -= s->v * dt;
        if (s->z < 0.05f && s->z > -0.06f && fabsf(ar_wrap(s->a - g->a)) < 0.12f) {
            s->on = false;
            hurt_ship();
            if (g->lives <= 0) return;
        }
        if (s->z < -0.12f) s->on = false;
    }
    for (int i = 0; i < N_GEM; i++) {
        if (!g->gem[i].on) continue;
        g->gem[i].z -= 0.33f * dt;
        if (g->gem[i].z < 0.02f) g->gem[i].z = fmaxf(g->gem[i].z, -0.02f) - 0.03f * dt;
        if (g->gem[i].z < 0.1f && fabsf(ar_wrap(g->gem[i].a - g->a)) < 0.2f) {
            int k = g->gem[i].kind;
            g->gem[i].on = false;
            if (k == G_TWIN) g->twin = 9;
            else if (k == G_FAST) g->fast = 9;
            else if (k == G_SHIELD) g->shield = 12;
            else if (g->lives < 5) g->lives++;
            ar_pop(AR_C + 130 * cosf(g->a), AR_C + 130 * sinf(g->a), GEM_C[k], GEM_N[k]);
            ar_beep2(880, 1320, 45);
        } else if (g->gem[i].z < -0.0205f) {
            g->gem[i].on = false;
        }
    }
}

/* Точка в осях «вдоль радиуса наружу / вбок» вокруг (x, y) */
static void tri(float x, float y, float a, const float *uv, int n, float k, uint32_t c)
{
    float p[12], ca = cosf(a), sa = sinf(a);
    for (int i = 0; i < n; i++) {
        p[i * 2] = x + (uv[i * 2] * ca - uv[i * 2 + 1] * sa) * k;
        p[i * 2 + 1] = y + (uv[i * 2] * sa + uv[i * 2 + 1] * ca) * k;
    }
    ar_poly(p, n, c);
}

static void ship(float x, float y, float a, float k, float t)
{
    static const float body[] = { -20, 0, 10, -8, 14, 0, 10, 8 };
    static const float l[] = { -4, -2, 15, -21, 10, -3 }, r[] = { -4, 2, 15, 21, 10, 3 };
    float f = 6 + 3 * sinf(t * 50);
    ar_line(x + 14 * k * cosf(a), y + 14 * k * sinf(a), x + (14 + f) * k * cosf(a), y + (14 + f) * k * sinf(a), 7 * k, 0xFF9F0A);
    tri(x, y, a, l, 3, k, 0x3C7CF0);
    tri(x, y, a, r, 3, k, 0x3C7CF0);
    tri(x, y, a, body, 4, k, 0xEAF2FF);
    ar_disc(x - 3 * k * cosf(a), y - 3 * k * sinf(a), 4 * k, 0x40C8FF);
}

static void bug(float x, float y, float a, float k, int kind, float t, bool hit)
{
    uint32_t c = hit ? 0xFFFFFF : COL[kind], dk = ar_mix(c, 0, 0.45f);
    float ca = cosf(a), sa = sinf(a);
    if (k < 0.24f) {
        ar_disc(x, y, 14 * k + 1, c);
        return;
    }
    switch (kind) {
    case E_DRONE: {
        static const float w[] = { 16, 0, 0, 17, -10, 0, 0, -17 };
        tri(x, y, a, w, 4, k, dk);
        ar_disc(x, y, 10 * k, c);
        ar_disc(x + 4 * k * ca, y + 4 * k * sa, 4 * k, 0xFFFFFF);
        break;
    }
    case E_SWIRL:
        for (int i = 0; i < 3; i++) {
            float b = t * 7 + i * 2.094f;
            ar_line(x, y, x + 17 * k * cosf(b), y + 17 * k * sinf(b), 7 * k, dk);
            ar_disc(x + 17 * k * cosf(b), y + 17 * k * sinf(b), 4.5f * k, c);
        }
        ar_disc(x, y, 8 * k, 0xFFFFFF);
        break;
    case E_GUN: {
        static const float b[] = { 14, -15, 14, 15, -12, 12, -12, -12 };
        tri(x, y, a, b, 4, k, dk);
        ar_disc(x, y, 11 * k, c);
        ar_line(x, y, x + 19 * k * ca, y + 19 * k * sa, 7 * k, 0xFFF0C0);
        break;
    }
    case E_CRAWL:
        for (int i = -1; i <= 1; i++) {
            float s = 14 * k * sinf(t * 18 + i * 2);
            ar_line(x - sa * i * 9 * k, y + ca * i * 9 * k, x + ca * (13 + s * 0.2f) * k - sa * i * 17 * k, y + sa * (13 + s * 0.2f) * k + ca * i * 17 * k, 4 * k, dk);
        }
        ar_disc(x, y, 13 * k, c);
        ar_disc(x - sa * 5 * k, y + ca * 5 * k, 3.4f * k, 0xFFFFFF);
        ar_disc(x + sa * 5 * k, y - ca * 5 * k, 3.4f * k, 0xFFFFFF);
        break;
    case E_ROCK: {
        float p[14];
        for (int i = 0; i < 7; i++) {
            float b = t + i * 0.8976f, r = (18 + (i * 5 % 4) * 1.6f) * k;
            p[i * 2] = x + r * cosf(b);
            p[i * 2 + 1] = y + r * sinf(b);
        }
        ar_poly(p, 7, c);
        ar_disc(x + 5 * k * cosf(t), y + 5 * k * sinf(t), 5 * k, dk);
        ar_disc(x - 7 * k * cosf(t), y - 7 * k * sinf(t), 3.5f * k, dk);
        break;
    }
    default:
        for (int i = 0; i < 6; i++) {
            float b = t * 1.5f + i * 1.047f;
            ar_line(x, y, x + 44 * k * cosf(b), y + 44 * k * sinf(b), 11 * k, dk);
            ar_disc(x + 44 * k * cosf(b), y + 44 * k * sinf(b), 8 * k, 0xFF4FD8);
        }
        ar_disc(x, y, 30 * k, c);
        ar_disc(x, y, 18 * k, 0x2A0E48);
        ar_disc(x + 6 * k * ca, y + 6 * k * sa, 9 * k, 0xFFD60A);
        break;
    }
}

static void draw(void)
{
    float x, y, x2, y2;
    for (int i = 0; i < N_LINE; i++) {
        polar(g->star_a[i], g->star_z[i], &x, &y);
        polar(g->star_a[i], g->star_z[i] + 0.05f, &x2, &y2);
        if (g->star_z[i] < 0.95f) ar_line(x, y, x2, y2, 0.8f + 1.4f * (1 - g->star_z[i]), 0x8A80D8);
    }
    for (int i = 0; i < N_GEM; i++) {
        if (!g->gem[i].on) continue;
        polar(g->gem[i].a, g->gem[i].z, &x, &y);
        float k = size(g->gem[i].z);
        ar_disc(x, y, 16 * k, 0xFFFFFF);
        ar_disc(x, y, 14 * k, GEM_C[g->gem[i].kind]);
        if (k > 0.65f) ar_text(x, y, &pip_font_20, 0xFFFFFF, GEM_S[g->gem[i].kind]);
    }
    for (int i = 0; i < N_EN; i++) {
        const en_t *e = &g->en[i];
        if (!e->on) continue;
        polar(e->a, fmaxf(e->z, -0.12f), &x, &y);
        bug(x, y, e->a, size(e->z), e->kind, g->time + i, e->hit > 0);
    }
    for (int i = 0; i < N_SHOT; i++) {
        const shot_t *s = &g->shot[i];
        if (!s->on) continue;
        polar(s->a, s->z, &x, &y);
        polar(s->a, s->z + 0.07f, &x2, &y2);
        ar_line(x, y, x2, y2, 5 * size(s->z) + 1, g->twin > 0 ? 0x7FE0FF : 0xFFF36A);
    }
    for (int i = 0; i < N_FOE; i++) {
        const shot_t *s = &g->foe[i];
        if (!s->on) continue;
        polar(s->a, s->z, &x, &y);
        ar_disc(x, y, 9 * size(s->z) + 1, 0xFF3B3B);
        ar_disc(x, y, 5 * size(s->z), 0xFFE0A0);
    }
    if (g->safe <= 0 || fmodf(g->safe, 0.2f) < 0.12f) {
        polar(g->a, 0, &x, &y);
        ship(x, y, g->a + g->lean, 1, g->time);
        if (g->shield > 0 && (g->shield > 2.5f || fmodf(g->shield, 0.3f) < 0.18f)) ar_ring(x, y, 27, 3, 0x30D158);
    }
    char b[16];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C, 28, &pip_font_20, 0xFFFFFF, b);
    for (int i = 0; i < g->lives; i++) ar_text(AR_C + (i - (g->lives - 1) / 2.0f) * 21, 440, &pip_font_20, 0xFF4D6A, PIP_SYMBOL_HEART);
}

static void art(float x, float y, float t)
{
    for (int i = 1; i < 5; i++) ar_ring(x, y, 104 * (i / 5.0f) * (i / 5.0f) + 12 * (i / 5.0f), 2, ar_mix(0x2A2060, 0x7A68F0, i / 5.0f));
    for (int i = 0; i < 8; i++) {
        float a = i * AR_PI / 4;
        ar_line(x + 10 * cosf(a), y + 10 * sinf(a), x + 100 * cosf(a), y + 100 * sinf(a), 1.3f, 0x3A2E88);
    }
    for (int i = 0; i < 3; i++) {
        float p = fmodf(t * 0.45f + i / 3.0f, 1), a = i * 2.2f + t * 0.4f;
        bug(x + 84 * p * p * cosf(a), y + 84 * p * p * sinf(a), a, 0.2f + 0.8f * p * p, i, t, false);
    }
    float a = AR_PI / 2 + 0.7f * sinf(t * 1.3f);
    for (int i = 0; i < 3; i++) {
        float r = 70 * (1 - fmodf(t * 1.6f + i / 3.0f, 1));
        ar_disc(x + r * cosf(a), y + r * sinf(a), 1.5f + r * 0.03f, 0xFFF36A);
    }
    ship(x + 84 * cosf(a), y + 84 * sinf(a), a, 0.95f, t);
}

extern const ar_cover_t cover_warp;

const arc_game_t arc_warp = {
    .name = "Воронка",
    .how = "Палец ведёт корабль по краю,\nон стреляет сам.\nЛови кристаллы с буквами!",
    .key = "arc_warp", .color = 0x7A68F0,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_warp,
};
