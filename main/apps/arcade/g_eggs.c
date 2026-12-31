/*
 * «Волк и яйца»: карманная игра в духе советской «Электроники».
 *
 * Экран нарисован как жидкокристаллический: фигуры не плавают, а
 * «перескакивают» между готовыми местами, а погашенные едва просвечивают.
 * Четыре жёлоба — четыре четверти экрана: коснись нужной, и волк подставит
 * туда корзину.
 *
 * Первый уровень — 40 очков, каждый следующий на 10 длиннее и чуть быстрее.
 * Следующее яйцо почти всегда катится из другого лотка, так что корзину надо
 * всё время переставлять; изредка по одному жёлобу бегут два подряд.
 *
 * Остальное как в оригинале: разбитое яйцо — штраф, а если из окошка
 * выглядывает заяц — только половина (цыплёнок убегает). Три штрафа — конец.
 * На 200 и 500 очках (и дальше каждые 500) штрафы сгорают.
 *
 * За один такт катится один жёлоб из четырёх, поэтому два яйца никогда не
 * долетают одновременно — поймать можно все.
 */
#include "arcade.h"

#define TRAYS    4                   /* 0 — слева вверху, 1 — слева внизу, 2, 3 — справа */
#define POS      5                   /* положений яйца на жёлобе */
#define INK      0x1E241C
#define FLOOR_Y  384.0f
#define LEVEL_FIRST 40               /* очков на первом уровне */
#define LEVEL_MORE  10               /* на столько длиннее каждый следующий */
#define MISS_MAX 6                   /* штрафы считаем половинками */

static bool s_egg[TRAYS][POS];
static int s_beat, s_tray, s_miss, s_bonus_at, s_fall_side, s_run, s_party_n, s_next, s_level, s_level_end;
static bool s_twice;                 /* прошлые два яйца шли из одного лотка */
static float s_beat_t, s_since, s_pause, s_run_t, s_hare_t, s_time, s_party, s_catch_t, s_level_t;
static bool s_hare, s_half, s_fallen, s_dead;

static float mirror(int side, float x) { return side ? AR_W - x : x; }

static void egg_xy(int tray, int pos, float *x, float *y)
{
    float k = (pos + 0.35f) / POS;
    *x = mirror(tray / 2, 66 + 92 * k);
    *y = (tray % 2 ? 266 : 150) + 46 * k - 11;
}

/* ---------- фигуры экрана ---------- */

static void draw_egg(int tray, int pos)
{
    float x, y;
    egg_xy(tray, pos, &x, &y);
    bool tall = pos % 2 == 0;            /* катится: то стоя, то лёжа */
    ar_ellipse(x, y, tall ? 7 : 9.5f, tall ? 9.5f : 7, INK);
}

static void draw_wolf(int tray, float bob)
{
    int side = tray / 2;
    float d = side ? 1 : -1, up = tray % 2 == 0, x = AR_C + 5 * d, y = bob;
    float bx = AR_C + 56 * d, by = up ? 210 : 326;
    /* хвост, ноги, туловище */
    ar_line(x - 14 * d, y + 312, x - 38 * d, y + 330, 9, INK);
    ar_line(x - 38 * d, y + 330, x - 44 * d, y + 350, 12, INK);
    for (int i = -1; i <= 1; i += 2) {
        ar_line(x + i * 9, y + 318, x + i * 13, FLOOR_Y - 14, 12, INK);
        ar_line(x + i * 13, FLOOR_Y - 8, x + i * 13 + 11 * d, FLOOR_Y - 8, 11, INK);
    }
    ar_ellipse(x, y + 288, 22, 38, INK);
    /* голова: уши, морда, нос */
    for (int i = 0; i < 4; i++) {        /* уши — острые, сужаются кверху */
        ar_line(x - (13 + i * 1.6f) * d, y + 212 - i * 6, x - (13.5f + i * 1.6f) * d, y + 210 - i * 6, 14 - i * 3.4f, INK);
        ar_line(x + (5 + i * 0.8f) * d, y + 211 - i * 6, x + (5.5f + i * 0.8f) * d, y + 209 - i * 6, 14 - i * 3.4f, INK);
    }
    ar_ellipse(x - 2 * d, y + 224, 21, 20, INK);
    ar_ellipse(x + 20 * d, y + 232, 19, 9.5f, INK);
    ar_disc(x + 38 * d, y + 227, 5, INK);
    /* руки держат корзину */
    ar_line(x + 8 * d, y + 264, bx - 17 * d, by + 8, 8, INK);
    ar_line(x + 14 * d, y + 280, bx - 8 * d, by + 20, 8, INK);
    for (int i = 0; i < 4; i++) ar_line(bx - (21 - i * 2.5f), by + i * 7, bx + (21 - i * 2.5f), by + i * 7, 5, INK);
    ar_line(bx - 21, by, bx - 14, by + 22, 4, INK);
    ar_line(bx + 21, by, bx + 14, by + 22, 4, INK);
}

/* Светлые прорези поверх чёрного силуэта */
static void wolf_cuts(int tray, float bob)
{
    const uint32_t lcd = 0xBCC6A8;
    float d = tray / 2 ? 1 : -1, x = AR_C + 5 * d, y = bob;
    ar_ellipse(x + 5 * d, y + 219, 6, 7, lcd);
    ar_disc(x + 7 * d, y + 220, 3, INK);
    ar_line(x + 12 * d, y + 237, x + 32 * d, y + 236, 2.2f, lcd);
    ar_line(x - 17, y + 252, x + 17, y + 252, 3, lcd);           /* шарф */
    ar_line(x - 20, y + 312, x + 20, y + 312, 3, lcd);           /* пояс */
}

static void draw_hare(void)
{
    ar_line(118, 92, 113, 66, 8, INK);
    ar_line(134, 92, 139, 66, 8, INK);
    ar_ellipse(126, 98, 16, 13, INK);
}

static void draw_chick(float x, float y, int step)
{
    ar_ellipse(x, y, 11, 9, INK);
    ar_disc(x + 9, y - 10, 7, INK);
    ar_line(x + 15, y - 10, x + 20, y - 8, 3.5f, INK);
    int k = step % 2 ? 6 : -2;
    ar_line(x - 3, y + 7, x - 3 - k, y + 15, 2.5f, INK);
    ar_line(x + 3, y + 7, x + 3 + k, y + 15, 2.5f, INK);
}

static void draw_splat(int side)
{
    float x = mirror(side, 170), y = FLOOR_Y - 5;
    ar_ellipse(x, y, 24, 5, INK);
    ar_line(x - 13, y - 5, x - 18, y - 15, 5, INK);
    ar_line(x - 18, y - 15, x - 8, y - 11, 5, INK);
    ar_line(x + 12, y - 5, x + 18, y - 14, 5, INK);
    ar_line(x + 18, y - 14, x + 9, y - 10, 5, INK);
}

static void draw_miss(int i) { draw_chick(318 + i * 30, 92, 0); }

/* Семисегментная цифра */
static void draw_digit(float x, float y, int n)
{
    static const uint8_t seg[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
    const float w = 8.5f, h = 10.5f;
    int m = seg[n];
    if (m & 1) ar_line(x - w + 3, y - 2 * h, x + w - 3, y - 2 * h, 4.4f, INK);
    if (m & 2) ar_line(x + w, y - 2 * h + 3, x + w, y - 3, 4.4f, INK);
    if (m & 4) ar_line(x + w, y + 3, x + w, y + 2 * h - 3, 4.4f, INK);
    if (m & 8) ar_line(x - w + 3, y + 2 * h, x + w - 3, y + 2 * h, 4.4f, INK);
    if (m & 16) ar_line(x - w, y + 3, x - w, y + 2 * h - 3, 4.4f, INK);
    if (m & 32) ar_line(x - w, y - 2 * h + 3, x - w, y - 3, 4.4f, INK);
    if (m & 64) ar_line(x - w + 3, y, x + w - 3, y, 4.4f, INK);
}

static float digit_x(int i) { return AR_C + (i - 1.5f) * 27; }

/* ---------- фон: цветная печать и погашенные сегменты ---------- */

static void hen(float x, float y, float d)
{
    ar_line(x - 14 * d, y - 2, x - 22 * d, y - 16, 9, 0xD8D2C0);
    ar_ellipse(x, y, 20, 15, 0xF4F0E4);
    ar_ellipse(x - 3 * d, y + 1, 10, 7, 0xD8D2C0);
    ar_disc(x + 14 * d, y - 15, 9, 0xF4F0E4);
    ar_disc(x + 11 * d, y - 25, 4, 0xD0453A);
    ar_disc(x + 16 * d, y - 25, 4, 0xD0453A);
    ar_line(x + 23 * d, y - 14, x + 27 * d, y - 12, 4, 0xE8A030);
    ar_disc(x + 17 * d, y - 16, 1.8f, 0x20201C);
}

static void draw_back(void)
{
    ar_bg_begin();
    ar_bg_radial(0xC2CCAE, 0x8F9B7C);
    ar_rect(AR_C, 428, 466, 80, 0, 0x7FA35C);
    for (int i = 0; i < 40; i++) {
        float x = 60 + i * 9;
        ar_line(x, 392, x + (i % 3 - 1) * 3, 382 - i % 4, 2.4f, 0x6C9050);
    }
    ar_rect(126, 94, 58, 54, 5, 0x9A6A48);          /* окошко зайца */
    ar_rect(126, 94, 46, 42, 2, 0xC2CCAE);
    ar_line(92, 66, 126, 50, 6, 0xB0503C);
    ar_line(126, 50, 160, 66, 6, 0xB0503C);
    for (int t = 0; t < TRAYS; t++) {
        int s = t / 2;
        float y = t % 2 ? 266 : 150;
        ar_line(mirror(s, 14), y, mirror(s, 66), y, 7, 0x8A5C3C);
        ar_line(mirror(s, 66), y, mirror(s, 158), y + 46, 7, 0x8A5C3C);
        ar_line(mirror(s, 66), y - 2, mirror(s, 158), y + 44, 2.5f, 0xC08C60);
        hen(mirror(s, t % 2 ? 40 : 48), y - 20, s ? -1 : 1);
    }
    ar_alpha(0.055f);
    for (int t = 0; t < TRAYS; t++) {
        draw_wolf(t, 0);
        for (int p = 0; p < POS; p++) draw_egg(t, p);
    }
    draw_hare();
    for (int i = 0; i < 4; i++) draw_digit(digit_x(i), 66, 8);
    for (int i = 0; i < 3; i++) draw_miss(i);
    for (int i = 0; i < 2; i++) draw_splat(i);
    ar_alpha(1);
    ar_bg_end();
}

/* ---------- ход игры ---------- */

static bool init(void)
{
    memset(s_egg, 0, sizeof(s_egg));
    s_beat = s_miss = s_run = s_party_n = s_fall_side = 0;
    s_tray = 0;
    s_bonus_at = 200;
    s_beat_t = s_pause = s_run_t = s_time = s_party = s_catch_t = 0;
    s_level_t = 0;
    s_level = 0;
    s_level_end = LEVEL_FIRST;
    s_twice = false;
    s_next = ar_irnd(TRAYS);
    s_since = 9;
    s_hare = s_half = s_fallen = s_dead = false;
    s_hare_t = 6;
    draw_back();
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_UP) return;
    s_tray = (x < AR_C ? 0 : 2) + (y < 248 ? 0 : 1);
}

/* За сколько секунд яйцо скатывается по жёлобу; дальше таблицы каждый уровень
 * на 0,2 с быстрее, но не быстрее ROLL_MIN: иначе его уже не поймать */
#define ROLL_MIN 0.9f
static const float ROLL[] = { 2.8f, 2.6f, 2.3f, 2.1f, 1.9f };
#define ROLL_N ((int)(sizeof(ROLL) / sizeof(ROLL[0])))

static float beat_len(void)
{
    float roll = s_level < ROLL_N ? ROLL[s_level]
                                  : ROLL[ROLL_N - 1] - 0.2f * (s_level - ROLL_N + 1);
    return fmaxf(roll, ROLL_MIN) / (TRAYS * POS);     /* за такт сдвигается один лоток */
}

/* Откуда катить следующее яйцо: обычно из другого лотка и лучше из пустого,
 * но изредка — ещё раз из того же (трёх подряд не бывает) */
static void pick_next(int last)
{
    s_twice = !s_twice && ar_irnd(100) < 14;
    if (s_twice) {
        s_next = last;
        return;
    }
    int free_n = 0, pick = -1;
    for (int t = 0; t < TRAYS; t++) {
        bool busy = t == last;
        for (int p = 0; p < POS; p++) busy |= s_egg[t][p];
        if (!busy && ar_irnd(++free_n) == 0) pick = t;
    }
    s_next = pick >= 0 ? pick : (last + 1 + ar_irnd(TRAYS - 1)) % TRAYS;
}

static void smash(int tray)
{
    s_fall_side = tray / 2;
    s_half = s_hare;
    s_miss += s_half ? 1 : 2;
    s_fallen = true;
    s_run = 0;
    s_run_t = 0;
    s_pause = s_half ? 1.5f : 1.1f;
    memset(s_egg, 0, sizeof(s_egg));
    ar_beep2(220, 130, 90);
    ar_shake(4);
    if (s_miss >= MISS_MAX) s_dead = true;
}

static void add_point(void)
{
    ar_score++;
    s_catch_t = 0.09f;
    ar_beep(1250, 22);
    if (ar_score == s_bonus_at) {
        s_bonus_at = ar_score < 500 ? 500 : ar_score + 500;
        if (s_miss) {
            ar_title("Штрафы сгорели!", 0xFFFFFF);
            ar_jingle(true);
        }
        s_miss = 0;
    }
    if (ar_score % 1000 == 0) {          /* тот самый мультфильм, который всем обещали */
        s_party = 6;
        memset(s_egg, 0, sizeof(s_egg));
        ar_title("Мультик!", 0xFFFFFF);
        ar_jingle(true);
    } else if (ar_score >= s_level_end) {
        s_level++;
        s_level_end += LEVEL_FIRST + LEVEL_MORE * s_level;
        char b[32];
        snprintf(b, sizeof(b), "Уровень %d", s_level + 1);
        ar_title(b, 0xFFFFFF);
        ar_jingle(true);
        memset(s_egg, 0, sizeof(s_egg));
        s_level_t = 1.3f;                /* передышка */
    }
}

static void beat(void)
{
    int t = s_beat++ % TRAYS;
    bool last = s_egg[t][POS - 1], any = last;
    for (int p = POS - 1; p > 0; p--) {
        s_egg[t][p] = s_egg[t][p - 1];
        any |= s_egg[t][p];
    }
    s_egg[t][0] = false;
    if (last) {
        if (s_tray != t) {
            smash(t);
            return;
        }
        add_point();
        if (s_party > 0 || s_level_t > 0) return;
    } else if (any) {
        ar_beep(620 + 90 * t, 14);       /* у каждого жёлоба свой тон */
    }
    /* новое яйцо: на экране их немного */
    int on = 0;
    for (int k = 0; k < TRAYS; k++)
        for (int p = 0; p < POS; p++) on += s_egg[k][p];
    float gap = fmaxf(0.32f, 0.58f - 0.04f * s_level);
    if (t == s_next && s_since >= gap && on < (s_level < 3 ? 3 : 4)) {
        s_egg[t][0] = true;
        s_since = 0;
        pick_next(t);
    }
}

static void step(float dt)
{
    s_time += dt;
    if (s_catch_t > 0) s_catch_t -= dt;
    if (s_party > 0) {
        s_party -= dt;
        s_run_t += dt;
        if (s_run_t > 0.13f) {
            s_run_t = 0;
            s_party_n++;
            ar_beep(500 + ar_irnd(5) * 150, 40);
        }
        return;
    }
    if (s_level_t > 0) {
        s_level_t -= dt;
        return;
    }
    if (s_pause > 0) {
        s_pause -= dt;
        s_run_t += dt;
        if (s_run_t > 0.17f) {
            s_run_t = 0;
            s_run++;
            if (s_half) ar_beep(1500, 15);
        }
        if (s_pause <= 0) {
            s_fallen = false;
            s_since = 9;
            if (s_dead) ar_over();
        }
        return;
    }
    s_hare_t -= dt;
    if (s_hare_t <= 0) {
        s_hare = !s_hare;
        s_hare_t = s_hare ? ar_rnd(4, 8) : ar_rnd(6, 13);
    }
    s_since += dt;
    s_beat_t += dt;
    float len = beat_len();
    if (s_beat_t >= len) {
        s_beat_t = fminf(s_beat_t - len, len);
        beat();
    }
}

static void draw(void)
{
    bool blink = fmodf(s_time, 0.5f) < 0.25f;
    int n = ar_score % 10000;
    for (int i = 3; i >= 0; i--, n /= 10) {
        draw_digit(digit_x(i), 66, n % 10);
        if (n < 10) break;
    }
    char lv[48];
    snprintf(lv, sizeof(lv), "Уровень %d, до %d", s_level + 1, s_level_end);
    ar_text(AR_C, 420, &pip_font_20, 0xFFFFFF, lv);
    for (int i = 0; i < 3; i++)          /* половинка штрафа мигает */
        if (s_miss >= 2 * i + 2 || (s_miss == 2 * i + 1 && blink)) draw_miss(i);
    if (s_hare) {
        draw_hare();
        ar_disc(120, 96, 2.4f, 0xBCC6A8);
        ar_disc(132, 96, 2.4f, 0xBCC6A8);
    }
    for (int t = 0; t < TRAYS; t++)
        for (int p = 0; p < POS; p++)
            if (s_egg[t][p]) draw_egg(t, p);

    if (s_party > 0) {                   /* волк пляшет, цыплята бегут */
        int t = s_party_n / 2 % TRAYS;
        draw_wolf(t, s_party_n % 2 ? -5 : 0);
        wolf_cuts(t, s_party_n % 2 ? -5 : 0);
        for (int i = 0; i < 6; i++) {
            float x = fmodf(s_party_n * 13 + i * 74, 460);
            draw_chick(x, FLOOR_Y + 6 - (s_party_n + i) % 2 * 5, s_party_n + i);
        }
        return;
    }
    float bob = s_catch_t > 0 ? 3 : 0;
    draw_wolf(s_tray, bob);
    wolf_cuts(s_tray, bob);
    if (s_fallen) {
        if (!s_half || s_run < 2) draw_splat(s_fall_side);
        else draw_chick(s_fall_side ? 296 + (s_run - 2) * 24 : 170 - (s_run - 2) * 24, FLOOR_Y - 8, s_run);
    }
}

static void art(float x, float y, float t)
{
    ar_disc(x, y, 104, 0xB4BF9E);
    int k = (int)(t * 5) % 6;
    ar_line(x - 88, y - 38, x - 26, y - 4, 7, 0x8A5C3C);
    ar_line(x + 88, y - 38, x + 26, y - 4, 7, 0x8A5C3C);
    if (k < 5) {
        float q = k / 5.0f;
        ar_ellipse(x - 80 + 58 * q, y - 46 + 32 * q, k % 2 ? 9 : 7, k % 2 ? 7 : 9, 0xFFF8E8);
    }
    /* морда волка над корзиной */
    for (int i = 0; i < 6; i++) {
        ar_disc(x - 23 - i * 1.6f, y - 14 - i * 6, 13 - i * 2, INK);
        ar_disc(x + 23 + i * 1.6f, y - 14 - i * 6, 13 - i * 2, INK);
    }
    ar_disc(x, y + 6, 36, INK);
    ar_ellipse(x, y + 24, 24, 17, 0x59614E);
    ar_ellipse(x, y + 15, 9, 6, 0x0E110C);
    for (int i = -1; i <= 1; i += 2) {
        ar_ellipse(x + i * 13, y - 4, 8, 9, 0xFFFFFF);
        ar_disc(x + i * 13 + (k < 3 ? -3 : 0), y - 5 + (k > 2 ? 4 : 0), 4, 0x101010);
    }
    ar_ellipse(x, y + 57, 50, 9, 0xC08C48);
    for (int i = 0; i < 4; i++) ar_line(x - 45 + i * 4, y + 62 + i * 8, x + 45 - i * 4, y + 62 + i * 8, 8, i % 2 ? 0xC08C48 : 0xA87434);
    for (int i = -1; i <= 1; i++) ar_ellipse(x + i * 24, y + 52, 11, 9, 0xFFF8E8);
}

extern const ar_cover_t cover_eggs;

const arc_game_t arc_eggs = {
    .name = "Волк и яйца",
    .how = "Коснись угла, где яйцо, —\nволк подставит корзину.\nС каждым уровнем быстрее",
    .key = "arc_eggs", .color = 0xE0533A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_eggs,
};
