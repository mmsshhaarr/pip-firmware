/*
 * Игра «Лабиринт»: наклоняйте часы, чтобы докатить шарик до лунки.
 * Каждый уровень — новый случайный лабиринт, с каждым уровнем больше клеток.
 */
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "esp_random.h"
#include "pip_os.h"

#define AREA       300            /* сторона квадрата с лабиринтом (вписан в круг) */
#define MAX_N      12
#define MAX_WALLS  (2 * (MAX_N + 1) * MAX_N)
#define TICK_MS    20

enum { W_N = 1, W_E = 2, W_S = 4, W_W = 8 };

typedef struct { float x1, y1, x2, y2; } rectf_t;

static uint8_t s_cells[MAX_N][MAX_N];
static int s_n;                  /* клеток по стороне */
static float s_cell;
static rectf_t s_walls[MAX_WALLS];
static int s_wall_count;

static lv_obj_t *s_board, *s_ball, *s_hole, *s_title, *s_timer_lbl;
static lv_timer_t *s_tick;
static int s_level = 1;
static float s_bx, s_by, s_vx, s_vy, s_r;
static float s_hx, s_hy;
static float s_ref[3];
static bool s_have_ref;
static uint32_t s_level_start;
static uint32_t s_pause_until;

/* ---------- генерация: «рекурсивный откат» без рекурсии ---------- */
static void generate(int n)
{
    s_n = n;
    memset(s_cells, W_N | W_E | W_S | W_W, sizeof(s_cells));
    static uint8_t visited[MAX_N][MAX_N];
    static int16_t stack[MAX_N * MAX_N];
    memset(visited, 0, sizeof(visited));
    int sp = 0;
    stack[sp++] = 0;
    visited[0][0] = 1;
    while (sp) {
        int cur = stack[sp - 1], r = cur / n, c = cur % n;
        int opts[4], k = 0;
        if (r > 0 && !visited[r - 1][c]) opts[k++] = 0;
        if (c < n - 1 && !visited[r][c + 1]) opts[k++] = 1;
        if (r < n - 1 && !visited[r + 1][c]) opts[k++] = 2;
        if (c > 0 && !visited[r][c - 1]) opts[k++] = 3;
        if (!k) {
            sp--;
            continue;
        }
        int d = opts[esp_random() % k];
        int nr = r + (d == 2) - (d == 0), nc = c + (d == 1) - (d == 3);
        static const uint8_t wall[4] = {W_N, W_E, W_S, W_W}, opp[4] = {W_S, W_W, W_N, W_E};
        s_cells[r][c] &= ~wall[d];
        s_cells[nr][nc] &= ~opp[d];
        visited[nr][nc] = 1;
        stack[sp++] = nr * n + nc;
    }
}

/* ---------- стены: собираем соседние отрезки в длинные прямоугольники ---------- */
static void add_wall(float x1, float y1, float x2, float y2)
{
    if (s_wall_count < MAX_WALLS) s_walls[s_wall_count++] = (rectf_t){x1, y1, x2, y2};
}

static void build_walls(float t)
{
    s_wall_count = 0;
    float h = t / 2;
    for (int r = 0; r <= s_n; r++) {           /* горизонтальные линии */
        int c = 0;
        while (c < s_n) {
            bool wall = (r < s_n) ? (s_cells[r][c] & W_N) : (s_cells[r - 1][c] & W_S);
            if (!wall) {
                c++;
                continue;
            }
            int start = c;
            while (c < s_n && ((r < s_n) ? (s_cells[r][c] & W_N) : (s_cells[r - 1][c] & W_S))) c++;
            add_wall(start * s_cell - h, r * s_cell - h, c * s_cell + h, r * s_cell + h);
        }
    }
    for (int c = 0; c <= s_n; c++) {           /* вертикальные линии */
        int r = 0;
        while (r < s_n) {
            bool wall = (c < s_n) ? (s_cells[r][c] & W_W) : (s_cells[r][c - 1] & W_E);
            if (!wall) {
                r++;
                continue;
            }
            int start = r;
            while (r < s_n && ((c < s_n) ? (s_cells[r][c] & W_W) : (s_cells[r][c - 1] & W_E))) r++;
            add_wall(c * s_cell - h, start * s_cell - h, c * s_cell + h, r * s_cell + h);
        }
    }
}

static void draw_level(void)
{
    lv_obj_clean(s_board);
    int n = 4 + s_level;
    if (n > MAX_N) n = MAX_N;
    s_cell = (float)AREA / n;
    generate(n);
    float t = fmaxf(4.0f, s_cell / 7.0f);
    build_walls(t);
    for (int i = 0; i < s_wall_count; i++) {
        lv_obj_t *w = lv_obj_create(s_board);
        lv_obj_remove_style_all(w);
        lv_obj_set_style_bg_opa(w, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(w, lv_color_hex(0x5AA9FF), 0);
        lv_obj_set_style_radius(w, (int)(t / 2), 0);
        lv_obj_set_pos(w, (int)s_walls[i].x1, (int)s_walls[i].y1);
        lv_obj_set_size(w, (int)(s_walls[i].x2 - s_walls[i].x1), (int)(s_walls[i].y2 - s_walls[i].y1));
        lv_obj_remove_flag(w, LV_OBJ_FLAG_CLICKABLE);
    }
    /* лунка — в правой нижней клетке */
    s_hx = (n - 0.5f) * s_cell;
    s_hy = (n - 0.5f) * s_cell;
    int hr = (int)(s_cell * 0.36f);
    s_hole = lv_obj_create(s_board);
    lv_obj_remove_style_all(s_hole);
    lv_obj_set_size(s_hole, hr * 2, hr * 2);
    lv_obj_set_style_radius(s_hole, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_hole, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_hole, lv_color_hex(0x101010), 0);
    lv_obj_set_style_border_color(s_hole, lv_color_hex(0x34C759), 0);
    lv_obj_set_style_border_width(s_hole, 3, 0);
    lv_obj_set_pos(s_hole, (int)s_hx - hr, (int)s_hy - hr);
    /* шарик — в левой верхней */
    s_r = s_cell * 0.28f;
    s_bx = s_by = s_cell * 0.5f;
    s_vx = s_vy = 0;
    s_ball = lv_obj_create(s_board);
    lv_obj_remove_style_all(s_ball);
    lv_obj_set_size(s_ball, (int)(s_r * 2), (int)(s_r * 2));
    lv_obj_set_style_radius(s_ball, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_ball, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_ball, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_style_bg_grad_color(s_ball, lv_color_hex(0x8E8E93), 0);
    lv_obj_set_style_bg_grad_dir(s_ball, LV_GRAD_DIR_VER, 0);
    lv_label_set_text_fmt(s_title, "Уровень %d", s_level);
    s_level_start = lv_tick_get();
}

/* ---------- физика ---------- */
static bool hits(float x, float y, const rectf_t *w)
{
    /* ближайшая к центру шарика точка прямоугольника */
    float cx = fmaxf(w->x1, fminf(x, w->x2));
    float cy = fmaxf(w->y1, fminf(y, w->y2));
    float dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy < s_r * s_r;
}

static bool collides(float x, float y)
{
    if (x - s_r < 0 || y - s_r < 0 || x + s_r > AREA || y + s_r > AREA) return true;
    for (int i = 0; i < s_wall_count; i++) {
        if (hits(x, y, &s_walls[i])) return true;
    }
    return false;
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    lv_label_set_text_fmt(s_timer_lbl, "%lu с", (unsigned long)((now - s_level_start) / 1000));
    if (now < s_pause_until) return;
    if (s_pause_until) {
        s_pause_until = 0;
        s_level++;
        draw_level();
        return;
    }

    float a[3], w[3];
    if (!pip_imu_read(a, w)) return;
    if (!s_have_ref) {                 /* «ровно» — то положение, в котором начали */
        memcpy(s_ref, a, sizeof(s_ref));
        s_have_ref = true;
    }
    /* Оси датчика: X — к верхнему краю экрана, Y — к левому.
     * Шарик катится вниз по склону: вправо — по +Y, вниз — по +X. */
    float gx = (a[1] - s_ref[1]) * 1400.0f;
    float gy = (a[0] - s_ref[0]) * 1400.0f;
    float dt = TICK_MS / 1000.0f;
    s_vx = (s_vx + gx * dt) * 0.985f;
    s_vy = (s_vy + gy * dt) * 0.985f;
    float maxv = s_cell * 12;          /* не быстрее, чем проскочить стену за кадр */
    s_vx = fmaxf(-maxv, fminf(maxv, s_vx));
    s_vy = fmaxf(-maxv, fminf(maxv, s_vy));

    /* двигаемся по осям отдельно, маленькими шагами */
    for (int step = 0; step < 4; step++) {
        float nx = s_bx + s_vx * dt / 4;
        if (collides(nx, s_by)) s_vx = -s_vx * 0.35f;
        else s_bx = nx;
        float ny = s_by + s_vy * dt / 4;
        if (collides(s_bx, ny)) s_vy = -s_vy * 0.35f;
        else s_by = ny;
    }
    lv_obj_set_pos(s_ball, (int)(s_bx - s_r), (int)(s_by - s_r));

    float dx = s_bx - s_hx, dy = s_by - s_hy;
    if (dx * dx + dy * dy < (s_cell * 0.22f) * (s_cell * 0.22f)) {
        lv_label_set_text_fmt(s_title, "Отлично! " LV_SYMBOL_OK);
        lv_obj_set_style_bg_color(s_ball, lv_color_hex(0x34C759), 0);
        s_pause_until = now + 1500;
    }
}

static void recenter_cb(lv_event_t *e)
{
    s_have_ref = false;
    pip_toast("Новое «ровное» положение");
}

static void maze_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    s_title = pip_label(scr, &pip_font_28, 0xFFFFFF, "");
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 22);
    lv_obj_add_flag(s_title, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_title, recenter_cb, LV_EVENT_CLICKED, NULL);
    s_timer_lbl = pip_label(scr, &pip_font_20, 0x9A9AA0, "");
    lv_obj_align(s_timer_lbl, LV_ALIGN_BOTTOM_MID, 0, -40);

    s_board = lv_obj_create(scr);
    lv_obj_remove_style_all(s_board);
    lv_obj_set_size(s_board, AREA, AREA);
    lv_obj_center(s_board);
    lv_obj_remove_flag(s_board, LV_OBJ_FLAG_SCROLLABLE);

    s_level = 1;
    s_have_ref = false;
    s_pause_until = 0;
    draw_level();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void maze_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

const pip_app_t maze_app = {
    .name = "Лабиринт",
    .icon = PIP_SYMBOL_DOT_CIRCLE,
    .color = 0xE0A100,
    .create = maze_create,
    .destroy = maze_destroy,
};
