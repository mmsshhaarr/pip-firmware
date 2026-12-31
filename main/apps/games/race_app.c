/*
 * «Гонки»: гонки с видом сверху на круглом экране.
 *
 * Камера едет за машиной и поворачивается вместе с ней: машина всегда смотрит
 * вверх, а трасса крутится вокруг. Газ жмётся сам.
 *
 * Управление (по умолчанию — наклоном):
 *   наклон влево/вправо — руль; наклон на себя — тормоз;
 *   коснись экрана — нитро (заряды внизу, синие баллоны на трассе их пополняют).
 * Без гироскопа (или если так выбрано): палец слева/справа — руль,
 * касание посередине — нитро. Держи палец в меню — сменить управление.
 *
 * Четыре трассы: «Летнее кольцо», «Осенний лес», «Каньон-восьмёрка»,
 * «Зимний перевал». Три круга, три соперника. Победа открывает следующую
 * трассу; после победы на последней соперники становятся быстрее.
 *
 * Картинка рисуется вручную в один кадровый буфер (холст LVGL): трасса
 * хранится картой клеток 4×4 мира, каждый кадр экран заполняется блоками
 * 2×2 пикселя через поворот координат, поверх — машины и эффекты.
 */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "game_util.h"

#define TICK_MS      25
#define SCR          PIP_SCREEN_SIZE
#define WORLD        1800                /* мир 1800×1800 */
#define ORIGIN       100.0f              /* отступ трассы от края мира */
#define CELL_SH      2                   /* клетка 4×4 */
#define MAP_W        (WORLD >> CELL_SH)
#define SPACING      8.0f                /* шаг точек осевой линии */
#define MAX_S        1400
#define ROAD_HW      46.0f               /* полуширина дороги */
#define KERB_W       7.0f
#define STAMP_R      96.0f
#define VIEW_K       1.15f               /* единиц мира на пиксель экрана */
#define ANCHOR_Y     (GU_C + 78)         /* где на экране стоит машина */
#define N_CARS       4
#define N_TRACKS     4
#define LAPS         3
#define CAR_L        28.0f
#define CAR_W        15.0f
#define CAR_R        11.0f
#define N_PICK       6
#define N_PART       40
#define NITRO_MAX    3
#define NITRO_TIME   1.6f
#define V_MAX        250.0f
#define V_GRASS      105.0f
#define V_NITRO      125.0f
#define ACCEL        210.0f
#define BRAKE        320.0f
#define TURN         2.9f

typedef enum { ST_MENU, ST_COUNT, ST_RACE, ST_DONE, ST_RESULT } state_t;

/* Типы клеток карты */
enum {
    T_G1, T_G2, T_DET, T_ROAD, T_R2, T_LINE, T_KR, T_KW, T_CA, T_CB,
    T_TO, T_TI, T_WALL, T_OIL, T_COUNT
};

typedef struct {
    const char *name;
    const char *oil_name;            /* «масло» / «лёд» */
    int n;
    const int8_t (*pt)[2];           /* опорные точки в сетке 0..100 */
    uint32_t pal[T_COUNT];
    int oil;                          /* сколько луж */
} track_t;

typedef struct {
    float x, y, a, vx, vy;
    float power;                     /* множитель макс. скорости */
    float nitro_t, steer, lane, lane_t, wrong_t, stuck_t;
    int nitro, idx, lap, place;
    bool done, player;
    uint32_t body, stripe;
    float lap_start, best_lap, finish_t;
} car_t;

typedef struct { float x, y, respawn; int idx; float off; bool on; } pick_t;
typedef struct { float x, y, vx, vy, t, life; uint16_t col; bool on; } part_t;

/* ---------- трассы ---------- */

static const int8_t TR0[][2] = {
    {50, 16}, {68, 16}, {84, 28}, {86, 52}, {72, 68}, {54, 64},
    {40, 80}, {22, 76}, {14, 54}, {20, 30}, {34, 17},
};
static const int8_t TR1[][2] = {
    {28, 12}, {44, 14}, {55, 26}, {70, 13}, {87, 20}, {86, 44}, {70, 51},
    {85, 64}, {82, 87}, {58, 86}, {46, 66}, {31, 81}, {13, 72}, {18, 46}, {12, 26},
};
static const int8_t TR2[][2] = {
    {50, 50}, {68, 66}, {82, 67}, {90, 50}, {82, 33}, {68, 34},
    {50, 50}, {32, 66}, {18, 67}, {10, 50}, {18, 33}, {32, 34},
};
static const int8_t TR3[][2] = {
    {24, 12}, {37, 10}, {50, 22}, {62, 10}, {86, 12}, {90, 32}, {76, 40}, {89, 52},
    {88, 78}, {70, 90}, {55, 78}, {61, 60}, {45, 50}, {30, 62}, {40, 79}, {22, 90},
    {10, 72}, {18, 50}, {10, 30},
};

static const track_t TRACKS[N_TRACKS] = {
    { "Летнее кольцо", "масло", sizeof(TR0) / 2, TR0,
      { 0x3F8F3A, 0x47993F, 0xF2D65A, 0x4A4D52, 0x54575C, 0xE8E8E8, 0xD6302B, 0xF2F2F2,
        0xF5F5F5, 0x1A1A1A, 0x1F5E2A, 0x2E7D36, 0x14301A, 0x141418 }, 0 },
    { "Осенний лес", "масло", sizeof(TR1) / 2, TR1,
      { 0x857A30, 0x8F8436, 0xC0532A, 0x4A4D52, 0x54575C, 0xE8E8E8, 0xD6302B, 0xF2F2F2,
        0xF5F5F5, 0x1A1A1A, 0xA84A1C, 0xD9772B, 0x3E2A14, 0x141418 }, 2 },
    { "Каньон-восьмёрка", "масло", sizeof(TR2) / 2, TR2,
      { 0xD9B26F, 0xCFA765, 0xA9835A, 0x5B4F47, 0x655850, 0xF0E6D2, 0xD6302B, 0xF2F2F2,
        0xF5F5F5, 0x1A1A1A, 0x8C6A4A, 0xAB8865, 0x6B4A30, 0x17130F }, 3 },
    { "Зимний перевал", "лёд", sizeof(TR3) / 2, TR3,
      { 0xE4ECF4, 0xD9E3EE, 0xB4C4D6, 0x3E4752, 0x48515C, 0xFFFFFF, 0x2A6FD6, 0xF2F2F2,
        0xF5F5F5, 0x1A1A1A, 0x1E4A3A, 0x2F6B52, 0x8C9CAC, 0xA8DDF5 }, 4 },
};

static const uint32_t CAR_BODY[N_CARS] = { 0xFFD60A, 0xFF453A, 0x0A84FF, 0x30D158 };
static const uint32_t CAR_STRIPE[N_CARS] = { 0x1A1A1A, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF };

/* ---------- состояние ---------- */

static uint16_t *s_fb;               /* кадр 466×466 RGB565 (PSRAM, живёт всегда) */
static uint8_t *s_map;               /* карта клеток (PSRAM, живёт всегда) */
static float *s_sx, *s_sy;           /* осевая линия (PSRAM, живёт всегда) */
static int s_n, s_baked = -1, s_stride;
static uint32_t s_pal32[T_COUNT + 1];
static uint16_t s_pal16[T_COUNT + 1];
static uint8_t s_row0[SCR / 2], s_row1[SCR / 2];

static lv_obj_t *s_canvas, *s_pos, *s_lap, *s_time, *s_msg, *s_count, *s_banner;
static lv_obj_t *s_nitro_pill[NITRO_MAX], *s_speed_arc, *s_arrow_l, *s_arrow_r;
static lv_obj_t *s_title, *s_sub, *s_hint;
static lv_timer_t *s_tick;

static state_t s_state;
static car_t s_car[N_CARS];
static pick_t s_pick[N_PICK];
static part_t s_part[N_PART];
static int s_track, s_open, s_lvl, s_finished;
static bool s_tilt, s_pressing;
static float s_tilt0[2], s_touch_dx, s_touch_dy;
static float s_cam_x, s_cam_y, s_cam_a, s_shake, s_t, s_count_t, s_done_t;
static uint32_t s_last_ms, s_msg_until;
static int s_last_count;

/* ---------- мелочи ---------- */

static float frand(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.0f;
}

static uint32_t hash2(uint32_t x, uint32_t y)
{
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static uint16_t rgb565(uint32_t c)
{
    return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void show_msg(const char *text, uint32_t color, uint32_t ms)
{
    lv_label_set_text(s_msg, text);
    lv_obj_set_style_text_color(s_msg, lv_color_hex(color), 0);
    show(s_msg, true);
    s_msg_until = lv_tick_get() + ms;
}

static void fmt_time(char *buf, size_t n, float t)
{
    if (t <= 0) {
        snprintf(buf, n, "--:--");
        return;
    }
    int ds = (int)(t * 10 + 0.5f);
    snprintf(buf, n, "%d:%02d.%d", ds / 600, (ds / 10) % 60, ds % 10);
}

static int wrap_i(int i)
{
    i %= s_n;
    return i < 0 ? i + s_n : i;
}

static uint8_t cell_at(float x, float y)
{
    int cx = (int)x >> CELL_SH, cy = (int)y >> CELL_SH;
    if (x < 0 || y < 0 || cx >= MAP_W || cy >= MAP_W) return T_WALL;
    return s_map[cy * MAP_W + cx];
}

static bool solid(uint8_t t) { return t == T_TO || t == T_TI || t == T_WALL; }
static bool grassy(uint8_t t) { return t == T_G1 || t == T_G2 || t == T_DET; }

/* ---------- построение трассы ---------- */

static bool alloc_buffers(void)
{
    if (!s_fb) {
        s_fb = heap_caps_calloc(1, SCR * SCR * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_map = heap_caps_malloc(MAP_W * MAP_W, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_sx = heap_caps_malloc(MAX_S * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_sy = heap_caps_malloc(MAX_S * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    return s_fb && s_map && s_sx && s_sy;
}

/* Осевая линия: сплайн Катмулла — Рома через опорные точки, затем равный шаг */
static void build_centerline(const track_t *tr)
{
    int m = tr->n;
    float px = 0, py = 0, acc = 0;
    bool first = true;
    s_n = 0;
    for (int i = 0; i < m && s_n < MAX_S; i++) {
        const int8_t *p0 = tr->pt[(i + m - 1) % m], *p1 = tr->pt[i];
        const int8_t *p2 = tr->pt[(i + 1) % m], *p3 = tr->pt[(i + 2) % m];
        for (int k = 0; k < 64 && s_n < MAX_S; k++) {
            float t = k / 64.0f, t2 = t * t, t3 = t2 * t;
            float x = 0.5f * ((2 * p1[0]) + (-p0[0] + p2[0]) * t +
                              (2 * p0[0] - 5 * p1[0] + 4 * p2[0] - p3[0]) * t2 +
                              (-p0[0] + 3 * p1[0] - 3 * p2[0] + p3[0]) * t3) * 16.0f + ORIGIN;
            float y = 0.5f * ((2 * p1[1]) + (-p0[1] + p2[1]) * t +
                              (2 * p0[1] - 5 * p1[1] + 4 * p2[1] - p3[1]) * t2 +
                              (-p0[1] + 3 * p1[1] - 3 * p2[1] + p3[1]) * t3) * 16.0f + ORIGIN;
            if (first) {
                s_sx[s_n] = x;
                s_sy[s_n++] = y;
                first = false;
            } else {
                float seg = hypotf(x - px, y - py);
                acc += seg;
                while (acc >= SPACING && s_n < MAX_S) {
                    float f = 1.0f - (acc - SPACING) / seg;
                    s_sx[s_n] = px + (x - px) * f;
                    s_sy[s_n++] = py + (y - py) * f;
                    acc -= SPACING;
                }
            }
            px = x;
            py = y;
        }
    }
}

static void bake(int ti)
{
    const track_t *tr = &TRACKS[ti];
    build_centerline(tr);

    uint8_t *dist = heap_caps_malloc(MAP_W * MAP_W, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint16_t *near = heap_caps_malloc(MAP_W * MAP_W * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!dist || !near) {
        free(dist);
        free(near);
        memset(s_map, T_G1, MAP_W * MAP_W);
        s_baked = ti;
        return;
    }
    memset(dist, 255, MAP_W * MAP_W);
    const int rc = (int)(STAMP_R / 4) + 1;
    for (int i = 0; i < s_n; i++) {
        int ccx = (int)s_sx[i] >> CELL_SH, ccy = (int)s_sy[i] >> CELL_SH;
        for (int cy = ccy - rc; cy <= ccy + rc; cy++) {
            if (cy < 0 || cy >= MAP_W) continue;
            float wy = cy * 4 + 2 - s_sy[i];
            for (int cx = ccx - rc; cx <= ccx + rc; cx++) {
                if (cx < 0 || cx >= MAP_W) continue;
                float wx = cx * 4 + 2 - s_sx[i];
                float d = sqrtf(wx * wx + wy * wy);
                if (d >= STAMP_R) continue;
                int k = cy * MAP_W + cx;
                if (d < dist[k]) {
                    dist[k] = (uint8_t)d;
                    near[k] = (uint16_t)i;
                }
            }
        }
    }

    for (int cy = 0; cy < MAP_W; cy++) {
        for (int cx = 0; cx < MAP_W; cx++) {
            int k = cy * MAP_W + cx;
            int d = dist[k], i = near[k];
            uint32_t h = hash2(cx, cy);
            uint8_t t;
            if (cx < 2 || cy < 2 || cx >= MAP_W - 2 || cy >= MAP_W - 2) t = T_WALL;
            else if (d < ROAD_HW) {
                if (i <= 1 || i >= s_n - 1) t = ((cx >> 1) + (cy >> 1)) & 1 ? T_CA : T_CB;
                else if (d <= 2 && (i / 3) % 2) t = T_LINE;
                else t = h % 7 == 0 ? T_R2 : T_ROAD;
            } else if (d < ROAD_HW + KERB_W) {
                t = (i / 3) % 2 ? T_KR : T_KW;
            } else {
                t = hash2(cx >> 3, cy >> 3) % 3 == 0 ? T_G2 : T_G1;
                if (h % 41 == 0) t = T_DET;
            }
            s_map[k] = t;
        }
    }

    /* деревья (в пустыне — камни, зимой — ели): на сетке с разбросом */
    for (int gy = 0; gy < WORLD / 56; gy++) {
        for (int gx = 0; gx < WORLD / 56; gx++) {
            uint32_t h = hash2(gx * 7 + ti * 131, gy * 13 + 5);
            if (h % 100 >= 55) continue;
            float tx = gx * 56 + 8 + (h >> 8) % 40, ty = gy * 56 + 8 + (h >> 16) % 40;
            float r = 11 + (h >> 4) % 9;
            int ccx = (int)tx >> CELL_SH, ccy = (int)ty >> CELL_SH;
            if (ccx < 0 || ccy < 0 || ccx >= MAP_W || ccy >= MAP_W) continue;
            if (dist[ccy * MAP_W + ccx] != 255) continue;
            int rr = (int)(r / 4) + 1;
            for (int cy = ccy - rr; cy <= ccy + rr; cy++) {
                for (int cx = ccx - rr; cx <= ccx + rr; cx++) {
                    if (cx < 2 || cy < 2 || cx >= MAP_W - 2 || cy >= MAP_W - 2) continue;
                    float dx = cx * 4 + 2 - tx, dy = cy * 4 + 2 - ty;
                    float d = sqrtf(dx * dx + dy * dy);
                    if (d > r) continue;
                    float di = sqrtf((dx + r * 0.25f) * (dx + r * 0.25f) + (dy + r * 0.25f) * (dy + r * 0.25f));
                    s_map[cy * MAP_W + cx] = di < r * 0.5f ? T_TI : T_TO;
                }
            }
        }
    }

    /* лужи масла / льда на дороге */
    for (int o = 0; o < tr->oil; o++) {
        int i = wrap_i(s_n / 5 + o * s_n * 4 / (5 * tr->oil) + (int)(hash2(o, ti) % 12));
        int j = wrap_i(i + 1);
        float tx = s_sx[j] - s_sx[i], ty = s_sy[j] - s_sy[i], l = hypotf(tx, ty);
        float off = ((int)(hash2(ti, o) % 3) - 1) * ROAD_HW * 0.45f;
        float ox = s_sx[i] - ty / l * off, oy = s_sy[i] + tx / l * off;
        for (int b = 0; b < 3; b++) {
            float bx = ox + (b - 1) * tx / l * 9, by = oy + (b - 1) * ty / l * 9, r = 10 - (b == 1 ? 0 : 3);
            int ccx = (int)bx >> CELL_SH, ccy = (int)by >> CELL_SH;
            for (int cy = ccy - 4; cy <= ccy + 4; cy++)
                for (int cx = ccx - 4; cx <= ccx + 4; cx++) {
                    if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_W) continue;
                    float dx = cx * 4 + 2 - bx, dy = cy * 4 + 2 - by;
                    uint8_t *m = &s_map[cy * MAP_W + cx];
                    if (dx * dx + dy * dy < r * r && (*m == T_ROAD || *m == T_R2 || *m == T_LINE)) *m = T_OIL;
                }
        }
    }
    free(dist);
    free(near);

    for (int t = 0; t < T_COUNT; t++) {
        s_pal16[t] = rgb565(tr->pal[t]);
        s_pal32[t] = s_pal16[t] | ((uint32_t)s_pal16[t] << 16);
    }
    s_baked = ti;
}

/* ---------- рисование ---------- */

static void calc_rows(void)
{
    for (int by = 0; by < SCR / 2; by++) {
        float dy = by * 2 + 1 - GU_C;
        float hc = sqrtf(fmaxf(0, GU_C * GU_C - dy * dy));
        int x0 = (int)floorf((GU_C - hc) / 2), x1 = (int)ceilf((GU_C + hc) / 2);
        s_row0[by] = (uint8_t)(x0 < 0 ? 0 : x0);
        s_row1[by] = (uint8_t)(x1 > SCR / 2 ? SCR / 2 : x1);
    }
}

/* Заполнить круг: мир под камерой (k — масштаб, ax/ay — точка камеры на экране) */
static void render_world(float cam_x, float cam_y, float cam_a, float k, float ax, float ay, bool dim)
{
    const int st = s_stride / 2;
    float c = cosf(cam_a), sn = sinf(cam_a);
    int32_t du = (int32_t)(2 * k * c * 65536), dv = (int32_t)(2 * k * sn * 65536);
    uint32_t pal[T_COUNT + 1];
    for (int t = 0; t < T_COUNT; t++) pal[t] = dim ? (s_pal32[t] >> 1) & 0x7BEF7BEF : s_pal32[t];
    const uint8_t *map = s_map;
    for (int by = 0; by < SCR / 2; by++) {
        int bx0 = s_row0[by], bx1 = s_row1[by];
        if (bx1 <= bx0) continue;
        float dx = bx0 * 2 + 1 - ax, dy = by * 2 + 1 - ay;
        int32_t wx = (int32_t)((cam_x + k * (dx * c - dy * sn)) * 65536);
        int32_t wy = (int32_t)((cam_y + k * (dx * sn + dy * c)) * 65536);
        uint32_t *r0 = (uint32_t *)(s_fb + by * 2 * st) + bx0;
        uint32_t *r1 = (uint32_t *)(s_fb + (by * 2 + 1) * st) + bx0;
        for (int bx = bx0; bx < bx1; bx++) {
            uint32_t cx = (uint32_t)(wx >> (16 + CELL_SH)), cy = (uint32_t)(wy >> (16 + CELL_SH));
            uint32_t col = (cx < MAP_W && cy < MAP_W) ? pal[map[cy * MAP_W + cx]] : pal[T_WALL];
            *r0++ = col;
            *r1++ = col;
            wx += du;
            wy += dv;
        }
    }
}

static inline bool in_circle(int x, int y)
{
    int dx = x - PIP_CENTER, dy = y - PIP_CENTER;
    return (unsigned)x < SCR && (unsigned)y < SCR && dx * dx + dy * dy < (PIP_CENTER - 1) * (PIP_CENTER - 1);
}

static inline void px_set(int x, int y, uint16_t c)
{
    if (in_circle(x, y)) s_fb[y * (s_stride / 2) + x] = c;
}

static inline void px_dark(int x, int y)
{
    if (in_circle(x, y)) {
        uint16_t *p = &s_fb[y * (s_stride / 2) + x];
        *p = (*p >> 1) & 0x7BEF;
    }
}

/* мир → экран для текущей камеры */
static void to_screen(float wx, float wy, float *sx, float *sy)
{
    float c = cosf(s_cam_a), sn = sinf(s_cam_a);
    float dx = (wx - s_cam_x) / VIEW_K, dy = (wy - s_cam_y) / VIEW_K;
    *sx = GU_C + dx * c + dy * sn + s_shake * frand(-1, 1);
    *sy = ANCHOR_Y - dx * sn + dy * c;
}

static void disc(float sx, float sy, float r, uint16_t col)
{
    int x0 = (int)(sx - r), x1 = (int)(sx + r) + 1, y0 = (int)(sy - r), y1 = (int)(sy + r) + 1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x - sx, dy = y - sy;
            if (dx * dx + dy * dy <= r * r) px_set(x, y, col);
        }
}

static void draw_car(const car_t *c)
{
    float sx, sy;
    to_screen(c->x, c->y, &sx, &sy);
    if (sx < -40 || sy < -40 || sx > SCR + 40 || sy > SCR + 40) return;
    float ra = c->a - s_cam_a, cr = cosf(ra), sr = sinf(ra);
    float hw = CAR_W / 2 / VIEW_K, hl = CAR_L / 2 / VIEW_K;
    float flen = c->nitro_t > 0 ? frand(9, 16) : 0;
    int R = (int)(hl + flen + 4);
    uint16_t body = rgb565(c->body), stripe = rgb565(c->stripe), glass = rgb565(0x1C2A3A);
    uint16_t tyre = rgb565(0x111111), fl1 = rgb565(0xFFF3A0), fl2 = rgb565(0xFF8A1E);
    uint16_t lamp = rgb565(0xFFFFE0), rear = rgb565(0xC01818);

    /* тень */
    for (int y = -R; y <= R; y++)
        for (int x = -R; x <= R; x++) {
            float qx = x - 3, qy = y - 3;
            float lx = qx * cr + qy * sr, ly = -qx * sr + qy * cr;
            if (fabsf(lx) < hw && fabsf(ly) < hl) px_dark((int)sx + x, (int)sy + y);
        }
    for (int y = -R; y <= R; y++) {
        for (int x = -R; x <= R; x++) {
            float lx = x * cr + y * sr, ly = -x * sr + y * cr, ax = fabsf(lx);
            int X = (int)sx + x, Y = (int)sy + y;
            if (ax < hw && fabsf(ly) < hl) {
                if (ax > hw - 1.6f && fabsf(ly) > hl - 1.6f) continue;     /* скруглённые углы */
                uint16_t col = body;
                if (ly < -hl + 1.5f && ax > hw - 4.5f && ax < hw - 1.5f) col = lamp;
                else if (ly > hl - 1.5f && ax > hw - 4.5f) col = rear;
                else if (ly > -hl + 6 && ly < -hl + 10 && ax < hw - 1.8f) col = glass;
                else if (ly > hl - 7 && ly < hl - 4 && ax < hw - 2.2f) col = glass;
                else if (ax < 1.6f) col = stripe;
                px_set(X, Y, col);
            } else if (ax >= hw && ax < hw + 1.8f &&
                       (fabsf(ly + hl * 0.55f) < 3.2f || fabsf(ly - hl * 0.55f) < 3.2f)) {
                px_set(X, Y, tyre);
            } else if (flen > 0 && ly >= hl && ly < hl + flen) {
                float f = (ly - hl) / flen;
                if (ax < 4.5f * (1 - f)) px_set(X, Y, f < 0.4f ? fl1 : fl2);
            }
        }
    }
}

static void draw_pickups(void)
{
    uint16_t c1 = rgb565(0x0A84FF), c2 = rgb565(0xBFE6FF), c3 = rgb565(0x0A3A80);
    float pulse = 1.0f + 0.15f * sinf(s_t * 8);
    for (int i = 0; i < N_PICK; i++) {
        if (!s_pick[i].on) continue;
        float sx, sy;
        to_screen(s_pick[i].x, s_pick[i].y, &sx, &sy);
        if (sx < -20 || sy < -20 || sx > SCR + 20 || sy > SCR + 20) continue;
        disc(sx + 2, sy + 2, 8 * pulse, c3);
        disc(sx, sy, 8 * pulse, c1);
        disc(sx, sy, 4, c2);
    }
}

static void draw_parts(void)
{
    for (int i = 0; i < N_PART; i++) {
        part_t *p = &s_part[i];
        if (!p->on) continue;
        float sx, sy;
        to_screen(p->x, p->y, &sx, &sy);
        int r = p->t < p->life * 0.5f ? 2 : 1;
        for (int y = -r; y < r; y++)
            for (int x = -r; x < r; x++) px_set((int)sx + x, (int)sy + y, p->col);
    }
}

static void render_race(void)
{
    render_world(s_cam_x + s_shake * frand(-1, 1), s_cam_y + s_shake * frand(-1, 1), s_cam_a,
                 VIEW_K, GU_C, ANCHOR_Y, false);
    draw_pickups();
    draw_parts();
    for (int i = N_CARS - 1; i >= 0; i--) draw_car(&s_car[i]);
    lv_obj_invalidate(s_canvas);
}

/* Меню: вся трасса целиком, притемнённая */
static void render_overview(void)
{
    float k = 4.6f;
    render_world(WORLD / 2, WORLD / 2, 0, k, GU_C, GU_C, true);
    /* старт — маленькая клетчатая отметка */
    float sx = GU_C + (s_sx[0] - WORLD / 2) / k, sy = GU_C + (s_sy[0] - WORLD / 2) / k;
    disc(sx, sy, 7, rgb565(0xFFFFFF));
    disc(sx, sy, 4, rgb565(0xFFD60A));
    lv_obj_invalidate(s_canvas);
}

/* ---------- эффекты ---------- */

static void spawn_part(float x, float y, float vx, float vy, uint32_t col, float life)
{
    for (int i = 0; i < N_PART; i++) {
        part_t *p = &s_part[i];
        if (p->on) continue;
        *p = (part_t){ x, y, vx, vy, 0, life, rgb565(col), true };
        return;
    }
}

static void parts_step(float dt)
{
    for (int i = 0; i < N_PART; i++) {
        part_t *p = &s_part[i];
        if (!p->on) continue;
        p->t += dt;
        if (p->t >= p->life) {
            p->on = false;
            continue;
        }
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->vx *= 0.92f;
        p->vy *= 0.92f;
    }
}

/* ---------- физика ---------- */

static void car_nitro(car_t *c)
{
    if (c->nitro <= 0 || c->nitro_t > 0) return;
    c->nitro--;
    c->nitro_t = NITRO_TIME;
    if (c->player) {
        pip_sound_tone(400, 40);
        pip_sound_tone(700, 40);
        pip_sound_tone(1100, 70);
    }
}

static void car_step(car_t *c, float steer, float throttle, float dt)
{
    uint8_t surf = cell_at(c->x, c->y);
    bool grass = grassy(surf), oil = surf == T_OIL;
    float vmax = (grass ? V_GRASS : V_MAX) * c->power;
    float acc = ACCEL;
    if (c->nitro_t > 0) {
        c->nitro_t -= dt;
        vmax += V_NITRO;
        acc *= 2.4f;
    }
    float s = sinf(c->a), co = cosf(c->a);
    float vf = c->vx * s - c->vy * co;          /* вдоль машины */
    float vl = c->vx * co + c->vy * s;          /* вбок */

    if (throttle > 0) {
        if (vf < vmax) vf += acc * throttle * (1 - 0.6f * vf / vmax) * dt;
        else vf -= (vf - vmax) * fminf(1, dt * (grass ? 3.0f : 1.5f));
    } else if (throttle < 0) {
        vf += BRAKE * throttle * dt;
        if (vf < -40) vf = -40;
    }
    float grip = oil ? 0.5f : grass ? 4.5f : 8.5f;
    vl *= expf(-grip * dt);

    float turn = steer * TURN * fmaxf(-1, fminf(1, vf / 90)) * (grass ? 0.8f : 1.0f);
    if (oil) turn += sinf(s_t * 11 + c->x) * 1.2f;   /* заносит */
    c->a = gu_wrap(c->a + turn * dt);

    c->vx = vf * s + vl * co;
    c->vy = -vf * co + vl * s;

    float nx = c->x + c->vx * dt, ny = c->y + c->vy * dt;
    if (solid(cell_at(nx, ny))) {
        bool bx = solid(cell_at(nx, c->y)), by = solid(cell_at(c->x, ny));
        if (bx) c->vx = -c->vx * 0.35f;
        if (by) c->vy = -c->vy * 0.35f;
        if (!bx && !by) {
            c->vx *= -0.35f;
            c->vy *= -0.35f;
        }
        c->vx *= 0.6f;
        c->vy *= 0.6f;
        for (int k = 0; k < 4; k++) spawn_part(c->x, c->y, frand(-80, 80), frand(-80, 80), 0xFFD27A, 0.35f);
        if (c->player) {
            s_shake = 4;
            pip_sound_tone(140, 60);
        }
    } else {
        c->x = nx;
        c->y = ny;
    }
    if (grass && fabsf(vf) > 60 && (esp_random() % 3) == 0) {
        uint32_t dust = TRACKS[s_track].pal[T_TI];
        spawn_part(c->x - s * 12, c->y + co * 12, frand(-30, 30), frand(-30, 30), dust, 0.4f);
    }
    if (c->nitro_t > 0 && (esp_random() % 2) == 0)
        spawn_part(c->x - s * 16, c->y + co * 16, -c->vx * 0.2f, -c->vy * 0.2f, 0xFF9F0A, 0.25f);
}

static void collide_cars(void)
{
    for (int i = 0; i < N_CARS; i++)
        for (int j = i + 1; j < N_CARS; j++) {
            car_t *a = &s_car[i], *b = &s_car[j];
            float dx = b->x - a->x, dy = b->y - a->y, d2 = dx * dx + dy * dy;
            if (d2 >= 4 * CAR_R * CAR_R || d2 < 0.01f) continue;
            float d = sqrtf(d2), nx = dx / d, ny = dy / d, push = (2 * CAR_R - d) / 2;
            if (!solid(cell_at(a->x - nx * push, a->y - ny * push))) {
                a->x -= nx * push;
                a->y -= ny * push;
            }
            if (!solid(cell_at(b->x + nx * push, b->y + ny * push))) {
                b->x += nx * push;
                b->y += ny * push;
            }
            float rel = (b->vx - a->vx) * nx + (b->vy - a->vy) * ny;
            if (rel < 0) {
                float imp = -rel * 0.9f;
                a->vx -= nx * imp;
                a->vy -= ny * imp;
                b->vx += nx * imp;
                b->vy += ny * imp;
                if ((a->player || b->player) && imp > 40) {
                    s_shake = 3;
                    pip_sound_tone(220, 40);
                }
            }
        }
}

/* ---------- прогресс по трассе ---------- */

static void track_tangent(int i, float *tx, float *ty)
{
    int a = wrap_i(i - 2), b = wrap_i(i + 2);
    float x = s_sx[b] - s_sx[a], y = s_sy[b] - s_sy[a], l = hypotf(x, y);
    *tx = x / l;
    *ty = y / l;
}

static void update_progress(car_t *c)
{
    int best = c->idx;
    float bd = 1e9f;
    for (int k = -12; k <= 30; k++) {
        int i = wrap_i(c->idx + k);
        float dx = s_sx[i] - c->x, dy = s_sy[i] - c->y, d = dx * dx + dy * dy;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    if (bd > 160 * 160) {               /* потерялись — ищем по всей трассе */
        for (int i = 0; i < s_n; i++) {
            float dx = s_sx[i] - c->x, dy = s_sy[i] - c->y, d = dx * dx + dy * dy;
            if (d < bd) {
                bd = d;
                best = i;
            }
        }
    }
    int prev = c->idx;
    c->idx = best;
    if (prev > s_n * 3 / 4 && best < s_n / 4) {
        c->lap++;
        if (c->lap >= 2) {
            float lt = s_t - c->lap_start;
            if (c->best_lap <= 0 || lt < c->best_lap) c->best_lap = lt;
        }
        c->lap_start = s_t;
        if (c->lap > LAPS && !c->done) {
            c->done = true;
            c->place = ++s_finished;
            c->finish_t = s_t;
        } else if (c->player && c->lap >= 2) {
            char buf[48];
            snprintf(buf, sizeof(buf), c->lap == LAPS ? "Последний круг!" : "Круг %d", c->lap);
            show_msg(buf, c->lap == LAPS ? 0xFFD60A : 0xFFFFFF, 1500);
            pip_sound_tone(880, 60);
            pip_sound_tone(1320, 90);
        }
    } else if (prev < s_n / 4 && best > s_n * 3 / 4) {
        c->lap--;
    }
}

static float progress(const car_t *c)
{
    if (c->done) return 1e7f - c->place;
    return (float)c->lap * s_n + c->idx;
}

/* ---------- соперники ---------- */

static void ai_drive(car_t *c, float dt)
{
    float v = hypotf(c->vx, c->vy);
    int ahead = 5 + (int)(v / 45);
    int ti = wrap_i(c->idx + ahead), tj = wrap_i(ti + 1);
    float tx = s_sx[tj] - s_sx[ti], ty = s_sy[tj] - s_sy[ti], tl = hypotf(tx, ty);

    c->lane_t -= dt;
    if (c->lane_t <= 0) {
        c->lane = frand(-0.6f, 0.6f);
        c->lane_t = frand(1.5f, 4.0f);
    }
    /* объехать машину прямо впереди */
    for (int k = 0; k < N_CARS; k++) {
        car_t *o = &s_car[k];
        if (o == c) continue;
        float dx = o->x - c->x, dy = o->y - c->y;
        float fwd = dx * sinf(c->a) - dy * cosf(c->a), side = dx * cosf(c->a) + dy * sinf(c->a);
        if (fwd > 0 && fwd < 60 && fabsf(side) < 18) {
            c->lane = side > 0 ? -0.65f : 0.65f;
            c->lane_t = 1.2f;
        }
    }
    float gx = s_sx[ti] - ty / tl * c->lane * ROAD_HW, gy = s_sy[ti] + tx / tl * c->lane * ROAD_HW;
    float want = atan2f(gx - c->x, -(gy - c->y));
    float err = gu_wrap(want - c->a);
    float steer = fmaxf(-1, fminf(1, err * 2.6f));

    /* поворот впереди — сбросить скорость */
    float ax, ay, bx, by;
    track_tangent(wrap_i(c->idx + 4), &ax, &ay);
    track_tangent(wrap_i(c->idx + 4 + (int)(v / 12)), &bx, &by);
    float bend = acosf(fmaxf(-1, fminf(1, ax * bx + ay * by)));
    float vt = V_MAX * c->power * (1 - fminf(0.4f, fmaxf(0, bend - 0.45f) * 0.6f));

    /* мягкая «резинка»: далеко впереди игрока — чуть сбавить, позади — поднажать */
    float gap = progress(&s_car[0]) - progress(c);
    float rb = fmaxf(0.85f, fminf(1.12f, 1 + gap * 0.0008f));
    vt *= rb;

    float throttle = v < vt ? 1 : (v > vt + 25 ? -0.6f : 0);
    if (c->nitro > 0 && bend < 0.12f && v > 150 && (esp_random() % 200) == 0) car_nitro(c);
    car_step(c, steer, throttle, dt);

    /* застрял (уткнулся в дерево) — сдать назад */
    if (v < 15 && s_state == ST_RACE) c->stuck_t += dt;
    else c->stuck_t = 0;
    if (c->stuck_t > 1.5f) {
        c->x = s_sx[c->idx] - ty / tl * c->lane * ROAD_HW * 0.5f;
        c->y = s_sy[c->idx] + tx / tl * c->lane * ROAD_HW * 0.5f;
        c->a = atan2f(tx, -ty);
        c->vx = c->vy = 0;
        c->stuck_t = 0;
    }
}

/* ---------- игрок ---------- */

static void tilt_read(float *x, float *y)
{
    float a[3], w[3];
    *x = *y = 0;
    if (!pip_imu_read(a, w)) return;
    /* ось X датчика — к верху экрана, Y — к левому краю (как в «Патруле») */
    *x = a[1];
    *y = a[0];
}

static void player_drive(car_t *c, float dt)
{
    float steer = 0, throttle = 1;
    if (s_tilt) {
        float x, y;
        tilt_read(&x, &y);
        x -= s_tilt0[0];
        y -= s_tilt0[1];
        if (fabsf(x) < 0.03f) x = 0;
        steer = fmaxf(-1, fminf(1, x * 2.4f));
        if (y > 0.28f) throttle = -1;         /* наклон на себя — тормоз */
    } else if (s_pressing && fabsf(s_touch_dx) > 50) {
        steer = fmaxf(-1, fminf(1, (s_touch_dx - copysignf(50, s_touch_dx)) / 90));
    }
    c->steer += (steer - c->steer) * fminf(1, dt * 12);
    car_step(c, c->steer, throttle, dt);

    float tx, ty;
    track_tangent(c->idx, &tx, &ty);
    float fx = sinf(c->a), fy = -cosf(c->a);
    if (fx * tx + fy * ty < -0.3f && hypotf(c->vx, c->vy) > 30) c->wrong_t += dt;
    else c->wrong_t = 0;
    if (c->wrong_t > 1.2f) {
        show_msg("Не туда!", 0xFF453A, 600);
        c->wrong_t = 0.6f;
    }

    /* застрял в кустах — вернуть на трассу */
    if (hypotf(c->vx, c->vy) < 12) c->stuck_t += dt;
    else c->stuck_t = 0;
    if (c->stuck_t > 2.5f) {
        c->x = s_sx[c->idx];
        c->y = s_sy[c->idx];
        c->a = atan2f(tx, -ty);
        c->vx = c->vy = 0;
        c->stuck_t = 0;
        s_cam_a = c->a;
        show_msg("Обратно на трассу", 0xFFFFFF, 1200);
    }

    for (int i = 0; i < N_PICK; i++) {
        pick_t *p = &s_pick[i];
        if (!p->on) continue;
        if (hypotf(p->x - c->x, p->y - c->y) < 20) {
            p->on = false;
            p->respawn = 6;
            if (c->nitro < NITRO_MAX) c->nitro++;
            pip_sound_tone(1200, 30);
            pip_sound_tone(1600, 50);
        }
    }
}

static void ai_pickups(void)
{
    for (int k = 1; k < N_CARS; k++)
        for (int i = 0; i < N_PICK; i++) {
            pick_t *p = &s_pick[i];
            if (p->on && hypotf(p->x - s_car[k].x, p->y - s_car[k].y) < 20) {
                p->on = false;
                p->respawn = 6;
                if (s_car[k].nitro < NITRO_MAX) s_car[k].nitro++;
            }
        }
}

/* ---------- табло ---------- */

static void hud_update(void)
{
    car_t *me = &s_car[0];
    int place = 1;
    for (int i = 1; i < N_CARS; i++)
        if (progress(&s_car[i]) > progress(me)) place++;
    if (me->done) place = me->place;
    lv_label_set_text_fmt(s_pos, "%d", place);
    int lap = me->lap < 1 ? 1 : me->lap > LAPS ? LAPS : me->lap;
    lv_label_set_text_fmt(s_lap, "место из %d   круг %d/%d", N_CARS, lap, LAPS);
    char tb[16];
    fmt_time(tb, sizeof(tb), s_state == ST_COUNT ? 0.001f : (me->done ? me->finish_t : s_t));
    lv_label_set_text(s_time, tb);
    for (int i = 0; i < NITRO_MAX; i++)
        lv_obj_set_style_bg_opa(s_nitro_pill[i], i < me->nitro ? LV_OPA_COVER : LV_OPA_20, 0);
    float v = hypotf(me->vx, me->vy);
    int ang = (int)(90 * fminf(1, v / (V_MAX + V_NITRO)));
    lv_arc_set_angles(s_speed_arc, 225 - ang, 225);
    lv_obj_set_style_arc_color(s_speed_arc, lv_color_hex(me->nitro_t > 0 ? 0xFF9F0A : 0x64D2FF),
                               LV_PART_INDICATOR);
}

static void race_hud_show(bool on)
{
    show(s_pos, on);
    show(s_lap, on);
    show(s_time, on);
    show(s_speed_arc, on);
    for (int i = 0; i < NITRO_MAX; i++) show(s_nitro_pill[i], on);
}

/* ---------- меню и ход гонки ---------- */

static float best_lap_saved(int t)
{
    char key[16];
    snprintf(key, sizeof(key), "race_lap%d", t);
    return pip_store_get(key, 0) / 1000.0f;
}

static void menu_show(void)
{
    s_state = ST_MENU;
    race_hud_show(false);
    gu_banner_hide(s_banner);
    show(s_count, false);
    show(s_msg, false);
    if (s_baked != s_track) bake(s_track);
    render_overview();

    char buf[96], tb[16];
    bool open = s_track < s_open;
    lv_label_set_text_fmt(s_title, "Трасса %d: %s", s_track + 1, TRACKS[s_track].name);
    if (open) {
        fmt_time(tb, sizeof(tb), best_lap_saved(s_track));
        if (s_lvl > 0)
            snprintf(buf, sizeof(buf), "Лучший круг %s\nСоперники: уровень %d", tb, s_lvl + 1);
        else
            snprintf(buf, sizeof(buf), "Лучший круг %s", tb);
    } else {
        snprintf(buf, sizeof(buf), "Закрыта\nВыиграй трассу %d", s_track);
    }
    lv_label_set_text(s_sub, buf);
    lv_label_set_text(s_hint, s_tilt ? "Коснись — старт\nРуль — наклон, держи палец — сменить"
                               : "Коснись — старт\nРуль — пальцем, держи — сменить");
    show(s_title, true);
    show(s_sub, true);
    show(s_hint, open);
    show(s_arrow_l, s_track > 0);
    show(s_arrow_r, s_track < N_TRACKS - 1);
}

static void menu_hide(void)
{
    show(s_title, false);
    show(s_sub, false);
    show(s_hint, false);
    show(s_arrow_l, false);
    show(s_arrow_r, false);
}

static void race_setup(void)
{
    if (s_baked != s_track) bake(s_track);
    menu_hide();
    gu_banner_hide(s_banner);
    memset(s_part, 0, sizeof(s_part));
    s_finished = 0;
    s_t = 0;
    for (int k = 0; k < N_CARS; k++) {
        car_t *c = &s_car[k];
        memset(c, 0, sizeof(*c));
        /* игрок стартует последним — есть кого обгонять */
        int slot = k == 0 ? N_CARS - 1 : k - 1;
        int i = wrap_i(-3 - slot * 5);
        float tx, ty;
        track_tangent(i, &tx, &ty);
        float lane = (slot % 2 ? 0.45f : -0.45f) * ROAD_HW;
        c->x = s_sx[i] - ty * lane;
        c->y = s_sy[i] + tx * lane;
        c->a = atan2f(tx, -ty);
        c->idx = i;
        c->lap = 0;
        c->player = k == 0;
        c->body = CAR_BODY[k];
        c->stripe = CAR_STRIPE[k];
        c->nitro = k == 0 ? 2 : 1;
        c->lane = lane / ROAD_HW;
        c->lane_t = frand(1, 3);
        c->power = k == 0 ? 1.0f
                   : fminf(1.12f, 0.89f + 0.03f * s_track + 0.05f * s_lvl + 0.02f * (k - 1));
    }
    for (int p = 0; p < N_PICK; p++) {
        pick_t *pk = &s_pick[p];
        pk->idx = wrap_i(s_n / 8 + p * s_n / N_PICK);
        float tx, ty;
        track_tangent(pk->idx, &tx, &ty);
        float off = ((p % 3) - 1) * ROAD_HW * 0.5f;
        pk->x = s_sx[pk->idx] - ty * off;
        pk->y = s_sy[pk->idx] + tx * off;
        pk->on = true;
    }
    s_cam_x = s_car[0].x;
    s_cam_y = s_car[0].y;
    s_cam_a = s_car[0].a;
    s_shake = 0;
    if (s_tilt) tilt_read(&s_tilt0[0], &s_tilt0[1]);
    s_state = ST_COUNT;
    s_count_t = 3.0f;
    s_last_count = 4;
    race_hud_show(true);
    hud_update();
    show(s_count, true);
}

static void race_result(void)
{
    car_t *me = &s_car[0];
    s_state = ST_RESULT;
    char buf[384], tb[16], tb2[16];
    fmt_time(tb, sizeof(tb), me->finish_t);
    fmt_time(tb2, sizeof(tb2), me->best_lap);
    char key[16];
    snprintf(key, sizeof(key), "race_lap%d", s_track);
    bool rec = false;
    if (me->best_lap > 0) {
        uint32_t ms = (uint32_t)(me->best_lap * 1000), old = pip_store_get(key, 0);
        if (old == 0 || ms < old) {
            pip_store_set(key, ms);
            rec = true;
        }
    }
    const char *extra = "";
    if (me->place == 1) {
        if (s_track + 1 < N_TRACKS && s_open <= s_track + 1) {
            s_open = s_track + 2;
            pip_store_set("race_open", s_open);
            extra = "\nОткрыта новая трасса!";
        } else if (s_track == N_TRACKS - 1) {
            s_lvl++;
            pip_store_set("race_lvl", s_lvl);
            extra = "\nКубок! Соперники стали быстрее";
        }
        pip_sound_tone(784, 90);
        pip_sound_tone(988, 90);
        pip_sound_tone(1175, 90);
        pip_sound_tone(1568, 200);
    } else {
        pip_sound_tone(660, 90);
        pip_sound_tone(520, 160);
    }
    snprintf(buf, sizeof(buf), "%s\nМесто %d из %d\nВремя %s\nЛучший круг %s%s%s\nКоснись — дальше",
             me->place == 1 ? "Победа!" : "Финиш", me->place, N_CARS, tb, tb2,
             rec ? " (рекорд)" : "", extra);
    gu_banner_show(s_banner, buf);
    pip_pet_do(PIP_PET_GAME, NULL);
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    float dt = fminf(0.05f, (now - s_last_ms) / 1000.0f);
    s_last_ms = now;

    if (!lv_obj_has_flag(s_msg, LV_OBJ_FLAG_HIDDEN) && (int32_t)(now - s_msg_until) > 0)
        show(s_msg, false);

    if (s_state == ST_MENU) return;     /* картинка трассы статична */

    if (s_state == ST_COUNT) {
        s_count_t -= dt;
        int n = (int)ceilf(s_count_t);
        if (n != s_last_count) {
            s_last_count = n;
            if (n > 0) {
                lv_label_set_text_fmt(s_count, "%d", n);
                pip_sound_tone(660, 120);
            } else {
                show(s_count, false);
                show_msg("Старт!", 0x30D158, 900);
                pip_sound_tone(1320, 250);
                s_state = ST_RACE;
            }
        }
        render_race();
        return;
    }

    s_t += dt;
    if (s_shake > 0) s_shake = fmaxf(0, s_shake - dt * 20);

    car_t *me = &s_car[0];
    if (s_state == ST_RACE) player_drive(me, dt);
    else ai_drive(me, dt);              /* после финиша машину ведёт автопилот */
    for (int k = 1; k < N_CARS; k++) ai_drive(&s_car[k], dt);
    collide_cars();
    for (int k = 0; k < N_CARS; k++) update_progress(&s_car[k]);
    ai_pickups();
    for (int i = 0; i < N_PICK; i++)
        if (!s_pick[i].on && (s_pick[i].respawn -= dt) <= 0) s_pick[i].on = true;
    parts_step(dt);

    if (s_state == ST_RACE && me->done) {
        s_state = ST_DONE;
        s_done_t = 0;
        show_msg(me->place == 1 ? "Победа!" : "Финиш!", me->place == 1 ? 0xFFD60A : 0xFFFFFF, 1800);
    }
    if (s_state == ST_DONE && (s_done_t += dt) > 2.0f) race_result();

    /* камера догоняет машину и поворачивается за ней */
    s_cam_x = me->x;
    s_cam_y = me->y;
    s_cam_a = gu_wrap(s_cam_a + gu_wrap(me->a - s_cam_a) * fminf(1, dt * 6));

    if (s_state != ST_RESULT) hud_update();
    render_race();
}

/* ---------- касания ---------- */

static void touch_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    float dx = 0, dy = 0;
    switch (code) {
    case LV_EVENT_PRESSED:
        s_pressing = gu_touch_point(&dx, &dy);
        s_touch_dx = dx;
        s_touch_dy = dy;
        if (s_state == ST_RACE && (s_tilt || fabsf(dx) <= 50)) car_nitro(&s_car[0]);
        break;
    case LV_EVENT_PRESSING:
        if (gu_touch_point(&dx, &dy)) {
            s_touch_dx = dx;
            s_touch_dy = dy;
        }
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        s_pressing = false;
        break;
    case LV_EVENT_LONG_PRESSED:
        if (s_state == ST_MENU) {
            if (pip_imu_ok()) {
                s_tilt = !s_tilt;
                pip_store_set("race_tilt", s_tilt);
                pip_toast(s_tilt ? "Руль — наклон" : "Руль — пальцем");
            } else {
                pip_toast("Гироскоп не найден");
            }
            menu_show();
        }
        break;
    case LV_EVENT_SHORT_CLICKED:
        if (s_state == ST_MENU) {
            if (s_touch_dx < -120 && s_track > 0) {
                s_track--;
                pip_sound_tone(900, 20);
                menu_show();
            } else if (s_touch_dx > 120 && s_track < N_TRACKS - 1) {
                s_track++;
                pip_sound_tone(900, 20);
                menu_show();
            } else if (fabsf(s_touch_dx) <= 120 && s_track < s_open) {
                race_setup();
            }
        } else if (s_state == ST_RESULT) {
            if (s_car[0].place == 1 && s_track + 1 < s_open && s_track + 1 < N_TRACKS) s_track++;
            menu_show();
        }
        break;
    case LV_EVENT_GESTURE:
        gu_swipe_back(e, s_state == ST_MENU || s_state == ST_RESULT);
        break;
    default:
        break;
    }
}

/* ---------- создание ---------- */

static lv_obj_t *hud_label(lv_obj_t *scr, const lv_font_t *f, uint32_t color)
{
    lv_obj_t *l = pip_label(scr, f, color, "");
    lv_obj_set_style_bg_color(l, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_50, 0);
    lv_obj_set_style_radius(l, 12, 0);
    lv_obj_set_style_pad_hor(l, 10, 0);
    lv_obj_set_style_pad_ver(l, 2, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

static void race_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    if (!alloc_buffers()) {
        lv_obj_t *l = pip_label(scr, &pip_font_28, 0xFFFFFF, "Не хватает памяти");
        lv_obj_center(l);
        return;
    }
    calc_rows();

    s_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(s_canvas, s_fb, SCR, SCR, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(s_canvas, 0, 0);
    lv_obj_remove_flag(s_canvas, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    s_stride = lv_canvas_get_draw_buf(s_canvas)->header.stride;

    s_speed_arc = gu_arc(scr, 222, 7, 0x64D2FF, true);

    s_pos = hud_label(scr, &pip_font_44, 0xFFFFFF);
    lv_obj_align(s_pos, LV_ALIGN_TOP_MID, 0, 16);
    s_lap = hud_label(scr, &pip_font_20, 0xE0E0E8);
    lv_obj_align(s_lap, LV_ALIGN_TOP_MID, 0, 74);
    s_time = hud_label(scr, &pip_font_20, 0xE0E0E8);
    lv_obj_align(s_time, LV_ALIGN_BOTTOM_MID, 0, -20);
    for (int i = 0; i < NITRO_MAX; i++) {
        lv_obj_t *p = lv_obj_create(scr);
        lv_obj_remove_style_all(p);
        lv_obj_set_size(p, 30, 10);
        lv_obj_set_style_radius(p, 5, 0);
        lv_obj_set_style_bg_color(p, lv_color_hex(0x0A84FF), 0);
        lv_obj_set_style_border_width(p, 1, 0);
        lv_obj_set_style_border_color(p, lv_color_hex(0xBFE6FF), 0);
        lv_obj_remove_flag(p, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(p, LV_ALIGN_BOTTOM_MID, (i - 1) * 38, -56);
        s_nitro_pill[i] = p;
    }

    s_count = pip_label(scr, &pip_font_44, 0xFFFFFF, "3");
    lv_obj_align(s_count, LV_ALIGN_CENTER, 0, -50);
    s_msg = hud_label(scr, &pip_font_28, 0xFFFFFF);
    lv_obj_align(s_msg, LV_ALIGN_CENTER, 0, -50);

    s_title = hud_label(scr, &pip_font_28, 0xFFFFFF);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 70);
    s_sub = hud_label(scr, &pip_font_20, 0xFFD60A);
    lv_obj_align(s_sub, LV_ALIGN_CENTER, 0, 0);
    s_hint = hud_label(scr, &pip_font_20, 0xC8C8D8);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -60);
    s_arrow_l = pip_label(scr, &pip_font_icons, 0xFFFFFF, LV_SYMBOL_LEFT);
    lv_obj_align(s_arrow_l, LV_ALIGN_LEFT_MID, 18, 0);
    s_arrow_r = pip_label(scr, &pip_font_icons, 0xFFFFFF, LV_SYMBOL_RIGHT);
    lv_obj_align(s_arrow_r, LV_ALIGN_RIGHT_MID, -18, 0);

    s_banner = gu_banner(scr);
    gu_touch_layer(scr, touch_cb);

    s_open = (int)pip_store_get("race_open", 1);
    if (s_open < 1) s_open = 1;
    if (s_open > N_TRACKS) s_open = N_TRACKS;
    s_lvl = (int)pip_store_get("race_lvl", 0);
    s_tilt = pip_imu_ok() && pip_store_get("race_tilt", 1);
    s_track = s_open - 1;
    s_pressing = false;
    s_touch_dx = 0;
    menu_show();
    s_last_ms = lv_tick_get();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
}

static void race_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
    /* буферы не освобождаем: экран ещё рисуется во время анимации закрытия */
}

extern const lv_image_dsc_t icon_race;

const pip_app_t race_app = {
    .name = "Гонки",
    .icon = LV_SYMBOL_LOOP,
    .color = 0xFF9F0A,
    .image = &icon_race,
    .create = race_create,
    .destroy = race_destroy,
};
