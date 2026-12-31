/*
 * «Пузыри»: гроздь пузырей держится за ядро в центре и крутится от попаданий.
 * Целься пальцем, отпусти — выстрел; пуля отскакивает от обода. Три и больше
 * одного цвета лопаются, а всё, что потеряло связь с ядром, разлетается.
 * Время от времени с обода прилетает чужой пузырь (место мигает заранее).
 * Касание пушки меняет местами текущий и следующий пузырь.
 * Дорастёт гроздь до красного круга — конец.
 */
#include "arcade.h"

#define N       7                    /* клетки −N..N по обеим осям сетки */
#define SIDE    (2 * N + 1)
#define STEP_D  31.0f                /* расстояние между соседями */
#define BR      15.0f
#define DEAD    6                    /* кольцо сетки, до которого расти нельзя */
#define RIM     213.0f
#define GUN_X   AR_C
#define GUN_Y   (AR_C + 194)
#define SPEED   640.0f
#define MAX_COL 6
#define C_BOMB  7                    /* бомба */
#define C_ANY   8                    /* радуга */
#define N_FALL  40
#define N_ALIEN 3

static const uint32_t COL[MAX_COL + 1] = { 0, 0xFF3B5C, 0x2F9BFF, 0xFFC21A, 0x2FD15B, 0xB45CFF, 0xFF8A2A };
static const int8_t NB[6][2] = { {1, 0}, {0, 1}, {-1, 1}, {-1, 0}, {0, -1}, {1, -1} };

typedef struct { float x, y, vx, vy; int c, hops; bool on; } shot_t;
typedef struct { float x, y, vx, vy, t; int c; bool on; } fall_t;
typedef struct { float a, wait; shot_t s; int c; bool on; } alien_t;

static uint8_t s_g[SIDE][SIDE];
static float s_grow[SIDE][SIDE];     /* «пружинка» при прилипании */
static ar_sprite_t s_spr[MAX_COL + 1], s_core;
static shot_t s_shot;
static fall_t s_fall[N_FALL];
static alien_t s_alien[N_ALIEN];
static int s_cur, s_next, s_level, s_colors, s_shots, s_chain, s_left;
static float s_rot, s_spin, s_base, s_aim, s_cool, s_alien_t, s_win_t, s_dead_t, s_time;
static bool s_aiming, s_swap;

static int ring_of(int q, int r)
{
    int a = abs(q), b = abs(r), c = abs(q + r);
    return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

static bool cell_ok(int q, int r) { return ring_of(q, r) <= N; }

static void cell_pos(int q, int r, float *x, float *y)
{
    float lx = STEP_D * (q + r * 0.5f), ly = STEP_D * 0.8660254f * r;
    float c = cosf(s_rot), s = sinf(s_rot);
    *x = AR_C + lx * c - ly * s;
    *y = AR_C + lx * s + ly * c;
}

#define G(q, r) s_g[(r) + N][(q) + N]

static int pick_color(void)
{
    /* только те цвета, что ещё есть в грозди, — иначе не доиграть */
    int cnt[MAX_COL + 1] = { 0 }, total = 0;
    for (int r = -N; r <= N; r++)
        for (int q = -N; q <= N; q++)
            if (cell_ok(q, r) && G(q, r) >= 1 && G(q, r) <= MAX_COL && !cnt[G(q, r)]++) total++;
    if (!total) return 1 + ar_irnd(s_colors);
    int k = ar_irnd(total);
    for (int c = 1; c <= MAX_COL; c++)
        if (cnt[c] && k-- == 0) return c;
    return 1;
}

static int next_ball(void)
{
    s_shots++;
    if (s_shots % 11 == 0) return C_BOMB;
    if (s_shots % 7 == 0) return C_ANY;
    return pick_color();
}

static void new_level(int level)
{
    s_level = level;
    s_colors = level < 1 ? 3 : level < 4 ? 4 : level < 8 ? 5 : 6;
    int rings = level < 2 ? 2 : 3;
    memset(s_g, 0, sizeof(s_g));
    memset(s_grow, 0, sizeof(s_grow));
    memset(s_alien, 0, sizeof(s_alien));
    for (int r = -N; r <= N; r++)
        for (int q = -N; q <= N; q++) {
            int k = ring_of(q, r);
            if (!k || k > rings) continue;
            if (level >= 2 && k == rings && ar_irnd(3) == 0) continue;   /* рваный край */
            /* соседние часто одного цвета — есть что лопать */
            int c = 1 + ar_irnd(s_colors);
            if (ar_irnd(100) < 45 && cell_ok(q - 1, r) && G(q - 1, r)) c = G(q - 1, r);
            G(q, r) = (uint8_t)c;
        }
    s_base = (level % 2 ? -1 : 1) * fminf(0.22f + level * 0.05f, 0.6f);
    s_spin = s_base * 6;
    s_alien_t = 9;
    s_shot.on = false;
    s_shots = 0;
    s_cur = pick_color();
    s_next = pick_color();
    s_win_t = 0;
    s_chain = 0;
    char b[32];
    snprintf(b, sizeof(b), "Уровень %d", level + 1);
    ar_title(b, 0xFFFFFF);
}

static bool init(void)
{
    for (int c = 1; c <= MAX_COL; c++) if (!ar_ball_make(&s_spr[c], BR, COL[c])) return false;
    if (!ar_ball_make(&s_core, 17, 0x7080A8)) return false;
    memset(s_fall, 0, sizeof(s_fall));
    s_rot = 0;
    s_aim = -AR_PI / 2;
    s_aiming = s_swap = false;
    s_cool = s_dead_t = s_time = 0;
    ar_bg_begin();
    ar_bg_radial(0x123058, 0x030814);
    for (int i = 0; i < 50; i++) {       /* пузырьки в глубине */
        float a = ar_rnd(0, 6.28f), r = ar_rnd(30, 215);
        ar_alpha(ar_rnd(0.15f, 0.4f));
        ar_ring(AR_C + r * cosf(a), AR_C + r * sinf(a), ar_rnd(2, 7), 1.2f, 0x6FB4F0);
    }
    ar_alpha(0.5f);
    for (int i = 0; i < 60; i++) {
        float a = i * 2 * AR_PI / 60, r = DEAD * STEP_D - 14;
        ar_disc(AR_C + r * cosf(a), AR_C + r * sinf(a), 1.6f, 0xFF5A5A);
    }
    ar_alpha(1);
    ar_ring(AR_C, AR_C, 231, 3, 0x3A78B8);
    ar_bg_end();
    new_level(0);
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_DOWN) {
        s_swap = y > GUN_Y - 26 && fabsf(x - GUN_X) < 70;
        s_aiming = true;
    }
    if (s_swap && ev != AR_UP && y > GUN_Y - 40) return;
    if (ev == AR_UP) {
        if (s_swap && s_cur <= MAX_COL) {
            int t = s_cur;
            s_cur = s_next;
            s_next = t;
            ar_beep(800, 25);
        } else if (!s_swap && s_aiming && !s_shot.on && s_cool <= 0 && s_win_t <= 0) {
            s_shot = (shot_t){ GUN_X, GUN_Y, SPEED * cosf(s_aim), SPEED * sinf(s_aim), s_cur, 0, true };
            s_cur = s_next;
            s_next = next_ball();
            s_cool = 0.12f;
            ar_beep(520, 25);
        }
        s_aiming = s_swap = false;
        return;
    }
    s_swap = false;                      /* палец увели вверх от пушки — это прицел */
    float dx = x - GUN_X, dy = y - GUN_Y;
    if (dy > -12) dy = -12;
    s_aim = ar_clamp(atan2f(dy, dx), -AR_PI + 0.35f, -0.35f);
}

/* ---------- гроздь ---------- */

static void drop_ball(int q, int r, bool pop)
{
    float x, y;
    cell_pos(q, r, &x, &y);
    int c = G(q, r);
    G(q, r) = 0;
    if (c < 1 || c > MAX_COL) return;
    if (pop) {
        ar_burst(x, y, 5, COL[c], 190);
        return;
    }
    for (int i = 0; i < N_FALL; i++) {
        if (s_fall[i].on) continue;
        float dx = x - AR_C, dy = y - AR_C, l = sqrtf(dx * dx + dy * dy) + 1;
        s_fall[i] = (fall_t){ x, y, dx / l * 130 + ar_rnd(-40, 40), dy / l * 130 - 90, 0, c, true };
        return;
    }
}

/* Обойти связанные клетки; color = 0 — любого цвета (связь с ядром) */
static int flood(int q0, int r0, int color, uint8_t seen[SIDE][SIDE], int8_t out[][2])
{
    int n = 0, i = 0;
    out[n][0] = (int8_t)q0;
    out[n++][1] = (int8_t)r0;
    seen[r0 + N][q0 + N] = 1;
    while (i < n) {
        int q = out[i][0], r = out[i][1];
        i++;
        for (int k = 0; k < 6; k++) {
            int a = q + NB[k][0], b = r + NB[k][1];
            if (!cell_ok(a, b) || seen[b + N][a + N] || !G(a, b)) continue;
            if (color && G(a, b) != color) continue;
            seen[b + N][a + N] = 1;
            out[n][0] = (int8_t)a;
            out[n++][1] = (int8_t)b;
        }
    }
    return n;
}

static int drop_loose(void)
{
    static uint8_t seen[SIDE][SIDE];
    static int8_t list[SIDE * SIDE][2];
    memset(seen, 0, sizeof(seen));
    flood(0, 0, 0, seen, list);
    int n = 0;
    for (int r = -N; r <= N; r++)
        for (int q = -N; q <= N; q++)
            if (cell_ok(q, r) && (q || r) && G(q, r) && !seen[r + N][q + N]) {
                drop_ball(q, r, false);
                n++;
            }
    return n;
}

static void reward(int popped, int loose, float x, float y)
{
    s_chain++;
    int mult = s_chain < 8 ? s_chain : 8, pts = (popped * 10 + loose * 20) * mult;
    ar_score += pts;
    char b[32];
    if (mult > 1) snprintf(b, sizeof(b), "+%d  x%d", pts, mult);
    else snprintf(b, sizeof(b), "+%d", pts);
    ar_pop(x, y, 0xFFE08A, b);
    if (popped + loose >= 8) {
        ar_shake(6);
        ar_beep2(900, 1400, 60);
    } else {
        ar_beep2(600 + 60 * mult, 800 + 80 * mult, 35);
    }
}

/* Прилепить пузырь рядом с точкой (x, y); by_player — выстрел игрока */
static void attach(float x, float y, float vx, float vy, int c, bool by_player)
{
    float cs = cosf(-s_rot), sn = sinf(-s_rot), dx = x - AR_C, dy = y - AR_C;
    float lx = dx * cs - dy * sn, ly = dx * sn + dy * cs, best = 1e9f;
    int bq = 0, br = 0;
    for (int r = -N; r <= N; r++)
        for (int q = -N; q <= N; q++) {
            if (!cell_ok(q, r) || (!q && !r) || G(q, r)) continue;
            bool near = false;
            for (int k = 0; k < 6 && !near; k++) {
                int a = q + NB[k][0], b = r + NB[k][1];
                near = (!a && !b) || (cell_ok(a, b) && G(a, b));
            }
            if (!near) continue;
            float ex = STEP_D * (q + r * 0.5f) - lx, ey = STEP_D * 0.8660254f * r - ly, d = ex * ex + ey * ey;
            if (d < best) {
                best = d;
                bq = q;
                br = r;
            }
        }
    if (!bq && !br) return;
    s_spin = ar_clamp(s_spin + (dx * vy - dy * vx) * (by_player ? 2.4e-5f : 1.2e-5f), -4, 4);

    float px, py;
    cell_pos(bq, br, &px, &py);
    if (c == C_BOMB) {
        int n = 0;
        for (int r = -N; r <= N; r++)
            for (int q = -N; q <= N; q++)
                if (cell_ok(q, r) && G(q, r) && (q || r) && ring_of(q - bq, r - br) <= 2) {
                    drop_ball(q, r, true);
                    n++;
                }
        ar_burst(px, py, 20, 0xFF9F0A, 300);
        ar_shake(9);
        reward(n, drop_loose(), px, py);
        return;
    }
    if (c == C_ANY) {                    /* радуга берёт цвет самой большой соседней группы */
        int top = 0, tc = 1 + ar_irnd(s_colors);
        for (int k = 0; k < 6; k++) {
            int a = bq + NB[k][0], b = br + NB[k][1];
            if (!cell_ok(a, b) || (!a && !b) || !G(a, b)) continue;
            static uint8_t seen[SIDE][SIDE];
            static int8_t list[SIDE * SIDE][2];
            memset(seen, 0, sizeof(seen));
            int n = flood(a, b, G(a, b), seen, list);
            if (n > top) {
                top = n;
                tc = G(a, b);
            }
        }
        c = tc;
    }
    G(bq, br) = (uint8_t)c;
    s_grow[br + N][bq + N] = 0.18f;
    static uint8_t seen[SIDE][SIDE];
    static int8_t list[SIDE * SIDE][2];
    memset(seen, 0, sizeof(seen));
    int n = flood(bq, br, c, seen, list);
    if (n >= 3) {
        for (int i = 0; i < n; i++) drop_ball(list[i][0], list[i][1], true);
        reward(n, drop_loose(), px, py);
    } else {
        if (by_player) s_chain = 0;
        ar_beep(260, 25);
    }
}

static bool fly(shot_t *s, float dt, bool bounces)
{
    int n = (int)(sqrtf(s->vx * s->vx + s->vy * s->vy) * dt / 7) + 1;
    for (int k = 0; k < n; k++) {
        s->x += s->vx * dt / n;
        s->y += s->vy * dt / n;
        float dx = s->x - AR_C, dy = s->y - AR_C, r2 = dx * dx + dy * dy;
        if (r2 < (BR + 17) * (BR + 17)) return true;
        if (r2 < (N * STEP_D + 40) * (N * STEP_D + 40)) {
            for (int r = -N; r <= N; r++)
                for (int q = -N; q <= N; q++) {
                    if (!cell_ok(q, r) || (!q && !r) || !G(q, r)) continue;
                    float x, y;
                    cell_pos(q, r, &x, &y);
                    if ((x - s->x) * (x - s->x) + (y - s->y) * (y - s->y) < 26 * 26) return true;
                }
        }
        float vr = s->vx * dx + s->vy * dy;
        if (bounces && r2 > RIM * RIM && vr > 0) {
            if (++s->hops > 3) {         /* налетался — к ядру */
                float l = sqrtf(r2);
                s->vx = -dx / l * SPEED;
                s->vy = -dy / l * SPEED;
            } else {
                s->vx -= 2 * vr * dx / r2;
                s->vy -= 2 * vr * dy / r2;
            }
            ar_beep(380, 15);
        }
    }
    return false;
}

static void step(float dt)
{
    s_time += dt;
    if (s_cool > 0) s_cool -= dt;
    s_spin += (s_base - s_spin) * fminf(1, dt * 1.1f);
    s_rot = ar_wrap(s_rot + s_spin * dt);
    for (int i = 0; i < SIDE * SIDE; i++) if ((&s_grow[0][0])[i] > 0) (&s_grow[0][0])[i] -= dt;
    for (int i = 0; i < N_FALL; i++) {
        fall_t *f = &s_fall[i];
        if (!f->on) continue;
        f->t += dt;
        f->vy += 700 * dt;
        f->x += f->vx * dt;
        f->y += f->vy * dt;
        if (f->y > AR_W + 20) f->on = false;
    }

    s_left = 0;
    bool danger = false;                 /* гроздь вышла за красный круг */
    for (int r = -N; r <= N; r++)
        for (int q = -N; q <= N; q++)
            if (cell_ok(q, r) && (q || r) && G(q, r)) {
                s_left++;
                if (ring_of(q, r) >= DEAD) danger = true;
            }
    if (danger && s_win_t <= 0) {        /* три секунды, чтобы спастись */
        if (s_dead_t <= 0) ar_title("Спасайся!", 0xFF5A5A);
        s_dead_t += dt;
        ar_beep(1100, 40);
        if (s_dead_t > 3) {
            ar_shake(12);
            ar_over();
            return;
        }
    } else {
        s_dead_t = 0;
    }
    if (s_win_t > 0) {
        s_win_t -= dt;
        if (s_win_t <= 0) new_level(s_level + 1);
        return;
    }
    if (s_left == 0) {
        int bonus = 300 + 100 * s_level;
        char b[32];
        snprintf(b, sizeof(b), "Чисто! +%d", bonus);
        ar_score += bonus;
        ar_title(b, 0xFFD60A);
        ar_jingle(true);
        s_shot.on = false;
        memset(s_alien, 0, sizeof(s_alien));
        s_win_t = 1.5f;
        return;
    }

    if (s_shot.on && fly(&s_shot, dt, true)) {
        s_shot.on = false;
        attach(s_shot.x, s_shot.y, s_shot.vx, s_shot.vy, s_shot.c, true);
    }

    s_alien_t -= dt;
    if (s_alien_t <= 0) {
        s_alien_t = fmaxf(2.2f, 5.5f - s_level * 0.35f);
        for (int i = 0; i < N_ALIEN; i++) {
            if (s_alien[i].on) continue;
            float a = ar_rnd(AR_PI * 0.75f, AR_PI * 2.25f);   /* не со стороны пушки */
            s_alien[i] = (alien_t){ .a = a, .wait = 1.3f, .c = 1 + ar_irnd(s_colors), .on = true };
            s_alien[i].s = (shot_t){ AR_C + RIM * cosf(a), AR_C + RIM * sinf(a), -260 * cosf(a), -260 * sinf(a),
                                     0, 0, true };
            ar_beep(1500, 20);
            break;
        }
    }
    for (int i = 0; i < N_ALIEN; i++) {
        alien_t *a = &s_alien[i];
        if (!a->on) continue;
        if (a->wait > 0) {
            a->wait -= dt;
        } else if (fly(&a->s, dt, false)) {
            a->on = false;
            attach(a->s.x, a->s.y, a->s.vx, a->s.vy, a->c, false);
        }
    }
}

static void draw_bubble(int c, float x, float y)
{
    if (c >= 1 && c <= MAX_COL) {
        ar_blit(&s_spr[c], x, y);
    } else if (c == C_BOMB) {
        ar_disc(x, y, BR, 0x20222C);
        ar_disc(x - 5, y - 6, 4, 0x7A8098);
        ar_line(x + 8, y - 12, x + 13, y - 18, 4, 0xB08850);
        ar_disc(x + 14, y - 19, 3 + 2 * sinf(s_time * 25), 0xFFB020);
    } else {
        for (int i = 0; i < 6; i++) {
            float a = s_time * 3 + i * AR_PI / 3;
            ar_disc(x + 9 * cosf(a), y + 9 * sinf(a), 8, COL[1 + i]);
        }
        ar_disc(x, y, 7, 0xFFFFFF);
    }
}

static void draw(void)
{
    ar_alpha(0.7f);
    ar_hud(30, -1);
    ar_alpha(1);

    /* прицел: пунктир с одним отскоком */
    if (s_aiming && !s_swap) {
        float x = GUN_X, y = GUN_Y, vx = cosf(s_aim), vy = sinf(s_aim);
        int hops = 0;
        for (int i = 1; i < 60; i++) {
            x += vx * 9;
            y += vy * 9;
            float dx = x - AR_C, dy = y - AR_C, r2 = dx * dx + dy * dy, vr = vx * dx + vy * dy;
            if (r2 > RIM * RIM && vr > 0) {
                if (hops++) break;
                vx -= 2 * vr * dx / r2;
                vy -= 2 * vr * dy / r2;
            }
            bool hit = r2 < 32 * 32;
            for (int r = -N; r <= N && !hit; r++)
                for (int q = -N; q <= N && !hit; q++) {
                    if (!cell_ok(q, r) || !G(q, r)) continue;
                    float cx, cy;
                    cell_pos(q, r, &cx, &cy);
                    hit = (cx - x) * (cx - x) + (cy - y) * (cy - y) < 26 * 26;
                }
            if (hit) {
                ar_ring(x, y, BR, 2, 0xFFFFFF);
                break;
            }
            if (i % 2 == 0) ar_disc(x, y, 2.2f, 0xFFFFFF);
        }
    }

    ar_blit(&s_core, AR_C, AR_C);
    ar_star(AR_C, AR_C, 11, s_rot, 0xFFE08A);
    for (int r = -N; r <= N; r++)
        for (int q = -N; q <= N; q++) {
            if (!cell_ok(q, r) || (!q && !r) || !G(q, r)) continue;
            float x, y, g = s_grow[r + N][q + N];
            cell_pos(q, r, &x, &y);
            if (g > 0) {
                float k = 1 - 0.12f * sinf(g / 0.18f * AR_PI);
                x = AR_C + (x - AR_C) * k;
                y = AR_C + (y - AR_C) * k;
            }
            if (ring_of(q, r) >= DEAD && fmodf(s_time, 0.3f) < 0.15f) ar_disc(x, y, BR + 2, 0xFF3030);
            draw_bubble(G(q, r), x, y);
        }
    for (int i = 0; i < N_ALIEN; i++) {
        alien_t *a = &s_alien[i];
        if (!a->on) continue;
        if (a->wait > 0) {
            float r = BR * (1 - a->wait / 1.3f);
            ar_ring(a->s.x, a->s.y, BR + 6 * a->wait, 3, fmodf(a->wait, 0.3f) < 0.15f ? 0xFFFFFF : COL[a->c]);
            ar_disc(a->s.x, a->s.y, r, COL[a->c]);
        } else {
            draw_bubble(a->c, a->s.x, a->s.y);
        }
    }
    for (int i = 0; i < N_FALL; i++)
        if (s_fall[i].on) ar_blit(&s_spr[s_fall[i].c], s_fall[i].x, s_fall[i].y);
    if (s_shot.on) draw_bubble(s_shot.c, s_shot.x, s_shot.y);

    /* пушка */
    ar_line(GUN_X, GUN_Y, GUN_X + 33 * cosf(s_aim), GUN_Y + 33 * sinf(s_aim), 26, 0x2A4A78);
    ar_disc(GUN_X, GUN_Y, 23, 0x3A68A8);
    draw_bubble(s_cur, GUN_X, GUN_Y);
    ar_disc(GUN_X + 44, GUN_Y + 2, 13, 0x1C3458);
    if (s_next <= MAX_COL) ar_disc(GUN_X + 44, GUN_Y + 2, 9, COL[s_next]);
    else ar_star(GUN_X + 44, GUN_Y + 2, 11, 0, s_next == C_BOMB ? 0xFF7A1A : 0xFFFFFF);
}

static void art(float x, float y, float t)
{
    for (int i = 0; i < 7; i++) {
        float a = t * 0.6f + i * AR_PI / 3, r = i == 6 ? 0 : 40;
        float px = x + r * cosf(a), py = y + r * sinf(a);
        uint32_t c = i == 6 ? 0x7080A8 : COL[1 + i];
        ar_disc(px, py, 19, ar_mix(c, 0x000000, 0.25f));
        ar_disc(px - 2, py - 2, 16, c);
        ar_disc(px - 6, py - 7, 5, ar_mix(c, 0xFFFFFF, 0.8f));
    }
    float p = fmodf(t, 1.6f) / 1.6f;
    ar_disc(x, y + 96 - 42 * fminf(1, p * 2), 13, COL[1 + (int)(t / 1.6f) % 6]);
}

extern const ar_cover_t cover_bubbles;

const arc_game_t arc_bubbles = {
    .name = "Пузыри",
    .how = "Веди пальцем — прицел,\nотпусти — выстрел.\nСобирай по три одного цвета",
    .key = "arc_bubbles", .color = 0x2F9BFF,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_bubbles,
};
