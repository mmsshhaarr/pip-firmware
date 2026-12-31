/*
 * «Реакция»: дождитесь, пока круг станет зелёным, и сразу коснитесь экрана.
 * Игра — 5 попыток, результат — среднее время. Пять лучших результатов
 * хранятся в памяти часов (таблица рекордов).
 */
#include <stdio.h>
#include <string.h>
#include "esp_random.h"
#include "esp_timer.h"
#include "game_util.h"

#define ROUNDS   5
#define TOP_N    5
#define CIRCLE_D 290

typedef enum { ST_IDLE, ST_WAIT, ST_GO, ST_SHOW, ST_EARLY, ST_DONE } state_t;

static lv_obj_t *s_circle, *s_big, *s_small, *s_title;
static lv_timer_t *s_tick;
static state_t s_state;
static int64_t s_go_us;
static uint32_t s_next_ms;
static int s_round, s_times[ROUNDS];
static uint32_t s_top[TOP_N];

static void load_top(void)
{
    char key[8];
    for (int i = 0; i < TOP_N; i++) {
        snprintf(key, sizeof(key), "rx_%d", i);
        s_top[i] = pip_store_get(key, 0);
    }
}

/* Вставить результат в таблицу; вернуть место (0..4) или -1 */
static int add_top(uint32_t ms)
{
    int pos = -1;
    for (int i = 0; i < TOP_N; i++) {
        if (s_top[i] == 0 || ms < s_top[i]) {
            pos = i;
            break;
        }
    }
    if (pos < 0) return -1;
    memmove(&s_top[pos + 1], &s_top[pos], (TOP_N - 1 - pos) * sizeof(uint32_t));
    s_top[pos] = ms;
    char key[8];
    for (int i = pos; i < TOP_N; i++) {
        snprintf(key, sizeof(key), "rx_%d", i);
        pip_store_set(key, s_top[i]);
    }
    return pos;
}

static void set_circle(uint32_t color)
{
    lv_obj_set_style_bg_color(s_circle, lv_color_hex(color), 0);
}

static void show_idle(void)
{
    s_state = ST_IDLE;
    set_circle(0x2C2C34);
    lv_label_set_text(s_title, "Коснись — старт");
    lv_label_set_text(s_big, "");
    char buf[160] = "Рекорды\n";
    if (!s_top[0]) strcat(buf, "пока нет");
    for (int i = 0; i < TOP_N && s_top[i]; i++) {
        char line[24];
        snprintf(line, sizeof(line), "%d.  %lu мс\n", i + 1, (unsigned long)s_top[i]);
        strcat(buf, line);
    }
    lv_label_set_text(s_small, buf);
}

static void start_wait(void)
{
    s_state = ST_WAIT;
    set_circle(0xC62828);
    lv_label_set_text_fmt(s_title, "Попытка %d из %d", s_round + 1, ROUNDS);
    lv_label_set_text(s_big, "");
    lv_label_set_text(s_small, "Жди зелёный…");
    s_next_ms = lv_tick_get() + 1500 + esp_random() % 3000;
}

static void finish(void)
{
    uint32_t sum = 0;
    for (int i = 0; i < ROUNDS; i++) sum += s_times[i];
    uint32_t avg = sum / ROUNDS;
    int place = add_top(avg);
    s_state = ST_DONE;
    pip_pet_do(PIP_PET_GAME, NULL);   /* поиграли — PIP веселее */
    set_circle(place == 0 ? 0xB8860B : 0x2C2C34);
    lv_label_set_text(s_title, "Коснись — ещё раз");
    lv_label_set_text_fmt(s_big, "%lu", (unsigned long)avg);
    if (place == 0) {
        lv_label_set_text(s_small, "мс в среднем\nНовый рекорд!");
        pip_sound_tone(523, 100);
        pip_sound_tone(659, 100);
        pip_sound_tone(784, 100);
        pip_sound_tone(1047, 240);
    } else if (place > 0) {
        lv_label_set_text_fmt(s_small, "мс в среднем\n%d-е место в таблице", place + 1);
        pip_sound_tone(659, 80);
        pip_sound_tone(880, 160);
    } else {
        lv_label_set_text(s_small, "мс в среднем");
    }
    s_next_ms = lv_tick_get() + 700;   /* не стартовать заново случайным касанием */
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    if (s_state == ST_WAIT && now >= s_next_ms) {
        s_state = ST_GO;
        set_circle(0x2ECC40);
        lv_label_set_text(s_small, "ЖМИ!");
        s_go_us = esp_timer_get_time();
    } else if ((s_state == ST_SHOW || s_state == ST_EARLY) && now >= s_next_ms) {
        if (s_round >= ROUNDS) finish();
        else start_wait();
    }
}

static void press_cb(lv_event_t *e)
{
    uint32_t now = lv_tick_get();
    switch (s_state) {
    case ST_IDLE:
        s_round = 0;
        start_wait();
        break;
    case ST_DONE:
        if (now < s_next_ms) break;
        s_round = 0;
        start_wait();
        break;
    case ST_WAIT:                 /* фальстарт — попытка заново */
        s_state = ST_EARLY;
        set_circle(0xE67E22);
        lv_label_set_text(s_big, "");
        lv_label_set_text(s_small, "Рано!\nЕщё раз");
        pip_sound_tone(180, 200);
        s_next_ms = now + 1300;
        break;
    case ST_GO: {
        int ms = (int)((esp_timer_get_time() - s_go_us) / 1000);
        s_times[s_round++] = ms;
        s_state = ST_SHOW;
        set_circle(0x1F6F8B);
        lv_label_set_text_fmt(s_big, "%d", ms);
        lv_label_set_text(s_small, "мс");
        pip_sound_tone(1200, 30);
        s_next_ms = now + 1200;
        break;
    }
    default:
        break;
    }
}

static void reaction_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    s_circle = gu_dot(scr, CIRCLE_D, 0x2C2C34);
    lv_obj_center(s_circle);
    s_big = pip_label(s_circle, &pip_font_44, 0xFFFFFF, "");
    lv_obj_align(s_big, LV_ALIGN_CENTER, 0, -30);
    s_small = pip_label(s_circle, &pip_font_20, 0xFFFFFF, "");
    lv_obj_set_style_text_align(s_small, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_small, LV_ALIGN_CENTER, 0, 30);
    s_title = pip_label(scr, &pip_font_20, 0x9A9AA0, "");
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *hint = pip_label(scr, &pip_font_20, 0x55555C, "Реакция");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -40);

    /* касание в любом месте экрана; PRESSED — самый быстрый отклик */
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, press_cb, LV_EVENT_PRESSED, NULL);

    load_top();
    show_idle();
    s_tick = lv_timer_create(tick, 5, NULL);
}

static void reaction_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_keep_awake(false);
}

extern const lv_image_dsc_t icon_reaction;

const pip_app_t reaction_app = {
    .name = "Реакция",
    .icon = LV_SYMBOL_CHARGE,
    .color = 0xFF9F0A,
    .image = &icon_reaction,
    .create = reaction_create,
    .destroy = reaction_destroy,
};
