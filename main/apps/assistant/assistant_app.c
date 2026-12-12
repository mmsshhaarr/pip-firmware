/*
 * Приложение «Помощник»: подсказывает, как ввести ключи API с телефона.
 * Пока приложение открыто, часы раздают страницу настройки по Wi-Fi.
 * Сам разговор — на главном экране: держите глаза и говорите.
 */
#include "pip_os.h"

static lv_obj_t *s_status, *s_url, *s_hint;
static lv_timer_t *s_timer;
static uint32_t s_saves_seen;

static void tick(lv_timer_t *t)
{
    char claude[48], groq[48];
    pip_assistant_key_hint(PIP_AI_KEY_CLAUDE, claude, sizeof(claude));
    pip_assistant_key_hint(PIP_AI_KEY_GROQ, groq, sizeof(groq));
    lv_label_set_text_fmt(s_status, "Claude: %s\nGroq: %s", claude, groq);
    lv_obj_set_style_text_color(s_status, lv_color_hex(pip_assistant_configured() ? 0x34C759 : 0xFFD60A), 0);

    if (!pip_net_connected()) {
        lv_label_set_text(s_url, "нет Wi-Fi");
        lv_label_set_text(s_hint, "Подключите часы к Wi-Fi\nна странице прошивки");
    } else {
        char ip[20];
        pip_net_ip_str(ip, sizeof(ip));
        lv_label_set_text_fmt(s_url, "http://%s", ip);
        lv_label_set_text(s_hint, pip_assistant_configured()
                                      ? "Готово! На главном экране\nдержите глаза и говорите"
                                      : "Откройте этот адрес на телефоне\nв той же Wi-Fi сети");
    }
    if (pip_assistant_web_saves() != s_saves_seen) {
        s_saves_seen = pip_assistant_web_saves();
        pip_toast("Ключи сохранены");
    }
}

static void assistant_create(lv_obj_t *scr)
{
    lv_obj_t *t = pip_label(scr, &pip_font_28, 0xFFFFFF, "Помощник");
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 56);

    s_status = pip_label(scr, &pip_font_20, 0xFFD60A, "");
    lv_obj_set_style_text_align(s_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(s_status, 4, 0);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 108);

    lv_obj_t *cap = pip_label(scr, &pip_font_20, 0x9A9AA0, "Ключи вводятся с телефона:");
    lv_obj_align(cap, LV_ALIGN_CENTER, 0, -14);
    s_url = pip_label(scr, &pip_font_28, 0x8AB4F8, "");
    lv_obj_align(s_url, LV_ALIGN_CENTER, 0, 24);

    s_hint = pip_label(scr, &pip_font_20, 0xD0D0D0, "");
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(s_hint, 4, 0);
    lv_obj_align(s_hint, LV_ALIGN_CENTER, 0, 92);

    lv_obj_t *mic = pip_label(scr, &pip_font_icons, 0x5E5CE6, PIP_SYMBOL_MIC);
    lv_obj_align(mic, LV_ALIGN_BOTTOM_MID, 0, -34);

    s_saves_seen = pip_assistant_web_saves();
    pip_assistant_web_start();
    pip_keep_awake(true);          /* пока вводят ключи, экран не гаснет */
    tick(NULL);
    s_timer = lv_timer_create(tick, 1000, NULL);
}

static void assistant_destroy(void)
{
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
    pip_assistant_web_stop();
    pip_keep_awake(false);
}

const pip_app_t assistant_app = {
    .name = "Помощник",
    .icon = PIP_SYMBOL_MIC,
    .color = 0x5E5CE6,
    .create = assistant_create,
    .destroy = assistant_destroy,
};
