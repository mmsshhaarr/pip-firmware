/*
 * «Гонки»: объёмные гонки на круглом экране.
 *
 * Камера висит за машиной и смотрит вперёд: земля уходит к горизонту
 * в перспективе, над ней небо с горами (или городом), которые плывут при
 * поворотах. Деревья, дома, фонари и прочее — объёмные картинки, которые
 * растут по мере приближения; машины собраны из слоёв (колёса, кузов, стёкла,
 * крыша), поэтому видны со всех сторон. Газ жмётся сам.
 *
 * Управление (по умолчанию — наклоном):
 *   наклон влево/вправо — руль; наклон на себя — тормоз;
 *   коснись экрана — нитро (заряды внизу, синие баллоны на трассе их пополняют).
 * Без гироскопа (или если так выбрано): палец слева/справа — руль,
 * касание посередине — нитро. Держи палец в меню — сменить управление.
 *
 * 14 трасс в разных мирах: лето, осень, каньон, зима, ночной город, пляж,
 * вулкан, джунгли, весенний сад, Луна, степь, горное озеро, Марс и конфетная
 * страна. Три круга, три соперника. Победа открывает следующую трассу;
 * после победы на последней соперники становятся быстрее.
 *
 * Как рисуется: трасса хранится картой клеток 4×4 мира. Каждый кадр экран
 * заполняется блоками 2×2: строки ниже горизонта — «пол» в перспективе
 * (у каждой строки своё расстояние, вдали туман), выше — небо. Поверх,
 * от дальних к ближним, — картинки декораций и машины. Все картинки
 * рисуются кодом при выборе трассы, во flash их нет.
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
#define N_CARS       4
#define N_TRACKS     14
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
#define V_WATER      70.0f
#define V_NITRO      125.0f
#define ACCEL        210.0f
#define BRAKE        320.0f
#define TURN         2.9f

/* камера */
#define FOCAL        240.0f              /* фокус, пикселей */
#define CAM_H        100.0f              /* высота камеры */
#define CAM_BACK     115.0f              /* насколько камера позади машины */
#define HOR          140                 /* строка горизонта */
#define Z_NEAR       30.0f
#define Z_FOG        380.0f              /* отсюда начинается туман */
#define Z_MAX        1150.0f
#define FOG_LV       8

#define MAX_OBJ      900
#define MAX_VIS      220
#define SPR_MAXW     64
#define SPR_MAXH     96
#define MM_R         40                  /* мини-карта */
#define MM_X         PIP_CENTER
#define MM_Y         62

typedef enum { ST_MENU, ST_COUNT, ST_RACE, ST_DONE, ST_RESULT } state_t;

/* Типы клеток карты */
enum {
    T_G1, T_G2, T_DET, T_ROAD, T_R2, T_LINE, T_KR, T_KW, T_CA, T_CB,
    T_WALL, T_OIL, T_WATER, T_SH, T_SOLID, T_COUNT
};

/* Виды декораций */
enum {
    K_TREE, K_PINE, K_PALM, K_CACTUS, K_ROCK, K_HOUSE, K_LAMP, K_SNOWMAN,
    K_HAY, K_LOLLI, K_CANE, K_FLAG, K_TYRES, K_CAN, K_FLAME, K_KINDS
};

/* слоты картинок: две декорации, придорожная, баллон нитро, пламя */
enum { SL_A, SL_B, SL_R, SL_CAN, SL_FLAME, SL_COUNT };

typedef struct {
    uint32_t g1, g2, det, road, line, wall, oil, water;
    uint32_t sky_top, sky_bot, fog, mtn;
    uint8_t mtn_kind;                /* 0 холмы, 1 снежные пики, 2 город, 3 дюны */
    uint8_t night;                   /* звёзды и луна */
    uint8_t ka, kb, kr;              /* виды декораций */
    uint32_t ca1, ca2, cb1, cb2, cr1, cr2;
    uint8_t density, b_share, ponds;  /* % клеток с декорацией, доля вида B, озёр */
    uint32_t kerb;
} theme_t;

typedef struct {
    const char *name;
    uint8_t theme, n, oil;
    const int8_t (*pt)[2];           /* опорные точки в сетке 0..100 */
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
typedef struct { float x, y; uint8_t slot, scale; } obj_t;
typedef struct { uint16_t *px; uint8_t w, h; float wh; } sprite_t;
typedef struct { float z, x; int16_t kind, id; } vis_t;   /* kind: 0 декор, 1 машина, 2 баллон, 3 искра */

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
static const int8_t TR4[][2] = {
    {30, 14}, {50, 12}, {85, 15}, {88, 40}, {65, 45}, {62, 62}, {85, 65},
    {88, 88}, {50, 88}, {30, 85}, {28, 60}, {12, 55}, {15, 22},
};
static const int8_t TR5[][2] = {
    {30, 12}, {55, 20}, {75, 10}, {90, 25}, {85, 50}, {90, 75}, {70, 90},
    {45, 80}, {25, 90}, {10, 70}, {22, 50}, {12, 30},
};
static const int8_t TR6[][2] = {
    {50, 27}, {70, 10}, {90, 22}, {88, 50}, {70, 72}, {50, 90}, {30, 72},
    {12, 50}, {10, 22}, {30, 10},
};
static const int8_t TR7[][2] = {
    {30, 10}, {45, 25}, {35, 42}, {50, 55}, {68, 40}, {60, 22}, {78, 10}, {92, 28}, {85, 55},
    {92, 80}, {72, 92}, {55, 78}, {40, 92}, {18, 88}, {10, 65}, {22, 45}, {10, 20},
};
static const int8_t TR8[][2] = {
    {50, 14}, {80, 20}, {88, 45}, {70, 55}, {85, 75}, {60, 90}, {35, 85},
    {15, 65}, {30, 45}, {20, 20},
};
static const int8_t TR9[][2] = {
    {50, 14}, {85, 15}, {88, 35}, {35, 38}, {28, 50}, {35, 62}, {85, 65},
    {88, 85}, {15, 85}, {10, 50}, {15, 15},
};
static const int8_t TR10[][2] = {
    {45, 10}, {70, 10}, {90, 30}, {75, 50}, {90, 75}, {65, 92}, {30, 85},
    {12, 70}, {10, 40}, {25, 12},
};
static const int8_t TR11[][2] = {
    {40, 12}, {65, 20}, {88, 15}, {90, 45}, {70, 50}, {72, 70}, {90, 80},
    {70, 92}, {40, 85}, {30, 65}, {12, 60}, {15, 25},
};
static const int8_t TR12[][2] = {
    {40, 15}, {48, 35}, {30, 45}, {35, 62}, {55, 55}, {65, 30}, {60, 12}, {88, 12}, {90, 40},
    {78, 55}, {90, 72}, {80, 90}, {50, 85}, {25, 92}, {10, 75}, {15, 45}, {12, 12},
};
static const int8_t TR13[][2] = {
    {40, 22}, {60, 12}, {82, 18}, {88, 40}, {75, 52}, {88, 68}, {78, 88},
    {55, 80}, {40, 90}, {18, 82}, {12, 60}, {25, 45}, {12, 30}, {20, 15},
};

#define TRK(nm, th, arr, oil) { nm, th, sizeof(arr) / 2, oil, arr }
static const track_t TRACKS[N_TRACKS] = {
    TRK("Летнее кольцо", 0, TR0, 0),
    TRK("Осенний лес", 1, TR1, 2),
    TRK("Каньон-восьмёрка", 2, TR2, 3),
    TRK("Зимний перевал", 3, TR3, 4),
    TRK("Ночной город", 4, TR4, 2),
    TRK("Пляж", 5, TR5, 2),
    TRK("Вулкан", 6, TR6, 3),
    TRK("Джунгли", 7, TR7, 3),
    TRK("Весенний сад", 8, TR8, 1),
    TRK("Луна", 9, TR9, 3),
    TRK("Степь", 10, TR10, 2),
    TRK("Горное озеро", 11, TR11, 3),
    TRK("Марс", 12, TR12, 4),
    TRK("Конфетная страна", 13, TR13, 3),
};

/*            g1        g2        det       road      line      wall      oil       water
 *            sky_top   sky_bot   fog       mtn       mkind night ka kb kr
 *            ca1 ca2 cb1 cb2 cr1 cr2    density b_share ponds  kerb */
static const theme_t THEMES[] = {
    { 0x3F8F3A, 0x47993F, 0xF2D65A, 0x4A4D52, 0xE8E8E8, 0x2B4A22, 0x141418, 0x3A7CC8,
      0x3C7FD8, 0xB8DCF5, 0xC8E2F0, 0x4F7A5A, 0, 0, K_TREE, K_PINE, K_TYRES,
      0x3E9A35, 0, 0x2C6E3A, 0, 0xE03A30, 0, 38, 30, 1, 0xD6302B },
    { 0x857A30, 0x8F8436, 0xC0532A, 0x4A4D52, 0xE8E8E8, 0x3E2A14, 0x141418, 0x4A6E8C,
      0x5A7EA8, 0xF0D2A8, 0xE8D0B0, 0x7A6040, 0, 0, K_TREE, K_TREE, K_HAY,
      0xD9772B, 0, 0xB8402A, 0, 0xD8A840, 0, 45, 40, 1, 0xD6302B },
    { 0xD9B26F, 0xCFA765, 0xA9835A, 0x5B4F47, 0xF0E6D2, 0x6B4A30, 0x17130F, 0x3A8CB0,
      0x3A8AD8, 0xF5DDB0, 0xF0D8B0, 0xB0603A, 3, 0, K_CACTUS, K_ROCK, K_TYRES,
      0x4E9A3C, 0, 0x9C6A44, 0x7A5034, 0xE03A30, 0, 22, 45, 0, 0xD6302B },
    { 0xE4ECF4, 0xD9E3EE, 0xB4C4D6, 0x3E4752, 0xFFFFFF, 0x8C9CAC, 0xA8DDF5, 0x9CC8E8,
      0x6A8EC0, 0xDDE8F2, 0xE8EEF5, 0x8A9AB8, 1, 0, K_PINE, K_SNOWMAN, K_FLAG,
      0x1E5A3E, 0xFFFFFF, 0xFFFFFF, 0, 0x2A6FD6, 0xFFFFFF, 40, 6, 0, 0x2A6FD6 },
    { 0x24282E, 0x2A2E35, 0x3A3F48, 0x34383F, 0xFFD60A, 0x15171A, 0x0A0A0C, 0x1C3550,
      0x05060F, 0x1A2348, 0x141A30, 0x0C0E18, 2, 1, K_HOUSE, K_LAMP, K_LAMP,
      0x3A4A68, 0xFFD27A, 0x8A8A90, 0xFFF2B0, 0x8A8A90, 0xFFF2B0, 30, 25, 0, 0xFFD60A },
    { 0xE8D49A, 0xE0CB90, 0xC8B07A, 0x55575C, 0xFFFFFF, 0xB09060, 0x141418, 0x2FA8D8,
      0x2E9BE8, 0xC8ECFA, 0xD8F0FA, 0x5A9A70, 0, 0, K_PALM, K_ROCK, K_FLAG,
      0x3E9A3A, 0, 0xA89A88, 0x8C7E6C, 0xFF6B3D, 0xFFFFFF, 22, 25, 4, 0xFF6B3D },
    { 0x3A2E2C, 0x433532, 0xE0501E, 0x2A2A2E, 0xFFB340, 0x1A1210, 0x101010, 0xFF6A1E,
      0x2A0E0A, 0xC0502A, 0x8A3A28, 0x2A1A16, 0, 0, K_ROCK, K_ROCK, K_TYRES,
      0x4A3A36, 0x2A201E, 0x5E3A2A, 0, 0xFF8A1E, 0, 26, 50, 4, 0xFF8A1E },
    { 0x2C6A2A, 0x317530, 0x6CB848, 0x4A4A44, 0xE8E8E8, 0x123A16, 0x2A2416, 0x4A6A3A,
      0x4A8A8A, 0xC8E8C8, 0xA8D0A8, 0x2A5A32, 0, 0, K_TREE, K_PALM, K_TYRES,
      0x1E6A28, 0, 0x2E8A30, 0, 0xFFD60A, 0, 48, 30, 3, 0xFFD60A },
    { 0x7CC46A, 0x84CC72, 0xFFFFFF, 0x55585E, 0xFFFFFF, 0x3A7A3A, 0x141418, 0x6AB8E8,
      0x7AB8F0, 0xF8E0F0, 0xF0E8F5, 0x9AB8D0, 0, 0, K_TREE, K_TREE, K_FLAG,
      0xFFB0D0, 0, 0xFFFFFF, 0, 0xFF6BA8, 0xFFFFFF, 35, 35, 2, 0xFF6BA8 },
    { 0x8A8A8E, 0x7E7E82, 0x6A6A6E, 0x3A3A3E, 0xFFFFFF, 0x4A4A4E, 0x1A1A1C, 0x5A5A5E,
      0x000000, 0x101018, 0x18181E, 0x5A5A60, 3, 1, K_ROCK, K_ROCK, K_LAMP,
      0x9A9AA0, 0, 0x6E6E74, 0, 0xB0B0B8, 0xFF453A, 18, 50, 6, 0xFFFFFF },
    { 0xC8A848, 0xD0B050, 0xA88830, 0x4E4E50, 0xFFFFFF, 0x7A6A30, 0x141418, 0x4A8AC0,
      0x4A90E0, 0xF0F0D8, 0xF0ECD8, 0x9A9A70, 3, 0, K_HAY, K_TREE, K_FLAG,
      0xE0B848, 0, 0x4A8A3A, 0, 0x0A84FF, 0xFFD60A, 14, 25, 1, 0x0A84FF },
    { 0x4A9A50, 0x52A258, 0xE8E8E8, 0x4A4E54, 0xFFFFFF, 0x2A4A30, 0xA8DDF5, 0x3A8AD0,
      0x3A7AD0, 0xD8ECF8, 0xE0EEF8, 0x6A7A98, 1, 0, K_PINE, K_ROCK, K_FLAG,
      0x1E5A3A, 0, 0x8A8A90, 0x6A6A70, 0xFF453A, 0xFFFFFF, 40, 20, 3, 0xFF453A },
    { 0xB8582E, 0xAE5028, 0x8A3E20, 0x4A3A34, 0xF0D0B0, 0x6A2A16, 0x1A100C, 0x7A3A20,
      0xC07850, 0xF0C090, 0xE8B890, 0x9A4A2A, 3, 0, K_ROCK, K_ROCK, K_LAMP,
      0xA04A28, 0, 0x7A3820, 0, 0xC0C0C8, 0x30D158, 20, 40, 5, 0xF0F0F0 },
    { 0xFFC0DA, 0xFFB8D4, 0xFFFFFF, 0x7A4AA0, 0xFFFFFF, 0xD070A0, 0x5A3A2A, 0x9AE0FF,
      0xFF9AC8, 0xFFE8F4, 0xFFE8F4, 0xC88AE0, 0, 0, K_LOLLI, K_CANE, K_FLAG,
      0xFF4A8A, 0xFFFFFF, 0xFF3A3A, 0xFFFFFF, 0x30D158, 0xFFFFFF, 30, 40, 3, 0xFF4A8A },
};

static const uint32_t CAR_BODY[N_CARS] = { 0xFFD60A, 0xFF453A, 0x0A84FF, 0x30D158 };
static const uint32_t CAR_STRIPE[N_CARS] = { 0x1A1A1A, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF };

/* ---------- состояние ---------- */

static uint16_t *s_fb;               /* кадр 466×466 RGB565 (PSRAM, живёт всегда) */
static uint8_t *s_map;               /* карта клеток (PSRAM, живёт всегда) */
static float *s_sx, *s_sy;           /* осевая линия (PSRAM, живёт всегда) */
static obj_t *s_obj;                 /* декорации (PSRAM, живёт всегда) */
static uint16_t *s_spr_buf;          /* картинки (PSRAM, живёт всегда) */
static sprite_t s_spr[SL_COUNT];
static vis_t s_vis[MAX_VIS];
static int s_n, s_nobj, s_nvis, s_baked = -1, s_stride;
static const theme_t *s_th;
static uint32_t s_pal32[T_COUNT + 1];
static uint32_t s_palf[FOG_LV][T_COUNT];
static uint16_t s_sky[HOR / 2 + 1], s_fog16, s_mtn_far, s_mtn_near, s_snow, s_dust16;
static uint32_t s_dust;
static uint8_t s_mtn1[1024], s_mtn2[1024];
static float s_colang[SCR / 2];
static uint8_t s_row0[SCR / 2], s_row1[SCR / 2];
static int8_t s_mmx[MAX_S / 4 + 1], s_mmy[MAX_S / 4 + 1];
static int s_mmn;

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
static float s_cf, s_cr;             /* cos/sin угла камеры на кадр */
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

/* цвет c, умноженный на f (0..~1.6) */
static uint32_t shade(uint32_t c, float f)
{
    int r = (int)(((c >> 16) & 0xFF) * f), g = (int)(((c >> 8) & 0xFF) * f), b = (int)((c & 0xFF) * f);
    r = r > 255 ? 255 : r < 0 ? 0 : r;
    g = g > 255 ? 255 : g < 0 ? 0 : g;
    b = b > 255 ? 255 : b < 0 ? 0 : b;
    return (uint32_t)(r << 16 | g << 8 | b);
}

/* смесь a→b, t = 0..1 */
static uint32_t mix(uint32_t a, uint32_t b, float t)
{
    int r = (int)(((a >> 16) & 0xFF) * (1 - t) + ((b >> 16) & 0xFF) * t);
    int g = (int)(((a >> 8) & 0xFF) * (1 - t) + ((b >> 8) & 0xFF) * t);
    int bb = (int)((a & 0xFF) * (1 - t) + (b & 0xFF) * t);
    return (uint32_t)(r << 16 | g << 8 | bb);
}

/* то же для RGB565, t = 0..32 */
static inline uint16_t mix16(uint16_t a, uint16_t b, int t)
{
    uint32_t ag = (a | ((uint32_t)a << 16)) & 0x07E0F81F, bg = (b | ((uint32_t)b << 16)) & 0x07E0F81F;
    uint32_t r = ((ag * (32 - t) + bg * t) >> 5) & 0x07E0F81F;
    return (uint16_t)(r | (r >> 16));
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

static bool solid(uint8_t t) { return t == T_SOLID || t == T_WALL; }
static bool grassy(uint8_t t) { return t == T_G1 || t == T_G2 || t == T_DET || t == T_SH; }

/* ---------- картинки декораций (рисуются кодом) ---------- */

static sprite_t *g_sp;               /* картинка, в которую сейчас рисуем */

static inline void sp_px(int x, int y, uint32_t c)
{
    if ((unsigned)x >= g_sp->w || (unsigned)y >= g_sp->h) return;
    uint16_t v = rgb565(c);
    g_sp->px[y * g_sp->w + x] = v ? v : 1;   /* 0 — прозрачный */
}

/* шар/эллипсоид со светом слева сверху; rough — «листва» */
static void sp_ball(float cx, float cy, float rx, float ry, uint32_t c, bool rough)
{
    for (int y = (int)(cy - ry); y <= (int)(cy + ry) + 1; y++)
        for (int x = (int)(cx - rx); x <= (int)(cx + rx) + 1; x++) {
            float nx = (x + 0.5f - cx) / rx, ny = (y + 0.5f - cy) / ry, d = nx * nx + ny * ny;
            if (d > 1) continue;
            float nz = sqrtf(1 - d);
            float lam = -0.55f * nx - 0.6f * ny + 0.58f * nz;
            float f = 0.42f + 0.78f * (lam > 0 ? lam : 0);
            if (rough && hash2(x * 3 + (int)cx, y * 5 + (int)cy) % 4 == 0) f *= 0.82f;
            sp_px(x, y, shade(c, f));
        }
}

/* вертикальный цилиндр x0..x1, y0..y1 */
static void sp_cyl(float x0, float x1, int y0, int y1, uint32_t c)
{
    float mid = (x0 + x1) / 2, hw = (x1 - x0) / 2;
    for (int y = y0; y <= y1; y++)
        for (int x = (int)x0; x <= (int)x1; x++) {
            float nx = (x + 0.5f - mid) / hw;
            if (nx < -1 || nx > 1) continue;
            float lam = -0.6f * nx + 0.8f * sqrtf(1 - nx * nx);
            sp_px(x, y, shade(c, 0.45f + 0.7f * (lam > 0 ? lam : 0)));
        }
}

static void sp_rect(int x0, int y0, int x1, int y1, uint32_t c)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) sp_px(x, y, c);
}

/* треугольник ёлки: вершина (cx, yt), основание на yb шириной 2*hw */
static void sp_tri(float cx, int yt, int yb, float hw, uint32_t c, uint32_t snow)
{
    for (int y = yt; y <= yb; y++) {
        float w = hw * (y - yt) / (float)(yb - yt);
        for (int x = (int)(cx - w); x <= (int)(cx + w); x++) {
            float nx = (x + 0.5f - cx) / (w + 0.01f);
            float f = 0.95f - 0.45f * (nx + 1) / 2;
            if (y > yb - 2) f *= 0.7f;
            uint32_t col = shade(c, f);
            if (snow && (y - yt) < 3 + (int)(fabsf(nx) * 4)) col = shade(snow, 0.85f + 0.15f * (1 - nx));
            sp_px(x, y, col);
        }
    }
}

static void sprite_make(sprite_t *sp, int kind, uint32_t c1, uint32_t c2)
{
    g_sp = sp;
    static const uint8_t W[K_KINDS] = { 48, 40, 48, 36, 48, 48, 16, 32, 40, 40, 24, 24, 32, 24, 16 };
    static const uint8_t H[K_KINDS] = { 64, 72, 72, 60, 32, 96, 80, 48, 32, 72, 64, 56, 32, 32, 24 };
    static const uint8_t WH[K_KINDS] = { 72, 88, 95, 58, 30, 170, 88, 44, 28, 75, 62, 58, 24, 24, 16 };
    sp->w = W[kind];
    sp->h = H[kind];
    sp->wh = WH[kind];
    memset(sp->px, 0, SPR_MAXW * SPR_MAXH * 2);
    const uint32_t trunk = 0x6B4423;
    switch (kind) {
    case K_TREE:
        sp_cyl(20, 28, 38, 63, trunk);
        sp_ball(24, 30, 19, 15, shade(c1, 0.85f), true);
        sp_ball(13, 32, 11, 10, c1, true);
        sp_ball(35, 31, 11, 10, c1, true);
        sp_ball(23, 16, 14, 12, shade(c1, 1.1f), true);
        break;
    case K_PINE:
        sp_cyl(17, 23, 60, 71, trunk);
        sp_tri(20, 28, 62, 19, c1, c2);
        sp_tri(20, 14, 46, 15, c1, c2);
        sp_tri(20, 2, 28, 10, c1, c2);
        break;
    case K_PALM: {
        float tx = 24, ty = 18;
        for (int y = 71; y >= 16; y--) {
            float t = (71 - y) / 55.0f, x = 22 + 7 * sinf(t * 1.6f);
            uint32_t c = ((71 - y) / 5) % 2 ? 0x8A6A42 : 0x74583A;
            sp_cyl(x - 3, x + 3, y, y, c);
            tx = x;
            ty = y;
        }
        for (int l = 0; l < 7; l++) {
            float dir = (l - 3) / 3.0f, len = 20 - fabsf(dir) * 2;
            for (float t = 0; t <= 1; t += 0.02f) {
                float px = tx + dir * t * len * 1.2f, py = ty - 5 * t * (1 - fabsf(dir)) + 12 * t * t * (0.4f + fabsf(dir));
                float th = 3.2f * (1 - t) + 0.8f;
                for (int k = -(int)th; k <= (int)th; k++)
                    sp_px((int)px, (int)py + k, shade(c1, 0.7f + 0.4f * (1 - t) - 0.15f * (k > 0)));
            }
        }
        sp_ball(tx - 2, ty + 3, 3, 3, 0x6A4A20, false);
        sp_ball(tx + 3, ty + 4, 3, 3, 0x6A4A20, false);
        break;
    }
    case K_CACTUS:
        sp_cyl(13, 23, 8, 59, c1);
        sp_ball(18, 8, 5, 4, c1, false);
        sp_cyl(5, 11, 18, 36, c1);
        sp_ball(8, 18, 3, 3, c1, false);
        sp_rect(8, 33, 14, 37, shade(c1, 0.8f));
        sp_cyl(25, 31, 12, 30, c1);
        sp_ball(28, 12, 3, 3, c1, false);
        sp_rect(22, 27, 28, 31, shade(c1, 0.8f));
        break;
    case K_ROCK:
        sp_ball(22, 20, 21, 13, c1, true);
        sp_ball(36, 24, 11, 8, c2 ? c2 : shade(c1, 0.85f), true);
        break;
    case K_HOUSE:
        for (int y = 4; y < 96; y++)
            for (int x = 2; x < 46; x++) {
                float f = 0.75f + 0.35f * (46 - x) / 44.0f;
                uint32_t c = shade(c1, f);
                int wx = (x - 5) % 10, wy = (y - 10) % 9;
                if (x >= 5 && x < 43 && y >= 10 && y < 92 && wx < 6 && wy < 5)
                    c = hash2((x - 5) / 10, (y - 10) / 9 + (int)(c1 & 0xFF)) % 3 ? c2 : 0x1A1E28;
                if (y < 8) c = shade(c1, 0.6f);
                sp_px(x, y, c);
            }
        break;
    case K_LAMP:
        sp_rect(7, 10, 8, 79, 0x6A6A70);
        sp_rect(6, 76, 9, 79, 0x4A4A50);
        sp_rect(3, 6, 12, 9, c1);
        sp_ball(7.5f, 11, 4, 2.5f, c2, false);
        break;
    case K_SNOWMAN:
        sp_ball(16, 37, 12, 10, 0xF4F8FF, false);
        sp_ball(16, 21, 9, 8, 0xF4F8FF, false);
        sp_ball(16, 9, 6, 6, 0xF4F8FF, false);
        sp_px(14, 8, 0x101010);
        sp_px(18, 8, 0x101010);
        sp_rect(17, 10, 21, 11, 0xFF8A1E);
        sp_rect(11, 2, 21, 4, 0x202020);
        break;
    case K_HAY:
        for (int y = 3; y < 31; y++)
            for (int x = 1; x < 39; x++) {
                float nx = (x - 20) / 19.0f, ny = (y - 17) / 14.0f;
                if (nx * nx + ny * ny > 1) continue;
                float r = sqrtf(nx * nx + ny * ny);
                float f = 0.6f + 0.5f * (1 - r) - 0.25f * nx;
                if ((int)(r * 9) % 2) f *= 0.85f;
                sp_px(x, y, shade(c1, f));
            }
        break;
    case K_LOLLI:
        sp_rect(19, 34, 21, 71, 0xF5F5F5);
        for (int y = 1; y < 36; y++)
            for (int x = 2; x < 38; x++) {
                float dx = x - 20, dy = y - 18, r = sqrtf(dx * dx + dy * dy);
                if (r > 17) continue;
                float a = atan2f(dy, dx) + r * 0.35f;
                uint32_t c = ((int)floorf(a / (float)M_PI * 3 + 6)) % 2 ? c1 : c2;
                float f = 0.75f + 0.4f * (-dx - dy) / 34.0f;
                sp_px(x, y, shade(c, f));
            }
        break;
    case K_CANE:
        for (int y = 2; y < 64; y++)
            for (int x = 2; x < 24; x++) {
                bool in = false;
                float u = 0;
                if (y >= 14 && x >= 13 && x <= 19) {
                    in = true;
                    u = (x - 13) / 6.0f;
                } else if (y < 14) {
                    float dx = x - 10, dy = y - 14, r = sqrtf(dx * dx + dy * dy);
                    if (r >= 3.5f && r <= 9.5f && dy <= 0) {
                        in = true;
                        u = (r - 3.5f) / 6.0f;
                    }
                }
                if (!in) continue;
                uint32_t c = ((x + y) / 4) % 2 ? c1 : c2;
                sp_px(x, y, shade(c, 0.6f + 0.6f * sinf(u * (float)M_PI)));
            }
        break;
    case K_FLAG:
        sp_rect(3, 2, 4, 55, 0x9A9AA0);
        for (int y = 3; y < 17; y++)
            for (int x = 5; x < 23; x++) {
                float w = sinf(x * 0.5f + s_track) * 1.5f;
                int yy = (int)(y + w);
                uint32_t c = ((x / 4) + (y / 4)) % 2 ? c1 : c2;
                sp_px(x, yy, shade(c, 0.8f + 0.3f * cosf(x * 0.5f + s_track)));
            }
        break;
    case K_TYRES:
        for (int t = 0; t < 3; t++) {
            int y0 = 2 + t * 10;
            sp_cyl(1, 30, y0, y0 + 8, 0x2A2A2A);
            sp_cyl(1, 30, y0 + 3, y0 + 5, c1);
        }
        break;
    case K_CAN:
        sp_cyl(4, 20, 6, 31, 0x0A84FF);
        sp_cyl(4, 20, 14, 19, 0xFFFFFF);
        sp_ball(12, 6, 8, 3, 0x7AC4FF, false);
        break;
    case K_FLAME:
        for (int y = 0; y < 24; y++)
            for (int x = 0; x < 16; x++) {
                float t = y / 24.0f, w = 7 * (0.3f + 0.7f * t) * (1.2f - t * 0.4f);
                if (fabsf(x - 7.5f) > w) continue;
                sp_px(x, y, fabsf(x - 7.5f) < w * 0.45f && t > 0.3f ? 0xFFF3A0 : 0xFF8A1E);
            }
        break;
    }
}

/* ---------- построение трассы ---------- */

static bool alloc_buffers(void)
{
    if (!s_fb) {
        s_fb = heap_caps_calloc(1, SCR * SCR * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_map = heap_caps_malloc(MAP_W * MAP_W, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_sx = heap_caps_malloc(MAX_S * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_sy = heap_caps_malloc(MAX_S * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_obj = heap_caps_malloc(MAX_OBJ * sizeof(obj_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_spr_buf = heap_caps_malloc(SL_COUNT * SPR_MAXW * SPR_MAXH * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        for (int i = 0; s_spr_buf && i < SL_COUNT; i++) s_spr[i].px = s_spr_buf + i * SPR_MAXW * SPR_MAXH;
    }
    return s_fb && s_map && s_sx && s_sy && s_obj && s_spr_buf;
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

/* закрасить клетки в круге (x, y, r) типом t, если сейчас там один из типов маски */
static void paint_disc(float x, float y, float r, uint8_t t, uint32_t mask)
{
    int cx0 = (int)(x - r) >> CELL_SH, cx1 = (int)(x + r) >> CELL_SH;
    int cy0 = (int)(y - r) >> CELL_SH, cy1 = (int)(y + r) >> CELL_SH;
    for (int cy = cy0; cy <= cy1; cy++)
        for (int cx = cx0; cx <= cx1; cx++) {
            if (cx < 2 || cy < 2 || cx >= MAP_W - 2 || cy >= MAP_W - 2) continue;
            float dx = cx * 4 + 2 - x, dy = cy * 4 + 2 - y;
            uint8_t *m = &s_map[cy * MAP_W + cx];
            if (dx * dx + dy * dy <= r * r && (mask >> *m) & 1) *m = t;
        }
}

#define GRASS_MASK ((1u << T_G1) | (1u << T_G2) | (1u << T_DET))
#define ROAD_MASK  ((1u << T_ROAD) | (1u << T_R2) | (1u << T_LINE))

static void add_obj(float x, float y, int slot, float r, int scale)
{
    if (s_nobj >= MAX_OBJ) return;
    s_obj[s_nobj++] = (obj_t){ x, y, (uint8_t)slot, (uint8_t)scale };
    /* тень на земле — чуть в сторону от солнца, ствол — препятствие */
    paint_disc(x + r * 0.5f, y + r * 0.4f, r * 1.25f, T_SH, GRASS_MASK);
    paint_disc(x, y, r * 0.55f, T_SOLID, GRASS_MASK | (1u << T_SH));
}

static void bake(int ti)
{
    const track_t *tr = &TRACKS[ti];
    const theme_t *th = &THEMES[tr->theme];
    s_th = th;
    build_centerline(tr);

    uint8_t *dist = heap_caps_malloc(MAP_W * MAP_W, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint16_t *near = heap_caps_malloc(MAP_W * MAP_W * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_nobj = 0;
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

    /* озёра (лава, кратеры…) вдали от дороги */
    for (int p = 0, tries = 0; p < th->ponds && tries < 60; tries++) {
        uint32_t h = hash2(ti * 17 + tries, 99);
        float x = 200 + h % 1400, y = 200 + (h >> 12) % 1400, r = 40 + (h >> 24) % 50;
        int c = ((int)y >> CELL_SH) * MAP_W + ((int)x >> CELL_SH);
        if (dist[c] != 255) continue;
        bool ok = true;
        for (int i = 0; i < s_n && ok; i += 4)
            if (hypotf(s_sx[i] - x, s_sy[i] - y) < r + ROAD_HW + 30) ok = false;
        if (!ok) continue;
        paint_disc(x, y, r, T_WATER, GRASS_MASK);
        paint_disc(x + r * 0.4f, y - r * 0.3f, r * 0.7f, T_WATER, GRASS_MASK);
        p++;
    }

    /* декорации на сетке с разбросом */
    for (int gy = 0; gy < WORLD / 48; gy++) {
        for (int gx = 0; gx < WORLD / 48; gx++) {
            uint32_t h = hash2(gx * 7 + ti * 131, gy * 13 + 5);
            if (h % 100 >= th->density) continue;
            float tx = gx * 48 + 6 + (h >> 8) % 36, ty = gy * 48 + 6 + (h >> 16) % 36;
            int ccx = (int)tx >> CELL_SH, ccy = (int)ty >> CELL_SH;
            if (ccx < 3 || ccy < 3 || ccx >= MAP_W - 3 || ccy >= MAP_W - 3) continue;
            if (dist[ccy * MAP_W + ccx] < 80 || s_map[ccy * MAP_W + ccx] == T_WATER) continue;
            int slot = (h >> 4) % 100 < th->b_share ? SL_B : SL_A;
            int kind = slot == SL_A ? th->ka : th->kb;
            float r = kind == K_HOUSE ? 18 : kind == K_ROCK ? 10 : kind == K_HAY ? 9 : 7;
            add_obj(tx, ty, slot, r, 80 + (h >> 24) % 50);
        }
    }
    /* у дороги: шины, флажки или фонари */
    for (int i = 6; i < s_n - 6; i += 9) {
        float tx0, ty0;
        int a = wrap_i(i - 2), b = wrap_i(i + 2);
        tx0 = s_sx[b] - s_sx[a];
        ty0 = s_sy[b] - s_sy[a];
        float l = hypotf(tx0, ty0);
        if ((hash2(i, ti) % 3) == 0) continue;
        float side = (i / 9) % 2 ? 1 : -1, off = ROAD_HW + KERB_W + 14;
        float x = s_sx[i] - ty0 / l * off * side, y = s_sy[i] + tx0 / l * off * side;
        int c = ((int)y >> CELL_SH) * MAP_W + ((int)x >> CELL_SH);
        if (dist[c] < ROAD_HW + KERB_W + 8) continue;   /* другой кусок трассы рядом */
        add_obj(x, y, SL_R, th->kr == K_LAMP ? 3 : 6, 100);
    }

    /* лужи масла / льда на дороге */
    for (int o = 0; o < tr->oil; o++) {
        int i = wrap_i(s_n / 5 + o * s_n * 4 / (5 * tr->oil) + (int)(hash2(o, ti) % 12));
        int j = wrap_i(i + 1);
        float tx = s_sx[j] - s_sx[i], ty = s_sy[j] - s_sy[i], l = hypotf(tx, ty);
        float off = ((int)(hash2(ti, o) % 3) - 1) * ROAD_HW * 0.45f;
        float ox = s_sx[i] - ty / l * off, oy = s_sy[i] + tx / l * off;
        for (int b = 0; b < 3; b++)
            paint_disc(ox + (b - 1) * tx / l * 9, oy + (b - 1) * ty / l * 9, b == 1 ? 10 : 7, T_OIL, ROAD_MASK);
    }
    free(dist);
    free(near);

    /* палитры: обычная и с туманом */
    uint32_t pal[T_COUNT] = {
        th->g1, th->g2, th->det, th->road, shade(th->road, 1.12f), th->line, th->kerb, 0xF2F2F2,
        0xF5F5F5, 0x1A1A1A, th->wall, th->oil, th->water, shade(th->g1, 0.66f), shade(th->g1, 0.6f),
    };
    for (int t = 0; t < T_COUNT; t++) {
        uint16_t c = rgb565(pal[t]);
        s_pal32[t] = c | ((uint32_t)c << 16);
        for (int f = 0; f < FOG_LV; f++) {
            uint16_t cf = rgb565(mix(pal[t], th->fog, f / (float)FOG_LV));
            s_palf[f][t] = cf | ((uint32_t)cf << 16);
        }
    }
    for (int by = 0; by <= HOR / 2; by++)
        s_sky[by] = rgb565(mix(th->sky_top, th->sky_bot, by / (float)(HOR / 2)));
    s_fog16 = rgb565(th->fog);
    s_mtn_far = rgb565(mix(th->mtn, th->fog, 0.55f));
    s_mtn_near = rgb565(th->mtn);
    s_snow = rgb565(0xF4F8FF);
    s_dust = shade(th->g1, 0.8f);
    s_dust16 = rgb565(s_dust);

    /* горы / город на горизонте: высоты по кругу */
    float ph = ti * 1.7f;
    for (int i = 0; i < 1024; i++) {
        float a = i * 2 * (float)M_PI / 1024;
        float h1, h2;
        switch (th->mtn_kind) {
        case 1:   /* острые пики */
            h1 = 26 + 14 * fabsf(sinf(3 * a + ph)) + 9 * fabsf(sinf(7 * a + ph * 2)) + 4 * sinf(17 * a);
            h2 = 10 + 8 * fabsf(sinf(5 * a + ph * 3)) + 4 * sinf(13 * a + 1);
            break;
        case 2: { /* город: прямоугольные дома */
            uint32_t hh = hash2(i / 14, ti), hn = hash2(i / 9 + 500, ti);
            h1 = 14 + hh % 34;
            h2 = 6 + hn % 18;
            break;
        }
        case 3:   /* дюны / пологие холмы */
            h1 = 12 + 7 * sinf(2 * a + ph) + 4 * sinf(5 * a + ph * 2);
            h2 = 5 + 4 * sinf(4 * a + ph * 3) + 2 * sinf(9 * a);
            break;
        default:  /* холмы */
            h1 = 18 + 9 * sinf(3 * a + ph) + 6 * sinf(7 * a + ph * 2) + 3 * sinf(15 * a);
            h2 = 8 + 6 * sinf(5 * a + ph * 3) + 3 * sinf(11 * a + 1);
            break;
        }
        s_mtn1[i] = (uint8_t)fmaxf(2, h1);
        s_mtn2[i] = (uint8_t)fmaxf(1, h2);
    }

    /* картинки */
    sprite_make(&s_spr[SL_A], th->ka, th->ca1, th->ca2);
    sprite_make(&s_spr[SL_B], th->kb, th->cb1, th->cb2);
    sprite_make(&s_spr[SL_R], th->kr, th->cr1, th->cr2);
    sprite_make(&s_spr[SL_CAN], K_CAN, 0, 0);
    sprite_make(&s_spr[SL_FLAME], K_FLAME, 0, 0);

    /* мини-карта */
    s_mmn = 0;
    for (int i = 0; i < s_n && s_mmn < (int)sizeof(s_mmx); i += 4) {
        s_mmx[s_mmn] = (int8_t)((s_sx[i] - WORLD / 2) * MM_R / (WORLD / 2));
        s_mmy[s_mmn++] = (int8_t)((s_sy[i] - WORLD / 2) * MM_R / (WORLD / 2));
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
    for (int bx = 0; bx < SCR / 2; bx++) s_colang[bx] = atanf((bx * 2 + 1 - GU_C) / FOCAL);
}

static inline bool in_circle(int x, int y)
{
    if ((unsigned)y >= SCR) return false;
    int by = y >> 1;
    return x >= s_row0[by] * 2 && x < s_row1[by] * 2;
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

/* Вид сверху (меню): вся трасса, притемнённая */
static void render_flat(float cam_x, float cam_y, float k)
{
    const int st = s_stride / 2;
    int32_t du = (int32_t)(2 * k * 65536);
    uint32_t pal[T_COUNT];
    for (int t = 0; t < T_COUNT; t++) pal[t] = (s_pal32[t] >> 1) & 0x7BEF7BEF;
    for (int by = 0; by < SCR / 2; by++) {
        int bx0 = s_row0[by], bx1 = s_row1[by];
        int32_t wx = (int32_t)((cam_x + k * (bx0 * 2 + 1 - GU_C)) * 65536);
        int32_t wy = (int32_t)((cam_y + k * (by * 2 + 1 - GU_C)) * 65536);
        uint32_t *r0 = (uint32_t *)(s_fb + by * 2 * st) + bx0;
        uint32_t *r1 = (uint32_t *)(s_fb + (by * 2 + 1) * st) + bx0;
        uint32_t cy = (uint32_t)(wy >> (16 + CELL_SH));
        for (int bx = bx0; bx < bx1; bx++) {
            uint32_t cx = (uint32_t)(wx >> (16 + CELL_SH));
            uint32_t col = (cx < MAP_W && cy < MAP_W) ? pal[s_map[cy * MAP_W + cx]] : 0;
            *r0++ = col;
            *r1++ = col;
            wx += du;
        }
    }
}

/* Небо и земля в перспективе */
static void render_ground(int hor)
{
    const int st = s_stride / 2;
    const float c = s_cf, sn = s_cr;          /* f = (sn, -c), r = (c, sn) */
    const uint8_t *map = s_map;
    const theme_t *th = s_th;
    int abase = (int)(s_cam_a * 1024 / (2 * (float)M_PI));
    for (int by = 0; by < SCR / 2; by++) {
        int bx0 = s_row0[by], bx1 = s_row1[by];
        if (bx1 <= bx0) continue;
        uint32_t *r0 = (uint32_t *)(s_fb + by * 2 * st) + bx0;
        uint32_t *r1 = (uint32_t *)(s_fb + (by * 2 + 1) * st) + bx0;
        float y = by * 2 + 1;
        float dy = y - hor;
        if (dy < 2.5f) {
            /* небо: градиент, горы, звёзды */
            int sky_i = by < HOR / 2 ? by : HOR / 2;
            uint16_t skyc = s_sky[sky_i];
            int up = (int)(hor - y);                /* пикселей над горизонтом */
            for (int bx = bx0; bx < bx1; bx++) {
                int ai = (abase + (int)(s_colang[bx] * 1024 / (2 * (float)M_PI))) & 1023;
                uint16_t col = skyc;
                int h1 = s_mtn1[ai], h2 = s_mtn2[ai];
                if (up < h2) col = s_mtn_near;
                else if (up < h1) col = (th->mtn_kind == 1 && up > h1 - 5 && h1 > 34) ? s_snow : s_mtn_far;
                else if (th->night && hash2(ai >> 1, by) % 53 == 0) col = 0xFFFF;
                if (th->mtn_kind == 2 && up < h1 && up >= h2 && hash2(ai >> 1, up >> 2) % 7 == 0)
                    col = rgb565(0xFFD27A);     /* окна города */
                uint32_t c2 = col | ((uint32_t)col << 16);
                *r0++ = c2;
                *r1++ = c2;
            }
            continue;
        }
        float z = CAM_H * FOCAL / dy;
        if (z > Z_MAX) {
            uint32_t f2 = s_fog16 | ((uint32_t)s_fog16 << 16);
            for (int bx = bx0; bx < bx1; bx++) {
                *r0++ = f2;
                *r1++ = f2;
            }
            continue;
        }
        int lv = z < Z_FOG ? 0 : (int)((z - Z_FOG) / (Z_MAX - Z_FOG) * FOG_LV);
        if (lv >= FOG_LV) lv = FOG_LV - 1;
        const uint32_t *pal = s_palf[lv];
        float k = z / FOCAL;
        float x0 = (bx0 * 2 + 1 - GU_C) * k;
        float wxf = s_cam_x + sn * z + c * x0, wyf = s_cam_y - c * z + sn * x0;
        int32_t wx = (int32_t)(wxf * 65536), wy = (int32_t)(wyf * 65536);
        int32_t du = (int32_t)(2 * k * c * 65536), dv = (int32_t)(2 * k * sn * 65536);
        for (int bx = bx0; bx < bx1; bx++) {
            uint32_t cx = (uint32_t)(wx >> (16 + CELL_SH)), cy = (uint32_t)(wy >> (16 + CELL_SH));
            uint32_t col = (cx < MAP_W && cy < MAP_W) ? pal[map[cy * MAP_W + cx]] : pal[T_G2];
            *r0++ = col;
            *r1++ = col;
            wx += du;
            wy += dv;
        }
    }
}

/* мир → камера: z — вперёд, x — вправо */
static inline void to_cam(float wx, float wy, float *z, float *x)
{
    float dx = wx - s_cam_x, dy = wy - s_cam_y;
    *z = dx * s_cr - dy * s_cf;
    *x = dx * s_cf + dy * s_cr;
}

static int fog_of(float z)
{
    if (z < Z_FOG) return 0;
    int t = (int)((z - Z_FOG) / (Z_MAX - Z_FOG) * 32);
    return t > 32 ? 32 : t;
}

/* картинка стоит на земле в точке камеры (z, x), высота в мире wh*scale */
static void draw_sprite(const sprite_t *sp, float z, float x, float scale, float lift, int hor)
{
    float k = FOCAL / z;
    float hs = sp->wh * scale * k, ws = hs * sp->w / sp->h;
    if (hs < 2) return;
    float sx = GU_C + x * k, sy = hor + (CAM_H - lift) * k;
    int x0 = (int)(sx - ws / 2), x1 = (int)(sx + ws / 2), y0 = (int)(sy - hs), y1 = (int)sy;
    if (x1 < 0 || x0 >= SCR || y1 < 0 || y0 >= SCR) return;
    int fog = fog_of(z);
    int32_t du = (int32_t)(sp->w * 65536.0f / ws), dv = (int32_t)(sp->h * 65536.0f / hs);
    int ya = y0 < 0 ? 0 : y0, yb = y1 >= SCR ? SCR - 1 : y1;
    for (int y = ya; y <= yb; y++) {
        int v = (int)(((int64_t)(y - y0) * dv) >> 16);
        if (v >= sp->h) v = sp->h - 1;
        const uint16_t *row = sp->px + v * sp->w;
        int by = y >> 1, lo = s_row0[by] * 2, hi = s_row1[by] * 2;
        int xa = x0 < lo ? lo : x0, xb = x1 >= hi ? hi - 1 : x1;
        uint16_t *dst = s_fb + y * (s_stride / 2);
        int32_t u = (xa - x0) * du;
        for (int xx = xa; xx <= xb; xx++, u += du) {
            int ui = u >> 16;
            if (ui >= sp->w) break;
            uint16_t c = row[ui];
            if (!c) continue;
            dst[xx] = fog ? mix16(c, s_fog16, fog) : c;
        }
    }
}

/*
 * Машина из слоёв. Слой задаётся функцией «цвет в точке (lx, ly) на высоте h»:
 * lx — вправо, ly — назад (единицы мира). Слои кладутся снизу вверх,
 * каждый смещён на экране вверх — получается объём.
 */
enum { M_NONE, M_TYRE, M_UNDER, M_BODY_D, M_BODY, M_BODY_L, M_STRIPE, M_GLASS, M_HEAD, M_TAIL, M_COUNT };
#define CT_W   32                         /* таблица слоёв: 2 клетки на единицу мира */
#define CT_H   58
#define CT_L   9
static uint8_t *s_cartab;                 /* CT_L × CT_H × CT_W материалов */

static uint8_t car_mat(int h, float lx, float ly)
{
    float ax = fabsf(lx), ay = fabsf(ly);
    const float hw = CAR_W / 2, hl = CAR_L / 2;
    bool wheel = ax >= hw - 2.5f && ax < hw + 0.2f && fabsf(ay - 8.5f) < 3.6f;
    if (h <= 1) {                                 /* колёса и днище */
        if (wheel) return M_TYRE;
        if (ax < hw - 1.5f && ay < hl - 1) return M_UNDER;
        return M_NONE;
    }
    if (h <= 5) {                                 /* кузов */
        if (ax >= hw || ay >= hl || (ax > hw - 1.8f && ay > hl - 1.8f))
            return h <= 3 && wheel ? M_TYRE : M_NONE;
        if (h >= 3 && ly < -hl + 1.4f && ax > hw - 4.5f && ax < hw - 1.2f) return M_HEAD;
        if (h >= 3 && ly > hl - 1.4f && ax > hw - 4.5f) return M_TAIL;
        if (h == 5 && ax < 1.3f) return M_STRIPE;
        return h >= 4 ? M_BODY : M_BODY_D;
    }
    if (h <= 8) {                                 /* кабина со стёклами, крыша */
        float cw = hw - 1.2f - (h - 6) * 0.5f;
        if (ax < cw && ly > -4.5f + (h - 6) * 0.6f && ly < 6.5f - (h - 6) * 0.4f) {
            if (h == 8) return ax < 1.3f ? M_STRIPE : M_BODY_L;
            return M_GLASS;
        }
        if (h == 6 && ax < hw - 0.5f && ay < hl - 0.5f) return ax < 1.3f ? M_STRIPE : M_BODY_L;  /* капот */
    }
    return M_NONE;
}

static void cartab_build(void)
{
    if (s_cartab) return;
    s_cartab = heap_caps_malloc(CT_L * CT_H * CT_W, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_cartab) return;
    for (int h = 0; h < CT_L; h++)
        for (int j = 0; j < CT_H; j++)
            for (int i = 0; i < CT_W; i++)
                s_cartab[(h * CT_H + j) * CT_W + i] =
                    car_mat(h, (i + 0.5f) / 2 - CT_W / 4.0f, (j + 0.5f) / 2 - CT_H / 4.0f);
}

static void draw_car(const car_t *c, float z0, float x0, int hor)
{
    if (z0 < Z_NEAR) return;
    float k = FOCAL / z0;
    float sx0 = GU_C + x0 * k, sy0 = hor + CAM_H * k;
    if (sx0 < -60 || sx0 > SCR + 60 || sy0 < -60 || sy0 > SCR + 80) return;
    /* поворот машины относительно камеры: локальные оси в координатах камеры */
    float ra = c->a - s_cam_a, cr = cosf(ra), sr = sinf(ra);
    /* lx (вправо) → камера: (z, x) += lx * (sr, cr); ly (назад) → (−cr, sr) */
    /* экранные смещения: dsx = k*dx − k*x0/z0*dz, dsy = −CAM_H*k/z0*dz */
    float jx_z = -k * x0 / z0, jy_z = -CAM_H * k / z0;
    float m00 = k * cr + jx_z * sr, m01 = k * sr + jx_z * (-cr);    /* dsx = m00*lx + m01*ly */
    float m10 = jy_z * sr, m11 = jy_z * (-cr);                       /* dsy = m10*lx + m11*ly */
    float det = m00 * m11 - m01 * m10;
    if (fabsf(det) < 1e-4f) return;
    float i00 = m11 / det, i01 = -m01 / det, i10 = -m10 / det, i11 = m00 / det;
    float ext = fabsf(m00) * 8 + fabsf(m01) * 14.5f, eyt = fabsf(m10) * 8 + fabsf(m11) * 14.5f;
    int fog = fog_of(z0);
    uint16_t pal[M_COUNT] = {
        0, rgb565(0x151515), rgb565(0x202020), rgb565(shade(c->body, 0.62f)), rgb565(c->body),
        rgb565(shade(c->body, 1.25f)), rgb565(c->stripe), rgb565(0x1C2A3A), rgb565(0xFFFFD0), rgb565(0xD01818),
    };
    uint16_t pside[M_COUNT];
    for (int m = 0; m < M_COUNT; m++) {
        if (fog) pal[m] = mix16(pal[m], s_fog16, fog);
        pside[m] = (pal[m] >> 1 & 0x7BEF) + (pal[m] >> 2 & 0x39E7);   /* бока темнее */
    }
    if (!s_cartab) return;
    float hstep = k;                              /* пикселей на единицу высоты */

    /* тень */
    for (int y = (int)(sy0 - eyt); y <= (int)(sy0 + eyt) + 1; y++)
        for (int x = (int)(sx0 - ext); x <= (int)(sx0 + ext) + 1; x++) {
            float dx = x - sx0 - 2, dy = y - sy0;
            float lx = i00 * dx + i01 * dy, ly = i10 * dx + i11 * dy;
            if (fabsf(lx) < CAR_W / 2 + 1 && fabsf(ly) < CAR_L / 2 + 1) px_dark(x, y);
        }
    /* слои: высота 0..8; каждая точка слоя тянется вниз на толщину слоя
     * (бок темнее, верх — свой цвет), так что щелей между слоями нет */
    int run = (int)ceilf(hstep);
    int xa = (int)(sx0 - ext), xb = (int)(sx0 + ext) + 1;
    const int st = s_stride / 2;
    for (int h = 0; h <= 8; h++) {
        float lift = (h + 1) * hstep;
        int ya = (int)(sy0 - lift - eyt), yb = (int)(sy0 - lift + eyt) + 1;
        for (int y = ya; y <= yb; y++) {
            float dy = y + 0.5f - (sy0 - lift);
            float dx0 = xa + 0.5f - sx0;
            float lx = i00 * dx0 + i01 * dy, ly = i10 * dx0 + i11 * dy;
            const uint8_t *tab = s_cartab + h * CT_H * CT_W;
            for (int x = xa; x <= xb; x++, lx += i00, ly += i10) {
                int ti = (int)(lx * 2 + CT_W / 2 + 64) - 64, tj = (int)(ly * 2 + CT_H / 2 + 64) - 64;
                if ((unsigned)ti >= CT_W || (unsigned)tj >= CT_H) continue;
                int m = tab[tj * CT_W + ti];
                if (!m) continue;
                uint16_t col = pal[m], side = pside[m];
                if (in_circle(x, y)) s_fb[y * st + x] = col;
                for (int r = 1; r <= run; r++)
                    if (in_circle(x, y + r)) s_fb[(y + r) * st + x] = side;
            }
        }
    }
    if (c->nitro_t > 0) {
        float bz, bx;
        to_cam(c->x - sinf(c->a) * 17, c->y + cosf(c->a) * 17, &bz, &bx);
        if (bz > Z_NEAR) draw_sprite(&s_spr[SL_FLAME], bz, bx, frand(0.8f, 1.3f), 1, hor);
    }
}

static void draw_part(const part_t *p, float z, float x, int hor)
{
    float k = FOCAL / z;
    int sx = (int)(GU_C + x * k), sy = (int)(hor + (CAM_H - 3) * k);
    int r = (int)(k * (p->t < p->life * 0.5f ? 2.5f : 1.5f));
    if (r < 1) r = 1;
    if (r > 6) r = 6;
    for (int y = -r; y < r; y++)
        for (int xx = -r; xx < r; xx++) px_set(sx + xx, sy + y, p->col);
}

static void vis_add(float z, float x, int kind, int id)
{
    if (s_nvis >= MAX_VIS || z < (kind == 1 ? Z_NEAR : CAM_BACK) || z > Z_MAX) return;
    if (fabsf(x) > z * 1.15f + 60) return;          /* вне поля зрения */
    s_vis[s_nvis++] = (vis_t){ z, x, (int16_t)kind, (int16_t)id };
}

static int vis_cmp(const void *a, const void *b)
{
    float za = ((const vis_t *)a)->z, zb = ((const vis_t *)b)->z;
    return za < zb ? 1 : za > zb ? -1 : 0;
}

static void draw_minimap(void)
{
    /* затемнённый круг */
    for (int y = -MM_R - 4; y <= MM_R + 4; y++)
        for (int x = -MM_R - 4; x <= MM_R + 4; x++)
            if (x * x + y * y <= (MM_R + 4) * (MM_R + 4)) px_dark(MM_X + x, MM_Y + y);
    uint16_t lc = rgb565(0xC8C8D0);
    for (int i = 0; i < s_mmn; i++) {
        px_set(MM_X + s_mmx[i], MM_Y + s_mmy[i], lc);
        px_set(MM_X + s_mmx[i] + 1, MM_Y + s_mmy[i], lc);
    }
    for (int k = N_CARS - 1; k >= 0; k--) {
        int x = MM_X + (int)((s_car[k].x - WORLD / 2) * MM_R / (WORLD / 2));
        int y = MM_Y + (int)((s_car[k].y - WORLD / 2) * MM_R / (WORLD / 2));
        int r = k == 0 ? 3 : 2;
        uint16_t c = rgb565(s_car[k].body);
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx++)
                if (dx * dx + dy * dy <= r * r) px_set(x + dx, y + dy, k == 0 && dx * dx + dy * dy == r * r ? 0xFFFF : c);
    }
}

static void render_race(void)
{
    s_cf = cosf(s_cam_a);
    s_cr = sinf(s_cam_a);
    int hor = HOR + (s_shake > 0 ? (int)frand(-s_shake, s_shake) : 0);
    render_ground(hor);

    s_nvis = 0;
    for (int i = 0; i < s_nobj; i++) {
        float z, x;
        to_cam(s_obj[i].x, s_obj[i].y, &z, &x);
        vis_add(z, x, 0, i);
    }
    for (int k = 0; k < N_CARS; k++) {
        float z, x;
        to_cam(s_car[k].x, s_car[k].y, &z, &x);
        vis_add(z, x, 1, k);
    }
    for (int i = 0; i < N_PICK; i++) {
        if (!s_pick[i].on) continue;
        float z, x;
        to_cam(s_pick[i].x, s_pick[i].y, &z, &x);
        vis_add(z, x, 2, i);
    }
    for (int i = 0; i < N_PART; i++) {
        if (!s_part[i].on) continue;
        float z, x;
        to_cam(s_part[i].x, s_part[i].y, &z, &x);
        vis_add(z, x, 3, i);
    }
    qsort(s_vis, s_nvis, sizeof(vis_t), vis_cmp);
    for (int i = 0; i < s_nvis; i++) {
        vis_t *v = &s_vis[i];
        switch (v->kind) {
        case 0: {
            const obj_t *o = &s_obj[v->id];
            draw_sprite(&s_spr[o->slot], v->z, v->x, o->scale / 100.0f, 0, hor);
            break;
        }
        case 1:
            draw_car(&s_car[v->id], v->z, v->x, hor);
            break;
        case 2:
            draw_sprite(&s_spr[SL_CAN], v->z, v->x, 1.0f, 4 + 3 * sinf(s_t * 5 + v->id), hor);
            break;
        default:
            draw_part(&s_part[v->id], v->z, v->x, hor);
            break;
        }
    }
    draw_minimap();
    lv_obj_invalidate(s_canvas);
}

/* Меню: вся трасса сверху, декорации точками */
static void render_overview(void)
{
    float k = 4.6f;
    render_flat(WORLD / 2, WORLD / 2, k);
    for (int i = 0; i < s_nobj; i++) {
        const obj_t *o = &s_obj[i];
        int sx = (int)(GU_C + (o->x - WORLD / 2) / k), sy = (int)(GU_C + (o->y - WORLD / 2) / k);
        const sprite_t *sp = &s_spr[o->slot];
        uint16_t c = sp->px[(sp->h / 3) * sp->w + sp->w / 2];
        if (!c) c = sp->px[(sp->h - 2) * sp->w + sp->w / 2];
        c = (c >> 1) & 0x7BEF;
        px_set(sx, sy, c);
        px_set(sx + 1, sy, c);
        px_set(sx, sy + 1, c);
        px_set(sx + 1, sy + 1, c);
    }
    float sx = GU_C + (s_sx[0] - WORLD / 2) / k, sy = GU_C + (s_sy[0] - WORLD / 2) / k;
    for (int y = -6; y <= 6; y++)
        for (int x = -6; x <= 6; x++)
            if (x * x + y * y <= 36) px_set((int)sx + x, (int)sy + y, x * x + y * y > 16 ? 0xFFFF : rgb565(0xFFD60A));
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
    bool water = surf == T_WATER, grass = grassy(surf) || water, oil = surf == T_OIL;
    float vmax = (water ? V_WATER : grass ? V_GRASS : V_MAX) * c->power;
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
        uint32_t dust = water ? s_th->water : s_dust;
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

/* камера позади машины игрока, поворачивается за ней с небольшой задержкой */
static void cam_follow(float dt)
{
    car_t *me = &s_car[0];
    if (dt > 0) s_cam_a = gu_wrap(s_cam_a + gu_wrap(me->a - s_cam_a) * fminf(1, dt * 5));
    s_cam_x = me->x - sinf(s_cam_a) * CAM_BACK;
    s_cam_y = me->y + cosf(s_cam_a) * CAM_BACK;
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
    lv_label_set_text_fmt(s_lap, "круг %d/%d", lap, LAPS);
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
                   : fminf(1.14f, 0.89f + 0.018f * s_track + 0.05f * s_lvl + 0.02f * (k - 1));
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
    s_cam_a = s_car[0].a;
    cam_follow(0);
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
    cam_follow(dt);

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
    cartab_build();

    s_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(s_canvas, s_fb, SCR, SCR, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(s_canvas, 0, 0);
    lv_obj_remove_flag(s_canvas, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    s_stride = lv_canvas_get_draw_buf(s_canvas)->header.stride;

    s_speed_arc = gu_arc(scr, 222, 7, 0x64D2FF, true);

    s_pos = hud_label(scr, &pip_font_44, 0xFFFFFF);
    lv_obj_align(s_pos, LV_ALIGN_TOP_MID, -112, 44);
    s_lap = hud_label(scr, &pip_font_20, 0xE0E0E8);
    lv_obj_align(s_lap, LV_ALIGN_TOP_MID, 112, 60);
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
    lv_obj_align(s_count, LV_ALIGN_CENTER, 0, -30);
    s_msg = hud_label(scr, &pip_font_28, 0xFFFFFF);
    lv_obj_align(s_msg, LV_ALIGN_CENTER, 0, -30);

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
