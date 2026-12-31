/*
 * «Бегун»: платформер-бегун. Перед игрой выбираешь героя — сестру или брата
 * (рисунки — в siblings_art.h). Герой сам бежит вправо. Касание — прыжок (держи палец — прыжок выше),
 * касание в воздухе — второй прыжок. Собирай монетки, бей головой блоки «?»,
 * прыгай врагам на макушку (Ёжика не трогай — он колючий), ищи секреты:
 * невидимые блоки и тайники наверху, куда подбрасывает пружина.
 * В середине уровня — флажок-сохранение, в конце — финишный флаг.
 * Каждый третий уровень кончается ареной с мини-боссом: прыгни ему на голову
 * несколько раз. Миры сменяются: холмы, дюны, льды, огненная ночь.
 * Уровни собираются из готовых кусков; чем дальше, тем кусков больше
 * и тем они сложнее, а герой бежит быстрее.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "game_util.h"
#include "siblings_art.h"

#define TICK_MS     20
#define T           40          /* клетка уровня, px */
#define ROWS        12
#define MAX_COLS    300
#define LEVEL_H     (ROWS * T)
#define GROUND_EXT  220         /* земля тянется ниже уровня, чтобы снизу не было пустоты */
#define HW          24          /* «коробка» героя для столкновений */
#define HH          40
#define HERO_SX     175.0f      /* где герой на экране по горизонтали */
#define SPR_SCALE   2
#define SPR_OL      1
#define SPR_W       (ART_W * SPR_SCALE + 2 * SPR_OL)
#define SPR_H       (ART_H * SPR_SCALE + 2 * SPR_OL)
#define GRAV        2200.0f
#define JUMP_V      700.0f
#define JUMP_CUT    360.0f      /* отпустил палец — прыжок ниже */
#define DJUMP_V     580.0f
#define SPRING_V    1100.0f
#define STOMP_V     450.0f
#define MAX_FALL    900.0f
#define COYOTE      0.08f
#define JUMP_BUF    0.12f
#define INV_TIME    1.6f
#define HEARTS_START 3
#define HEARTS_MAX  5
#define MAX_EN      48
#define N_BALLS     4
#define PARTS       16
#define FLOATS      4
#define BUMPS       4
#define BW          80          /* босс */
#define BH          62

/* ---------- миры ---------- */

typedef struct {
    const char *name;
    uint32_t sky_top, sky_bot, dirt, top, hills, hills2;
    const char *boss;
    uint32_t boss_col;
} theme_t;

static const theme_t THEMES[4] = {
    { "Зелёные холмы", 0x07142E, 0x2F5C9C, 0x7A4A2A, 0x4CC552, 0x173F33, 0x0F2C25, "Жук-великан",   0x8E5CF7 },
    { "Жаркие дюны",   0x1E1030, 0xC8704A, 0xC08A50, 0xF2D08A, 0x7A3A30, 0x55282A, "Песчаный краб", 0xFF7A3D },
    { "Ледяные пики",  0x050F26, 0x3F6EA8, 0x4E6E90, 0xEAF6FF, 0x22405F, 0x182E45, "Снежный крот",  0x5AC8FA },
    { "Огненная ночь", 0x07030C, 0x3E0E1C, 0x3A2A3A, 0xFF6A2A, 0x2A1020, 0x1A0A14, "Лавовый бык",   0xFF375F },
};

/* ---------- куски уровней ----------
 *  .  пусто        #  земля          B  кирпич         ?  блок с монеткой
 *  H  невидимый блок (секрет)        o  монетка        ^  шипы
 *  S  пружина      g  Жучок          k  Ёжик (колючий) b  Шмель (летает)
 * Строки 10–11 — земля, герой бежит по строке 9.                         */
typedef struct {
    uint8_t tier;
    const char *r[ROWS];
} chunk_t;

static const chunk_t CHUNKS[] = {
    /* --- лёгкие --- */
    { 0, { "..........", "..........", "..........", "..........", "..........", "..........",
           "..........", "..oooooo..", "..........", "..........", "##########", "##########" } },
    { 0, { "..........", "..........", "..........", "..........", "..........", "..........",
           "....oo....", "...o..o...", "..........", "..........", "####..####", "####..####" } },
    { 0, { "............", "............", "............", "............", "............", ".....o.o....",
           "....B?B?B...", "............", "............", "............", "############", "############" } },
    { 0, { "............", "............", "............", "............", "............", "............",
           "............", ".......ooo..", "......######", "...#########", "############", "############" } },
    { 0, { "............", "............", "............", "............", "............", "............",
           "............", "....ooo.....", "............", ".......g....", "############", "############" } },
    { 0, { "............", "............", "............", "............", "............", "............",
           "...o....o...", "............", "...#....#...", "...#....#...", "############", "############" } },
    { 0, { "............", "............", "............", "............", "............", "............",
           ".......H....", "............", "..oo....oo..", "............", "############", "############" } },
    /* --- средние --- */
    { 1, { "............", "............", "............", "............", "............", "............",
           "....oooo....", "............", "............", "............", "####...#####", "####...#####" } },
    { 1, { "............", "............", "............", "............", "............", "............",
           "............", "...ooooo....", "............", "....^^......", "############", "############" } },
    { 1, { "..............", "..............", "..............", "..............", "..............", "..............",
           "......oo......", "..............", ".....####.....", "..............", "####......####", "####......####" } },
    { 1, { "..............", "..............", "......oooo....", "..............", "......BBBB....", "..............",
           "...........H..", "..............", "...S..........", "...#..........", "##############", "##############" } },
    { 1, { "............", "............", "............", "............", "............", "............",
           "............", "..ooo...ooo.", "......b.....", "............", "############", "############" } },
    { 1, { "............", "............", "............", "............", "............", "............",
           "............", ".....ooo....", "............", "........k...", "############", "############" } },
    { 1, { "............", "............", "............", "............", "............", "....o..o....",
           "...B?BB?B...", "............", "............", "......g.....", "############", "############" } },
    /* --- трудные --- */
    { 2, { "............", "............", "............", "............", "............", "............",
           "............", ".....oo.....", "............", "............", "###....#####", "###....#####" } },
    { 2, { "..............", "..............", "..............", "..............", "....o.o.o.o...", "..............",
           "...BBBBBBBB...", "..............", "..............", ".....^..^.....", "##############", "##############" } },
    { 2, { "..............", "..............", "..............", "..............", "..............", "..............",
           "..............", "..............", "....ooooo.....", "....g..g..k...", "##############", "##############" } },
    { 2, { ".............", ".............", ".............", ".............", ".............", ".............",
           ".....o...o...", "....##...##..", "...###...###.", "..####...####", "######...####", "######...####" } },
    { 2, { "............", "............", "............", "............", "............", "........b...",
           "............", "............", "....b.......", "............", "############", "############" } },
    { 2, { "...................", "...................", "...................", "...................", "...................", "............ooo....",
           "............###....", ".......###.........", "...###.............", "...................", "##...............##", "##...............##" } },
    { 2, { "..............", "..............", "....oooooo....", "..............", "....BBBBBB....", "..............",
           "..............", "..........k...", "..S.......##..", "..#...........", "######....####", "######....####" } },
};
#define N_CHUNKS ((int)(sizeof(CHUNKS) / sizeof(CHUNKS[0])))

/* ---------- состояние ---------- */

typedef enum { ST_TITLE, ST_INTRO, ST_PLAY, ST_DEAD, ST_CLEAR, ST_OVER, ST_PAUSE } state_t;
enum { EN_WALK, EN_SPIKY, EN_BEE, EN_BALL };
enum { BP_DROP, BP_WALK, BP_CROUCH, BP_LEAP, BP_STUN };

typedef struct {
    lv_obj_t *o;
    float x, y, vx, vy, by, t;
    int w, h, ins;              /* размер «коробки» и отступ картинки */
    uint8_t type;
    bool alive, dying;
} en_t;

typedef struct {
    char map[ROWS][MAX_COLS];
    lv_obj_t *cell[ROWS][MAX_COLS];
    en_t en[MAX_EN];
    int n_en;
} level_t;

typedef struct {
    lv_obj_t *o, *pupil[2];
    float x, y, vx, vy, t, inv, walk_time;
    int hp, hp_max, phase;
    bool on, dead;
} boss_t;

typedef struct { lv_obj_t *o; float x, y, vx, vy, life; bool grav; } part_t;
typedef struct { lv_obj_t *o; float x, y, life; } flt_t;
typedef struct { lv_obj_t *o; int by; float t; } bump_t;

static level_t *L;
static boss_t B;
static part_t s_part[PARTS];
static flt_t s_flt[FLOATS];
static bump_t s_bump[BUMPS];

static lv_obj_t *s_scr, *s_world, *s_hero, *s_sel;
/* герой: [кто][0 бежит, 1 прыжок][0 вправо, 1 влево] */
static lv_image_dsc_t *s_spr[2][2][2], *s_spr_big[2];
static const lv_image_dsc_t *s_spr_cur;
static int s_who;
static lv_obj_t *s_score_lbl, *s_hearts_lbl, *s_coins_lbl, *s_coin_icon, *s_banner;
static lv_obj_t *s_hpbar, *s_hpfill, *s_bossname, *s_sel_hint, *s_sel_best;
static lv_obj_t *s_hill[4], *s_cloud[3];
static lv_obj_t *s_wall, *s_check_flag, *s_spring_anim;
static lv_timer_t *s_tick;
static lv_image_dsc_t *s_img_spikes, *s_img_spiky;
static const char *const HERO_NAME[2] = { "Сестра", "Брат" };

static state_t s_state;
static uint32_t s_last_ms, s_state_at;
static int s_cols, s_level, s_world_i, s_score, s_score_start, s_coins, s_coins_start, s_hearts, s_best, s_best_world;
static int s_check_col, s_finish_col, s_combo;
static float s_arena_l, s_arena_r;
static bool s_boss_level, s_wall_closed, s_check_done, s_fell;
static float s_camx, s_camy, s_shake, s_spring_t;
static float hx, hy, hvy, s_coyote, s_jbuf, s_inv, s_anim, s_dead_t;
static bool s_ground, s_can_double, s_holding, s_no_cut, s_left;
static uint32_t s_rng;

/* ---------- мелочи ---------- */

static int rnd(int n)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (int)((s_rng >> 8) % (uint32_t)n);
}

static float frnd(float lo, float hi)
{
    return lo + (hi - lo) * (float)rnd(10000) / 10000.0f;
}

static lv_obj_t *box(lv_obj_t *p, int w, int h, uint32_t c, int rad)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, rad, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static uint32_t shade(uint32_t c, float k)
{
    int r = (int)(((c >> 16) & 0xFF) * k), g = (int)(((c >> 8) & 0xFF) * k), b = (int)((c & 0xFF) * k);
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return (uint32_t)(r << 16 | g << 8 | b);
}

/* два глаза с зрачками; look — куда смотрят: −1 влево, +1 вправо */
static void eyes(lv_obj_t *o, int x0, int gap, int y, int w, int h, int pd, lv_obj_t **pupils, int look)
{
    for (int i = 0; i < 2; i++) {
        lv_obj_t *e = box(o, w, h, 0xFFFFFF, w / 2 - 1);
        lv_obj_set_pos(e, x0 + i * gap, y);
        lv_obj_t *p = box(e, pd, pd, 0x101014, LV_RADIUS_CIRCLE);
        lv_obj_set_pos(p, look < 0 ? 0 : w - pd, (h - pd) / 2);
        if (pupils) pupils[i] = p;
    }
}

/* картинки рисуются один раз и не освобождаются: экран игры ещё виден
 * во время анимации закрытия */
static void px_set(lv_image_dsc_t *d, int x, int y, uint32_t c, uint8_t a)
{
    lv_color32_t *px = (lv_color32_t *)d->data;
    px[y * d->header.w + x] = (lv_color32_t){ .blue = c & 0xFF, .green = (c >> 8) & 0xFF, .red = (c >> 16) & 0xFF, .alpha = a };
}

static lv_image_dsc_t *sprite(const char *const *rows, bool mirror)
{
    static char buf[ART_H][ART_W + 1];
    const char *m[ART_H];
    for (int y = 0; y < ART_H; y++) {
        for (int x = 0; x < ART_W; x++) buf[y][x] = rows[y][mirror ? ART_W - 1 - x : x];
        buf[y][ART_W] = 0;
        m[y] = buf[y];
    }
    return img_from_art(m, SPR_SCALE, SPR_OL);
}

static void make_sprites(int who)
{
    const char *const *run = who == HERO_SIS ? ART_SIS : ART_BRO;
    const char *const *up = who == HERO_SIS ? ART_SIS_UP : ART_BRO_UP;
    for (int d = 0; d < 2; d++) {
        if (!s_spr[who][0][d]) s_spr[who][0][d] = sprite(run, d);
        if (!s_spr[who][1][d]) s_spr[who][1][d] = sprite(up, d);
    }
}

static void make_images(void)
{
    for (int i = 0; i < 2; i++)
        if (!s_spr_big[i]) s_spr_big[i] = img_from_art(i == HERO_SIS ? ART_SIS : ART_BRO, 4, 3);
    if (!s_img_spikes && (s_img_spikes = img_alloc(T, 20))) {
        /* три стальных шипа */
        for (int y = 0; y < 20; y++) {
            for (int x = 0; x < T; x++) {
                float lx = fmodf((float)x, T / 3.0f) - T / 6.0f;      /* от центра своего шипа */
                float half = (T / 6.0f) * (y + 1) / 20.0f;
                if (fabsf(lx) <= half) px_set(s_img_spikes, x, y, lx < 0 ? 0xE8ECF2 : 0x9AA3B0, 255);
            }
        }
    }
    if (!s_img_spiky && (s_img_spiky = img_alloc(36, 36))) {
        /* Ёжик: оранжевый шар с иголками */
        for (int y = 0; y < 36; y++) {
            for (int x = 0; x < 36; x++) {
                float dx = x - 17.5f, dy = y - 17.5f, d = hypotf(dx, dy), a = atan2f(dy, dx);
                float saw = fabsf(fmodf(a * 10.0f / (2 * (float)M_PI) + 10.0f, 1.0f) - 0.5f) * 2.0f;
                float rr = 12.0f + 6.0f * (1.0f - saw);
                if (d <= 12.5f) px_set(s_img_spiky, x, y, d < 10 ? 0xFF8A3D : 0xD35A1E, 255);
                else if (d <= rr) px_set(s_img_spiky, x, y, 0xF2E6D0, 255);
            }
        }
    }
}

/* ---------- карта ---------- */

static char tile(int c, int r)
{
    if (c < 0 || c >= s_cols) return '#';
    if (r < 0 || r >= ROWS) return '.';
    return L->map[r][c];
}

static bool solid(char t)
{
    return t == '#' || t == 'B' || t == '?' || t == 'U' || (t == 'W' && s_wall_closed);
}

static int fl(float v) { return (int)floorf(v / T); }

static void put_flat(int w)
{
    for (int i = 0; i < w && s_cols < MAX_COLS; i++, s_cols++)
        for (int r = 10; r < ROWS; r++) L->map[r][s_cols] = '#';
}

static void put_chunk(const chunk_t *ch)
{
    int w = (int)strlen(ch->r[0]);
    if (s_cols + w > MAX_COLS - 40) return;
    for (int r = 0; r < ROWS; r++) memcpy(&L->map[r][s_cols], ch->r[r], w);
    s_cols += w;
}

static void gen_level(int n)
{
    memset(L->map, '.', sizeof(L->map));
    s_cols = 0;
    s_rng = 0x9E3779B9u ^ ((uint32_t)n * 2654435761u);
    int world = (n - 1) / 3;
    s_boss_level = n % 3 == 0;
    int maxt = n >= 5 ? 2 : n >= 2 ? 1 : 0;
    int count = s_boss_level ? 4 + (world < 4 ? world : 4) : 6 + (n < 12 ? n : 12);

    put_flat(8);
    int last = -1;
    for (int i = 0; i < count; i++) {
        if (i == count / 2) {
            put_flat(3);
            s_check_col = s_cols;
            L->map[9][s_cols] = 'C';
            put_flat(3);
        }
        int idx, tries = 0;
        bool want_top = rnd(10) < 6;      /* чаще — куски самой трудной доступной сложности */
        do {
            idx = rnd(N_CHUNKS);
            tries++;
        } while ((CHUNKS[idx].tier > maxt || idx == last || (want_top && CHUNKS[idx].tier != maxt)) && tries < 60);
        last = idx;
        put_chunk(&CHUNKS[idx]);
    }
    put_flat(3);
    if (!s_boss_level) {
        s_finish_col = s_cols + 3;
        L->map[9][s_finish_col] = 'F';
        put_flat(16);
    } else {
        /* арена: левая стена появится, когда герой войдёт; 11 клеток пола; правая стена */
        int a = s_cols;
        for (int c = a; c < a + 2; c++)
            for (int r = 0; r < 10; r++) L->map[r][c] = 'W';
        put_flat(13);
        for (int c = s_cols; c < s_cols + 2; c++)
            for (int r = 0; r < ROWS; r++) L->map[r][c] = '#';
        s_cols += 2;
        s_arena_l = (a + 2) * T;
        s_arena_r = (a + 13) * T;
        s_finish_col = -1;
    }
}

/* ---------- построение мира ---------- */

static const theme_t *th(void) { return &THEMES[s_world_i % 4]; }

static void ground_rect(int c0, int c1, int r0, int r1)
{
    int h = (r1 - r0 + 1) * T + (r1 == ROWS - 1 ? GROUND_EXT : 0);
    lv_obj_t *o = box(s_world, (c1 - c0 + 1) * T, h, th()->dirt, 0);
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(shade(th()->dirt, 0.45f)), 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_side(o, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(o, 9, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(th()->top), 0);
    lv_obj_set_pos(o, c0 * T, r0 * T);
}

/* соседние столбцы с одинаковой землёй сливаются в один прямоугольник */
static void build_ground(void)
{
    int open_c[ROWS], open_r1[ROWS];
    for (int r = 0; r < ROWS; r++) open_c[r] = -1;
    for (int c = 0; c <= s_cols; c++) {
        bool cont[ROWS] = { 0 };
        for (int r = 0; c < s_cols && r < ROWS;) {
            if (L->map[r][c] != '#') {
                r++;
                continue;
            }
            int r0 = r;
            while (r < ROWS && L->map[r][c] == '#') r++;
            int r1 = r - 1;
            if (open_c[r0] < 0 || open_r1[r0] != r1) {
                if (open_c[r0] >= 0) ground_rect(open_c[r0], c - 1, r0, open_r1[r0]);
                open_c[r0] = c;
                open_r1[r0] = r1;
            }
            cont[r0] = true;
        }
        for (int r = 0; r < ROWS; r++) {
            if (open_c[r] >= 0 && !cont[r]) {
                ground_rect(open_c[r], c - 1, r, open_r1[r]);
                open_c[r] = -1;
            }
        }
    }
}

static void block_style(lv_obj_t *o, char t)
{
    uint32_t c = t == '?' ? 0xF5A524 : t == 'B' ? 0xB4533A : 0x6E5A4A;
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_border_color(o, lv_color_hex(shade(c, 0.6f)), 0);
    lv_obj_t *q = lv_obj_get_child(o, 0);
    if (q) show(q, t == '?');
}

static lv_obj_t *make_block(int c, int r, char t)
{
    lv_obj_t *o = box(s_world, 38, 38, 0, 6);
    lv_obj_set_style_border_width(o, 3, 0);
    lv_obj_t *q = pip_label(o, &pip_font_28, 0xFFFFFF, "?");
    lv_obj_center(q);
    if (t == 'B') {
        lv_obj_delete(q);
        lv_obj_t *m = box(o, 32, 2, 0x7A2E1E, 0);
        lv_obj_set_pos(m, 0, 13);
        m = box(o, 2, 13, 0x7A2E1E, 0);
        lv_obj_set_pos(m, 14, 0);
        m = box(o, 2, 14, 0x7A2E1E, 0);
        lv_obj_set_pos(m, 6, 15);
        m = box(o, 2, 14, 0x7A2E1E, 0);
        lv_obj_set_pos(m, 22, 15);
    }
    block_style(o, t == 'H' ? 'U' : t);
    lv_obj_set_pos(o, c * T + 1, r * T + 1);
    if (t == 'H') show(o, false);
    return o;
}

static en_t *en_add(uint8_t type, float x, float y)
{
    if (L->n_en >= MAX_EN) return NULL;
    en_t *e = &L->en[L->n_en++];
    memset(e, 0, sizeof(*e));
    e->type = type;
    e->x = x;
    e->y = y;
    e->by = y;
    e->alive = type != EN_BALL;
    float sp = fminf(90.0f, 50.0f + 4.0f * s_level);
    switch (type) {
    case EN_WALK:
        e->w = 28, e->h = 24, e->ins = 2;
        e->vx = -sp;
        e->o = box(s_world, 32, 28, 0x8E5CF7, 14);
        lv_obj_set_style_radius(e->o, 14, 0);
        eyes(e->o, 5, 12, 5, 9, 11, 5, NULL, -1);
        {
            lv_obj_t *f = box(e->o, 10, 5, 0x3A1F6E, 2);
            lv_obj_set_pos(f, 4, 23);
            f = box(e->o, 10, 5, 0x3A1F6E, 2);
            lv_obj_set_pos(f, 18, 23);
        }
        break;
    case EN_SPIKY:
        e->w = 28, e->h = 28, e->ins = 4;
        e->vx = -sp * 0.75f;
        e->o = lv_image_create(s_world);
        lv_image_set_src(e->o, s_img_spiky);
        lv_obj_remove_flag(e->o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        eyes(e->o, 10, 9, 11, 7, 9, 4, NULL, -1);
        break;
    case EN_BEE:
        e->w = 26, e->h = 26, e->ins = 3;
        e->o = box(s_world, 32, 32, 0xFFD60A, LV_RADIUS_CIRCLE);
        lv_obj_add_flag(e->o, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        for (int i = 0; i < 2; i++) {
            lv_obj_t *wg = box(e->o, 16, 12, 0xFFFFFF, LV_RADIUS_CIRCLE);
            lv_obj_set_style_bg_opa(wg, LV_OPA_70, 0);
            lv_obj_set_pos(wg, 2 + i * 14, -8);
        }
        {
            lv_obj_t *st = box(e->o, 6, 26, 0x1C1C1E, 2);
            lv_obj_set_pos(st, 19, 3);
        }
        eyes(e->o, 3, 9, 9, 7, 10, 4, NULL, -1);
        break;
    case EN_BALL:
        e->w = 20, e->h = 20, e->ins = 2;
        e->o = box(s_world, 24, 24, 0xFF453A, LV_RADIUS_CIRCLE);
        lv_obj_set_style_border_width(e->o, 3, 0);
        lv_obj_set_style_border_color(e->o, lv_color_hex(0xFFD0A0), 0);
        show(e->o, false);
        break;
    }
    lv_obj_set_pos(e->o, (int)x - e->ins, (int)y - e->ins);
    return e;
}

static void build_boss(void)
{
    memset(&B, 0, sizeof(B));
    uint32_t c = th()->boss_col;
    B.o = box(s_world, BW, BH, c, 24);
    lv_obj_add_flag(B.o, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_border_width(B.o, 4, 0);
    lv_obj_set_style_border_color(B.o, lv_color_hex(shade(c, 0.55f)), 0);
    for (int i = 0; i < 2; i++) {               /* рожки */
        lv_obj_t *h = box(B.o, 12, 20, shade(c, 0.55f), 6);
        lv_obj_set_pos(h, i ? BW - 22 : 6, -16);
    }
    lv_obj_t *cr = box(B.o, 34, 12, 0xFFD60A, 3); /* корона */
    lv_obj_set_pos(cr, (BW - 34) / 2 - 4, -12);
    eyes(B.o, 14, 30, 12, 16, 20, 9, B.pupil, -1);
    lv_obj_t *m = box(B.o, 30, 7, 0x1C1C1E, 3);
    lv_obj_set_pos(m, (BW - 30) / 2 - 4, 40);
    show(B.o, false);
    for (int i = 0; i < N_BALLS; i++) en_add(EN_BALL, 0, 0);
}

static lv_obj_t *make_hero(void)
{
    make_sprites(s_who);
    lv_obj_t *h = lv_image_create(s_world);
    s_spr_cur = s_spr[s_who][0][0];
    lv_image_set_src(h, s_spr_cur);
    lv_obj_remove_flag(h, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_image_recolor(h, lv_color_hex(0xFF2020), 0);
    return h;
}

static void build_world(void)
{
    const theme_t *t = th();
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(t->sky_top), 0);
    lv_obj_set_style_bg_grad_color(s_scr, lv_color_hex(t->sky_bot), 0);
    lv_obj_set_style_bg_grad_dir(s_scr, LV_GRAD_DIR_VER, 0);
    for (int i = 0; i < 4; i++) lv_obj_set_style_bg_color(s_hill[i], lv_color_hex(i & 1 ? t->hills2 : t->hills), 0);

    if (s_world) lv_obj_delete(s_world);
    s_world = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_world);
    lv_obj_set_size(s_world, s_cols * T, LEVEL_H + GROUND_EXT);
    lv_obj_remove_flag(s_world, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_move_to_index(s_world, 7);       /* за HUD, перед холмами и облаками */

    L->n_en = 0;
    memset(L->cell, 0, sizeof(L->cell));
    build_ground();
    s_wall = NULL;
    for (int c = 0; c < s_cols; c++) {
        for (int r = 0; r < ROWS; r++) {
            char ch = L->map[r][c];
            float x = c * T, y = r * T;
            lv_obj_t *o = NULL;
            switch (ch) {
            case 'o':
                o = box(s_world, 22, 22, 0xFFC83D, LV_RADIUS_CIRCLE);
                lv_obj_set_style_border_width(o, 2, 0);
                lv_obj_set_style_border_color(o, lv_color_hex(0xFFF0A0), 0);
                {
                    lv_obj_t *sh = box(o, 4, 10, 0xFFF8D8, 2);
                    lv_obj_set_pos(sh, 5, 3);
                }
                lv_obj_set_pos(o, (int)x + 9, (int)y + 9);
                break;
            case 'B':
            case '?':
            case 'H':
                o = make_block(c, r, ch);
                break;
            case '^':
                o = lv_image_create(s_world);
                lv_image_set_src(o, s_img_spikes);
                lv_obj_set_pos(o, (int)x, (int)y + 20);
                break;
            case 'S':
                o = lv_obj_create(s_world);
                lv_obj_remove_style_all(o);
                lv_obj_set_size(o, 34, 24);
                lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
                {
                    lv_obj_t *coil = box(o, 14, 16, 0xC0C6D0, 3);
                    lv_obj_set_style_border_width(coil, 2, 0);
                    lv_obj_set_style_border_color(coil, lv_color_hex(0x6A7080), 0);
                    lv_obj_set_pos(coil, 10, 6);
                    lv_obj_t *plate = box(o, 34, 9, 0xFF453A, 4);
                    lv_obj_set_pos(plate, 0, 0);
                }
                lv_obj_set_pos(o, (int)x + 3, (int)y + 16);
                break;
            case 'C': {
                lv_obj_t *pole = box(s_world, 4, 2 * T, 0xD0D0D8, 2);
                lv_obj_set_pos(pole, (int)x + 18, (int)y - T);
                s_check_flag = box(s_world, 26, 18, 0x8E8E93, 3);
                lv_obj_set_pos(s_check_flag, (int)x + 22, (int)y - T);
                break;
            }
            case 'F': {
                lv_obj_t *pole = box(s_world, 6, 5 * T, 0xE5E5EA, 3);
                lv_obj_set_pos(pole, (int)x + 17, (int)y - 4 * T);
                lv_obj_t *ball = gu_dot(s_world, 16, 0xFFD60A);
                lv_obj_set_pos(ball, (int)x + 12, (int)y - 4 * T - 12);
                lv_obj_t *fl = box(s_world, 48, 32, 0xFFFFFF, 2);
                for (int k = 0; k < 6; k++) {
                    lv_obj_t *sq = box(fl, 16, 16, 0x1C1C1E, 0);
                    lv_obj_set_pos(sq, (k % 3) * 16, (k / 3) * 16);
                    if ((k + k / 3) % 2) lv_obj_delete(sq);
                }
                lv_obj_set_pos(fl, (int)x + 23, (int)y - 4 * T + 4);
                break;
            }
            case 'g':
                en_add(EN_WALK, x + 6, y + T - 24);
                L->map[r][c] = '.';
                break;
            case 'k':
                en_add(EN_SPIKY, x + 6, y + T - 28);
                L->map[r][c] = '.';
                break;
            case 'b':
                en_add(EN_BEE, x + 7, y + 7);
                L->map[r][c] = '.';
                break;
            }
            if (o) lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
            if (ch == 'o' || ch == 'B' || ch == '?' || ch == 'H' || ch == 'S') L->cell[r][c] = o;
        }
    }
    if (s_boss_level) {
        int a = fl(s_arena_l) - 2;
        s_wall = box(s_world, 2 * T, 10 * T, th()->dirt, 0);
        lv_obj_set_style_bg_grad_color(s_wall, lv_color_hex(shade(th()->dirt, 0.6f)), 0);
        lv_obj_set_style_bg_grad_dir(s_wall, LV_GRAD_DIR_HOR, 0);
        lv_obj_set_style_border_width(s_wall, 4, 0);
        lv_obj_set_style_border_color(s_wall, lv_color_hex(th()->top), 0);
        lv_obj_set_pos(s_wall, a * T, 0);
        show(s_wall, false);
        build_boss();
    } else {
        memset(&B, 0, sizeof(B));
    }

    s_hero = make_hero();
    for (int i = 0; i < PARTS; i++) {
        s_part[i].o = box(s_world, 7, 7, 0xFFFFFF, LV_RADIUS_CIRCLE);
        s_part[i].life = 0;
        show(s_part[i].o, false);
    }
    for (int i = 0; i < FLOATS; i++) {
        s_flt[i].o = pip_label(s_world, &pip_font_20, 0xFFFFFF, "");
        s_flt[i].life = 0;
        show(s_flt[i].o, false);
    }
    memset(s_bump, 0, sizeof(s_bump));
    s_spring_anim = NULL;
}

/* ---------- HUD и эффекты ---------- */

static void hud(void)
{
    char buf[48] = "";
    for (int i = 0; i < s_hearts && i < HEARTS_MAX; i++) strcat(buf, PIP_SYMBOL_HEART " ");
    lv_label_set_text(s_hearts_lbl, buf);
    lv_label_set_text_fmt(s_score_lbl, "%d", s_score);
    lv_label_set_text_fmt(s_coins_lbl, "%d", s_coins);
    if (B.on && !B.dead) {
        show(s_hpbar, true);
        show(s_bossname, true);
        lv_obj_set_width(s_hpfill, 156 * B.hp / (B.hp_max ? B.hp_max : 1));
    } else {
        show(s_hpbar, false);
        show(s_bossname, false);
    }
}

static void puff(float x, float y, int n, uint32_t color, float speed, bool grav)
{
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < PARTS; i++) {
            part_t *p = &s_part[i];
            if (p->life > 0) continue;
            float a = frnd(0, 2 * (float)M_PI), v = frnd(0.4f, 1.0f) * speed;
            p->x = x;
            p->y = y;
            p->vx = cosf(a) * v;
            p->vy = sinf(a) * v - (grav ? speed : speed * 0.3f);
            p->life = frnd(0.3f, 0.55f);
            p->grav = grav;
            lv_obj_set_style_bg_color(p->o, lv_color_hex(color), 0);
            show(p->o, true);
            break;
        }
    }
}

static void float_text(float x, float y, const char *text, uint32_t color)
{
    flt_t *best = &s_flt[0];
    for (int i = 0; i < FLOATS; i++)
        if (s_flt[i].life < best->life) best = &s_flt[i];
    best->x = x;
    best->y = y;
    best->life = 0.9f;
    lv_label_set_text(best->o, text);
    lv_obj_set_style_text_color(best->o, lv_color_hex(color), 0);
    show(best->o, true);
}

static void add_score(int v, float x, float y)
{
    s_score += v;
    char b[16];
    snprintf(b, sizeof(b), "+%d", v);
    if (x > 0) float_text(x, y, b, 0xFFFFFF);
    hud();
}

static void add_coin(float x, float y)
{
    s_coins++;
    s_score += 10;
    if (s_coins % 100 == 0 && s_hearts < HEARTS_MAX) {
        s_hearts++;
        float_text(x, y - 20, PIP_SYMBOL_HEART " +1", 0xFF375F);
        pip_sound_tone(1046, 60);
        pip_sound_tone(1568, 120);
    }
    pip_sound_tone(1318, 30);
    pip_sound_tone(1760, 50);
    hud();
}

static void fx_step(float dt)
{
    for (int i = 0; i < PARTS; i++) {
        part_t *p = &s_part[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        if (p->life <= 0) {
            show(p->o, false);
            continue;
        }
        if (p->grav) p->vy += GRAV * 0.6f * dt;
        else {
            p->vx *= 0.92f;
            p->vy *= 0.92f;
        }
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        lv_obj_set_pos(p->o, (int)p->x - 3, (int)p->y - 3);
    }
    for (int i = 0; i < FLOATS; i++) {
        flt_t *f = &s_flt[i];
        if (f->life <= 0) continue;
        f->life -= dt;
        if (f->life <= 0) {
            show(f->o, false);
            continue;
        }
        f->y -= 50 * dt;
        lv_obj_set_pos(f->o, (int)f->x - 20, (int)f->y - 12);
        lv_obj_set_style_opa(f->o, f->life > 0.3f ? LV_OPA_COVER : (lv_opa_t)(f->life / 0.3f * 255), 0);
    }
    for (int i = 0; i < BUMPS; i++) {
        bump_t *b = &s_bump[i];
        if (!b->o) continue;
        b->t += dt;
        float k = b->t / 0.16f;
        if (k >= 1) {
            lv_obj_set_y(b->o, b->by);
            b->o = NULL;
            continue;
        }
        lv_obj_set_y(b->o, b->by - (int)(sinf(k * (float)M_PI) * 10));
    }
    if (s_spring_anim) {
        s_spring_t -= dt;
        lv_obj_t *plate = lv_obj_get_child(s_spring_anim, 1);
        lv_obj_set_y(plate, s_spring_t > 0.1f ? 10 : 0);
        if (s_spring_t <= 0) s_spring_anim = NULL;
    }
}

/* ---------- герой ---------- */

static void hero_draw(void)
{
    bool air = !s_ground || s_state == ST_DEAD;
    const lv_image_dsc_t *src = s_spr[s_who][air ? 1 : 0][s_left ? 1 : 0];
    if (src && src != s_spr_cur) {
        lv_image_set_src(s_hero, src);
        s_spr_cur = src;
    }
    /* на бегу чуть подпрыгивает — шаги */
    int bob = (!air && (s_state == ST_PLAY || s_state == ST_CLEAR) && sinf(s_anim * 22.0f) > 0) ? -2 : 0;
    /* нижняя строка рисунка пустая: ступни — на 2 пикселя выше края картинки */
    lv_obj_set_pos(s_hero, (int)lroundf(hx) + HW / 2 - SPR_W / 2, (int)lroundf(hy) + HH - SPR_H + SPR_SCALE + SPR_OL + bob);
    bool hurt_tint = s_state == ST_DEAD || (s_inv > INV_TIME - 0.25f && s_state == ST_PLAY);
    lv_obj_set_style_image_recolor_opa(s_hero, hurt_tint ? LV_OPA_50 : LV_OPA_TRANSP, 0);
    bool blink = s_inv > 0 && s_state == ST_PLAY && ((int)(s_inv * 12) & 1);
    lv_obj_set_style_opa(s_hero, blink ? LV_OPA_30 : LV_OPA_COVER, 0);
}

static void hero_reset(int col)
{
    hx = col * T + 7;
    hy = 10 * T - HH;
    hvy = 0;
    s_ground = true;
    s_can_double = true;
    s_left = false;
    s_jbuf = 0;
    s_coyote = 0;
    s_combo = 0;
    s_no_cut = false;
    s_fell = false;
}

static bool hero_move_x(float dx)
{
    hx += dx;
    int r0 = fl(hy), r1 = fl(hy + HH - 0.01f);
    if (dx > 0) {
        int c = fl(hx + HW - 0.01f);
        for (int r = r0; r <= r1; r++)
            if (solid(tile(c, r))) {
                hx = c * T - HW;
                return true;
            }
    } else if (dx < 0) {
        int c = fl(hx);
        for (int r = r0; r <= r1; r++)
            if (solid(tile(c, r))) {
                hx = (c + 1) * T;
                return true;
            }
    }
    return false;
}

static void bump_block(int c, int r);

static void hero_move_y(float dy)
{
    hy += dy;
    s_ground = false;
    int c0 = fl(hx), c1 = fl(hx + HW - 0.01f);
    if (dy > 0) {
        int r = fl(hy + HH - 0.01f);
        for (int c = c0; c <= c1; c++)
            if (solid(tile(c, r))) {
                hy = r * T - HH;
                hvy = 0;
                s_ground = true;
                return;
            }
    } else if (dy < 0) {
        int r = fl(hy);
        int hit = -1;
        float best = 1e9f, cx = hx + HW / 2.0f;
        for (int c = c0; c <= c1; c++) {
            char t = tile(c, r);
            if (solid(t) || t == 'H') {
                float d = fabsf((c + 0.5f) * T - cx);
                if (d < best) {
                    best = d;
                    hit = c;
                }
            }
        }
        if (hit >= 0) {
            hy = (r + 1) * T;
            hvy = 60;
            bump_block(hit, r);
        }
    }
}

static bool overlap(float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh)
{
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

static void enemy_kill(en_t *e, bool flip)
{
    e->dying = true;
    e->t = 0.4f;
    if (e->type == EN_WALK && !flip) {
        lv_obj_set_height(e->o, 12);
        e->y += 16;
        e->vy = 0;
        e->vx = 0;
    } else {
        e->vy = -350;
        e->vx = 0;
        lv_obj_set_style_opa(e->o, LV_OPA_70, 0);
    }
    puff(e->x + e->w / 2, e->y + e->h / 2, 5, 0xFFFFFF, 160, false);
}

static void bump_block(int c, int r)
{
    char t = L->map[r][c];
    lv_obj_t *o = L->cell[r][c];
    float x = (c + 0.5f) * T, y = r * T;
    if (t == '?') {
        L->map[r][c] = 'U';
        block_style(o, 'U');
        puff(x, y, 3, 0xFFC83D, 200, true);
        add_coin(x, y);
        float_text(x, y - 10, "+10", 0xFFC83D);
    } else if (t == 'H') {
        L->map[r][c] = 'U';
        show(o, true);
        if (s_hearts < HEARTS_MAX) {
            s_hearts++;
            float_text(x, y - 10, PIP_SYMBOL_HEART " +1", 0xFF375F);
        } else {
            for (int i = 0; i < 5; i++) add_coin(x, y);
            float_text(x, y - 10, "+5", 0xFFC83D);
        }
        puff(x, y, 6, 0xFFFFFF, 220, true);
        pip_sound_tone(784, 60);
        pip_sound_tone(1046, 60);
        pip_sound_tone(1318, 120);
        hud();
    } else {
        pip_sound_tone(160, 40);
    }
    if (o) {
        for (int i = 0; i < BUMPS; i++) {
            if (s_bump[i].o == o) break;
            if (!s_bump[i].o) {
                s_bump[i].o = o;
                s_bump[i].by = r * T + 1;
                s_bump[i].t = 0;
                break;
            }
        }
    }
    /* враг, стоявший на блоке, слетает */
    for (int i = 0; i < L->n_en; i++) {
        en_t *e = &L->en[i];
        if (!e->alive || e->dying || e->type == EN_BEE) continue;
        if (fabsf(e->y + e->h - r * T) < 6 && e->x + e->w > c * T && e->x < (c + 1) * T) {
            enemy_kill(e, true);
            add_score(100, e->x, e->y);
        }
    }
}

static void game_over(void);
static void level_clear(void);

static void die(bool fell)
{
    s_state = ST_DEAD;
    s_dead_t = 0;
    s_fell = fell;
    hvy = fell ? 0 : -560;
    pip_sound_tone(440, 80);
    pip_sound_tone(330, 80);
    pip_sound_tone(220, 220);
    hud();
}

static void hurt(void)
{
    if (s_inv > 0 || s_state != ST_PLAY) return;
    s_hearts--;
    if (s_hearts <= 0) {
        s_hearts = 0;
        die(false);
        return;
    }
    s_inv = INV_TIME;
    hvy = -420;
    s_ground = false;
    pip_sound_tone(300, 60);
    pip_sound_tone(200, 120);
    hud();
}

static void stomp_bounce(void)
{
    hvy = s_holding ? -(STOMP_V + 190) : -STOMP_V;
    s_can_double = true;
    s_no_cut = true;
    s_ground = false;
}

static void jump(bool dbl)
{
    hvy = dbl ? -DJUMP_V : -JUMP_V;
    s_ground = false;
    s_coyote = 0;
    s_jbuf = 0;
    s_no_cut = false;
    if (dbl) {
        s_can_double = false;
        puff(hx + HW / 2, hy + HH, 5, 0xBFFFF8, 140, false);
        pip_sound_tone(880, 30);
        pip_sound_tone(1175, 40);
    } else {
        pip_sound_tone(620, 30);
        pip_sound_tone(830, 40);
    }
}

static void boss_start(void)
{
    B.on = true;
    B.hp_max = B.hp = 3 + (s_world_i < 3 ? s_world_i : 3);
    B.x = s_arena_r - BW - 30;
    B.y = -BH - 40;
    B.vx = B.vy = 0;
    B.phase = BP_DROP;
    B.t = 0;
    B.inv = 0;
    show(B.o, true);
    lv_label_set_text(s_bossname, th()->boss);
    pip_sound_tone(196, 120);
    pip_sound_tone(147, 120);
    pip_sound_tone(98, 260);
    hud();
}

static void spawn_ball(float x, float y, float vx)
{
    for (int i = 0; i < L->n_en; i++) {
        en_t *e = &L->en[i];
        if (e->type != EN_BALL || e->alive) continue;
        e->alive = true;
        e->dying = false;
        e->x = x;
        e->y = y;
        e->vx = vx;
        e->vy = -320;
        e->t = 4.5f;
        lv_obj_set_style_opa(e->o, LV_OPA_COVER, 0);
        show(e->o, true);
        return;
    }
}

static void boss_step(float dt, float prev_bottom)
{
    if (!B.on) return;
    if (B.dead) {
        B.vy += GRAV * dt;
        B.y += B.vy * dt;
        B.t += dt;
        if ((int)(B.t * 20) % 3 == 0) puff(B.x + frnd(0, BW), B.y + frnd(0, BH), 1, 0xFFD60A, 200, false);
        lv_obj_set_pos(B.o, (int)B.x, (int)B.y);
        if (B.t > 1.6f && s_state == ST_PLAY) level_clear();
        return;
    }
    B.t += dt;
    B.inv -= dt;
    int w = s_world_i < 4 ? s_world_i : 4;
    float floor_y = 10 * T - BH;
    float hcx = hx + HW / 2, bcx = B.x + BW / 2;
    switch (B.phase) {
    case BP_WALK:
        B.vx = (hcx < bcx ? -1 : 1) * (60.0f + 25.0f * w);
        if (B.t > B.walk_time) {
            B.phase = BP_CROUCH;
            B.t = 0;
        }
        break;
    case BP_STUN:                           /* после прыжка босс отдыхает — самое время прыгнуть ему на голову */
        B.vx = 0;
        if (B.t > 1.0f - 0.1f * w) {
            B.phase = BP_WALK;
            B.t = 0;
        }
        break;
    case BP_CROUCH:
        B.vx = 0;
        if (B.t > 0.45f) {
            B.phase = BP_LEAP;
            B.t = 0;
            B.vy = -(760.0f + 40.0f * (w < 3 ? w : 3));
            B.vx = fmaxf(-280, fminf(280, (hcx - bcx) * 1.1f));
        }
        break;
    default:
        break;
    }
    B.vy = fminf(MAX_FALL, B.vy + GRAV * dt);
    B.x += B.vx * dt;
    B.y += B.vy * dt;
    if (B.x < s_arena_l) {
        B.x = s_arena_l;
        B.vx = 0;
    }
    if (B.x > s_arena_r - BW) {
        B.x = s_arena_r - BW;
        B.vx = 0;
    }
    if (B.y >= floor_y) {
        if (B.vy > 300 && (B.phase == BP_LEAP || B.phase == BP_DROP)) {
            s_shake = 0.3f;
            pip_sound_tone(90, 120);
            puff(B.x + 10, floor_y + BH, 4, 0xFFFFFF, 160, false);
            puff(B.x + BW - 10, floor_y + BH, 4, 0xFFFFFF, 160, false);
            int balls = s_world_i < 1 ? 0 : s_world_i < 3 ? 1 : 2;
            for (int i = 0; i < balls; i++) {
                spawn_ball(B.x + 4, floor_y + BH - 26, -(170.0f + 20 * w) * (i ? 0.6f : 1.0f));
                spawn_ball(B.x + BW - 28, floor_y + BH - 26, (170.0f + 20 * w) * (i ? 0.6f : 1.0f));
            }
            B.phase = BP_STUN;
            B.t = 0;
            B.vx = 0;
            B.walk_time = 1.0f + frnd(0, 1.2f) - 0.1f * w;
        }
        B.y = floor_y;
        B.vy = 0;
    }

    /* вид: присел перед прыжком, мигает после удара, смотрит на героя */
    bool crouch = B.phase == BP_CROUCH;
    lv_obj_set_height(B.o, crouch ? BH - 12 : BH);
    lv_obj_set_pos(B.o, (int)B.x, (int)B.y + (crouch ? 12 : 0));
    lv_obj_set_style_opa(B.o, B.inv > 0 && ((int)(B.inv * 14) & 1) ? LV_OPA_40 : LV_OPA_COVER, 0);
    for (int i = 0; i < 2; i++) {
        if (B.phase == BP_STUN)                 /* оглушён: зрачки бегают по кругу */
            lv_obj_set_pos(B.pupil[i], 3 + (int)(cosf(B.t * 14) * 3.5f), 5 + (int)(sinf(B.t * 14) * 5));
        else
            lv_obj_set_pos(B.pupil[i], hcx < bcx ? 0 : 7, 5);
    }

    if (s_state != ST_PLAY) return;
    if (overlap(hx, hy, HW, HH, B.x + 6, B.y + 4, BW - 12, BH - 4)) {
        if (hvy > 0 && prev_bottom <= B.y + 24) {
            stomp_bounce();
            hvy = -640;
            if (B.inv <= 0) {
                B.hp--;
                B.inv = 1.0f;
                pip_sound_tone(523, 50);
                pip_sound_tone(392, 50);
                pip_sound_tone(262, 100);
                puff(hx + HW / 2, hy + HH, 6, 0xFFFFFF, 220, false);
                if (B.hp <= 0) {
                    B.dead = true;
                    B.vy = -520;
                    B.t = 0;
                    add_score(2000, B.x + BW / 2, B.y);
                    pip_sound_tone(784, 100);
                    pip_sound_tone(988, 100);
                    pip_sound_tone(1175, 100);
                    pip_sound_tone(1568, 300);
                    for (int i = 0; i < L->n_en; i++)
                        if (L->en[i].type == EN_BALL && L->en[i].alive) enemy_kill(&L->en[i], true);
                } else {
                    add_score(500, B.x + BW / 2, B.y);
                }
                hud();
            }
        } else if (B.inv < 0.7f) {
            hurt();
        }
    }
}

/* ---------- враги ---------- */

static void enemies_step(float dt, float prev_bottom)
{
    for (int i = 0; i < L->n_en; i++) {
        en_t *e = &L->en[i];
        if (!e->alive) continue;
        if (e->type != EN_BALL && (e->x < s_camx - 160 || e->x > s_camx + PIP_SCREEN_SIZE + 160)) continue;
        if (e->dying) {
            e->t -= dt;
            if (e->vy != 0 || e->type != EN_WALK) {
                e->vy += GRAV * dt;
                e->y += e->vy * dt;
            }
            lv_obj_set_pos(e->o, (int)e->x - e->ins, (int)e->y - e->ins);
            if (e->t <= 0) {
                e->alive = false;
                show(e->o, false);
            }
            continue;
        }
        switch (e->type) {
        case EN_WALK:
        case EN_SPIKY:
        case EN_BALL: {
            e->vy = fminf(MAX_FALL, e->vy + GRAV * dt);
            e->x += e->vx * dt;
            int lead = e->vx < 0 ? fl(e->x) : fl(e->x + e->w);
            int mid = fl(e->y + e->h / 2.0f);
            if (solid(tile(lead, mid)) || e->x < 0) {
                e->x -= e->vx * dt;
                e->vx = -e->vx;
            }
            e->y += e->vy * dt;
            int r = fl(e->y + e->h);
            bool on = false;
            for (int c = fl(e->x + 2); c <= fl(e->x + e->w - 2); c++)
                if (solid(tile(c, r))) on = true;
            if (on && e->vy > 0) {
                e->y = r * T - e->h;
                if (e->type == EN_BALL && e->vy > 250) e->vy = -e->vy * 0.55f;
                else e->vy = 0;
            }
            /* Ёжик не падает с края — разворачивается */
            if (e->type == EN_SPIKY && on && !solid(tile(e->vx < 0 ? fl(e->x - 2) : fl(e->x + e->w + 2), r)))
                e->vx = -e->vx;
            if (e->y > LEVEL_H + 100) {
                e->alive = false;
                show(e->o, false);
                continue;
            }
            if (e->type == EN_BALL) {
                e->t -= dt;
                if (e->t <= 0) {
                    e->alive = false;
                    show(e->o, false);
                    continue;
                }
            }
            break;
        }
        case EN_BEE:
            e->t += dt;
            e->y = e->by + sinf(e->t * 2.6f) * 30;
            break;
        }
        lv_obj_set_pos(e->o, (int)e->x - e->ins, (int)e->y - e->ins);

        if (s_state != ST_PLAY || !overlap(hx, hy, HW, HH, e->x, e->y, e->w, e->h)) continue;
        bool stompable = e->type != EN_SPIKY;
        if (stompable && hvy > 0 && prev_bottom <= e->y + 12) {
            enemy_kill(e, e->type != EN_WALK);
            stomp_bounce();
            s_combo++;
            int pts = 100 << (s_combo - 1 < 3 ? s_combo - 1 : 3);
            add_score(pts, e->x + e->w / 2, e->y);
            pip_sound_tone(392 + 120 * (s_combo < 6 ? s_combo : 6), 40);
            pip_sound_tone(784, 50);
        } else {
            hurt();
        }
    }
}

/* ---------- игра ---------- */

static void hud_banner(const char *text)
{
    gu_banner_show(s_banner, text);
    lv_obj_align(s_banner, LV_ALIGN_CENTER, 0, -40);
}

static void load_level(int n)
{
    s_level = n;
    s_world_i = (n - 1) / 3;
    if (s_world_i > s_best_world) {
        s_best_world = s_world_i;
        pip_store_set("run_world", s_best_world);
    }
    gen_level(n);
    build_world();
    s_wall_closed = false;
    s_check_done = false;
    s_inv = 0;
    s_shake = 0;
    hero_reset(2);
    s_camx = 0;
    s_camy = hy + HH / 2 - 260;
    s_score_start = s_score;
    s_coins_start = s_coins;
    hud();
}

static void start_intro(void)
{
    s_state = ST_INTRO;
    s_state_at = lv_tick_get();
    char buf[128];
    snprintf(buf, sizeof(buf), "Мир %d-%d\n%s%s", s_world_i + 1, (s_level - 1) % 3 + 1, th()->name,
             s_boss_level ? "\nВ конце — босс!" : "");
    hud_banner(buf);
}

static void new_game(int world)
{
    s_score = 0;
    s_coins = 0;
    s_hearts = HEARTS_START;
    load_level(world * 3 + 1);
    start_intro();
}

static void level_clear(void)
{
    s_state = ST_CLEAR;
    s_state_at = lv_tick_get();
    int bonus = 500 + 100 * s_level;
    s_score += bonus;
    hud();
    pip_pet_do(PIP_PET_GAME, NULL);
    pip_sound_tone(523, 90);
    pip_sound_tone(659, 90);
    pip_sound_tone(784, 90);
    pip_sound_tone(1046, 260);
    char buf[96];
    snprintf(buf, sizeof(buf), "%s\nБонус +%d", s_boss_level ? "Босс побеждён!" : "Уровень пройден!", bonus);
    hud_banner(buf);
}

static void game_over(void)
{
    s_state = ST_OVER;
    s_state_at = lv_tick_get();
    pip_pet_do(PIP_PET_GAME, NULL);
    char buf[160];
    if (s_score > s_best) {
        s_best = s_score;
        pip_store_set("run_best", s_best);
        pip_sound_tone(660, 80);
        pip_sound_tone(880, 80);
        pip_sound_tone(1320, 160);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%d\nКоснись — ещё раз\nуровень %d-%d", s_score,
                 s_world_i + 1, (s_level - 1) % 3 + 1);
    } else {
        snprintf(buf, sizeof(buf), "Конец игры\nСчёт %d, рекорд %d\nКоснись — ещё раз\nуровень %d-%d", s_score,
                 s_best, s_world_i + 1, (s_level - 1) % 3 + 1);
    }
    hud_banner(buf);
}

static void retry_level(void)
{
    /* заново тот же уровень: сердца полные, очки и монетки — как были в его начале */
    s_score = s_score_start;
    s_coins = s_coins_start;
    s_hearts = HEARTS_START;
    load_level(s_level);
    start_intro();
}

static void pause_game(void)
{
    s_state = ST_PAUSE;
    s_holding = false;
    hud_banner("Пауза\nКоснись — дальше\nСвайп вправо — выход");
}

static void hero_step(float dt)
{
    bool arena = s_boss_level && s_wall_closed;
    if (!arena) s_left = false;
    float speed = fminf(255.0f, 185.0f + 6.0f * s_level);
    if (arena) speed *= 0.8f;

    s_jbuf -= dt;
    s_inv -= dt;
    if (s_state == ST_PLAY && s_jbuf > 0) {
        if (s_ground || s_coyote > 0) jump(false);
        else if (s_can_double) jump(true);
    }
    hvy = fminf(MAX_FALL, hvy + GRAV * dt);
    float prev_bottom = hy + HH;
    if (hero_move_x((s_left ? -speed : speed) * dt) && arena) s_left = !s_left;
    hero_move_y(hvy * dt);
    if (s_ground) {
        s_coyote = COYOTE;
        s_can_double = true;
        s_combo = 0;
        s_no_cut = false;
    } else {
        s_coyote -= dt;
    }
    s_anim += dt;

    /* что под героем: монетки, шипы, пружины */
    int c0 = fl(hx), c1 = fl(hx + HW - 0.01f), r0 = fl(hy), r1 = fl(hy + HH - 0.01f);
    for (int r = r0; r <= r1; r++) {
        for (int c = c0; c <= c1; c++) {
            char t = tile(c, r);
            if (t == 'o') {
                L->map[r][c] = '.';
                if (L->cell[r][c]) show(L->cell[r][c], false);
                add_coin((c + 0.5f) * T, (r + 0.5f) * T);
                puff((c + 0.5f) * T, (r + 0.5f) * T, 3, 0xFFE89A, 120, false);
            } else if (t == '^' && s_state == ST_PLAY && hy + HH > r * T + 22) {
                hurt();
                if (s_state == ST_PLAY) hvy = -480;
            } else if (t == 'S' && hvy >= 0 && prev_bottom <= r * T + 26 && hy + HH >= r * T + 16) {
                hy = r * T + 16 - HH;
                hvy = -SPRING_V;
                s_no_cut = true;
                s_can_double = true;
                s_ground = false;
                s_spring_anim = L->cell[r][c];
                s_spring_t = 0.25f;
                pip_sound_tone(400, 40);
                pip_sound_tone(800, 40);
                pip_sound_tone(1200, 80);
            }
        }
    }

    if (s_state == ST_PLAY) {
        if (!s_check_done && s_check_col > 0 && hx > s_check_col * T) {
            s_check_done = true;
            lv_obj_set_style_bg_color(s_check_flag, lv_color_hex(0x30D158), 0);
            float_text(s_check_col * T + 20, 8 * T - 20, "Сохранено", 0x30D158);
            pip_sound_tone(880, 60);
            pip_sound_tone(1320, 100);
        }
        if (s_finish_col > 0 && hx + HW > s_finish_col * T + 14) level_clear();
        if (s_boss_level && !s_wall_closed && hx > s_arena_l + 50) {
            s_wall_closed = true;
            show(s_wall, true);
            s_shake = 0.25f;
            boss_start();
        }
        enemies_step(dt, prev_bottom);
        boss_step(dt, prev_bottom);
    }
    if (hy > LEVEL_H + 40 && s_state == ST_PLAY) {
        s_hearts--;
        die(true);
    }
}

static void camera_step(float dt)
{
    float tx = (s_boss_level && s_wall_closed) ? (s_arena_l + s_arena_r) / 2 - GU_C : hx + HW / 2 - HERO_SX;
    tx = fmaxf(0, fminf(tx, (float)(s_cols * T - PIP_SCREEN_SIZE)));
    s_camx += (tx - s_camx) * fminf(1.0f, dt * 8.0f);
    float ty = fmaxf(-200.0f, fminf(130.0f, hy + HH / 2 - 260));
    s_camy += (ty - s_camy) * fminf(1.0f, dt * 5.0f);
}

static float wrapf(float v, float span)
{
    v = fmodf(v, span);
    return v < 0 ? v + span : v;
}

static void render(void)
{
    float sx = 0, sy = 0;
    if (s_shake > 0) {
        sx = sinf(s_shake * 90.0f) * 5;
        sy = cosf(s_shake * 70.0f) * 4;
    }
    lv_obj_set_pos(s_world, -(int)lroundf(s_camx + sx), -(int)lroundf(s_camy + sy));
    hero_draw();
    for (int i = 0; i < 4; i++)
        lv_obj_set_pos(s_hill[i], (int)wrapf(i * 300 - s_camx * 0.25f, 1200) - 380,
                       (i & 1 ? 250 : 290) - (int)(s_camy * 0.3f));
    for (int i = 0; i < 3; i++)
        lv_obj_set_pos(s_cloud[i], (int)wrapf(i * 270 + 60 - s_camx * 0.5f, 810) - 170,
                       70 + i * 45 - (int)(s_camy * 0.15f));
}

static void step(float dt)
{
    if (s_shake > 0) s_shake -= dt;
    switch (s_state) {
    case ST_TITLE:
        break;
    case ST_INTRO:
        if (lv_tick_elaps(s_state_at) > 1500) {
            gu_banner_hide(s_banner);
            s_state = ST_PLAY;
        }
        break;
    case ST_PLAY:
    case ST_CLEAR:
        hero_step(dt);
        if (s_state == ST_CLEAR && B.on) boss_step(dt, hy + HH);
        if (s_state == ST_CLEAR && lv_tick_elaps(s_state_at) > 2200) {
            gu_banner_hide(s_banner);
            load_level(s_level + 1);
            start_intro();
        }
        break;
    case ST_DEAD:
        s_dead_t += dt;
        if (!s_fell) {
            hvy = fminf(MAX_FALL, hvy + GRAV * 0.7f * dt);
            hy += hvy * dt;
        }
        if (s_dead_t > 1.3f) {
            if (s_hearts > 0) {
                hero_reset(s_check_done ? s_check_col : 2);
                s_inv = 1.5f;
                s_camx = fmaxf(0, hx - HERO_SX);
                s_state = ST_PLAY;
                hud();
            } else {
                game_over();
            }
        }
        break;
    default:
        break;
    }
    fx_step(dt);
    if (s_state == ST_PLAY || s_state == ST_CLEAR || s_state == ST_DEAD) camera_step(dt);
}

static void tick(lv_timer_t *t)
{
    (void)t;
    float dt = lv_tick_elaps(s_last_ms) / 1000.0f;
    s_last_ms = lv_tick_get();
    if (dt > 0.05f) dt = 0.05f;
    if (s_state == ST_PAUSE || s_state == ST_OVER) dt = fminf(dt, 0.05f);
    int n = dt > 0.022f ? 2 : 1;
    for (int i = 0; i < n; i++) step(dt / n);
    render();
}

static void show_select(void)
{
    s_state = ST_TITLE;
    gu_banner_hide(s_banner);
    if (s_best_world > 0)
        lv_label_set_text_fmt(s_sel_hint, "Коснись героя — мир %d\nДолгое касание — с начала", s_best_world + 1);
    else
        lv_label_set_text(s_sel_hint, "Коснись героя — старт");
    lv_label_set_text_fmt(s_sel_best, "Рекорд: %d", s_best);
    show(s_sel, true);
    lv_obj_move_foreground(s_sel);
}

/* касание экрана выбора: левая половина — сестра, правая — брат */
static void pick_hero(bool from_start)
{
    float dx, dy;
    if (!gu_touch_point(&dx, &dy)) return;
    s_who = dx < 0 ? HERO_SIS : HERO_BRO;
    pip_store_set("run_hero", s_who);
    show(s_sel, false);
    pip_sound_tone(990, 50);
    new_game(from_start ? 0 : s_best_world);
}

static void touch_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state == ST_PLAY) {
            s_jbuf = JUMP_BUF;
            s_holding = true;
        } else if (s_state == ST_PAUSE) {
            gu_banner_hide(s_banner);
            s_state = ST_PLAY;
        }
        break;
    case LV_EVENT_RELEASED:
        s_holding = false;
        if (s_state == ST_PLAY && !s_no_cut && hvy < -JUMP_CUT) hvy = -JUMP_CUT;
        break;
    case LV_EVENT_SHORT_CLICKED:
        if (s_state == ST_TITLE) {
            pick_hero(false);
        } else if (s_state == ST_OVER && lv_tick_elaps(s_state_at) > 800) {
            gu_banner_hide(s_banner);
            retry_level();
        }
        break;
    case LV_EVENT_LONG_PRESSED:
        if (s_state == ST_TITLE) pick_hero(true);
        break;
    case LV_EVENT_GESTURE:
        if (!in || lv_indev_get_gesture_dir(in) != LV_DIR_RIGHT) break;
        if (s_state == ST_PLAY || s_state == ST_INTRO) {
            pause_game();
        } else if (s_state == ST_OVER || s_state == ST_PAUSE) {
            lv_indev_wait_release(in);
            show_select();
        } else if (s_state == ST_TITLE) {
            lv_indev_wait_release(in);
            pip_app_close();
        }
        break;
    default:
        break;
    }
}

static void build_select(lv_obj_t *scr)
{
    s_sel = lv_obj_create(scr);
    lv_obj_remove_style_all(s_sel);
    lv_obj_set_size(s_sel, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_set_style_bg_color(s_sel, lv_color_hex(0x0B1630), 0);
    lv_obj_set_style_bg_opa(s_sel, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_sel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = pip_label(s_sel, &pip_font_28, 0x7CF29A, "Бегун");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_t *q = pip_label(s_sel, &pip_font_20, 0xC8D4F0, "Кем играешь?");
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 70);
    for (int i = 0; i < 2; i++) {
        int cx = i == HERO_SIS ? -90 : 90;
        lv_obj_t *pad = gu_dot(s_sel, 150, i == HERO_SIS ? 0x3A2E52 : 0x1E3354);
        lv_obj_align(pad, LV_ALIGN_CENTER, cx, -14);
        lv_obj_t *im = lv_image_create(s_sel);
        lv_image_set_src(im, s_spr_big[i]);
        lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(im, LV_ALIGN_CENTER, cx, -20);
        lv_obj_t *n = pip_label(s_sel, &pip_font_28, 0xFFFFFF, HERO_NAME[i]);
        lv_obj_align(n, LV_ALIGN_CENTER, cx, 84);
    }
    s_sel_best = pip_label(s_sel, &pip_font_20, 0xFFE89A, "");
    lv_obj_align(s_sel_best, LV_ALIGN_BOTTOM_MID, 0, -92);
    s_sel_hint = pip_label(s_sel, &pip_font_20, 0x8A96B8, "");
    lv_obj_set_style_text_align(s_sel_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_sel_hint, LV_ALIGN_BOTTOM_MID, 0, -36);
}

static void runner_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    s_scr = scr;
    s_world = NULL;
    L = lv_malloc_zeroed(sizeof(level_t));
    make_images();
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    /* дальний план: холмы и облака (индексы 0–6), мир встаёт после них */
    for (int i = 0; i < 4; i++) s_hill[i] = gu_dot(scr, i & 1 ? 300 : 380, 0x173F33);
    for (int i = 0; i < 3; i++) {
        s_cloud[i] = box(scr, 96 - i * 12, 30, 0xFFFFFF, 15);
        lv_obj_set_style_bg_opa(s_cloud[i], LV_OPA_20, 0);
    }

    s_score_lbl = pip_label(scr, &pip_font_28, 0xFFFFFF, "0");
    lv_obj_align(s_score_lbl, LV_ALIGN_TOP_MID, 0, 26);
    s_hearts_lbl = pip_label(scr, &pip_font_20, 0xFF375F, "");
    lv_obj_align(s_hearts_lbl, LV_ALIGN_TOP_MID, -46, 64);
    s_coin_icon = gu_dot(scr, 16, 0xFFC83D);
    lv_obj_align(s_coin_icon, LV_ALIGN_TOP_MID, 36, 68);
    s_coins_lbl = pip_label(scr, &pip_font_20, 0xFFE89A, "0");
    lv_obj_align(s_coins_lbl, LV_ALIGN_TOP_LEFT, PIP_CENTER + 50, 62);
    s_bossname = pip_label(scr, &pip_font_20, 0xFFFFFF, "");
    lv_obj_align(s_bossname, LV_ALIGN_TOP_MID, 0, 92);
    s_hpbar = box(scr, 164, 12, 0x2C2C2E, 6);
    lv_obj_align(s_hpbar, LV_ALIGN_TOP_MID, 0, 122);
    s_hpfill = box(s_hpbar, 156, 6, 0xFF453A, 3);
    lv_obj_set_pos(s_hpfill, 4, 3);
    show(s_hpbar, false);
    show(s_bossname, false);

    s_banner = gu_banner(scr);
    gu_touch_layer(scr, touch_cb);

    s_best = (int)pip_store_get("run_best", 0);
    s_best_world = (int)pip_store_get("run_world", 0);
    if (s_best_world > 40) s_best_world = 0;

    s_score = 0;
    s_coins = 0;
    s_hearts = HEARTS_START;
    s_who = pip_store_get("run_hero", HERO_SIS) ? HERO_BRO : HERO_SIS;
    load_level(s_best_world * 3 + 1);
    build_select(scr);
    show_select();
    render();
    s_last_ms = lv_tick_get();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void runner_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    /* объекты удалит ОС вместе с экраном; карта больше не нужна */
    lv_free(L);
    L = NULL;
    s_world = NULL;
    pip_keep_awake(false);
}

static bool runner_back(void)
{
    if (s_state == ST_PLAY || s_state == ST_INTRO) {
        pause_game();
        return true;
    }
    if (s_state == ST_TITLE) return false;
    show_select();
    return true;
}

extern const lv_image_dsc_t icon_runner;

const pip_app_t runner_app = {
    .name = "Бегун",
    .icon = LV_SYMBOL_PLAY,
    .color = 0x30D158,
    .image = &icon_runner,
    .create = runner_create,
    .destroy = runner_destroy,
    .on_back = runner_back,
};
