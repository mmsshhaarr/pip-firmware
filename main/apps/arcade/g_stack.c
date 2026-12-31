/*
 * «Торт»: корж ездит над тортом — коснись, чтобы положить. Что свисает,
 * отрежется. Точные попадания подряд копят комбо, а с пятого корж подрастает.
 */
#include "arcade.h"

#define N_BLOCK 14                   /* помним только видимую верхушку */
#define N_CHIP  5
#define SIZE    158.0f
#define HEIGHT  25.0f
#define TOP_Y   262.0f
#define SWING   185.0f
#define EXACT   5.0f

typedef struct { float x, z, w, d; int n; } block_t;     /* центр и размеры в плане */
typedef struct { block_t b; float y, vy, vx, vz; bool on; } chip_t;

typedef struct {
    block_t b[N_BLOCK];
    chip_t chip[N_CHIP];
    block_t mv;
    float cam, pos, way, flash, time, end_t, drop;
    int n, combo, nchip;
    bool axis, dead;
} st_t;
static st_t *g;

static block_t *top(void) { return &g->b[g->n % N_BLOCK]; }

static float speed(void) { return 185 + fminf(g->n * 5.5f, 260); }

static void next(void)
{
    g->mv = *top();
    g->mv.n = g->n + 1;
    g->axis = !g->axis;
    g->pos = ar_irnd(2) ? SWING : -SWING;
    g->way = g->pos > 0 ? -1 : 1;
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->b[0] = (block_t){ 0, 0, SIZE, SIZE, 0 };
    next();
    ar_bg_begin();
    ar_bg_radial(0x6A3A5A, 0x200E22);
    for (int i = 0; i < 46; i++) {
        float a = ar_rnd(0, 6.28f), r = ar_rnd(60, 226);
        ar_disc(AR_C + r * cosf(a), AR_C + r * sinf(a), ar_rnd(0.6f, 1.8f), 0xF0B8D0);
    }
    ar_bg_end();
    return true;
}

static void chip(block_t b, float dir)
{
    chip_t *c = &g->chip[g->nchip++ % N_CHIP];
    *c = (chip_t){ .b = b, .on = true };
    if (g->axis) c->vx = dir * 70;
    else c->vz = dir * 70;
}

static void place(void)
{
    block_t *t = top(), m = g->mv;
    char s[32];
    float *mc = g->axis ? &m.x : &m.z, *mw = g->axis ? &m.w : &m.d;
    float tc = g->axis ? t->x : t->z, tw = g->axis ? t->w : t->d;
    *mc = tc + g->pos;
    float off = g->pos, over = tw - fabsf(off);
    if (over <= 1) {                     /* мимо */
        chip(m, off > 0 ? 1 : -1);
        g->dead = true;
        g->end_t = 0.9f;
        ar_beep2(280, 150, 120);
        return;
    }
    ar_score += 10;
    if (fabsf(off) <= EXACT) {
        g->combo++;
        *mc = tc;
        g->flash = 0.35f;
        int bonus = 10 * (g->combo < 10 ? g->combo : 10);
        ar_score += bonus;
        snprintf(s, sizeof(s), g->combo > 1 ? "Точно x%d" : "Точно!", g->combo);
        ar_pop(AR_C, TOP_Y - 60, 0xFFD60A, s);
        ar_beep(520 + 70 * (g->combo < 14 ? g->combo : 14), 60);
        if (g->combo >= 5) {
            m.w = fminf(SIZE, m.w + 12);
            m.d = fminf(SIZE, m.d + 12);
        }
    } else {
        float dir = off > 0 ? 1 : -1, cut = fabsf(off);
        block_t piece = m;
        float *pc = g->axis ? &piece.x : &piece.z, *pw = g->axis ? &piece.w : &piece.d;
        *mw = over;
        *mc = tc + off / 2;
        *pw = cut;
        *pc = *mc + dir * (over + cut) / 2;
        chip(piece, dir);
        g->combo = 0;
        ar_beep(300, 40);
    }
    g->n++;
    *top() = m;
    g->drop = 1;
    if (g->n % 25 == 0) {
        snprintf(s, sizeof(s), "%d коржей!", g->n);
        ar_title(s, 0xFFFFFF);
        ar_jingle(true);
    }
    next();
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN && !g->dead) place();
}

static void step(float dt)
{
    g->time += dt;
    if (g->flash > 0) g->flash -= dt;
    if (g->drop > 0) g->drop -= dt * 8;
    g->cam += (g->n * HEIGHT - g->cam) * fminf(1, dt * 9);
    for (int i = 0; i < N_CHIP; i++) {
        chip_t *c = &g->chip[i];
        if (!c->on) continue;
        c->vy += 900 * dt;
        c->y -= c->vy * dt;
        c->b.x += c->vx * dt;
        c->b.z += c->vz * dt;
        if (c->y < -420) c->on = false;
    }
    if (g->dead) {
        g->end_t -= dt;
        if (g->end_t <= 0) ar_over();
        return;
    }
    g->pos += g->way * speed() * dt;
    if (fabsf(g->pos) > SWING) {
        g->pos = g->way * SWING;
        g->way = -g->way;
    }
}

/* Коржи: шоколад, клубника, фисташка, черника, а между ними бисквит */
static uint32_t paint(int n)
{
    static const uint32_t C[] = { 0x8A5230, 0xF6DCA8, 0xF07A94, 0xF6DCA8, 0x9CC86A, 0xF6DCA8, 0x8C78D8, 0xF6DCA8 };
    return C[(unsigned)n % 8];
}

static void cherry(float x, float y, float k)
{
    ar_line(x, y - 6 * k, x + 7 * k, y - 20 * k, 2.5f * k, 0x4A8A3A);
    ar_disc(x, y, 9 * k, 0xB01030);
    ar_disc(x - k, y - k, 7.5f * k, 0xE8203E);
    ar_disc(x - 3.5f * k, y - 3.5f * k, 2.2f * k, 0xFFB0B8);
}

/* Корж в изометрии: верх и две видимые стенки. yb — высота низа над башней */
static void box3(float cx, float cy, const block_t *b, float k, float hgt, float yb, uint32_t c)
{
    float w = b->w / 2, d = b->d / 2, p[4][2], h = hgt * k;
    static const int8_t sx[4] = { -1, 1, 1, -1 }, sz[4] = { -1, -1, 1, 1 };
    for (int i = 0; i < 4; i++) {
        float x = b->x + sx[i] * w, z = b->z + sz[i] * d;
        p[i][0] = cx + (x - z) * 0.866f * k;
        p[i][1] = cy + ((x + z) * 0.5f - yb - hgt) * k;
    }
    float r[8] = { p[1][0], p[1][1], p[2][0], p[2][1], p[2][0], p[2][1] + h, p[1][0], p[1][1] + h };
    float l[8] = { p[2][0], p[2][1], p[3][0], p[3][1], p[3][0], p[3][1] + h, p[2][0], p[2][1] + h };
    ar_poly(r, 4, ar_mix(c, 0x000000, 0.42f));
    ar_poly(l, 4, ar_mix(c, 0x000000, 0.2f));
    ar_poly(&p[0][0], 4, ar_mix(c, 0xFFF8EC, 0.72f));
    /* крем стекает по ближним рёбрам */
    for (int e = 1; e < 3 && hgt < 100; e++) {
        float dx = p[e + 1][0] - p[e][0], dy = p[e + 1][1] - p[e][1], l = sqrtf(dx * dx + dy * dy);
        int n = (int)(l / 22);
        for (int i = 0; i <= n; i++) {
            float q = n ? (float)i / n : 0.5f;
            ar_disc(p[e][0] + dx * q, p[e][1] + dy * q + (i & 1 ? 3 : 1) * k, (i & 1 ? 5.5f : 4) * k, 0xFFF4E4);
        }
    }
}

static void draw(void)
{
    int lo = g->n - 9 > 0 ? g->n - 9 : 0;
    for (int i = 0; i < N_CHIP; i++) {
        const chip_t *c = &g->chip[i];
        if (c->on) box3(AR_C, TOP_Y, &c->b, 1, HEIGHT, c->b.n * HEIGHT - g->cam + c->y, paint(c->b.n));
    }
    if (lo == 0) {                       /* подставка */
        block_t base = g->b[0];
        if (g->n < N_BLOCK) box3(AR_C, TOP_Y, &base, 1, 220, -g->cam - 220, 0xB8C4D4);
    }
    for (int i = lo; i <= g->n; i++) {
        const block_t *b = &g->b[i % N_BLOCK];
        uint32_t c = paint(i);
        if (i == g->n && g->flash > 0) c = ar_mix(c, 0xFFFFFF, g->flash * 2);
        box3(AR_C, TOP_Y, b, 1, HEIGHT, i * HEIGHT - g->cam + (i == g->n ? 4 * fmaxf(0, g->drop) : 0), c);
    }
    if (g->combo > 0 && g->n > 0) cherry(AR_C + (top()->x - top()->z) * 0.866f, TOP_Y - (g->n + 1) * HEIGHT + g->cam + (top()->x + top()->z) * 0.5f - 7, 1);
    if (g->flash > 0 && g->n > 0) {      /* рамка точного попадания */
        const block_t *b = top();
        float q = 1 + (0.35f - g->flash) * 0.7f, y = TOP_Y - (g->n + 1) * HEIGHT + g->cam;
        float px[4], py[4];
        static const int8_t sx[4] = { -1, 1, 1, -1 }, sz[4] = { -1, -1, 1, 1 };
        for (int i = 0; i < 4; i++) {
            float x = b->x + sx[i] * b->w / 2 * q, z = b->z + sz[i] * b->d / 2 * q;
            px[i] = AR_C + (x - z) * 0.866f;
            py[i] = y + (x + z) * 0.5f;
        }
        ar_alpha(g->flash * 2.8f);
        for (int i = 0; i < 4; i++) ar_line(px[i], py[i], px[(i + 1) % 4], py[(i + 1) % 4], 4, 0xFFFFFF);
        ar_alpha(1);
    }
    if (!g->dead) {
        block_t m = g->mv;
        if (g->axis) m.x += g->pos;
        else m.z += g->pos;
        box3(AR_C, TOP_Y, &m, 1, HEIGHT, (g->n + 1) * HEIGHT - g->cam, paint(g->n + 1));
    }
    char b[24];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C, 48, &pip_font_44, 0xFFFFFF, b);
    snprintf(b, sizeof(b), "корж %d", g->n);
    ar_text(AR_C, 84, &pip_font_20, 0xF0C8DC, b);
}

static void art(float x, float y, float t)
{
    for (int i = 0; i < 5; i++) {
        block_t b = { (i % 2) * 5, (i / 2) * -4, 120 - i * 7, 120 - i * 7, 0 };
        box3(x, y + 40, &b, 0.85f, 26, i * 26 - 26, paint(i * 3));
    }
    block_t m = { 80 * sinf(t * 2.2f), 0, 88, 88, 0 };
    box3(x, y + 40, &m, 0.85f, 26, 114, paint(2));
    cherry(x + 80 * sinf(t * 2.2f) * 0.74f, y - 86 + 34 * sinf(t * 2.2f), 1);
}

extern const ar_cover_t cover_stack;

const arc_game_t arc_stack = {
    .name = "Торт",
    .how = "Коснись, когда корж\nровно над тортом.\nЛишнее отрежется!",
    .key = "arc_stack", .color = 0xF07A94,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_stack,
};
