/*
 * Игра «Лабиринт»: наклоняйте часы, чтобы докатить шарик до лунки.
 * Каждый уровень — новый случайный лабиринт, с каждым уровнем больше клеток
 * и больше ложных лунок-ловушек (красные): попал в ловушку — шарик
 * возвращается на старт. Ловушки стоят только в тупиковых ветках, поэтому
 * уровень всегда проходим.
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
#define MAX_TRAPS  12
#define GRAVITY    3200.0f        /* пикселей/с² на 1 g наклона (было 1400 — медленно) */
#define SUBSTEPS   6

enum { W_N = 1, W_E = 2, W_S = 4, W_W = 8 };

typedef struct { float x1, y1, x2, y2; } rectf_t;

static uint8_t s_cells[MAX_N][MAX_N];
static int s_n;                  /* клеток по стороне */
static float s_cell;
static rectf_t s_walls[MAX_WALLS];
static int s_wall_count;

static lv_obj_t *s_board, *s_ball, *s_hole, *s_title, *s_timer_lbl;
static float s_trap_x[MAX_TRAPS], s_trap_y[MAX_TRAPS];
static int s_traps;
static uint32_t s_respawn_at;     /* после ловушки: когда вернуть шарик на старт */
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

/* ---------- ловушки: только вне пути от старта до лунки ---------- */
static void place_traps(int want)
{
    int n = s_n;
    static int16_t prev[MAX_N * MAX_N], queue[MAX_N * MAX_N];
    static uint8_t on_path[MAX_N * MAX_N];
    memset(prev, -1, sizeof(prev));
    memset(on_path, 0, sizeof(on_path));
    int qh = 0, qt = 0;
    queue[qt++] = 0;
    prev[0] = 0;
    static const uint8_t wall[4] = {W_N, W_E, W_S, W_W};
    while (qh < qt) {                      /* поиск в ширину от старта */
        int cur = queue[qh++], r = cur / n, c = cur % n;
        for (int d = 0; d < 4; d++) {
            if (s_cells[r][c] & wall[d]) continue;
            int nr = r + (d == 2) - (d == 0), nc = c + (d == 1) - (d == 3);
            int nx = nr * n + nc;
            if (prev[nx] != -1) continue;
            prev[nx] = cur;
            queue[qt++] = nx;
        }
    }
    for (int cur = n * n - 1; ; cur = prev[cur]) {
        on_path[cur] = 1;
        if (cur == 0) break;
    }
    /* кандидаты — клетки вне пути; сначала соседи пути (чтобы ловушки были «на дороге») */
    static int16_t cand[MAX_N * MAX_N];
    int nc_ = 0;
    for (int pass = 0; pass < 2; pass++) {
        int start = nc_;
        for (int i = 0; i < n * n; i++) {
            if (on_path[i]) continue;
            bool near = on_path[prev[i]];
            if ((pass == 0) != near) continue;
            cand[nc_++] = i;
        }
        for (int i = nc_ - 1; i > start; i--) {   /* перемешать внутри группы */
            int j = start + esp_random() % (i - start + 1);
            int16_t t = cand[i]; cand[i] = cand[j]; cand[j] = t;
        }
    }
    s_traps = 0;
    for (int i = 0; i < nc_ && s_traps < want && s_traps < MAX_TRAPS; i++) {
        s_trap_x[s_traps] = (cand[i] % n + 0.5f) * s_cell;
        s_trap_y[s_traps] = (cand[i] / n + 0.5f) * s_cell;
        s_traps++;
    }
}

static lv_obj_t *make_hole(float x, float y, int hr, uint32_t ring)
{
    lv_obj_t *o = lv_obj_create(s_board);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, hr * 2, hr * 2);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x101010), 0);
    lv_obj_set_style_border_color(o, lv_color_hex(ring), 0);
    lv_obj_set_style_border_width(o, 3, 0);
    lv_obj_set_pos(o, (int)x - hr, (int)y - hr);
    return o;
}

static void ball_to_start(void)
{
    s_bx = s_by = s_cell * 0.5f;
    s_vx = s_vy = 0;
    lv_obj_set_size(s_ball, (int)(s_r * 2), (int)(s_r * 2));
    lv_obj_set_style_bg_color(s_ball, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_pos(s_ball, (int)(s_bx - s_r), (int)(s_by - s_r));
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
    /* лунка — в правой нижней клетке, ловушки — в тупиках */
    s_hx = (n - 0.5f) * s_cell;
    s_hy = (n - 0.5f) * s_cell;
    int hr = (int)(s_cell * 0.36f);
    s_hole = make_hole(s_hx, s_hy, hr, 0x34C759);
    int want = s_level < MAX_TRAPS ? s_level : MAX_TRAPS;   /* уровень 1 — 1 ловушка, 2 — 2 … */
    place_traps(want);
    for (int i = 0; i < s_traps; i++) make_hole(s_trap_x[i], s_trap_y[i], hr, 0xFF453A);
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
    s_respawn_at = 0;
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
    if (s_respawn_at) {                 /* упали в ловушку — ждём и на старт */
        if (now < s_respawn_at) return;
        s_respawn_at = 0;
        lv_label_set_text_fmt(s_title, "Уровень %d", s_level);
        ball_to_start();
        return;
    }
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
    float gx = (a[1] - s_ref[1]) * GRAVITY;
    float gy = (a[0] - s_ref[0]) * GRAVITY;
    float dt = TICK_MS / 1000.0f;
    s_vx = (s_vx + gx * dt) * 0.993f;
    s_vy = (s_vy + gy * dt) * 0.993f;
    /* за один подшаг шарик сдвигается не больше чем на 1/6 клетки — стены не «проскакивает» */
    float maxv = s_cell * 1000.0f / TICK_MS;
    s_vx = fmaxf(-maxv, fminf(maxv, s_vx));
    s_vy = fmaxf(-maxv, fminf(maxv, s_vy));

    /* двигаемся по осям отдельно, маленькими шагами */
    for (int step = 0; step < SUBSTEPS; step++) {
        float nx = s_bx + s_vx * dt / SUBSTEPS;
        if (collides(nx, s_by)) s_vx = -s_vx * 0.35f;
        else s_bx = nx;
        float ny = s_by + s_vy * dt / SUBSTEPS;
        if (collides(s_bx, ny)) s_vy = -s_vy * 0.35f;
        else s_by = ny;
    }
    lv_obj_set_pos(s_ball, (int)(s_bx - s_r), (int)(s_by - s_r));

    float cap = (s_cell * 0.22f) * (s_cell * 0.22f);
    for (int i = 0; i < s_traps; i++) {
        float tx = s_bx - s_trap_x[i], ty = s_by - s_trap_y[i];
        if (tx * tx + ty * ty < cap) {
            /* шарик «проваливается»: уменьшается и краснеет */
            lv_obj_set_size(s_ball, (int)s_r, (int)s_r);
            lv_obj_set_pos(s_ball, (int)(s_trap_x[i] - s_r / 2), (int)(s_trap_y[i] - s_r / 2));
            lv_obj_set_style_bg_color(s_ball, lv_color_hex(0xFF453A), 0);
            lv_label_set_text(s_title, "Ловушка! На старт");
            s_respawn_at = now + 1000;
            return;
        }
    }

    float dx = s_bx - s_hx, dy = s_by - s_hy;
    if (dx * dx + dy * dy < cap) {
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

extern const lv_image_dsc_t icon_maze;

const pip_app_t maze_app = {
    .name = "Лабиринт",
    .icon = PIP_SYMBOL_DOT_CIRCLE,
    .color = 0xE0A100,
    .image = &icon_maze,
    .create = maze_create,
    .destroy = maze_destroy,
};
