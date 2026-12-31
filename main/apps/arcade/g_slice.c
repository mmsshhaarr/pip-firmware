/*
 * «Борщ»: овощи прыгают над столом — нарезай их взмахом пальца. Несколько
 * одним взмахом дают комбо. Уронил овощ или задел злой перец — минус жизнь.
 * Золотая ложка-звезда устраивает «Полный котёл», льдинка замедляет время.
 */
#include "arcade.h"

#define N_VEG 14
#define N_HALF  20
#define N_SPLAT 10
#define N_TRAIL 9

enum { F_TOMATO, F_PUMPKIN, F_CABBAGE, F_ONION, F_POTATO, F_BEET, F_PLAIN, F_GOLD = F_PLAIN, F_ICE, F_PEPPER };

typedef struct { float r; uint32_t skin, flesh, juice; } look_t;
static const look_t LOOK[] = {
    [F_TOMATO]  = { 25, 0xE8382E, 0xFF8A6A, 0xFF5A48 },
    [F_PUMPKIN] = { 28, 0xF08A1E, 0xFFC860, 0xFFA938 },
    [F_CABBAGE] = { 34, 0x7CC050, 0xE6F5C0, 0xBFE890 },
    [F_ONION]   = { 22, 0xD89A3A, 0xFFF4DC, 0xFFE4A8 },
    [F_POTATO]  = { 23, 0xB88A54, 0xF8E6A8, 0xE8D090 },
    [F_BEET]    = { 24, 0x8A1C50, 0xD83A7C, 0xE0408A },
    [F_GOLD]    = { 26, 0xFFD60A, 0xFFF6B0, 0xFFE860 },
    [F_ICE]     = { 25, 0x4FC4FF, 0xE4F8FF, 0xA0E4FF },
    [F_PEPPER]  = { 22, 0xE01E1E, 0xE01E1E, 0xFF7A1A },
};

typedef struct { float x, y, vx, vy, a, w; int kind; bool on; } veg_t;
typedef struct { float x, y, vx, vy, a, w; int kind; bool on; } half_t;
typedef struct { float x, y, r, t; uint32_t c; } splat_t;

typedef struct {
    veg_t f[N_VEG];
    half_t h[N_HALF];
    splat_t sp[N_SPLAT];
    float tx[N_TRAIL], ty[N_TRAIL], tt[N_TRAIL];
    float lx, ly, wave_t, gap_t, frenzy, ice, flash, time, combo_t, cx, cy;
    int left, lives, combo, wave, nh, ns, next_life;
    bool down;
} st_t;
static st_t *g;

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->lives = 3;
    g->wave_t = 0.4f;
    g->next_life = 1000;
    ar_bg_begin();
    ar_bg_radial(0x2A8C92, 0x0C3A46);    /* клетчатая скатерть */
    for (int i = 0; i < 9; i++) {
        ar_alpha(0.13f);
        ar_rect(25 + i * 52, AR_C, 26, AR_W, 0, 0xFFFFFF);
        ar_rect(AR_C, 25 + i * 52, AR_W, 26, 0, 0xFFFFFF);
    }
    ar_alpha(1);
    ar_ellipse(AR_C, 462, 128, 34, 0x8A2A3C);    /* край кастрюли с борщом */
    ar_ellipse(AR_C, 460, 120, 28, 0xC03058);
    ar_ellipse(AR_C - 30, 452, 26, 7, 0xF8F0E8);
    ar_bg_end();
    return true;
}

/* Подбросить: высота прыжка задана, скорость считается от неё */
static void toss(int kind)
{
    for (int i = 0; i < N_VEG; i++) {
        if (g->f[i].on) continue;
        float x = ar_rnd(120, 346), peak = ar_rnd(75, 190);
        float vy = -sqrtf(2 * 560 * (500 - peak));
        g->f[i] = (veg_t){ x, 500, (AR_C + ar_rnd(-70, 70) - x) / (-vy / 560), vy, ar_rnd(0, 6), ar_rnd(-4, 4), kind, true };
        ar_beep(260 + ar_irnd(60), 18);
        return;
    }
}

static void add_half(const veg_t *f, float a, int side)
{
    half_t *h = &g->h[g->nh++ % N_HALF];
    float nx = -sinf(a) * side, ny = cosf(a) * side;
    *h = (half_t){ f->x + nx * 5, f->y + ny * 5, f->vx * 0.6f + nx * 110, f->vy * 0.4f + ny * 110 - 40,
                   side > 0 ? a : a + AR_PI, side * ar_rnd(2, 5), f->kind, true };
}

static void lose(float x, float y)
{
    if (g->lives <= 0) return;
    g->lives--;
    ar_shake(9);
    ar_pop(x, y, 0xFF5A5A, "- жизнь");
    ar_beep2(260, 160, 90);
    if (g->lives <= 0) ar_over();
}

static void cut(veg_t *f, float a)
{
    const look_t *l = &LOOK[f->kind];
    f->on = false;
    if (f->kind == F_PEPPER) {
        g->flash = 0.4f;
        g->combo = 0;
        ar_burst(f->x, f->y, 34, 0xFF9F0A, 380);
        for (int i = 0; i < N_VEG; i++) g->f[i].on = false;
        g->left = 0;
        g->wave_t = 1.2f;
        lose(f->x, f->y);
        return;
    }
    add_half(f, a, 1);
    add_half(f, a, -1);
    g->sp[g->ns++ % N_SPLAT] = (splat_t){ f->x, f->y, l->r * ar_rnd(1.0f, 1.5f), 1.3f, l->juice };
    ar_burst(f->x, f->y, 9, l->juice, 260);
    ar_score += 10;
    g->combo++;
    g->combo_t = 0.22f;
    g->cx = f->x;
    g->cy = f->y;
    ar_beep(700 + g->combo * 110, 22);
    if (f->kind == F_GOLD) {
        g->frenzy = 5;
        g->left = 0;
        ar_title("Полный котёл!", 0xFFD60A);
        ar_beep2(880, 1320, 60);
    } else if (f->kind == F_ICE) {
        g->ice = 4.5f;
        ar_title("Заморозка!", 0x9FE8FF);
        ar_beep2(1200, 800, 60);
    }
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) {
        g->down = true;
        g->lx = x;
        g->ly = y;
        return;
    }
    if (ev == AR_UP) {
        g->down = false;
        return;
    }
    float dx = x - g->lx, dy = y - g->ly, l2 = dx * dx + dy * dy;
    if (!g->down || l2 < 16) return;
    memmove(g->tx + 1, g->tx, sizeof(float) * (N_TRAIL - 1));
    memmove(g->ty + 1, g->ty, sizeof(float) * (N_TRAIL - 1));
    memmove(g->tt + 1, g->tt, sizeof(float) * (N_TRAIL - 1));
    g->tx[0] = x;
    g->ty[0] = y;
    g->tt[0] = 0.16f;
    for (int i = 0; i < N_VEG && g->lives > 0; i++) {
        veg_t *f = &g->f[i];
        if (!f->on) continue;
        float t = ar_clamp(((f->x - g->lx) * dx + (f->y - g->ly) * dy) / l2, 0, 1);
        float ex = g->lx + dx * t - f->x, ey = g->ly + dy * t - f->y;
        float r = LOOK[f->kind].r + (f->kind == F_PEPPER ? -5 : 7);
        if (ex * ex + ey * ey < r * r) cut(f, atan2f(dy, dx));
    }
    g->lx = x;
    g->ly = y;
}

static void plan(void)
{
    g->wave++;
    int w = g->wave;
    g->left = 1 + ar_irnd(2) + (w > 3) + (w > 9 ? ar_irnd(3) : 0) + (w > 20 ? ar_irnd(3) : 0);
    g->wave_t = fmaxf(0.55f, 1.5f - w * 0.03f);
    g->gap_t = 0;
}

static int pick(void)
{
    int r = ar_irnd(100), hot = g->wave < 4 ? 0 : g->wave < 12 ? 12 : g->wave < 25 ? 18 : 24;
    if (g->frenzy > 0) return ar_irnd(F_PLAIN);
    if (r < hot) return F_PEPPER;
    if (g->wave > 5 && r > 97) return F_GOLD;
    if (g->wave > 5 && r > 94) return F_ICE;
    return ar_irnd(F_PLAIN);
}

static void step(float dt)
{
    g->time += dt;
    if (g->flash > 0) g->flash -= dt;
    if (g->frenzy > 0) g->frenzy -= dt;
    if (g->ice > 0) g->ice -= dt;
    for (int i = 0; i < N_TRAIL; i++) if (g->tt[i] > 0) g->tt[i] -= dt;
    for (int i = 0; i < N_SPLAT; i++) if (g->sp[i].t > 0) g->sp[i].t -= dt;
    if (g->combo > 0) {
        g->combo_t -= dt;
        if (g->combo_t <= 0) {
            if (g->combo >= 3) {
                char b[48];
                ar_score += g->combo * 10;
                snprintf(b, sizeof(b), "Комбо %d! +%d", g->combo, g->combo * 10);
                ar_pop(g->cx, g->cy - 20, 0xFFD60A, b);
                ar_beep2(900 + g->combo * 60, 1300 + g->combo * 60, 50);
            }
            g->combo = 0;
        }
    }
    if (ar_score >= g->next_life) {
        g->next_life += 1000;
        if (g->lives < 3) {
            g->lives++;
            ar_title("+ жизнь", 0xFF4D6A);
        }
    }

    float k = dt * (g->ice > 0 ? 0.45f : 1) * (1 + fminf(g->wave * 0.008f, 0.35f));
    if (g->frenzy > 0) {
        g->gap_t -= k;
        if (g->gap_t <= 0) {
            g->gap_t = 0.17f;
            toss(ar_irnd(F_PLAIN));
        }
    } else if (g->left > 0) {
        g->gap_t -= k;
        if (g->gap_t <= 0) {
            toss(pick());
            g->left--;
            g->gap_t = ar_irnd(3) ? ar_rnd(0.05f, 0.2f) : ar_rnd(0.25f, 0.45f);
        }
    } else {
        g->wave_t -= k;
        if (g->wave_t <= 0) plan();
    }

    for (int i = 0; i < N_VEG; i++) {
        veg_t *f = &g->f[i];
        if (!f->on) continue;
        f->vy += 560 * k;
        f->x += f->vx * k;
        f->y += f->vy * k;
        f->a += f->w * k;
        if (f->vy > 0 && f->y > 505) {
            f->on = false;
            if (f->kind < F_PLAIN && g->frenzy <= 0) {
                lose(f->x, 430);
                if (g->lives <= 0) return;
            }
        }
    }
    for (int i = 0; i < N_HALF; i++) {
        half_t *h = &g->h[i];
        if (!h->on) continue;
        h->vy += 760 * k;
        h->x += h->vx * k;
        h->y += h->vy * k;
        h->a += h->w * k;
        if (h->y > 510) h->on = false;
    }
}

static void whole(float x, float y, float a, int kind, float t)
{
    const look_t *l = &LOOK[kind];
    float r = l->r, c = cosf(a), s = sinf(a);
    if (kind == F_PEPPER) {              /* злой перец с огоньком */
        float fx = x + (r + 13) * s, fy = y - (r + 13) * c;
        ar_glow(x, y, r * 1.9f, 0xFF7A1A);
        ar_disc(fx, fy, 9 + 2 * sinf(t * 30), 0xFFB020);
        ar_disc(fx, fy, 4, 0xFFF6C0);
        ar_line(x + r * s, y - r * c, x + (r + 7) * s, y - (r + 7) * c, 6, 0x2F8A3A);
        ar_disc(x - 8 * c, y - 8 * s, r - 4, 0xA81414);
        ar_disc(x + 8 * c, y + 8 * s, r - 4, 0xA81414);
        ar_disc(x - 7 * c, y - 7 * s, r - 6, l->skin);
        ar_disc(x + 7 * c, y + 7 * s, r - 6, l->skin);
        for (int i = -1; i <= 1; i += 2) {
            ar_disc(x + i * 8, y - 1, 5, 0xFFFFFF);
            ar_disc(x + i * 7, y, 2.4f, 0x201010);
            ar_line(x + i * 3, y - 5, x + i * 13, y - 10, 3, 0x501010);
        }
        ar_line(x - 5, y + 9, x + 5, y + 9, 3, 0x501010);
        return;
    }
    if (kind == F_GOLD) {
        ar_glow(x, y, r * 1.8f, 0xFFE860);
        ar_star(x, y, r * 1.35f, a, 0xC88A00);
        ar_star(x, y, r * 1.15f, a, l->skin);
        return;
    }
    if (kind == F_BEET) ar_line(x - s * r, y + c * r, x - s * (r + 15), y + c * (r + 15), 4, 0x6A1640);
    if (kind == F_BEET || kind == F_ONION) {         /* ботва */
        uint32_t q = kind == F_BEET ? 0x3FA84A : 0x9ACB4A;
        for (int i = -1; i <= 1; i++) {
            float b = a + i * 0.4f;
            ar_line(x + r * 0.8f * s, y - r * 0.8f * c, x + (r + 14) * sinf(b), y - (r + 14) * cosf(b), 5, q);
        }
    }
    ar_disc(x, y, r + 1, ar_mix(l->skin, 0, 0.45f));
    ar_disc(x, y - 0.5f, r, l->skin);
    if (kind == F_CABBAGE) {             /* листья */
        ar_disc(x + 4 * c, y + 4 * s, r * 0.8f, 0x9AD66A);
        ar_disc(x + 8 * c, y + 8 * s, r * 0.55f, 0xBCE88C);
        for (int i = -1; i <= 1; i++) {
            float b = a + 0.8f * i;
            ar_line(x + 3 * c, y + 3 * s, x + r * 0.85f * cosf(b), y + r * 0.85f * sinf(b), 2.5f, 0xE0F5C0);
        }
    } else if (kind == F_PUMPKIN || kind == F_ONION) {
        for (int i = -1; i <= 1; i++) {
            float ox = c * i * r * 0.5f, oy = s * i * r * 0.5f, len = r * (i ? 0.72f : 0.9f);
            ar_line(x + ox + s * len, y + oy - c * len, x + ox - s * len, y + oy + c * len, 2.5f, ar_mix(l->skin, 0, 0.25f));
        }
        if (kind == F_PUMPKIN) ar_line(x + r * 0.9f * s, y - r * 0.9f * c, x + (r + 8) * s, y - (r + 8) * c, 6, 0x4A8A3A);
    } else if (kind == F_POTATO) {
        for (int i = 0; i < 4; i++) ar_disc(x + r * 0.6f * cosf(a + i * 1.7f), y + r * 0.6f * sinf(a + i * 1.7f), 2.2f, 0x7E5A30);
    } else if (kind == F_TOMATO) {
        for (int i = -2; i <= 2; i++) {
            float b = a + i * 0.5f;
            ar_line(x + r * 0.75f * s, y - r * 0.75f * c, x + r * 0.75f * s + 11 * cosf(b + 1.57f), y - r * 0.75f * c + 11 * sinf(b + 1.57f), 3, 0x3FA84A);
        }
    } else if (kind == F_ICE) {
        for (int i = 0; i < 3; i++) {
            float b = a + i * AR_PI / 3;
            ar_line(x - 15 * cosf(b), y - 15 * sinf(b), x + 15 * cosf(b), y + 15 * sinf(b), 3, 0xFFFFFF);
        }
    }
    ar_disc(x - r * 0.35f, y - r * 0.4f, r * 0.2f, ar_mix(l->skin, 0xFFFFFF, 0.6f));
}

static void piece(const half_t *h)
{
    const look_t *l = &LOOK[h->kind];
    float nx = -sinf(h->a), ny = cosf(h->a), r = l->r;
    ar_half(h->x, h->y, r + 1, h->a, l->skin);
    ar_half(h->x + nx * 0.5f, h->y + ny * 0.5f, r - 3.5f, h->a, l->flesh);
    if (h->kind == F_BEET || h->kind == F_ONION || h->kind == F_CABBAGE) {       /* кольца */
        ar_half(h->x + nx * 0.5f, h->y + ny * 0.5f, r * 0.62f, h->a, ar_mix(l->flesh, l->skin, 0.45f));
        ar_half(h->x + nx * 0.5f, h->y + ny * 0.5f, r * 0.47f, h->a, l->flesh);
    } else if (h->kind == F_TOMATO || h->kind == F_PUMPKIN) {
        for (int i = 1; i < 4; i++) {
            float b = h->a + i * AR_PI / 4;
            ar_disc(h->x + r * 0.45f * cosf(b), h->y + r * 0.45f * sinf(b), 2.4f, 0xFFF0C0);
        }
    }
}

static void draw(void)
{
    for (int i = 0; i < N_SPLAT; i++) {
        const splat_t *s = &g->sp[i];
        if (s->t <= 0) continue;
        ar_alpha(fminf(0.55f, s->t * 0.8f));
        uint32_t c = ar_mix(s->c, 0x0C3A46, 0.3f);
        ar_disc(s->x, s->y, s->r, c);
        for (int k = 0; k < 5; k++) {
            float a = s->r + k * 1.26f, d = s->r * (1.1f + 0.12f * (k % 3));
            ar_disc(s->x + d * cosf(a), s->y + d * sinf(a), s->r * (0.2f + 0.07f * (k % 3)), c);
        }
        ar_alpha(1);
    }
    for (int i = 0; i < N_HALF; i++) if (g->h[i].on) piece(&g->h[i]);
    for (int i = 0; i < N_VEG; i++) if (g->f[i].on) whole(g->f[i].x, g->f[i].y, g->f[i].a, g->f[i].kind, g->time);

    for (int i = N_TRAIL - 2; i >= 0; i--) {       /* след клинка */
        if (g->tt[i + 1] <= 0) continue;
        float w = 11 * g->tt[i + 1] / 0.16f;
        ar_line(g->tx[i], g->ty[i], g->tx[i + 1], g->ty[i + 1], w, g->ice > 0 ? 0x9FE8FF : 0xBFE3FF);
        ar_line(g->tx[i], g->ty[i], g->tx[i + 1], g->ty[i + 1], w * 0.45f, 0xFFFFFF);
    }
    if (g->flash > 0) {
        ar_alpha(g->flash * 2);
        ar_disc(AR_C, AR_C, 170 * (1.5f - g->flash), 0xFFF0D0);
        ar_alpha(1);
    }
    if (g->frenzy > 0) ar_arc(AR_C, AR_C, 226, 7, -AR_PI / 2, -AR_PI / 2 + 2 * AR_PI * g->frenzy / 5, 0xFFD60A);
    else if (g->ice > 0) ar_arc(AR_C, AR_C, 226, 7, -AR_PI / 2, -AR_PI / 2 + 2 * AR_PI * g->ice / 4.5f, 0x9FE8FF);
    ar_hud(34, g->lives);
}

static void art(float x, float y, float t)
{
    float p = fmodf(t, 1.6f) / 1.6f, open = p < 0.3f ? 0 : (p - 0.3f) * 44;
    half_t a = { x + open * 0.3f, y - 6 - open, 0, 0, AR_PI - 0.5f, 0, F_CABBAGE, true }, b = a;
    b.x = x - open * 0.3f;
    b.y = y - 6 + open;
    b.a = -0.5f;
    if (open <= 0) whole(x, y - 6, t, F_CABBAGE, t);
    else {
        piece(&a);
        piece(&b);
    }
    whole(x - 58, y + 34 + 6 * sinf(t * 3), 0.4f, F_BEET, t);
    whole(x + 60, y - 36 + 6 * sinf(t * 3 + 2), -t, F_POTATO, t);
    whole(x + 40, y + 60 + 5 * sinf(t * 3 + 4), 0.3f, F_PEPPER, t);
    if (p > 0.2f && p < 0.5f) {
        float k = (p - 0.2f) / 0.3f;
        ar_line(x - 90, y + 43, x - 90 + 180 * k, y + 43 - 98 * k, 8 * (1 - k * 0.6f), 0xFFFFFF);
    }
}

extern const ar_cover_t cover_slice;

const arc_game_t arc_slice = {
    .name = "Борщ",
    .how = "Режь овощи взмахом пальца.\nНе роняй их и не трогай\nзлой перец!",
    .key = "arc_slice", .color = 0xD83A7C,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_slice,
};
