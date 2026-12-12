/* Настройки PIP OS: хранятся в энергонезависимой памяти (NVS). */
#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"

static const char *TAG = "settings";
static const char *NS = "pip";

/* Часовые пояса. По умолчанию — Амстердам/Берлин (CET), поменять можно в «Настройках». */
const pip_timezone_t pip_timezones[] = {
    {"Амстердам (CET)",    "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Лондон (GMT)",       "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Рига, Киев (EET)",   "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Москва (UTC+3)",     "MSK-3"},
    {"Самара (UTC+4)",     "<+04>-4"},
    {"Екатеринбург (+5)",  "<+05>-5"},
    {"Новосибирск (+7)",   "<+07>-7"},
    {"Владивосток (+10)",  "<+10>-10"},
    {"UTC",                "UTC0"},
};
const size_t pip_timezones_count = sizeof(pip_timezones) / sizeof(pip_timezones[0]);

static pip_settings_t s_settings = {
    .brightness = 70,
    .screen_timeout_s = 30,
    .tz_index = 0,
    .mouse_speed = 5,
    .mouse_invert_x = false,
    .mouse_invert_y = false,
    .mouse_mode = 0,
};

pip_settings_t *pip_settings(void)
{
    return &s_settings;
}

void pip_settings_load(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "no saved settings, using defaults");
        return;
    }
    uint8_t u8;
    uint16_t u16;
    if (nvs_get_u8(h, "bright", &u8) == ESP_OK && u8 >= 5 && u8 <= 100) s_settings.brightness = u8;
    if (nvs_get_u16(h, "timeout", &u16) == ESP_OK) s_settings.screen_timeout_s = u16;
    if (nvs_get_u8(h, "tz", &u8) == ESP_OK && u8 < pip_timezones_count) s_settings.tz_index = u8;
    if (nvs_get_u8(h, "m_speed", &u8) == ESP_OK && u8 >= 1 && u8 <= 10) s_settings.mouse_speed = u8;
    if (nvs_get_u8(h, "m_invx", &u8) == ESP_OK) s_settings.mouse_invert_x = u8;
    if (nvs_get_u8(h, "m_invy", &u8) == ESP_OK) s_settings.mouse_invert_y = u8;
    if (nvs_get_u8(h, "m_mode", &u8) == ESP_OK && u8 <= 2) s_settings.mouse_mode = u8;
    nvs_close(h);
}

void pip_settings_save(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed");
        return;
    }
    nvs_set_u8(h, "bright", s_settings.brightness);
    nvs_set_u16(h, "timeout", s_settings.screen_timeout_s);
    nvs_set_u8(h, "tz", s_settings.tz_index);
    nvs_set_u8(h, "m_speed", s_settings.mouse_speed);
    nvs_set_u8(h, "m_invx", s_settings.mouse_invert_x);
    nvs_set_u8(h, "m_invy", s_settings.mouse_invert_y);
    nvs_set_u8(h, "m_mode", s_settings.mouse_mode);
    nvs_commit(h);
    nvs_close(h);
}

void pip_settings_apply_brightness(void)
{
    bsp_display_brightness_set(s_settings.brightness);
}
