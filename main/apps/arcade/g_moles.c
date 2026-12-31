/*
 * «Кроты»: семь норок, бей по макушкам! Игра на время: каждый удар добавляет
 * доли секунды, золотой крот — сразу три, а ёжик их отнимает.
 * Крот в каске держит два удара. Серия без промахов увеличивает множитель,
 * а каждые 20 подряд начинается «лихорадка» — золотые лезут отовсюду.
 */
#include "arcade.h"

#define HOLES   7
#define T_MAX   40.0f
#define RISE    0.13f

enum { M_MOLE, M_HELM, M_GOLD, M_HOG };
enum { P_EMPTY, P_UP, P_STAY, P_DOWN, P_HIT };

typedef struct { float x, y, t, stay, up, flash; int kind, hp; uint8_t st; } hole_t;

static hole_t s_h[HOLES];
static float s_left, s_spawn, s_time, s_fever, s_ham_t, s_ham_x, s_ham_y, s_low_t;
static int s_combo, s_hits, s_last, s_drawn;

static bool init(void)
{
    memset(s_h, 0, sizeof(s_h));
    for (int i = 0; i < HOLES; i++) {
        float a = i * AR_PI / 3;
        s_h[i].x = AR_C + (i == 6 ? 0 : 134 * cosf(a));
        s_h[i].y = AR_C + 22 + (i == 6 ? 0 : 122 * sinf(a));
    }
    s_left = 30;
    s_spawn = 0.4f;
    s_time = s_fever = s_ham_t = s_low_t = 0;
    s_combo = s_hits = 0;
    s_last = -1;
    s_drawn = -1;
    ar_bg_begin();
    ar_bg_radial(0x57A83E, 0x24601F);
    for (int i = 0; i < 90; i++) {
        float a = ar_rnd(0, 6.28f), r = ar_rnd(10, 220), x = AR_C + r * cosf(a), y = AR_C + r * sinf(a);
        if (i % 6 == 0) {                /* ромашки */
            for (int k = 0; k < 5; k++) ar_disc(x + 3.6f * cosf(k * 1.257f), y + 3.6f * sinf(k * 1.257f), 2.2f, 0xFFFFFF);
            ar_disc(x, y, 2, 0xFFD60A);
        } else {
            ar_line(x, y, x - 3, y - 7, 1.7f, 0x7CCB5A);
            ar_line(x, y, x + 3, y - 6, 1.7f, 0x3F8A30);
        }
    }
    for (int i = 0; i < HOLES; i++) {
        ar_ellipse(s_h[i].x, s_h[i].y + 3, 54, 25, 0x8A5A34);
        ar_ellipse(s_h[i].x, s_h[i].y, 46, 18, 0x24140C);
        ar_ellipse(s_h[i].x, s_h[i].y + 4, 40, 13, 0x100806);
    }
    ar_ring(AR_C, AR_C, 224, 10, 0x1B4517);
    ar_bg_end();
    ar_title("Бей!", 0xFFFFFF);
    return true;
}

static float level(void) { return fminf(1, s_hits / 90.0f); }

static void pop_up(void)
{
    int k = -1;
    for (int n = 0; n < 12 && k < 0; n++) {
        int i = ar_irnd(HOLES);
        if (s_h[i].st == P_EMPTY && i != s_last) k = i;
    }
    if (k < 0) return;
    s_last = k;
    hole_t *h = &s_h[k];
    int r = ar_irnd(100);
    h->kind = M_MOLE;
    if (s_fever > 0) h->kind = M_GOLD;
    else if (r < 5) h->kind = M_GOLD;
    else if (s_hits > 6 && r < 20 + 10 * level()) h->kind = M_HOG;
    else if (s_hits > 12 && r < 42 + 10 * level()) h->kind = M_HELM;
    h->hp = h->kind == M_HELM ? 2 : 1;
    h->st = P_UP;
    h->t = 0;
    h->flash = 0;
    h->stay = (1.25f - 0.72f * level()) * (h->kind == M_GOLD ? 0.72f : h->kind == M_HELM ? 1.25f : 1);
}

static void whack(int i)
{
    hole_t *h = &s_h[i];
    char b[24];
    float y = h->y - 40;
    if (h->kind == M_HOG) {
        s_left -= 4;
        s_combo = 0;
        s_fever = 0;
        ar_pop(h->x, y, 0xFF5A4A, "-4 с");
        ar_shake(9);
        ar_beep2(220, 140, 90);
        h->st = P_DOWN;
        h->t = 0;
        return;
    }
    if (--h->hp > 0) {
        h->flash = 0.12f;
        h->stay += 0.35f;
        ar_burst(h->x, y, 6, 0xFFD60A, 170);
        ar_beep(1500, 25);
        ar_score += 5;
        return;
    }
    h->st = P_HIT;
    h->t = 0;
    s_hits++;
    s_combo++;
    int mult = 1 + s_combo / 10;
    if (mult > 5) mult = 5;
    int pts = (h->kind == M_GOLD ? 50 : h->kind == M_HELM ? 25 : 10) * mult;
    ar_score += pts;
    /* чем дальше, тем меньше секунд за удар: бесконечно играть нельзя */
    float add = (h->kind == M_GOLD ? (s_fever > 0 ? 0.3f : 3) : 0.85f - 0.45f * level()) /
                (1 + fmaxf(0, s_hits - 90) / 120);
    s_left = fminf(T_MAX, s_left + add);
    if (h->kind == M_GOLD && s_fever <= 0) snprintf(b, sizeof(b), "Время!");
    else snprintf(b, sizeof(b), "+%d", pts);
    ar_pop(h->x, y - 10, h->kind == M_GOLD ? 0xFFD60A : 0xFFFFFF, b);
    ar_burst(h->x, y, h->kind == M_GOLD ? 14 : 7, h->kind == M_GOLD ? 0xFFD60A : 0xC89060, 210);
    ar_shake(3);
    ar_beep(360 + 30 * (s_combo % 20), 30);
    if (s_combo % 20 == 0) {
        s_fever = 5;
        s_spawn = 0;
        ar_title("Лихорадка!", 0xFFD60A);
        ar_jingle(true);
    }
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev != AR_DOWN) return;
    s_ham_t = 0.22f;
    s_ham_x = x;
    s_ham_y = y;
    int best = -1;
    float bd = 62 * 62;
    for (int i = 0; i < HOLES; i++) {
        float dx = x - s_h[i].x, dy = y - (s_h[i].y - 24), d = dx * dx + dy * dy;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    if (best >= 0 && (s_h[best].st == P_UP || s_h[best].st == P_STAY ||
                      (s_h[best].st == P_DOWN && s_h[best].t < 0.1f && s_h[best].kind != M_HOG))) {
        s_ham_x = s_h[best].x;
        s_ham_y = s_h[best].y - 44;
        whack(best);
    } else {
        s_combo = 0;
        ar_beep(150, 25);
    }
}

/* Время — дугой по краю. Дуга длинная, поэтому живёт в фоне и обновляется
 * по полтора градуса, а не каждый кадр. */
static void draw_time(void)
{
    float k = s_left / T_MAX;
    int deg = (int)(k * 240);
    if (deg == s_drawn) return;
    s_drawn = deg;
    ar_bg_begin();
    ar_ring(AR_C, AR_C, 224, 10, 0x1B4517);
    if (deg > 0)
        ar_arc(AR_C, AR_C, 224, 8, -AR_PI / 2, -AR_PI / 2 + 2 * AR_PI * deg / 240,
               k > 0.4f ? 0x9BF06A : k > 0.18f ? 0xFFD60A : 0xFF4A3A);
    ar_bg_end();
}

static void step(float dt)
{
    s_time += dt;
    s_left -= dt;
    if (s_ham_t > 0) s_ham_t -= dt;
    if (s_fever > 0) s_fever -= dt;
    if (s_left < 5) {                    /* тик-так */
        s_low_t -= dt;
        if (s_low_t <= 0) {
            s_low_t = 0.5f;
            ar_beep(1000, 15);
        }
    }
    if (s_left < 0) s_left = 0;
    draw_time();
    if (s_left <= 0) {
        ar_over();
        return;
    }
    s_spawn -= dt;
    if (s_spawn <= 0) {
        s_spawn = s_fever > 0 ? 0.24f : ar_rnd(0.8f, 1.2f) * (0.8f - 0.44f * level());
        pop_up();
    }
    for (int i = 0; i < HOLES; i++) {
        hole_t *h = &s_h[i];
        h->t += dt;
        if (h->flash > 0) h->flash -= dt;
        switch (h->st) {
        case P_UP:
            h->up = fminf(1, h->t / RISE);
            if (h->t >= RISE) h->st = P_STAY, h->t = 0;
            break;
        case P_STAY:
            h->up = 1;
            if (h->t > h->stay) {
                h->st = P_DOWN;
                h->t = 0;
            }
            break;
        case P_DOWN:
            h->up = 1 - h->t / 0.16f;
            if (h->up <= 0) {
                h->up = 0;
                h->st = P_EMPTY;
            }
            break;
        case P_HIT:
            h->up = h->t < 0.18f ? 0.72f : 0.72f * (1 - (h->t - 0.18f) / 0.14f);
            if (h->t > 0.32f) {
                h->up = 0;
                h->st = P_EMPTY;
            }
            break;
        default: break;
        }
    }
}

static void creature(float x, float base, float up, int kind, int hp, bool hit, bool flash, float s, float t)
{
    float y = base + 34 * s - 66 * s * up, w = 28 * s * (hit ? 1.15f : 1);
    uint32_t c = kind == M_GOLD ? 0xFFC81E : kind == M_HOG ? 0x7A6A5C : 0x8C5A3C;
    if (flash) c = 0xFFFFFF;
    if (kind == M_HOG)
        for (int i = 0; i < 9; i++) {
            float a = AR_PI + 0.25f + i * (AR_PI - 0.5f) / 8;
            ar_line(x, y, x + 41 * s * cosf(a), y + 38 * s * sinf(a), 6 * s, i % 2 ? 0x3A2E28 : 0x5C4A40);
        }
    ar_ellipse(x, y, w + 1.5f, 27 * s, ar_mix(c, 0x000000, 0.5f));
    ar_rect(x, y + 24 * s, 2 * w + 3, 48 * s, 3, ar_mix(c, 0x000000, 0.5f));
    ar_ellipse(x, y, w, 25.5f * s, c);
    ar_rect(x, y + 24 * s, 2 * w, 48 * s, 3, c);
    ar_ellipse(x, y + 22 * s, w * 0.66f, 18 * s, ar_mix(c, 0xFFFFFF, 0.4f));
    for (int i = -1; i <= 1; i += 2) {
        float ex = x + i * 10 * s, ey = y - 5 * s;
        if (hit) {                       /* крестики вместо глаз */
            ar_line(ex - 4 * s, ey - 4 * s, ex + 4 * s, ey + 4 * s, 2.6f * s, 0x16100C);
            ar_line(ex - 4 * s, ey + 4 * s, ex + 4 * s, ey - 4 * s, 2.6f * s, 0x16100C);
        } else {
            ar_disc(ex, ey, 5.5f * s, 0xFFFFFF);
            ar_disc(ex + 1.2f * s * sinf(t * 3), ey + 1, 3 * s, 0x16100C);
        }
        ar_line(x + i * 8 * s, y + 8 * s, x + i * 21 * s, y + 5 * s, 1.4f * s, 0x2A1C14);
    }
    ar_ellipse(x, y + 5 * s, 6 * s, 4.5f * s, kind == M_HOG ? 0x16100C : 0xFF7A8A);
    if (kind == M_MOLE || kind == M_GOLD) ar_rect(x, y + 14 * s, 9 * s, 7 * s, 1.5f, 0xFFFFFF);
    if (kind == M_HELM && hp > 1) {
        ar_ellipse(x, y - 17 * s, 25 * s, 15 * s, 0xFFD60A);
        ar_line(x - 28 * s, y - 10 * s, x + 28 * s, y - 10 * s, 5 * s, 0xE0A800);
        ar_disc(x, y - 20 * s, 6 * s, 0xFFFFFF);
    }
}

static void draw(void)
{
    ar_hud(34, -1);
    if (s_combo >= 10) {
        char b[16];
        snprintf(b, sizeof(b), "x%d", s_combo / 10 + 1 > 5 ? 5 : s_combo / 10 + 1);
        ar_text(AR_C, 60, &pip_font_20, 0xFFD60A, b);
    }
    static const uint8_t order[HOLES] = { 4, 5, 3, 0, 6, 2, 1 };   /* дальние раньше ближних */
    for (int n = 0; n < HOLES; n++) {
        hole_t *h = &s_h[order[n]];
        if (h->st == P_EMPTY) continue;
        /* ниже края норки не рисуем: сначала прямой срез, потом передняя кромка */
        ar_clip_bottom(h->y + 10);
        creature(h->x, h->y, h->up, h->kind, h->hp, h->st == P_HIT, h->flash > 0, 1, s_time + order[n]);
        ar_clip_bottom(AR_W);
        ar_arc(h->x, h->y - 58, 78, 10, AR_PI / 2 - 0.52f, AR_PI / 2 + 0.52f, 0x8A5A34);
        ar_arc(h->x, h->y - 58, 76, 3, AR_PI / 2 - 0.5f, AR_PI / 2 + 0.5f, 0xB07A48);
    }
    if (s_ham_t > 0) {
        float p = 1 - s_ham_t / 0.22f, a = p < 0.35f ? -1.1f + 1.1f * p / 0.35f : -0.5f * (p - 0.35f);
        float px = s_ham_x + 62, py = s_ham_y + 12, c = cosf(a), s = sinf(a);
        float hx = px - 62 * c, hy = py - 12 + 62 * s;
        ar_line(px, py, hx, hy, 8, 0xD8A060);
        ar_line(hx - 17 * s, hy - 17 * c, hx + 17 * s, hy + 17 * c, 26, 0x7A2020);
        ar_line(hx - 16 * s, hy - 16 * c, hx + 16 * s, hy + 16 * c, 21, 0xE83A3A);
    }
}

static void art(float x, float y, float t)
{
    float up = 0.55f + 0.45f * sinf(t * 2.2f);
    ar_ellipse(x, y + 44, 74, 28, 0x8A5A34);
    ar_ellipse(x, y + 42, 62, 20, 0x100806);
    ar_clip_bottom(y + 54);
    creature(x, y + 36, up, (int)(t * 2.2f / (2 * AR_PI) + 0.25f) % 2 ? M_GOLD : M_HELM, 2, false, false, 1.6f, t);
    ar_clip_bottom(AR_W);
    ar_arc(x, y - 54, 116, 14, AR_PI / 2 - 0.52f, AR_PI / 2 + 0.52f, 0x8A5A34);
}

extern const ar_cover_t cover_moles;

const arc_game_t arc_moles = {
    .name = "Кроты",
    .how = "Бей по кротам, пока есть время.\nВ каске — два удара.\nЁжика не трогай!",
    .key = "arc_moles", .color = 0xFFB020,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_moles,
};
