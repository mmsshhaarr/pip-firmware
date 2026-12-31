/*
 * «Кирпичи»: разбивание кирпичей по кругу. В центре — ядро, вокруг него
 * кольца кирпичей (на старших уровнях вращаются). Платформа ездит по ободу
 * за пальцем. Разбей ядро — и уровень пройден; всё, что осталось, взорвётся.
 * Из кирпичей вылетают бонусы: Ш — широкая платформа, М — три мяча,
 * О — огненный мяч, Щ — щит по ободу, сердце — жизнь.
 */
#include "arcade.h"

#define MAX_RINGS 5
#define MAX_SEG   24
#define RING_R0   40                 /* внутренний радиус первого кольца */
#define RING_STEP 22
#define RING_W    20
#define CORE_R    27
#define PAD_R     207.0f
#define PAD_W     14.0f
#define BALL_R    8.0f
#define N_BALLS   5
#define N_DROPS   6
#define STEEL     99
#define LUT_H     152                /* половина стороны области с кольцами */
#define LUT_W     (2 * LUT_H)
#define LUT_NONE  7

typedef struct { int n; float rot, w; uint8_t hp[MAX_SEG], hp0[MAX_SEG]; float flash[MAX_SEG]; } ring_t;
typedef struct { float x, y, vx, vy; bool on, stuck; } ball_t;
typedef struct { float r, a; int kind; bool on; } drop_t;
enum { DR_WIDE, DR_MULTI, DR_FIRE, DR_SHIELD, DR_LIFE, DR_COUNT };

static const uint32_t HUE[6] = { 0xFF4D6A, 0xFF9F0A, 0xFFD60A, 0x30D158, 0x40C8FF, 0xB66BFF };
static const char *const DROP_CH[DR_COUNT] = { "Ш", "М", "О", "Щ", PIP_SYMBOL_HEART };
static const char *const DROP_NAME[DR_COUNT] = { "Широкая!", "Три мяча!", "Огонь!", "Щит!", "+ жизнь" };
static const uint32_t DROP_COL[DR_COUNT] = { 0x30D158, 0x40C8FF, 0xFF7A1A, 0xB66BFF, 0xFF4D6A };

static ring_t s_ring[MAX_RINGS];
static ball_t s_ball[N_BALLS];
static drop_t s_drop[N_DROPS];
static uint16_t *s_lut;              /* на пиксель: 12 бит угла, 1 бит блика, 3 бита кольца */
static int s_rings, s_level, s_lives, s_core, s_core0, s_combo;
static float s_pa, s_half, s_last_a, s_speed, s_wide_t, s_fire_t, s_serve_t, s_win_t, s_core_flash, s_redraw_t;
static float s_hit_t;                /* сколько секунд мяч ничего не разбивал */
static bool s_shield, s_dirty, s_drag;

static void build_lut(void)
{
    for (int y = 0; y < LUT_W; y++) {
        for (int x = 0; x < LUT_W; x++) {
            float dx = x - LUT_H, dy = y - LUT_H, r = sqrtf(dx * dx + dy * dy);
            int k = LUT_NONE, light = 0;
            if (r >= RING_R0) {
                int i = (int)((r - RING_R0) / RING_STEP);
                float in = r - RING_R0 - i * RING_STEP;
                if (i < MAX_RINGS && in <= RING_W) {
                    k = i;
                    light = in > RING_W - 4;
                }
            }
            int a = (int)((atan2f(dy, dx) + AR_PI) * 4096 / (2 * AR_PI)) & 4095;
            s_lut[y * LUT_W + x] = (uint16_t)(a << 4 | light << 3 | k);
        }
    }
}

static uint32_t brick_color(int ring, int hp)
{
    if (hp == STEEL) return 0x8E95A8;
    uint32_t c = HUE[(ring + s_level) % 6];
    return hp > 1 ? ar_mix(c, 0xFFFFFF, 0.28f * (hp - 1)) : c;
}

/* Перерисовать область колец прямо в фон (только когда что-то изменилось) */
static void draw_rings(void)
{
    static uint16_t col[MAX_RINGS][MAX_SEG][2];
    int off[MAX_RINGS], gap[MAX_RINGS];
    for (int i = 0; i < s_rings; i++) {
        ring_t *g = &s_ring[i];
        off[i] = (int)(g->rot * 4096 / (2 * AR_PI)) & 4095;
        float r = RING_R0 + i * RING_STEP + RING_W / 2.0f;
        gap[i] = (int)(2.4f / (2 * AR_PI * r / g->n) * 4096);
        for (int k = 0; k < g->n; k++) {
            uint32_t c = brick_color(i, g->hp[k]);
            if (g->flash[k] > 0) c = 0xFFFFFF;
            col[i][k][0] = g->hp[k] ? ar_565(ar_mix(c, 0x000000, 0.12f)) : 0;
            col[i][k][1] = g->hp[k] ? ar_565(ar_mix(c, 0xFFFFFF, 0.4f)) : 0;
        }
    }
    const uint16_t back = ar_565(0x0B0E1E);
    int R = RING_R0 + s_rings * RING_STEP;
    ar_bg_begin();
    uint16_t *px = ar_pixels();
    for (int y = LUT_H - R; y < LUT_H + R; y++) {
        int h = (int)sqrtf((float)(R * R - (y - LUT_H) * (y - LUT_H)));
        const uint16_t *l = s_lut + y * LUT_W + LUT_H - h;
        uint16_t *d = px + (y + PIP_CENTER - LUT_H) * AR_W + PIP_CENTER - h;
        for (int x = -h; x < h; x++, l++, d++) {
            uint32_t v = *l;
            int i = v & 7;
            if (i >= s_rings) {
                *d = back;
                continue;
            }
            uint32_t q = (((v >> 4) - off[i]) & 4095) * s_ring[i].n;
            uint16_t c = (int)(q & 4095) < gap[i] ? 0 : col[i][q >> 12][v >> 3 & 1];
            *d = c ? c : back;
        }
    }
    ar_bg_end();
    ar_bg_changed(PIP_CENTER - R, PIP_CENTER - R, PIP_CENTER + R, PIP_CENTER + R);
    s_dirty = false;
}

static void serve(void)
{
    memset(s_ball, 0, sizeof(s_ball));
    s_ball[0].on = s_ball[0].stuck = true;
    s_serve_t = 1.0f;
    s_combo = 0;
    s_hit_t = 0;
}

static void new_level(int level)
{
    s_level = level;
    s_rings = 2 + level / 2;
    if (s_rings > MAX_RINGS) s_rings = MAX_RINGS;
    s_core = s_core0 = level < 3 ? 2 : level < 7 ? 3 : 4;
    s_speed = fminf(215 + level * 15, 400);
    int pattern = level % 5;
    for (int i = 0; i < MAX_RINGS; i++) {
        ring_t *g = &s_ring[i];
        memset(g, 0, sizeof(*g));
        g->n = 8 + i * 4;
        g->rot = ar_rnd(0, 6);
        if (level >= 1) g->w = (i % 2 ? -1 : 1) * fminf(0.12f + level * 0.05f, 0.6f) * (pattern == 2 && i % 2 ? 0 : 1);
        for (int k = 0; k < g->n && i < s_rings; k++) {
            int hp = 1;
            if (level >= 2 && i == 0) hp = 2;
            if (level >= 5 && i == s_rings - 1) hp = 2;
            if (pattern == 1 && k % 4 == 3) hp = 0;                     /* бойницы */
            if (pattern == 3 && i % 2 && k % 2) hp = 0;                 /* шахматка */
            if (level >= 3 && i == s_rings / 2 && k % (pattern == 4 ? 3 : 4) == 0) hp = STEEL;
            if (pattern == 4 && k % 6 == 5) hp = 0;
            g->hp[k] = g->hp0[k] = (uint8_t)hp;
        }
    }
    memset(s_drop, 0, sizeof(s_drop));
    s_shield = false;
    s_win_t = 0;
    uint32_t tint = HUE[level % 6];
    ar_bg_begin();
    ar_bg_radial(ar_mix(0x0B0E1E, tint, 0.12f), 0x020308);
    ar_ring(AR_C, AR_C, PAD_R, 2, ar_mix(0x0B0E1E, tint, 0.3f));
    for (int i = 0; i < 60; i++) {
        float a = ar_rnd(0, 6.28f), r = ar_rnd(155, 196);
        ar_disc(AR_C + r * cosf(a), AR_C + r * sinf(a), ar_rnd(0.6f, 1.4f), 0x55608A);
    }
    ar_bg_end();
    draw_rings();
    serve();
    char buf[32];
    snprintf(buf, sizeof(buf), "Уровень %d", level + 1);
    ar_title(buf, 0xFFFFFF);
}

static bool init(void)
{
    s_lut = ar_alloc(LUT_W * LUT_W * 2);
    if (!s_lut) return false;
    build_lut();
    s_pa = AR_PI / 2;
    s_half = 0.37f;
    s_lives = 3;
    s_wide_t = s_fire_t = s_core_flash = 0;
    s_drag = false;
    new_level(0);
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    float dx = x - AR_C, dy = y - AR_C;
    if (ev == AR_UP || dx * dx + dy * dy < 40 * 40) {       /* у центра угол скачет */
        s_drag = false;
        return;
    }
    float a = atan2f(dy, dx);
    if (ev == AR_MOVE && s_drag) s_pa = ar_wrap(s_pa + ar_wrap(a - s_last_a) * 1.25f);
    s_last_a = a;
    s_drag = true;
}

/* Место удара → очки, искры, иногда бонус */
static void break_brick(int i, int k, bool quiet)
{
    ring_t *g = &s_ring[i];
    float a = g->rot + (k + 0.5f) * 2 * AR_PI / g->n - AR_PI, r = RING_R0 + i * RING_STEP + 10;
    float x = AR_C + r * cosf(a), y = AR_C + r * sinf(a);
    ar_burst(x, y, quiet ? 2 : 6, brick_color(i, g->hp0[k]), 170);
    g->hp[k] = 0;
    s_dirty = true;
    ar_score += 10 + (s_combo < 20 ? s_combo : 20);
    if (quiet) return;
    s_combo++;
    ar_beep(420 + 40 * (s_combo < 24 ? s_combo : 24), 30);
    if (ar_irnd(100) >= 15) return;
    for (int d = 0; d < N_DROPS; d++) {
        if (s_drop[d].on) continue;
        int kind = ar_irnd(DR_COUNT);
        if (kind == DR_LIFE && ar_irnd(3)) kind = DR_WIDE;
        s_drop[d] = (drop_t){ r, a, kind, true };
        break;
    }
}

static void core_hit(void)
{
    s_core--;
    s_core_flash = 0.15f;
    ar_shake(5);
    s_hit_t = 0;
    ar_burst(AR_C, AR_C, 12, 0xFFFFFF, 240);
    if (s_core > 0) {
        ar_beep2(300, 200, 50);
        return;
    }
    int bonus = 200 + s_level * 50;
    char buf[16];
    snprintf(buf, sizeof(buf), "+%d", bonus);
    ar_score += bonus;
    ar_pop(AR_C, AR_C - 60, 0xFFD60A, buf);
    ar_title("Ядро разбито!", 0xFFD60A);
    ar_jingle(true);
    ar_shake(12);
    s_win_t = 1.7f;
}

/* Кирпич под точкой: 1 — попал, 2 — ядро; 0 — пусто */
static int probe(float x, float y, int *ri, int *si)
{
    float r = sqrtf(x * x + y * y);
    if (r < CORE_R) return s_core > 0 ? 2 : 0;
    if (r < RING_R0) return 0;
    int i = (int)((r - RING_R0) / RING_STEP);
    if (i >= s_rings) return 0;
    float a = atan2f(y, x) + AR_PI - s_ring[i].rot;
    a -= floorf(a / (2 * AR_PI)) * 2 * AR_PI;
    int k = (int)(a / (2 * AR_PI) * s_ring[i].n) % s_ring[i].n;
    if (!s_ring[i].hp[k]) return 0;
    *ri = i;
    *si = k;
    return 1;
}

static void ball_bricks(ball_t *b)
{
    float dx = b->x - AR_C, dy = b->y - AR_C, sp = sqrtf(b->vx * b->vx + b->vy * b->vy);
    if (dx * dx + dy * dy > (RING_R0 + s_rings * RING_STEP + 10) * (RING_R0 + s_rings * RING_STEP + 10) || sp < 1) return;
    float nx = 0, ny = 0, best = -2;
    int what = 0, ri = 0, si = 0;
    for (int q = 0; q < 8; q++) {
        static const float C[8] = { 1, 0.707f, 0, -0.707f, -1, -0.707f, 0, 0.707f };
        static const float S[8] = { 0, 0.707f, 1, 0.707f, 0, -0.707f, -1, -0.707f };
        int i = 0, k = 0, w = probe(dx + C[q] * BALL_R, dy + S[q] * BALL_R, &i, &k);
        if (!w) continue;
        nx -= C[q];
        ny -= S[q];
        float along = (C[q] * b->vx + S[q] * b->vy) / sp;
        if (along > best) {
            best = along;
            what = w;
            ri = i;
            si = k;
        }
    }
    if (!what) return;
    float l = sqrtf(nx * nx + ny * ny);
    if (l < 0.01f) {                     /* зажало со всех сторон — наружу */
        l = sqrtf(dx * dx + dy * dy) + 0.01f;
        nx = dx;
        ny = dy;
    }
    nx /= l;
    ny /= l;
    float vn = b->vx * nx + b->vy * ny;
    bool steel = what == 1 && s_ring[ri].hp[si] == STEEL;
    bool fire = s_fire_t > 0 && what == 1 && !steel;
    if (!fire) {
        if (vn < 0) {
            b->vx -= 2 * vn * nx;
            b->vy -= 2 * vn * ny;
        }
        b->x += nx * 1.5f;
        b->y += ny * 1.5f;
        if (vn >= 0) return;             /* уже улетает — второй раз не бьём */
    }
    if (what == 2) {
        core_hit();
        return;
    }
    s_hit_t = 0;
    ring_t *g = &s_ring[ri];
    if (steel) {
        ar_beep(1700, 15);
        g->flash[si] = 0.06f;
        s_dirty = true;
    } else if (--g->hp[si] == 0 || fire) {
        break_brick(ri, si, false);
    } else {
        g->flash[si] = 0.06f;
        s_dirty = true;
        ar_score += 5;
        ar_beep(700, 20);
    }
}

static void ball_rim(ball_t *b)
{
    float dx = b->x - AR_C, dy = b->y - AR_C, r = sqrtf(dx * dx + dy * dy);
    float vr = (b->vx * dx + b->vy * dy) / (r + 0.01f);
    if (vr <= 0) return;
    float a = atan2f(dy, dx);
    if (r > PAD_R - PAD_W / 2 - BALL_R && r < PAD_R + 8) {
        float d = ar_wrap(a - s_pa);
        if (fabsf(d) < s_half + 0.05f) {
            float tang = (-b->vx * sinf(a) + b->vy * cosf(a)) / sqrtf(b->vx * b->vx + b->vy * b->vy);
            float phi = ar_clamp(asinf(ar_clamp(tang, -1, 1)) * 0.45f + d / s_half * 0.75f, -1.05f, 1.05f);
            float out = a + AR_PI - phi;
            s_speed = fminf(s_speed * 1.008f, 460);
            b->vx = s_speed * cosf(out);
            b->vy = s_speed * sinf(out);
            s_combo = 0;
            ar_beep(320, 25);
            ar_burst(b->x, b->y, 3, 0xBFE6FF, 90);
            return;
        }
    }
    if (s_shield && r > 219) {
        s_shield = false;
        b->vx -= 2 * vr * dx / r;
        b->vy -= 2 * vr * dy / r;
        ar_beep2(500, 900, 40);
        return;
    }
    if (r > AR_C + 12) b->on = false;
}

static void take_drop(int kind)
{
    float x = AR_C + (PAD_R - 36) * cosf(s_pa), y = AR_C + (PAD_R - 36) * sinf(s_pa);
    ar_pop(x, y, DROP_COL[kind], DROP_NAME[kind]);
    ar_beep2(880, 1320, 45);
    ar_score += 25;
    switch (kind) {
    case DR_WIDE: s_wide_t = 14; break;
    case DR_FIRE: s_fire_t = 7; break;
    case DR_SHIELD: s_shield = true; break;
    case DR_LIFE: if (s_lives < 5) s_lives++; break;
    case DR_MULTI:
        for (int i = 0; i < N_BALLS; i++) {
            if (!s_ball[i].on || s_ball[i].stuck) continue;
            for (int k = 0, made = 0; k < N_BALLS && made < 2; k++) {
                if (s_ball[k].on) continue;
                float t = made++ ? 0.45f : -0.45f, c = cosf(t), s = sinf(t);
                s_ball[k] = s_ball[i];
                s_ball[k].vx = s_ball[i].vx * c - s_ball[i].vy * s;
                s_ball[k].vy = s_ball[i].vx * s + s_ball[i].vy * c;
            }
            break;
        }
        break;
    default: break;
    }
}

static void play(float dt)
{
    if (s_wide_t > 0) s_wide_t -= dt;
    if (s_fire_t > 0) s_fire_t -= dt;
    if (s_core_flash > 0) s_core_flash -= dt;
    s_half += ((s_wide_t > 0 ? 0.52f : fmaxf(0.28f, 0.37f - s_level * 0.012f)) - s_half) * fminf(1, dt * 8);

    bool turning = false;
    for (int i = 0; i < s_rings; i++) {
        ring_t *g = &s_ring[i];
        if (g->w != 0) {
            g->rot += g->w * dt;
            turning = true;
        }
        for (int k = 0; k < g->n; k++) {
            if (g->flash[k] <= 0) continue;
            g->flash[k] -= dt;
            if (g->flash[k] <= 0) s_dirty = true;
        }
    }
    s_redraw_t += dt;
    if (turning && s_redraw_t > 0.04f) s_dirty = true;       /* 25 раз в секунду достаточно */

    if (s_win_t > 0) {                   /* ядро разбито: кирпичи рвутся один за другим */
        s_win_t -= dt;
        for (int n = 0; n < 4; n++) {
            int i = ar_irnd(s_rings), k = ar_irnd(s_ring[i].n);
            if (s_ring[i].hp[k]) break_brick(i, k, true);
        }
        if (s_win_t <= 0) {
            for (int i = 0; i < s_rings; i++)
                for (int k = 0; k < s_ring[i].n; k++)
                    if (s_ring[i].hp[k]) break_brick(i, k, true);
            new_level(s_level + 1);
        }
        return;
    }

    if (s_serve_t > 0) s_serve_t -= dt;
    s_hit_t += dt;
    int alive = 0;
    for (int i = 0; i < N_BALLS; i++) {
        ball_t *b = &s_ball[i];
        if (!b->on) continue;
        if (b->stuck) {
            float r = PAD_R - PAD_W / 2 - BALL_R - 1;
            b->x = AR_C + r * cosf(s_pa);
            b->y = AR_C + r * sinf(s_pa);
            if (s_serve_t <= 0) {
                float a = s_pa + AR_PI + ar_rnd(-0.35f, 0.35f);
                b->vx = s_speed * cosf(a);
                b->vy = s_speed * sinf(a);
                b->stuck = false;
                ar_beep(660, 40);
            }
            alive++;
            continue;
        }
        int n = (int)(s_speed * dt / 3.5f) + 1;
        for (int k = 0; k < n && b->on; k++) {
            b->x += b->vx * dt / n;
            b->y += b->vy * dt / n;
            ball_bricks(b);
            if (s_win_t > 0) return;
            ball_rim(b);
        }
        /* застрял в петле между стальными — чуть повернуть */
        if (s_hit_t > 9 && b->on) {
            float c = cosf(0.3f), s = sinf(0.3f), vx = b->vx;
            b->vx = vx * c - b->vy * s;
            b->vy = vx * s + b->vy * c;
            s_hit_t = 5;
        }
        if (b->on) alive++;
    }
    for (int i = 0; i < N_DROPS; i++) {
        drop_t *d = &s_drop[i];
        if (!d->on) continue;
        d->r += 85 * dt;
        if (d->r > PAD_R - 16 && fabsf(ar_wrap(d->a - s_pa)) < s_half + 0.1f) {
            d->on = false;
            take_drop(d->kind);
        } else if (d->r > AR_C + 14) {
            d->on = false;
        }
    }
    if (!alive) {
        s_lives--;
        ar_shake(8);
        s_wide_t = s_fire_t = 0;
        if (s_lives <= 0) {
            ar_over();
            return;
        }
        ar_beep2(300, 180, 90);
        serve();
    }
}

static void step(float dt)
{
    play(dt);
    if (s_dirty) {                       /* до начала кадра: кольца — часть фона */
        draw_rings();
        s_redraw_t = 0;
    }
}

static void draw(void)
{
    ar_alpha(0.75f);
    ar_hud(44, s_lives);
    ar_alpha(1);

    if (s_core > 0) {
        float t = lv_tick_get() / 1000.0f, k = (float)s_core / s_core0;
        uint32_t c = s_core_flash > 0 ? 0xFFFFFF : ar_mix(0xFF3040, 0x40E0FF, k);
        float r = CORE_R - 3 + 2 * sinf(t * (4 + 6 * (1 - k)));
        ar_disc(AR_C, AR_C, r, ar_mix(c, 0x000000, 0.45f));
        ar_disc(AR_C, AR_C, r * 0.72f, c);
        ar_disc(AR_C - r * 0.22f, AR_C - r * 0.25f, r * 0.25f, 0xFFFFFF);
        for (int i = 0; i < s_core; i++) {
            float a = t * 1.5f + i * 2 * AR_PI / s_core;
            ar_disc(AR_C + (CORE_R + 4) * cosf(a), AR_C + (CORE_R + 4) * sinf(a), 3, 0xFFFFFF);
        }
    }
    if (s_shield) ar_ring(AR_C, AR_C, 224, 5, 0xB66BFF);

    for (int i = 0; i < N_DROPS; i++) {
        drop_t *d = &s_drop[i];
        if (!d->on) continue;
        float x = AR_C + d->r * cosf(d->a), y = AR_C + d->r * sinf(d->a);
        ar_disc(x, y, 14, 0xFFFFFF);
        ar_disc(x, y, 12, DROP_COL[d->kind]);
        ar_text(x, y, &pip_font_20, 0xFFFFFF, DROP_CH[d->kind]);
    }

    uint32_t pc = s_wide_t > 0 && s_wide_t < 3 && fmodf(s_wide_t, 0.3f) < 0.15f ? 0xFFFFFF : 0x40C8FF;
    ar_arc(AR_C, AR_C, PAD_R, PAD_W, s_pa - s_half, s_pa + s_half, ar_mix(pc, 0x000000, 0.35f));
    ar_arc(AR_C, AR_C, PAD_R - 2, PAD_W - 6, s_pa - s_half, s_pa + s_half, pc);

    for (int i = 0; i < N_BALLS; i++) {
        ball_t *b = &s_ball[i];
        if (!b->on) continue;
        bool fire = s_fire_t > 0;
        for (int k = 3; k > 0; k--) {
            ar_alpha(0.4f - 0.1f * k);
            ar_disc(b->x - b->vx * 0.013f * k, b->y - b->vy * 0.013f * k, BALL_R - k, fire ? 0xFF7A1A : 0x9AD8FF);
        }
        ar_alpha(1);
        if (fire) ar_disc(b->x, b->y, BALL_R + 2, 0xFF7A1A);
        ar_disc(b->x, b->y, BALL_R, fire ? 0xFFE08A : 0xFFFFFF);
    }
}

static void art(float x, float y, float t)
{
    for (int i = 0; i < 2; i++) {
        int n = 8 + i * 4;
        for (int k = 0; k < n; k++) {
            if ((k * 7 + i * 3) % 5 == 0) continue;
            float a = t * (i ? -0.5f : 0.7f) + k * 2 * AR_PI / n;
            ar_arc(x, y, 38 + i * 21, 15, a + 0.23f / (i + 1), a + 2 * AR_PI / n - 0.23f / (i + 1), HUE[(k + i) % 6]);
        }
    }
    ar_disc(x, y, 15 + 2 * sinf(t * 5), 0x40E0FF);
    float a = t * 1.3f;
    ar_arc(x, y, 101, 10, a - 0.35f, a + 0.35f, 0xFFFFFF);
    float r = 74 + 18 * fabsf(sinf(t * 4));
    ar_disc(x + r * cosf(a), y + r * sinf(a), 7, 0xFFFFFF);
}

extern const ar_cover_t cover_bricks;

const arc_game_t arc_bricks = {
    .name = "Кирпичи",
    .how = "Веди пальцем вокруг центра —\nплатформа едет по ободу.\nПробейся к ядру!",
    .key = "arc_bricks", .color = 0x40C8FF,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_bricks,
};
