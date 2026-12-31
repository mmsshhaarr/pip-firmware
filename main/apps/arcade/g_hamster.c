/*
 * «Хомяки»: хомяки в шлемах летят из рогатки в крепости роботов. Потяни пальцем
 * назад и отпусти; коснись в полёте — сработает умение: рывок, трое из одного,
 * взрыв или удар вниз. Крепости собираются сами, с каждым уровнем прочнее.
 *
 * Физика — твёрдые тела с последовательными импульсами: брусья и роботы —
 * повёрнутые прямоугольники, хомяки — круги. Пока крепость никто не задел, она
 * спит и ничего не считает.
 */
#include "arcade.h"

#define N_BODY  32
#define N_CON   110
#define GROUND  372.0f
#define SL_X    98.0f                /* рогатка: где сидит хомяк */
#define SL_Y    304.0f
#define PULL    62.0f                /* дальше резинка не тянется */
#define POWER   10.0f                /* скорость на пиксель натяжения */
#define GRAV    560.0f
#define H       (1.0f / 120)         /* шаг физики */
#define ITER    8
#define BOOM_R  84.0f
#define N_TRAIL 26

enum { K_NONE, K_BLOCK, K_ROBOT, K_HAM };
enum { M_ICE, M_WOOD, M_STONE, M_TNT };
enum { T_DASH, T_TRIO, T_BOMB, T_HEAVY, N_TYPE };

static const struct { float dens, hp; uint32_t c, lo, hi; int score; } MAT[] = {
    [M_ICE]   = { 0.6f, 1.2f, 0x9FE4FF, 0x5AA8D8, 0xE8FAFF, 20 },
    [M_WOOD]  = { 0.8f, 3.4f, 0xD8964A, 0x8A5424, 0xF0BC78, 30 },
    [M_STONE] = { 1.6f, 8.0f, 0x9AA4B4, 0x5C6678, 0xC8D0DC, 50 },
    [M_TNT]   = { 0.8f, 0.7f, 0xE8452E, 0x9A2010, 0xFF8A6A, 40 },
};
static const uint32_t HELMET[N_TYPE] = { 0x2F9BFF, 0x4CD964, 0xFF453A, 0xA06CFF };
static const char *HINT[N_TYPE] = { "Коснись в полёте — рывок!", "Коснись — станет трое!", "Коснись — взрыв!", "Коснись — удар вниз!" };

typedef struct {
    float x, y, a, vx, vy, w;
    float hw, hh, r;                 /* половины сторон; у хомяка — радиус */
    float im, ii;                    /* обратные масса и момент */
    float hp, t;
    int kind, type;                  /* type — материал бруса или порода хомяка */
    bool hit, used, drone;
} body_t;

typedef struct {
    int a, b, id;
    float x, y, nx, ny, sep;         /* нормаль — от a к b */
    float pn, pt, old, mn, mt, bias;
} con_t;

typedef struct {
    body_t b[N_BODY];
    con_t c[N_CON], prev[N_CON];
    int nc;
    float trail[N_TRAIL][2], trail_t;
    int n_trail, queue[6], n_queue, pos;     /* pos — чей черёд */
    int level, lives, robots;
    uint32_t seed, rnd;
    float acc, calm, next_t, win_t, lose_t, time, load;
    float sx, sy, px, py;            /* касание и натяжение */
    bool awake, drag, ready;
} st_t;
static st_t *g;

/* ---------- физика ---------- */

static body_t *add(int kind, int type, float x, float y, float hw, float hh, float r, float dens)
{
    for (int i = 1; i < N_BODY; i++) {
        body_t *b = &g->b[i];
        if (b->kind != K_NONE) continue;
        float m = dens * (r > 0 ? AR_PI * r * r : 4 * hw * hh) / 400;
        *b = (body_t){ .x = x, .y = y, .hw = hw, .hh = hh, .r = r, .kind = kind, .type = type };
        b->im = 1 / m;
        b->ii = 1 / (r > 0 ? m * r * r / 2 : m * (hw * hw + hh * hh) / 3);
        return b;
    }
    return NULL;
}

static float reach(const body_t *b) { return b->r > 0 ? b->r : b->hw + b->hh; }

static con_t *contact(int a, int b, int id, float x, float y, float nx, float ny, float sep)
{
    if (g->nc >= N_CON) return NULL;
    con_t *c = &g->c[g->nc++];
    *c = (con_t){ .a = a, .b = b, .id = id, .x = x, .y = y, .nx = nx, .ny = ny, .sep = sep };
    return c;
}

/* Углы прямоугольника по кругу; грань i — от угла i к i+1, наружу смотрит n[i] */
static void corners(const body_t *b, float v[4][2], float n[4][2])
{
    float c = cosf(b->a), s = sinf(b->a);
    static const signed char X[4] = { -1, 1, 1, -1 }, Y[4] = { -1, -1, 1, 1 };
    for (int i = 0; i < 4; i++) {
        float x = X[i] * b->hw, y = Y[i] * b->hh;
        v[i][0] = b->x + c * x - s * y;
        v[i][1] = b->y + s * x + c * y;
    }
    n[0][0] = s;  n[0][1] = -c;
    n[1][0] = c;  n[1][1] = s;
    n[2][0] = -s; n[2][1] = c;
    n[3][0] = -c; n[3][1] = -s;
}

static float best_face(float v[4][2], float n[4][2], float o[4][2], int *face)
{
    float best = -1e9f;
    for (int i = 0; i < 4; i++) {
        float lo = 1e9f;
        for (int k = 0; k < 4; k++) lo = fminf(lo, (o[k][0] - v[i][0]) * n[i][0] + (o[k][1] - v[i][1]) * n[i][1]);
        if (lo > best) { best = lo; *face = i; }
    }
    return best;
}

static void box_box(int ia, int ib)
{
    float va[4][2], na[4][2], vb[4][2], nb[4][2];
    int fa = 0, fb = 0;
    corners(&g->b[ia], va, na);
    corners(&g->b[ib], vb, nb);
    float sa = best_face(va, na, vb, &fa), sb;
    if (sa > 0 || (sb = best_face(vb, nb, va, &fb)) > 0) return;
    bool flip = sb > sa + 0.3f;
    float (*v)[2] = flip ? vb : va, (*n)[2] = flip ? nb : na, (*o)[2] = flip ? va : vb, (*m)[2] = flip ? na : nb;
    int f = flip ? fb : fa, e = 0;
    float nx = n[f][0], ny = n[f][1], lo = 1e9f;
    for (int i = 0; i < 4; i++) {        /* грань напротив */
        float d = m[i][0] * nx + m[i][1] * ny;
        if (d < lo) { lo = d; e = i; }
    }
    float p[2][2] = { { o[e][0], o[e][1] }, { o[(e + 1) % 4][0], o[(e + 1) % 4][1] } };
    float tx = -ny, ty = nx;
    float a0 = v[f][0] * tx + v[f][1] * ty, a1 = v[(f + 1) % 4][0] * tx + v[(f + 1) % 4][1] * ty;
    if (a0 > a1) { float q = a0; a0 = a1; a1 = q; }
    float d0 = p[0][0] * tx + p[0][1] * ty, d1 = p[1][0] * tx + p[1][1] * ty, dd = d1 - d0;
    if (fabsf(dd) < 1e-4f) return;
    for (int k = 0; k < 2; k++) {
        float d = k ? d1 : d0, q = (ar_clamp(d, a0, a1) - d0) / dd;
        float x = p[0][0] + (p[1][0] - p[0][0]) * q, y = p[0][1] + (p[1][1] - p[0][1]) * q;
        if (q < 0 || q > 1) continue;
        float sep = (x - v[f][0]) * nx + (y - v[f][1]) * ny;
        if (sep <= 0) contact(ia, ib, flip << 5 | f << 3 | e << 1 | k, x, y, flip ? -nx : nx, flip ? -ny : ny, sep);
    }
}

static void box_ball(int ia, int ib)     /* a — прямоугольник, b — круг */
{
    const body_t *a = &g->b[ia], *b = &g->b[ib];
    float c = cosf(a->a), s = sinf(a->a), dx = b->x - a->x, dy = b->y - a->y;
    float lx = c * dx + s * dy, ly = -s * dx + c * dy;
    float qx = ar_clamp(lx, -a->hw, a->hw), qy = ar_clamp(ly, -a->hh, a->hh), nx = lx - qx, ny = ly - qy;
    float d = sqrtf(nx * nx + ny * ny);
    if (d > b->r) return;
    if (d < 1e-3f) {                     /* центр внутри — выталкиваем к ближней грани */
        float ex = a->hw - fabsf(lx), ey = a->hh - fabsf(ly);
        nx = ex < ey ? (lx < 0 ? -1 : 1) : 0;
        ny = ex < ey ? 0 : (ly < 0 ? -1 : 1);
        d = -fminf(ex, ey);
    } else {
        nx /= d;
        ny /= d;
    }
    contact(ia, ib, 0, a->x + c * qx - s * qy, a->y + s * qx + c * qy, c * nx - s * ny, s * nx + c * ny, d - b->r);
}

static void ball_ball(int ia, int ib)
{
    const body_t *a = &g->b[ia], *b = &g->b[ib];
    float dx = b->x - a->x, dy = b->y - a->y, d = sqrtf(dx * dx + dy * dy);
    if (d > a->r + b->r || d < 1e-3f) return;
    contact(ia, ib, 0, a->x + dx / d * a->r, a->y + dy / d * a->r, dx / d, dy / d, d - a->r - b->r);
}

static bool find_contacts(void)          /* true — хомяк задел спящую крепость */
{
    bool woke = false;
    g->nc = 0;
    for (int i = 0; i < N_BODY; i++) {
        if (g->b[i].kind == K_NONE) continue;
        for (int k = i + 1; k < N_BODY; k++) {
            const body_t *a = &g->b[i], *b = &g->b[k];
            if (b->kind == K_NONE || (!g->awake && a->kind != K_HAM && b->kind != K_HAM)) continue;
            if (i == 0) {
                if (b->y + reach(b) < GROUND) continue;
            } else {
                float r = reach(a) + reach(b), dx = a->x - b->x, dy = a->y - b->y;
                if (dx * dx + dy * dy > r * r) continue;
            }
            int n = g->nc;
            if (a->r > 0 && b->r > 0) ball_ball(i, k);
            else if (b->r > 0) box_ball(i, k);
            else if (a->r > 0) {
                box_ball(k, i);
            } else box_box(i, k);
            if (g->nc > n && i > 0 && !(a->kind == K_HAM && b->kind == K_HAM)) woke = true;
        }
    }
    return woke;
}

static void push(const con_t *c, float px, float py)
{
    body_t *a = &g->b[c->a], *b = &g->b[c->b];
    a->vx -= px * a->im;
    a->vy -= py * a->im;
    a->w -= a->ii * ((c->x - a->x) * py - (c->y - a->y) * px);
    b->vx += px * b->im;
    b->vy += py * b->im;
    b->w += b->ii * ((c->x - b->x) * py - (c->y - b->y) * px);
}

static float rel(const con_t *c, float dx, float dy)     /* скорость b относительно a вдоль (dx, dy) */
{
    const body_t *a = &g->b[c->a], *b = &g->b[c->b];
    float vx = b->vx - b->w * (c->y - b->y) - a->vx + a->w * (c->y - a->y);
    float vy = b->vy + b->w * (c->x - b->x) - a->vy - a->w * (c->x - a->x);
    return vx * dx + vy * dy;
}

static float eff_mass(const con_t *c, float dx, float dy)
{
    const body_t *a = &g->b[c->a], *b = &g->b[c->b];
    float ra = (c->x - a->x) * dy - (c->y - a->y) * dx, rb = (c->x - b->x) * dy - (c->y - b->y) * dx;
    return 1 / (a->im + b->im + a->ii * ra * ra + b->ii * rb * rb);
}

static void solve(int n_prev)
{
    for (int i = 0; i < g->nc; i++) {
        con_t *c = &g->c[i];
        c->mn = eff_mass(c, c->nx, c->ny);
        c->mt = eff_mass(c, -c->ny, c->nx);
        c->bias = 0.2f / H * fmaxf(0, -c->sep - 0.4f);
        bool fresh = true;
        for (int k = 0; k < n_prev; k++) {
            const con_t *p = &g->prev[k];
            if (p->a != c->a || p->b != c->b || p->id != c->id) continue;
            c->pn = c->old = p->pn;
            c->pt = p->pt;
            fresh = false;
            break;
        }
        float vn = rel(c, c->nx, c->ny);
        if (fresh && vn < -80 && (g->b[c->a].kind == K_HAM || g->b[c->b].kind == K_HAM)) c->bias = fmaxf(c->bias, -0.25f * vn);
    }
    for (int i = 0; i < g->nc; i++) {
        con_t *c = &g->c[i];
        push(c, c->nx * c->pn - c->ny * c->pt, c->ny * c->pn + c->nx * c->pt);
    }
    for (int it = 0; it < ITER; it++)
        for (int i = 0; i < g->nc; i++) {
            con_t *c = &g->c[i];
            float p = fmaxf(0, c->pn + c->mn * (c->bias - rel(c, c->nx, c->ny))), d = p - c->pn;
            c->pn = p;
            push(c, c->nx * d, c->ny * d);
            float lim = 0.55f * c->pn;
            p = ar_clamp(c->pt - c->mt * rel(c, -c->ny, c->nx), -lim, lim);
            d = p - c->pt;
            c->pt = p;
            push(c, -c->ny * d, c->nx * d);
        }
}

/* ---------- удары, взрывы, поломки ---------- */

static void explode(float x, float y);

static void destroy(body_t *b)
{
    float x = b->x, y = b->y;
    int kind = b->kind, type = b->type;
    char s[16];
    b->kind = K_NONE;                    /* сначала убрать: взрыв может вернуться сюда же */
    if (kind == K_ROBOT) {
        g->robots--;
        ar_score += 100;
        ar_pop(x, y - 16, 0xFFD60A, "+100");
        ar_burst(x, y, 18, 0xB8C8DC, 260);
        ar_burst(x, y, 8, 0xFFD60A, 200);
        ar_beep2(520, 180, 60);
    } else if (kind == K_BLOCK) {
        ar_score += MAT[type].score;
        snprintf(s, sizeof(s), "+%d", MAT[type].score);
        ar_burst(x, y, 9, MAT[type].hi, 180);
        ar_burst(x, y, 5, MAT[type].lo, 150);
        ar_beep(type == M_ICE ? 1500 : type == M_WOOD ? 420 : 240, 25);
        if (type == M_TNT) explode(x, y);
        else ar_pop(x, y, 0xFFFFFF, s);
    } else if (kind == K_HAM) {
        ar_burst(x, y, 8, 0xFFFFFF, 90);
    }
}

static void explode(float x, float y)
{
    g->awake = true;
    g->calm = 0;
    ar_burst(x, y, 26, 0xFFB02E, 380);
    ar_burst(x, y, 14, 0xFF453A, 260);
    ar_shake(9);
    ar_beep2(160, 80, 110);
    for (int i = 1; i < N_BODY; i++) {
        body_t *b = &g->b[i];
        float dx = b->x - x, dy = b->y - y, d = sqrtf(dx * dx + dy * dy) + 1, k = 1 - d / BOOM_R;
        if (b->kind == K_NONE || k <= 0) continue;
        b->vx += dx / d * 420 * k;
        b->vy += dy / d * 420 * k - 60 * k;
        b->w += ar_rnd(-4, 4) * k;
        b->drone = false;
        if (b->kind == K_HAM) continue;
        b->hp -= 4.2f * k;
        if (b->hp <= 0) destroy(b);
    }
}

static void hurt(int i, float dv)
{
    body_t *b = &g->b[i];
    if (i == 0 || b->kind == K_NONE) return;
    if (b->kind == K_HAM) {
        if (!b->hit && dv > 5) {
            b->hit = true;
            b->t = 0;
            if (g->next_t > 0.8f) g->next_t = 0.8f;
            ar_beep(300, 25);
        }
        return;
    }
    if (dv > 12) b->drone = false;
    if (dv < 60) return;
    b->hp -= (dv - 40) / 100;
    if (b->hp <= 0) destroy(b);
}

static void physics(void)
{
    int n_prev = g->nc;
    memcpy(g->prev, g->c, sizeof(con_t) * n_prev);
    if (find_contacts() && !g->awake) {
        g->awake = true;
        g->calm = 0;
        find_contacts();
    }
    for (int i = 1; i < N_BODY; i++) {
        body_t *b = &g->b[i];
        if (b->kind != K_NONE && !b->drone && (g->awake || b->kind == K_HAM)) b->vy += GRAV * H;
    }
    solve(n_prev);
    float top = 0;
    for (int i = 1; i < N_BODY; i++) {
        body_t *b = &g->b[i];
        if (b->kind == K_NONE || (!g->awake && b->kind != K_HAM)) continue;
        b->x += b->vx * H;
        b->y += b->vy * H;
        b->a += b->w * H;
        if (b->kind == K_HAM && b->hit) b->w *= 0.985f;
        b->w *= 0.999f;
        if (b->kind != K_HAM) top = fmaxf(top, fabsf(b->vx) + fabsf(b->vy) + 12 * fabsf(b->w));
    }
    for (int i = 0; i < g->nc; i++) {    /* сила удара — прибавка импульса за шаг */
        const con_t c = g->c[i];
        float j = c.pn - c.old;
        if (j <= 0) continue;
        float da = j * g->b[c.a].im, db = j * g->b[c.b].im;
        hurt(c.a, da);
        hurt(c.b, db);
    }
    if (!g->awake) return;
    g->calm = top < 9 ? g->calm + H : 0;
    if (g->calm < 0.4f) return;
    g->awake = false;
    for (int i = 1; i < N_BODY; i++) if (g->b[i].kind != K_HAM) g->b[i].vx = g->b[i].vy = g->b[i].w = 0;
}

/* ---------- уровни ---------- */

static float rf(void)                    /* своя случайность: повтор уровня — та же крепость */
{
    g->rnd = g->rnd * 1103515245u + 12345u;
    return (float)(g->rnd >> 16 & 1023) / 1024;
}

static int stuff(void)
{
    float stone = ar_clamp((g->level - 2) * 0.07f, 0, 0.5f), q = rf();
    return q < stone ? M_STONE : q < stone + (g->level < 3 ? 0.5f : 0.3f) ? M_ICE : M_WOOD;
}

static void block(float x, float y, float hw, float hh, int m)
{
    body_t *b = add(K_BLOCK, m, x, y, hw, hh, 0, MAT[m].dens);
    if (b) b->hp = MAT[m].hp;
}

static void robot(float x, float base)
{
    body_t *b = add(K_ROBOT, (int)(rf() * 3), x, base - 13, 13, 13, 0, 0.7f);
    if (!b) return;
    b->hp = 1.2f + fminf(g->level * 0.12f, 2.4f);
    g->robots++;
}

static void drone(float x, float y)
{
    robot(x, y + 13);
    for (int i = 1; i < N_BODY; i++) if (g->b[i].kind == K_ROBOT && g->b[i].x == x && g->b[i].y == y) g->b[i].drone = true;
}

static float hut(float x, float base, float w, float h)  /* две стойки и балка; вернёт верх */
{
    int m = stuff();
    block(x - w / 2 + 6, base - h / 2, 6, h / 2, m);
    block(x + w / 2 - 6, base - h / 2, 6, h / 2, m);
    block(x, base - h - 5, w / 2 + 4, 5, stuff());
    return base - h - 10;
}

static void build(void)
{
    float y, x = 316 + rf() * 16;
    for (int i = 1; i < N_BODY; i++) g->b[i].kind = K_NONE;
    g->robots = 0;
    g->rnd = g->seed;
    int l = g->level, kind = l <= 7 ? l - 1 : (int)(rf() * 7);
    switch (kind) {
    case 0:                              /* домик */
        y = hut(x, GROUND, 78, 48);
        robot(x, GROUND);
        robot(x, y);
        break;
    case 1:                              /* две башенки */
        robot(x - 46, hut(x - 46, GROUND, 52, 42));
        robot(x + 46, hut(x + 46, GROUND, 52, 78));
        robot(x + 46, GROUND);
        break;
    case 2:                              /* два этажа */
        y = hut(x, GROUND, 84, 46);
        robot(x, GROUND);
        robot(x, y);
        robot(x, hut(x, y, 66, 42));
        break;
    case 3:                              /* пирамида */
        for (int r = 0; r < 3; r++)
            for (int i = 0; i < 4 - r; i++) block(x - 45 + r * 14 + i * 28, GROUND - 13 - r * 26, 13.5f, 13, r == 0 && i == 1 ? M_TNT : stuff());
        robot(x - 3, GROUND - 78);
        robot(x + 72, GROUND);
        break;
    case 4:                              /* стена и двор */
        block(x - 72, GROUND - 42, 9, 42, l < 8 ? M_WOOD : M_STONE);
        robot(x - 44, GROUND);
        y = hut(x + 24, GROUND, 88, 50);
        robot(x + 24, GROUND);
        robot(x + 4, y);
        block(x + 46, y - 14, 12, 14, M_TNT);
        break;
    case 5:                              /* мост */
        block(x - 62, GROUND - 32, 8, 32, stuff());
        block(x + 62, GROUND - 32, 8, 32, stuff());
        block(x, GROUND - 32, 8, 32, stuff());
        block(x - 37, GROUND - 70, 36, 6, stuff());
        block(x + 37, GROUND - 70, 36, 6, stuff());
        robot(x - 32, GROUND);
        robot(x + 32, GROUND);
        robot(x, hut(x, GROUND - 76, 60, 40));
        break;
    default:                             /* столб и бочка */
        block(x - 20, GROUND - 14, 14, 14, M_TNT);
        for (int i = 1; i < 5; i++) block(x - 20, GROUND - 14 - i * 28, 15, 14, stuff());
        robot(x - 20, GROUND - 140 + 14 - 14);
        robot(x + 50, hut(x + 50, GROUND, 62, 40));
        robot(x + 50, GROUND);
        break;
    }
    if (l >= 5 && rf() < 0.6f) drone(230 + rf() * 40, 130 + rf() * 50);
    if (l >= 10 && rf() < 0.5f) drone(330 + rf() * 40, 120 + rf() * 30);
    /* хомяки: на первых уровнях знакомимся с породами */
    g->n_queue = 3 + (g->robots > 3);
    for (int i = 0; i < g->n_queue; i++) g->queue[i] = i == 0 && l <= N_TYPE ? l - 1 : (int)(rf() * (l < N_TYPE ? l : N_TYPE));
    g->pos = 0;
    g->nc = 0;
    g->n_trail = 0;
    g->awake = g->drag = false;
    g->ready = true;
    g->load = 0;
    g->win_t = g->lose_t = 0;
    g->next_t = 0;
}

static void next_level(void)
{
    char b[32];
    g->level++;
    g->seed = esp_random();
    build();
    snprintf(b, sizeof(b), "Уровень %d", g->level);
    ar_title(b, 0xFFFFFF);
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->lives = 3;
    g->b[0] = (body_t){ .x = AR_C, .y = GROUND + 60, .hw = 600, .hh = 60, .kind = K_BLOCK };
    ar_bg_begin();
    ar_bg_radial(0xFFC98A, 0x4A5CB8);
    ar_disc(330, 120, 34, 0xFFF0C0);
    for (int i = 0; i < 3; i++) {        /* облака */
        float x = 110 + i * 105, y = 128 - (i == 1) * 52;
        ar_ellipse(x, y, 34, 9, 0xFFE8D0);
        ar_disc(x - 8, y - 6, 12, 0xFFE8D0);
        ar_disc(x + 10, y - 4, 9, 0xFFE8D0);
    }
    for (int i = 0; i < 4; i++) ar_ellipse(40 + i * 130, 380, 110, 96 - (i & 1) * 34, 0x7C78B8);
    for (int i = 0; i < 5; i++) ar_ellipse(-10 + i * 120, 384, 90, 44 + (i & 1) * 18, 0x5C8A6A);
    ar_rect(AR_C, GROUND + 60, 470, 120, 0, 0x7A4E30);
    ar_rect(AR_C, GROUND + 7, 470, 14, 0, 0x6CC04A);
    for (int i = 0; i < 24; i++) ar_disc(10 + i * 20, GROUND + 14, 7, 0x6CC04A);
    ar_ellipse(AR_C, GROUND + 44, 92, 19, 0x4A2C1A);     /* нора, где ждут хомяки */
    for (int i = 0; i < 9; i++) ar_disc(90 + i * 37, GROUND + 30 + (i * 23) % 40, 3, 0x9A6A44);
    ar_ellipse(AR_C, GROUND + 44, 90, 17, 0x4A2C1A);
    ar_bg_end();
    next_level();
    return true;
}

/* ---------- ход игры ---------- */

static body_t *flying(void)
{
    for (int i = 1; i < N_BODY; i++) if (g->b[i].kind == K_HAM && !g->b[i].used) return &g->b[i];
    return NULL;
}

static void launch(void)
{
    int type = g->queue[g->pos++];
    body_t *b = add(K_HAM, type, SL_X + g->px, SL_Y + g->py, 0, 0, type == T_HEAVY ? 17 : 13, type == T_HEAVY ? 2.4f : 1.5f);
    g->ready = false;
    g->next_t = 99;
    g->n_trail = 0;
    g->trail_t = 0;
    ar_beep2(400, 900, 40);
    if (!b) return;
    b->vx = -g->px * POWER;
    b->vy = -g->py * POWER;
}

static void ability(body_t *b)
{
    if (b->hit && b->type != T_BOMB) return;
    b->used = true;
    switch (b->type) {
    case T_DASH:
        b->vx *= 1.8f;
        b->vy *= 1.8f;
        ar_burst(b->x, b->y, 12, 0x7FC8FF, 160);
        ar_beep2(700, 1500, 40);
        break;
    case T_TRIO:
        for (int i = -1; i <= 1; i += 2) {
            body_t *k = add(K_HAM, T_TRIO, b->x - b->vy * 0.05f * i, b->y + b->vx * 0.05f * i, 0, 0, 11, 1.5f);
            if (!k) continue;
            k->vx = b->vx - b->vy * 0.2f * i;
            k->vy = b->vy + b->vx * 0.2f * i;
            k->used = true;
        }
        ar_beep2(900, 1200, 40);
        break;
    case T_BOMB: {
        float x = b->x, y = b->y;
        b->kind = K_NONE;
        explode(x, y);
        break;
    }
    default:
        b->vx *= 0.15f;
        b->vy = 760;
        ar_beep2(900, 200, 50);
        break;
    }
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) {
        body_t *b = flying();
        if (b && !g->ready) { ability(b); return; }
        g->sx = x;
        g->sy = y;
        g->drag = true;
        g->px = g->py = 0;
    } else if (g->drag) {
        float dx = x - g->sx, dy = y - g->sy, d = sqrtf(dx * dx + dy * dy);
        if (d > PULL) { dx *= PULL / d; dy *= PULL / d; }
        g->px = fminf(dx, 10);
        g->py = fminf(dy, 50);
        if (ev != AR_UP) return;
        g->drag = false;
        if (g->ready && g->win_t <= 0 && g->px < -12) launch();
        g->px = g->py = 0;
    }
}

static void step(float dt)
{
    char s[40];
    g->time += dt;
    if (g->load < 1) g->load = fminf(1, g->load + dt * 5);
    g->acc = fminf(g->acc + dt, 0.05f);
    while (g->acc >= H) {
        g->acc -= H;
        physics();
    }
    int hams = 0;
    for (int i = 1; i < N_BODY; i++) {
        body_t *b = &g->b[i];
        if (b->kind == K_NONE) continue;
        bool out = b->x < -30 || b->x > 500 || b->y > 520;
        if (b->kind == K_ROBOT) {
            if (out || (b->y > 330 && (b->x > 430 || b->x < 40))) destroy(b);
            continue;
        }
        if (b->kind != K_HAM) {
            if (out) b->kind = K_NONE;
            continue;
        }
        b->t += dt;
        if (b->hit && b->type == T_BOMB && !b->used && b->t > 0.7f) { ability(b); continue; }
        if (out) b->kind = K_NONE;
        else if (b->t > (b->hit ? 2.0f : 6.0f)) destroy(b);
        else hams++;
    }
    g->trail_t -= dt;
    body_t *f = NULL;
    for (int i = 1; i < N_BODY && !f; i++) if (g->b[i].kind == K_HAM && !g->b[i].hit) f = &g->b[i];
    if (f && g->trail_t <= 0 && g->n_trail < N_TRAIL) {
        g->trail_t = 0.045f;
        g->trail[g->n_trail][0] = f->x;
        g->trail[g->n_trail++][1] = f->y;
    }

    if (g->win_t > 0) {
        g->win_t -= dt;
        if (g->win_t <= 0) next_level();
        return;
    }
    if (g->robots <= 0) {
        int left = g->n_queue - g->pos, bonus = 50 * g->level + 150 * left;
        ar_score += bonus;
        snprintf(s, sizeof(s), "Победа! +%d", bonus);
        ar_title(s, 0xFFD60A);
        ar_jingle(true);
        g->win_t = 1.7f;
        g->ready = false;
        return;
    }
    if (!g->ready && g->pos < g->n_queue) {
        if (!hams) g->next_t = fminf(g->next_t, 0.25f);
        g->next_t -= dt;
        if (g->next_t <= 0) {
            g->ready = true;
            g->load = 0;
            ar_beep(620, 20);
        }
    }
    if (g->pos < g->n_queue || hams) return;
    g->lose_t += dt;                     /* хомяки кончились: ждём, пока всё уляжется */
    if (g->awake && g->lose_t < 4) return;
    if (g->lose_t < 0.6f) return;
    if (--g->lives <= 0) { ar_over(); return; }
    ar_title("Ещё разок!", 0xFF8A7A);
    ar_beep2(400, 220, 120);
    build();
}

/* ---------- картинки ---------- */

static void hamster(float x, float y, float r, float rot, int type, float fuse)
{
    float c = cosf(rot), s = sinf(rot);
#define P(u, v) x + ((u) * c - (v) * s) * r, y + ((u) * s + (v) * c) * r
    ar_disc(P(-0.62f, -0.72f), r * 0.3f, 0xC87A3A);
    ar_disc(P(0.62f, -0.72f), r * 0.3f, 0xC87A3A);
    ar_disc(x, y, r, 0xE89A4C);
    ar_half(x, y, r * 1.06f, rot + AR_PI + 0.12f, HELMET[type]);
    ar_disc(P(-0.3f, -0.62f), r * 0.16f, ar_mix(HELMET[type], 0xFFFFFF, 0.6f));
    ar_disc(P(-0.4f, 0.4f), r * 0.4f, 0xFFF0DC);
    ar_disc(P(0.45f, 0.4f), r * 0.4f, 0xFFF0DC);
    ar_disc(P(-0.36f, 0.02f), r * 0.17f, 0x201410);
    ar_disc(P(0.42f, 0.02f), r * 0.17f, 0x201410);
    ar_disc(P(0.04f, 0.26f), r * 0.14f, 0xE0607A);
    if (type == T_BOMB) ar_disc(P(0, -1.15f), r * (0.2f + 0.2f * fuse), fuse > 0.5f ? 0xFFF0A0 : 0xFFB02E);
    if (type == T_HEAVY) ar_line(P(-0.5f, -0.98f), P(0.5f, -0.98f), r * 0.2f, 0xFFD60A);
#undef P
}

static void quad(float x, float y, float hw, float hh, float a, uint32_t c)
{
    float s = sinf(a), k = cosf(a);
    float p[8] = { x - k * hw + s * hh, y - s * hw - k * hh, x + k * hw + s * hh, y + s * hw - k * hh,
                   x + k * hw - s * hh, y + s * hw + k * hh, x - k * hw - s * hh, y - s * hw + k * hh };
    ar_poly(p, 4, c);
}

static void draw_block(const body_t *b)
{
    float s = sinf(b->a), c = cosf(b->a), u = fmaxf(b->hw, b->hh) - 5, v = fminf(b->hw, b->hh);
    bool tall = b->hh > b->hw;
    float ax = tall ? -s : c, ay = tall ? c : s;         /* вдоль длинной стороны */
    quad(b->x, b->y, b->hw, b->hh, b->a, MAT[b->type].lo);
    quad(b->x, b->y, b->hw - 1.6f, b->hh - 1.6f, b->a, MAT[b->type].c);
    if (b->type == M_TNT) {
        ar_line(b->x - c * 8, b->y - s * 8, b->x + c * 8, b->y + s * 8, 7, 0xFFE24A);
        ar_line(b->x - c * 4, b->y - s * 4, b->x + c * 4, b->y + s * 4, 3, 0x301010);
        return;
    }
    float o = v > 8 ? -v * 0.45f : -1;   /* блик или волокна */
    ar_line(b->x - ax * u - ay * o, b->y - ay * u + ax * o, b->x + ax * u * 0.4f - ay * o, b->y + ay * u * 0.4f + ax * o, 1.8f, MAT[b->type].hi);
    if (b->hp < MAT[b->type].hp * 0.6f) {                /* трещина */
        ar_line(b->x - v * 0.8f, b->y - v * 0.3f, b->x, b->y + v * 0.2f, 1.6f, MAT[b->type].lo);
        ar_line(b->x, b->y + v * 0.2f, b->x + v * 0.7f, b->y - v * 0.6f, 1.6f, MAT[b->type].lo);
    }
}

static void draw_robot(float x, float y, float a, float k, int look, bool fly, float t)
{
    static const uint32_t C[3] = { 0x5E7A9A, 0x7A6A9A, 0x4E8A8A };
    float s = sinf(a) * k, c = cosf(a) * k;
#define P(u, v) x + (u) * c - (v) * s, y + (u) * s + (v) * c
    ar_line(P(0, -12), P(0, -20), 2 * k, 0x3A4658);
    if (fly) ar_line(P(-15 * cosf(t * 30), -20), P(15 * cosf(t * 30), -20), 3 * k, 0xE4ECF8);
    else ar_disc(P(0, -20), 3 * k, sinf(t * 6 + x) > 0 ? 0xFF453A : 0x8A2018);
    quad(x, y, 13 * k, 13 * k, a, 0x2A3444);
    quad(x, y, 11.4f * k, 11.4f * k, a, C[look % 3]);
    ar_line(P(-6, -3), P(6, -3), 9 * k, 0x18202C);
    ar_disc(P(-5, -3), 2.8f * k, 0xFF5A3A);
    ar_disc(P(5, -3), 2.8f * k, 0xFF5A3A);
    ar_line(P(-5, 7), P(5, 7), 3 * k, 0xD8E2F0);
    ar_line(P(-1.5f, 7), P(1.5f, 7), 3 * k, 0x2A3444);
#undef P
}

static void draw(void)
{
    float hx = SL_X, hy = SL_Y;
    if (g->drag && g->ready) { hx += g->px; hy += g->py; }
    for (int i = 0; i < g->n_trail; i++) ar_disc(g->trail[i][0], g->trail[i][1], i % 2 ? 2 : 3, 0xFFF4E0);
    if (g->drag && g->ready && g->px < -12)              /* куда полетит */
        for (int i = 1; i < 15; i++) {
            float t = i * 0.05f, x = hx - g->px * POWER * t, y = hy - g->py * POWER * t + GRAV * t * t / 2;
            if (y > GROUND) break;
            ar_disc(x, y, 4.2f - i * 0.16f, 0xFFFFFF);
        }
    /* рогатка: дальний рог, резинка, хомяк, ближний рог */
    ar_line(SL_X + 9, SL_Y - 4, SL_X + 2, SL_Y + 32, 8, 0x6A3C1C);
    if (g->ready) {
        float k = 1 - g->load;
        ar_line(SL_X + 9, SL_Y - 2, hx - 8, hy + 3, 5, 0x3A2018);
        hamster(hx, hy + 60 * k, g->queue[g->pos] == T_HEAVY ? 17 : 13, 0, g->queue[g->pos], sinf(g->time * 9) * 0.5f + 0.5f);
        ar_line(SL_X - 11, SL_Y - 2, hx - 8, hy + 3, 5, 0x5A3020);
    } else {
        ar_line(SL_X - 11, SL_Y - 2, SL_X + 9, SL_Y - 2, 4, 0x5A3020);
    }
    ar_line(SL_X - 11, SL_Y - 4, SL_X, SL_Y + 32, 9, 0x8A5228);
    ar_line(SL_X, SL_Y + 30, SL_X, GROUND + 2, 11, 0x8A5228);

    for (int i = 1; i < N_BODY; i++) if (g->b[i].kind == K_BLOCK) draw_block(&g->b[i]);
    for (int i = 1; i < N_BODY; i++) {
        const body_t *b = &g->b[i];
        if (b->kind == K_ROBOT) draw_robot(b->x, b->y, b->a, 1, b->type, b->drone, g->time);
    }
    for (int i = 1; i < N_BODY; i++) {
        const body_t *b = &g->b[i];
        if (b->kind == K_HAM) hamster(b->x, b->y, b->r, b->hit ? b->a : atan2f(b->vy, fabsf(b->vx) + 1), b->type, b->hit ? sinf(b->t * 40) * 0.5f + 0.5f : 0);
    }
    int from = g->pos + (g->ready ? 1 : 0), n = g->n_queue - from;
    for (int i = 0; i < n; i++)
        hamster(AR_C + (i - (n - 1) / 2.0f) * 34, GROUND + 45 - 2 * fabsf(sinf(g->time * 3 + i)), 11, 0, g->queue[from + i], 0);
    if (g->ready && g->level <= N_TYPE && g->pos == 0 && !g->drag)
        ar_text(AR_C, 226, &pip_font_20, 0x4A2430, g->level == 1 && g->lives == 3 && g->time < 4 ? "Потяни назад и отпусти" : HINT[g->queue[0]]);
    ar_hud(28, g->lives);
}

static void art(float x, float y, float t)
{
    float q = fmodf(t * 0.7f, 1), px = x - 66 + 96 * q, py = y + 20 - 200 * q * (1 - q);
    quad(x, y + 62, 88, 8, 0, 0x6CC04A);
    quad(x + 30, y + 32, 5, 23, 0, 0xD8964A);
    quad(x + 72, y + 32, 5, 23, 0, 0xD8964A);
    quad(x + 51, y + 4, 28, 5, 0, 0x9FE4FF);
    draw_robot(x + 51, y + 38, 0, 1.1f, 0, false, t);
    draw_robot(x + 51, y - 15, 0.1f * sinf(t * 4), 1.1f, 1, false, t);
    ar_line(x - 58, y + 14, x - 66, y + 34, 7, 0x6A3C1C);
    ar_line(x - 78, y + 14, x - 68, y + 34, 8, 0x8A5228);
    ar_line(x - 68, y + 32, x - 68, y + 56, 9, 0x8A5228);
    for (int i = 1; i < 6; i++) {
        float k = q - i * 0.05f;
        if (k > 0) ar_disc(x - 66 + 96 * k, y + 20 - 200 * k * (1 - k), 4 - i * 0.5f, 0xFFF4E0);
    }
    hamster(px, py, 19, 1.4f * (q - 0.5f), T_DASH, 0);
}

extern const ar_cover_t cover_hamster;

const arc_game_t arc_hamster = {
    .name = "Хомяки",
    .how = "Потяни назад и отпусти.\nКоснись в полёте — умение.\nСломай всех роботов!",
    .key = "arc_hamster", .color = 0xFF9F3A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_hamster,
};
