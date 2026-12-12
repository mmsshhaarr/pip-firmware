/*
 * Маленькое хранилище чисел для игр (рекорды, состояние питомца) в NVS.
 */
#include "nvs.h"
#include "pip_os.h"

#define NS "pip_games"

uint32_t pip_store_get(const char *key, uint32_t def)
{
    nvs_handle_t h;
    uint32_t v = def;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, key, &v);
        nvs_close(h);
    }
    return v;
}

void pip_store_set(const char *key, uint32_t value)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u32(h, key, value);
    nvs_commit(h);
    nvs_close(h);
}
