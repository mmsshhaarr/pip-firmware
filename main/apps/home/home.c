/*
 * Экран «Дом»: умные устройства, разложенные по комнатам.
 * Касание устройства открывает его пульт.
 *
 * Новое устройство — строка в k_devices: имя, комната, значок, цвет,
 * начало имени в Bluetooth-эфире и вариант протокола.
 */
#include "pip_os.h"
#include "../ledstrip/led_ble.h"

static const char *const k_rooms[] = {
    "Гостиная", "Кухня", "Спальня", "Лиза", "Артем", "Дворик",
};
#define ROOM_COUNT (sizeof(k_rooms) / sizeof(k_rooms[0]))

typedef struct {
    const char *name;        /* как подписано на экране */
    uint8_t room;            /* индекс в k_rooms */
    const char *icon;
    uint32_t color;
    const char *ble_prefix;  /* начало имени в эфире */
    int dialect;             /* LED_DIALECT_* */
} home_device_t;

static const home_device_t k_devices[] = {
    {"Лампа диван", 0, PIP_SYMBOL_SUN, 0xD02EA0, "MELK-OA10", LED_DIALECT_MELK_OX},
};
#define DEVICE_COUNT (sizeof(k_devices) / sizeof(k_devices[0]))

static void device_cb(lv_event_t *e)
{
    const home_device_t *d = (const home_device_t *)lv_event_get_user_data(e);
    ledstrip_open(d->name, d->ble_prefix, d->dialect);
}

static void device_row(lv_obj_t *list, const home_device_t *d)
{
    lv_obj_t *b = lv_button_create(list);
    lv_obj_set_size(b, lv_pct(100), 64);
    lv_obj_set_style_radius(b, 32, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x1C1C1E), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(b, device_cb, LV_EVENT_SHORT_CLICKED, (void *)d);

    lv_obj_t *dot = lv_obj_create(b);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 46, 46);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(d->color), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, -6, 0);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *ic = pip_label(dot, &pip_font_20, 0xFFFFFF, d->icon);
    lv_obj_center(ic);

    lv_obj_t *l = pip_label(b, &pip_font_20, 0xFFFFFF, d->name);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 52, 0);
}

void pip_home_build(lv_obj_t *tile)
{
    lv_obj_t *title = pip_label(tile, &pip_font_20, 0x9A9AA0, "Дом");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 26);

    lv_obj_t *list = lv_obj_create(tile);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, 320, PIP_SCREEN_SIZE - 60);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_pad_top(list, 20, 0);
    lv_obj_set_style_pad_bottom(list, 120, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

    for (size_t r = 0; r < ROOM_COUNT; r++) {
        lv_obj_t *h = pip_label(list, &pip_font_20, 0x8AB4F8, k_rooms[r]);
        lv_obj_set_style_pad_top(h, r ? 14 : 0, 0);
        int n = 0;
        for (size_t i = 0; i < DEVICE_COUNT; i++) {
            if (k_devices[i].room != r) continue;
            device_row(list, &k_devices[i]);
            n++;
        }
        if (!n) pip_label(list, &pip_font_20, 0x48484A, "пока нет устройств");
    }
}
