/*
 * «Колбочки»: переливай жидкости, пока в каждой колбе не останется один цвет.
 * Лить можно на такой же цвет или в пустую колбу. Время не ограничено; кнопки
 * внизу — ход назад, лишняя колба (одна на уровень) и начать заново. Пройденные
 * уровни помнятся: счёт — это сколько уровней решено.
 *
 * Каждая раскладка проверяется решателем, поэтому тупиковых уровней нет.
 */
#include "arcade.h"

#define N_TUBE  13
#define CAP     4
#define HW      15.0f                /* колба внутри: половина ширины */
#define DEEP    108.0f               /* глубина */
#define N_P     9                    /* вершин у внутреннего контура */
#define N_UNDO  250
#define HASH    8192
#define DEPTH   160
#define BTN_Y   413.0f

typedef struct { uint8_t c[CAP], n; } tube_t;
typedef struct { tube_t t[N_TUBE]; } board_t;
typedef struct { uint8_t from, to, k; } move_t;
typedef struct {
    board_t b, start, path[DEPTH];
    uint8_t at[DEPTH];               /* решатель: какой ход пробуем на этой глубине */
    uint32_t seen[HASH];
    bool dark[N_TUBE][CAP], dark0[N_TUBE][CAP];     /* непрозрачные слои — «?» */
    move_t undo[N_UNDO];
    float x[N_TUBE], y[N_TUBE], lift[N_TUBE], cork[N_TUBE], shake[N_TUBE];
    int nt, colors, level, n_undo, sel, queued;
    move_t mv;
    float mt, pour_t, win, time, stuck;
    bool moving, extra;
} st_t;
static st_t *g;

static const uint32_t COL[11] = { 0, 0xF03048, 0x2E86FF, 0xFFD02A, 0x2FC45A, 0xA450F0, 0xFF8420, 0x38D8E8, 0xFF7EC0, 0x9C6238, 0xB8EC48 };

/* ---------- правила ---------- */

static int run(const tube_t *t)          /* сколько одинаковых сверху */
{
    int k = 0;
    while (k < t->n && t->c[t->n - 1 - k] == t->c[t->n - 1]) k++;
    return k;
}

static bool done(const tube_t *t) { return t->n == CAP && run(t) == CAP; }

static int can_pour(const board_t *b, int from, int to)  /* сколько перельётся */
{
    const tube_t *a = &b->t[from], *d = &b->t[to];
    if (from == to || !a->n || d->n == CAP || done(a)) return 0;
    if (d->n && d->c[d->n - 1] != a->c[a->n - 1]) return 0;
    int k = run(a);
    return k < CAP - d->n ? k : CAP - d->n;
}

static void pour(board_t *b, int from, int to, int k)
{
    tube_t *a = &b->t[from], *d = &b->t[to];
    while (k-- > 0) d->c[d->n++] = a->c[--a->n];
}

static bool solved(const board_t *b)
{
    for (int i = 0; i < g->nt; i++) if (b->t[i].n && !done(&b->t[i])) return false;
    return true;
}

/* Ход имеет смысл: не переливать одноцветное в пустую и пустые не перебирать */
static bool useful(const board_t *b, int from, int to)
{
    if (!can_pour(b, from, to)) return false;
    if (b->t[to].n) return true;
    if (run(&b->t[from]) == b->t[from].n) return false;
    for (int i = 0; i < to; i++) if (!b->t[i].n) return false;
    return true;
}

static uint32_t hash_of(const board_t *b)        /* порядок колб не важен */
{
    uint32_t h = 0x9E3779B9;
    for (int i = 0; i < g->nt; i++) {
        uint32_t k = 1;
        for (int j = 0; j < b->t[i].n; j++) k = k * 16 + b->t[i].c[j];
        k *= 0x85EBCA6B; k ^= k >> 13; k *= 0xC2B2AE35; k ^= k >> 16;
        h += k;
    }
    return h | 1;
}

static bool solvable(const board_t *b)
{
    int d = 0, nodes = 0, n2 = g->nt * g->nt;
    memset(g->seen, 0, sizeof(g->seen));
    g->path[0] = *b;
    g->at[0] = 0;
    while (d >= 0 && nodes < 5000) {
        if (g->at[d] >= n2) { d--; continue; }
        int m = g->at[d]++, from = m / g->nt, to = m % g->nt;
        if (!useful(&g->path[d], from, to)) continue;
        if (d + 1 >= DEPTH) { d--; continue; }
        g->path[d + 1] = g->path[d];
        pour(&g->path[d + 1], from, to, can_pour(&g->path[d], from, to));
        if (solved(&g->path[d + 1])) return true;
        uint32_t h = hash_of(&g->path[d + 1]), i = h % HASH;
        while (g->seen[i] && g->seen[i] != h) i = (i + 1) % HASH;
        if (g->seen[i]) continue;
        g->seen[i] = h;
        nodes++;
        g->at[++d] = 0;
    }
    return false;
}

/* ---------- уровни ---------- */

static void layout(void)
{
    int top = g->nt > 5 ? (g->nt + 1) / 2 : g->nt;
    for (int i = 0; i < g->nt; i++) {
        int row = i >= top, n = row ? g->nt - top : top, k = row ? i - top : i;
        float gap = n > 6 ? 46 : n > 5 ? 52 : 58;
        g->x[i] = AR_C + (k - (n - 1) / 2.0f) * gap;
        g->y[i] = g->nt > 5 ? (row ? 254 : 96) : 176;    /* горлышко */
    }
}

static void reset(void)
{
    g->b = g->start;
    memcpy(g->dark, g->dark0, sizeof(g->dark));
    g->nt = g->colors + 2;
    g->extra = false;
    g->n_undo = 0;
    g->sel = g->queued = -1;
    g->moving = false;
    g->win = g->stuck = 0;
    memset(g->cork, 0, sizeof(g->cork));
    memset(g->lift, 0, sizeof(g->lift));
    layout();
}

static void new_level(void)
{
    char s[40];
    int l = ++g->level;
    g->colors = l == 1 ? 2 : l < 4 ? 3 : 4 + (l - 4) / 3;
    if (g->colors > 10) g->colors = 10 - (l % 3 == 0) * 2;      /* дальше чередуем */
    g->nt = g->colors + 2;
    bool secret = l >= 8 && l % 4 == 0;
    for (int t = 0; t < 12; t++) {
        uint8_t bag[40];
        int n = g->colors * CAP;
        for (int i = 0; i < n; i++) bag[i] = 1 + i / CAP;
        for (int i = n - 1; i > 0; i--) {
            int k = ar_irnd(i + 1);
            uint8_t q = bag[i]; bag[i] = bag[k]; bag[k] = q;
        }
        memset(&g->start, 0, sizeof(g->start));
        for (int i = 0; i < n; i++) {
            tube_t *a = &g->start.t[i / CAP];
            a->c[a->n++] = bag[i];
        }
        bool ready = false;
        for (int i = 0; i < g->colors; i++) ready |= done(&g->start.t[i]);
        if (!ready && solvable(&g->start)) break;
    }
    memset(g->dark0, 0, sizeof(g->dark0));
    if (secret) for (int i = 0; i < g->colors; i++) for (int k = 0; k < CAP - 1; k++) g->dark0[i][k] = true;
    reset();
    snprintf(s, sizeof(s), secret ? "Уровень %d: тайна" : "Уровень %d", l);
    ar_title(s, 0xFFFFFF);
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->level = (int)pip_store_get("arc_flask", 0);
    ar_score = g->level;
    ar_bg_begin();
    ar_bg_radial(0x2C4A6E, 0x0C1424);
    ar_bg_end();
    new_level();
    return true;
}

/* ---------- ход игры ---------- */

static void reveal(int i)
{
    tube_t *t = &g->b.t[i];
    for (int k = t->n - 1; k >= 0 && t->c[k] == t->c[t->n - 1]; k--) g->dark[i][k] = false;
}

static void begin(int from, int to)
{
    g->mv = (move_t){ from, to, can_pour(&g->b, from, to) };
    /* одинаковые, но ещё закрытые слои вместе не льются */
    int seen = 0;
    while (seen < g->mv.k && !g->dark[from][g->b.t[from].n - 1 - seen]) seen++;
    if (seen > 0) g->mv.k = seen;
    g->moving = true;
    g->mt = 0;
    g->pour_t = 0.14f + 0.13f * g->mv.k;
    g->sel = -1;
}

static void finish(void)
{
    move_t m = g->mv;
    g->moving = false;
    pour(&g->b, m.from, m.to, m.k);
    if (g->n_undo == N_UNDO) memmove(g->undo, g->undo + 1, sizeof(move_t) * --g->n_undo);
    g->undo[g->n_undo++] = m;
    reveal(m.from);
    if (done(&g->b.t[m.to])) {
        ar_burst(g->x[m.to], g->y[m.to], 22, COL[g->b.t[m.to].c[0]], 260);
        ar_beep2(880, 1320, 60);
    }
    if (solved(&g->b)) {
        ar_score = g->level;
        ar_save();
        ar_title("Готово!", 0xFFD60A);
        ar_jingle(true);
        for (int i = 0; i < g->nt; i++) if (g->b.t[i].n) ar_burst(g->x[i], g->y[i] + 40, 10, COL[g->b.t[i].c[0]], 300);
        g->win = 1.6f;
        return;
    }
    g->stuck = 1;
    for (int i = 0; i < g->nt; i++) for (int k = 0; k < g->nt; k++) if (useful(&g->b, i, k)) g->stuck = 0;
    if (g->stuck > 0) {
        ar_title("Ходов нет", 0xFF8A7A);
        ar_beep2(400, 260, 100);
    }
}

static void press(int i)
{
    if (g->moving) { g->queued = i; return; }
    if (g->sel < 0) {
        if (g->b.t[i].n && !done(&g->b.t[i])) {
            g->sel = i;
            ar_beep(620, 15);
        } else {
            g->shake[i] = 1;
        }
    } else if (g->sel == i) {
        g->sel = -1;
        ar_beep(480, 15);
    } else if (can_pour(&g->b, g->sel, i)) {
        begin(g->sel, i);
    } else {                             /* сюда нельзя: берём эту */
        g->shake[g->sel] = 1;
        g->sel = g->b.t[i].n && !done(&g->b.t[i]) ? i : -1;
        ar_beep(220, 30);
    }
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev != AR_DOWN || g->win > 0) return;
    if (y > BTN_Y - 30) {
        if (g->moving) return;
        g->sel = -1;
        g->stuck = 0;
        if (x < AR_C - 34) {             /* ход назад */
            if (!g->n_undo) return;
            move_t m = g->undo[--g->n_undo];
            pour(&g->b, m.to, m.from, m.k);
            ar_beep(520, 25);
        } else if (x > AR_C + 34) {
            reset();
            ar_beep2(600, 400, 40);
        } else if (!g->extra && g->nt < N_TUBE) {
            g->extra = true;
            memset(&g->b.t[g->nt], 0, sizeof(tube_t));
            g->nt++;
            layout();
            ar_beep2(700, 1000, 40);
        }
        return;
    }
    int hit = -1;
    float best = 1e9f;
    for (int i = 0; i < g->nt; i++) {
        float dx = fabsf(x - g->x[i]), dy = y - g->y[i];
        if (dy > -26 && dy < DEEP + 28 && dx < best && dx < 32) { best = dx; hit = i; }
    }
    if (hit >= 0) press(hit);
}

static void step(float dt)
{
    g->time += dt;
    for (int i = 0; i < g->nt; i++) {
        g->lift[i] += ((g->sel == i ? 1 : 0) - g->lift[i]) * fminf(1, dt * 18);
        if (g->shake[i] > 0) g->shake[i] -= dt * 4;
        bool d = done(&g->b.t[i]);
        g->cork[i] = d ? fminf(1, g->cork[i] + dt * 5) : 0;
    }
    if (g->win > 0) {
        g->win -= dt;
        if (g->win <= 0) new_level();
        return;
    }
    if (!g->moving) return;
    float was = g->mt;
    g->mt += dt;
    if (was < 0.17f && g->mt >= 0.17f) ar_beep(340 + 60 * g->b.t[g->mv.to].n, (int)(g->pour_t * 900));
    if (g->mt >= 0.17f + g->pour_t + 0.15f) {
        finish();
        int q = g->queued;
        g->queued = -1;
        if (q >= 0 && g->win <= 0) press(q);
    }
}

/* ---------- жидкость ---------- */

/* Часть выпуклого контура между горизонталями y0 и y1; вернёт число вершин */
static int band(const float (*p)[2], int n, float y0, float y1, float (*o)[2])
{
    float a[20][2], (*src)[2] = NULL;
    int m = 0;
    for (int side = 0; side < 2; side++) {
        const float (*in)[2] = side ? (const float (*)[2])a : p;
        int cnt = side ? m : n, k = 0;
        float lim = side ? y1 : y0, sg = side ? -1 : 1;
        src = side ? o : a;
        for (int i = 0; i < cnt; i++) {
            const float *u = in[i], *v = in[(i + 1) % cnt];
            float du = (u[1] - lim) * sg, dv = (v[1] - lim) * sg;
            if (du >= 0) { src[k][0] = u[0]; src[k++][1] = u[1]; }
            if ((du >= 0) != (dv >= 0)) {
                float q = du / (du - dv);
                src[k][0] = u[0] + (v[0] - u[0]) * q;
                src[k++][1] = lim;
            }
        }
        m = k;
    }
    return m;
}

static float area(const float (*p)[2], int n)
{
    float s = 0;
    for (int i = 0; i < n; i++) s += p[i][0] * p[(i + 1) % n][1] - p[(i + 1) % n][0] * p[i][1];
    return fabsf(s) / 2;
}

#define UNIT ((2 * HW * (DEEP - HW - 16) + AR_PI * HW * HW / 2) / CAP)

static void shape(float x, float y, float a, float (*p)[2])     /* внутренний контур, (x, y) — середина горлышка */
{
    float c = cosf(a), s = sinf(a);
    for (int i = 0; i < N_P; i++) {
        float u, v;
        if (i < 2) { u = i ? HW : -HW; v = 0; }
        else { float q = (i - 2) * AR_PI / 6; u = HW * cosf(q); v = DEEP - HW + HW * sinf(q); }
        p[i][0] = x + u * c - v * s;
        p[i][1] = y + u * s + v * c;
    }
}

static float level_of(const float (*p)[2], float vol)    /* на какой высоте поверхность */
{
    float lo = 1e9f, hi = -1e9f, o[20][2];
    for (int i = 0; i < N_P; i++) { lo = fminf(lo, p[i][1]); hi = fmaxf(hi, p[i][1]); }
    float y0 = lo, y1 = hi;
    for (int i = 0; i < 11; i++) {
        float m = (y0 + y1) / 2;
        if (area((const float (*)[2])o, band(p, N_P, m, hi + 1, o)) > vol) y0 = m;
        else y1 = m;
    }
    return (y0 + y1) / 2;
}

static void outline(float x, float y, float a, uint32_t c)       /* стекло снаружи */
{
    float cs = cosf(a), sn = sinf(a), p[18];
    for (int i = 0; i < 9; i++) {
        float u, v;
        if (i < 2) { u = i ? HW + 3 : -HW - 3; v = -2; }
        else { float q = (i - 2) * AR_PI / 6; u = (HW + 3) * cosf(q); v = DEEP - HW + (HW + 3) * sinf(q); }
        p[i * 2] = x + u * cs - v * sn;
        p[i * 2 + 1] = y + u * sn + v * cs;
    }
    ar_poly(p, 9, c);
}

static void draw_tube(int id, float x, float y, float a, const tube_t *t, float vol, bool lit)
{
    float p[N_P][2], o[20][2];
    float cs = cosf(a), sn = sinf(a);
    shape(x, y, a, p);
    outline(x, y, a, lit ? 0xE8F4FF : 0x7E9CC0);
    ar_poly(&p[0][0], N_P, 0x16243A);
    float bot = -1e9f;
    for (int i = 0; i < N_P; i++) bot = fmaxf(bot, p[i][1]);
    float low = bot + 1;
    for (int i = 0; i < CAP && i < vol - 0.01f; i++) {
        float top = level_of((const float (*)[2])p, fminf(i + 1, vol) * UNIT);
        int n = band((const float (*)[2])p, N_P, top, low + 0.6f, o);
        bool dk = id >= 0 && g->dark[id][i];
        uint32_t c = dk ? 0x4A5870 : COL[t->c[i]];
        if (n >= 3) ar_poly(&o[0][0], n, c);
        if (dk) ar_text(x, (top + low) / 2, &pip_font_20, 0xA8B8D0, "?");
        else if (i + 1 >= vol - 0.01f && a == 0) ar_ellipse(x, top + 1, HW, 3.5f, ar_mix(c, 0xFFFFFF, 0.4f));
        low = top;
    }
    ar_alpha(0.35f);                     /* блик и ободок */
    ar_line(x - 9 * cs - 14 * sn, y - 9 * sn + 14 * cs, x - 9 * cs - 86 * sn, y - 9 * sn + 86 * cs, 4, 0xFFFFFF);
    ar_alpha(1);
    ar_line(x - (HW + 3) * cs, y - (HW + 3) * sn, x + (HW + 3) * cs, y + (HW + 3) * sn, 5, lit ? 0xFFFFFF : 0xB8CCE8);
}

static float ease(float k) { k = ar_clamp(k, 0, 1); return k * k * (3 - 2 * k); }

static void draw(void)
{
    float vols[N_TUBE];
    const move_t m = g->mv;
    float part = g->moving ? ar_clamp((g->mt - 0.17f) / g->pour_t, 0, 1) : 0;
    for (int i = 0; i < g->nt; i++) vols[i] = g->b.t[i].n;
    for (int i = 0; i < g->nt; i++) {
        if (g->moving && i == m.from) continue;
        float x = g->x[i] + (g->shake[i] > 0 ? 5 * sinf(g->shake[i] * 25) * g->shake[i] : 0), y = g->y[i] - 20 * g->lift[i];
        tube_t t = g->b.t[i];
        if (g->moving && i == m.to) {
            for (int k = 0; k < m.k; k++) t.c[t.n + k] = g->b.t[m.from].c[g->b.t[m.from].n - 1];
            vols[i] += m.k * part;
        }
        draw_tube(i, x, y, 0, &t, vols[i], g->sel == i);
        if (g->cork[i] > 0) {
            float cy = y - 4 - 24 * (1 - ease(g->cork[i]));
            ar_rect(x, cy, 27, 15, 4, 0x9A6A3C);
            ar_rect(x, cy - 3, 27, 8, 4, 0xD09A60);
        }
    }
    if (g->moving) {                     /* колба подлетает, наклоняется и льёт через край */
        const tube_t *t = &g->b.t[m.from];
        float vol = t->n - m.k * part, dir = g->x[m.to] > g->x[m.from] || (g->x[m.to] == g->x[m.from] && g->x[m.to] < AR_C) ? 1 : -1;
        float lx = g->x[m.to] - dir * 3, ly = g->y[m.to] - 14, lo = 0, hi = 1.75f, p[N_P][2], o[20][2];
        for (int i = 0; i < 10; i++) {   /* угол, при котором жидкость у самого края */
            float a = (lo + hi) / 2;
            shape(0, 0, dir * a, p);
            float edge = HW * sinf(a);   /* высота нижней губы */
            if (area((const float (*)[2])o, band((const float (*)[2])p, N_P, edge, 999, o)) > vol * UNIT) lo = a;
            else hi = a;
        }
        float k = g->mt < 0.17f ? ease(g->mt / 0.17f) : ease((0.17f + g->pour_t + 0.15f - g->mt) / 0.15f), a = dir * hi * k;
        float px = lx - dir * HW * cosf(hi), py = ly - HW * sinf(hi);
        float x = g->x[m.from] + (px - g->x[m.from]) * k, y = g->y[m.from] - 20 * (1 - k) * (g->mt < 0.17f) + (py - g->y[m.from]) * k;
        if (part > 0.02f && part < 1) {
            shape(g->x[m.to], g->y[m.to], 0, p);
            float to = level_of((const float (*)[2])p, fmaxf(0.05f, vols[m.to]) * UNIT);
            ar_line(lx, ly, g->x[m.to], ly + 12, 6, COL[t->c[t->n - 1]]);
            ar_line(g->x[m.to], ly + 12, g->x[m.to], to, 6, COL[t->c[t->n - 1]]);
        }
        draw_tube(m.from, x, y, fabsf(a) < 0.001f ? 0.001f : a, t, vol, true);
    }
    char s[32];
    snprintf(s, sizeof(s), "Уровень %d", g->level);
    ar_text(AR_C, 34, &pip_font_20, 0xC8DCF8, s);
    float pulse = g->stuck > 0 ? 3 * sinf(g->time * 9) : 0;
    for (int i = -1; i <= 1; i++) {
        bool on = i < 0 ? g->n_undo > 0 : i == 0 ? !g->extra : g->n_undo > 0;
        ar_disc(AR_C + i * 68, BTN_Y, 24 + pulse, on ? 0x3A5E8C : 0x1E2E48);
        ar_text(AR_C + i * 68, BTN_Y, &pip_font_20, on ? 0xFFFFFF : 0x5A6E8C, i < 0 ? PIP_SYMBOL_UNDO : i == 0 ? LV_SYMBOL_PLUS : LV_SYMBOL_REFRESH);
    }
}

static void art(float x, float y, float t)
{
    static const tube_t T[3] = { { { 1, 1, 2 }, 3 }, { { 3, 3, 3, 3 }, 4 }, { { 4, 2, 4 }, 3 } };
    for (int i = 0; i < 3; i++) {
        float px = x + (i - 1) * 50;
        ar_rect(px, y, 34, 116, 15, 0x7E9CC0);
        for (int k = 0; k < T[i].n; k++) ar_rect(px, y + 42 - k * 24, 28, 23, 4, COL[T[i].c[k]]);
    }
}

extern const ar_cover_t cover_flask;

const arc_game_t arc_flask = {
    .name = "Колбочки",
    .how = "Коснись колбы, потом другой:\nжидкость перельётся.\nВ каждой — один цвет!",
    .key = "arc_flask", .color = 0x4CB8FF,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_flask,
};
