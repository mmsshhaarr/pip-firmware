/*
 * «Салют»: на снежную деревню падают метеоры. Коснись неба — туда полетит
 * ракета и раскроется фейерверком; всё, что попало в огни, взрывается само и
 * цепляет соседей. За цепочки — множитель. Сгорели все домики — конец.
 */
#include "arcade.h"

#define N_HOUSE 4
#define N_MET   28
#define N_ROCK  8
#define N_BOOM  22
#define GROUND  392.0f
#define GUN_X   AR_C
#define GUN_Y   374.0f
#define CLIP    4                    /* ракет в запасе; каждая перезаряжается */

enum { M_PLAIN, M_SPLIT, M_FAST, M_BIG, M_GIFT };

typedef struct { float x, y, vx, vy, t, split; int kind, hp; bool on; } met_t;
typedef struct { float x, y, tx, ty, vx, vy; uint32_t c; bool on; } rocket_t;
typedef struct { float x, y, r, t; uint32_t c; int chain; bool on; } boom_t;

typedef struct {
    met_t met[N_MET];
    rocket_t rk[N_ROCK];
    boom_t boom[N_BOOM];
    float load, time, wave_t, spawn_t, recoil, wide, slow;
    bool alive[N_HOUSE];
    int clip, wave, left, houses, hue;
} st_t;
static st_t *g;

static const float HX[N_HOUSE] = { 92, 152, 314, 374 };

static void paint(void)
{
    ar_bg_begin();
    ar_bg_radial(0x1A2A5C, 0x070B20);
    for (int i = 0; i < 60; i++) ar_disc((i * 97) % 450 + 8, (i * 61) % 300 + 20, 0.6f + (i % 3) * 0.4f, 0x9AA8E0);
    ar_disc(120, 118, 25, 0xF4F0D8);
    ar_disc(130, 112, 22, 0x18264F);
    for (int i = 0; i < 9; i++) {        /* ёлки на холме */
        float x = 20 + i * 54, y = 372 + (i % 3) * 6, h = 34 + (i * 7) % 14;
        for (int k = 0; k < 3; k++) {
            float w = 15 - k * 3, b = y - k * h * 0.27f, p[6] = { x - w, b, x + w, b, x, b - h * 0.5f };
            ar_poly(p, 3, 0x163A4A);
        }
    }
    ar_ellipse(AR_C, 500, 330, 122, 0xDCE8F8);
    ar_ellipse(AR_C, 512, 330, 122, 0xF4F8FF);
    ar_bg_end();
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    for (int i = 0; i < N_HOUSE; i++) g->alive[i] = true;
    g->houses = N_HOUSE;
    g->clip = CLIP;
    g->wave_t = 0.4f;
    paint();
    return true;
}

static uint32_t next_color(void)
{
    static const uint32_t C[] = { 0xFF4D6A, 0xFFD60A, 0x40C8FF, 0x5BE86A, 0xFF7AF0, 0xFF9F0A };
    return C[g->hue++ % 6];
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev != AR_DOWN || g->clip <= 0) return;
    if (y > 350) y = 350;
    for (int i = 0; i < N_ROCK; i++) {
        rocket_t *r = &g->rk[i];
        if (r->on) continue;
        float dx = x - GUN_X, dy = y - GUN_Y, l = sqrtf(dx * dx + dy * dy) + 1;
        *r = (rocket_t){ GUN_X, GUN_Y, x, y, dx / l * 620, dy / l * 620, next_color(), true };
        g->clip--;
        g->recoil = 1;
        ar_beep(700, 22);
        return;
    }
}

static void boom(float x, float y, float r, uint32_t c, int chain)
{
    for (int i = 0; i < N_BOOM; i++) {
        if (g->boom[i].on) continue;
        g->boom[i] = (boom_t){ x, y, r, 0, c, chain, true };
        break;
    }
    ar_burst(x, y, 9, c, r * 4.5f);
}

static met_t *add(int kind, float x, float y, float vx, float vy)
{
    for (int i = 0; i < N_MET; i++) {
        if (g->met[i].on) continue;
        g->met[i] = (met_t){ x, y, vx, vy, ar_rnd(0, 6), kind == M_SPLIT ? ar_rnd(120, 210) : 1e9f, kind, kind == M_BIG ? 3 : 1, true };
        return &g->met[i];
    }
    return NULL;
}

/* Нацелить метеор: чаще в целый домик, иногда просто в поле */
static void aimed(int kind, float x, float y, float v)
{
    float tx = ar_rnd(80, 386);
    int h = ar_irnd(N_HOUSE);
    for (int k = 0; k < N_HOUSE && ar_irnd(5); k++, h = (h + 1) % N_HOUSE)
        if (g->alive[h]) { tx = HX[h]; break; }
    float dx = tx - x, dy = GROUND - y, l = sqrtf(dx * dx + dy * dy);
    add(kind, x, y, dx / l * v, dy / l * v);
}

static void next_wave(void)
{
    char b[32];
    g->wave++;
    g->left = 9 + (g->wave < 14 ? g->wave * 3 : 42);
    g->spawn_t = 0.6f;
    snprintf(b, sizeof(b), "Волна %d", g->wave);
    ar_title(b, 0xFFFFFF);
    ar_beep2(500, 750, 80);
}

static void destroy(met_t *m, int chain)
{
    static const int PTS[] = { 10, 20, 25, 40, 50 };
    char b[24];
    int k = chain < 10 ? chain : 10;
    m->on = false;
    ar_score += PTS[m->kind] * k;
    if (k > 1) {
        snprintf(b, sizeof(b), "x%d", k);
        ar_pop(m->x, m->y - 12, 0xFFD60A, b);
    }
    boom(m->x, m->y, m->kind == M_BIG ? 54 : 31, next_color(), chain + 1);
    ar_beep(260 + k * 70, 30);
    if (m->kind == M_GIFT) {
        int r = ar_irnd(3);
        if (r == 0) {
            for (int i = 0; i < N_HOUSE; i++) {
                if (g->alive[i]) continue;
                g->alive[i] = true;
                g->houses++;
                ar_title("Домик починен!", 0x5BE86A);
                return;
            }
            r = 1;
        }
        if (r == 1) {
            g->wide = 10;
            ar_title("Мега-салют!", 0xFF7AF0);
        } else {
            g->slow = 6;
            ar_title("Замедление!", 0x9FE8FF);
        }
        ar_beep2(880, 1320, 60);
    }
}

static void step(float dt)
{
    char b[32];
    g->time += dt;
    if (g->recoil > 0) g->recoil -= dt * 6;
    if (g->wide > 0) g->wide -= dt;
    if (g->slow > 0) g->slow -= dt;
    if (g->clip < CLIP) {
        g->load += dt;
        if (g->load > 0.55f) {
            g->load = 0;
            g->clip++;
        }
    }
    bool any = false;
    for (int i = 0; i < N_MET; i++) any |= g->met[i].on;
    if (g->wave_t > 0) {
        g->wave_t -= dt;
        if (g->wave_t <= 0) next_wave();
    } else if (g->left > 0) {
        g->spawn_t -= dt;
        if (g->spawn_t <= 0) {
            int w = g->wave, r = ar_irnd(100), k = M_PLAIN;
            if (r < 4 && w > 1) k = M_GIFT;
            else if (w >= 2 && r < 24) k = M_SPLIT;
            else if (w >= 3 && r < 38) k = M_FAST;
            else if (w >= 4 && r < 50) k = M_BIG;
            float v = 56 + fminf(w * 9, 110), x = ar_rnd(60, 406);
            if (k == M_FAST) v *= 1.75f;
            if (k == M_BIG) v *= 0.7f;
            float y = AR_C - sqrtf(fmaxf(0, 240 * 240 - (x - AR_C) * (x - AR_C)));
            if (k == M_GIFT) add(k, -20, ar_rnd(110, 190), 82, 0);
            else {
                aimed(k, x, y, v);
                /* залпом: рядом летит второй — повод для цепочки */
                if (ar_irnd(100) < 22 + w * 3 && g->left > 1) {
                    aimed(M_PLAIN, x + ar_rnd(-34, 34), y - 26, v);
                    g->left--;
                }
            }
            g->left--;
            g->spawn_t = ar_rnd(0.7f, 1.2f) * fmaxf(0.24f, 1.0f - w * 0.075f);
        }
    } else if (!any) {
        int bonus = 25 * g->houses * g->wave;
        ar_score += bonus;
        snprintf(b, sizeof(b), "Домиков %d: +%d", g->houses, bonus);
        ar_title(b, 0x5BE86A);
        ar_jingle(true);
        g->wave_t = 2.0f;
        if (g->wave % 3 == 0)            /* раз в три волны чинят один дом */
            for (int i = 0; i < N_HOUSE; i++) if (!g->alive[i]) {
                g->alive[i] = true;
                g->houses++;
                break;
            }
    }

    for (int i = 0; i < N_ROCK; i++) {
        rocket_t *r = &g->rk[i];
        if (!r->on) continue;
        r->x += r->vx * dt;
        r->y += r->vy * dt;
        if ((r->tx - r->x) * r->vx + (r->ty - r->y) * r->vy > 0) continue;
        r->on = false;
        boom(r->tx, r->ty, g->wide > 0 ? 72 : 47, r->c, 1);
        ar_beep(180, 40);
    }
    for (int i = 0; i < N_BOOM; i++) {
        boom_t *q = &g->boom[i];
        if (!q->on) continue;
        q->t += dt;
        if (q->t > 0.85f) {
            q->on = false;
            continue;
        }
        float r = q->r * fminf(1, q->t * 5);
        for (int k = 0; k < N_MET && q->t < 0.65f; k++) {
            met_t *m = &g->met[k];
            float dx = m->x - q->x, dy = m->y - q->y, l = r + (m->kind == M_BIG ? 15 : 8);
            if (!m->on || dx * dx + dy * dy > l * l) continue;
            if (m->kind == M_BIG && m->hp > 1) {     /* большой терпит, но его отбрасывает */
                m->hp = 1;
                m->vy = -70;
                m->y -= 6;
                q->t = fmaxf(q->t, 0.65f);
                ar_beep(200, 40);
                continue;
            }
            destroy(m, q->chain);
        }
    }

    float slow = g->slow > 0 ? 0.45f : 1;
    for (int i = 0; i < N_MET; i++) {
        met_t *m = &g->met[i];
        if (!m->on) continue;
        m->t += dt;
        if (m->kind == M_BIG && m->vy < 46) m->vy += 90 * dt;
        m->x += m->vx * slow * dt;
        m->y += m->vy * slow * dt;
        if (m->kind == M_GIFT) {
            if (m->x > AR_W + 20) m->on = false;
            continue;
        }
        if (m->y > m->split) {           /* рассыпается на три */
            float v = sqrtf(m->vx * m->vx + m->vy * m->vy);
            m->on = false;
            ar_burst(m->x, m->y, 8, 0xFFB020, 150);
            for (int k = 0; k < 3; k++) aimed(M_PLAIN, m->x + (k - 1) * 12, m->y, v);
            continue;
        }
        if (m->y < GROUND - 8) continue;
        m->on = false;
        ar_burst(m->x, GROUND, 14, 0xFF7A1A, 230);
        ar_shake(6);
        ar_beep2(180, 100, 90);
        for (int h = 0; h < N_HOUSE; h++) {
            if (!g->alive[h] || fabsf(m->x - HX[h]) > 30) continue;
            g->alive[h] = false;
            g->houses--;
            ar_burst(HX[h], GROUND - 18, 26, 0xFFB020, 300);
            ar_shake(12);
            ar_pop(HX[h], GROUND - 50, 0xFF5A5A, "Ой!");
        }
        if (g->houses <= 0) {
            ar_over();
            return;
        }
    }
}

static void house(float x, float y, float k, bool ok, int i, float t)
{
    static const uint32_t C[] = { 0xC8503C, 0x3C7CC8, 0xD89A3C, 0x5A9A54 };
    if (!ok) {                           /* пепелище с дымком */
        ar_ellipse(x, y + 2, 24 * k, 7 * k, 0x4A4650);
        ar_line(x - 14 * k, y, x - 8 * k, y - 14 * k, 4 * k, 0x3A2A24);
        ar_line(x + 10 * k, y, x + 13 * k, y - 10 * k, 4 * k, 0x3A2A24);
        float p = fmodf(t * 0.5f + i * 0.3f, 1);
        ar_alpha(0.5f * (1 - p));
        ar_disc(x + 6 * sinf(p * 5), y - 10 - 34 * p, 5 + 8 * p, 0x8A8A98);
        ar_alpha(1);
        return;
    }
    ar_rect(x + 12 * k, y - 38 * k, 8 * k, 18 * k, 1, 0x7A4A3A);
    ar_rect(x, y - 13 * k, 40 * k, 27 * k, 2, C[i % 4]);
    float p[6] = { x - 27 * k, y - 25 * k, x + 27 * k, y - 25 * k, x, y - 47 * k };
    float s[6] = { x - 27 * k, y - 28 * k, x + 27 * k, y - 28 * k, x, y - 50 * k };
    ar_poly(p, 3, 0x6A3A2A);
    ar_poly(s, 3, 0xF4F8FF);
    ar_rect(x - 9 * k, y - 14 * k, 11 * k, 11 * k, 1, fmodf(t + i, 5) < 0.2f ? 0x8A6A2A : 0xFFE88A);
    ar_line(x - 9 * k, y - 19 * k, x - 9 * k, y - 9 * k, 1.5f, 0x6A3A2A);
    ar_rect(x + 9 * k, y - 8 * k, 10 * k, 16 * k, 1, 0x5A3424);
}

static void meteor(const met_t *m, float t)
{
    float v = sqrtf(m->vx * m->vx + m->vy * m->vy) + 0.1f, dx = m->vx / v, dy = m->vy / v;
    if (m->kind == M_GIFT) {             /* подарок на шарике */
        float y = m->y + 5 * sinf(m->t * 3);
        ar_line(m->x, y - 10, m->x, y - 26, 1.5f, 0xFFFFFF);
        ar_ellipse(m->x, y - 36, 12, 14, 0xFF4D6A);
        ar_disc(m->x - 4, y - 41, 3, 0xFFD0D8);
        ar_rect(m->x, y, 22, 20, 3, 0x40A8E8);
        ar_rect(m->x, y, 5, 20, 0, 0xFFD60A);
        ar_rect(m->x, y - 1, 22, 4, 0, 0xFFD60A);
        return;
    }
    float r = m->kind == M_BIG ? 17 : m->kind == M_FAST ? 7 : 9;
    uint32_t f = m->kind == M_FAST ? 0x5AC8FF : m->kind == M_SPLIT ? 0xFF5AD0 : 0xFF8A1E;
    if (m->vy > 0) {
        float len = r * (m->kind == M_FAST ? 6 : 3.2f), w = r * (0.9f + 0.1f * sinf(t * 40 + m->x));
        float p[6] = { m->x - dy * w, m->y + dx * w, m->x + dy * w, m->y - dx * w, m->x - dx * len, m->y - dy * len };
        float q[6] = { m->x - dy * w * 0.55f, m->y + dx * w * 0.55f, m->x + dy * w * 0.55f, m->y - dx * w * 0.55f, m->x - dx * len * 0.6f, m->y - dy * len * 0.6f };
        ar_poly(p, 3, f);
        ar_poly(q, 3, 0xFFE88A);
    }
    ar_disc(m->x, m->y, r, 0x5A4238);
    ar_disc(m->x - r * 0.15f, m->y - r * 0.15f, r * 0.8f, m->kind == M_BIG && m->hp == 1 ? 0xC86A4A : 0x9A7460);
    ar_disc(m->x + r * 0.3f, m->y + r * 0.1f, r * 0.22f, 0x5A4238);
}

static void flower(float x, float y, float r, float t, uint32_t c)
{
    float q = fminf(1, t * 5), fade = t > 0.45f ? ar_clamp((0.85f - t) / 0.4f, 0, 1) : 1, rr = r * q;
    ar_alpha(0.28f * fade);
    ar_disc(x, y, rr, c);
    ar_alpha(fade);
    for (int i = 0; i < 12; i++) {
        float a = i * AR_PI / 6 + r, d = rr * (i & 1 ? 0.95f : 0.68f), in = d * fmaxf(0.25f, t * 1.1f);
        ar_line(x + in * cosf(a), y + in * sinf(a), x + d * cosf(a), y + d * sinf(a), 2.5f, i & 1 ? c : 0xFFFFFF);
        ar_disc(x + d * cosf(a), y + d * sinf(a), 3, i & 1 ? 0xFFFFFF : c);
    }
    ar_alpha(1);
}

static void draw(void)
{
    for (int i = 0; i < N_HOUSE; i++) house(HX[i], GROUND + (i == 0 || i == 3 ? 10 : 2), 1, g->alive[i], i, g->time);
    for (int i = 0; i < N_BOOM; i++) {
        const boom_t *q = &g->boom[i];
        if (q->on) flower(q->x, q->y, q->r, q->t, q->c);
    }
    for (int i = 0; i < N_MET; i++) if (g->met[i].on) meteor(&g->met[i], g->time);
    for (int i = 0; i < N_ROCK; i++) {
        const rocket_t *r = &g->rk[i];
        if (!r->on) continue;
        ar_line(r->x, r->y, r->x - r->vx * 0.05f, r->y - r->vy * 0.05f, 4, 0xFFC860);
        ar_disc(r->x, r->y, 5, r->c);
        ar_line(r->tx - 6, r->ty, r->tx + 6, r->ty, 2, r->c);
        ar_line(r->tx, r->ty - 6, r->tx, r->ty + 6, 2, r->c);
    }
    /* пусковая: ящик с ракетами */
    float ry = GUN_Y + 5 * fmaxf(0, g->recoil);
    for (int i = 0; i < CLIP; i++) {
        float x = GUN_X + (i - 1.5f) * 12;
        if (i >= g->clip) continue;
        float p[6] = { x - 5, ry - 14, x + 5, ry - 14, x, ry - 24 };
        ar_line(x, ry - 12, x, ry + 4, 8, 0xF4F8FF);
        ar_poly(p, 3, 0xFF4D6A);
    }
    ar_rect(GUN_X, ry + 12, 58, 22, 4, 0x7A4A26);
    ar_rect(GUN_X, ry + 12, 58, 4, 0, 0xB87A40);
    char b[24];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C, 432, &pip_font_28, 0x1A2A5C, b);
}

static void art(float x, float y, float t)
{
    ar_ellipse(x, y + 74, 76, 24, 0xF4F8FF);
    house(x - 34, y + 70, 0.95f, true, 0, t);
    house(x + 34, y + 72, 0.95f, true, 1, t);
    float p = fmodf(t, 1.7f);
    if (p < 0.6f) {
        met_t m = { .x = x + 50 - 50 * p, .y = y - 84 + 80 * p, .vx = -50, .vy = 80, .kind = M_PLAIN, .hp = 1 };
        meteor(&m, t);
        ar_line(x, y + 50 - 140 * p, x, y + 64 - 140 * p, 4, 0xFFC860);
        ar_disc(x, y + 50 - 140 * p, 5, 0xFF4D6A);
    } else if (p < 1.45f) {
        flower(x + 8, y - 34, 58, p - 0.6f, 0xFF4D6A);
        if (p > 0.75f) flower(x - 50, y - 24, 32, p - 0.75f, 0xFFD60A);
    }
}

extern const ar_cover_t cover_salute;

const arc_game_t arc_salute = {
    .name = "Салют",
    .how = "Коснись неба — там раскроется\nфейерверк. Сбивай метеоры,\nспасай домики!",
    .key = "arc_salute", .color = 0xFF5A7A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_salute,
};
