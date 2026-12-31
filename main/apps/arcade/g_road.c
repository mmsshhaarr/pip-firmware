/*
 * «Перебежка»: ёжик идёт через дороги, реки и рельсы. Коснись — прыжок
 * вперёд, свайп — прыжок в любую сторону. Долго стоять нельзя: прилетит орёл.
 *
 * Полосы рисуются в фон только пока едет камера, а между прыжками каждый
 * кадр рисуются лишь машины, брёвна и сам ёжик.
 */
#include "arcade.h"

#define CELL    48.0f
#define N_ROW   32                   /* кольцевой буфер полос */
#define HERO_Y  322.0f               /* где на экране стоит полоса героя */
#define SIDE    176.0f               /* дальше этого от середины — за краем */
#define PATIENCE 6.0f

enum { R_GRASS, R_ROAD, R_WATER, R_RAIL };
enum { DEAD_NO, DEAD_FLAT, DEAD_SPLASH, DEAD_EAGLE };

typedef struct {
    int idx, kind, n, look;
    float v, gap, len, phase, train;     /* поток машин или брёвен; train — время до поезда */
    uint8_t tree, coin;                  /* биты колонок -3..3 */
} row_t;

typedef struct {
    row_t row[N_ROW];
    float x, hop, fx, sx, sy, cam, idle, time, dead_t, eagle, safe, face;
    int at, from, best, lives, dead, made, last_kind, streak;
    bool ready;
} st_t;
static st_t *g;

static row_t *row(int i) { return &g->row[((i % N_ROW) + N_ROW) % N_ROW]; }
static float row_y(int i) { return HERO_Y - (i - g->cam) * CELL; }

static void make_row(int i)
{
    row_t *r = row(i);
    float hard = fminf(i / 120.0f, 1);
    memset(r, 0, sizeof(*r));
    r->idx = i;
    r->look = ar_irnd(1000);
    int k = R_GRASS;
    if (i > 2) {
        /* полосы идут группами, между группами — трава */
        if (g->streak > 0) {
            k = g->last_kind;
            g->streak--;
        } else if (g->last_kind == R_GRASS) {
            int q = ar_irnd(100);
            k = q < 50 || i < 6 ? R_ROAD : q < 82 ? R_WATER : R_RAIL;
            g->streak = k == R_RAIL ? (hard > 0.5f && ar_irnd(3) == 0) : ar_irnd(2 + (int)(hard * 3));
        }
    }
    g->last_kind = k;
    r->kind = k;
    float dir = ar_irnd(2) ? 1 : -1;
    if (k == R_GRASS) {
        if (i > 0) {
            int trees = ar_irnd(4);
            for (int t = 0; t < trees; t++) r->tree |= 1 << ar_irnd(7);
            r->tree &= (uint8_t)~(1 << (2 + ar_irnd(3)));        /* проход есть всегда */
        }
    } else if (k == R_ROAD) {
        r->v = dir * (ar_rnd(60, 110) + 75 * hard);
        r->len = ar_irnd(4) ? 54 : 92;
        r->gap = r->len + ar_rnd(125, 210) - 35 * hard;
    } else if (k == R_WATER) {
        /* соседние реки текут навстречу — так всегда есть куда прыгнуть */
        const row_t *p = row(i - 1);
        if (p->idx == i - 1 && p->kind == R_WATER) dir = p->v > 0 ? -1 : 1;
        r->v = dir * (ar_rnd(38, 66) + 34 * hard);
        r->len = ar_rnd(100, 148) - 20 * hard;
        r->gap = r->len + ar_rnd(52, 86);
    } else {
        r->v = dir * 950;
        r->train = ar_rnd(2.0f, 5.0f);
    }
    if (r->gap > 0) {
        r->n = (int)ceilf((AR_W + r->gap + 40) / r->gap);
        r->phase = ar_rnd(0, r->gap);
    }
    if (i > 3 && k != R_WATER && ar_irnd(100) < 30) {
        r->coin = 1 << ar_irnd(7);
        r->coin &= (uint8_t)~r->tree;
    }
}

/* Левый край j-го предмета полосы */
static float item_x(const row_t *r, int j)
{
    float span = r->n * r->gap, x = fmodf(r->phase + j * r->gap, span);
    if (x < 0) x += span;
    return x - r->gap;
}

static void road_h(float y, float h, uint32_t c) { ar_rect(AR_C, y, AR_W + 8, h, 0, c); }

static void tree(float x, float y, int look)
{
    ar_ellipse(x, y + 17, 17, 6, 0x3E8A34);
    if (look % 3 == 2) {                 /* камень */
        ar_ellipse(x, y + 7, 18, 14, 0x7C8794);
        ar_ellipse(x - 4, y + 2, 10, 6, 0xA9B4C0);
        return;
    }
    ar_line(x, y + 16, x, y + 2, 8, 0x7A4A26);
    uint32_t c = look % 3 ? 0x2F9A46 : 0x3CB050;
    ar_disc(x, y - 6, 19, ar_mix(c, 0, 0.25f));
    ar_disc(x - 2, y - 9, 16, c);
    ar_disc(x - 7, y - 14, 5, ar_mix(c, 0xFFFFFF, 0.3f));
}

static void paint_rows(void)
{
    int lo = (int)floorf(g->cam) - 4;
    ar_bg_begin();
    for (int i = lo + 12; i >= lo; i--) {
        float y = row_y(i);
        if (y < -CELL || y > AR_W + CELL) continue;
        if (i < -3) {
            road_h(y, CELL + 1, 0x59B348);
            continue;
        }
        const row_t *r = row(i);
        int k = r->idx == i ? r->kind : R_GRASS;
        if (k == R_GRASS) {
            road_h(y, CELL + 1, i & 1 ? 0x6CC656 : 0x64BC50);
            for (int c = 0; c < 5; c++) {
                float x = (r->look * (c + 3) * 37) % 440 + 10;
                ar_line(x, y + 8, x - 3, y + 1, 2, 0x4FA03E);
                ar_line(x, y + 8, x + 3, y + 2, 2, 0x4FA03E);
            }
            for (int c = -4; c <= 4; c++) if (abs(c) == 4 || (r->tree >> (c + 3) & 1)) tree(AR_C + c * CELL, y, r->look + c * 7 + 28);
        } else if (k == R_ROAD) {
            road_h(y, CELL + 1, 0x4A4E5C);
            const row_t *up = row(i + 1);
            if (up->idx == i + 1 && up->kind == R_ROAD)
                for (int c = 0; c < 8; c++) ar_rect(24 + c * 60, y - CELL / 2, 28, 3, 1, 0xC8CCD8);
        } else if (k == R_WATER) {
            road_h(y, CELL + 1, 0x3A9CE0);
            for (int c = 0; c < 7; c++) ar_rect((r->look * (c + 5) * 13) % 440 + 12, y - 14 + (c * 11) % 30, 26, 2.5f, 1, 0x74C2F4);
        } else {
            road_h(y, CELL + 1, 0x8A7A68);
            for (int c = 0; c < 16; c++) ar_rect(16 + c * 30, y, 11, 38, 2, 0x5E4632);
            road_h(y - 11, 4, 0xC8D0DC);
            road_h(y + 11, 4, 0xC8D0DC);
        }
    }
    ar_bg_end();
    ar_bg_changed(0, 0, AR_W - 1, AR_W - 1);
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->lives = 3;
    g->last_kind = R_GRASS;
    for (int i = 0; i < N_ROW; i++) g->row[i].idx = -999;
    for (int i = -3; i < 14; i++) make_row(i);
    g->made = 14;
    g->hop = 1;
    paint_rows();
    return true;
}

static bool tree_at(int i, float x)
{
    const row_t *r = row(i);
    int c = (int)lroundf(x / CELL);
    return r->idx == i && r->kind == R_GRASS && abs(c) <= 3 && (r->tree >> (c + 3) & 1);
}

static void jump(int dx, int dy)
{
    if (g->dead || g->hop < 0.75f) return;
    int to = g->at + dy;
    float nx = g->x + dx * CELL;
    if (dx) g->face = dx;
    if (to < -2 || to < g->best - 4) return;
    /* на суше стоим ровно по клеткам */
    if (row(to)->kind != R_WATER || row(to)->idx != to) nx = lroundf(nx / CELL) * CELL;
    if (fabsf(nx) > 3.4f * CELL || tree_at(to, nx)) {
        ar_beep(180, 20);
        return;
    }
    g->from = g->at;
    g->fx = g->x;
    g->at = to;
    g->x = nx;
    g->hop = 0;
    ar_beep(520, 16);
    if (to > g->best) {
        ar_score += 10;
        g->best = to;
        g->idle = 0;
        if (to % 50 == 0) {
            char b[32];
            snprintf(b, sizeof(b), "%d полос!", to);
            ar_title(b, 0xFFD60A);
            ar_jingle(true);
            if (g->lives < 5) g->lives++;
        }
    }
    while (g->made < g->at + 12) make_row(g->made++);
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) {
        g->sx = x;
        g->sy = y;
        g->ready = true;
        return;
    }
    if (!g->ready) return;
    float dx = x - g->sx, dy = y - g->sy;
    if (ev == AR_MOVE) {
        if (dx * dx + dy * dy < 26 * 26) return;
        if (fabsf(dx) > fabsf(dy)) jump(dx > 0 ? 1 : -1, 0);
        else jump(0, dy < 0 ? 1 : -1);
        g->ready = false;
    } else {
        jump(0, 1);
        g->ready = false;
    }
}

static void die(int how)
{
    if (g->dead) return;
    g->dead = how;
    g->dead_t = 1.1f;
    g->lives--;
    ar_shake(how == DEAD_FLAT ? 9 : 4);
    float y = row_y(g->at);
    ar_burst(AR_C + g->x, y, 18, how == DEAD_SPLASH ? 0xBFE8FF : 0x8A5A38, 230);
    ar_beep2(how == DEAD_SPLASH ? 500 : 260, how == DEAD_SPLASH ? 250 : 140, 90);
}

static void respawn(void)
{
    int i = g->at;
    while (i > -2 && row(i)->kind != R_GRASS) i--;
    g->at = i;
    g->x = 0;
    for (int c = 0; c < 4; c++) {        /* ближайшая к середине свободная клетка */
        if (!tree_at(i, c * CELL)) { g->x = c * CELL; break; }
        if (!tree_at(i, -c * CELL)) { g->x = -c * CELL; break; }
    }
    g->hop = 1;
    g->dead = DEAD_NO;
    g->idle = 0;
}

static void step(float dt)
{
    g->time += dt;
    for (int i = (int)g->cam - 4; i < (int)g->cam + 11; i++) {
        row_t *r = row(i);
        if (r->idx != i) continue;
        if (r->kind == R_RAIL) {
            float old = r->train;
            r->train -= dt;
            if (old > 1.0f && r->train <= 1.0f && fabsf(row_y(i) - AR_C) < 230) ar_beep2(1200, 900, 60);
            if (r->train < -1.3f) r->train = ar_rnd(2.6f, 5.5f);
        } else {
            r->phase += r->v * dt;
        }
    }

    if (g->hop < 1) g->hop = fminf(1, g->hop + dt * 7.5f);
    float want = fmaxf(g->at, g->best - 3);
    if (fabsf(want - g->cam) > 0.002f) {
        g->cam += (want - g->cam) * fminf(1, dt * 11);
        if (fabsf(want - g->cam) < 0.01f) g->cam = want;
        paint_rows();
    }

    if (g->dead) {
        g->dead_t -= dt;
        if (g->dead == DEAD_EAGLE) g->eagle += dt * 1.6f;
        if (g->dead_t <= 0) {
            g->eagle = 0;
            if (g->lives <= 0) ar_over();
            else respawn();
        }
        return;
    }

    row_t *r = row(g->at);
    if (r->idx == g->at && g->hop > 0.55f) {
        float px = AR_C + g->x;
        if (r->kind == R_WATER) {
            bool on = false;
            for (int j = 0; j < r->n; j++) {
                float x = item_x(r, j);
                if (px > x - 7 && px < x + r->len + 7) on = true;
            }
            if (on) g->x += r->v * dt;
            else if (g->hop >= 1) die(DEAD_SPLASH);
            if (fabsf(g->x) > SIDE + 14) die(DEAD_SPLASH);
        } else if (r->kind == R_ROAD) {
            for (int j = 0; j < r->n; j++) {
                float x = item_x(r, j);
                if (px > x - 11 && px < x + r->len + 11) die(DEAD_FLAT);
            }
        } else if (r->kind == R_RAIL && r->train <= 0) {
            float head = (r->v > 0 ? 0 : AR_W) - r->train * r->v, tail = head - (r->v > 0 ? 700 : -700);
            if (px > fminf(head, tail) - 10 && px < fmaxf(head, tail) + 10) die(DEAD_FLAT);
        }
        int c = (int)lroundf(g->x / CELL) + 3;
        if (!g->dead && c >= 0 && c < 7 && (r->coin >> c & 1)) {
            r->coin &= (uint8_t)~(1 << c);
            ar_score += 25;
            ar_pop(px, row_y(g->at) - 30, 0xFFD60A, "+25");
            ar_beep2(1100, 1600, 35);
        }
    }
    g->idle += dt;
    if (!g->dead && g->idle > PATIENCE) {
        g->eagle = 0;
        die(DEAD_EAGLE);
    }
}

static void car(float x, float y, float len, bool right, int look)
{
    static const uint32_t C[] = { 0xE8453C, 0x3C8CF0, 0xF5B52E, 0x9A5CF0, 0x2EC4A0, 0xF0F2F8 };
    uint32_t c = C[look % 6];
    float cx = x + len / 2, d = right ? 1 : -1;
    for (int i = -1; i <= 1; i += 2) {
        ar_rect(cx + i * len * 0.3f, y - 16, 12, 6, 2, 0x16181E);
        ar_rect(cx + i * len * 0.3f, y + 16, 12, 6, 2, 0x16181E);
    }
    if (len > 70) {                      /* грузовик */
        ar_rect(cx - d * 13, y, len - 28, 33, 3, 0xE8ECF4);
        ar_rect(cx - d * 13, y, len - 36, 25, 2, 0xC4CCDA);
        ar_rect(cx + d * (len / 2 - 12), y, 24, 30, 5, c);
        ar_rect(cx + d * (len / 2 - 8), y, 7, 22, 2, 0x9ADCF8);
    } else {
        ar_rect(cx, y, len, 30, 9, ar_mix(c, 0, 0.25f));
        ar_rect(cx, y - 1, len - 3, 27, 8, c);
        ar_rect(cx - d * 3, y - 1, len * 0.52f, 23, 5, 0x9ADCF8);
        ar_rect(cx - d * 4, y - 1, len * 0.34f, 23, 3, ar_mix(c, 0xFFFFFF, 0.2f));
    }
    ar_disc(cx + d * (len / 2 - 3), y - 9, 3, 0xFFF6B0);
    ar_disc(cx + d * (len / 2 - 3), y + 9, 3, 0xFFF6B0);
}

static void hedgehog(float x, float y, float k, float face, float squash)
{
    float w = 1 + squash * 0.25f, h = 1 - squash * 0.3f;
    for (int i = -1; i <= 1; i += 2) ar_ellipse(x + i * 7 * k, y + 14 * k, 5 * k, 3.5f * k, 0x5A3A24);
    for (int i = 0; i < 9; i++) {        /* иголки веером */
        float a = -AR_PI * (0.02f + i * 0.12f), c = -face * cosf(a);
        ar_line(x, y + 2 * k, x + 21 * k * w * c, y + 3 * k + 20 * k * h * sinf(a), 5 * k, i & 1 ? 0x6E4A30 : 0x4E3220);
    }
    ar_ellipse(x - face * 2 * k, y + 2 * k, 16 * k * w, 14 * k * h, 0x5E3E28);
    ar_ellipse(x + face * 8 * k, y + 5 * k, 11 * k, 9 * k, 0xF0CFA0);
    ar_line(x + face * 14 * k, y + 5 * k, x + face * 19 * k, y + 5 * k, 6 * k, 0xF0CFA0);
    ar_disc(x + face * 21 * k, y + 4 * k, 3.2f * k, 0x201810);
    ar_disc(x + face * 10 * k, y + 1 * k, 2.6f * k, 0x201810);
    ar_disc(x + face * 10.7f * k, y + 0.3f * k, k, 0xFFFFFF);
    ar_disc(x - face * 5 * k, y - 16 * k * h, 7 * k, 0xE8303A);         /* яблоко на иголках */
    ar_disc(x - face * 7 * k, y - 18 * k * h, 2 * k, 0xFFB0A8);
    ar_ellipse(x - face * 2 * k, y - 24 * k * h, 4 * k, 2.4f * k, 0x5BD63A);
}

static void coin(float x, float y, float t)
{
    float w = fabsf(cosf(t * 3));
    ar_ellipse(x, y, 3 + 9 * w, 12, 0xB87A00);
    ar_ellipse(x, y, 1 + 8 * w, 9.5f, 0xFFD60A);
}

static void draw(void)
{
    int lo = (int)floorf(g->cam) - 4;
    for (int i = lo + 12; i >= lo; i--) {
        const row_t *r = row(i);
        float y = row_y(i);
        if (r->idx != i || y < -30 || y > AR_W + 30) continue;
        for (int j = 0; j < r->n; j++) {
            float x = item_x(r, j);
            if (x > AR_W || x + r->len < 0) continue;
            if (r->kind == R_ROAD) {
                car(x, y, r->len, r->v > 0, r->look + j);
            } else {
                ar_rect(x + r->len / 2, y + 2, r->len, 33, 14, 0x5E3A1E);
                ar_rect(x + r->len / 2, y - 1, r->len - 2, 29, 13, 0x9A6434);
                ar_rect(x + r->len / 2 - 4, y - 7, r->len - 42, 3, 1, 0xBC8450);
                ar_rect(x + r->len / 2 + 6, y + 4, r->len - 52, 3, 1, 0x7C4E28);
                ar_ellipse(x + r->len - 9, y - 1, 6, 11, 0xE0B070);
            }
        }
        if (r->kind == R_RAIL) {
            bool warn = r->train < 1.1f && r->train > -0.8f;
            uint32_t c = warn && fmodf(g->time, 0.24f) < 0.12f ? 0xFF3030 : 0x5A2020;
            float sx = 60 + fabsf(y - AR_C) * 0.3f;
            ar_line(sx, y + 18, sx, y - 14, 4, 0x3A3E4A);
            ar_disc(sx, y - 16, 8, 0x22252E);
            ar_disc(sx, y - 16, 5, c);
            if (r->train <= 0) {
                float head = (r->v > 0 ? 0 : AR_W) - r->train * r->v, d = r->v > 0 ? 1 : -1;
                for (int k = 0; k < 6; k++) {
                    float cx = head - d * (58 + k * 117);
                    if (cx < -60 || cx > AR_W + 60) continue;
                    ar_rect(cx, y, 112, 36, 6, k ? 0x2E7AD8 : 0xE04A3A);
                    ar_rect(cx, y - 2, 96, 14, 3, k ? 0xD8F0FF : 0xFFD860);
                }
            }
        }
        for (int c = 0; c < 7; c++) if (r->coin >> c & 1) coin(AR_C + (c - 3) * CELL, y, g->time + c);
    }

    /* ёжик */
    float k = g->hop, y = row_y(g->from) + (row_y(g->at) - row_y(g->from)) * k;
    float x = AR_C + (k < 1 ? g->fx + (g->x - g->fx) * k : g->x), up = 26 * sinf(k * AR_PI);
    if (g->hop >= 1) y = row_y(g->at);
    if (g->dead == DEAD_FLAT) {
        ar_ellipse(x, y + 6, 23, 9, 0x4E3220);
        ar_ellipse(x, y + 4, 21, 7, 0x6E4A30);
        ar_ellipse(x + 13, y + 4, 9, 6, 0xF0CFA0);
        ar_line(x + 10, y + 1, x + 15, y + 5, 2, 0x201810);
        ar_line(x + 15, y + 1, x + 10, y + 5, 2, 0x201810);
    } else if (g->dead == DEAD_SPLASH) {
        float q = 1.1f - g->dead_t;
        if (q < 0.7f) {
            ar_ring(x, y, 10 + 40 * q, 3, 0xD8F2FF);
            ar_ring(x, y, 4 + 24 * q, 3, 0xD8F2FF);
        }
    } else if (g->dead == DEAD_EAGLE) {
        float q = g->eagle, ex = x + (0.55f - q) * 330, ey = y - fabsf(q - 0.55f) * 420, f = 16 * sinf(g->time * 26);
        if (q < 0.55f) hedgehog(x, y - 6, 1, g->face ? g->face : 1, 0);
        else hedgehog(ex, ey + 24, 1, 1, 0);
        ar_line(ex, ey, ex - 48, ey - 14 + f, 15, 0x6A4424);
        ar_line(ex, ey, ex + 48, ey - 14 + f, 15, 0x6A4424);
        ar_ellipse(ex, ey, 21, 14, 0x7E5430);
        ar_disc(ex - 17, ey - 6, 11, 0xF4F0E8);
        ar_ellipse(ex - 28, ey - 3, 7, 4, 0xF5B52E);
        ar_disc(ex - 19, ey - 8, 2, 0x201810);
    } else {
        ar_alpha(0.3f);
        ar_ellipse(x, y + 17, 14 - up * 0.15f, 5, 0x000000);
        ar_alpha(1);
        hedgehog(x, y - 4 - up, 1, g->face ? g->face : 1, k < 1 ? -sinf(k * AR_PI) * 0.5f : 0);
        if (g->idle > PATIENCE - 2.5f && fmodf(g->time, 0.4f) < 0.25f) ar_text(x, y - 46, &pip_font_28, 0xFF3B3B, "!");
    }
    char b[16];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C + 1, 33, &pip_font_28, 0x103010, b);
    ar_hud(31, g->lives);
}

static void art(float x, float y, float t)
{
    float r = fmodf(t, 1.4f) / 1.4f;
    for (int i = -2; i <= 2; i++) {      /* полосы, обрезанные кругом */
        float yy = y + i * 38, w = 2 * sqrtf(fmaxf(0, 104 * 104 - (fabsf(i * 38.0f) + 14) * (fabsf(i * 38.0f) + 14)));
        ar_rect(x, yy, w, 38, 8, i == 0 || i == 1 ? 0x4A4E5C : i == -1 ? 0x3A9CE0 : 0x6CC656);
    }
    ar_rect(x + 30 * sinf(t), y - 38, 80, 24, 11, 0x9A6434);
    car(x - 74 + 90 * r, y + 38, 50, true, 0);
    car(x + 20 - 84 * r, y, 50, false, 1);
    float j = fabsf(sinf(t * 4.5f));
    hedgehog(x, y + 72 - 16 * j, 1.1f, 1, 0);
}

extern const ar_cover_t cover_road;

const arc_game_t arc_road = {
    .name = "Перебежка",
    .how = "Коснись — прыжок вперёд,\nсвайп — в сторону и назад.\nНе стой долго: орёл!",
    .key = "arc_road", .color = 0x7ED957,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_road,
};
