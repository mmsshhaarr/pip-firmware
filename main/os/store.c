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

bool pip_store_get_blob(const char *key, void *data, size_t size)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = 0;
    bool ok = nvs_get_blob(h, key, NULL, &len) == ESP_OK && len == size &&
              nvs_get_blob(h, key, data, &len) == ESP_OK;
    nvs_close(h);
    return ok;
}

void pip_store_set_blob(const char *key, const void *data, size_t size)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, key, data, size);
    nvs_commit(h);
    nvs_close(h);
}
