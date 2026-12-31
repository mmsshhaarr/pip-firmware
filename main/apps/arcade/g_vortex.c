/*
 * «Вихрь»: к солнышку со всех сторон сжимаются огненные дуги, в каждой есть
 * проход. Держи палец слева или справа — комета бежит вокруг солнца в эту
 * сторону. Звёзды дают очки, каждая ступень быстрее прежней.
 */
#include "arcade.h"

#define N_ROW   24
#define N_STAR  6
#define SHIP_R  66.0f
#define CORE_R  42.0f
#define FAR_R   300.0f
#define TURN    6.6f                 /* скорость кометы, рад/с */
#define SECT    (AR_PI / 3)
#define STAGE_T 14.0f

typedef struct { float r, th; uint8_t mask; bool on, seen; } row_t;
typedef struct { float r; int sec; bool on; } star_t;

typedef struct {
    row_t row[N_ROW];
    star_t star[N_STAR];
    float a, rot, rot_v, rot_t, next, time, stage_t, safe, pulse, hue, score_f;
    int dir, lives, stage, gap, passed;
} st_t;
static st_t *g;

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->lives = 3;
    g->stage = 1;
    g->a = SECT / 2;
    g->rot_v = 0.5f;
    g->rot_t = 4;
    g->hue = 0.55f;
    g->next = FAR_R + 40;                /* где кончается уже расставленное */
    ar_bg_begin();
    ar_bg_radial(0x1A1440, 0x05030F);
    ar_bg_end();
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    g->dir = ev == AR_UP ? 0 : x < AR_C ? -1 : 1;
}

static float speed(void) { return 128 + 20 * fminf(g->stage - 1, 8); }

static void add_row(uint8_t mask, float th)
{
    for (int i = 0; i < N_ROW; i++) {
        if (g->row[i].on) continue;
        g->row[i] = (row_t){ g->next, th, mask, true, false };
        break;
    }
    g->next += th;
}

/* Свободное место: столько, чтобы успеть повернуть на n секторов */
static void room(int n) { g->next += speed() * (n * SECT / TURN + 0.17f); }

static void add_star(int sec)
{
    for (int i = 0; i < N_STAR; i++) {
        if (g->star[i].on) continue;
        g->star[i] = (star_t){ g->next, sec % 6, true };
        return;
    }
}

static uint8_t ring(int gap) { return (uint8_t)(0x3F & ~(1 << gap % 6)); }

static void pattern(void)
{
    int k = ar_irnd(g->stage < 2 ? 3 : g->stage < 3 ? 5 : 6), s = ar_irnd(6), way = ar_irnd(2) ? 1 : 5;
    float th = 20;
    room(3);
    switch (k) {
    case 0:                              /* кольца с одним проходом */
        for (int i = 0; i < 3; i++) {
            add_row(ring(s), th);
            if (i == 1) {
                g->next += speed() * 0.12f;
                add_star(s);
            }
            s += 2 + ar_irnd(2);
            room(3);
        }
        break;
    case 1:                              /* шахматка */
        for (int i = 0; i < 4; i++) {
            add_row(i % 2 ? 0x15 : 0x2A, th);
            room(1);
            if (i == 2) add_star(s);
        }
        break;
    case 2:                              /* два прохода напротив */
        for (int i = 0; i < 4; i++) {
            add_row(ring(s) & ring(s + 3), th);
            room(2);
            s += i % 2 ? 1 : 2;
        }
        add_star(s);
        break;
    case 3:                              /* спираль: проход убегает по одному */
        for (int i = 0; i < 7; i++) {
            add_row(ring(s) & ring(s + way), th);
            if (i == 3) add_star(s);
            g->next += speed() * (SECT / TURN + 0.05f);
            s += way;
        }
        break;
    case 4:                              /* туда-обратно */
        for (int i = 0; i < 4; i++) {
            add_row(ring(i % 2 ? s + 3 : s), th);
            room(3);
        }
        break;
    default:                             /* коридор: стоять точно, потом рывок */
        add_row(ring(s), 74);
        room(3);
        add_row(ring(s + 3), 74);
        add_star(s + 3);
        break;
    }
}

static int sector(float a)
{
    float q = a / (2 * AR_PI);
    return (int)((q - floorf(q)) * 6) % 6;
}

static bool blocked(int sec, float grow)
{
    for (int i = 0; i < N_ROW; i++) {
        const row_t *w = &g->row[i];
        if (w->on && (w->mask >> sec & 1) && w->r < SHIP_R + 4 - grow && w->r + w->th > SHIP_R - 4 + grow) return true;
    }
    return false;
}

static void crash(void)
{
    float a = g->a + g->rot;
    g->lives--;
    ar_burst(AR_C + SHIP_R * cosf(a), AR_C + SHIP_R * sinf(a), 26, 0xFFFFFF, 300);
    ar_shake(12);
    ar_beep2(300, 140, 100);
    if (g->lives <= 0) {
        ar_over();
        return;
    }
    memset(g->row, 0, sizeof(g->row));
    memset(g->star, 0, sizeof(g->star));
    g->next = FAR_R;
    g->safe = 1.0f;
}

static void step(float dt)
{
    char b[32];
    g->time += dt;
    g->stage_t += dt;
    g->score_f += dt * 10;
    while (g->score_f >= 1) {
        g->score_f -= 1;
        ar_score++;
    }
    if (g->safe > 0) g->safe -= dt;
    if (g->pulse > 0) g->pulse -= dt * 4;
    if (g->stage_t > STAGE_T) {
        g->stage_t = 0;
        g->stage++;
        ar_score += 50;
        snprintf(b, sizeof(b), "Ступень %d", g->stage);
        ar_title(b, 0xFFFFFF);
        ar_beep2(700, 1050, 70);
    }
    g->hue += dt * 0.02f;

    /* мир крутится и меняет направление — это только сбивает с толку */
    g->rot_t -= dt;
    if (g->rot_t <= 0) {
        g->rot_t = ar_rnd(2.5f, 5.5f);
        g->rot_v = (g->rot_v > 0 ? -1 : 1) * ar_rnd(0.4f, 0.8f + fminf(g->stage * 0.12f, 0.9f));
    }
    g->rot = ar_wrap(g->rot + g->rot_v * dt);

    int old = sector(g->a);
    float na = g->a + g->dir * TURN * dt;
    if (sector(na) == old || !blocked(sector(na), 1)) g->a = na;

    float v = speed() * dt, last = 0;
    g->next -= v;
    for (int i = 0; i < N_ROW; i++) {
        row_t *w = &g->row[i];
        if (!w->on) continue;
        w->r -= v;
        last = fmaxf(last, w->r + w->th);
        if (!w->seen && w->r + w->th < SHIP_R) {
            w->seen = true;
            g->pulse = 1;
            g->passed++;
            ar_score += 5;
            ar_beep(g->passed % 2 ? 330 : 440, 16);
        }
        if (w->r + w->th < CORE_R) w->on = false;
    }
    for (int i = 0; i < N_STAR; i++) {
        star_t *s = &g->star[i];
        if (!s->on) continue;
        s->r -= v;
        if (fabsf(s->r - SHIP_R) < 13 && sector(g->a) == s->sec) {
            float a = (s->sec + 0.5f) * SECT + g->rot;
            s->on = false;
            ar_score += 50;
            ar_pop(AR_C + 100 * cosf(a), AR_C + 100 * sinf(a), 0xFFD60A, "+50");
            ar_burst(AR_C + SHIP_R * cosf(a), AR_C + SHIP_R * sinf(a), 8, 0xFFD60A, 160);
            ar_beep2(1000, 1500, 40);
        } else if (s->r < CORE_R) s->on = false;
    }
    if (g->next < FAR_R + 30) pattern();
    if (g->safe <= 0 && blocked(sector(g->a), 2)) crash();
}

/* Дуга со скруглёнными концами: s0 — первый сектор, n — сколько подряд */
static void flare(float cx, float cy, float rot, int s0, int n, float r0, float r1, uint32_t c)
{
    float w = r1 - r0, r = (r0 + r1) / 2, m = n < 6 ? fminf(0.5f, (w / 2 + 3) / r) : 0;
    if (w < 1.5f) return;
    ar_arc(cx, cy, r, w, rot + s0 * SECT + m, rot + (s0 + n) * SECT - m, c);
    if (w > 8) ar_arc(cx, cy, r + w * 0.22f, w * 0.2f, rot + s0 * SECT + m, rot + (s0 + n) * SECT - m, ar_mix(c, 0xFFFFFF, 0.6f));
}

static void flares(float cx, float cy, float rot, int mask, float r0, float r1, uint32_t c)
{
    for (int s = 0; s < 6; s++) {        /* соседние секторы — одной дугой */
        if (!(mask >> s & 1) || (mask >> (s + 5) % 6 & 1)) continue;
        int n = 1;
        while (mask >> (s + n) % 6 & 1) n++;
        flare(cx, cy, rot, s, n, r0, r1, c);
    }
}

static void sun(float x, float y, float r, float t, uint32_t c)
{
    for (int i = 0; i < 8; i++) {
        float a = t * 0.7f + i * AR_PI / 4;
        ar_line(x + r * 0.8f * cosf(a), y + r * 0.8f * sinf(a), x + r * 1.05f * cosf(a), y + r * 1.05f * sinf(a), r * 0.2f, c);
    }
    ar_disc(x, y, r * 0.86f, 0xFFD23A);
    ar_disc(x, y, r * 0.76f, 0xFFE880);
}

static void comet(float cx, float cy, float r, float a, int dir, float t)
{
    for (int i = 5; i > 0; i--) {        /* хвост тянется назад по кругу */
        float b = a - (dir ? dir * i * 0.11f : 0.03f * sinf(t * 9 + i)) * 66 / r, q = dir ? r : r + i * 3.2f;
        ar_disc(cx + q * cosf(b), cy + q * sinf(b), 8.5f - i * 1.2f, ar_mix(0xFFFFFF, 0x3FA0FF, i / 5.0f));
    }
    ar_disc(cx + r * cosf(a), cy + r * sinf(a), 9, 0xFFFFFF);
    ar_disc(cx + r * cosf(a), cy + r * sinf(a), 5, 0xBFE8FF);
}

static void draw(void)
{
    uint32_t c = ar_hue(g->hue, 0.75f, 1);
    float core = CORE_R + 4 * fmaxf(0, g->pulse);
    for (int i = 0; i < 6; i++)          /* метки секторов: виден поворот мира */
        for (int k = 0; k < 4; k++) {
            float a = g->rot + i * SECT, r = 96 + k * 36;
            ar_disc(AR_C + r * cosf(a), AR_C + r * sinf(a), 1.8f, ar_mix(c, 0x000000, 0.45f));
        }
    for (int i = 0; i < N_ROW; i++) {
        const row_t *w = &g->row[i];
        if (!w->on || w->r > 236) continue;
        float r0 = fmaxf(w->r, core - 3), r1 = fminf(w->r + w->th, 262);
        if (r1 > r0) flares(AR_C, AR_C, g->rot, w->mask, r0, r1, c);
    }
    for (int i = 0; i < N_STAR; i++) {
        const star_t *s = &g->star[i];
        float a = (s->sec + 0.5f) * SECT + g->rot;
        if (s->on && s->r < 226) ar_star(AR_C + s->r * cosf(a), AR_C + s->r * sinf(a), 13, g->time * 3, 0xFFD60A);
    }
    sun(AR_C, AR_C, core, g->time, 0xFF9F1E);
    if (g->safe <= 0 || fmodf(g->safe, 0.2f) < 0.12f) comet(AR_C, AR_C, SHIP_R, g->a + g->rot, g->dir, g->time);
    char b[16];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C, AR_C - 5, &pip_font_20, 0x6A3A08, b);
    for (int i = 0; i < g->lives; i++) ar_disc(AR_C + (i - (g->lives - 1) / 2.0f) * 12, AR_C + 14, 3.5f, 0xE0304A);
}

static void art(float x, float y, float t)
{
    uint32_t c = ar_hue(0.9f + 0.04f * sinf(t), 0.7f, 1);
    float rot = t * 0.8f;
    for (int k = 0; k < 2; k++) {
        float r = 96 - fmodf(t * 34 + k * 34, 68);
        flares(x, y, rot, 0x3F & ~(2 << k * 2), r, fminf(r + 12, 108), ar_mix(c, 0x000000, k * 0.25f));
    }
    sun(x, y, 25, t, 0xFF9F1E);
    for (int i = -1; i <= 1; i += 2) ar_disc(x + i * 7, y - 3, 2.6f, 0x6A3A08);
    ar_arc(x, y + 2, 8, 2.6f, 0.4f, AR_PI - 0.4f, 0x6A3A08);
    comet(x, y, 44, rot + 1.5f * SECT + 0.6f * sinf(t * 3), cosf(t * 3) > 0 ? 1 : -1, t);
}

extern const ar_cover_t cover_vortex;

const arc_game_t arc_vortex = {
    .name = "Вихрь",
    .how = "Держи палец слева или справа:\nкомета бежит вокруг солнца.\nПроскакивай в проходы!",
    .key = "arc_vortex", .color = 0xFF4FA8,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_vortex,
};
