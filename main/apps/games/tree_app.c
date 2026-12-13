/*
 * «На ёлку!»: брат и сестра лезут по веткам огромной новогодней ёлки,
 * чтобы достать до звезды на макушке. Герой сам подпрыгивает на ветках,
 * игрок наклоняет часы (или ведёт пальцем) влево-вправо.
 *
 * В начале выбираешь, за кого играть. У каждого своя суперсила:
 *   Сестра — парит: держи палец, пока она падает, и она медленно планирует;
 *   Брат   — двойной прыжок: коснись экрана в воздухе — оттолкнётся ещё раз.
 *
 * На ёлке: шарики (очки), подарки (подбрасывают высоко), сухие ветки
 * (ломаются, на них не прыгнешь), ездящие ветки и снежки, которые сбивают вниз.
 * Достал звезду — начинается следующая ёлка, выше и труднее.
 *
 * Герои нарисованы пиксель-артом прямо здесь (строки ART_*). Картинки
 * собираются при первом запуске в PSRAM (~140 КБ) и остаются там: экран
 * игры ещё рисуется во время анимации закрытия, освобождать их нельзя.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "esp_random.h"
#include "game_util.h"

#define TICK_MS      20
#define N_PLAT       16
#define N_BALL       6
#define N_SNOWBALL   3
#define N_FLAKE      16
#define GRAVITY      1500.0f
#define JUMP_V       730.0f
#define GIFT_V       1180.0f
#define DJUMP_V      660.0f
#define GLIDE_V      75.0f
#define GLIDE_TIME   1.6f
#define MOVE_V       300.0f      /* предельная скорость вбок */
#define CAM_Y        200.0f      /* герой выше этой линии — камера едет вверх */
#define SCALE        3           /* пиксель рисунка = 3×3 точки экрана */
#define ART_W        16
#define ART_H        24
#define OUTLINE      2
#define SPR_W        (ART_W * SCALE + 2 * OUTLINE)
#define SPR_H        (ART_H * SCALE + 2 * OUTLINE)
#define FEET         (SPR_H / 2 - OUTLINE - SCALE)   /* от центра рисунка до подошв */
#define HALF_HIT     14.0f
#define PLAT_BOX_H   42
#define PLAT_TOP     24          /* поверхность ветки внутри её контейнера */
#define START_Y      400.0f
#define PX_PER_M     20.0f
#define ARC_R        224

typedef enum { ST_SELECT, ST_PLAY, ST_OVER } state_t;
typedef enum { P_NORMAL, P_MOVE, P_DRY } ptype_t;
enum { HERO_SIS, HERO_BRO };

/* ---------- пиксель-арт ---------- */

/* Сестра: длинные светлые волосы, чёрный верх с золотой цепочкой */
static const char *const ART_SIS[ART_H] = {
    "......hHHh......",
    "....hHHHHHHh....",
    "...hHHHhhHHHh...",
    "..hHHSSSSSSHHh..",
    "..HHSSSSSSSSHH..",
    "..HHSEeSSEeSHH..",
    "..HHSEESSEESHH..",
    "..HHpSSssSSpHH..",
    "..HHHSSMMSSHHH..",
    "..HHHHTTTTHHHH..",
    ".HHHtTTTTTTtHHH.",
    ".HHtTGTTTTGTtHH.",
    ".HHtTTGTTGTTtHH.",
    ".HhtTTTGGTTTthH.",
    ".hHtTTTTTTTTtHh.",
    "..htTTTTTTTTth..",
    "..hSTTTTTTTTSh..",
    "....TTTTTTTT....",
    "....DDDDDDDD....",
    "....DDD..DDD....",
    "....DDD..DDD....",
    "....DDD..DDD....",
    "...FFFF..FFFF...",
    "................",
};
static const char *const ART_SIS_UP[ART_H] = {
    ".S............S.",
    ".t....hHHh....t.",
    ".tthHHHHHHHhtt..",
    "..thHHHhhHHHht..",
    "..hHHSSSSSSHHh..",
    "..HHSSSSSSSSHH..",
    "..HHSEeSSEeSHH..",
    "..HHSEESSEESHH..",
    "..HHpSSMMSSpHH..",
    ".HHHHSSSSSSHHHH.",
    ".HHHHHTTTTHHHHH.",
    "HHHH.TTTTTT.HHHH",
    "HHh.TGTTTTGT.hHH",
    "Hh..TTGTTGTT..hH",
    "h...TTTGGTTT...h",
    "....TTTTTTTT....",
    "....TTTTTTTT....",
    "....TTTTTTTT....",
    "....DDDDDDDD....",
    "...DDD....DDD...",
    "..DDD......DDD..",
    "..DD........DD..",
    ".FFF........FFF.",
    "................",
};
/* Брат: короткие русые волосы, тёмно-синий свитер на молнии, белый воротник */
static const char *const ART_BRO[ART_H] = {
    "................",
    "......bBBBBb....",
    "....bBBBBBBBBb..",
    "...bBBBBBBBBBBb.",
    "...BBBBBBBBbBBB.",
    "...BSSSBBBBSSSB.",
    "..sSSSSSSSSSSSs.",
    "..sSEeSSSSEeSSs.",
    "...SEESSSSEESS..",
    "...SSSSssSSSSS..",
    "....SSSMMSSSS...",
    "....WWSSSSSWW...",
    "...NWWWSSSWWWN..",
    "..NnNWWWZWWWnNN.",
    "..NNnNNNZNNNrnN.",
    "..NnNnNNZNNnNnN.",
    "..NNnNNNZNNNnNN.",
    "..SnNnNNZNNnNnS.",
    "....JJJJJJJJ....",
    "....JJJ..JJJ....",
    "....JJJ..JJJ....",
    "....jjj..jjj....",
    "...ffff..ffff...",
    "................",
};
static const char *const ART_BRO_UP[ART_H] = {
    ".S............S.",
    ".N....bBBBBb..N.",
    ".Nn.bBBBBBBBBnN.",
    "..NbBBBBBBBBBBN.",
    "..nBBBBBBBBbBBn.",
    "...BSSSBBBBSSSB.",
    "..sSSSSSSSSSSSs.",
    "..sSEeSSSSEeSSs.",
    "...SEESSSSEESS..",
    "...SSSSssSSSSS..",
    "....SSSMMSSSS...",
    "....WWSSSSSWW...",
    "...NWWWSSSWWWN..",
    "...NNWWWZWWWNN..",
    "...nNNNNZNNNrn..",
    "...NnNNNZNNNnN..",
    "...nNnNNZNNnNn..",
    "...NNNnNZNnNNN..",
    "....JJJJJJJJ....",
    "...JJJ....JJJ...",
    "..JJJ......JJJ..",
    "..jj........jj..",
    ".fff........fff.",
    "................",
};

static int32_t art_color(char c)
{
    switch (c) {
    case 'H': return 0xEAD39E;   /* светлые волосы */
    case 'h': return 0xC9A866;
    case 'B': return 0x9C7248;   /* русые волосы */
    case 'b': return 0x6B4A2C;
    case 'S': return 0xF7D5C2;   /* кожа */
    case 's': return 0xE3AE98;
    case 'E': return 0x2E3448;   /* глаза */
    case 'e': return 0xFFFFFF;
    case 'M': return 0xD9787E;   /* рот */
    case 'p': return 0xF0A8A8;   /* румянец */
    case 'T': return 0x1C1C22;   /* чёрный верх */
    case 't': return 0x4A4A58;   /* рукава-сеточка */
    case 'G': return 0xF0C040;   /* золотая цепочка */
    case 'N': return 0x1F2C52;   /* синий свитер */
    case 'n': return 0x34467A;   /* «косы» вязки */
    case 'W': return 0xF6F6F6;   /* воротник */
    case 'Z': return 0xA8AEB8;   /* молния */
    case 'r': return 0xD8303A;   /* значок */
    case 'J': return 0x3C5488;   /* джинсы */
    case 'j': return 0x2C3E68;
    case 'D': return 0x26262E;   /* тёмные брюки */
    case 'F': return 0x111114;   /* чёрная обувь */
    case 'f': return 0xEDEDED;   /* белые кеды */
    default:  return -1;         /* прозрачно */
    }
}

static lv_image_dsc_t *img_alloc(int w, int h)
{
    lv_image_dsc_t *d = lv_malloc_zeroed(sizeof(lv_image_dsc_t));
    lv_color32_t *px = lv_malloc_zeroed((size_t)w * h * sizeof(lv_color32_t));
    if (!d || !px) {
        lv_free(d);
        lv_free(px);
        return NULL;
    }
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_ARGB8888;
    d->header.w = w;
    d->header.h = h;
    d->header.stride = w * sizeof(lv_color32_t);
    d->data_size = (uint32_t)w * h * sizeof(lv_color32_t);
    d->data = (const uint8_t *)px;
    return d;
}

/* Рисунок из строк: каждый символ — квадрат scale×scale, вокруг — белая
 * «наклейка»-обводка толщиной ol, чтобы герой читался на любом фоне. */
static lv_image_dsc_t *img_from_art(const char *const *rows, int scale, int ol)
{
    int w = ART_W * scale + 2 * ol, h = ART_H * scale + 2 * ol;
    lv_image_dsc_t *d = img_alloc(w, h);
    if (!d) return NULL;
    lv_color32_t *px = (lv_color32_t *)d->data;
    for (int ay = 0; ay < ART_H; ay++) {
        for (int ax = 0; ax < ART_W; ax++) {
            int32_t c = art_color(rows[ay][ax]);
            if (c < 0) continue;
            lv_color32_t v = { .blue = c & 0xFF, .green = (c >> 8) & 0xFF, .red = (c >> 16) & 0xFF, .alpha = 255 };
            for (int dy = 0; dy < scale; dy++)
                for (int dx = 0; dx < scale; dx++)
                    px[(ol + ay * scale + dy) * w + ol + ax * scale + dx] = v;
        }
    }
    const lv_color32_t white = { .blue = 0xFF, .green = 0xFF, .red = 0xFF, .alpha = 254 };
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (px[y * w + x].alpha) continue;
            bool near = false;
            for (int dy = -ol; dy <= ol && !near; dy++) {
                for (int dx = -ol; dx <= ol && !near; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (dx * dx + dy * dy > ol * ol + 1 || xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    near = px[yy * w + xx].alpha == 255;
                }
            }
            if (near) px[y * w + x] = white;
        }
    }
    return d;
}

/* Пятиконечная золотая звезда для макушки */
static lv_image_dsc_t *img_star(int size)
{
    lv_image_dsc_t *d = img_alloc(size, size);
    if (!d) return NULL;
    lv_color32_t *px = (lv_color32_t *)d->data;
    float vx[10], vy[10], c = size / 2.0f;
    for (int i = 0; i < 10; i++) {
        float r = (i % 2 ? 0.42f : 1.0f) * (c - 1), a = -(float)M_PI / 2 + i * (float)M_PI / 5;
        vx[i] = c + r * cosf(a);
        vy[i] = c + 1.5f + r * sinf(a);
    }
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float fx = x + 0.5f, fy = y + 0.5f;
            bool in = false;
            for (int i = 0, j = 9; i < 10; j = i++)
                if ((vy[i] > fy) != (vy[j] > fy) &&
                    fx < (vx[j] - vx[i]) * (fy - vy[i]) / (vy[j] - vy[i]) + vx[i])
                    in = !in;
            if (!in) continue;
            float k = hypotf(fx - c, fy - c) / c;          /* к краю темнее */
            px[y * size + x] = (lv_color32_t){ .red = 255, .green = (uint8_t)(235 - 70 * k),
                                               .blue = (uint8_t)(120 - 110 * k), .alpha = 255 };
        }
    }
    return d;
}

/* ---------- данные игры ---------- */

typedef struct {
    lv_obj_t *o, *branch, *snow, *gift, *light[2];
    bool on, gift_on, broken;
    int type;
    float x, y, w, vx, fall;
} plat_t;

typedef struct {
    lv_obj_t *o;
    bool on;
    float x, y, vy;
} thing_t;

static const char *const HERO_NAME[2] = { "Сестра", "Брат" };
static const char *const HERO_POWER[2] = { "Парит", "Двойной\nпрыжок" };
static const char *const HERO_KEY[2] = { "tree_best_s", "tree_best_b" };
static const uint32_t BALL_COLOR[] = { 0xFF3B4E, 0xFFC93C, 0x3C9DFF, 0xC86BFF, 0x3CD07A };
static const uint32_t LIGHT_COLOR[] = { 0xFFD60A, 0xFF5E7A, 0x64D2FF, 0xFF9F0A };

static lv_image_dsc_t *s_img[2][2];      /* [герой][0 стоит / 1 руки вверх] */
static lv_image_dsc_t *s_img_big[2];     /* для экрана выбора */
static lv_image_dsc_t *s_img_star;

static lv_obj_t *s_scr, *s_hero, *s_star, *s_trunk;
static lv_obj_t *s_score, *s_info, *s_msg, *s_banner, *s_hint, *s_arc, *s_bar, *s_bar_fill;
static lv_obj_t *s_sel, *s_sel_best[2], *s_sel_hint;
static lv_obj_t *s_flake[N_FLAKE];
static float s_flake_x[N_FLAKE], s_flake_y[N_FLAKE], s_flake_v[N_FLAKE];
static plat_t s_plat[N_PLAT];
static thing_t s_ball[N_BALL], s_sb[N_SNOWBALL];

static lv_timer_t *s_tick;
static state_t s_state;
static int s_who, s_best[2], s_level, s_balls, s_score_v;
static uint32_t s_last_ms, s_over_at, s_msg_until;
static float s_px, s_py, s_vx, s_vy, s_cam, s_top_y;
static float s_gen_y, s_goal_y, s_lvl_start_y, s_star_x, s_star_y;
static bool s_star_on, s_star_placed;
static float s_power, s_stun, s_sb_t, s_hit_flash;
static bool s_power_used, s_finger;
static bool s_tilt;
static float s_tilt0;
static float s_drag_fx, s_drag_sx;

/* ---------- мелочи ---------- */

static float frand(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.0f;
}

static lv_obj_t *rect(lv_obj_t *parent, int w, int h, int radius, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *image(lv_obj_t *parent, const lv_image_dsc_t *d)
{
    lv_obj_t *o = lv_image_create(parent);
    if (d) lv_image_set_src(o, d);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

/* Половина ширины круглого экрана на высоте y (минус отступ pad) */
static float half_chord(float y, float pad)
{
    float dy = fabsf(y - GU_C), r = GU_C - pad;
    return dy >= r ? 0 : sqrtf(r * r - dy * dy);
}

static void show_msg(const char *text, uint32_t color, uint32_t ms)
{
    lv_label_set_text(s_msg, text);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(color), 0);
    show(s_msg, true);
    s_msg_until = lv_tick_get() + ms;
}

static float tree_height(int level)
{
    return 2200.0f + 500.0f * (level - 1);
}

static int calc_score(void)
{
    return (int)((START_Y - s_top_y) / PX_PER_M) + s_balls * 5 + (s_level - 1) * 50;
}

static void hud_update(void)
{
    s_score_v = calc_score();
    lv_label_set_text_fmt(s_score, "%d", s_score_v);
    lv_label_set_text_fmt(s_info, "Ёлка %d   " PIP_SYMBOL_DOT_CIRCLE " %d", s_level, s_balls);
}

/* ---------- ветки ---------- */

static void plat_style(plat_t *p)
{
    lv_obj_set_width(p->o, (int)p->w);
    lv_obj_set_width(p->branch, (int)p->w);
    lv_obj_set_width(p->snow, (int)p->w - 12);
    bool dry = p->type == P_DRY;
    lv_obj_set_style_bg_color(p->branch, lv_color_hex(dry ? 0x7A5A34 : p->type == P_MOVE ? 0x2E9A55 : 0x1E7A3C), 0);
    show(p->snow, !dry);
    for (int i = 0; i < 2; i++) {
        show(p->light[i], !dry);
        lv_obj_set_style_bg_color(p->light[i], lv_color_hex(LIGHT_COLOR[esp_random() % 4]), 0);
        lv_obj_set_pos(p->light[i], (int)(p->w * (i ? 0.68f : 0.22f)), PLAT_TOP + 7);
    }
    show(p->gift, p->gift_on);
}

static plat_t *plat_add(float x, float y, float w, int type)
{
    for (int i = 0; i < N_PLAT; i++) {
        plat_t *p = &s_plat[i];
        if (p->on) continue;
        p->on = true;
        p->x = x;
        p->y = y;
        p->w = w;
        p->type = type;
        p->vx = type == P_MOVE ? (esp_random() % 2 ? 1 : -1) * frand(50, 70 + 15 * s_level) : 0;
        p->gift_on = p->broken = false;
        p->fall = 0;
        lv_obj_set_style_opa(p->o, LV_OPA_COVER, 0);
        plat_style(p);
        show(p->o, true);
        return p;
    }
    return NULL;
}

static void plat_draw(plat_t *p)
{
    lv_obj_set_pos(p->o, (int)lroundf(p->x - p->w / 2), (int)lroundf(p->y - s_cam) - PLAT_TOP);
}

static void thing_add(thing_t *pool, int n, float x, float y, float vy)
{
    for (int i = 0; i < n; i++) {
        if (pool[i].on) continue;
        pool[i].on = true;
        pool[i].x = x;
        pool[i].y = y;
        pool[i].vy = vy;
        show(pool[i].o, true);
        return;
    }
}

static void thing_draw(thing_t *t)
{
    int w = lv_obj_get_width(t->o), h = lv_obj_get_height(t->o);
    lv_obj_set_pos(t->o, (int)lroundf(t->x) - w / 2, (int)lroundf(t->y - s_cam) - h / 2);
}

/* Дописать ёлку вверх, пока она не уходит за верх экрана */
static void generate(void)
{
    while (s_gen_y > s_cam - 60) {
        float k = fminf(1.0f, (s_level - 1) / 5.0f + (s_lvl_start_y - s_gen_y) / tree_height(s_level) * 0.2f);
        float gap = frand(55 + 25 * k, 95 + 60 * k);
        float y = s_gen_y - gap;

        if (!s_star_placed && y < s_goal_y) {
            /* макушка: широкая ветка и звезда над ней */
            y = s_goal_y;
            plat_add(GU_C, y, 110, P_NORMAL);
            s_star_x = GU_C;
            s_star_y = y - 110;
            s_star_on = s_star_placed = true;
            show(s_star, true);
            s_gen_y = y - 60;       /* немного места под звездой */
            continue;
        }

        float w = 92 - 26 * k;
        float x = GU_C + frand(-120, 120);
        int type = frand(0, 1) < 0.08f + 0.25f * k + (s_level > 1 ? 0.1f : 0) ? P_MOVE : P_NORMAL;
        plat_t *p = plat_add(x, y, w, type);
        if (p && type == P_NORMAL && frand(0, 1) < 0.07f) {
            p->gift_on = true;
            show(p->gift, true);
        }
        /* сухая ветка-ловушка между настоящими */
        if (frand(0, 1) < 0.12f + 0.25f * k && gap > 70) {
            float dx = frand(70, 130) * (x > GU_C ? -1 : 1);
            plat_add(x + dx, y + gap * 0.5f, 74, P_DRY);
        }
        if (frand(0, 1) < 0.35f)
            thing_add(s_ball, N_BALL, x + frand(-20, 20), y - frand(45, 90), 0);
        s_gen_y = y;
    }
}

/* ---------- герой ---------- */

static void hero_draw(void)
{
    bool up = s_vy < 0 || (s_who == HERO_SIS && s_finger && s_power > 0 && s_vy > 0);
    const void *src = s_img[s_who][up ? 1 : 0];
    if (lv_image_get_src(s_hero) != src) lv_image_set_src(s_hero, src);
    lv_obj_set_pos(s_hero, (int)lroundf(s_px) - SPR_W / 2, (int)lroundf(s_py - s_cam) - SPR_H / 2);
    lv_obj_set_style_image_recolor_opa(s_hero, s_hit_flash > 0 ? LV_OPA_50 : LV_OPA_TRANSP, 0);
}

static void bar_update(void)
{
    float f = s_who == HERO_SIS ? s_power / GLIDE_TIME : (s_power_used ? 0.0f : 1.0f);
    lv_obj_set_width(s_bar_fill, (int)(76 * fmaxf(0, f)));
}

static void jump(float v, uint16_t hz)
{
    s_vy = -v;
    s_power = GLIDE_TIME;
    s_power_used = false;
    pip_sound_tone(hz, 35);
}

static void double_jump(void)
{
    if (s_state != ST_PLAY || s_who != HERO_BRO || s_power_used || s_stun > 0) return;
    s_power_used = true;
    s_vy = -DJUMP_V;
    pip_sound_tone(700, 30);
    pip_sound_tone(1050, 50);
}

static void game_over(void)
{
    s_state = ST_OVER;
    s_over_at = lv_tick_get();
    pip_pet_do(PIP_PET_GAME, NULL);
    show(s_msg, false);
    hud_update();
    char buf[160];
    if (s_score_v > s_best[s_who]) {
        s_best[s_who] = s_score_v;
        pip_store_set(HERO_KEY[s_who], s_score_v);
        pip_sound_tone(660, 80);
        pip_sound_tone(880, 80);
        pip_sound_tone(1320, 160);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%d\nЁлок: %d, шариков: %d\nКоснись — ещё раз",
                 s_score_v, s_level - 1, s_balls);
    } else {
        pip_sound_tone(400, 90);
        pip_sound_tone(260, 160);
        snprintf(buf, sizeof(buf), "Упал%s!\nСчёт %d\nРекорд %d\nЁлок: %d, шариков: %d\nКоснись — ещё раз",
                 s_who == HERO_SIS ? "а" : "", s_score_v, s_best[s_who], s_level - 1, s_balls);
    }
    gu_banner_show(s_banner, buf);
    lv_obj_align(s_banner, LV_ALIGN_CENTER, 0, -20);
    lv_label_set_text(s_hint, "Свайп вправо — другой герой");
    show(s_hint, true);
    lv_obj_align(s_hint, LV_ALIGN_CENTER, 0, 118);
}

static void level_up(void)
{
    s_star_on = false;
    show(s_star, false);
    s_level++;
    s_lvl_start_y = s_star_y;
    s_goal_y = s_star_y - tree_height(s_level);
    s_star_placed = false;
    jump(GIFT_V, 880);
    pip_sound_tone(1175, 70);
    pip_sound_tone(1568, 140);
    char buf[48];
    snprintf(buf, sizeof(buf), "Звезда!\nЁлка %d", s_level);
    show_msg(buf, 0xFFD60A, 1800);
    hud_update();
}

static float tilt_read(void)
{
    float a[3], w[3];
    if (!pip_imu_read(a, w)) return 0;
    return a[1];       /* ось Y датчика — поперёк экрана (как в «Патруле») */
}

/* ---------- кадр ---------- */

static void flakes_move(float dt, float cam_dy)
{
    for (int i = 0; i < N_FLAKE; i++) {
        s_flake_y[i] += s_flake_v[i] * (30 * dt - cam_dy * 0.4f);
        s_flake_x[i] += sinf(s_flake_y[i] * 0.03f + i) * 0.3f;
        if (s_flake_y[i] > PIP_SCREEN_SIZE) {
            s_flake_y[i] = -4;
            s_flake_x[i] = frand(30, PIP_SCREEN_SIZE - 30);
        }
        lv_obj_set_pos(s_flake[i], (int)s_flake_x[i], (int)s_flake_y[i]);
    }
}

static void play_step(float dt)
{
    /* вбок: наклон или палец */
    if (s_tilt) {
        float x = tilt_read() - s_tilt0;
        if (fabsf(x) < 0.03f) x = 0;
        float target = fmaxf(-1, fminf(1, x * 2.8f)) * MOVE_V;
        s_vx += (target - s_vx) * fminf(1, dt * 10);
        s_px += s_vx * dt;
    }
    float hc = half_chord(fminf(fmaxf(s_py - s_cam, 60), 420), 22);
    s_px = fmaxf(GU_C - hc, fminf(GU_C + hc, s_px));

    if (s_stun > 0) s_stun -= dt;
    if (s_hit_flash > 0) s_hit_flash -= dt;

    /* вверх-вниз */
    float prev_feet = s_py + FEET;
    s_vy += GRAVITY * dt;
    if (s_who == HERO_SIS && s_finger && s_vy > GLIDE_V && s_power > 0 && s_stun <= 0) {
        s_vy = GLIDE_V;                 /* сестра планирует */
        s_power -= dt;
    }
    s_vy = fminf(s_vy, 1100);
    s_py += s_vy * dt;
    float feet = s_py + FEET;

    /* приземление на ветку (только сверху и только при падении) */
    if (s_vy > 0) {
        for (int i = 0; i < N_PLAT; i++) {
            plat_t *p = &s_plat[i];
            if (!p->on || p->broken) continue;
            if (prev_feet <= p->y + 2 && feet >= p->y && fabsf(s_px - p->x) < p->w / 2 + HALF_HIT) {
                if (p->type == P_DRY) {
                    p->broken = true;   /* хрусть — и вниз */
                    pip_sound_tone(180, 60);
                    continue;
                }
                s_py = p->y - FEET;
                if (p->gift_on) {
                    p->gift_on = false;
                    show(p->gift, false);
                    jump(GIFT_V, 990);
                    pip_sound_tone(1320, 60);
                    show_msg("Подарок!", 0xFF5E7A, 900);
                } else {
                    jump(JUMP_V, 520);
                }
                break;
            }
        }
    }

    /* камера едет только вверх */
    float cam_dy = 0;
    if (s_py - s_cam < CAM_Y) {
        float nc = s_py - CAM_Y;
        cam_dy = nc - s_cam;
        s_cam = nc;
    }
    if (s_py < s_top_y) {
        s_top_y = s_py;
        int sc = calc_score();
        if (sc != s_score_v) hud_update();
    }
    flakes_move(dt, cam_dy);
    generate();

    /* ветки */
    for (int i = 0; i < N_PLAT; i++) {
        plat_t *p = &s_plat[i];
        if (!p->on) continue;
        if (p->type == P_MOVE) {
            p->x += p->vx * dt;
            float lim = 130 - p->w / 2;
            if (p->x < GU_C - lim || p->x > GU_C + lim) {
                p->vx = -p->vx;
                p->x = fmaxf(GU_C - lim, fminf(GU_C + lim, p->x));
            }
        }
        if (p->broken) {
            p->fall += 600 * dt;
            p->y += p->fall * dt;
            lv_obj_set_style_opa(p->o, (lv_opa_t)fmaxf(0, 255 - p->fall * 0.4f), 0);
        }
        if (p->y - s_cam > PIP_SCREEN_SIZE + 40) {
            p->on = false;
            show(p->o, false);
            continue;
        }
        plat_draw(p);
    }

    /* шарики */
    for (int i = 0; i < N_BALL; i++) {
        thing_t *b = &s_ball[i];
        if (!b->on) continue;
        if (b->y - s_cam > PIP_SCREEN_SIZE + 30) {
            b->on = false;
            show(b->o, false);
            continue;
        }
        if (fabsf(b->x - s_px) < 26 && fabsf(b->y - s_py) < 40) {
            b->on = false;
            show(b->o, false);
            s_balls++;
            hud_update();
            pip_sound_tone(1400 + 60 * (s_balls % 6), 40);
            continue;
        }
        thing_draw(b);
    }

    /* снежки — со второй ёлки */
    if (s_level >= 2) {
        s_sb_t -= dt;
        if (s_sb_t <= 0) {
            s_sb_t = frand(2.5f, 5.0f) / fminf(2.0f, 1 + 0.15f * (s_level - 2));
            thing_add(s_sb, N_SNOWBALL, fmaxf(GU_C - 110, fminf(GU_C + 110, s_px + frand(-70, 70))),
                      s_cam - 20, frand(160, 220) + 15 * s_level);
        }
    }
    for (int i = 0; i < N_SNOWBALL; i++) {
        thing_t *b = &s_sb[i];
        if (!b->on) continue;
        b->y += b->vy * dt;
        if (b->y - s_cam > PIP_SCREEN_SIZE + 30) {
            b->on = false;
            show(b->o, false);
            continue;
        }
        if (fabsf(b->x - s_px) < 24 && fabsf(b->y - s_py) < 38) {
            b->on = false;
            show(b->o, false);
            s_vy = fmaxf(s_vy, 380);     /* сбило вниз */
            s_stun = 0.5f;
            s_hit_flash = 0.35f;
            pip_sound_tone(240, 80);
            show_msg("Ой, снежок!", 0x9AD8FF, 900);
            continue;
        }
        thing_draw(b);
    }

    /* звезда */
    if (s_star_on) {
        lv_obj_set_pos(s_star, (int)lroundf(s_star_x) - 30, (int)lroundf(s_star_y - s_cam) - 30);
        if (fabsf(s_star_x - s_px) < 42 && fabsf(s_star_y - s_py) < 52) level_up();
    }

    /* дуга справа — сколько осталось до звезды */
    float f = (s_lvl_start_y - s_top_y) / (s_lvl_start_y - s_goal_y);
    f = fmaxf(0, fminf(1, f));
    int a0 = 90 - (int)(180 * f);
    lv_arc_set_angles(s_arc, a0 < 0 ? a0 + 360 : a0, 90);

    hero_draw();
    bar_update();

    if (s_py - s_cam - SPR_H / 2 > PIP_SCREEN_SIZE) game_over();
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    float dt = fminf(0.04f, (now - s_last_ms) / 1000.0f);
    s_last_ms = now;
    if (!lv_obj_has_flag(s_msg, LV_OBJ_FLAG_HIDDEN) && (int32_t)(now - s_msg_until) > 0)
        show(s_msg, false);
    if (s_state == ST_PLAY) play_step(dt);
    else flakes_move(dt, 0);
}

/* ---------- экраны ---------- */

static void clear_world(void)
{
    for (int i = 0; i < N_PLAT; i++) {
        s_plat[i].on = false;
        show(s_plat[i].o, false);
    }
    for (int i = 0; i < N_BALL; i++) {
        s_ball[i].on = false;
        show(s_ball[i].o, false);
    }
    for (int i = 0; i < N_SNOWBALL; i++) {
        s_sb[i].on = false;
        show(s_sb[i].o, false);
    }
    s_star_on = false;
    show(s_star, false);
}

static void sel_update(void)
{
    for (int i = 0; i < 2; i++) lv_label_set_text_fmt(s_sel_best[i], "Рекорд %d", s_best[i]);
    lv_label_set_text(s_sel_hint, !pip_imu_ok() ? "Веди пальцем влево-вправо"
                                  : s_tilt ? "Управление: наклон\nДержи палец — сменить"
                                           : "Управление: пальцем\nДержи палец — сменить");
}

static void show_select(void)
{
    s_state = ST_SELECT;
    clear_world();
    gu_banner_hide(s_banner);
    show(s_hint, false);
    show(s_msg, false);
    show(s_hero, false);
    show(s_score, false);
    show(s_info, false);
    show(s_arc, false);
    show(lv_obj_get_parent(s_bar_fill), false);
    sel_update();
    show(s_sel, true);
    lv_obj_move_foreground(s_sel);
}

static void start_game(int who)
{
    s_who = who;
    show(s_sel, false);
    gu_banner_hide(s_banner);
    clear_world();
    s_level = 1;
    s_balls = 0;
    s_cam = 0;
    s_px = GU_C;
    s_vx = 0;
    s_py = START_Y - FEET;
    s_top_y = START_Y;
    s_lvl_start_y = START_Y;
    s_goal_y = START_Y - tree_height(1);
    s_star_placed = false;
    s_stun = s_hit_flash = 0;
    s_sb_t = 3;
    s_finger = false;
    plat_add(GU_C, START_Y, 120, P_NORMAL);
    s_gen_y = START_Y;
    generate();
    jump(JUMP_V, 520);
    if (s_tilt) s_tilt0 = tilt_read();
    show(s_hero, true);
    show(s_score, true);
    show(s_info, true);
    show(s_arc, true);
    show(lv_obj_get_parent(s_bar_fill), true);
    show(s_hint, false);
    hud_update();
    show_msg(who == HERO_SIS ? "Держи палец —\nсестра парит" : "Коснись в прыжке —\nещё прыжок",
             0xFFFFFF, 2600);
    s_state = ST_PLAY;
    s_last_ms = lv_tick_get();
    hero_draw();
}

static void touch_cb(lv_event_t *e)
{
    float dx, dy;
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state != ST_PLAY) break;
        s_finger = true;
        if (gu_touch_point(&dx, &dy)) {
            s_drag_fx = dx;
            s_drag_sx = s_px;
        }
        if (s_tilt) double_jump();
        break;
    case LV_EVENT_PRESSING:
        if (s_state == ST_PLAY && !s_tilt && gu_touch_point(&dx, &dy)) {
            float nx = s_drag_sx + (dx - s_drag_fx) * 1.4f;
            float hc = half_chord(fminf(fmaxf(s_py - s_cam, 60), 420), 22);
            s_px = fmaxf(GU_C - hc, fminf(GU_C + hc, nx));
            s_drag_sx = s_px - (dx - s_drag_fx) * 1.4f;   /* упор в край — якорь сдвигается */
        }
        break;
    case LV_EVENT_RELEASED:
        s_finger = false;
        break;
    case LV_EVENT_LONG_PRESSED:
        if (s_state == ST_SELECT && pip_imu_ok()) {
            s_tilt = !s_tilt;
            pip_store_set("tree_tilt", s_tilt);
            pip_sound_tone(990, 50);
            sel_update();
        }
        break;
    case LV_EVENT_SHORT_CLICKED:
        if (s_state == ST_SELECT) {
            if (gu_touch_point(&dx, &dy)) start_game(dx < 0 ? HERO_SIS : HERO_BRO);
        } else if (s_state == ST_PLAY && !s_tilt) {
            double_jump();
        } else if (s_state == ST_OVER && lv_tick_elaps(s_over_at) > 800) {
            start_game(s_who);
        }
        break;
    case LV_EVENT_GESTURE: {
        lv_indev_t *in = lv_indev_active();
        if (!in || lv_indev_get_gesture_dir(in) != LV_DIR_RIGHT) break;
        if (s_state == ST_SELECT) {
            lv_indev_wait_release(in);
            pip_app_close();
        } else if (s_state == ST_OVER) {
            lv_indev_wait_release(in);
            show_select();
        }
        break;
    }
    default:
        break;
    }
}

static bool tree_back(void)
{
    if (s_state == ST_SELECT) return false;
    show_select();
    return true;
}

static void build_select(lv_obj_t *scr)
{
    s_sel = lv_obj_create(scr);
    lv_obj_remove_style_all(s_sel);
    lv_obj_set_size(s_sel, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_remove_flag(s_sel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = pip_label(s_sel, &pip_font_28, 0xFFD60A, "На ёлку!");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t *q = pip_label(s_sel, &pip_font_20, 0xC8D4F0, "Кем играешь?");
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 72);

    for (int i = 0; i < 2; i++) {
        int cx = i == HERO_SIS ? -88 : 88;
        lv_obj_t *pad = gu_dot(s_sel, 150, i == HERO_SIS ? 0x3A2E52 : 0x1E3354);
        lv_obj_align(pad, LV_ALIGN_CENTER, cx, -24);
        lv_obj_t *im = image(s_sel, s_img_big[i]);
        lv_obj_align(im, LV_ALIGN_CENTER, cx, -30);
        lv_obj_t *n = pip_label(s_sel, &pip_font_28, 0xFFFFFF, HERO_NAME[i]);
        lv_obj_align(n, LV_ALIGN_CENTER, cx, 68);
        lv_obj_t *p = pip_label(s_sel, &pip_font_20, i == HERO_SIS ? 0xFF9FC8 : 0x8FC8FF, HERO_POWER[i]);
        lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(p, LV_ALIGN_TOP_MID, cx, PIP_CENTER + 86);
        s_sel_best[i] = pip_label(s_sel, &pip_font_20, 0x8A8AA8, "");
        lv_obj_align(s_sel_best[i], LV_ALIGN_CENTER, cx, -118);
    }
    s_sel_hint = pip_label(s_sel, &pip_font_20, 0x7A86A8, "");
    lv_obj_set_style_text_align(s_sel_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_sel_hint, LV_ALIGN_BOTTOM_MID, 0, -34);
}

static void tree_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    s_scr = scr;
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0A1430), 0);
    lv_obj_set_style_bg_grad_color(scr, lv_color_hex(0x1C3566), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    for (int h = 0; h < 2; h++) {
        if (!s_img[h][0]) s_img[h][0] = img_from_art(h == HERO_SIS ? ART_SIS : ART_BRO, SCALE, OUTLINE);
        if (!s_img[h][1]) s_img[h][1] = img_from_art(h == HERO_SIS ? ART_SIS_UP : ART_BRO_UP, SCALE, OUTLINE);
        if (!s_img_big[h]) s_img_big[h] = img_from_art(h == HERO_SIS ? ART_SIS : ART_BRO, 5, 3);
    }
    if (!s_img_star) s_img_star = img_star(60);

    /* ствол ёлки и снежинки — фон */
    s_trunk = rect(scr, 34, PIP_SCREEN_SIZE, 0, 0x2E1E10);
    lv_obj_align(s_trunk, LV_ALIGN_TOP_MID, 0, 0);
    for (int i = 0; i < N_FLAKE; i++) {
        s_flake[i] = gu_dot(scr, i % 3 ? 3 : 5, i % 3 ? 0x6A7CA8 : 0xDCE6FF);
        s_flake_x[i] = frand(30, PIP_SCREEN_SIZE - 30);
        s_flake_y[i] = frand(0, PIP_SCREEN_SIZE);
        s_flake_v[i] = i % 3 ? 0.6f : 1.0f;
    }

    s_arc = gu_arc(scr, ARC_R, 6, 0xFFD60A, true);
    lv_arc_set_bg_angles(s_arc, 270, 90);
    lv_obj_set_style_arc_opa(s_arc, LV_OPA_20, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc, 6, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_arc, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(s_arc, true, LV_PART_MAIN);

    for (int i = 0; i < N_PLAT; i++) {
        plat_t *p = &s_plat[i];
        p->o = lv_obj_create(scr);
        lv_obj_remove_style_all(p->o);
        lv_obj_set_size(p->o, 90, PLAT_BOX_H);
        lv_obj_remove_flag(p->o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        p->branch = rect(p->o, 90, 15, 7, 0x1E7A3C);
        lv_obj_align(p->branch, LV_ALIGN_TOP_MID, 0, PLAT_TOP + 2);
        p->snow = rect(p->o, 78, 7, 4, 0xF2F6FF);
        lv_obj_align(p->snow, LV_ALIGN_TOP_MID, 0, PLAT_TOP - 1);
        for (int k = 0; k < 2; k++) p->light[k] = gu_dot(p->o, 7, 0xFFD60A);
        /* подарок: красная коробка с золотой лентой */
        p->gift = rect(p->o, 24, 20, 3, 0xE0283C);
        lv_obj_align(p->gift, LV_ALIGN_TOP_MID, 0, PLAT_TOP - 20);
        lv_obj_t *rib = rect(p->gift, 5, 20, 0, 0xFFD60A);
        lv_obj_center(rib);
        rib = rect(p->gift, 24, 4, 0, 0xFFD60A);
        lv_obj_align(rib, LV_ALIGN_TOP_MID, 0, 5);
        show(p->o, false);
    }
    for (int i = 0; i < N_BALL; i++) {
        s_ball[i].o = gu_dot(scr, 20, BALL_COLOR[i % 5]);
        lv_obj_set_style_border_width(s_ball[i].o, 2, 0);
        lv_obj_set_style_border_color(s_ball[i].o, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(s_ball[i].o, LV_OPA_60, 0);
        lv_obj_t *hl = gu_dot(s_ball[i].o, 5, 0xFFFFFF);
        lv_obj_set_pos(hl, 3, 3);
        show(s_ball[i].o, false);
    }
    for (int i = 0; i < N_SNOWBALL; i++) {
        s_sb[i].o = gu_dot(scr, 24, 0xF4F8FF);
        lv_obj_set_style_border_width(s_sb[i].o, 3, 0);
        lv_obj_set_style_border_color(s_sb[i].o, lv_color_hex(0x9AC8FF), 0);
        show(s_sb[i].o, false);
    }
    s_star = image(scr, s_img_star);
    show(s_star, false);

    s_hero = image(scr, s_img[0][0]);
    lv_obj_set_style_image_recolor(s_hero, lv_color_hex(0x9AD8FF), 0);
    show(s_hero, false);

    s_score = pip_label(scr, &pip_font_28, 0xFFFFFF, "0");
    lv_obj_align(s_score, LV_ALIGN_TOP_MID, 0, 22);
    s_info = pip_label(scr, &pip_font_20, 0xB8C4E0, "");
    lv_obj_align(s_info, LV_ALIGN_TOP_MID, 0, 56);
    lv_obj_t *bar = rect(scr, 80, 10, 5, 0x2A3A60);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -22);
    s_bar_fill = rect(bar, 76, 6, 3, 0xFF9FC8);
    lv_obj_set_pos(s_bar_fill, 2, 2);
    show(bar, false);
    s_msg = pip_label(scr, &pip_font_28, 0xFFFFFF, "");
    lv_obj_set_style_text_align(s_msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(s_msg, lv_color_hex(0x0A1430), 0);
    lv_obj_set_style_bg_opa(s_msg, LV_OPA_60, 0);
    lv_obj_set_style_radius(s_msg, 14, 0);
    lv_obj_set_style_pad_hor(s_msg, 12, 0);
    lv_obj_set_style_pad_ver(s_msg, 4, 0);
    lv_obj_align(s_msg, LV_ALIGN_TOP_MID, 0, 92);
    show(s_msg, false);

    s_banner = gu_banner(scr);
    gu_banner_hide(s_banner);
    s_hint = pip_label(scr, &pip_font_20, 0x9AA8C8, "");
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    show(s_hint, false);

    build_select(scr);
    gu_touch_layer(scr, touch_cb);

    for (int i = 0; i < 2; i++) s_best[i] = (int)pip_store_get(HERO_KEY[i], 0);
    s_tilt = pip_imu_ok() && pip_store_get("tree_tilt", 1);
    show_select();
    s_last_ms = lv_tick_get();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void tree_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

const pip_app_t tree_app = {
    .name = "На ёлку!",
    .icon = LV_SYMBOL_UP,
    .color = 0x30D158,
    .create = tree_create,
    .destroy = tree_destroy,
    .on_back = tree_back,
};
