/*
 * «Метеориты»: веди пальцем — корабль повторяет движение и сам стреляет по
 * ближайшей цели. Камни раскалываются, из них сыплются кристаллы: каждый
 * поднимает множитель очков. Улетевшее за край возвращается с другой стороны.
 */
#include "arcade.h"

#define N_ROCK 40
#define N_BUL  28
#define N_GEM  26
#define N_FOE  10
#define FIELD  222.0f

enum { P_TRIPLE, P_RAPID, P_SHIELD, P_MAGNET, P_KINDS };

typedef struct { float x, y, vx, vy, a, w, hit; int size, hp, look; bool on; } rock_t;
typedef struct { float x, y, vx, vy, t; bool on; } bul_t;
typedef struct { float x, y, vx, vy, t; int kind; bool on; } gem_t;     /* kind: -1 кристалл, иначе усиление */

typedef struct {
    rock_t rock[N_ROCK];
    bul_t bul[N_BUL], foe[N_FOE];
    gem_t gem[N_GEM];
    float x, y, tx, ty, aim, fire, lx, ly, safe, pow[P_KINDS], time, wave_t, glow;
    float ux, uy, uvx, u_t, u_fire, uhit;
    int lives, wave, mult, uhp;
    bool drag, ufo;
} st_t;
static st_t *g;

static const float RR[4] = { 0, 14, 23, 36 };
static const uint32_t P_C[] = { 0x40C8FF, 0xFFD60A, 0x30D158, 0xFF4FD8 };
static const char *const P_S[] = { "3", "Т", "Щ", "М" };
static const char *const P_N[] = { "Тройной!", "Турбо!", "Щит!", "Магнит!" };

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->x = g->y = g->tx = g->ty = AR_C;
    g->aim = -AR_PI / 2;
    g->lives = 3;
    g->mult = 1;
    g->wave_t = 0.5f;
    ar_bg_begin();
    ar_bg_radial(0x0E1A3A, 0x03050F);
    for (int i = 0; i < 12; i++) {
        ar_alpha(0.07f);
        ar_disc(300 + ar_rnd(-70, 60), 170 + ar_rnd(-60, 60), ar_rnd(30, 70), i % 2 ? 0x8040D0 : 0x3060E0);
    }
    ar_alpha(1);
    for (int i = 0; i < 90; i++) {
        float a = ar_rnd(0, 6.28f), r = 230 * sqrtf(ar_rnd(0, 1));
        ar_disc(AR_C + r * cosf(a), AR_C + r * sinf(a), ar_rnd(0.5f, 1.6f), i % 7 ? 0x8A98C8 : 0xFFE8B0);
    }
    ar_ring(AR_C, AR_C, 230, 3, 0x24366E);
    ar_bg_end();
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_MOVE && g->drag) {
        g->tx += (x - g->lx) * 1.5f;
        g->ty += (y - g->ly) * 1.5f;
        float dx = g->tx - AR_C, dy = g->ty - AR_C, l = sqrtf(dx * dx + dy * dy);
        if (l > 205) {
            g->tx = AR_C + dx / l * 205;
            g->ty = AR_C + dy / l * 205;
        }
    }
    g->lx = x;
    g->ly = y;
    g->drag = ev != AR_UP;
}

static void add_rock(float x, float y, float dir, int size)
{
    for (int i = 0; i < N_ROCK; i++) {
        if (g->rock[i].on) continue;
        float v = (size == 3 ? ar_rnd(42, 72) : size == 2 ? ar_rnd(64, 112) : ar_rnd(95, 155)) * (1 + fminf(g->wave * 0.07f, 1.0f));
        g->rock[i] = (rock_t){ x, y, v * cosf(dir), v * sinf(dir), ar_rnd(0, 6), ar_rnd(-1.6f, 1.6f), 0,
                               size, size == 3 ? 3 : size == 2 ? 2 : 1, ar_irnd(100), true };
        return;
    }
}

static void add_gem(float x, float y, int kind)
{
    for (int i = 0; i < N_GEM; i++) {
        if (g->gem[i].on) continue;
        float a = ar_rnd(0, 6.28f), v = ar_rnd(20, 70);
        g->gem[i] = (gem_t){ x, y, v * cosf(a), v * sinf(a), kind < 0 ? 5 : 9, kind, true };
        return;
    }
}

static void next_wave(void)
{
    char b[32];
    g->wave++;
    int n = 3 + (g->wave < 9 ? g->wave : 9);
    for (int i = 0; i < n; i++) {
        float a = ar_rnd(0, 6.28f);
        add_rock(AR_C + (FIELD + 40) * cosf(a), AR_C + (FIELD + 40) * sinf(a), a + AR_PI + ar_rnd(-0.6f, 0.6f), 3);
    }
    g->ufo = false;
    g->u_t = g->wave >= 2 ? ar_rnd(4, 9) : 999;
    snprintf(b, sizeof(b), "Волна %d", g->wave);
    ar_title(b, 0xFFFFFF);
    ar_beep2(500, 750, 80);
}

static void hurt(void)
{
    if (g->safe > 0) return;
    g->safe = 2;
    if (g->pow[P_SHIELD] > 0) {
        g->pow[P_SHIELD] = 0;
        ar_burst(g->x, g->y, 16, 0x30D158, 260);
        ar_beep2(600, 400, 60);
        return;
    }
    g->lives--;
    g->mult = 1 + g->mult / 2;
    ar_burst(g->x, g->y, 34, 0xFFB020, 330);
    ar_shake(12);
    ar_beep2(240, 120, 110);
    if (g->lives <= 0) ar_over();
}

static void blast(rock_t *r)
{
    static const int PTS[4] = { 0, 5, 3, 2 };
    r->on = false;
    ar_score += PTS[r->size] * g->mult;
    ar_burst(r->x, r->y, 4 + r->size * 3, 0xB8A890, 120 + r->size * 50);
    ar_beep(r->size == 3 ? 150 : r->size == 2 ? 210 : 290, 30);
    if (r->size > 1) {
        float a = atan2f(r->vy, r->vx);
        add_rock(r->x, r->y, a + ar_rnd(0.4f, 1.1f), r->size - 1);
        add_rock(r->x, r->y, a - ar_rnd(0.4f, 1.1f), r->size - 1);
        if (r->size == 2) add_gem(r->x, r->y, -1);
    } else {
        add_gem(r->x, r->y, ar_irnd(100) < 7 ? ar_irnd(P_KINDS) : -1);
    }
}

/* Улетел за круг — вернулся с противоположной стороны */
static void wrap(float *x, float *y, float vx, float vy, float m)
{
    float dx = *x - AR_C, dy = *y - AR_C, lim = FIELD + 12 + m;
    if (dx * dx + dy * dy < lim * lim || dx * vx + dy * vy < 0) return;
    float l = sqrtf(dx * dx + dy * dy);
    *x = AR_C - dx / l * (lim - 1);
    *y = AR_C - dy / l * (lim - 1);
}

static void shoot(float a)
{
    for (int i = 0; i < N_BUL; i++) {
        if (g->bul[i].on) continue;
        float c = cosf(a), s = sinf(a);
        g->bul[i] = (bul_t){ g->x + 18 * c, g->y + 18 * s, 520 * c, 520 * s, 0.6f, true };
        return;
    }
}

static void step(float dt)
{
    g->time += dt;
    if (g->safe > 0) g->safe -= dt;
    if (g->glow > 0) g->glow -= dt * 3;
    for (int i = 0; i < P_KINDS; i++) if (g->pow[i] > 0) g->pow[i] -= dt;
    g->x += (g->tx - g->x) * fminf(1, dt * 16);
    g->y += (g->ty - g->y) * fminf(1, dt * 16);

    /* цель: ближайший камень или тарелка */
    float best = 1e9f, tx = 0, ty = 0, tv = 0, tw = 0;
    int alive = 0;
    for (int i = 0; i < N_ROCK; i++) {
        const rock_t *r = &g->rock[i];
        if (!r->on) continue;
        alive++;
        float dx = r->x - g->x, dy = r->y - g->y, d = sqrtf(dx * dx + dy * dy) - RR[r->size];
        float cx = r->x - AR_C, cy = r->y - AR_C;
        if (d < best && cx * cx + cy * cy < 235 * 235) { best = d; tx = r->x; ty = r->y; tv = r->vx; tw = r->vy; }
    }
    if (g->ufo) {
        float dx = g->ux - g->x, dy = g->uy - g->y, d = sqrtf(dx * dx + dy * dy) - 40;
        if (d < best) { best = d; tx = g->ux; ty = g->uy; tv = g->uvx; tw = 0; }
    }
    g->fire -= dt;
    if (best < 1e8f) {
        float lead = (best + 20) / 520;
        float want = atan2f(ty + tw * lead - g->y, tx + tv * lead - g->x);
        g->aim = ar_wrap(g->aim + ar_clamp(ar_wrap(want - g->aim), -11 * dt, 11 * dt));
        if (g->fire <= 0 && fabsf(ar_wrap(want - g->aim)) < 0.25f) {
            g->fire = g->pow[P_RAPID] > 0 ? 0.11f : 0.21f;
            shoot(g->aim);
            if (g->pow[P_TRIPLE] > 0) {
                shoot(g->aim + 0.2f);
                shoot(g->aim - 0.2f);
            }
        }
    }

    if (g->wave_t > 0) {
        g->wave_t -= dt;
        if (g->wave_t <= 0) next_wave();
    } else if (!alive && !g->ufo) {
        int bonus = 25 * g->wave;
        char b[32];
        ar_score += bonus;
        snprintf(b, sizeof(b), "Чисто! +%d", bonus);
        ar_title(b, 0x4CD964);
        g->wave_t = 1.6f;
    }

    /* тарелка пролетает поперёк и стреляет в корабль */
    if (!g->ufo) {
        g->u_t -= dt;
        if (g->u_t <= 0 && g->wave_t <= 0) {
            bool left = ar_irnd(2);
            g->ufo = true;
            g->ux = left ? -20 : AR_W + 20;
            g->uy = ar_rnd(150, 316);
            g->uvx = (left ? 1 : -1) * (72 + g->wave * 5);
            g->uhp = 4 + g->wave / 3;
            g->u_fire = 1.2f;
            ar_beep2(900, 1100, 60);
        }
    } else {
        g->ux += g->uvx * dt;
        g->uy += 40 * sinf(g->time * 2.5f) * dt;
        if (g->uhit > 0) g->uhit -= dt;
        g->u_fire -= dt;
        if (g->u_fire <= 0) {
            g->u_fire = fmaxf(0.8f, 1.7f - g->wave * 0.06f);
            for (int i = 0; i < N_FOE; i++) {
                if (g->foe[i].on) continue;
                float a = atan2f(g->y - g->uy, g->x - g->ux) + ar_rnd(-0.2f, 0.2f);
                g->foe[i] = (bul_t){ g->ux, g->uy, 165 * cosf(a), 165 * sinf(a), 3, true };
                break;
            }
        }
        if (g->ux < -30 || g->ux > AR_W + 30) {
            g->ufo = false;
            g->u_t = ar_rnd(5, 9);
        }
    }

    for (int i = 0; i < N_ROCK; i++) {
        rock_t *r = &g->rock[i];
        if (!r->on) continue;
        r->x += r->vx * dt;
        r->y += r->vy * dt;
        r->a += r->w * dt;
        if (r->hit > 0) r->hit -= dt;
        wrap(&r->x, &r->y, r->vx, r->vy, RR[r->size]);
        float dx = r->x - g->x, dy = r->y - g->y, l = RR[r->size] * 0.88f + 9;
        if (g->safe <= 0 && dx * dx + dy * dy < l * l) {
            hurt();
            if (g->lives <= 0) return;
            blast(r);
        }
    }
    for (int i = 0; i < N_BUL; i++) {
        bul_t *b = &g->bul[i];
        if (!b->on) continue;
        b->t -= dt;
        if (b->t <= 0) b->on = false;
        /* шаг пули длиннее мелкого камня — проверяем в две точки */
        for (int s = 0; s < 2 && b->on; s++) {
            b->x += b->vx * dt / 2;
            b->y += b->vy * dt / 2;
            for (int k = 0; k < N_ROCK; k++) {
                rock_t *r = &g->rock[k];
                float dx = r->x - b->x, dy = r->y - b->y, l = RR[r->size] + 3;
                if (!r->on || dx * dx + dy * dy > l * l) continue;
                b->on = false;
                r->hit = 0.07f;
                r->vx += b->vx * 0.02f;
                r->vy += b->vy * 0.02f;
                if (--r->hp <= 0) blast(r);
                break;
            }
            float dx = g->ux - b->x, dy = g->uy - b->y;
            if (b->on && g->ufo && dx * dx + dy * dy < 24 * 24) {
                b->on = false;
                g->uhit = 0.07f;
                if (--g->uhp <= 0) {
                    g->ufo = false;
                    g->u_t = ar_rnd(6, 11);
                    ar_score += 25 * g->mult;
                    ar_burst(g->ux, g->uy, 26, 0xB45CFF, 300);
                    ar_beep2(700, 350, 70);
                    add_gem(g->ux, g->uy, ar_irnd(P_KINDS));
                    for (int q = 0; q < 3; q++) add_gem(g->ux, g->uy, -1);
                }
            }
        }
    }
    for (int i = 0; i < N_FOE; i++) {
        bul_t *b = &g->foe[i];
        if (!b->on) continue;
        b->x += b->vx * dt;
        b->y += b->vy * dt;
        b->t -= dt;
        float dx = b->x - g->x, dy = b->y - g->y;
        if (b->t <= 0) b->on = false;
        if (g->safe <= 0 && dx * dx + dy * dy < 13 * 13) {
            b->on = false;
            hurt();
            if (g->lives <= 0) return;
        }
    }
    for (int i = 0; i < N_GEM; i++) {
        gem_t *m = &g->gem[i];
        if (!m->on) continue;
        m->t -= dt;
        float dx = g->x - m->x, dy = g->y - m->y, d = sqrtf(dx * dx + dy * dy) + 0.1f;
        float pull = g->pow[P_MAGNET] > 0 ? 400 : 74;
        if (d < pull) {
            m->vx += dx / d * 900 * dt;
            m->vy += dy / d * 900 * dt;
        }
        m->vx *= 1 - fminf(1, 2.2f * dt);
        m->vy *= 1 - fminf(1, 2.2f * dt);
        m->x += m->vx * dt;
        m->y += m->vy * dt;
        float cx = m->x - AR_C, cy = m->y - AR_C;
        if (cx * cx + cy * cy > 205 * 205) {
            m->vx -= cx * 3 * dt;
            m->vy -= cy * 3 * dt;
        }
        if (m->t <= 0) {
            m->on = false;
            continue;
        }
        if (d > 24) continue;
        m->on = false;
        if (m->kind < 0) {
            if (g->mult < 200) g->mult++;
            ar_score += 5;
            g->glow = 1;
            ar_beep(800 + (g->mult % 12) * 60, 18);
            if (g->mult % 25 == 0) {
                char b[24];
                snprintf(b, sizeof(b), "Очки x%d!", g->mult);
                ar_title(b, 0x5AF0C8);
                if (g->mult % 100 == 0 && g->lives < 5) {
                    g->lives++;
                    ar_pop(g->x, g->y - 30, 0xFF4D6A, "+ жизнь");
                }
            }
        } else {
            g->pow[m->kind] = m->kind == P_SHIELD ? 14 : 9;
            ar_pop(m->x, m->y, P_C[m->kind], P_N[m->kind]);
            ar_beep2(880, 1320, 45);
        }
    }
}

static void rock(float x, float y, float r, float a, int look, bool hit)
{
    static const uint32_t C[] = { 0x9A8672, 0x8A7F96, 0x7C8C98 };
    uint32_t c = hit ? 0xFFFFFF : C[look % 3];
    float p[18], q[18];
    for (int i = 0; i < 9; i++) {
        float b = a + i * 0.698f, k = 0.86f + ((look >> (i % 5)) & 1) * 0.14f;
        p[i * 2] = x + r * k * cosf(b);
        p[i * 2 + 1] = y + r * k * sinf(b);
        q[i * 2] = x - r * 0.07f + r * 0.84f * k * cosf(b);
        q[i * 2 + 1] = y - r * 0.09f + r * 0.84f * k * sinf(b);
    }
    ar_poly(p, 9, ar_mix(c, 0x000000, 0.45f));
    ar_poly(q, 9, c);
    uint32_t d = ar_mix(c, 0x000000, 0.28f);
    ar_disc(x + r * 0.35f * cosf(a), y + r * 0.35f * sinf(a), r * 0.2f, d);
    ar_disc(x + r * 0.45f * cosf(a + 2.2f), y + r * 0.45f * sinf(a + 2.2f), r * 0.14f, d);
    if (r > 20) ar_disc(x + r * 0.4f * cosf(a + 4.1f), y + r * 0.4f * sinf(a + 4.1f), r * 0.17f, d);
}

static void ship(float x, float y, float a, float k, float t)
{
    float c = cosf(a), s = sinf(a), f = 5 + 3 * sinf(t * 45);
#define P(u, v) x + ((u) * c - (v) * s) * k, y + ((u) * s + (v) * c) * k
    float l[] = { P(8, -3), P(-13, -16), P(-9, 0) }, r[] = { P(8, 3), P(-13, 16), P(-9, 0) };
    float b[] = { P(20, 0), P(-6, -8), P(-11, 0), P(-6, 8) };
#undef P
    ar_line(x - 10 * k * c, y - 10 * k * s, x - (12 + f) * k * c, y - (12 + f) * k * s, 7 * k, 0xFF9F0A);
    ar_poly(l, 3, 0xE8453C);
    ar_poly(r, 3, 0xE8453C);
    ar_poly(b, 4, 0xF0F4FF);
    ar_disc(x + 3 * k * c, y + 3 * k * s, 4 * k, 0x40C8FF);
}

static void crystal(float x, float y, float r, float t, uint32_t c)
{
    float w = r * (0.45f + 0.3f * fabsf(sinf(t * 3)));
    float p[] = { x, y - r, x + w, y, x, y + r, x - w, y }, q[] = { x, y - r, x, y + r, x - w, y };
    ar_poly(p, 4, c);
    ar_poly(q, 3, ar_mix(c, 0xFFFFFF, 0.55f));
}

static void saucer(float x, float y, float t, bool hit)
{
    ar_ellipse(x, y - 7, 13, 12, 0x9FE8FF);
    ar_ellipse(x - 4, y - 11, 4, 3.5f, 0xFFFFFF);
    ar_ellipse(x, y + 2, 28, 10, 0x4A2A78);
    ar_ellipse(x, y, 27, 9, hit ? 0xFFFFFF : 0xB45CFF);
    for (int i = -2; i <= 2; i++) ar_disc(x + i * 9, y + 1, 2.5f, ((int)(t * 8) + i) & 1 ? 0xFFD60A : 0x6A2AA8);
}

static void draw(void)
{
    for (int i = 0; i < N_GEM; i++) {
        const gem_t *m = &g->gem[i];
        if (!m->on || (m->t < 1.5f && fmodf(m->t, 0.24f) < 0.1f)) continue;
        if (m->kind < 0) {
            crystal(m->x, m->y, 9, g->time + i, 0x2EDCB0);
        } else {
            ar_disc(m->x, m->y, 16, 0xFFFFFF);
            ar_disc(m->x, m->y, 14, P_C[m->kind]);
            ar_text(m->x, m->y, &pip_font_20, 0xFFFFFF, P_S[m->kind]);
        }
    }
    for (int i = 0; i < N_ROCK; i++) {
        const rock_t *r = &g->rock[i];
        if (r->on) rock(r->x, r->y, RR[r->size], r->a, r->look, r->hit > 0);
    }
    if (g->ufo) saucer(g->ux, g->uy, g->time, g->uhit > 0);
    for (int i = 0; i < N_BUL; i++) {
        const bul_t *b = &g->bul[i];
        if (b->on) ar_line(b->x, b->y, b->x - b->vx * 0.022f, b->y - b->vy * 0.022f, 4, g->pow[P_RAPID] > 0 ? 0xFFB020 : 0xFFF36A);
    }
    for (int i = 0; i < N_FOE; i++) {
        const bul_t *b = &g->foe[i];
        if (!b->on) continue;
        ar_disc(b->x, b->y, 7, 0xFF3B3B);
        ar_disc(b->x, b->y, 3.5f, 0xFFE0A0);
    }
    if (g->safe <= 0 || fmodf(g->safe, 0.2f) < 0.12f) {
        if (g->pow[P_MAGNET] > 0) ar_ring(g->x, g->y, 30 + 4 * sinf(g->time * 8), 1.5f, 0xFF4FD8);
        ship(g->x, g->y, g->aim, 1, g->time);
        float sh = g->pow[P_SHIELD];
        if (sh > 0 && (sh > 2.5f || fmodf(sh, 0.3f) < 0.18f)) ar_ring(g->x, g->y, 25, 3, 0x30D158);
    }
    char b[24];
    ar_hud(30, g->lives);
    snprintf(b, sizeof(b), "x%d", g->mult);
    ar_text(AR_C, 436, g->glow > 0 ? &pip_font_28 : &pip_font_20, 0x5AF0C8, b);
}

static void art(float x, float y, float t)
{
    rock(x - 46, y - 40, 34, t * 0.6f, 13, false);
    rock(x + 58, y - 22, 20, -t, 22, false);
    rock(x + 22, y + 66, 14, t * 1.4f, 7, false);
    crystal(x - 58, y + 34 + 4 * sinf(t * 3), 11, t, 0x2EDCB0);
    crystal(x + 66, y + 34 + 4 * sinf(t * 3 + 2), 11, t + 1, 0x2EDCB0);
    float a = atan2f(-46, -46), p = fmodf(t * 2.2f, 1);
    ship(x + 6, y + 14, a, 1.35f, t);
    ar_line(x + 6 - 30 * p - 18, y + 14 - 30 * p - 18, x - 30 * p - 20, y + 8 - 30 * p - 20, 5, 0xFFF36A);
}

extern const ar_cover_t cover_rocks;

const arc_game_t arc_rocks = {
    .name = "Метеориты",
    .how = "Веди пальцем — корабль летит,\nстреляет сам. Кристаллы\nумножают очки!",
    .key = "arc_rocks", .color = 0x2EDCB0,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_rocks,
};
