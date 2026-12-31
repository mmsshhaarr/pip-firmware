/*
 * «Колобок»: собери все крошки в лабиринте и не попадись зайцу, волку, медведю
 * и лисе. Пирожок в углу — и Колобок сам гоняет зверей. Свайп задаёт поворот,
 * боковые ходы ведут на другую сторону. Каждый уровень — новый лабиринт.
 *
 * Лабиринт — решётка узлов 9×9, обрезанная кругом. Сначала есть все ходы, потом
 * случайные симметричные пары убираются, пока из каждого узла остаётся не
 * меньше двух дорог и всё связано: тупиков не бывает.
 */
#include "arcade.h"

#define G      9
#define NN     (G * G)
#define CELL   48.0f
#define N_ANIM 4
#define FLOOR_C 0x1E160E                 /* лесная тропинка */

enum { D_RIGHT, D_DOWN, D_LEFT, D_UP };
enum { M_OUT, M_HUNT, M_SCARED, M_EYES };

typedef struct { int at, to, dir; float p; } walk_t;     /* идём из at в to, p — пройденная доля */
typedef struct { walk_t w; int mode; float wait; } beast_t;

typedef struct {
    bool node[NN], edge[NN][4];
    uint8_t dot[NN], mid[NN][2];         /* крошки в узлах (2 — пирожок) и посередине ходов вправо и вниз */
    walk_t me;
    beast_t b[N_ANIM];
    float sx, sy, scare, time, ready, dead, phase, berry_t, cx, cy;
    int want, lives, level, left, eaten, berry;
    bool down;
} st_t;
static st_t *g;

static const int DX[4] = { 1, 0, -1, 0 }, DY[4] = { 0, 1, 0, -1 };
static const uint32_t FUR[N_ANIM] = { 0xD8DCE8, 0x8A96AC, 0xA86A3C, 0xFF7A1E };

static float nx(int n) { return AR_C + (n % G - G / 2) * CELL; }
static float ny(int n) { return AR_C + (n / G - G / 2) * CELL; }

/* Сосед узла; из боковых узлов ход ведёт на другую сторону */
static int side(int n, int d)
{
    int x = n % G + DX[d], y = n / G + DY[d];
    if (y < 0 || y >= G) return -1;
    if (x < 0 || x >= G) return y == G / 2 ? y * G + (x + G) % G : -1;
    return y * G + x;
}

static int degree(int n) { return g->edge[n][0] + g->edge[n][1] + g->edge[n][2] + g->edge[n][3]; }

static void set_edge(int n, int d, bool on)
{
    int m = side(n, d);
    if (m < 0 || !g->node[n] || !g->node[m]) return;
    g->edge[n][d] = g->edge[m][(d + 2) % 4] = on;
}

static bool linked(void)
{
    int st[NN], k = 0, seen = 0, all = 0;
    bool was[NN] = { false };
    st[k++] = NN / 2;
    was[NN / 2] = true;
    while (k) {
        int n = st[--k];
        seen++;
        for (int d = 0; d < 4; d++) {
            int m = side(n, d);
            if (g->edge[n][d] && !was[m]) {
                was[m] = true;
                st[k++] = m;
            }
        }
    }
    for (int i = 0; i < NN; i++) all += g->node[i];
    return seen == all;
}

static void build(void)
{
    static const uint32_t WALLS[] = { 0x3FA84A, 0xD08A2A, 0x4FA8D8, 0x9A6AD8, 0xD85A78 }   /* лес: лето, осень, зима, ночь, ягоды */;
    memset(g->edge, 0, sizeof(g->edge));
    for (int i = 0; i < NN; i++) {
        int x = i % G - G / 2, y = i / G - G / 2;
        g->node[i] = x * x + y * y <= 18;
    }
    for (int i = 0; i < NN; i++) for (int d = 0; d < 2; d++) set_edge(i, d, true);
    for (int k = 0; k < 130; k++) {
        int n = ar_irnd(NN), d = ar_irnd(4), m = side(n, d);
        if (m < 0 || !g->edge[n][d] || (n / G == G / 2 && abs(n % G - G / 2) + (d != D_UP && d != D_DOWN) >= G / 2)) continue;
        int n2 = n / G * G + G - 1 - n % G, d2 = d == D_RIGHT ? D_LEFT : d == D_LEFT ? D_RIGHT : d;   /* отражение */
        set_edge(n, d, false);
        set_edge(n2, d2, false);
        int m2 = side(n2, d2);
        if (degree(n) < 2 || degree(m) < 2 || degree(n2) < 2 || degree(m2) < 2 || !linked()) {
            set_edge(n, d, true);
            set_edge(n2, d2, true);
        }
    }

    uint32_t c = WALLS[(g->level - 1) % 5];
    ar_bg_begin();
    ar_bg_radial(ar_mix(c, 0x000000, 0.62f), ar_mix(c, 0x000000, 0.8f));
    for (int pass = 0; pass < 2; pass++)             /* сначала кант, потом сам ход */
        for (int i = 0; i < NN; i++)
            for (int d = 0; d < 2; d++) {
                if (!g->edge[i][d]) continue;
                int m = side(i, d);
                bool wrap = d == D_RIGHT && m < i;
                float w = pass ? 30 : 37;
                uint32_t q = pass ? FLOOR_C : ar_mix(c, 0xFFFFFF, 0.25f);
                ar_line(nx(i), ny(i), wrap ? AR_W + 30 : nx(m), ny(wrap ? i : m), w, q);
                if (wrap) ar_line(-30, ny(m), nx(m), ny(m), w, q);
            }
    ar_bg_end();
}

static void place(void)
{
    int start = (G - 2) * G + G / 2;
    g->me = (walk_t){ start, start, D_LEFT, 0 };
    g->want = -1;
    for (int i = 0; i < N_ANIM; i++) {
        g->b[i].w = (walk_t){ NN / 2, NN / 2, D_UP, 0 };
        g->b[i].mode = M_OUT;
        g->b[i].wait = 0.3f + i * 2.4f;
    }
    g->scare = 0;
    g->ready = 1.3f;
    g->phase = 0;
}

static void pie(float x, float y, float k)
{
    ar_ellipse(x, y + 1, 12 * k, 8 * k, 0xA8641E);
    ar_ellipse(x, y - 0.5f, 11 * k, 7 * k, 0xF0A848);
    ar_line(x - 6 * k, y - 1, x + 6 * k, y - 1, 2 * k, 0xC87A28);
}

/* Крошки живут в фоне: так каждый кадр перерисовываются только герои */
static void paint_dots(void)
{
    ar_bg_begin();
    for (int i = 0; i < NN; i++) {
        if (g->dot[i] == 1) ar_disc(nx(i), ny(i), 3, 0xFFE8B8);
        else if (g->dot[i] == 2) pie(nx(i), ny(i), 1);
        if (g->mid[i][0]) ar_disc(nx(i) + CELL / 2, ny(i), 3, 0xFFE8B8);
        if (g->mid[i][1]) ar_disc(nx(i), ny(i) + CELL / 2, 3, 0xFFE8B8);
    }
    ar_bg_end();
}

static void next_level(void)
{
    char b[32];
    g->level++;
    build();
    memset(g->dot, 0, sizeof(g->dot));
    memset(g->mid, 0, sizeof(g->mid));
    g->left = 0;
    int start = (G - 2) * G + G / 2;
    for (int i = 0; i < NN; i++) {
        if (!g->node[i]) continue;
        if (i != start && i != NN / 2) {
            g->dot[i] = 1;
            g->left++;
        }
        for (int d = 0; d < 2; d++)
            if (g->edge[i][d] && side(i, d) > i) {
                g->mid[i][d] = 1;
                g->left++;
            }
    }
    static const int PIE[4] = { G + 1, 2 * G - 2, (G - 2) * G + 1, (G - 1) * G - 2 };
    for (int i = 0; i < 4; i++) if (g->node[PIE[i]]) g->dot[PIE[i]] = 2;
    paint_dots();
    g->berry = -1;
    g->berry_t = 9;
    place();
    snprintf(b, sizeof(b), "Уровень %d", g->level);
    ar_title(b, 0xFFFFFF);
    ar_beep2(520, 780, 90);
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->lives = 3;
    next_level();
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) {
        g->sx = x;
        g->sy = y;
        g->down = true;
        return;
    }
    if (ev == AR_UP) {
        g->down = false;
        return;
    }
    float dx = x - g->sx, dy = y - g->sy;
    if (!g->down || dx * dx + dy * dy < 20 * 20) return;
    g->want = fabsf(dx) > fabsf(dy) ? (dx > 0 ? D_RIGHT : D_LEFT) : (dy > 0 ? D_DOWN : D_UP);
    g->sx = x;                           /* можно вести дальше, не отрывая палец */
    g->sy = y;
}

static void pos(const walk_t *w, float *x, float *y)
{
    float d = w->at == w->to ? 0 : w->p * CELL;
    *x = nx(w->at) + DX[w->dir] * d;
    *y = ny(w->at) + DY[w->dir] * d;
    /* ход сквозь край длиннее на вид: выезжаем за экран и появляемся с другой стороны */
    if (w->at != w->to && abs(w->at % G - w->to % G) > 1) {
        float q = w->p * 2;
        *x = q < 1 ? nx(w->at) + DX[w->dir] * q * 62 : nx(w->to) - DX[w->dir] * (2 - q) * 62;
    }
}

static bool can(int n, int d) { return d >= 0 && g->edge[n][d]; }

/* Съеденное закрашиваем цветом хода прямо в фоне */
static void eat(int kind, float x, float y)
{
    ar_bg_begin();
    ar_disc(x, y, kind == 2 ? 14 : 5, FLOOR_C);
    ar_bg_end();
    g->left--;
    g->eaten++;
    ar_score += kind == 2 ? 50 : 10;
    if (kind == 2) {
        g->scare = fmaxf(2.5f, 6.5f - g->level * 0.4f);
        g->phase = 0;
        for (int i = 0; i < N_ANIM; i++) {
            beast_t *b = &g->b[i];
            if (b->mode != M_HUNT) continue;
            b->mode = M_SCARED;
            if (b->w.at != b->w.to) {    /* развернуть на месте */
                walk_t w = b->w;
                b->w = (walk_t){ w.to, w.at, (w.dir + 2) % 4, 1 - w.p };
            }
        }
        ar_beep2(500, 1000, 70);
    } else {
        ar_beep(g->eaten & 1 ? 420 : 520, 14);
    }
}

static void walk_me(float dt)
{
    walk_t *w = &g->me;
    float v = (128 + fminf(g->level * 5, 30)) / CELL;
    if (w->at != w->to && g->want == (w->dir + 2) % 4) {      /* развернуться можно всегда */
        *w = (walk_t){ w->to, w->at, g->want, 1 - w->p };
        g->want = -1;
    }
    if (w->at == w->to) {
        if (can(w->at, g->want)) {
            w->dir = g->want;
            g->want = -1;
        }
        if (!can(w->at, w->dir)) return;
        w->to = side(w->at, w->dir);
        w->p = 0;
    }
    float p0 = w->p;
    w->p += v * dt;
    if (p0 < 0.5f && w->p >= 0.5f) {
        int d = w->dir, n = d == D_RIGHT || d == D_DOWN ? w->at : w->to;
        if (abs(w->at % G - w->to % G) <= 1 && g->mid[n][d & 1]) {
            g->mid[n][d & 1] = 0;
            eat(1, nx(n) + (d & 1 ? 0 : CELL / 2), ny(n) + (d & 1 ? CELL / 2 : 0));
        }
    }
    if (w->p < 1) return;
    w->p -= 1;
    w->at = w->to;
    if (g->dot[w->at]) {
        int k = g->dot[w->at];
        g->dot[w->at] = 0;
        eat(k, nx(w->at), ny(w->at));
    }
    if (g->berry == w->at) {
        char b[24];
        int pts = 100 * (g->level < 10 ? g->level : 10);
        g->berry = -1;
        g->berry_t = ar_rnd(12, 18);
        ar_score += pts;
        snprintf(b, sizeof(b), "+%d", pts);
        ar_pop(nx(w->at), ny(w->at) - 18, 0xFF6A8A, b);
        ar_beep2(900, 1400, 50);
    }
    if (can(w->at, g->want)) {
        w->dir = g->want;
        g->want = -1;
    }
    if (can(w->at, w->dir)) {
        w->to = side(w->at, w->dir);
    } else {
        w->to = w->at;
        w->p = 0;
    }
}

/* Куда хочет зверь: у каждого свой нрав */
static int target(int i)
{
    static const int HOME[N_ANIM] = { G + 1, 2 * G - 2, (G - 2) * G + 1, (G - 1) * G - 2 };
    int me = g->me.at;
    if (g->b[i].mode == M_EYES) return NN / 2;
    if (fmodf(g->phase, 24) < 5 && i != 1) return HOME[i];    /* передышка: разбегаются по углам */
    if (i == 1) return me;                                    /* волк идёт по следу */
    if (i == 3) {                                             /* лиса забегает вперёд */
        for (int k = 0; k < 3; k++) {
            int m = side(me, g->me.dir);
            if (m < 0 || !g->node[m]) break;
            me = m;
        }
        return me;
    }
    if (i == 0) return ar_irnd(3) ? me : ar_irnd(NN);         /* заяц мечется */
    int dx = nx(me) - nx(g->b[i].w.at), dy = ny(me) - ny(g->b[i].w.at);
    return dx * dx + dy * dy > 130 * 130 ? me : HOME[i];      /* медведь ленится вблизи */
}

static void walk_beast(int i, float dt)
{
    beast_t *b = &g->b[i];
    walk_t *w = &b->w;
    if (b->wait > 0) {
        b->wait -= dt;
        if (b->wait <= 0 && b->mode == M_OUT) b->mode = M_HUNT;
        return;
    }
    static const float V[N_ANIM] = { 96, 90, 78, 92 };
    float v = (V[i] + fminf(g->level * 8, 56)) / CELL;
    if (b->mode == M_SCARED) v *= 0.55f;
    if (b->mode == M_EYES) v = 260 / CELL;
    if (w->at != w->to) {
        w->p += v * dt;
        if (w->p < 1) return;
        w->p -= 1;
        w->at = w->to;
    }
    if (b->mode == M_EYES && w->at == NN / 2) {
        b->mode = M_OUT;
        b->wait = 1.2f;
        w->to = w->at;
        w->p = 0;
        return;
    }
    int t = target(i), best = -1;
    float bd = 1e9f;
    for (int d = 0; d < 4; d++) {
        if (!g->edge[w->at][d]) continue;
        if (d == (w->dir + 2) % 4 && degree(w->at) > 1) continue;
        int m = side(w->at, d);
        float dx = nx(m) - nx(t), dy = ny(m) - ny(t), q = dx * dx + dy * dy;
        if (b->mode == M_SCARED) q = ar_rnd(0, 1);
        if (q < bd) {
            bd = q;
            best = d;
        }
    }
    if (best < 0) return;
    w->dir = best;
    w->to = side(w->at, best);
}

static void step(float dt)
{
    g->time += dt;
    if (g->dead > 0) {
        g->dead -= dt;
        if (g->dead <= 0) {
            if (g->lives <= 0) {
                ar_over();
                return;
            }
            place();
        }
        return;
    }
    if (g->ready > 0) {
        g->ready -= dt;
        return;
    }
    g->phase += dt;
    if (g->scare > 0) {
        g->scare -= dt;
        if (g->scare <= 0) {
            for (int i = 0; i < N_ANIM; i++) if (g->b[i].mode == M_SCARED) g->b[i].mode = M_HUNT;
        }
    }
    g->berry_t -= dt;
    if (g->berry_t <= 0) {               /* малинка появляется и пропадает */
        if (g->berry >= 0) {
            g->berry = -1;
            g->berry_t = ar_rnd(10, 16);
        } else {
            int n = ar_irnd(NN);
            if (g->node[n] && n != g->me.at) {
                g->berry = n;
                g->berry_t = 9;
            }
        }
    }
    walk_me(dt);
    if (g->left <= 0) {
        int bonus = 100 * g->level;
        char b[32];
        ar_score += bonus;
        ar_jingle(true);
        if (g->level % 2 == 0 && g->lives < 5) g->lives++;
        next_level();
        snprintf(b, sizeof(b), "Собрал всё! +%d", bonus);
        ar_title(b, 0xFFD60A);
        return;
    }
    float x, y, bx, by;
    pos(&g->me, &x, &y);
    for (int i = 0; i < N_ANIM; i++) {
        beast_t *b = &g->b[i];
        walk_beast(i, dt);
        if (b->mode == M_EYES || b->mode == M_OUT) continue;
        pos(&b->w, &bx, &by);
        if ((bx - x) * (bx - x) + (by - y) * (by - y) > 21 * 21) continue;
        if (b->mode == M_SCARED) {
            char s[24];
            int n = 1;
            for (int k = 0; k < N_ANIM; k++) n += g->b[k].mode == M_EYES;
            b->mode = M_EYES;
            ar_score += 100 << n;
            snprintf(s, sizeof(s), "+%d", 100 << n);
            ar_pop(bx, by - 16, 0x9FE8FF, s);
            ar_burst(bx, by, 12, FUR[i], 200);
            ar_beep2(600 + n * 150, 900 + n * 150, 50);
        } else {
            g->lives--;
            g->dead = 1.5f;
            g->cx = x;
            g->cy = y;
            ar_shake(8);
            ar_burst(x, y, 20, 0xFFC860, 220);
            ar_jingle(false);
            return;
        }
    }
}

static void bun(float x, float y, float r, int dir, float t, bool scared)
{
    float roll = 0.12f * sinf(t * 14), lx = DX[dir] * r * 0.24f, ly = DY[dir] * r * 0.2f;
    ar_disc(x, y, r, 0xB87420);
    ar_disc(x - r * 0.04f, y - r * 0.06f, r * 0.93f, 0xF5B84A);
    ar_disc(x - r * 0.3f, y - r * 0.42f, r * 0.24f, 0xFFDC90);
    ar_disc(x - r * 0.55f + lx, y + r * 0.22f + ly, r * 0.2f, 0xFF8A60);
    ar_disc(x + r * 0.55f + lx, y + r * 0.22f + ly, r * 0.2f, 0xFF8A60);
    for (int i = -1; i <= 1; i += 2) {
        ar_disc(x + i * r * 0.32f + lx, y - r * 0.14f + ly, r * 0.22f, 0xFFFFFF);
        ar_disc(x + i * r * 0.32f + lx * 1.4f, y - r * 0.12f + ly * 1.4f, r * 0.12f, 0x201408);
    }
    if (scared) ar_disc(x + lx, y + r * 0.42f + ly, r * 0.2f, 0x7A2A18);
    else ar_arc(x + lx, y + r * 0.18f + ly, r * 0.36f, fmaxf(1.6f, r * 0.13f), 0.3f + roll, AR_PI - 0.3f + roll, 0x7A2A18);
}

/* 0 заяц, 1 волк, 2 медведь, 3 лиса */
static void beast(float x, float y, float r, int i, int mode, float t)
{
    uint32_t c = mode == M_SCARED ? (g && g->scare < 1.8f && fmodf(t, 0.3f) < 0.15f ? 0xFFFFFF : 0xB79AE8) : FUR[i];
    uint32_t dk = ar_mix(c, 0x000000, 0.3f);
    if (mode != M_EYES) {
        for (int s = -1; s <= 1; s += 2) {
            if (i == 0) {
                ar_line(x + s * r * 0.35f, y - r * 0.5f, x + s * r * 0.5f, y - r * 1.45f, r * 0.42f, c);
                ar_line(x + s * r * 0.37f, y - r * 0.6f, x + s * r * 0.48f, y - r * 1.35f, r * 0.16f, 0xFF9AB0);
            } else if (i == 2) {
                ar_disc(x + s * r * 0.68f, y - r * 0.68f, r * 0.36f, dk);
            } else {
                float p[6] = { x + s * r * 0.1f, y - r * 0.6f, x + s * r * 0.9f, y - r * 1.3f, x + s * r * 0.95f, y - r * 0.2f };
                ar_poly(p, 3, dk);
            }
        }
        ar_disc(x, y, r, c);
        if (i == 3 || i == 1) ar_ellipse(x, y + r * 0.45f, r * 0.62f, r * 0.42f, mode == M_SCARED ? 0xE4D8FF : 0xF4F0EC);
        else ar_ellipse(x, y + r * 0.4f, r * 0.42f, r * 0.34f, mode == M_SCARED ? 0xE4D8FF : i ? 0xE0B484 : 0xFFFFFF);
        ar_ellipse(x, y + r * 0.24f, r * 0.17f, r * 0.13f, i == 0 ? 0xFF7A9A : 0x20140E);
        if (mode == M_SCARED) ar_line(x - r * 0.25f, y + r * 0.58f, x + r * 0.25f, y + r * 0.58f, r * 0.14f, 0x5A3A9A);
        if (i == 0 && mode != M_SCARED) ar_rect(x, y + r * 0.56f, r * 0.26f, r * 0.26f, 0, 0xE8E8F0);
    }
    for (int s = -1; s <= 1; s += 2) {
        ar_disc(x + s * r * 0.38f, y - r * 0.14f, r * 0.25f, 0xFFFFFF);
        ar_disc(x + s * r * 0.34f, y - r * 0.1f, r * 0.13f, mode == M_SCARED ? 0xB79AE8 : 0x101018);
    }
}

static void draw(void)
{
    float x, y;
    if (g->berry >= 0 && (g->berry_t > 2 || fmodf(g->berry_t, 0.3f) < 0.18f)) {
        x = nx(g->berry);
        y = ny(g->berry);
        for (int i = 0; i < 6; i++) ar_disc(x + 5 * cosf(i * 1.047f), y + 2 + 5 * sinf(i * 1.047f), 4.2f, 0xE8285A);
        ar_disc(x, y + 2, 4, 0xFF6A8A);
        ar_ellipse(x, y - 7, 6, 3, 0x5BD63A);
    }
    if (g->dead > 0) {
        float k = ar_clamp(g->dead / 1.2f, 0, 1);
        bun(g->cx, g->cy, 15 * k + 1, D_DOWN, g->time * 3, true);
    } else {
        pos(&g->me, &x, &y);
        bun(x, y, 15, g->me.dir, g->time, false);
    }
    for (int i = 0; i < N_ANIM; i++) {
        pos(&g->b[i].w, &x, &y);
        if (g->b[i].wait > 0) y += 3 * sinf(g->time * 6 + i);
        beast(x, y, 13.5f, i, g->b[i].mode, g->time);
    }
    /* счёт живёт на «крышке» круга, жизни — внизу */
    char b[16];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C + 1, 13, &pip_font_20, 0x000000, b);
    ar_text(AR_C, 12, &pip_font_20, 0xFFFFFF, b);
    for (int i = 0; i < g->lives; i++) ar_disc(AR_C + (i - (g->lives - 1) / 2.0f) * 15, 455, 5.5f, 0xF5B84A);
}

static void art(float x, float y, float t)
{
    ar_line(x - 92, y + 6, x + 92, y + 6, 62, 0x5AC864);
    ar_line(x - 92, y + 6, x + 92, y + 6, 54, FLOOR_C);
    for (int i = 0; i < 4; i++) {
        float d = 34 + i * 26 - fmodf(t * 40, 26);
        if (d > 22 && d < 88) ar_disc(x + d, y + 6, 4, 0xFFE8B8);
    }
    float b = 2 * sinf(t * 9);
    beast(x - 78, y + 8 - b, 19, 1, M_HUNT, t);
    beast(x - 34, y + 8 + b, 19, 3, M_HUNT, t);
    bun(x + 16, y + 6, 23, D_RIGHT, t, false);
    pie(x, y - 62, 1.7f);
    pie(x, y + 74, 1.7f);
}

extern const ar_cover_t cover_bun;

const arc_game_t arc_bun = {
    .name = "Колобок",
    .how = "Свайп — повернуть.\nСъешь все крошки!\nПирожок пугает зверей",
    .key = "arc_bun", .color = 0xF5B84A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_bun,
};
