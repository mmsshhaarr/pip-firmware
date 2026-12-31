/*
 * «Бомбы»: енот-хулиган наверху бросает бомбы — лови их ведром с водой.
 * Веди пальцем где угодно: ведро повторяет движение. Упустил бомбу — минус
 * жизнь, и взрывается всё, что было в воздухе. Колючку ловить нельзя!
 * Бомба на парашюте летит медленно и стоит дороже, ракета — быстро.
 */
#include "arcade.h"

#define N_ITEM   16
#define BUCKET_Y 372.0f
#define FLOOR_Y  410.0f
#define THROW_Y  112.0f
#define RANGE    132.0f

enum { I_BOMB, I_CHUTE, I_ROCKET, I_SPIKE, I_COIN, I_LIFE, I_WIDE, I_SLOW };

typedef struct { float x, y, vy, a, w, x0; int kind; bool on; } item_t;

static item_t s_it[N_ITEM];
static float s_bx, s_want, s_half, s_last_x, s_foe, s_foe_want, s_foe_v, s_throw_t, s_wide_t, s_slow_t;
static float s_pause, s_splash, s_arm, s_boom, s_time, s_tiltb;
static int s_lives, s_wave, s_left, s_combo, s_caught;
static bool s_drag;

static void next_wave(int w)
{
    s_wave = w;
    s_left = 11 + w * 4;
    if (s_left > 60) s_left = 60;
    s_pause = 1.3f;
    char b[32];
    snprintf(b, sizeof(b), "Раунд %d", w);
    ar_title(b, 0xFFFFFF);
}

static bool init(void)
{
    memset(s_it, 0, sizeof(s_it));
    s_bx = s_want = AR_C;
    s_half = 44;
    s_foe = s_foe_want = AR_C;
    s_foe_v = 0;
    s_wide_t = s_slow_t = s_splash = s_arm = s_boom = s_time = s_throw_t = s_tiltb = 0;
    s_lives = 3;
    s_combo = s_caught = 0;
    s_drag = false;
    ar_bg_begin();
    ar_bg_radial(0x2B2F6E, 0x0B0C28);
    ar_disc(338, 178, 24, 0xFFF0C0);     /* луна */
    ar_disc(328, 172, 20, 0x282C68);
    for (int i = 0; i < 40; i++) ar_disc(ar_rnd(40, 426), ar_rnd(120, 300), ar_rnd(0.6f, 1.5f), 0xAAB2F0);
    for (int i = 0; i < 9; i++) {        /* город */
        float x = 34 + i * 50, h = 60 + (i * 37 % 60);
        ar_rect(x, 410 - h / 2, 46, h, 2, 0x161A44);
        for (int k = 0; k < 9; k++)
            if ((i * 5 + k * 3) % 4) ar_rect(x - 13 + k % 3 * 13, 420 - h + k / 3 * 16, 6, 8, 1, (i + k) % 3 ? 0x2C336E : 0xE8C860);
    }
    ar_rect(AR_C, 98, 330, 14, 5, 0x7A4A3A);         /* карниз хулигана */
    ar_rect(AR_C, 94, 330, 4, 2, 0xB87858);
    for (int i = 0; i < 11; i++) ar_line(83 + i * 30, 95, 83 + i * 30, 104, 2, 0x5A3428);
    ar_rect(AR_C, 442, 460, 56, 4, 0x24284E);        /* мостовая */
    ar_rect(AR_C, 415, 460, 4, 1, 0x5A62A8);
    ar_bg_end();
    next_wave(1);
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_MOVE && s_drag) s_want = ar_clamp(s_want + (x - s_last_x) * 1.45f, AR_C - RANGE - 12, AR_C + RANGE + 12);
    s_last_x = x;
    s_drag = ev != AR_UP;
}

static bool is_bomb(int k) { return k == I_BOMB || k == I_CHUTE || k == I_ROCKET; }

static void toss(void)
{
    for (int i = 0; i < N_ITEM; i++) {
        item_t *t = &s_it[i];
        if (t->on) continue;
        int r = ar_irnd(100), k = I_BOMB;
        if (s_wave >= 2 && r < 14) k = I_ROCKET;
        else if (s_wave >= 2 && r < 26) k = I_CHUTE;
        else if (s_wave >= 3 && r < 38) k = I_SPIKE;
        else if (r > 92) k = I_COIN;
        else if (r > 89) k = ar_irnd(5) ? (ar_irnd(2) ? I_WIDE : I_SLOW) : I_LIFE;
        float v = 135 + fminf(s_wave * 17, 190);
        if (k == I_ROCKET) v *= 1.45f;
        if (k == I_CHUTE) v *= 0.55f;
        if (!is_bomb(k)) v *= 0.85f;
        *t = (item_t){ s_foe, THROW_Y, v, ar_rnd(0, 6), ar_rnd(-4, 4), s_foe, k, true };
        s_arm = 0.15f;
        if (k == I_ROCKET) ar_beep(1400, 30);
        return;
    }
}

static void explode_all(void)
{
    for (int i = 0; i < N_ITEM; i++) {
        item_t *t = &s_it[i];
        if (!t->on) continue;
        if (is_bomb(t->kind)) ar_burst(t->x, t->y, 8, ar_irnd(2) ? 0xFF7A1A : 0xFFD60A, 220);
        t->on = false;
    }
    s_boom = 0.35f;
    ar_shake(14);
    ar_beep2(160, 90, 130);
}

static void lose_life(const char *why)
{
    s_lives--;
    s_combo = 0;
    explode_all();
    if (s_lives <= 0) {
        ar_over();
        return;
    }
    ar_title(why, 0xFF6A5A);
    s_pause = 1.5f;
    if (s_left < 5) s_left = 5;
}

static void caught(item_t *t)
{
    char b[32];
    t->on = false;
    if (t->kind == I_SPIKE) {
        lose_life("Ой, колючка!");
        return;
    }
    int pts = t->kind == I_COIN ? 100 : t->kind == I_CHUTE ? 30 : t->kind == I_ROCKET ? 25 : 10;
    s_combo++;
    int mult = 1 + s_combo / 10;
    if (mult > 5) mult = 5;
    ar_score += pts * mult;
    s_splash = 0.25f;
    ar_burst(t->x, BUCKET_Y - 24, 6, t->kind == I_COIN ? 0xFFD60A : 0x7FD8FF, 170);
    if (s_combo % 10 == 0 && mult <= 5) {
        snprintf(b, sizeof(b), "Очки x%d", mult);
        ar_pop(s_bx, BUCKET_Y - 50, 0xFFD60A, b);
    }
    switch (t->kind) {
    case I_COIN: ar_pop(t->x, BUCKET_Y - 40, 0xFFD60A, "Монета!"); ar_beep2(1100, 1500, 40); break;
    case I_LIFE: if (s_lives < 5) s_lives++; ar_pop(t->x, BUCKET_Y - 40, 0xFF4D6A, "+ жизнь"); ar_beep2(880, 1320, 60); break;
    case I_WIDE: s_wide_t = 12; ar_pop(t->x, BUCKET_Y - 40, 0x30D158, "Большое ведро!"); ar_beep2(700, 1050, 60); break;
    case I_SLOW: s_slow_t = 6; ar_pop(t->x, BUCKET_Y - 40, 0x9FE8FF, "Замедление!"); ar_beep2(1050, 700, 60); break;
    default: ar_beep(420 + 25 * (s_combo % 10), 30); break;
    }
}

static void step(float dt)
{
    s_time += dt;
    if (s_wide_t > 0) s_wide_t -= dt;
    if (s_slow_t > 0) s_slow_t -= dt;
    if (s_splash > 0) s_splash -= dt;
    if (s_arm > 0) s_arm -= dt;
    if (s_boom > 0) s_boom -= dt;
    s_half += ((s_wide_t > 0 ? 66 : 44) - s_half) * fminf(1, dt * 9);
    float old = s_bx;
    s_bx += (s_want - s_bx) * fminf(1, dt * 26);
    s_tiltb += (ar_clamp((s_bx - old) / dt * 0.0006f, -0.3f, 0.3f) - s_tiltb) * fminf(1, dt * 12);

    if (s_pause > 0) {
        s_pause -= dt;
        return;
    }
    float slow = s_slow_t > 0 ? 0.5f : 1;

    /* хулиган бегает и бросает; расстояние подобрано так, чтобы успеть всегда */
    s_foe_v = 125 + fminf(s_wave * 16, 180);
    float d = s_foe_want - s_foe, mv = s_foe_v * slow * dt;
    if (fabsf(d) <= mv) {
        s_foe = s_foe_want;
        s_foe_want = AR_C + ar_rnd(-RANGE, RANGE);
    } else {
        s_foe += d > 0 ? mv : -mv;
    }
    bool any = false;
    for (int i = 0; i < N_ITEM; i++) any |= s_it[i].on;
    if (s_left > 0) {
        s_throw_t -= dt * slow;
        if (s_throw_t <= 0) {
            toss();
            s_left--;
            s_throw_t = ar_rnd(0.6f, 0.95f) * fmaxf(0.3f, 0.92f - s_wave * 0.06f);
        }
    } else if (!any) {
        int bonus = 50 * s_wave;
        char b[32];
        snprintf(b, sizeof(b), "Чисто! +%d", bonus);
        ar_score += bonus;
        ar_pop(AR_C, 250, 0x30D158, b);
        ar_jingle(true);
        next_wave(s_wave + 1);
        return;
    }

    for (int i = 0; i < N_ITEM; i++) {
        item_t *t = &s_it[i];
        if (!t->on) continue;
        float py = t->y;
        t->y += t->vy * slow * dt;
        t->a += t->w * dt;
        if (t->kind == I_CHUTE) t->x = ar_clamp(t->x0 + 34 * sinf(t->a * 0.5f + (t->y - THROW_Y) * 0.02f) - 34 * sinf(t->a * 0.5f), AR_C - RANGE, AR_C + RANGE);
        /* край ведра пересёк предмет между кадрами */
        float rim = BUCKET_Y - 22;
        if (py <= rim + 14 && t->y >= rim && fabsf(t->x - s_bx) < s_half + 5) {
            caught(t);
            if (s_pause > 0 || s_lives <= 0) return;
            continue;
        }
        if (t->y > FLOOR_Y) {
            t->on = false;
            if (is_bomb(t->kind)) {
                ar_burst(t->x, t->y, 26, 0xFF9F0A, 330);
                lose_life("Бабах!");
                return;
            }
        }
    }
}

static void bomb(float x, float y, float a, float r, uint32_t c, float t)
{
    float fx = x + r * 1.25f * sinf(a), fy = y - r * 1.25f * cosf(a);
    ar_line(x + r * 0.8f * sinf(a), y - r * 0.8f * cosf(a), fx, fy, 3.5f, 0xC8A060);
    ar_disc(fx, fy, r * 0.28f * (1.3f + 0.5f * sinf(t * 30)), 0xFFB020);
    ar_disc(fx, fy, r * 0.14f, 0xFFFFFF);
    ar_disc(x, y, r, 0x05060C);
    ar_disc(x, y, r - 1.5f, c);
    ar_disc(x - r * 0.35f, y - r * 0.4f, r * 0.22f, ar_mix(c, 0xFFFFFF, 0.7f));
}

static void raccoon(float x, float y, float s, float t, bool arm, bool happy)
{
    float bob = 2 * s * sinf(t * 9);
    y += bob;
    for (int i = -1; i <= 1; i += 2) {
        ar_disc(x + i * 19 * s, y - 17 * s, 9 * s, 0x5B6070);
        ar_disc(x + i * 19 * s, y - 16 * s, 5 * s, 0x2A2D38);
        ar_line(x + i * 20 * s, y + 18 * s, x + i * (arm ? 12 : 29) * s, y + (arm ? 34 : 12) * s, 8 * s, 0x5B6070);
    }
    ar_ellipse(x, y, 27 * s, 23 * s, 0x8A90A2);
    ar_ellipse(x, y + 8 * s, 17 * s, 12 * s, 0xE8EAF2);
    for (int i = -1; i <= 1; i += 2) {
        ar_ellipse(x + i * 11 * s, y - 3 * s, 10 * s, 7.5f * s, 0x23252F);
        ar_disc(x + i * 10 * s, y - 3 * s, 4.6f * s, 0xFFFFFF);
        ar_disc(x + i * 10 * s, y - 2 * s, 2.4f * s, 0x101018);
        ar_line(x + i * 4 * s, y - 9 * s, x + i * 15 * s, y - 13 * s, 2.6f * s, 0x23252F);
    }
    ar_ellipse(x, y + 6 * s, 4.5f * s, 3 * s, 0x101018);
    ar_arc(x, y + 8 * s, (happy ? 8 : 6) * s, 2.2f * s, 0.4f, AR_PI - 0.4f, 0x23252F);
}

static void draw(void)
{
    raccoon(s_foe, 66, 1, s_time, s_arm > 0, s_boom > 0 || s_pause > 0);

    for (int i = 0; i < N_ITEM; i++) {
        item_t *t = &s_it[i];
        if (!t->on) continue;
        float x = t->x, y = t->y;
        switch (t->kind) {
        case I_BOMB: bomb(x, y, 0.5f * sinf(t->a), 13, 0x2C3040, s_time); break;
        case I_CHUTE:
            ar_line(x - 17, y - 30, x, y - 10, 1.5f, 0xE8E8F0);
            ar_line(x + 17, y - 30, x, y - 10, 1.5f, 0xE8E8F0);
            ar_clip_bottom(y - 27);
            ar_ellipse(x, y - 28, 21, 17, 0xFF5A78);
            ar_ellipse(x, y - 28, 8, 17, 0xFFFFFF);
            ar_clip_bottom(AR_W);
            bomb(x, y, 0.2f, 13, 0x7A3CC8, s_time);
            break;
        case I_ROCKET:
            ar_line(x, y - 18, x, y - 26 - 5 * sinf(s_time * 40), 7, 0xFFB020);
            ar_line(x - 8, y - 15, x + 8, y - 15, 5, 0xB02030);
            ar_line(x, y - 12, x, y + 8, 14, 0xFF4040);
            ar_disc(x, y + 9, 5.5f, 0xFFFFFF);
            break;
        case I_SPIKE:
            for (int k = 0; k < 8; k++) {
                float a = t->a + k * AR_PI / 4;
                ar_line(x, y, x + 19 * cosf(a), y + 19 * sinf(a), 4, 0xD8FF5A);
            }
            ar_disc(x, y, 11, 0x5FAF2A);
            ar_disc(x - 4, y - 1, 2.4f, 0x101018);
            ar_disc(x + 4, y - 1, 2.4f, 0x101018);
            break;
        case I_COIN:
            ar_ellipse(x, y, 3 + 11 * fabsf(cosf(t->a + s_time * 4)), 14, 0xB87A00);
            ar_ellipse(x, y, 1 + 10 * fabsf(cosf(t->a + s_time * 4)), 11, 0xFFD60A);
            break;
        default: {
            uint32_t c = t->kind == I_LIFE ? 0xFF4D6A : t->kind == I_WIDE ? 0x30D158 : 0x40A8E8;
            ar_disc(x, y, 16, 0xFFFFFF);
            ar_disc(x, y, 14, c);
            ar_text(x, y, &pip_font_20, 0xFFFFFF, t->kind == I_LIFE ? PIP_SYMBOL_HEART : t->kind == I_WIDE ? "Ш" : PIP_SYMBOL_CLOCK);
            break;
        }
        }
    }

    /* ведро: стенки, вода, блик */
    float h = s_half, sk = s_tiltb * 24;
    uint32_t c = s_wide_t > 0 && s_wide_t < 2.5f && fmodf(s_wide_t, 0.3f) < 0.15f ? 0xFFFFFF : 0xE0453A;
    float w = s_splash > 0 ? 4 * sinf(s_splash * 40) : 0;
    for (int i = 0; i < 9; i++) {
        float k = i / 8.0f, y = BUCKET_Y - 18 + k * 38, hw = h - 9 * k;
        ar_line(s_bx - hw + sk * (1 - k), y, s_bx + hw + sk * (1 - k), y, 7, i == 2 ? 0xFFFFFF : i > 5 ? ar_mix(c, 0x000000, 0.3f) : c);
    }
    ar_ellipse(s_bx + sk, BUCKET_Y - 20, h + 3, 8, 0xFFC0B8);
    ar_ellipse(s_bx + sk, BUCKET_Y - 20 + w * 0.3f, h - 1, 5.5f, 0x3FA8F0);
    ar_ellipse(s_bx + sk - h * 0.35f, BUCKET_Y - 21, h * 0.3f, 1.8f, 0xBFE8FF);

    if (s_boom > 0) {
        ar_alpha(s_boom);
        ar_disc(AR_C, 400, 150 * (1.4f - s_boom), 0xFFF0C0);
        ar_alpha(1);
    }
    char b[32];
    snprintf(b, sizeof(b), "%d", ar_score);
    ar_text(AR_C, 430, &pip_font_28, 0xFFFFFF, b);
    for (int i = 0; i < s_lives; i++)
        ar_text(AR_C + (i - (s_lives - 1) / 2.0f) * 22, 24, &pip_font_20, 0xFF4D6A, PIP_SYMBOL_HEART);
}

static void art(float x, float y, float t)
{
    raccoon(x, y - 42, 1.35f, t, fmodf(t, 1.0f) < 0.2f, true);
    float p = fmodf(t, 1.0f);
    bomb(x + 40 * sinf(floorf(t) * 2), y + 4 + 60 * p, 0.4f * sinf(t * 5), 13, 0x2C3040, t);
    ar_rect(x + 40 * sinf(floorf(t) * 2), y + 78, 62, 20, 5, 0xE0453A);
    ar_ellipse(x + 40 * sinf(floorf(t) * 2), y + 69, 32, 6, 0x3FA8F0);
}

extern const ar_cover_t cover_bombs;

const arc_game_t arc_bombs = {
    .name = "Бомбы",
    .how = "Веди пальцем — ведро едет.\nЛови все бомбы,\nно не зелёные колючки!",
    .key = "arc_bombs", .color = 0xFF6A3A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_bombs,
};
