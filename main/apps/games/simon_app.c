/*
 * «Саймон»: PIP проигрывает цепочку цветных секторов со звуком —
 * повторите её касаниями. Каждый раунд цепочка длиннее на один шаг.
 */
#include <math.h>
#include <stdio.h>
#include "esp_random.h"
#include "game_util.h"

#define SEQ_MAX    64
#define RING_R     160          /* середина кольца секторов */
#define RING_W     118
#define CENTER_D   150
#define INPUT_TIMEOUT_MS 6000

typedef enum { ST_IDLE, ST_SHOW, ST_INPUT, ST_PAUSE, ST_FAIL } state_t;

/* Сектора по часовой стрелке от «3 часов»: 0 — справа снизу, 1 — слева снизу,
 * 2 — слева сверху, 3 — справа сверху. */
static const uint32_t k_dim[4]    = {0x0B3A7A, 0x7A6A08, 0x0F5A26, 0x7A1414};
static const uint32_t k_bright[4] = {0x3A8DFF, 0xFFE14D, 0x3DFF7A, 0xFF4A4A};
static const uint16_t k_freq[4]   = {659, 784, 392, 523};   /* ми, соль, соль (ниже), до */

static lv_obj_t *s_sec[4], *s_center, *s_lbl, *s_sub;
static lv_timer_t *s_tick;
static state_t s_state;
static uint8_t s_seq[SEQ_MAX];
static int s_len, s_pos, s_best;
static bool s_lit_on;
static int s_lit = -1;
static uint32_t s_next, s_unlight_at, s_last_input;

static void light(int i, bool on)
{
    lv_obj_set_style_arc_color(s_sec[i], lv_color_hex(on ? k_bright[i] : k_dim[i]), LV_PART_INDICATOR);
}

static void all_dim(void)
{
    for (int i = 0; i < 4; i++) light(i, false);
    s_lit = -1;
}

static int step_on_ms(void)
{
    int ms = 560 - s_len * 25;
    return ms < 220 ? 220 : ms;
}

static void begin_show(void)
{
    s_state = ST_SHOW;
    s_pos = 0;
    s_lit_on = false;
    s_next = lv_tick_get() + 500;
    lv_label_set_text_fmt(s_lbl, "%d", s_len);
    lv_label_set_text(s_sub, "смотри");
}

static void new_game(void)
{
    s_len = 1;
    s_seq[0] = esp_random() % 4;
    all_dim();
    begin_show();
}

static void fail(void)
{
    s_state = ST_FAIL;
    pip_sound_stop();
    pip_sound_tone(110, 650);
    int score = s_len - 1;
    pip_pet_do(PIP_PET_GAME, NULL);   /* поиграли — PIP веселее */
    for (int i = 0; i < 4; i++) light(i, true);
    s_next = lv_tick_get() + 700;
    if (score > s_best) {
        s_best = score;
        pip_store_set("simon_best", s_best);
        lv_label_set_text_fmt(s_lbl, "%d", score);
        lv_label_set_text(s_sub, "рекорд!\nещё раз?");
    } else {
        lv_label_set_text_fmt(s_lbl, "%d", score);
        lv_label_set_text_fmt(s_sub, "рекорд %d\nещё раз?", s_best);
    }
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    if (s_lit >= 0 && s_unlight_at && now >= s_unlight_at && s_state != ST_SHOW) {
        light(s_lit, false);
        s_lit = -1;
        s_unlight_at = 0;
    }
    switch (s_state) {
    case ST_SHOW:
        if (now < s_next) break;
        if (s_lit_on) {
            light(s_seq[s_pos], false);
            s_lit_on = false;
            s_pos++;
            s_next = now + 140;
        } else if (s_pos < s_len) {
            int i = s_seq[s_pos];
            light(i, true);
            s_lit_on = true;
            pip_sound_tone(k_freq[i], step_on_ms() - 20);
            s_next = now + step_on_ms();
        } else {
            s_state = ST_INPUT;
            s_pos = 0;
            s_last_input = now;
            lv_label_set_text(s_sub, "повтори");
        }
        break;
    case ST_INPUT:
        if (now - s_last_input > INPUT_TIMEOUT_MS) fail();
        break;
    case ST_PAUSE:
        if (now >= s_next) begin_show();
        break;
    case ST_FAIL:
        if (now >= s_next) all_dim();
        break;
    default:
        break;
    }
}

static void press_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    if (!in) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    float dx = p.x - GU_C, dy = p.y - GU_C, r = hypotf(dx, dy);
    uint32_t now = lv_tick_get();

    if (r < CENTER_D / 2 + 10) {               /* центр: старт */
        if (s_state == ST_IDLE || (s_state == ST_FAIL && now >= s_next)) new_game();
        return;
    }
    if (s_state != ST_INPUT || r > RING_R + RING_W / 2 + 20) return;
    float a = atan2f(dy, dx);
    if (a < 0) a += 2 * (float)M_PI;
    int i = (int)(a / ((float)M_PI / 2)) & 3;

    if (s_lit >= 0) light(s_lit, false);
    light(i, true);
    s_lit = i;
    s_unlight_at = now + 220;
    s_last_input = now;
    if (i != s_seq[s_pos]) {
        fail();
        return;
    }
    pip_sound_tone(k_freq[i], 200);
    s_pos++;
    if (s_pos == s_len) {                       /* раунд пройден */
        if (s_len < SEQ_MAX) s_seq[s_len++] = esp_random() % 4;
        s_state = ST_PAUSE;
        s_next = now + 900;
        lv_label_set_text(s_sub, "отлично!");
    }
}

static void simon_create(lv_obj_t *scr)
{
    for (int i = 0; i < 4; i++) {
        s_sec[i] = gu_arc(scr, RING_R, RING_W, k_dim[i], false);
        lv_arc_set_angles(s_sec[i], i * 90 + 3, i * 90 + 87);
    }
    s_center = gu_dot(scr, CENTER_D, 0x18181E);
    lv_obj_center(s_center);
    lv_obj_set_style_border_width(s_center, 3, 0);
    lv_obj_set_style_border_color(s_center, lv_color_hex(0x3A3A44), 0);
    s_lbl = pip_label(s_center, &pip_font_28, 0xFFFFFF, "Старт");
    lv_obj_align(s_lbl, LV_ALIGN_CENTER, 0, -14);
    s_sub = pip_label(s_center, &pip_font_20, 0x9A9AA0, "");
    lv_obj_set_style_text_align(s_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_sub, LV_ALIGN_CENTER, 0, 26);

    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, press_cb, LV_EVENT_PRESSED, NULL);

    s_best = (int)pip_store_get("simon_best", 0);
    lv_label_set_text_fmt(s_sub, "рекорд %d", s_best);
    s_state = ST_IDLE;
    s_lit = -1;
    s_unlight_at = 0;
    s_tick = lv_timer_create(tick, 10, NULL);
}

static void simon_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    pip_sound_stop();
}

extern const lv_image_dsc_t icon_simon;

const pip_app_t simon_app = {
    .name = "Саймон",
    .icon = LV_SYMBOL_AUDIO,
    .color = 0xBF5AF2,
    .image = &icon_simon,
    .create = simon_create,
    .destroy = simon_destroy,
};
