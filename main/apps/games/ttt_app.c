/*
 * «Крестики-нолики» против PIP. Вы — X, PIP — O.
 * PIP играет почти идеально (минимакс), но иногда ошибается, чтобы можно было выиграть.
 */
#include <stdio.h>
#include "esp_random.h"
#include "pip_os.h"

#define CELL 96

static lv_obj_t *s_btn[9], *s_lbl[9];
static lv_obj_t *s_status, *s_again;
static lv_timer_t *s_think;
static char s_b[9];               /* ' ', 'X', 'O' */
static bool s_over;
static int s_wins, s_losses, s_draws;

static const int k_lines[8][3] = {
    {0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6},
};

static char winner(const char *b, int *line)
{
    for (int i = 0; i < 8; i++) {
        char c = b[k_lines[i][0]];
        if (c != ' ' && c == b[k_lines[i][1]] && c == b[k_lines[i][2]]) {
            if (line) *line = i;
            return c;
        }
    }
    for (int i = 0; i < 9; i++) if (b[i] == ' ') return 0;
    return 'D';   /* ничья */
}

static int minimax(char *b, bool o_turn, int depth)
{
    char w = winner(b, NULL);
    if (w == 'O') return 10 - depth;
    if (w == 'X') return depth - 10;
    if (w == 'D') return 0;
    int best = o_turn ? -100 : 100;
    for (int i = 0; i < 9; i++) {
        if (b[i] != ' ') continue;
        b[i] = o_turn ? 'O' : 'X';
        int v = minimax(b, !o_turn, depth + 1);
        b[i] = ' ';
        if (o_turn ? v > best : v < best) best = v;
    }
    return best;
}

static int pip_move(void)
{
    int free_cells[9], n = 0;
    for (int i = 0; i < 9; i++) if (s_b[i] == ' ') free_cells[n++] = i;
    if (!n) return -1;
    if (esp_random() % 100 < 20) return free_cells[esp_random() % n];   /* иногда ошибается */
    int best = -1, best_v = -1000;
    for (int k = 0; k < n; k++) {
        int i = free_cells[k];
        s_b[i] = 'O';
        int v = minimax(s_b, false, 0);
        s_b[i] = ' ';
        if (v > best_v || (v == best_v && esp_random() % 2)) {
            best_v = v;
            best = i;
        }
    }
    return best;
}

static void set_cell(int i, char c)
{
    s_b[i] = c;
    lv_label_set_text(s_lbl[i], c == 'X' ? "X" : (c == 'O' ? "O" : ""));
    lv_obj_set_style_text_color(s_lbl[i], lv_color_hex(c == 'X' ? 0x5AA9FF : 0xFF9F0A), 0);
}

static void show_status(const char *text, uint32_t color)
{
    lv_label_set_text(s_status, text);
    lv_obj_set_style_text_color(s_status, lv_color_hex(color), 0);
}

static bool check_end(void)
{
    int line = -1;
    char w = winner(s_b, &line);
    if (!w) return false;
    s_over = true;
    if (w == 'X') {
        s_wins++;
        show_status("Вы выиграли!", 0x34C759);
    } else if (w == 'O') {
        s_losses++;
        show_status("PIP выиграл", 0xFF453A);
    } else {
        s_draws++;
        show_status("Ничья", 0xFFD60A);
    }
    if (line >= 0) {
        for (int k = 0; k < 3; k++) {
            lv_obj_set_style_bg_color(s_btn[k_lines[line][k]], lv_color_hex(0x30455E), 0);
        }
    }
    lv_obj_remove_flag(s_again, LV_OBJ_FLAG_HIDDEN);
    return true;
}

static void think_cb(lv_timer_t *t)
{
    lv_timer_pause(s_think);
    int m = pip_move();
    if (m >= 0) set_cell(m, 'O');
    if (!check_end()) show_status("Ваш ход: X", 0xFFFFFF);
}

static void cell_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_over || s_b[i] != ' ' || !lv_timer_get_paused(s_think)) return;
    set_cell(i, 'X');
    if (check_end()) return;
    show_status("PIP думает…", 0x9A9AA0);
    lv_timer_reset(s_think);
    lv_timer_resume(s_think);
}

static void new_game(void)
{
    s_over = false;
    for (int i = 0; i < 9; i++) {
        set_cell(i, ' ');
        lv_obj_set_style_bg_color(s_btn[i], lv_color_hex(0x1C1C1E), 0);
    }
    lv_obj_add_flag(s_again, LV_OBJ_FLAG_HIDDEN);
    char score[64];
    snprintf(score, sizeof(score), "Ваш ход: X   (%d:%d)", s_wins, s_losses);
    show_status(score, 0xFFFFFF);
}

static void again_cb(lv_event_t *e)
{
    new_game();
}

static void ttt_create(lv_obj_t *scr)
{
    s_status = pip_label(scr, &pip_font_20, 0xFFFFFF, "");
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 40);

    const int gap = 6, total = CELL * 3 + gap * 2;
    for (int i = 0; i < 9; i++) {
        lv_obj_t *b = lv_button_create(scr);
        lv_obj_set_size(b, CELL, CELL);
        lv_obj_set_pos(b, PIP_CENTER - total / 2 + (i % 3) * (CELL + gap),
                       PIP_CENTER - total / 2 + (i / 3) * (CELL + gap));
        lv_obj_set_style_radius(b, 16, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_add_event_cb(b, cell_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_btn[i] = b;
        s_lbl[i] = pip_label(b, &pip_font_44, 0xFFFFFF, "");
        lv_obj_center(s_lbl[i]);
    }
    s_again = lv_button_create(scr);
    lv_obj_set_size(s_again, 170, 48);
    lv_obj_align(s_again, LV_ALIGN_BOTTOM_MID, 0, -22);
    lv_obj_set_style_radius(s_again, 24, 0);
    lv_obj_add_event_cb(s_again, again_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = pip_label(s_again, &pip_font_20, 0xFFFFFF, LV_SYMBOL_REFRESH " Ещё раз");
    lv_obj_center(l);

    s_think = lv_timer_create(think_cb, 450, NULL);
    lv_timer_pause(s_think);
    s_wins = s_losses = s_draws = 0;
    new_game();
}

static void ttt_destroy(void)
{
    if (s_think) lv_timer_delete(s_think);
    s_think = NULL;
}

const pip_app_t ttt_app = {
    .name = "Крестики",
    .icon = PIP_SYMBOL_HASHTAG,
    .color = 0x2E9E5B,
    .create = ttt_create,
    .destroy = ttt_destroy,
};
