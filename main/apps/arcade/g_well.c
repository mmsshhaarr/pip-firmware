/*
 * «Колодец»: герой падает в бездонную шахту. Веди пальцем — летишь туда же.
 * Зелёных можно топтать, по красным и летучим ботинки стреляют сами, пока есть
 * патроны; патроны возвращаются на уступе и от топтания. Короткое касание —
 * подскок. Сверху догоняет пила, поэтому стоять нельзя.
 */
#include "arcade.h"

#define HALF    136.0f              /* половина ширины шахты */
#define HERO_Y  168.0f
#define N_LEDGE 16
#define N_FOE   16
#define N_GEM   30
#define N_BUL   16
#define AMMO    10

enum { F_SLUG, F_BAT, F_SPIKY };

typedef struct { float x, y, w; bool on, soft; } ledge_t;
typedef struct { float x, y, x0, v, t, hit; int kind, hp; bool on; } foe_t;
typedef struct { float x, y, vx, vy, t; bool on, heart; } gem_t;
typedef struct { float x, y; bool on; } bul_t;

typedef struct {
    ledge_t ledge[N_LEDGE];
    foe_t foe[N_FOE];
    gem_t gem[N_GEM];
    bul_t bul[N_BUL];
    float x, y, vx, vy, want, cam, saw, made, fire, safe, time, lx, dx_sum, down_t, squash, gun;
    int lives, ammo, combo, zone, meters;
    bool drag, ground;
} st_t;
static st_t *g;

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->x = g->want = AR_C;
    g->y = 0;
    g->cam = 0;
    g->saw = -HERO_Y - 60;
    g->made = 260;
    g->lives = 4;
    g->ammo = AMMO;
    ar_bg_begin();
    ar_bg_radial(0x141A34, 0x0A0E20);
    ar_rect(AR_C - HALF - 60, AR_C, 120, AR_W, 0, 0x2C3558);
    ar_rect(AR_C + HALF + 60, AR_C, 120, AR_W, 0, 0x2C3558);
    ar_rect(AR_C - HALF - 2, AR_C, 5, AR_W, 0, 0x5A6A9C);
    ar_rect(AR_C + HALF + 2, AR_C, 5, AR_W, 0, 0x5A6A9C);
    ar_bg_end();
    return true;
}

static void add_gem(float x, float y, float vx, float vy, bool heart)
{
    for (int i = 0; i < N_GEM; i++) {
        if (g->gem[i].on) continue;
        g->gem[i] = (gem_t){ x, y, vx, vy, heart ? 20 : 12, true, heart };
        return;
    }
}

static void add_foe(int kind, float x, float y)
{
    for (int i = 0; i < N_FOE; i++) {
        if (g->foe[i].on) continue;
        g->foe[i] = (foe_t){ .x = x, .y = y, .x0 = x, .v = (ar_irnd(2) ? 1 : -1) * ar_rnd(24, 46), .t = ar_rnd(0, 6),
                             .kind = kind, .hp = kind == F_BAT ? 2 : 1, .on = true };
        return;
    }
}

static void add_ledge(float x, float y, float w, bool soft)
{
    for (int i = 0; i < N_LEDGE; i++) {
        if (g->ledge[i].on) continue;
        g->ledge[i] = (ledge_t){ x, y, w, true, soft };
        return;
    }
}

/* Очередной ярус шахты на глубине made */
static void build(void)
{
    float y = g->made, hard = fminf(y / 26000, 1);
    int k = ar_irnd(100);
    float side = ar_irnd(2) ? 1 : -1;
    if (k < 34) {                        /* уступ у стены, на нём кто-то ходит */
        float w = ar_rnd(80, 124), x = AR_C + side * (HALF - w / 2);
        add_ledge(x, y, w, false);
        int r = ar_irnd(100);
        if (r < 45) add_foe(F_SLUG, x, y - 15);
        else if (r < 45 + 34 * hard) add_foe(F_SPIKY, x, y - 14);
        else for (int i = -1; i <= 1; i++) add_gem(x + i * 22, y - 18, 0, 0, false);
    } else if (k < 52) {                 /* остров посередине */
        float w = ar_rnd(70, 110);
        add_ledge(AR_C + ar_rnd(-24, 24), y, w, false);
        add_foe(F_BAT, AR_C + side * 90, y - 50);
    } else if (k < 66) {                 /* перемычка из ломкого камня во всю ширину */
        for (int i = 0; i < 4; i++) add_ledge(AR_C - HALF + 34 + i * 68, y, 67, true);
        if (hard > 0.15f) add_foe(ar_irnd(100) < 60 * hard ? F_SPIKY : F_SLUG, AR_C + side * 50, y - 15);
    } else if (k < 86) {                 /* стайка в воздухе */
        int n = 2 + (hard > 0.3f) + (hard > 0.7f);
        for (int i = 0; i < n; i++) add_foe(ar_irnd(3) ? F_BAT : F_SLUG, AR_C + side * (i * 62 - 70), y + i * 26 - 20);
    } else {                             /* дорожка кристаллов */
        for (int i = 0; i < 6; i++) add_gem(AR_C + 80 * sinf(i * 0.9f + side), y - 40 + i * 24, 0, 0, i == 5 && ar_irnd(5) == 0);
    }
    g->made += ar_rnd(118, 170) - 22 * hard;
}

static void hop(float v)
{
    g->vy = -v;
    g->ground = false;
    g->squash = 0.2f;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) {
        g->drag = true;
        g->lx = x;
        g->dx_sum = 0;
        g->down_t = g->time;
        return;
    }
    if (ev == AR_MOVE && g->drag) {
        g->want = ar_clamp(g->want + (x - g->lx) * 1.5f, AR_C - HALF + 15, AR_C + HALF - 15);
        g->dx_sum += fabsf(x - g->lx);
        g->lx = x;
        return;
    }
    if (g->drag && g->time - g->down_t < 0.25f && g->dx_sum < 14 && (g->ground || g->ammo >= 3)) {
        if (!g->ground) {
            g->ammo -= 3;
            g->gun = 0.12f;
        }
        hop(g->ground ? 330 : 230);
        ar_beep(640, 25);
    }
    g->drag = false;
}

static void hurt(void)
{
    if (g->safe > 0) return;
    g->safe = 1.6f;
    g->lives--;
    g->combo = 0;
    ar_burst(g->x, g->y - g->cam + HERO_Y, 16, 0xFF4D6A, 260);
    ar_shake(9);
    ar_beep2(260, 150, 90);
    if (g->lives <= 0) ar_over();
}

static void kill(foe_t *f, bool stomp)
{
    static const uint32_t C[] = { 0x5BD63A, 0xB45CFF, 0xFF4040 };
    float sy = f->y - g->cam + HERO_Y;
    char b[24];
    f->on = false;
    g->combo++;
    ar_score += 10 * g->combo;
    ar_burst(f->x, sy, 10, C[f->kind], 230);
    if (g->combo > 1) {
        snprintf(b, sizeof(b), "x%d", g->combo);
        ar_pop(f->x, sy - 14, 0xFFD60A, b);
    }
    ar_beep(420 + 60 * (g->combo < 12 ? g->combo : 12), 28);
    int n = 1 + ar_irnd(2) + (f->kind == F_SPIKY);
    for (int i = 0; i < n; i++) add_gem(f->x, f->y, ar_rnd(-90, 90), ar_rnd(-190, -70), false);
    if (stomp) {
        g->ammo = AMMO;
        hop(250);
    }
}

static void step(float dt)
{
    g->time += dt;
    if (g->safe > 0) g->safe -= dt;
    if (g->squash > 0) g->squash -= dt;
    if (g->gun > 0) g->gun -= dt;
    while (g->made < g->cam + 460) build();

    float hard = fminf(g->y / 26000, 1), vmax = 275 + 150 * hard;
    float ox = g->x, oy = g->y;
    g->x += (g->want - g->x) * fminf(1, dt * 15);
    g->vx = (g->x - ox) / dt;
    g->vy = fminf(g->vy + 820 * dt, vmax);
    g->y += g->vy * dt;

    g->ground = false;
    for (int i = 0; i < N_LEDGE; i++) {
        ledge_t *l = &g->ledge[i];
        if (!l->on) continue;
        if (l->y < g->cam - HERO_Y - 40) {
            l->on = false;
            continue;
        }
        float top = l->y - 8 - 17;
        if (g->vy >= 0 && oy <= top + 1 && g->y >= top && fabsf(g->x - l->x) < l->w / 2 + 9) {
            if (g->vy > 160) {
                g->squash = 0.15f;
                ar_beep(240, 16);
            }
            g->y = top;
            g->vy = 0;
            g->ground = true;
            g->ammo = AMMO;
            if (g->combo >= 5) {         /* серия без приземления закончилась */
                char b[48];
                snprintf(b, sizeof(b), "Серия %d! +%d", g->combo, g->combo * 20);
                ar_score += g->combo * 20;
                ar_title(b, 0xFFD60A);
                ar_beep2(900, 1350, 60);
            }
            g->combo = 0;
            if (l->soft) {               /* ломкий камень держит мгновение */
                l->w -= 150 * dt;
                if (l->w < 26) {
                    l->on = false;
                    ar_burst(l->x, l->y - g->cam + HERO_Y, 8, 0x8E9AC0, 170);
                }
            }
        }
    }

    /* ботинки: стреляют, когда внизу есть в кого */
    g->fire -= dt;
    bool aim = false;
    for (int i = 0; i < N_FOE && !aim; i++) {
        const foe_t *f = &g->foe[i];
        aim = f->on && f->kind != F_SLUG && f->y > g->y + 20 && f->y < g->y + 210 && fabsf(f->x - g->x) < 25;
    }
    if (aim && g->fire <= 0 && g->ammo > 0 && !g->ground) {
        for (int i = 0; i < N_BUL; i++) {
            if (g->bul[i].on) continue;
            g->bul[i] = (bul_t){ g->x, g->y + 20, true };
            break;
        }
        g->fire = 0.11f;
        g->gun = 0.06f;
        g->ammo--;
        g->vy = fminf(g->vy, 110);
        ar_beep(980, 12);
    }
    for (int i = 0; i < N_BUL; i++) {
        bul_t *b = &g->bul[i];
        if (!b->on) continue;
        float y0 = b->y;
        b->y += 640 * dt;
        if (b->y > g->cam + 320) b->on = false;
        for (int k = 0; k < N_FOE && b->on; k++) {
            foe_t *f = &g->foe[k];
            if (!f->on || fabsf(f->x - b->x) > 20 || f->y < y0 - 14 || f->y > b->y + 14) continue;
            b->on = false;
            f->hit = 0.07f;
            if (--f->hp <= 0) kill(f, false);
        }
        for (int k = 0; k < N_LEDGE && b->on; k++) {
            ledge_t *l = &g->ledge[k];
            if (!l->on || fabsf(l->x - b->x) > l->w / 2 || l->y - 8 < y0 || l->y - 8 > b->y) continue;
            b->on = false;
            if (l->soft) {
                l->on = false;
                ar_burst(l->x, l->y - g->cam + HERO_Y, 8, 0x8E9AC0, 170);
            }
        }
    }

    for (int i = 0; i < N_FOE; i++) {
        foe_t *f = &g->foe[i];
        if (!f->on) continue;
        f->t += dt;
        if (f->hit > 0) f->hit -= dt;
        if (f->y < g->cam - HERO_Y - 40) {
            f->on = false;
            continue;
        }
        if (f->kind == F_BAT) {
            float dx = g->x - f->x, dy = g->y - f->y, l = sqrtf(dx * dx + dy * dy) + 1;
            if (l < 220) {               /* летит на героя */
                f->x += dx / l * (44 + 40 * hard) * dt;
                f->y += dy / l * (34 + 30 * hard) * dt;
            }
            f->x += 26 * cosf(f->t * 4) * dt;
        } else {
            f->x += f->v * dt;
            if (fabsf(f->x - f->x0) > 32 || fabsf(f->x - AR_C) > HALF - 18) f->v = f->x > f->x0 ? -fabsf(f->v) : fabsf(f->v);
        }
        float dx = f->x - g->x, dy = f->y - g->y;
        if (fabsf(dx) > 29 || fabsf(dy) > 27) continue;
        bool above = oy < f->y - 10 && g->vy > 20;
        if (above && f->kind != F_SPIKY) {
            kill(f, true);
        } else if (dx * dx + dy * dy < 25 * 25) {
            hurt();
            if (g->lives <= 0) return;
            if (f->kind == F_SPIKY && above) hop(260);
        }
    }
    for (int i = 0; i < N_GEM; i++) {
        gem_t *m = &g->gem[i];
        if (!m->on) continue;
        m->t -= dt;
        float dx = g->x - m->x, dy = g->y - m->y, d = sqrtf(dx * dx + dy * dy) + 0.1f;
        if (d < 74) {
            m->vx += dx / d * 1700 * dt;
            m->vy += dy / d * 1700 * dt;
        } else if (m->vy != 0) {
            m->vy += 330 * dt;
        }
        m->x = ar_clamp(m->x + m->vx * dt, AR_C - HALF + 8, AR_C + HALF - 8);
        m->y += m->vy * dt;
        if (d < 26) {
            m->on = false;
            if (m->heart) {
                if (g->lives < 5) g->lives++;
                ar_pop(g->x, HERO_Y + g->y - g->cam - 30, 0xFF4D6A, "+ жизнь");
                ar_beep2(880, 1320, 60);
            } else {
                ar_score += 5;
                ar_beep(1250, 12);
            }
        } else if (m->t <= 0 || m->y < g->cam - HERO_Y - 30) {
            m->on = false;
        }
    }

    /* камера и пила сверху */
    float to = g->y;
    if (to > g->cam) g->cam += (to - g->cam) * fminf(1, dt * 12);
    g->saw = fmaxf(g->saw + (46 + 50 * hard) * dt, g->cam - HERO_Y - 26);
    if (g->y - 16 < g->saw + 20) {
        hurt();
        if (g->lives <= 0) return;
        g->saw = g->cam - HERO_Y - 60;
        g->vy = 200;
        for (int i = 0; i < N_LEDGE; i++)            /* уступ под ногами пробит */
            if (g->ledge[i].on && fabsf(g->ledge[i].x - g->x) < g->ledge[i].w / 2 + 12 && fabsf(g->ledge[i].y - g->y) < 50) g->ledge[i].on = false;
    }

    int m = (int)(g->cam / 60);
    if (m > g->meters) {
        ar_score += m - g->meters;
        g->meters = m;
    }
    if (m / 100 > g->zone) {
        char b[32];
        g->zone = m / 100;
        snprintf(b, sizeof(b), "%d метров!", g->zone * 100);
        ar_title(b, 0x9FE8FF);
        ar_jingle(true);
    }
}

static void hero(float x, float y, float vx, float k, bool gun, float squash, float t)
{
    float h = 1 - squash, w = 1 + squash * 0.6f, tilt = ar_clamp(vx * 0.02f, -7, 7);
    for (int i = -1; i <= 1; i += 2) {   /* ботинки-пушки */
        ar_line(x + i * 6 * k * w, y + 8 * k, x + i * 7 * k * w - tilt * 0.5f, y + 15 * k * h, 6 * k, 0x3C7CF0);
        ar_line(x + i * 7 * k * w - 3 * k, y + 17 * k * h, x + i * 7 * k * w + 4 * k, y + 17 * k * h, 7 * k, 0xE8453C);
        if (gun) ar_disc(x + i * 7 * k * w, y + 25 * k, (5 + 2 * sinf(t * 60)) * k, 0xFFD060);
    }
    ar_line(x - 9 * k * w, y + 2 * k, x - 15 * k * w - tilt, y - 5 * k, 5 * k, 0xFFD0A0);
    ar_line(x + 9 * k * w, y + 2 * k, x + 15 * k * w - tilt, y - 5 * k, 5 * k, 0xFFD0A0);
    ar_rect(x, y + 4 * k, 20 * k * w, 16 * k, 6 * k, 0xFF9F0A);
    ar_disc(x + tilt * 0.4f, y - 9 * k * h, 11 * k, 0xFFD0A0);
    ar_ellipse(x + tilt * 0.4f, y - 15 * k * h, 12.5f * k, 7 * k, 0xFFD60A);
    ar_rect(x + tilt * 0.4f, y - 12 * k * h, 28 * k, 3.5f * k, 1, 0xD8A800);
    ar_disc(x + tilt * 0.4f, y - 17 * k * h, 4 * k, 0xFFFFFF);
    ar_disc(x + tilt * 0.4f - 4 * k, y - 7 * k * h, 1.8f * k, 0x201810);
    ar_disc(x + tilt * 0.4f + 4 * k, y - 7 * k * h, 1.8f * k, 0x201810);
}

static void slug(float x, float y, float k, float t, bool hit)
{
    float s = 2 * sinf(t * 6);
    ar_ellipse(x, y + 4 * k, (17 + s) * k, (11 - s * 0.5f) * k, hit ? 0xFFFFFF : 0x2F8A22);
    ar_ellipse(x, y + 2 * k, (16 + s) * k, (11 - s * 0.5f) * k, hit ? 0xFFFFFF : 0x5BD63A);
    for (int i = -1; i <= 1; i += 2) {
        ar_disc(x + i * 6 * k, y - 4 * k, 4.6f * k, 0xFFFFFF);
        ar_disc(x + i * 6 * k, y - 5 * k, 2.2f * k, 0x101018);
    }
}

static void bat(float x, float y, float k, float t, bool hit)
{
    float f = 9 * sinf(t * 16);
    uint32_t c = hit ? 0xFFFFFF : 0xB45CFF;
    for (int i = -1; i <= 1; i += 2) {
        float p[8] = { x + i * 5 * k, y - 3 * k, x + i * 25 * k, y - (4 + f) * k, x + i * 19 * k, y + (6 - f * 0.4f) * k, x + i * 5 * k, y + 5 * k };
        ar_poly(p, 4, ar_mix(c, 0, 0.3f));
        float e[6] = { x + i * 3 * k, y - 8 * k, x + i * 10 * k, y - 16 * k, x + i * 10 * k, y - 5 * k };
        ar_poly(e, 3, c);
    }
    ar_disc(x, y, 11 * k, c);
    ar_disc(x - 4 * k, y - 2 * k, 2.8f * k, 0xFFE24A);
    ar_disc(x + 4 * k, y - 2 * k, 2.8f * k, 0xFFE24A);
    ar_line(x - 3 * k, y + 5 * k, x + 3 * k, y + 5 * k, 2 * k, 0xFFFFFF);
}

static void spiky(float x, float y, float k, float t, bool hit)
{
    for (int i = 0; i < 7; i++) {
        float a = -AR_PI + i * AR_PI / 6;
        ar_line(x, y + 4 * k, x + 21 * k * cosf(a), y + 4 * k + 21 * k * sinf(a), 4.5f * k, 0xFFE0D0);
    }
    ar_disc(x, y + 3 * k, 14 * k, hit ? 0xFFFFFF : 0xFF4040);
    ar_disc(x - 5 * k, y + 2 * k, 3.4f * k, 0xFFFFFF);
    ar_disc(x + 5 * k, y + 2 * k, 3.4f * k, 0xFFFFFF);
    ar_disc(x - 4 * k, y + 3 * k, 1.8f * k, 0x101018);
    ar_disc(x + 4 * k, y + 3 * k, 1.8f * k, 0x101018);
}

static void gem(float x, float y, float r)
{
    float p[] = { x, y - r, x + r * 0.75f, y, x, y + r, x - r * 0.75f, y }, q[] = { x, y - r, x, y + r, x - r * 0.75f, y };
    ar_poly(p, 4, 0xF03A6A);
    ar_poly(q, 3, 0xFF9AB4);
}

static void draw(void)
{
    float o = HERO_Y - g->cam;
    /* кирпичи на стенах едут мимо */
    float br = fmodf(g->cam, 64);
    for (int i = 0; i < 9; i++) {
        float y = i * 64 - br;
        int id = (int)(g->cam / 64) + i;
        ar_rect(AR_C - HALF - 26 - (id & 1) * 12, y, 34, 17, 4, 0x46527E);
        ar_rect(AR_C + HALF + 26 + (id * 7 % 3) * 7, y + 30, 34, 17, 4, 0x46527E);
    }
    for (int i = 0; i < N_LEDGE; i++) {
        const ledge_t *l = &g->ledge[i];
        float y = l->y + o;
        if (!l->on || y > AR_W + 10) continue;
        ar_rect(l->x, y + 2, l->w, 17, 5, 0x2A3050);
        ar_rect(l->x, y, l->w, 15, 5, l->soft ? 0x7E8AB0 : 0x6A78A8);
        if (l->soft) {
            ar_line(l->x - 12, y - 6, l->x - 4, y + 5, 2, 0x46527E);
            ar_line(l->x + 14, y - 6, l->x + 8, y + 4, 2, 0x46527E);
        } else {
            ar_rect(l->x, y - 5, l->w - 6, 5, 2, 0x59B348);
        }
    }
    for (int i = 0; i < N_GEM; i++) {
        const gem_t *m = &g->gem[i];
        float y = m->y + o;
        if (!m->on || y > AR_W + 10) continue;
        if (m->heart) ar_text(m->x, y, &pip_font_28, 0xFF4D6A, PIP_SYMBOL_HEART);
        else gem(m->x, y, 9);
    }
    for (int i = 0; i < N_FOE; i++) {
        const foe_t *f = &g->foe[i];
        float y = f->y + o;
        if (!f->on || y > AR_W + 20) continue;
        if (f->kind == F_SLUG) slug(f->x, y, 1, f->t, f->hit > 0);
        else if (f->kind == F_BAT) bat(f->x, y, 1, f->t, f->hit > 0);
        else spiky(f->x, y, 1, f->t, f->hit > 0);
    }
    for (int i = 0; i < N_BUL; i++) {
        const bul_t *b = &g->bul[i];
        if (b->on) ar_line(b->x, b->y + o, b->x, b->y + o - 12, 7, 0xFFF36A);
    }
    if (g->safe <= 0 || fmodf(g->safe, 0.2f) < 0.12f) {
        hero(g->x, g->y + o, g->vx, 1, g->gun > 0, fmaxf(0, g->squash), g->time);
        for (int i = 0; i < AMMO; i++)               /* патроны дугой над головой */
            if (i < g->ammo) ar_disc(g->x + (i - (AMMO - 1) / 2.0f) * 6, g->y + o - 36 + 0.12f * (i - 4.5f) * (i - 4.5f), 2.2f, 0xFFF36A);
    }
    float sy = g->saw + o;               /* пила */
    if (sy > -28) {
        ar_rect(AR_C, sy - 6, HALF * 2, 18, 0, 0x8A96AC);
        for (int i = 0; i < 12; i++) {
            float x = AR_C - HALF + 11.5f + i * 22.6f + 5 * sinf(g->time * 30);
            float p[] = { x - 11, sy + 2, x + 11, sy + 2, x, sy + 21 };
            ar_poly(p, 3, 0xD8E0EE);
        }
    }
    char b[24];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C + 1, 31, &pip_font_28, 0x000000, b);
    ar_text(AR_C, 30, &pip_font_28, 0xFFFFFF, b);
    for (int i = 0; i < g->lives; i++) ar_text(38, 268 - i * 24, &pip_font_20, 0xFF4D6A, PIP_SYMBOL_HEART);
    snprintf(b, sizeof(b), "%d м", g->meters);
    ar_text(424, 233, &pip_font_20, 0xB8C4E8, b);
}

static void art(float x, float y, float t)
{
    ar_rect(x, y, 124, 186, 20, 0x141A34);
    for (int i = 0; i < 3; i++) {
        float q = y - 74 + fmodf(174 - fmodf(t * 60, 174) + i * 58, 174) - 6;
        ar_rect(x - 74, q, 18, 15, 4, 0x46527E);
        ar_rect(x + 74, q * 0.98f + 6, 18, 15, 4, 0x46527E);
    }
    float f = fabsf(sinf(t * 3));
    slug(x + 4, y + 70, 1.2f, t, false);
    ar_line(x + 4, y + 20 + 22 * fmodf(t * 3, 1), x + 4, y + 30 + 22 * fmodf(t * 3, 1), 7, 0xFFF36A);
    hero(x + 4, y - 26 - 14 * f, 0, 1.5f, true, 0, t);
    gem(x - 42, y + 24, 10);
    gem(x + 44, y - 44, 10);
}

extern const ar_cover_t cover_well;

const arc_game_t arc_well = {
    .name = "Колодец",
    .how = "Веди пальцем, топчи зелёных,\nкрасных не касайся.\nКоснись — подскок",
    .key = "arc_well", .color = 0x5A8CFF,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_well,
};
