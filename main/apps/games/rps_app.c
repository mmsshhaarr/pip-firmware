/* Игра «Камень, ножницы, бумага» против PIP. Счёт ведётся, пока игра открыта. */
#include "esp_random.h"
#include "pip_os.h"

static const char *const k_sym[3] = {PIP_SYMBOL_ROCK, PIP_SYMBOL_SCISSORS, PIP_SYMBOL_PAPER};
static const char *const k_name[3] = {"Камень", "Ножницы", "Бумага"};

static lv_obj_t *s_me, *s_pip, *s_result, *s_score;
static lv_timer_t *s_anim;
static int s_wins, s_losses, s_draws;
static int s_choice, s_spin;

static void show_score(void)
{
    lv_label_set_text_fmt(s_score, "Вы %d  |  ничьи %d  |  PIP %d", s_wins, s_draws, s_losses);
}

static void anim_cb(lv_timer_t *t)
{
    /* PIP «трясёт кулаком» и перебирает варианты, потом показывает выбор */
    if (s_spin > 0) {
        lv_label_set_text(s_pip, k_sym[s_spin % 3]);
        s_spin--;
        return;
    }
    lv_timer_pause(s_anim);
    int pip = esp_random() % 3;
    lv_label_set_text(s_pip, k_sym[pip]);
    /* 0 камень бьёт 1 ножницы, 1 ножницы бьют 2 бумагу, 2 бумага бьёт 0 камень */
    if (pip == s_choice) {
        s_draws++;
        lv_label_set_text_fmt(s_result, "Ничья: %s", k_name[pip]);
        lv_obj_set_style_text_color(s_result, lv_color_hex(0xFFD60A), 0);
    } else if ((s_choice + 1) % 3 == pip) {
        s_wins++;
        lv_label_set_text(s_result, "Вы выиграли!");
        lv_obj_set_style_text_color(s_result, lv_color_hex(0x34C759), 0);
    } else {
        s_losses++;
        lv_label_set_text_fmt(s_result, "PIP выиграл: %s", k_name[pip]);
        lv_obj_set_style_text_color(s_result, lv_color_hex(0xFF453A), 0);
    }
    show_score();
}

static void pick_cb(lv_event_t *e)
{
    s_choice = (int)(intptr_t)lv_event_get_user_data(e);
    lv_label_set_text(s_me, k_sym[s_choice]);
    lv_label_set_text(s_result, "Раз, два, три…");
    lv_obj_set_style_text_color(s_result, lv_color_hex(0xFFFFFF), 0);
    s_spin = 9;
    lv_timer_resume(s_anim);
}

static void rps_create(lv_obj_t *scr)
{
    s_pip = pip_label(scr, &pip_font_hands, 0xFF9F0A, PIP_SYMBOL_ROCK);
    lv_obj_align(s_pip, LV_ALIGN_TOP_MID, -70, 70);
    lv_obj_t *vs = pip_label(scr, &pip_font_20, 0x9A9AA0, "PIP   vs   вы");
    lv_obj_align(vs, LV_ALIGN_TOP_MID, 0, 38);
    s_me = pip_label(scr, &pip_font_hands, 0x5AA9FF, PIP_SYMBOL_PAPER);
    lv_obj_align(s_me, LV_ALIGN_TOP_MID, 70, 70);

    s_result = pip_label(scr, &pip_font_28, 0xFFFFFF, "Выберите жест");
    lv_obj_align(s_result, LV_ALIGN_CENTER, 0, 22);

    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = pip_round_button(scr, 92, 0x2C2C2E, k_sym[i], &pip_font_icons);
        lv_obj_align(b, LV_ALIGN_CENTER, (i - 1) * 104, 100);
        lv_obj_add_event_cb(b, pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    s_score = pip_label(scr, &pip_font_20, 0x9A9AA0, "");
    lv_obj_align(s_score, LV_ALIGN_BOTTOM_MID, 0, -50);
    s_wins = s_losses = s_draws = 0;
    show_score();
    s_anim = lv_timer_create(anim_cb, 90, NULL);
    lv_timer_pause(s_anim);
}

static void rps_destroy(void)
{
    if (s_anim) lv_timer_delete(s_anim);
    s_anim = NULL;
}

const pip_app_t rps_app = {
    .name = "КНБ",
    .icon = PIP_SYMBOL_SCISSORS,
    .color = 0xD6336C,
    .create = rps_create,
    .destroy = rps_destroy,
};
