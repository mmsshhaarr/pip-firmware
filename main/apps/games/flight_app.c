/*
 * «Полёт»: сестра или брат в плаще летит вперёд и падает вниз,
 * касание экрана подбрасывает героя вверх. Навстречу едут колонны
 * с просветами — пролети сквозь просвет, не задев колонну и край экрана.
 * С каждым очком колонны едут чуть быстрее, а просветы чуть уже.
 * Героя выбирают перед игрой, рекорд у каждого свой.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "esp_random.h"
#include "game_util.h"
#include "siblings_art.h"

#define TICK_MS     20
#define HERO_X      150.0f       /* где летит герой по горизонтали */
#define HERO_R      22.0f        /* полразмера героя для края экрана и счёта */
#define FLY_W       30           /* рисунок летящего героя, «пикселей» */
#define FLY_H       17
#define FLY_SCALE   3
#define FLY_OL      2
#define IMG_W       (FLY_W * FLY_SCALE + 2 * FLY_OL)
#define IMG_H       (FLY_H * FLY_SCALE + 2 * FLY_OL)
#define GRAVITY     1250.0f      /* px/с² */
#define FLAP_V      (-390.0f)    /* скорость после взмаха, px/с */
#define MAX_FALL    520.0f
#define COLS        3
#define COL_W       58
#define COL_GAP_X   220.0f       /* расстояние между колоннами */
#define GAP_START   170.0f       /* высота просвета в начале */
#define GAP_MIN     122.0f
#define SPEED_START 125.0f       /* px/с */
#define SPEED_MAX   215.0f
#define EDGE_R      226.0f       /* дальше от центра — герой «ударился» о край */
#define STARS       14

typedef enum { ST_SELECT, ST_READY, ST_PLAY, ST_FALL, ST_OVER } state_t;

typedef struct {
    lv_obj_t *top, *bot;
    float x, gap_y, gap_h;
    bool scored;
} col_t;

static const char *const ART_SIS_FLY[2][FLY_H] = {
    {
        "..............................",
        "..................hHHh........",
        "................hHHHHHHh......",
        "...............hHHHhhHHHh.....",
        "..............hHHSSSSSSHHh....",
        "..VV........HHHHSSSSSSSSHH....",
        "..VVVVV...hHHHHHSEeSSEeSHH....",
        "..vVVVVVVhHHHHHHSEESSEESHH....",
        "...vVVVVVVVhhHHHpSSssSSpHH....",
        "....vvVVVVVVVhHHHSSMMSSHHH....",
        ".FFDDDDvvVVVVTTHHHSSSSHHH.....",
        ".FFDDDDDDTTTTTTThSSSSSSh......",
        ".........TTTTTTGTTttttttttSS..",
        "..FFDDDDDtTTTTTTGTtttttttSSSS.",
        "..FFDDDDDDtTTTTTTT............",
        "..............................",
        "..............................",
    },
    {
        "..............................",
        "..................hHHh........",
        "................hHHHHHHh......",
        "...............hHHHhhHHHh.....",
        "............HHhHHSSSSSSHHh....",
        "..........hHHHHHSSSSSSSSHH....",
        "......VVVhHHHHHHSEeSSEeSHH....",
        "...VVVVVVVVhHHHHSEESSEESHH....",
        "..VVVVVVVVVVhhHHpSSssSSpHH....",
        "..vVVvvVVVVVV.HHHSSMMSSHHH....",
        "..vvFDDvvVVVVTTHHHSSSSHHH.....",
        "...FFDDDDTTTTTTThSSSSSSh......",
        ".........TTTTTTGTTttttttttSS..",
        "FFDDDDDDDtTTTTTTGTtttttttSSSS.",
        "FFDDDDDDDDtTTTTTTT............",
        "..............................",
        "..............................",
    },
};
static const char *const ART_BRO_FLY[2][FLY_H] = {
    {
        "..............................",
        ".................bBBBBb.......",
        "...............bBBBBBBBBb.....",
        "..............bBBBBBBBBBBb....",
        "..............BBBBBBBBbBBB....",
        "..CC..........BSSSBBBBSSSB....",
        "..CCCCC......sSSSSSSSSSSSs....",
        "..cCCCCCCCC..sSEeSSSSEeSSs....",
        "...cCCCCCCCCC.SEESSSSEESS.....",
        "....ccCCCCCCC.SSSSssSSSSS.....",
        ".ffJJJJccCCCCnNSSSMMSSSS......",
        ".ffJJJJJJNNnNNnNWSSSSSW.......",
        ".........NnNNnNNWWNnNNnNNNSS..",
        "..ffjjjjjnNnNNnNNZnNNnNNNSSSS.",
        "..ffjjjjjjnNNnNNNZ............",
        "..............................",
        "..............................",
    },
    {
        "..............................",
        ".................bBBBBb.......",
        "...............bBBBBBBBBb.....",
        "..............bBBBBBBBBBBb....",
        "..............BBBBBBBBbBBB....",
        "..............BSSSBBBBSSSB....",
        "......CCCCC..sSSSSSSSSSSSs....",
        "...CCCCCCCCC.sSEeSSSSEeSSs....",
        "..CCCCCCCCCCC.SEESSSSEESS.....",
        "..cCCccCCCCCC.SSSSssSSSSS.....",
        "..ccfJJccCCCCnNSSSMMSSSS......",
        "...ffJJJJNNnNNnNWSSSSSW.......",
        ".........NnNNnNNWWNnNNnNNNSS..",
        "ffjjjjjjjnNnNNnNNZnNNnNNNSSSS.",
        "ffjjjjjjjjnNNnNNNZ............",
        "..............................",
        "..............................",
    },
};

static const char *const HERO_NAME[2] = { "Сестра", "Брат" };
static const char *const HERO_KEY[2] = { "flight_best_s", "flight_best_b" };

/* Для столкновений герой — два круга: голова и туловище. Кулак, ноги и плащ
 * не считаются, чтобы игра прощала мелкие касания. */
static const struct { float dx, dy, r; } HIT[2] = { { 14, -7, 17 }, { -10, 9, 9 } };

/* картинки героев: [кто][кадр]; живут в PSRAM и не освобождаются —
 * экран ещё рисуется во время анимации закрытия */
static lv_image_dsc_t *s_img[2][2], *s_img_big[2][2];   /* big — для экрана выбора */
static lv_obj_t *s_hero, *s_score, *s_banner;
static lv_obj_t *s_sel, *s_sel_img[2], *s_sel_best[2];
static lv_obj_t *s_star[STARS];
static float s_star_x[STARS], s_star_y[STARS], s_star_v[STARS];
static col_t s_col[COLS];
static lv_timer_t *s_tick;
static state_t s_state;
static float s_y, s_vy, s_speed, s_bob, s_spin, s_anim;
static int s_who, s_score_v, s_best[2];
static uint32_t s_over_at;

static float frand(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.0f;
}

static lv_obj_t *col_rect(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_radius(o, 16, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x3A2E8C), 0);
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(0x7D6BF2), 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_width(o, 3, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(0xB9AEFF), 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

/* Высота просвета и скорость растут вместе со счётом */
static float cur_gap(void)
{
    return fmaxf(GAP_MIN, GAP_START - s_score_v * 2.5f);
}

static void col_new(col_t *c, float x)
{
    c->x = x;
    c->gap_h = cur_gap();
    /* центр просвета — так, чтобы у HERO_X он целиком помещался в круг экрана */
    float lim = 105.0f - (c->gap_h - GAP_MIN) * 0.3f;
    c->gap_y = GU_C + frand(-lim, lim);
    c->scored = false;
}

static void col_draw(col_t *c)
{
    int x = (int)lroundf(c->x - COL_W / 2.0f);
    int top_h = (int)lroundf(c->gap_y - c->gap_h / 2);
    int bot_y = (int)lroundf(c->gap_y + c->gap_h / 2);
    /* колонны уходят за край экрана, скругления видны только у просвета */
    lv_obj_set_size(c->top, COL_W, top_h + 20);
    lv_obj_set_pos(c->top, x, -20);
    lv_obj_set_size(c->bot, COL_W, PIP_SCREEN_SIZE - bot_y + 20);
    lv_obj_set_pos(c->bot, x, bot_y);
}

static void hero_draw(void)
{
    lv_obj_set_pos(s_hero, (int)lroundf(HERO_X) - IMG_W / 2, (int)lroundf(s_y) - IMG_H / 2);
    /* взлетает — носом вверх, падает — носом вниз, врезался — кувыркается */
    float deg = s_state == ST_FALL ? s_spin : fmaxf(-14.0f, fminf(20.0f, s_vy * 0.04f));
    lv_image_set_rotation(s_hero, (int)lroundf(deg) * 10);
    const lv_image_dsc_t *src = s_img[s_who][(int)s_anim & 1];
    if (lv_image_get_src(s_hero) != src) lv_image_set_src(s_hero, src);
}

static void hero_mood(bool crashed)
{
    lv_obj_set_style_image_recolor(s_hero, lv_color_hex(0xFF453A), 0);
    lv_obj_set_style_image_recolor_opa(s_hero, crashed ? LV_OPA_40 : LV_OPA_TRANSP, 0);
}

static void reset_game(void)
{
    s_y = GU_C;
    s_vy = 0;
    s_speed = SPEED_START;
    s_score_v = 0;
    s_bob = 0;
    lv_label_set_text(s_score, "0");
    for (int i = 0; i < COLS; i++) {
        col_new(&s_col[i], PIP_SCREEN_SIZE + 60 + i * COL_GAP_X);
        col_draw(&s_col[i]);
    }
    hero_mood(false);
    hero_draw();
}

static void flap(void)
{
    s_vy = FLAP_V;
    pip_sound_tone(700, 25);
}

static void crash(void)
{
    s_state = ST_FALL;
    s_spin = 0;
    s_vy = fminf(s_vy, -150.0f);         /* маленький «отскок» перед падением */
    hero_mood(true);
    pip_sound_tone(300, 90);
    pip_sound_tone(180, 260);
}

static void game_over(void)
{
    s_state = ST_OVER;
    s_over_at = lv_tick_get();
    pip_pet_do(PIP_PET_GAME, NULL);      /* поиграли — питомец веселее */
    char buf[176];
    if (s_score_v > s_best[s_who]) {
        s_best[s_who] = s_score_v;
        pip_store_set(HERO_KEY[s_who], s_score_v);
        pip_sound_tone(660, 80);
        pip_sound_tone(880, 80);
        pip_sound_tone(1320, 160);
        snprintf(buf, sizeof(buf), "Новый рекорд!\n%s: %d\nКоснись — ещё раз\nСвайп — выбор",
                 HERO_NAME[s_who], s_score_v);
    } else {
        snprintf(buf, sizeof(buf), "Конец полёта\nСчёт %d, рекорд %d\nКоснись — ещё раз\nСвайп — выбор",
                 s_score_v, s_best[s_who]);
    }
    gu_banner_show(s_banner, buf);
    lv_obj_align(s_banner, LV_ALIGN_CENTER, 0, 0);
}

/* Экран выбора: кто летит и чей рекорд какой */
static void show_select(void)
{
    s_state = ST_SELECT;
    gu_banner_hide(s_banner);
    for (int i = 0; i < 2; i++) {
        lv_label_set_text_fmt(s_sel_best[i], "Рекорд: %d", s_best[i]);
        /* у кого рекорд больше — золотой */
        lv_obj_set_style_text_color(s_sel_best[i], lv_color_hex(s_best[i] > s_best[!i] ? 0xFFC83D : 0x9A9AB8), 0);
    }
    lv_obj_remove_flag(s_sel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_sel);
}

static void stars_move(float dt, float speed)
{
    for (int i = 0; i < STARS; i++) {
        s_star_x[i] -= speed * s_star_v[i] * dt;
        if (s_star_x[i] < -6) {
            s_star_x[i] += PIP_SCREEN_SIZE + 12;
            s_star_y[i] = frand(40, PIP_SCREEN_SIZE - 40);
        }
        gu_place(s_star[i], s_star_x[i], s_star_y[i], 4);
    }
}

static bool hits_col(const col_t *c)
{
    float l = c->x - COL_W / 2.0f, r = c->x + COL_W / 2.0f;
    float gt = c->gap_y - c->gap_h / 2, gb = c->gap_y + c->gap_h / 2;
    for (int i = 0; i < 2; i++) {
        float hx = HERO_X + HIT[i].dx, hy = s_y + HIT[i].dy, hr = HIT[i].r;
        /* ближайшая к центру круга точка каждого прямоугольника */
        float dx = fmaxf(l, fminf(hx, r)) - hx;
        if (hypotf(dx, fminf(hy, gt) - hy) < hr || hypotf(dx, fmaxf(hy, gb) - hy) < hr) return true;
    }
    return false;
}

static void tick(lv_timer_t *t)
{
    float dt = TICK_MS / 1000.0f;

    s_anim = fmodf(s_anim + dt * (s_vy < 0 ? 12.0f : 6.0f), 2.0f);   /* плащ и ноги */

    if (s_state == ST_SELECT) {
        s_bob = fmodf(s_bob + dt * 3.0f, 2 * (float)M_PI);
        for (int i = 0; i < 2; i++) {
            lv_obj_set_style_translate_y(s_sel_img[i], (int)lroundf(sinf(s_bob + i * 2) * 6), 0);
            const lv_image_dsc_t *src = s_img_big[i][(int)s_anim & 1];
            if (lv_image_get_src(s_sel_img[i]) != src) lv_image_set_src(s_sel_img[i], src);
        }
        return;
    }
    if (s_state == ST_READY || s_state == ST_OVER) {
        /* герой парит на месте и ждёт */
        stars_move(dt, 30);
        if (s_state == ST_READY) {
            s_bob += dt * 3.0f;
            s_y = GU_C + sinf(s_bob) * 10;
            s_vy = cosf(s_bob) * 60;
            hero_draw();
        }
        return;
    }

    s_vy = fminf(MAX_FALL, s_vy + GRAVITY * dt);
    s_y += s_vy * dt;

    if (s_state == ST_FALL) {             /* врезался — падает вниз за край */
        s_spin = fmodf(s_spin + 420.0f * dt, 360.0f);
        hero_draw();
        if (s_y > PIP_SCREEN_SIZE + IMG_W / 2) game_over();
        return;
    }

    stars_move(dt, s_speed);
    for (int i = 0; i < COLS; i++) {
        col_t *c = &s_col[i];
        c->x -= s_speed * dt;
        if (c->x < -COL_W) {
            /* ставим за самой дальней колонной */
            float far = 0;
            for (int j = 0; j < COLS; j++) far = fmaxf(far, s_col[j].x);
            col_new(c, far + COL_GAP_X);
        }
        col_draw(c);
        if (!c->scored && c->x + COL_W / 2.0f < HERO_X - HERO_R) {
            c->scored = true;
            s_score_v++;
            s_speed = fminf(SPEED_MAX, s_speed + 3.0f);
            lv_label_set_text_fmt(s_score, "%d", s_score_v);
            pip_sound_tone(990, 40);
            pip_sound_tone(1320, 60);
        }
    }
    hero_draw();

    if (hypotf(HERO_X - GU_C, s_y - GU_C) > EDGE_R - HERO_R) {
        crash();
        return;
    }
    for (int i = 0; i < COLS; i++) {
        if (hits_col(&s_col[i])) {
            crash();
            return;
        }
    }
}

static void start_game(void)
{
    gu_banner_hide(s_banner);
    s_state = ST_PLAY;
    reset_game();
    flap();
}

/* касание экрана выбора: левая половина — сестра, правая — брат */
static void pick_hero(void)
{
    float dx, dy;
    if (!gu_touch_point(&dx, &dy)) return;
    s_who = dx < 0 ? HERO_SIS : HERO_BRO;
    pip_sound_tone(990, 50);
    lv_obj_add_flag(s_sel, LV_OBJ_FLAG_HIDDEN);
    s_state = ST_READY;
    reset_game();
    char buf[128];
    snprintf(buf, sizeof(buf), "Летит %s\nТапай — взлетай!\nРекорд: %d",
             s_who == HERO_SIS ? "сестра" : "брат", s_best[s_who]);
    gu_banner_show(s_banner, buf);
    /* табличка внизу, чтобы был виден герой */
    lv_obj_align(s_banner, LV_ALIGN_CENTER, 0, 112);
}

static void touch_cb(lv_event_t *e)
{
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        if (s_state == ST_PLAY) flap();
        break;
    case LV_EVENT_CLICKED:
        /* вне игры — по отпусканию, чтобы свайп «назад» не начинал полёт */
        if (s_state == ST_SELECT) {
            pick_hero();
        } else if (s_state == ST_READY) {
            start_game();
        } else if (s_state == ST_OVER && lv_tick_elaps(s_over_at) > 700) {
            /* пауза, чтобы случайный тап сразу после проигрыша не начинал заново */
            start_game();
        }
        break;
    case LV_EVENT_GESTURE: {
        lv_indev_t *in = lv_indev_active();
        if (s_state == ST_SELECT) {
            gu_swipe_back(e, true);
        } else if ((s_state == ST_READY || s_state == ST_OVER) && in && (lv_indev_get_gesture_dir(in) & LV_DIR_HOR)) {
            lv_indev_wait_release(in);
            show_select();
        }
        break;
    }
    default:
        break;
    }
}

static lv_obj_t *hero_image(lv_obj_t *parent, const lv_image_dsc_t *src)
{
    lv_obj_t *im = lv_image_create(parent);
    lv_image_set_src(im, src);
    lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return im;
}

static void build_select(lv_obj_t *scr)
{
    s_sel = lv_obj_create(scr);
    lv_obj_remove_style_all(s_sel);
    lv_obj_set_size(s_sel, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_set_style_bg_color(s_sel, lv_color_hex(0x05050F), 0);
    lv_obj_set_style_bg_opa(s_sel, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_sel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = pip_label(s_sel, &pip_font_28, 0xB9AEFF, "Полёт");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *q = pip_label(s_sel, &pip_font_20, 0xC8C8E0, "Кто летит?");
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 80);
    for (int i = 0; i < 2; i++) {
        int cx = i == HERO_SIS ? -90 : 90;
        lv_obj_t *pad = gu_dot(s_sel, 150, i == HERO_SIS ? 0x3A2E52 : 0x1E3354);
        lv_obj_align(pad, LV_ALIGN_CENTER, cx, -20);
        s_sel_img[i] = hero_image(s_sel, s_img_big[i][0]);
        lv_obj_align(s_sel_img[i], LV_ALIGN_CENTER, cx, -20);
        lv_obj_t *n = pip_label(s_sel, &pip_font_28, 0xFFFFFF, HERO_NAME[i]);
        lv_obj_align(n, LV_ALIGN_CENTER, cx, 78);
        s_sel_best[i] = pip_label(s_sel, &pip_font_20, 0x9A9AB8, "");
        lv_obj_align(s_sel_best[i], LV_ALIGN_CENTER, cx, 110);
    }
    lv_obj_t *h = pip_label(s_sel, &pip_font_20, 0x7A7A98, "Коснись героя");
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -52);
}

static void flight_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x05050F), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    for (int i = 0; i < STARS; i++) {
        s_star[i] = gu_dot(scr, 4, i % 3 ? 0x3A3A55 : 0x8080A8);
        s_star_x[i] = frand(0, PIP_SCREEN_SIZE);
        s_star_y[i] = frand(40, PIP_SCREEN_SIZE - 40);
        s_star_v[i] = i % 3 ? 0.25f : 0.5f;   /* дальние звёзды медленнее */
    }
    for (int i = 0; i < COLS; i++) {
        s_col[i].top = col_rect(scr);
        s_col[i].bot = col_rect(scr);
    }
    s_score = pip_label(scr, &pip_font_44, 0x6A6A80, "0");
    lv_obj_align(s_score, LV_ALIGN_TOP_MID, 0, 34);

    for (int i = 0; i < 2; i++) {
        const char *const (*art)[FLY_H] = i == HERO_SIS ? ART_SIS_FLY : ART_BRO_FLY;
        for (int k = 0; k < 2; k++) {
            if (!s_img[i][k]) s_img[i][k] = img_from_rows(art[k], FLY_W, FLY_H, FLY_SCALE, FLY_OL);
            if (!s_img_big[i][k]) s_img_big[i][k] = img_from_rows(art[k], FLY_W, FLY_H, 4, 3);
        }
    }
    s_hero = hero_image(scr, s_img[HERO_SIS][0]);

    s_banner = gu_banner(scr);
    gu_touch_layer(scr, touch_cb);

    for (int i = 0; i < 2; i++) s_best[i] = (int)pip_store_get(HERO_KEY[i], 0);
    s_who = HERO_SIS;
    build_select(scr);
    show_select();
    reset_game();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void flight_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

extern const lv_image_dsc_t icon_flight;

static bool flight_back(void)
{
    if (s_state == ST_SELECT) return false;
    show_select();
    return true;
}

const pip_app_t flight_app = {
    .name = "Полёт",
    .icon = LV_SYMBOL_UP,
    .color = 0x5E5CE6,
    .image = &icon_flight,
    .create = flight_create,
    .destroy = flight_destroy,
    .on_back = flight_back,
};
