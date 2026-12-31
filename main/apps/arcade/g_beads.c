/*
 * «Бусы»: проведи нитку через соседние бусины одного цвета — от трёх штук они
 * исчезают, сверху сыплются новые. Замкнул нитку в кольцо — исчезнут все бусины
 * этого цвета и всё, что внутри. За нитку из шести и больше остаётся
 * бусина-хлопушка. Время идёт по ободу, длинные нитки его возвращают.
 */
#include "arcade.h"

#define COLS    7
#define ROWS    7
#define N_CELL  (COLS * ROWS)
#define GAP     53.0f
#define BR      21.0f
#define N_COL   6
#define N_FALL  44

typedef struct { int8_t c; bool bomb; float y, vy, pop; } cell_t;      /* c < 0 — клетки нет */
typedef struct { float x, y, vx, vy, wait; int8_t c; bool on; } fall_t;
typedef struct {
    cell_t cell[N_CELL];
    fall_t fall[N_FALL];
    int path[N_CELL], n, level, goal, colors;
    bool loop, draw;
    float fx, fy, left, time, tick, still, bonus;
} st_t;
static st_t *g;

static const uint32_t COL[N_COL] = { 0xF0324E, 0x2F8CFF, 0xFFC21A, 0x30C860, 0xB45CFF, 0xFF8A2A };

static int height(int c) { return ROWS - abs(c - 3); }
static float cell_x(int i) { return AR_C + (i / ROWS - 3) * GAP * 0.866f; }
static float cell_y(int i) { return AR_C + 10 + (i % ROWS - (height(i / ROWS) - 1) / 2.0f) * GAP; }
static bool exists(int i) { return i % ROWS < height(i / ROWS); }

static bool near(int a, int b)
{
    float dx = cell_x(a) - cell_x(b), dy = cell_y(a) - cell_y(b);
    return a != b && dx * dx + dy * dy < GAP * GAP * 1.2f;
}

/* Есть ли связка хотя бы из трёх */
static bool has_move(void)
{
    for (int i = 0; i < N_CELL; i++) {
        int n = 0;
        if (!exists(i)) continue;
        for (int k = 0; k < N_CELL; k++) if (exists(k) && near(i, k) && g->cell[k].c == g->cell[i].c) n++;
        if (n >= 2) return true;
    }
    return false;
}

static void shuffle(void)
{
    for (int t = 0; t < 50; t++) {
        for (int i = 0; i < N_CELL; i++) if (exists(i)) g->cell[i].c = ar_irnd(g->colors);
        if (has_move()) return;
    }
}

static void next_level(void)
{
    char b[32];
    g->level++;
    g->goal = 36 + g->level * 6;
    g->colors = g->level < 2 ? 4 : g->level < 6 ? 5 : 6;
    g->left = fminf(60, g->left + (g->level == 1 ? 45 : 14));
    snprintf(b, sizeof(b), "Уровень %d", g->level);
    ar_title(b, 0xFFFFFF);
    if (g->level > 1) {
        ar_jingle(true);
        ar_score += 100 * g->level;
    }
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    ar_bg_begin();
    ar_bg_radial(0x4A3A6E, 0x181028);
    for (int i = 0; i < N_CELL; i++) if (exists(i)) ar_disc(cell_x(i), cell_y(i), BR + 3, 0x352852);
    ar_ring(AR_C, AR_C, 227, 7, 0x352852);
    ar_bg_end();
    next_level();
    shuffle();
    for (int i = 0; i < N_CELL; i++) g->cell[i].y = exists(i) ? cell_y(i) - 420 - (ROWS - i % ROWS) * 14 : 0;
    return true;
}

static void drop(int i, int order)
{
    for (int k = 0; k < N_FALL; k++) {
        fall_t *f = &g->fall[k];
        if (f->on) continue;
        *f = (fall_t){ cell_x(i), g->cell[i].y, ar_rnd(-120, 120), ar_rnd(-320, -160), order * 0.03f, g->cell[i].c, true };
        return;
    }
}

static bool inside(float x, float y)     /* точка внутри нитки-кольца */
{
    bool in = false;
    int s = 0;
    while (s < g->n - 1 && g->path[s] != g->path[g->n - 1]) s++;
    for (int i = s; i < g->n - 1; i++) {
        float x0 = cell_x(g->path[i]), y0 = cell_y(g->path[i]), x1 = cell_x(g->path[i + 1]), y1 = cell_y(g->path[i + 1]);
        if ((y0 > y) != (y1 > y) && x < x0 + (y - y0) * (x1 - x0) / (y1 - y0)) in = !in;
    }
    return in;
}

static void finish(void)
{
    bool kill[N_CELL] = { false };
    int n = 0, color = g->cell[g->path[0]].c, last = g->path[g->n - 1], len = g->loop ? g->n - 1 : g->n;
    char s[24];
    if (len < 3) { g->n = 0; g->loop = false; return; }
    for (int i = 0; i < g->n; i++) kill[g->path[i]] = true;
    if (g->loop)
        for (int i = 0; i < N_CELL; i++) if (exists(i) && (g->cell[i].c == color || inside(cell_x(i), cell_y(i)))) kill[i] = true;
    for (int pass = 0; pass < 3; pass++) /* хлопушки задевают соседей, те — своих */
        for (int i = 0; i < N_CELL; i++) {
            if (!exists(i) || !kill[i] || !g->cell[i].bomb) continue;
            g->cell[i].bomb = false;
            ar_burst(cell_x(i), cell_y(i), 20, 0xFFE27A, 320);
            ar_shake(7);
            for (int k = 0; k < N_CELL; k++) if (exists(k) && near(i, k)) kill[k] = true;
        }
    for (int i = 0; i < N_CELL; i++) if (kill[i]) { drop(i, n++); ar_burst(cell_x(i), cell_y(i), 3, COL[(int)g->cell[i].c], 140); }
    int pts = n * (n - 1) * 5;
    ar_score += pts;
    g->goal -= n;
    g->left = fminf(60, g->left + (n - 2) * 0.2f);
    snprintf(s, sizeof(s), "+%d", pts);
    ar_pop(cell_x(last), cell_y(last) - 20, n > 5 ? 0xFFD60A : 0xFFFFFF, s);
    if (g->loop) ar_title("Ожерелье!", COL[color]);
    ar_beep2(500 + 40 * (n < 20 ? n : 20), 700 + 60 * (n < 20 ? n : 20), 50);
    if (len >= 6 && !g->loop) {          /* на месте последней — хлопушка */
        kill[last] = false;
        g->cell[last].bomb = true;
        g->cell[last].pop = 1;
    }
    /* столбики оседают, сверху сыплются новые */
    for (int c = 0; c < COLS; c++) {
        int w = height(c) - 1, add = 0, b = c * ROWS;
        for (int r = height(c) - 1; r >= 0; r--)
            if (!kill[b + r]) g->cell[b + w--] = g->cell[b + r];
        for (; w >= 0; w--) g->cell[b + w] = (cell_t){ .c = ar_irnd(g->colors), .y = cell_y(b) - 70 - GAP * add++ };
    }
    g->n = 0;
    g->loop = false;
    if (g->goal <= 0) next_level();
    if (!has_move()) {
        shuffle();
        ar_title("Перемешаем!", 0xFFFFFF);
    }
}

static void visit(float x, float y)
{
    int hit = -1;
    float best = 25 * 25;
    for (int i = 0; i < N_CELL; i++) {
        float dx = x - cell_x(i), dy = y - cell_y(i), d = dx * dx + dy * dy;
        if (exists(i) && d < best) { best = d; hit = i; }
    }
    if (hit < 0) return;
    if (g->n == 0) {
        g->path[g->n++] = hit;
        g->cell[hit].pop = 1;
        ar_beep(400, 15);
        return;
    }
    if (hit == g->path[g->n - 1]) return;
    if (g->n > 1 && hit == g->path[g->n - 2]) {          /* шаг назад */
        g->n--;
        g->loop = false;
        ar_beep(360, 12);
        return;
    }
    if (g->loop || !near(hit, g->path[g->n - 1]) || g->cell[hit].c != g->cell[g->path[0]].c) return;
    for (int i = 0; i < g->n; i++) if (g->path[i] == hit) g->loop = true;
    if (g->n >= N_CELL) return;
    g->path[g->n++] = hit;
    g->cell[hit].pop = 1;
    if (g->loop) ar_beep2(1200, 1600, 40);
    else ar_beep(400 + 70 * (g->n < 16 ? g->n : 16), 18);
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) {
        g->draw = true;
        g->n = 0;
        g->loop = false;
        visit(x, y);
    } else if (g->draw) {
        if (ev == AR_MOVE) {             /* палец быстрый: пройти и промежуток */
            float dx = x - g->fx, dy = y - g->fy;
            int k = (int)(sqrtf(dx * dx + dy * dy) / 12) + 1;
            for (int i = 1; i <= k; i++) visit(g->fx + dx * i / k, g->fy + dy * i / k);
        } else {
            g->draw = false;
            if (g->n > 0) finish();
        }
    }
    g->fx = x;
    g->fy = y;
}

static void step(float dt)
{
    g->time += dt;
    g->left -= dt * (1 + fminf(0.06f * g->level, 1.5f));
    if (g->left < 8 && (g->tick -= dt) <= 0) {
        g->tick = 1;
        ar_beep(880, 20);
    }
    for (int i = 0; i < N_CELL; i++) {
        cell_t *c = &g->cell[i];
        if (!exists(i)) continue;
        float to = cell_y(i);
        if (c->pop > 0) c->pop -= dt * 5;
        if (c->y < to || c->vy < 0) {
            c->vy += 2600 * dt;
            c->y += c->vy * dt;
            if (c->y >= to) {
                c->y = to;
                c->vy = c->vy > 260 ? -c->vy * 0.22f : 0;
            }
        } else {
            c->y = to;
            c->vy = 0;
        }
    }
    for (int i = 0; i < N_FALL; i++) {
        fall_t *f = &g->fall[i];
        if (!f->on || (f->wait -= dt) > 0) continue;
        f->vy += 1300 * dt;
        f->x += f->vx * dt;
        f->y += f->vy * dt;
        if (f->y > 490) f->on = false;
    }
    if (g->left <= 0) ar_over();
}

static void bead(float x, float y, int c)
{
    ar_disc(x, y, BR, ar_mix(COL[c], 0x100018, 0.45f));
    ar_disc(x - 0.8f, y - 1.2f, BR - 1.8f, COL[c]);
    ar_ellipse(x - 7, y - 11, 6, 3.6f, ar_mix(COL[c], 0xFFFFFF, 0.7f));
}

/* У каждого цвета свой узор — чтобы не путать оттенки */
static void mark(float x, float y, int c, float k)
{
    uint32_t w = ar_mix(COL[c], 0xFFFFFF, 0.72f);
    switch (c) {
    case 0: ar_disc(x, y, 6 * k, w); break;
    case 1: ar_ring(x, y, 8 * k, 4 * k, w); break;
    case 2: ar_star(x, y, 11 * k, -AR_PI / 2, w); break;
    case 3: ar_line(x - 8 * k, y, x + 8 * k, y, 5 * k, w); break;
    case 4: ar_line(x - 6 * k, y - 6 * k, x + 6 * k, y + 6 * k, 4 * k, w);
            ar_line(x + 6 * k, y - 6 * k, x - 6 * k, y + 6 * k, 4 * k, w); break;
    default: { float p[6] = { x, y - 9 * k, x + 9 * k, y + 6 * k, x - 9 * k, y + 6 * k }; ar_poly(p, 3, w); break; }
    }
}

static void draw(void)
{
    int color = g->n ? g->cell[g->path[0]].c : 0;
    if (g->n) {                          /* нитка с ореолом под бусинами */
        for (int i = 0; i < g->n; i++) ar_disc(cell_x(g->path[i]), cell_y(g->path[i]), BR + 5 + 4 * fmaxf(0, g->cell[g->path[i]].pop), 0xFFFFFF);
        for (int i = 1; i < g->n; i++)
            ar_line(cell_x(g->path[i - 1]), cell_y(g->path[i - 1]), cell_x(g->path[i]), cell_y(g->path[i]), 13, 0xFFFFFF);
        if (g->draw && !g->loop) ar_line(cell_x(g->path[g->n - 1]), cell_y(g->path[g->n - 1]), g->fx, g->fy, 6, 0xFFFFFF);
    }
    for (int i = 0; i < N_CELL; i++) {
        const cell_t *c = &g->cell[i];
        if (!exists(i) || c->y < -30) continue;
        float x = cell_x(i), a = 1;
        if (g->loop && c->c == color) a = 0.75f + 0.25f * sinf(g->time * 18);
        ar_alpha(a);
        bead(x, c->y, c->c);
        if (c->bomb) {
            float k = 1 + 0.12f * sinf(g->time * 8);
            ar_disc(x, c->y, 12 * k, 0x241834);
            ar_star(x, c->y, 12 * k, g->time * 2, 0xFFE27A);
        } else {
            mark(x, c->y, c->c, 1);
        }
    }
    ar_alpha(1);
    for (int i = 1; i < g->n; i++)       /* сама нитка — поверх */
        ar_line(cell_x(g->path[i - 1]), cell_y(g->path[i - 1]), cell_x(g->path[i]), cell_y(g->path[i]), 4, 0xFFFFFF);
    for (int i = 0; i < N_FALL; i++) if (g->fall[i].on) bead(g->fall[i].x, g->fall[i].y, g->fall[i].c);
    float q = ar_clamp(g->left / 60, 0, 1);
    if (q > 0.005f) ar_arc(AR_C, AR_C, 227, 7, -AR_PI / 2, -AR_PI / 2 + q * 1.998f * AR_PI, g->left < 8 && fmodf(g->time, 0.5f) < 0.25f ? 0xFFFFFF : g->left < 15 ? 0xFF453A : 0x5BE08A);
    char s[32];
    snprintf(s, sizeof(s), "%d", ar_score);
    ar_text(AR_C, 30, &pip_font_28, 0xFFFFFF, s);
    snprintf(s, sizeof(s), "ещё %d", g->goal > 0 ? g->goal : 0);
    ar_text(AR_C, 441, &pip_font_20, 0xC8B8F0, s);
}

static void art(float x, float y, float t)
{
    for (int i = 0; i < 7; i++) {
        float a = i * 0.9f + t * 0.5f;
        ar_disc(x + 62 * cosf(a), y + 62 * sinf(a), BR, COL[i % N_COL]);
    }
}

extern const ar_cover_t cover_beads;

const arc_game_t arc_beads = {
    .name = "Бусы",
    .how = "Веди нитку через бусины\nодного цвета, от трёх.\nКольцо собирает весь цвет!",
    .key = "arc_beads", .color = 0xB48CFF,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_beads,
};
