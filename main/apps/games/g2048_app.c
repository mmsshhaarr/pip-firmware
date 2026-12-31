/*
 * «2048» для круглого экрана: смахивай — все плитки едут в одну сторону,
 * одинаковые складываются. Собери 2048, а потом играй дальше.
 *
 * Поле 4×4 целиком вписано в круг (углы не обрезаны). Сверху счёт, снизу рекорд,
 * слева отмена хода, справа меню. Партия сохраняется сама — её можно продолжить
 * даже после перезагрузки. Правила — в g2048_logic.h.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_random.h"
#include "game_util.h"
#include "g2048_logic.h"

LV_FONT_DECLARE(pip_font_num20);
LV_FONT_DECLARE(pip_font_num25);
LV_FONT_DECLARE(pip_font_num34);
LV_FONT_DECLARE(pip_font_num42);

#define TILE        78
#define GAP         8
#define TILE_R      24
#define BOARD       (G48_N * TILE + (G48_N + 1) * GAP)   /* 352 */
#define BOARD_R     40
#define BOARD_POS   ((PIP_SCREEN_SIZE - BOARD) / 2)
#define SIDE_X      29              /* центр боковых кнопок от края экрана */
#define SIDE_D      44
#define SIDE_HIT    64              /* боковая полоса, где засчитывается касание кнопки */

#define TICK_MS     15
#define SLIDE_MS    100
#define POP_MS      150
#define NUDGE_MS    140
#define DELTA_MS    900
#define OVER_WAIT   900             /* дать рассмотреть поле перед табличкой */
#define SAVE_IDLE   2500            /* записать партию, когда ходы прекратились */
#define AWAKE_MS    120000          /* столько думаем над ходом, прежде чем экран гаснет */

#define SWIPE_TAP   14              /* меньше — это касание, а не свайп */
#define SWIPE_FIRE  26              /* ход делается сразу, не дожидаясь отпускания */
#define SWIPE_FORCE 48              /* по диагонали ждём дольше, чтобы не ошибиться */

#define WIN_EXP     11              /* 2048 */
#define BONUS_EXP   9               /* за каждую новую плитку от 512 — ещё одна отмена */
#define UNDO_START  3
#define UNDO_MAX    9
#define CONFETTI    28

/* ---------- Партия и статистика (хранятся одним блоком в NVS) ---------- */
#define SAVE_KEY    "g2048"
#define SAVE_VER    1

typedef struct {
    uint8_t  cell[G48_CELLS];
    uint32_t score;
} snap_t;

typedef struct {
    uint32_t version;
    snap_t   now;
    snap_t   hist[UNDO_MAX];        /* прошлые поля, последнее — в конце */
    uint32_t moves;                 /* ходов в этой партии */
    uint32_t best;
    uint32_t games, wins, moves_all;
    uint8_t  hist_n;
    uint8_t  undos;                 /* сколько отмен осталось */
    uint8_t  top;                   /* старшая плитка партии (отмена её не уменьшает) */
    uint8_t  best_top;              /* старшая плитка за всё время */
    uint8_t  won, record, muted, helped;
} save_t;

static save_t s;
static bool s_dirty;
static uint32_t s_dirty_at;

/* ---------- Экран ---------- */
typedef enum { V_NONE, V_MENU, V_CONFIRM, V_STATS, V_HELP, V_WIN, V_OVER } view_t;
typedef enum { AN_NONE, AN_SLIDE, AN_POP, AN_NUDGE } anim_t;
enum { FX_NONE, FX_MERGE, FX_SPAWN };

static lv_obj_t *s_scr, *s_board, *s_score, *s_delta, *s_best, *s_undo, *s_undo_n, *s_overlay;
static lv_timer_t *s_tick;
static view_t s_view;

static anim_t s_anim;
static uint32_t s_anim_at;
static float s_k;                   /* доля анимации 0..1 */
static g48_move_t s_mv;
static uint8_t s_fx[G48_CELLS];
static g48_dir_t s_nudge_dir;

static bool s_delta_on;
static uint32_t s_delta_at;
static uint32_t s_view_at;          /* когда показать s_next */
static view_t s_next;

static bool s_touch;
static lv_point_t s_from;
static uint32_t s_touch_at;

typedef struct { lv_obj_t *o; float x, y, vx, vy; } bit_t;
static bit_t s_bits[CONFETTI];
static bool s_bits_on;
static uint32_t s_bits_at;

static void view_show(view_t v);

/* ---------- Вид плиток ---------- */
typedef struct { uint32_t hi, lo, text; } skin_t;

/* От холодных к горячим; 2048 — золото, дальше — фиолетовые */
static const skin_t k_skin[G48_MAX_EXP + 1] = {
    [1]  = {0x4B566E, 0x3C465B, 0xE8EDF7},
    [2]  = {0x4A6FA5, 0x3A5988, 0xFFFFFF},
    [3]  = {0x3D8BFF, 0x2368DC, 0xFFFFFF},
    [4]  = {0x18B4D8, 0x0B8DB0, 0xFFFFFF},
    [5]  = {0x1FC79A, 0x0E9C77, 0xFFFFFF},
    [6]  = {0x8BD43B, 0x68AE22, 0x17260A},
    [7]  = {0xFFD84A, 0xEDB91C, 0x3A2A00},
    [8]  = {0xFFB13B, 0xF08E12, 0x3A2000},
    [9]  = {0xFF8347, 0xEA5D1E, 0xFFFFFF},
    [10] = {0xFF5470, 0xDD2B4C, 0xFFFFFF},
    [11] = {0xFFF0A8, 0xFFBE1A, 0x4A2E00},
    [12] = {0xE465E8, 0xB636C4, 0xFFFFFF},
    [13] = {0xA66BFF, 0x7A3CE8, 0xFFFFFF},
    [14] = {0x7D7BFF, 0x4F49E0, 0xFFFFFF},
    [15] = {0x58E1FF, 0x1C9BE8, 0x04263A},
    [16] = {0xFFFFFF, 0xC9D3E6, 0x1B2233},
    [17] = {0xFFFFFF, 0xFFD6E4, 0x8A1240},
};
static const char *const k_text[G48_MAX_EXP + 1] = {
    "", "2", "4", "8", "16", "32", "64", "128", "256", "512", "1024", "2048", "4096", "8192",
    "16384", "32768", "65536", "131072",
};

static const lv_font_t *tile_font(int exp)
{
    if (exp <= 6) return &pip_font_num42;
    if (exp <= 9) return &pip_font_num34;
    if (exp <= 13) return &pip_font_num25;
    return &pip_font_num20;
}

/* Левый верхний угол клетки относительно поля */
static int cell_x(int i) { return GAP + (i % G48_N) * (TILE + GAP); }
static int cell_y(int i) { return GAP + (i / G48_N) * (TILE + GAP); }

static void draw_tile(lv_layer_t *layer, const lv_area_t *board, float x, float y, int exp, float scale)
{
    int d = (int)lroundf(TILE * scale);
    if (d < 6) return;
    int x1 = board->x1 + (int)lroundf(x) + (TILE - d) / 2;
    int y1 = board->y1 + (int)lroundf(y) + (TILE - d) / 2;
    lv_area_t a = {x1, y1, x1 + d - 1, y1 + d - 1};
    const skin_t *k = &k_skin[exp];

    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.radius = (int)(TILE_R * scale);
    r.bg_opa = LV_OPA_COVER;
    r.bg_grad.dir = LV_GRAD_DIR_VER;
    r.bg_grad.stops_count = 2;
    r.bg_grad.stops[0] = (lv_grad_stop_t){.color = lv_color_hex(k->hi), .opa = LV_OPA_COVER, .frac = 0};
    r.bg_grad.stops[1] = (lv_grad_stop_t){.color = lv_color_hex(k->lo), .opa = LV_OPA_COVER, .frac = 255};
    if (exp >= WIN_EXP) {           /* 2048 и старше — со светлым ободком */
        r.border_width = 3;
        r.border_color = lv_color_white();
        r.border_opa = LV_OPA_70;
    }
    lv_draw_rect(layer, &r, &a);
    if (scale < 0.75f) return;      /* плитка ещё растёт — цифра не поместится */

    const lv_font_t *f = tile_font(exp);
    int h = lv_font_get_line_height(f);
    lv_draw_label_dsc_t l;
    lv_draw_label_dsc_init(&l);
    l.font = f;
    l.color = lv_color_hex(k->text);
    l.text = k_text[exp];           /* строки статические — живут до конца отрисовки */
    l.align = LV_TEXT_ALIGN_CENTER;
    if (exp == G48_MAX_EXP) l.letter_space = -2;
    int ty = y1 + (d - h) / 2;
    lv_area_t t = {x1 - 6, ty, x1 + d + 5, ty + h - 1};
    lv_draw_label(layer, &l, &t);
}

static float fx_scale(int fx)
{
    if (s_anim != AN_POP || fx == FX_NONE) return 1.0f;
    if (fx == FX_MERGE) return 1.0f + 0.13f * sinf(s_k * (float)M_PI);
    float q = 1.0f - s_k;
    return 1.0f - q * q * q;
}

static float slide_ease(void)
{
    float q = 1.0f - s_k;
    return 1.0f - q * q;
}

static void slide_pos(const g48_slide_t *t, float k, float *x, float *y)
{
    *x = cell_x(t->from) + (cell_x(t->to) - cell_x(t->from)) * k;
    *y = cell_y(t->from) + (cell_y(t->to) - cell_y(t->from)) * k;
}

static void board_draw_cb(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t b;
    lv_obj_get_coords(lv_event_get_target_obj(e), &b);

    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_opa = LV_OPA_COVER;
    r.bg_color = lv_color_hex(0x14161D);
    r.radius = BOARD_R;
    lv_draw_rect(layer, &r, &b);
    r.bg_color = lv_color_hex(0x21242E);
    r.radius = TILE_R;
    for (int i = 0; i < G48_CELLS; i++) {
        lv_area_t a = {b.x1 + cell_x(i), b.y1 + cell_y(i), 0, 0};
        a.x2 = a.x1 + TILE - 1;
        a.y2 = a.y1 + TILE - 1;
        lv_draw_rect(layer, &r, &a);
    }

    if (s_anim == AN_SLIDE) {
        float k = slide_ease();
        /* стоящие — первыми: приезжающие ложатся сверху */
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < s_mv.count; i++) {
                const g48_slide_t *t = &s_mv.slide[i];
                if ((t->from != t->to) != (pass == 1)) continue;
                float x, y;
                slide_pos(t, k, &x, &y);
                draw_tile(layer, &b, x, y, t->exp, 1.0f);
            }
        }
        return;
    }
    float ox = 0, oy = 0;
    if (s_anim == AN_NUDGE) {       /* хода нет: поле «упёрлось» */
        float o = 6.0f * sinf(s_k * (float)M_PI);
        if (s_nudge_dir == G48_LEFT) ox = -o;
        else if (s_nudge_dir == G48_RIGHT) ox = o;
        else if (s_nudge_dir == G48_UP) oy = -o;
        else oy = o;
    }
    for (int i = 0; i < G48_CELLS; i++)
        if (s.now.cell[i]) draw_tile(layer, &b, cell_x(i) + ox, cell_y(i) + oy, s.now.cell[i], fx_scale(s_fx[i]));
}

/* Перерисовать прямоугольник поля (координаты поля, с запасом на «подпрыгивание») */
static void dirty(float x1, float y1, float x2, float y2)
{
    lv_area_t b;
    lv_obj_get_coords(s_board, &b);
    lv_area_t a = {b.x1 + (int)x1 - 6, b.y1 + (int)y1 - 6, b.x1 + (int)x2 + TILE + 6, b.y1 + (int)y2 + TILE + 6};
    lv_obj_invalidate_area(s_board, &a);
}

/* ---------- Звук ---------- */
static void tone(int hz, int ms)
{
    if (!s.muted) pip_sound_tone(hz, ms);
}

static void merge_sound(int exp)
{
    /* чем крупнее плитка, тем выше нота (пентатоника — всегда звучит складно) */
    static const uint16_t hz[] = {262, 294, 330, 392, 440, 523, 587, 659, 784, 880, 1047, 1175, 1319};
    int i = exp - 2, n = sizeof(hz) / sizeof(hz[0]);
    tone(hz[i < 0 ? 0 : i >= n ? n - 1 : i], 55);
}

/* ---------- Сохранение ---------- */
static void save_now(void)
{
    if (!s_dirty) return;
    s_dirty = false;
    pip_store_set_blob(SAVE_KEY, &s, sizeof(s));
}

static void mark_dirty(void)
{
    s_dirty = true;
    s_dirty_at = lv_tick_get();
}

static bool cells_ok(const uint8_t *c)
{
    bool any = false;
    for (int i = 0; i < G48_CELLS; i++) {
        if (c[i] > G48_MAX_EXP) return false;
        any |= c[i] != 0;
    }
    return any;
}

static bool load(void)
{
    if (!pip_store_get_blob(SAVE_KEY, &s, sizeof(s)) || s.version != SAVE_VER ||
        s.hist_n > UNDO_MAX || s.undos > UNDO_MAX || s.best_top > G48_MAX_EXP || !cells_ok(s.now.cell)) {
        memset(&s, 0, sizeof(s));
        s.version = SAVE_VER;
        return false;
    }
    for (int i = 0; i < s.hist_n; i++)
        if (!cells_ok(s.hist[i].cell)) s.hist_n = 0;
    return true;
}

/* ---------- Надписи ---------- */
static void refresh_labels(void)
{
    lv_label_set_text_fmt(s_score, "%u", (unsigned)s.now.score);
    lv_label_set_text_fmt(s_best, s.record ? "Рекорд!" : "Рекорд %u", (unsigned)s.best);
    lv_obj_set_style_text_color(s_best, lv_color_hex(s.record ? 0xFFC93C : 0x7C8294), 0);
    lv_label_set_text_fmt(s_undo_n, "%d", s.undos);
    bool can = s.undos && s.hist_n;
    lv_obj_set_style_opa(s_undo, can ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_obj_set_style_opa(s_undo_n, can ? LV_OPA_COVER : LV_OPA_40, 0);
}

static void show_delta(uint32_t gained)
{
    lv_label_set_text_fmt(s_delta, "+%u", (unsigned)gained);
    lv_obj_update_layout(s_score);
    lv_obj_align_to(s_delta, s_score, LV_ALIGN_OUT_RIGHT_MID, 8, 0);
    lv_obj_set_style_text_opa(s_delta, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_delta, LV_OBJ_FLAG_HIDDEN);
    s_delta_on = true;
    s_delta_at = lv_tick_get();
}

static void hide_delta(void)
{
    s_delta_on = false;
    lv_obj_add_flag(s_delta, LV_OBJ_FLAG_HIDDEN);
}

/* ---------- Ход игры ---------- */
static void anim_start(anim_t a)
{
    s_anim = a;
    s_anim_at = lv_tick_get();
    s_k = 0;
}

/* Оборвать анимацию: поле сразу в конечном положении */
static void anim_finish(void)
{
    if (s_anim == AN_NONE) return;
    s_anim = AN_NONE;
    memset(s_fx, 0, sizeof(s_fx));
    lv_obj_invalidate(s_board);
}

static void schedule(view_t v, uint32_t ms)
{
    s_next = v;
    s_view_at = lv_tick_get() + ms;
}

static void new_game(void)
{
    anim_finish();
    memset(&s.now, 0, sizeof(s.now));
    s.hist_n = 0;
    s.moves = 0;
    s.undos = UNDO_START;
    s.won = 0;
    s.record = 0;
    memset(s_fx, 0, sizeof(s_fx));
    for (int i = 0; i < 2; i++) {
        int at = g48_spawn(s.now.cell, esp_random(), esp_random());
        s_fx[at] = FX_SPAWN;
    }
    s.top = g48_top(s.now.cell);
    s.games++;
    s_next = V_NONE;
    anim_start(AN_POP);
    lv_obj_invalidate(s_board);
    hide_delta();
    refresh_labels();
    mark_dirty();
    tone(520, 50);
    tone(780, 70);
}

static void do_move(g48_dir_t d)
{
    if (s_next != V_NONE) return;   /* партия решена, ждём табличку */
    anim_finish();                  /* быстрые свайпы не ждут прошлую анимацию */
    snap_t before = s.now;
    if (!g48_move(s.now.cell, d, &s_mv)) {
        s_nudge_dir = d;
        anim_start(AN_NUDGE);
        return;
    }
    if (s.hist_n == UNDO_MAX) {
        memmove(&s.hist[0], &s.hist[1], sizeof(s.hist[0]) * (UNDO_MAX - 1));
        s.hist_n--;
    }
    s.hist[s.hist_n++] = before;
    s.moves++;
    s.moves_all++;
    s.now.score += s_mv.gained;

    for (int i = 0; i < G48_CELLS; i++) s_fx[i] = s_mv.merged[i] ? FX_MERGE : FX_NONE;
    int at = g48_spawn(s.now.cell, esp_random(), esp_random());
    if (at >= 0) s_fx[at] = FX_SPAWN;
    anim_start(AN_SLIDE);

    if (s_mv.top) merge_sound(s_mv.top);
    if (s_mv.top > s.top) {
        s.top = s_mv.top;
        if (s.top >= BONUS_EXP && s.undos < UNDO_MAX) s.undos++;
    }
    if (s.top > s.best_top) s.best_top = s.top;
    if (s.now.score > s.best) {
        if (s.best && !s.record) {  /* в самой первой партии рекордом не хвастаемся */
            s.record = 1;
            tone(1047, 60);
            tone(1319, 90);
        }
        s.best = s.now.score;
    }
    refresh_labels();
    if (s_mv.gained) show_delta(s_mv.gained);
    mark_dirty();

    if (!s.won && s.top >= WIN_EXP) {
        s.won = 1;
        s.wins++;
        schedule(V_WIN, SLIDE_MS + POP_MS + 350);
    } else if (!g48_can_move(s.now.cell)) {
        schedule(V_OVER, OVER_WAIT);
    }
}

static void undo(void)
{
    if (s_next != V_NONE) return;
    if (!s.hist_n) {
        pip_toast("Отменять пока нечего");
        return;
    }
    if (!s.undos) {
        pip_toast("Отмены кончились. Новая даётся за 512, 1024, 2048…");
        return;
    }
    anim_finish();
    s.undos--;
    s.now = s.hist[--s.hist_n];
    lv_obj_invalidate(s_board);
    hide_delta();
    refresh_labels();
    mark_dirty();
    tone(440, 40);
    tone(330, 60);
}

/* ---------- Таблички: меню, итоги, справка ---------- */
static void confetti_stop(void)
{
    s_bits_on = false;              /* сами кусочки удалятся вместе с табличкой */
}

static void view_hide(void)
{
    confetti_stop();
    if (s_overlay) {
        lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(s_overlay);   /* нас могла вызвать кнопка этой же таблички */
        s_overlay = NULL;
    }
    s_view = V_NONE;
}

/* Вернуться к партии. Если 2048 собрали последним возможным ходом — сразу к итогам. */
static void resume(void)
{
    view_hide();
    if (!g48_can_move(s.now.cell)) schedule(V_OVER, OVER_WAIT);
}

static void go_resume_cb(lv_event_t *e) { resume(); }
static void go_view_cb(lv_event_t *e) { view_show((view_t)(uintptr_t)lv_event_get_user_data(e)); }
static void go_exit_cb(lv_event_t *e) { pip_app_close(); }

static void go_new_cb(lv_event_t *e)
{
    view_hide();
    new_game();
}

static void go_undo_cb(lv_event_t *e)
{
    view_hide();
    undo();
}

static void go_restart_cb(lv_event_t *e)
{
    if (s.moves) view_show(V_CONFIRM);
    else go_new_cb(e);
}

static void go_mute_cb(lv_event_t *e)
{
    s.muted = !s.muted;
    mark_dirty();
    lv_label_set_text(lv_obj_get_child(lv_event_get_target_obj(e), 0),
                      s.muted ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX);
    tone(780, 60);
}

static lv_obj_t *pill(uint32_t color, const char *text, lv_event_cb_t cb, view_t arg)
{
    lv_obj_t *b = lv_button_create(s_overlay);
    lv_obj_set_size(b, 250, 60);
    lv_obj_set_style_radius(b, 30, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)(uintptr_t)arg);
    lv_obj_center(pip_label(b, &pip_font_28, 0xFFFFFF, text));
    return b;
}

static lv_obj_t *text(const lv_font_t *font, uint32_t color, const char *str)
{
    lv_obj_t *l = pip_label(s_overlay, font, color, str);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(l, 5, 0);
    return l;
}

static void confetti_start(void)
{
    for (int i = 0; i < CONFETTI; i++) {
        bit_t *b = &s_bits[i];
        b->o = gu_dot(s_overlay, 8 + (int)(esp_random() % 6), k_skin[3 + i % 8].hi);
        lv_obj_add_flag(b->o, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_set_style_radius(b->o, 3, 0);
        float a = -(float)M_PI / 2 + ((int)(esp_random() % 200) - 100) / 100.0f * 1.3f;
        float v = 260 + esp_random() % 260;
        b->x = GU_C;
        b->y = GU_C - 60;
        b->vx = cosf(a) * v;
        b->vy = sinf(a) * v;
        gu_place(b->o, b->x, b->y, 10);
    }
    s_bits_on = true;
    s_bits_at = lv_tick_get();
}

static void confetti_tick(void)
{
    float dt = lv_tick_elaps(s_bits_at) / 1000.0f;
    if (dt > 0.06f) dt = 0.06f;
    s_bits_at = lv_tick_get();
    bool any = false;
    for (int i = 0; i < CONFETTI; i++) {
        bit_t *b = &s_bits[i];
        if (b->y > PIP_SCREEN_SIZE + 10) continue;
        any = true;
        b->vy += 520 * dt;
        b->x += b->vx * dt;
        b->y += b->vy * dt;
        gu_place(b->o, b->x, b->y, 10);
    }
    if (!any) confetti_stop();
}

static void view_show(view_t v)
{
    view_hide();
    hide_delta();
    s_view = v;
    save_now();

    s_overlay = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_overlay);
    lv_obj_set_size(s_overlay, PIP_SCREEN_SIZE, PIP_SCREEN_SIZE);
    lv_obj_set_style_bg_color(s_overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_overlay, v == V_OVER || v == V_WIN ? 218 : 235, 0);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_CLICKABLE);      /* касания не проходят к полю */
    lv_obj_remove_flag(s_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(s_overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_overlay, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_overlay, 12, 0);

    char buf[160];
    switch (v) {
    case V_MENU: {
        pill(0x2368DC, "Продолжить", go_resume_cb, V_NONE);
        pill(0x333847, "Новая игра", go_restart_cb, V_NONE);
        pill(0x333847, "Выйти", go_exit_cb, V_NONE);
        lv_obj_t *row = lv_obj_create(s_overlay);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 250, 68);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        static const struct { const char *sym; view_t v; } k[] = {
            {LV_SYMBOL_VOLUME_MAX, V_NONE}, {LV_SYMBOL_LIST, V_STATS}, {PIP_SYMBOL_INFO, V_HELP},
        };
        for (int i = 0; i < 3; i++) {
            const char *sym = i == 0 && s.muted ? LV_SYMBOL_MUTE : k[i].sym;
            lv_obj_t *b = pip_round_button(row, 68, 0x333847, sym, &pip_font_28);
            lv_obj_add_event_cb(b, i ? go_view_cb : go_mute_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)k[i].v);
        }
        break;
    }
    case V_CONFIRM:
        text(&pip_font_28, 0xFFFFFF, "Начать заново?");
        text(&pip_font_20, 0xA8AEBF, "Текущая партия пропадёт,\nрекорд останется");
        pill(0xC2324A, "Начать", go_new_cb, V_NONE);
        pill(0x333847, "Отмена", go_view_cb, V_MENU);
        break;
    case V_STATS:
        text(&pip_font_28, 0xFFFFFF, "Статистика");
        snprintf(buf, sizeof(buf), "Рекорд: %u\nЛучшая плитка: %s\nПартий: %u\nСобрано 2048: %u\nХодов всего: %u\nХодов сейчас: %u",
                 (unsigned)s.best, s.best_top ? k_text[s.best_top] : "—", (unsigned)s.games,
                 (unsigned)s.wins, (unsigned)s.moves_all, (unsigned)s.moves);
        text(&pip_font_20, 0xD5DAE6, buf);
        pill(0x333847, "Назад", go_view_cb, V_MENU);
        break;
    case V_HELP:
        text(&pip_font_28, 0xFFFFFF, "Как играть");
        text(&pip_font_20, 0xD5DAE6,
             "Смахивай в любую сторону —\nплитки поедут туда все вместе.\n"
             "Одинаковые складываются.\nСобери плитку 2048!\n\n"
             "Слева — отмена хода, справа — меню.\nПартия сохраняется сама.");
        pill(0x2368DC, "Понятно", go_resume_cb, V_NONE);
        s.helped = 1;
        mark_dirty();
        break;
    case V_WIN:
        text(&pip_font_44, 0xFFD24A, "2048!");
        snprintf(buf, sizeof(buf), "Получилось! Ходов: %u", (unsigned)s.moves);
        text(&pip_font_20, 0xFFFFFF, buf);
        pill(0x2368DC, "Играть дальше", go_resume_cb, V_NONE);
        pill(0x333847, "Новая игра", go_new_cb, V_NONE);
        confetti_start();
        pip_pet_do(PIP_PET_GAME, NULL);
        tone(523, 90);
        tone(659, 90);
        tone(784, 90);
        tone(1047, 260);
        break;
    case V_OVER:
        text(&pip_font_28, s.record ? 0xFFD24A : 0xFFFFFF, s.record ? "Новый рекорд!" : "Ходов больше нет");
        snprintf(buf, sizeof(buf), "%u", (unsigned)s.now.score);
        text(&pip_font_44, 0xFFFFFF, buf);
        snprintf(buf, sizeof(buf), "Плитка %s, ходов %u", k_text[s.top], (unsigned)s.moves);
        text(&pip_font_20, 0xA8AEBF, buf);
        pill(0x2368DC, "Новая игра", go_new_cb, V_NONE);
        if (s.undos && s.hist_n) {
            snprintf(buf, sizeof(buf), "Отменить (%d)", s.undos);
            pill(0x333847, buf, go_undo_cb, V_NONE);
        }
        break;
    default:
        break;
    }
}

/* ---------- Такт ---------- */
static void anim_tick(void)
{
    static const uint16_t dur[] = {[AN_NONE] = 1, [AN_SLIDE] = SLIDE_MS, [AN_POP] = POP_MS, [AN_NUDGE] = NUDGE_MS};
    float before = slide_ease();
    uint32_t t = lv_tick_elaps(s_anim_at);
    s_k = fminf(1.0f, (float)t / dur[s_anim]);

    if (s_anim == AN_SLIDE) {
        /* перерисовать только путь каждой едущей плитки */
        float now = slide_ease();
        for (int i = 0; i < s_mv.count; i++) {
            const g48_slide_t *m = &s_mv.slide[i];
            if (m->from == m->to) continue;
            float x0, y0, x1, y1;
            slide_pos(m, before, &x0, &y0);
            slide_pos(m, now, &x1, &y1);
            dirty(fminf(x0, x1), fminf(y0, y1), fmaxf(x0, x1), fmaxf(y0, y1));
        }
    } else if (s_anim == AN_POP) {
        for (int i = 0; i < G48_CELLS; i++)
            if (s_fx[i]) dirty(cell_x(i), cell_y(i), cell_x(i), cell_y(i));
    } else {
        lv_obj_invalidate(s_board);
    }

    if (s_k < 1.0f) return;
    if (s_anim == AN_SLIDE) {
        anim_start(AN_POP);
    } else {
        s_anim = AN_NONE;
        memset(s_fx, 0, sizeof(s_fx));
    }
}

static void tick(lv_timer_t *t)
{
    if (s_anim != AN_NONE) anim_tick();
    if (s_bits_on) confetti_tick();
    if (s_delta_on) {
        uint32_t d = lv_tick_elaps(s_delta_at);
        if (d >= DELTA_MS) hide_delta();
        else if (d > DELTA_MS / 2)
            lv_obj_set_style_text_opa(s_delta, (lv_opa_t)(255 * (DELTA_MS - d) / (DELTA_MS / 2)), 0);
    }
    if (s_next != V_NONE && s_view == V_NONE && (int32_t)(lv_tick_get() - s_view_at) >= 0) {
        view_t v = s_next;
        s_next = V_NONE;
        if (v == V_OVER) {
            pip_pet_do(PIP_PET_GAME, NULL);
            tone(392, 120);
            tone(330, 120);
            tone(262, 280);
        }
        view_show(v);
    }
    if (s_dirty && lv_tick_elaps(s_dirty_at) > SAVE_IDLE) save_now();
    /* Думать над ходом можно долго, но забытые часы батарею не съедят */
    pip_keep_awake(lv_display_get_inactive_time(NULL) < AWAKE_MS);
}

/* ---------- Касания ---------- */
static bool swipe_dir(int dx, int dy, int need, g48_dir_t *d)
{
    int ax = LV_ABS(dx), ay = LV_ABS(dy);
    int major = LV_MAX(ax, ay), minor = LV_MIN(ax, ay);
    if (major < need) return false;
    if (major * 10 < minor * 14 && major < SWIPE_FORCE) return false;   /* почти диагональ */
    *d = ax >= ay ? (dx < 0 ? G48_LEFT : G48_RIGHT) : (dy < 0 ? G48_UP : G48_DOWN);
    return true;
}

static void tap(const lv_point_t *p)
{
    if (LV_ABS(p->y - PIP_CENTER) > 80) return;
    if (p->x < SIDE_HIT) undo();
    else if (p->x > PIP_SCREEN_SIZE - SIDE_HIT && s_next == V_NONE) view_show(V_MENU);
}

static void touch_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED &&
        code != LV_EVENT_PRESS_LOST) return;
    lv_indev_t *in = lv_indev_active();
    if (!in) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    g48_dir_t d;

    if (code == LV_EVENT_PRESSED) {
        s_touch = s_view == V_NONE && pip_screen_is_on();   /* касание, что будит экран, — не ход */
        s_from = p;
        s_touch_at = lv_tick_get();
    } else if (code == LV_EVENT_PRESS_LOST) {
        s_touch = false;
    } else if (s_touch) {
        int dx = p.x - s_from.x, dy = p.y - s_from.y;
        bool up = code == LV_EVENT_RELEASED;
        if (swipe_dir(dx, dy, up ? SWIPE_TAP : SWIPE_FIRE, &d)) {
            s_touch = false;        /* одно касание — один ход */
            do_move(d);
        } else if (up) {
            s_touch = false;
            if (LV_MAX(LV_ABS(dx), LV_ABS(dy)) < SWIPE_TAP && lv_tick_elaps(s_touch_at) < 800) tap(&p);
        }
    }
}

/* ---------- Приложение ---------- */
static lv_obj_t *side_button(lv_obj_t *scr, int x, const char *sym)
{
    lv_obj_t *b = gu_dot(scr, SIDE_D, 0x262A35);
    gu_place(b, x, GU_C, SIDE_D);
    lv_obj_center(pip_label(b, &pip_font_20, 0xFFFFFF, sym));
    return b;
}

static void g2048_create(lv_obj_t *scr)
{
    s_scr = scr;
    s_overlay = NULL;
    s_view = s_next = V_NONE;
    s_anim = AN_NONE;
    s_touch = s_delta_on = s_bits_on = s_dirty = false;
    memset(s_fx, 0, sizeof(s_fx));
    bool resumed = load();

    s_board = lv_obj_create(scr);
    lv_obj_remove_style_all(s_board);
    lv_obj_set_size(s_board, BOARD, BOARD);
    lv_obj_set_pos(s_board, BOARD_POS, BOARD_POS);
    lv_obj_remove_flag(s_board, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_board, board_draw_cb, LV_EVENT_DRAW_MAIN, NULL);

    s_score = pip_label(scr, &pip_font_num34, 0xFFFFFF, "0");
    lv_obj_align(s_score, LV_ALIGN_TOP_MID, 0, 21);
    s_delta = pip_label(scr, &pip_font_20, 0x4ADE9B, "");
    s_best = pip_label(scr, &pip_font_20, 0x7C8294, "");
    lv_obj_align(s_best, LV_ALIGN_BOTTOM_MID, 0, -25);
    s_undo = side_button(scr, SIDE_X, PIP_SYMBOL_UNDO);
    s_undo_n = pip_label(scr, &pip_font_20, 0xA8AEBF, "");
    lv_obj_align(s_undo_n, LV_ALIGN_CENTER, SIDE_X - PIP_CENTER, 36);
    side_button(scr, PIP_SCREEN_SIZE - SIDE_X, LV_SYMBOL_BARS);
    gu_touch_layer(scr, touch_cb);

    if (resumed) {
        hide_delta();
        refresh_labels();
        if (!g48_can_move(s.now.cell)) schedule(V_OVER, OVER_WAIT);
    } else {
        new_game();
    }
    if (!s.helped) view_show(V_HELP);
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void g2048_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    save_now();
    pip_keep_awake(false);
}

/* «Назад»: из таблички — к партии, из партии — на домашний экран (она сохранится) */
static bool g2048_back(void)
{
    if (s_view == V_NONE || s_view == V_OVER) return false;
    if (s_view == V_CONFIRM || s_view == V_STATS) view_show(V_MENU);
    else resume();
    return true;
}

extern const lv_image_dsc_t icon_g2048;

const pip_app_t g2048_app = {
    .name = "2048",
    .icon = "2048",
    .icon_font = &pip_font_num25,
    .color = 0xE08A00,
    .image = &icon_g2048,
    .create = g2048_create,
    .destroy = g2048_destroy,
    .on_back = g2048_back,
};
