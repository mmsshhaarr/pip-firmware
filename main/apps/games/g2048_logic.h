/*
 * Правила 2048 без экрана и железа: сдвиг, слияние, новая плитка, конец игры.
 * Клетка хранит степень двойки (0 — пусто, 1 — «2», 11 — «2048»), индекс = ряд * 4 + столбец.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define G48_N        4
#define G48_CELLS    (G48_N * G48_N)
#define G48_MAX_EXP  17             /* 131072 — больше на поле 4×4 собрать нельзя */

typedef enum { G48_LEFT, G48_RIGHT, G48_UP, G48_DOWN } g48_dir_t;

typedef struct {
    uint8_t from, to, exp;          /* откуда и куда едет плитка (from == to — стоит) */
} g48_slide_t;

typedef struct {
    g48_slide_t slide[G48_CELLS];   /* все плитки, что были на поле до хода */
    int      count;
    bool     merged[G48_CELLS];     /* в этих клетках получилась новая плитка */
    uint32_t gained;                /* очки за ход */
    int      top;                   /* старшая из получившихся плиток, 0 — слияний не было */
} g48_move_t;

/* Клетка номер k (от края, к которому едем) в линии line */
static inline int g48_cell(g48_dir_t d, int line, int k)
{
    switch (d) {
    case G48_LEFT:  return line * G48_N + k;
    case G48_RIGHT: return line * G48_N + (G48_N - 1 - k);
    case G48_UP:    return k * G48_N + line;
    default:        return (G48_N - 1 - k) * G48_N + line;
    }
}

/* Сдвинуть поле. false — в эту сторону хода нет, поле не изменилось. */
static inline bool g48_move(uint8_t cell[G48_CELLS], g48_dir_t d, g48_move_t *m)
{
    uint8_t out[G48_CELLS] = {0};
    bool changed = false;
    memset(m, 0, sizeof(*m));
    for (int line = 0; line < G48_N; line++) {
        int put = 0;                /* первая свободная клетка у края */
        for (int k = 0; k < G48_N; k++) {
            int from = g48_cell(d, line, k);
            uint8_t v = cell[from];
            if (!v) continue;
            int prev = put ? g48_cell(d, line, put - 1) : -1;
            int to;
            if (prev >= 0 && out[prev] == v && !m->merged[prev] && v < G48_MAX_EXP) {
                to = prev;          /* каждая плитка складывается только раз за ход */
                out[to] = v + 1;
                m->merged[to] = true;
                m->gained += 1UL << (v + 1);
                if (v + 1 > m->top) m->top = v + 1;
            } else {
                to = g48_cell(d, line, put++);
                out[to] = v;
            }
            if (to != from) changed = true;
            m->slide[m->count++] = (g48_slide_t){(uint8_t)from, (uint8_t)to, v};
        }
    }
    if (changed) memcpy(cell, out, sizeof(out));
    return changed;
}

/* Новая плитка в случайной пустой клетке: «2» в 90 % случаев, иначе «4». −1 — места нет. */
static inline int g48_spawn(uint8_t cell[G48_CELLS], uint32_t rnd_place, uint32_t rnd_value)
{
    int empty[G48_CELLS], n = 0;
    for (int i = 0; i < G48_CELLS; i++)
        if (!cell[i]) empty[n++] = i;
    if (!n) return -1;
    int at = empty[rnd_place % n];
    cell[at] = rnd_value % 10 == 0 ? 2 : 1;
    return at;
}

static inline bool g48_can_move(const uint8_t cell[G48_CELLS])
{
    for (int i = 0; i < G48_CELLS; i++) {
        if (!cell[i]) return true;
        if (cell[i] == G48_MAX_EXP) continue;
        if (i % G48_N < G48_N - 1 && cell[i] == cell[i + 1]) return true;
        if (i < G48_CELLS - G48_N && cell[i] == cell[i + G48_N]) return true;
    }
    return false;
}

static inline int g48_top(const uint8_t cell[G48_CELLS])
{
    int top = 0;
    for (int i = 0; i < G48_CELLS; i++)
        if (cell[i] > top) top = cell[i];
    return top;
}
