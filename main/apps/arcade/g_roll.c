/*
 * «Катись!»: кати предметы по круглому столу. Два одинаковых столкнулись —
 * получился следующий: горошина, клюква, орех, мандарин, теннисный мяч, клубок,
 * футбольный мяч, арбуз, глобус, луна, солнце. Новый предмет сам подкатывается
 * к такому же, поэтому слияния идут цепочкой. Стол чуть наклонён от игрока;
 * докатится куча до красной черты — конец.
 */
#include "arcade.h"

#define N_BALL  52
#define N_KIND  11
#define ANY     N_KIND               /* радужный шар: сольётся с первым встречным */
#define N_FEAT  22
#define TABLE_R 226.0f
#define LINE_Y  350.0f
#define HOME_Y  398.0f
#define H       (1.0f / 120)

typedef struct { float x, y, z, r; uint32_t c; } feat_t;       /* пятно на шаре: куда смотрит, радиус в долях */
typedef struct {
    float x, y, vx, vy, r, age, grow;
    float m[3][3];                   /* поворот; столбцы — оси шара */
    int kind;
    bool on, live;                   /* live — уже ударился обо что-нибудь */
} ball_t;
typedef struct {
    ball_t b[N_BALL];
    feat_t f[N_KIND + 1][N_FEAT];
    int nf[N_KIND + 1];
    int cur, next, throws, combo, best;
    float hx, load, combo_t, warn, acc, time;
    bool aim;
} st_t;
static st_t *g;

static const float RAD[N_KIND + 1] = { 17, 22, 27, 33, 39, 46, 53, 61, 70, 79, 88, 22 };
static const uint32_t COL[N_KIND + 1] = { 0x86D64A, 0xE02A48, 0xB87840, 0xFF9626, 0xD2F03C, 0xFF7CB4, 0xF4F4F8, 0x4CB84C, 0x3A8CF0, 0xD8D4C4, 0xFFCC2A, 0xFFFFFF };

/* ---------- как выглядят предметы ---------- */

static void feat(int kind, float lon, float lat, float r, uint32_t c)
{
    if (g->nf[kind] >= N_FEAT) return;
    g->f[kind][g->nf[kind]++] = (feat_t){ cosf(lat) * sinf(lon), sinf(lat), cosf(lat) * cosf(lon), r, c };
}

static void make_looks(void)
{
    feat(0, 0.4f, 0.3f, 0.2f, 0x5AA82A);
    feat(1, 0.3f, -0.4f, 0.42f, 0x8E1430);
    feat(1, 0.3f, -0.4f, 0.2f, 0xFFB0A0);
    feat(2, 0.2f, -0.9f, 0.85f, 0xE8C490);
    feat(2, 0.2f, 1.5f, 0.2f, 0x6A3E1C);
    feat(3, 0.3f, -0.6f, 0.34f, 0x3FA83A);
    feat(3, 0.3f, -0.6f, 0.12f, 0x7A5A2A);
    for (int i = 0; i < 6; i++) feat(3, i * 1.05f, 0.5f + 0.3f * (i & 1), 0.07f, 0xE87812);
    for (int i = 0; i < 18; i++) feat(4, i * AR_PI / 9, 0.75f * sinf(i * AR_PI / 4.5f), 0.1f, 0xFFFFFF);
    for (int i = 0; i < 20; i++) {       /* клубок: две обмотки */
        float a = i * AR_PI / 5;
        feat(5, i < 10 ? a : a + 0.3f, (i < 10 ? 0.7f : -0.7f) * sinf(a), 0.13f, i < 10 ? 0xFFC0DC : 0xD84C8C);
    }
    feat(6, 0, 1.57f, 0.32f, 0x20222C);
    feat(6, 0, -1.57f, 0.32f, 0x20222C);
    for (int i = 0; i < 10; i++) feat(6, i * AR_PI / 5, i & 1 ? 0.46f : -0.46f, 0.32f, 0x20222C);
    for (int i = 0; i < 20; i++) feat(7, (i / 4) * 1.257f + 0.12f * (i & 1), -0.9f + (i % 4) * 0.6f, 0.2f, 0x1E7A34);
    static const float LAND[9][3] = { { 0.2f, -0.6f, 0.42f }, { 0.5f, 0.1f, 0.3f }, { 0.6f, 0.5f, 0.2f }, { 2.0f, -0.5f, 0.36f }, { 2.5f, -0.2f, 0.4f },
                                      { 2.3f, 0.5f, 0.32f }, { 4.0f, -0.6f, 0.5f }, { 4.6f, -0.2f, 0.3f }, { 5.0f, 0.6f, 0.24f } };
    for (int i = 0; i < 9; i++) feat(8, LAND[i][0], LAND[i][1], LAND[i][2], i & 1 ? 0x5CC85A : 0x46B04C);
    feat(8, 0, -1.57f, 0.3f, 0xFFFFFF);
    feat(8, 0, 1.57f, 0.36f, 0xFFFFFF);
    for (int i = 0; i < 12; i++) feat(9, i * 2.4f, -1.2f + i * 0.22f, 0.12f + 0.08f * (i % 3), i & 1 ? 0xB4AE9C : 0xC4BEAC);
    for (int s = 0; s < 2; s++) {        /* у солнца два лица — спереди и сзади */
        float o = s * AR_PI;
        for (int i = -1; i <= 1; i += 2) {
            feat(10, o + i * 0.36f, -0.2f, 0.13f, 0x5A2C08);
            feat(10, o + i * 0.62f, 0.2f, 0.14f, 0xFF8A3A);
        }
        for (int i = -2; i <= 2; i++) feat(10, o + i * 0.13f, 0.36f - 0.04f * i * i, 0.065f, 0x5A2C08);
    }
    for (int i = 0; i < 12; i++) feat(ANY, i * 2.4f, -1.25f + i * 0.227f, 0.36f, ar_hue(i / 12.0f, 0.75f, 1));
}

static void unit(float m[3][3])
{
    memset(m, 0, sizeof(float) * 9);
    m[0][0] = m[1][1] = m[2][2] = 1;
}

/* Прокатить шар на (dx, dy): верхняя точка уезжает туда же */
static void roll(float m[3][3], float dx, float dy)
{
    for (int i = 0; i < 3; i++) {
        float *v = m[i], z = v[2];
        v[2] -= dx * v[0] + dy * v[1];
        v[0] += dx * z;
        v[1] += dy * z;
        float l = 1 / sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        v[0] *= l; v[1] *= l; v[2] *= l;
    }
}

/* Пятно на поверхности шара — сплющенный к краю многоугольник */
static void spot(float x, float y, float R, const float n[3], float r, uint32_t c)
{
    static const float CO[8] = { 1, 0.7071f, 0, -0.7071f, -1, -0.7071f, 0, 0.7071f };
    if (r * R < 4.5f) {
        if (n[2] > 0.15f) ar_disc(x + n[0] * R * 0.97f, y + n[1] * R * 0.97f, r * R * (0.5f + 0.5f * n[2]), c);
        return;
    }
    if (n[2] < 0.05f) return;
    float ux, uy, uz, l = sqrtf(n[2] * n[2] + n[0] * n[0]);
    if (l < 0.05f) { ux = 1; uy = uz = 0; }
    else { ux = n[2] / l; uy = 0; uz = -n[0] / l; }
    float vx = n[1] * uz - n[2] * uy, vy = n[2] * ux - n[0] * uz, vz = n[0] * uy - n[1] * ux;
    float k = sqrtf(1 - fminf(r * r, 0.8f)), p[16];
    for (int i = 0; i < 8; i++) {
        float a = r * CO[i], b = r * CO[(i + 6) % 8];
        float px = n[0] * k + ux * a + vx * b, py = n[1] * k + uy * a + vy * b, pz = n[2] * k + uz * a + vz * b;
        if (pz < 0) {                    /* ушло за край — прижать к ободу */
            float q = 1 / sqrtf(px * px + py * py + 1e-6f);
            px *= q; py *= q;
        }
        p[i * 2] = x + px * R * 0.98f;
        p[i * 2 + 1] = y + py * R * 0.98f;
    }
    ar_poly(p, 8, c);
}

static void draw_ball(float x, float y, float R, int kind, const float m[3][3])
{
    uint32_t c = COL[kind];
    if (kind == 10) ar_disc(x, y, R + 3, 0xFFF0A0);
    ar_disc(x, y, R, ar_mix(c, 0x000000, 0.35f));
    ar_disc(x - R * 0.03f, y - R * 0.04f, R * 0.95f, c);
    for (int i = 0; i < g->nf[kind]; i++) {
        const feat_t *f = &g->f[kind][i];
        float n[3];
        for (int k = 0; k < 3; k++) n[k] = m[0][k] * f->x + m[1][k] * f->y + m[2][k] * f->z;
        spot(x, y, R, n, f->r, f->c);
    }
    ar_alpha(0.45f);
    ar_ellipse(x - R * 0.36f, y - R * 0.45f, R * 0.24f, R * 0.17f, 0xFFFFFF);
    ar_alpha(1);
}

/* ---------- игра ---------- */

static int pick(void)
{
    static const uint8_t W[12] = { 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3 };
    return ++g->throws % 14 == 0 ? ANY : W[ar_irnd(g->throws < 8 ? 7 : 12)];
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    make_looks();
    g->cur = 0;
    g->next = pick();
    g->hx = AR_C;
    g->load = 1;
    ar_bg_begin();
    ar_bg_radial(0x2E9A7A, 0x14604E);
    for (int i = 0; i < 5; i++) ar_ring(AR_C, AR_C, 40 + i * 42, 2, 0x2A8A6E);
    ar_ring(AR_C, AR_C, 230, 8, 0x8A5228);
    ar_ring(AR_C, AR_C, 227, 2, 0xC88A4A);
    for (int i = -9; i <= 9; i++) ar_line(AR_C + i * 20 - 5, LINE_Y, AR_C + i * 20 + 5, LINE_Y, 3, 0xFF6A5A);
    ar_bg_end();
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) g->aim = true;
    if (!g->aim) return;
    g->hx = ar_clamp(x, AR_C - 112, AR_C + 112);
    if (ev != AR_UP) return;
    g->aim = false;
    if (g->load < 1) return;
    for (int i = 0; i < N_BALL; i++) {
        ball_t *b = &g->b[i];
        if (b->on) continue;
        *b = (ball_t){ .x = g->hx, .y = HOME_Y, .vy = -900, .r = RAD[g->cur], .kind = g->cur, .on = true, .grow = 1 };
        unit(b->m);
        break;
    }
    g->cur = g->next;
    g->next = pick();
    g->load = 0;
    ar_beep(260, 25);
}

static void merge(ball_t *a, ball_t *b)
{
    int k = a->kind == ANY ? b->kind : a->kind;
    char s[24];
    if (k == ANY) k = 3;
    float ma = a->r * a->r, mb = b->r * b->r, q = mb / (ma + mb);
    g->combo = g->combo_t > 0 ? g->combo + 1 : 1;
    g->combo_t = 0.9f;
    int pts = (4 << k) * g->combo;
    ar_score += pts;
    if (g->combo > 1) snprintf(s, sizeof(s), "+%d x%d", pts, g->combo);
    else snprintf(s, sizeof(s), "+%d", pts);
    a->x += (b->x - a->x) * q;
    a->y += (b->y - a->y) * q;
    a->vx += (b->vx - a->vx) * q;
    a->vy += (b->vy - a->vy) * q;
    ar_pop(a->x, a->y - RAD[k], g->combo > 1 ? 0xFFD60A : 0xFFFFFF, s);
    ar_burst(a->x, a->y, 8 + k * 2, COL[k], 160 + k * 16);
    ar_beep2(330 + 60 * k + 50 * g->combo, 440 + 80 * k + 60 * g->combo, 40);
    b->on = false;
    if (k >= N_KIND - 1) {               /* два солнца — вспышка, освобождают стол */
        ar_title("СУПЕРНОВА!", 0xFFD60A);
        ar_burst(a->x, a->y, 60, 0xFFE27A, 420);
        ar_shake(14);
        ar_jingle(true);
        ar_score += 5000;
        a->on = false;
        return;
    }
    a->kind = k + 1;
    a->grow = 0;
    a->live = true;
    if (k + 1 > g->best) {
        static const char *NAME[N_KIND] = { "", "", "", "", "", "Клубок!", "Мяч!", "Арбуз!", "Глобус!", "Луна!", "СОЛНЦЕ!" };
        g->best = k + 1;
        if (k + 1 >= 5) ar_title(NAME[k + 1], COL[k + 1]);
        if (k + 1 >= 7) ar_shake(6);
    }
    /* подкатиться к ближайшему такому же */
    float best = 200 * 200;
    const ball_t *to = NULL;
    for (int i = 0; i < N_BALL; i++) {
        const ball_t *o = &g->b[i];
        float dx = o->x - a->x, dy = o->y - a->y, d = dx * dx + dy * dy;
        if (o->on && o != a && o->kind == a->kind && d < best) { best = d; to = o; }
    }
    if (!to) return;
    float d = sqrtf(best) + 1;
    a->vx += (to->x - a->x) / d * 300;
    a->vy += (to->y - a->y) / d * 300;
}

static void physics(void)
{
    for (int i = 0; i < N_BALL; i++) {
        ball_t *b = &g->b[i];
        if (!b->on) continue;
        float drag = 1 - 1.5f * H;
        b->vy -= 300 * H;
        b->vx *= drag;
        b->vy *= drag;
        b->x += b->vx * H;
        b->y += b->vy * H;
        roll(b->m, b->vx * H / b->r, b->vy * H / b->r);
    }
    for (int it = 0; it < 3; it++)
        for (int i = 0; i < N_BALL; i++) {
            ball_t *a = &g->b[i];
            if (!a->on) continue;
            float cx = a->x - AR_C, cy = a->y - AR_C, d = sqrtf(cx * cx + cy * cy), lim = TABLE_R - a->r;
            if (d > lim) {
                cx /= d; cy /= d;
                a->x = AR_C + cx * lim;
                a->y = AR_C + cy * lim;
                float v = a->vx * cx + a->vy * cy;
                if (v > 0) { a->vx -= 1.25f * v * cx; a->vy -= 1.25f * v * cy; }
                a->live = true;
            }
            for (int k = i + 1; k < N_BALL; k++) {
                ball_t *b = &g->b[k];
                if (!b->on) continue;
                float dx = b->x - a->x, dy = b->y - a->y, r = a->r + b->r, q = dx * dx + dy * dy;
                if (q >= r * r || q < 1e-4f) continue;
                if (a->kind == b->kind || a->kind == ANY || b->kind == ANY) {
                    merge(a, b);
                    if (!a->on) break;
                    continue;
                }
                q = sqrtf(q);
                dx /= q; dy /= q;
                float ma = a->r * a->r, mb = b->r * b->r, over = (r - q) * 0.6f / (ma + mb);
                a->x -= dx * over * mb; a->y -= dy * over * mb;
                b->x += dx * over * ma; b->y += dy * over * ma;
                float v = (b->vx - a->vx) * dx + (b->vy - a->vy) * dy;
                a->live = b->live = true;
                if (v >= 0) continue;
                if (v < -260 && it == 0) ar_beep(180, 12);
                float j = -(v < -60 ? 1.2f : 1.0f) * v / (ma + mb);
                a->vx -= dx * j * mb; a->vy -= dy * j * mb;
                b->vx += dx * j * ma; b->vy += dy * j * ma;
            }
        }
}

static void step(float dt)
{
    g->time += dt;
    g->load = fminf(1, g->load + dt * 2.8f);
    if (g->combo_t > 0) g->combo_t -= dt;
    g->acc = fminf(g->acc + dt, 0.05f);
    while (g->acc >= H) {
        g->acc -= H;
        physics();
    }
    bool bad = false;
    for (int i = 0; i < N_BALL; i++) {
        ball_t *b = &g->b[i];
        if (!b->on) continue;
        b->age += dt;
        if (b->grow < 1) b->grow = fminf(1, b->grow + dt * 5);
        b->r = b->kind > 0 && b->kind < ANY ? RAD[b->kind - 1] + (RAD[b->kind] - RAD[b->kind - 1]) * b->grow : RAD[b->kind];
        if (b->live && b->age > 0.8f && b->y + b->r > LINE_Y + 2) bad = true;
    }
    g->warn = bad ? g->warn + dt : fmaxf(0, g->warn - dt * 2);
    if (g->warn > 2.0f) {
        ar_shake(10);
        ar_over();
    }
}

static void draw(void)
{
    static const float ID[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    char s[16];                          /* счёт — на столе, под предметами */
    snprintf(s, sizeof(s), "%d", ar_score);
    ar_alpha(0.6f);
    ar_text(AR_C, 322, &pip_font_28, 0xFFFFFF, s);
    ar_alpha(1);
    if (g->warn > 0.2f && fmodf(g->warn, 0.3f) < 0.15f) ar_line(AR_C - 190, LINE_Y, AR_C + 190, LINE_Y, 6, 0xFF3A2A);
    if (g->aim && g->load >= 1)
        for (int i = 0; i < 11; i++) {
            float y = HOME_Y - 40 - i * 28 - fmodf(g->time * 60, 28);
            ar_alpha(0.55f - i * 0.045f);
            ar_disc(g->hx, y, 3, 0xFFFFFF);
        }
    ar_alpha(0.3f);
    for (int i = 0; i < N_BALL; i++) if (g->b[i].on) ar_disc(g->b[i].x + 4, g->b[i].y + 6, g->b[i].r, 0x06281E);
    ar_alpha(1);
    for (int i = 0; i < N_BALL; i++) {
        const ball_t *b = &g->b[i];
        if (b->on) draw_ball(b->x, b->y, b->r + 5 * sinf(b->grow * AR_PI), b->kind, b->kind == 10 ? ID : b->m);   /* солнце всегда лицом к нам */
    }
    draw_ball(g->hx, HOME_Y + 50 * (1 - g->load), RAD[g->cur] * (0.4f + 0.6f * g->load), g->cur, ID);
    float nx = g->hx > AR_C ? AR_C - 70 : AR_C + 70;     /* следующий — с другой стороны */
    draw_ball(nx, 424, 11, g->next, ID);
}

static void art(float x, float y, float t)
{
    static const int K[4] = { 4, 3, 1, 0 };
    for (int i = 0; i < 4; i++) {
        float a = t + i * 1.57f;
        ar_disc(x + 60 * cosf(a), y + 60 * sinf(a), RAD[K[i]], COL[K[i]]);
    }
    ar_disc(x, y, 36, COL[10]);
}

extern const ar_cover_t cover_roll;

const arc_game_t arc_roll = {
    .name = "Катись!",
    .how = "Веди пальцем и отпусти.\nОдинаковые сливаются\nв новый предмет!",
    .key = "arc_roll", .color = 0x36C89A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_roll,
};
