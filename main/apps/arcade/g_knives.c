/*
 * «Вилки»: коснись — вилка летит в крутящуюся головку сыра. Попал в другую
 * вилку — минус жизнь. Воткнул все — сыр разваливается, следующий крутится
 * хитрее. Каждый пятый — босс, сердитый пряник. Помидорки на краю дают очки.
 */
#include "arcade.h"

#define LOG_X   AR_C
#define LOG_Y   186.0f
#define LOG_R   78.0f
#define N_STUCK 22
#define N_CHERRY 3
#define N_SHARD 12
#define HOME_Y  372.0f
#define CLOSE   0.215f               /* ближе этого угла вилки сталкиваются */

typedef struct { float x, y, vx, vy, a, w; int kind; bool on; } shard_t;

typedef struct {
    float stuck[N_STUCK], cherry[N_CHERRY];
    bool cherry_on[N_CHERRY];
    shard_t sh[N_SHARD];
    float rot, vel, tgt, turn_t, fly_y, hit, load, time, clear_t, wait;
    int n_stuck, left, total, level, lives, mode, streak, nsh;
    bool fly, want;
} st_t;
static st_t *g;

static bool boss(void) { return g->level % 5 == 0; }

static bool free_at(float a, float gap)
{
    for (int i = 0; i < g->n_stuck; i++) if (fabsf(ar_wrap(g->stuck[i] - a)) < gap) return false;
    return true;
}

static void next_level(void)
{
    char b[32];
    g->level++;
    int l = g->level;
    g->total = g->left = boss() ? 9 + (l / 10 < 3 ? l / 10 : 3) : 5 + (l < 10 ? l / 2 : 5);
    g->n_stuck = 0;
    int pre = l < 3 ? 0 : boss() ? 2 : 1 + ar_irnd(l < 8 ? 2 : 4);
    for (int i = 0; i < pre; i++)
        for (int k = 0; k < 20; k++) {
            float a = ar_rnd(-3.1f, 3.1f);
            if (!free_at(a, 0.6f)) continue;
            g->stuck[g->n_stuck++] = a;
            break;
        }
    for (int i = 0; i < N_CHERRY; i++) {
        g->cherry[i] = ar_rnd(-3.1f, 3.1f);
        g->cherry_on[i] = i <= ar_irnd(3) && free_at(g->cherry[i], 0.4f);
    }
    g->mode = l < 3 ? 0 : boss() ? 3 : ar_irnd(4);
    g->tgt = (ar_irnd(2) ? 1 : -1) * (1.7f + fminf(l * 0.11f, 1.7f));
    g->vel = 0;
    g->turn_t = 1.5f;
    g->fly = false;
    g->clear_t = 0;
    snprintf(b, sizeof(b), boss() ? "Босс!" : "Уровень %d", l);
    ar_title(b, boss() ? 0xFF5A5A : 0xFFFFFF);
    if (boss()) ar_beep2(300, 450, 90);
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->lives = 3;
    g->load = 1;
    ar_bg_begin();
    ar_bg_radial(0x4A2E6A, 0x140A22);
    for (int i = 0; i < 12; i++) {       /* лучи за сыром */
        float a = i * AR_PI / 6, p[6] = { LOG_X, LOG_Y, LOG_X + 330 * cosf(a), LOG_Y + 330 * sinf(a),
                                         LOG_X + 330 * cosf(a + 0.2f), LOG_Y + 330 * sinf(a + 0.2f) };
        ar_alpha(0.12f);
        ar_poly(p, 3, 0xE8C8FF);
    }
    ar_alpha(1);
    ar_bg_end();
    next_level();
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) g->want = true;
}

static void add_shard(float x, float y, float vx, float vy, int kind)
{
    g->sh[g->nsh++ % N_SHARD] = (shard_t){ x, y, vx, vy, ar_rnd(0, 6), ar_rnd(-9, 9), kind, true };
}

static void land(void)
{
    float a = ar_wrap(AR_PI / 2 - g->rot);         /* куда вилка встала относительно сыра */
    g->fly = false;
    g->load = 0;
    if (!free_at(a, CLOSE)) {
        g->lives--;
        g->streak = 0;
        add_shard(LOG_X, LOG_Y + LOG_R + 30, ar_rnd(-90, 90), 160, 0);
        ar_burst(LOG_X, LOG_Y + LOG_R + 24, 12, 0xFFF0A0, 240);
        ar_shake(9);
        ar_beep2(1400, 300, 60);
        if (g->lives <= 0) ar_over();
        else ar_pop(LOG_X, LOG_Y + LOG_R + 60, 0xFF5A5A, "Звяк!");
        return;
    }
    g->stuck[g->n_stuck++] = a;
    g->left--;
    g->hit = 1;
    g->streak++;
    int mult = 1 + g->streak / 10;
    if (mult > 5) mult = 5;
    ar_score += 10 * mult;
    ar_burst(LOG_X, LOG_Y + LOG_R, 6, 0xFFD24A, 170);
    ar_beep(220 + 14 * (g->streak % 12), 30);
    for (int i = 0; i < N_CHERRY; i++) {
        if (!g->cherry_on[i] || fabsf(ar_wrap(g->cherry[i] - a)) > 0.26f) continue;
        g->cherry_on[i] = false;
        ar_score += 50;
        ar_pop(LOG_X, LOG_Y + LOG_R + 40, 0x9ADB3E, "+50");
        ar_burst(LOG_X, LOG_Y + LOG_R + 12, 14, 0xFF5A4A, 240);
        ar_beep2(900, 1350, 45);
    }
    if (g->left > 0) return;
    /* сыр разваливается вместе с вилками */
    char b[32];
    int bonus = 20 * g->level * (boss() ? 3 : 1);
    ar_score += bonus;
    snprintf(b, sizeof(b), "Разбито! +%d", bonus);
    ar_title(b, 0xFFD60A);
    for (int i = 0; i < 6; i++) add_shard(LOG_X + 40 * cosf(i), LOG_Y + 40 * sinf(i), 210 * cosf(i * 1.05f), 210 * sinf(i * 1.05f) - 120, 1);
    for (int i = 0; i < 6; i++) add_shard(LOG_X, LOG_Y, ar_rnd(-260, 260), ar_rnd(-380, -40), 0);
    ar_burst(LOG_X, LOG_Y, 30, 0xFFD24A, 330);
    ar_shake(8);
    ar_jingle(true);
    if (boss() && g->lives < 5) {
        g->lives++;
        ar_pop(LOG_X, 300, 0xFF4D6A, "+ жизнь");
    }
    g->clear_t = 1.0f;
}

static void step(float dt)
{
    g->time += dt;
    if (g->hit > 0) g->hit -= dt * 9;
    if (g->load < 1) g->load = fminf(1, g->load + dt * 9);
    for (int i = 0; i < N_SHARD; i++) {
        shard_t *s = &g->sh[i];
        if (!s->on) continue;
        s->vy += 900 * dt;
        s->x += s->vx * dt;
        s->y += s->vy * dt;
        s->a += s->w * dt;
        if (s->y > 520) s->on = false;
    }
    if (g->clear_t > 0) {
        g->clear_t -= dt;
        g->want = false;
        if (g->clear_t <= 0) next_level();
        return;
    }
    /* как крутится сыр */
    g->turn_t -= dt;
    if (g->turn_t <= 0) {
        float v = 1.7f + fminf(g->level * 0.11f, 1.7f), s = g->tgt >= 0 ? 1 : -1;
        switch (g->mode) {
        case 1: g->tgt = s * v * ar_rnd(0.5f, 1.6f); g->turn_t = ar_rnd(0.8f, 1.6f); break;    /* рывками */
        case 2: g->tgt = -s * v; g->turn_t = ar_rnd(1.2f, 2.6f); break;                      /* туда-сюда */
        case 3: g->tgt = fabsf(g->tgt) < 0.5f ? (ar_irnd(2) ? v : -v) * 1.35f : 0.1f;         /* стоп и рывок */
                g->turn_t = fabsf(g->tgt) < 0.5f ? 0.45f : ar_rnd(1.0f, 2.2f); break;
        default: g->turn_t = 9; break;
        }
    }
    g->vel += (g->tgt - g->vel) * fminf(1, dt * 5);
    g->rot = ar_wrap(g->rot + g->vel * dt);

    if (g->want && !g->fly && g->load >= 1) {
        g->fly = true;
        g->fly_y = HOME_Y;
        ar_beep(1100, 14);
        g->want = false;
    }
    if (g->fly) {
        g->fly_y -= 2100 * dt;
        if (g->fly_y - 52 <= LOG_Y + LOG_R - 14) land();
    }
}

/* Вилка: x, y — середина, направление зубцов (dx, dy) */
static void fork_at(float x, float y, float dx, float dy, float k, uint32_t handle)
{
    float nx = -dy, ny = dx;
#define L(u0, v0, u1, v1, w, c) ar_line(x + (dx * (u0) + nx * (v0)) * k, y + (dy * (u0) + ny * (v0)) * k, \
                                        x + (dx * (u1) + nx * (v1)) * k, y + (dy * (u1) + ny * (v1)) * k, (w) * k, c)
    L(-8, 0, -36, 0, 11, handle);
    L(-12, -2, -33, -2, 3, ar_mix(handle, 0xFFFFFF, 0.4f));
    L(-6, 0, 20, 0, 5, 0xB8C4D4);
    L(18, -8, 18, 8, 6, 0xB8C4D4);
    for (int i = -1; i <= 1; i++) L(20, i * 8, 43, i * 8, 3.6f, 0xE4ECF8);
#undef L
}

static void cherry(float x, float y, float k)
{
    ar_disc(x, y, 11 * k, 0xB01818);
    ar_disc(x - k, y - k, 9.5f * k, 0xF03A2E);
    ar_disc(x - 4 * k, y - 4 * k, 2.6f * k, 0xFFC0B0);
    for (int i = 0; i < 5; i++) ar_line(x, y - 8 * k, x + 7 * k * cosf(i * 1.257f), y - 8 * k + 5 * k * sinf(i * 1.257f), 2.2f * k, 0x3FA84A);
}

static void cheese(float x, float y, float r, float rot, bool iron, float glow)
{
    static const float H[7][3] = { { 0.2f, 0.62f, 0.17f }, { 1.3f, 0.5f, 0.11f }, { 2.2f, 0.7f, 0.13f }, { 3.2f, 0.45f, 0.19f },
                                   { 4.1f, 0.74f, 0.1f }, { 4.9f, 0.4f, 0.12f }, { 5.6f, 0.75f, 0.12f } };
    ar_disc(x, y, r, iron ? 0x8A5A1E : 0xD0562A);
    ar_disc(x, y, r - 7, ar_mix(iron ? 0xE0A83C : 0xFFD24A, 0xFFFFFF, glow * 0.5f));
    for (int i = 0; i < 7 && !iron; i++) {
        float a = rot + H[i][0], d = r * H[i][1], q = r * H[i][2];
        ar_disc(x + d * cosf(a), y + d * sinf(a), q, 0xD89A1E);
        ar_disc(x + d * cosf(a) + 1.5f, y + d * sinf(a) + 1.5f, q - 2, 0xF0B430);
    }
    if (!iron) return;
    for (int i = 0; i < 10; i++) {       /* пряник: глазурь и сердитые глаза */
        float a = rot + i * 0.628f;
        ar_disc(x + (r - 14) * cosf(a), y + (r - 14) * sinf(a), 4, 0xB07A20);
    }
    for (int i = -1; i <= 1; i += 2) {
        float ex = x + r * 0.4f * cosf(rot + i * 0.65f - AR_PI / 2), ey = y + r * 0.4f * sinf(rot + i * 0.65f - AR_PI / 2);
        ar_disc(ex, ey, r * 0.14f, 0xFFFFFF);
        ar_disc(ex, ey, r * 0.07f, 0xC02020);
    }
}

static void draw(void)
{
    float ky = LOG_Y - 5 * fmaxf(0, g->hit);
    if (g->clear_t <= 0) {
        for (int i = 0; i < g->n_stuck; i++) {
            float a = g->stuck[i] + g->rot, c = cosf(a), s = sinf(a), d = LOG_R + 20;
            fork_at(LOG_X + d * c, ky + d * s, -c, -s, 1, 0x2E8AD0);
        }
        for (int i = 0; i < N_CHERRY; i++) {
            float a = g->cherry[i] + g->rot;
            if (g->cherry_on[i]) cherry(LOG_X + (LOG_R + 9) * cosf(a), ky + (LOG_R + 9) * sinf(a), 1);
        }
        cheese(LOG_X, ky, LOG_R, g->rot, boss(), fmaxf(0, g->hit));
        if (g->fly) fork_at(LOG_X, g->fly_y, 0, -1, 1, 0x2E8AD0);
        else if (g->left > 0) fork_at(LOG_X, HOME_Y + 60 * (1 - g->load), 0, -1, 1, 0x2E8AD0);
    }
    for (int i = 0; i < N_SHARD; i++) {
        const shard_t *s = &g->sh[i];
        if (!s->on) continue;
        if (s->kind == 0) {
            fork_at(s->x, s->y, cosf(s->a), sinf(s->a), 1, 0x2E8AD0);
        } else {
            ar_half(s->x, s->y, 34, s->a, 0xD0562A);
            ar_half(s->x, s->y, 27, s->a, 0xFFD24A);
        }
    }
    for (int i = 0; i < g->total; i++) {           /* сколько вилок осталось */
        float y = 330 - i * 15;
        ar_line(38, y, 58, y, 6, i < g->left ? 0xF4F8FF : 0x4A3A66);
    }
    char b[16];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C, 26, &pip_font_28, 0xFFFFFF, b);
    for (int i = 0; i < g->lives; i++) ar_text(404 - (i % 2) * 4, 330 - i * 24, &pip_font_20, 0xFF4D6A, PIP_SYMBOL_HEART);
}

static void art(float x, float y, float t)
{
    float rot = t * 1.4f;
    for (int i = 0; i < 4; i++) {
        float a = rot + i * 1.3f, c = cosf(a), s = sinf(a);
        fork_at(x + 62 * c, y - 8 + 62 * s, -c, -s, 0.8f, i % 2 ? 0xE0453A : 0x2E8AD0);
    }
    cherry(x + 54 * cosf(rot - 0.9f), y - 8 + 54 * sinf(rot - 0.9f), 1);
    cheese(x, y - 8, 46, rot, false, 0);
}

extern const ar_cover_t cover_knives;

const arc_game_t arc_knives = {
    .name = "Вилки",
    .how = "Коснись — вилка летит в сыр.\nВоткни все, но не попади\nв другие вилки!",
    .key = "arc_knives", .color = 0xFFC23A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_knives,
};
