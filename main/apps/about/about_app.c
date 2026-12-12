/* Приложение «О системе»: версия, батарея, сеть, память. */
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "pip_os.h"

static lv_obj_t *s_info;
static lv_timer_t *s_timer;

static void tick(lv_timer_t *t)
{
    pip_power_t p = pip_power_get();
    char ip[20];
    pip_net_ip_str(ip, sizeof(ip));
    uint32_t up = (uint32_t)(esp_timer_get_time() / 1000000);
    char bat[48];
    if (!p.ok) snprintf(bat, sizeof(bat), "нет данных");
    else if (!p.battery) snprintf(bat, sizeof(bat), "нет аккумулятора");
    else snprintf(bat, sizeof(bat), "%d%%, %u мВ%s", p.percent, p.battery_mv, p.charging ? ", заряд" : "");
    lv_label_set_text_fmt(s_info,
                          "Батарея: %s\n"
                          "USB: %s\n"
                          "Wi-Fi: %s\n"
                          "IP: %s\n"
                          "Гироскоп: %s\n"
                          "Память: %u КБ / PSRAM %u КБ\n"
                          "Работает: %lu ч %02lu мин",
                          bat, p.usb ? "подключён" : "нет",
                          pip_net_connected() ? pip_net_ssid() : "нет", ip,
                          pip_imu_ok() ? "QMI8658 OK" : "не найден",
                          (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                          (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
                          (unsigned long)(up / 3600), (unsigned long)((up / 60) % 60));
}

static void about_create(lv_obj_t *scr)
{
    lv_obj_t *t = pip_label(scr, &pip_font_28, 0xFFFFFF, PIP_OS_NAME " " PIP_OS_VERSION);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 60);
    s_info = pip_label(scr, &pip_font_20, 0xD0D0D0, "");
    lv_obj_set_style_text_align(s_info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(s_info, 6, 0);
    lv_obj_align(s_info, LV_ALIGN_CENTER, 0, 20);
    tick(NULL);
    s_timer = lv_timer_create(tick, 1000, NULL);
}

static void about_destroy(void)
{
    if (s_timer) lv_timer_delete(s_timer);
    s_timer = NULL;
}

const pip_app_t about_app = {
    .name = "Система",
    .icon = PIP_SYMBOL_INFO,
    .color = 0x8E44AD,
    .create = about_create,
    .destroy = about_destroy,
};
