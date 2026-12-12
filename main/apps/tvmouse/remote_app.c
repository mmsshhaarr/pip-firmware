/*
 * Приложение «Пульт ТВ»: обычные кнопки пульта через то же Bluetooth-подключение,
 * что и ТВ-мышь. В центре — крестовина со стрелками и «ОК» (клавиатурные
 * стрелки и Enter), по кругу — Назад, Домой, громкость, каналы, пауза, меню, питание.
 */
#include <math.h>
#include "pip_os.h"
#include "ble_mouse.h"

typedef enum { ACT_KEY, ACT_CC } act_type_t;
typedef struct {
    act_type_t type;
    uint16_t code;
} act_t;

static lv_obj_t *s_ok;
static lv_timer_t *s_timer;

static void act_cb(lv_event_t *e)
{
    const act_t *a = (const act_t *)lv_event_get_user_data(e);
    if (a->type == ACT_KEY) ble_mouse_key((uint8_t)a->code);
    else ble_mouse_consumer(a->code);
}

static lv_obj_t *btn(lv_obj_t *scr, int cx, int cy, int size, uint32_t color, const char *text,
                     const lv_font_t *font, const act_t *a, lv_event_code_t ev)
{
    lv_obj_t *b = pip_round_button(scr, size, color, text, font);
    lv_obj_set_pos(b, cx - size / 2, cy - size / 2);
    lv_obj_add_event_cb(b, act_cb, ev, (void *)a);
    return b;
}

/* Кнопка «ОК» синяя — ТВ подключён, серая — ещё нет */
static void tick(lv_timer_t *t)
{
    lv_obj_set_style_bg_color(s_ok, lv_color_hex(ble_mouse_connected() ? 0x3D7BFD : 0x48484A), 0);
}

/* Действия кнопок (static — живут всё время работы) */
static const act_t A_UP = {ACT_KEY, KEY_UP}, A_DOWN = {ACT_KEY, KEY_DOWN};
static const act_t A_LEFT = {ACT_KEY, KEY_LEFT}, A_RIGHT = {ACT_KEY, KEY_RIGHT};
static const act_t A_OK = {ACT_KEY, KEY_ENTER};
static const act_t A_BACK = {ACT_CC, CC_AC_BACK}, A_HOME = {ACT_CC, CC_AC_HOME};
static const act_t A_VUP = {ACT_CC, CC_VOLUME_UP}, A_VDN = {ACT_CC, CC_VOLUME_DOWN};
static const act_t A_CUP = {ACT_CC, CC_CHANNEL_UP}, A_CDN = {ACT_CC, CC_CHANNEL_DOWN};
static const act_t A_PLAY = {ACT_CC, CC_PLAY_PAUSE}, A_MUTE = {ACT_CC, CC_MUTE};
static const act_t A_MENU = {ACT_CC, CC_MENU}, A_POWER = {ACT_CC, CC_POWER};

static void remote_create(lv_obj_t *scr)
{
    ble_mouse_start();             /* в фоне; экран открывается сразу */
    pip_keep_awake(true);
    if (!ble_mouse_connected()) pip_toast("Ждём телевизор… OK станет синей");

    /* Крестовина */
    const int c = PIP_CENTER, d = 92;
    s_ok = btn(scr, c, c, 96, 0x48484A, "OK", &pip_font_28, &A_OK, LV_EVENT_CLICKED);
    btn(scr, c, c - d, 74, 0x2A2A2A, LV_SYMBOL_UP, &pip_font_28, &A_UP, LV_EVENT_CLICKED);
    btn(scr, c, c + d, 74, 0x2A2A2A, LV_SYMBOL_DOWN, &pip_font_28, &A_DOWN, LV_EVENT_CLICKED);
    btn(scr, c - d, c, 74, 0x2A2A2A, LV_SYMBOL_LEFT, &pip_font_28, &A_LEFT, LV_EVENT_CLICKED);
    btn(scr, c + d, c, 74, 0x2A2A2A, LV_SYMBOL_RIGHT, &pip_font_28, &A_RIGHT, LV_EVENT_CLICKED);

    /* Внешнее кольцо: угол (0° = вправо, по часовой), значок, действие */
    struct { float ang; const char *txt; const act_t *a; uint32_t color; } ring[] = {
        {-115, PIP_SYMBOL_UNDO,        &A_BACK, 0x3A3A3C},
        { -90, LV_SYMBOL_LIST,         &A_MENU, 0x3A3A3C},
        { -65, LV_SYMBOL_HOME,         &A_HOME, 0x3A3A3C},
        { -20, LV_SYMBOL_PLUS,         &A_VUP,  0x1E3A5F},
        {  20, LV_SYMBOL_MINUS,        &A_VDN,  0x1E3A5F},
        {  65, LV_SYMBOL_PLAY,         &A_PLAY, 0x3A3A3C},
        { 115, LV_SYMBOL_MUTE,         &A_MUTE, 0x3A3A3C},
        { 160, "CH" LV_SYMBOL_DOWN,    &A_CDN,  0x3B2A55},
        { 200, "CH" LV_SYMBOL_UP,      &A_CUP,  0x3B2A55},
    };
    const float r = 178;
    for (size_t i = 0; i < sizeof(ring) / sizeof(ring[0]); i++) {
        float a = ring[i].ang * (float)M_PI / 180.0f;
        int x = c + (int)(r * cosf(a)), y = c + (int)(r * sinf(a));
        const lv_font_t *f = (ring[i].txt[0] == 'C') ? &pip_font_20 : &pip_font_28;
        btn(scr, x, y, 64, ring[i].color, ring[i].txt, f, ring[i].a, LV_EVENT_CLICKED);
    }
    /* Питание — внизу и только долгим нажатием, чтобы не выключить ТВ случайно */
    btn(scr, c, c + (int)r, 64, 0x8B1E1E, LV_SYMBOL_POWER, &pip_font_28, &A_POWER, LV_EVENT_LONG_PRESSED);
    tick(NULL);
    s_timer = lv_timer_create(tick, 500, NULL);
}

static void remote_destroy(void)
{
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
    pip_keep_awake(false);
}

const pip_app_t remote_app = {
    .name = "Пульт",
    .icon = PIP_SYMBOL_ARROWS,
    .color = 0x1F6FEB,
    .create = remote_create,
    .destroy = remote_destroy,
};
