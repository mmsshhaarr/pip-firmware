/*
 * «Аркады»: сборник коротких аркадных игр с общим меню, рекордами и движком.
 *
 *   arcade_app.c — меню-карусель, пауза, конец игры, рекорды, касания;
 *   arc_gfx.c    — рисование: сглаженные фигуры, спрайты и текст прямо в кадр;
 *   g_*.c        — сами игры, каждая описывает себя структурой arc_game_t.
 *
 * Как устроен кадр. Есть два буфера 466×466: фон и экран. Игра один раз рисует
 * фон (между ar_bg_begin и ar_bg_end), а каждый кадр — только подвижное. Экран
 * поделён на клетки 32×32; движок помнит, какие клетки задеты, восстанавливает
 * в них фон и отдаёт дисплею только изменившееся — поэтому игры идут плавно.
 */
#pragma once
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "esp_random.h"
#include "pip_os.h"

#define AR_W   PIP_SCREEN_SIZE
#define AR_C   ((float)PIP_CENTER)
#define AR_PI  3.14159265f

/* ---------- игра ---------- */

typedef enum { AR_DOWN, AR_MOVE, AR_UP } ar_touch_t;

/* Обложка игры в меню: AR_COVER×AR_COVER, палитра 256 цветов RGB565 + номера цветов.
 * Рисуется в tools/icons (render.py, pack.py), лежит в main/icons/cover_*.c */
#define AR_COVER 248
typedef struct {
    const uint16_t *pal;
    const uint8_t *px;
} ar_cover_t;

typedef struct {
    const char *name;
    const char *how;                 /* как играть, 2–3 короткие строки */
    const char *key;                 /* ключ рекорда в хранилище, до 15 символов */
    uint32_t color;
    bool (*init)(void);              /* новая игра; false — не хватило памяти */
    void (*step)(float dt);
    void (*draw)(void);
    void (*touch)(ar_touch_t ev, float x, float y);
    void (*art)(float x, float y, float t);   /* живая картинка в меню, радиус ~105 */
    const ar_cover_t *cover;         /* картинка вместо art(); NULL — рисует art() */
} arc_game_t;

extern const arc_game_t arc_pinball, arc_bricks, arc_bubbles, arc_slimes, arc_moles, arc_bombs, arc_eggs;
extern const arc_game_t arc_slice, arc_vortex, arc_stack, arc_knives, arc_warp, arc_rocks, arc_bun, arc_hamster, arc_roll, arc_beads, arc_flask, arc_bridge;

/* ---------- услуги оболочки (arcade_app.c) ---------- */

extern int ar_score;
void ar_over(void);                                   /* игра окончена */
void ar_save(void);                                   /* запомнить счёт, если рекорд; игра идёт дальше */
void ar_pop(float x, float y, uint32_t color, const char *text);   /* всплывающая надпись */
void ar_title(const char *text, uint32_t color);      /* крупная надпись на секунду */
void ar_burst(float x, float y, int n, uint32_t color, float speed); /* искры */
void ar_shake(float k);                               /* тряхнуть картинку, k — пиксели */
void ar_hud(int y, int lives);                        /* счёт и сердечки (lives < 0 — без них) */
void *ar_alloc(size_t size);                          /* память до выхода из игры, обнулена */
/* Звук: обычный пропускается, если ещё играет прежний; важный — обрывает его */
void ar_beep(int hz, int ms);
void ar_beep2(int hz1, int hz2, int ms);              /* важный: два тона подряд */
void ar_jingle(bool good);

/* ---------- рисование (arc_gfx.c) ---------- */

typedef struct {
    int w, h;
    uint16_t *px;
    uint8_t *a;                      /* 0..32 */
} ar_sprite_t;

bool ar_gfx_open(lv_obj_t *scr);     /* создать холст; память освободится вместе с экраном */
void ar_frame_begin(void);
void ar_frame_end(void);
void ar_bg_begin(void);              /* дальше рисуем в фон */
void ar_bg_end(void);
void ar_bg_radial(uint32_t inner, uint32_t outer);    /* залить фон плавным кругом */
void ar_bg_changed(int x0, int y0, int x1, int y1);   /* фон поменяли напрямую */
uint16_t *ar_pixels(void);           /* текущий буфер, AR_W пикселей в строке */
void ar_touched(int x0, int y0, int x1, int y1);      /* прямо в буфер нарисовано тут */

void ar_alpha(float a);              /* прозрачность следующих фигур, 0..1 */
void ar_offset(float x, float y);    /* сдвиг следующих фигур */
void ar_offset_get(int *x, int *y);  /* тот же сдвиг для тех, кто пишет прямо в ar_pixels() */
void ar_clip_bottom(float y);        /* не рисовать ниже y (AR_W — без ограничения) */
void ar_disc(float x, float y, float r, uint32_t c);
void ar_ellipse(float x, float y, float rx, float ry, uint32_t c);
void ar_ring(float x, float y, float r, float w, uint32_t c);
void ar_glow(float x, float y, float r, uint32_t c);
void ar_line(float x0, float y0, float x1, float y1, float w, uint32_t c);
void ar_arc(float x, float y, float r, float w, float a0, float a1, uint32_t c);
void ar_rect(float x, float y, float w, float h, float r, uint32_t c);   /* x, y — центр */
void ar_star(float x, float y, float r, float rot, uint32_t c);
void ar_poly(const float *xy, int n, uint32_t c);        /* выпуклый многоугольник, n до 16, xy — x0 y0 x1 y1… */
void ar_half(float x, float y, float r, float a, uint32_t c);   /* половина круга от угла a до a + 180° */
bool ar_ball_make(ar_sprite_t *s, float r, uint32_t c);  /* блестящий шарик */
void ar_blit(const ar_sprite_t *s, float x, float y);    /* x, y — центр */
void ar_cover(const ar_cover_t *c, float x, float y, float r, float dx, float dy); /* круг радиуса r, картинка внутри сдвинута на dx, dy */
void ar_text(float x, float y, const lv_font_t *f, uint32_t c, const char *text); /* центр строки */
int  ar_text_width(const lv_font_t *f, const char *text);

uint16_t ar_565(uint32_t c);
uint32_t ar_mix(uint32_t a, uint32_t b, float k);        /* k = 0 → a, 1 → b */

uint32_t ar_hue(float h, float sat, float v);            /* цвет по кругу: h по модулю 1 */

/* ---------- мелочи ---------- */

static inline float ar_rnd(float lo, float hi)
{
    return lo + (hi - lo) * (float)(esp_random() % 10001) / 10000.0f;
}
static inline int ar_irnd(int n) { return (int)(esp_random() % (uint32_t)n); }
static inline float ar_clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float ar_wrap(float a)
{
    while (a > AR_PI) a -= 2 * AR_PI;
    while (a < -AR_PI) a += 2 * AR_PI;
    return a;
}
