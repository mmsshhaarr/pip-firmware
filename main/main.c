/*
 * PIP OS — точка входа.
 * Порядок запуска: память настроек → экран и тач (BSP Waveshare) →
 * питание, гироскоп → Wi-Fi и время → Improv (настройка Wi-Fi по USB) → оболочка.
 */
#include <stdlib.h>
#include "nvs_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"

static const char *TAG = "main";

/*
 * Память для LVGL (CONFIG_LV_USE_CUSTOM_MALLOC): все объекты интерфейса живут
 * во внешней PSRAM (8 МБ). Внутренняя память (~300 КБ) остаётся Bluetooth,
 * Wi-Fi и DMA-передачам на экран — когда её не хватало, при включении
 * Bluetooth экран покрывался полосами и зависал.
 */
void lv_mem_init(void) {}
void lv_mem_deinit(void) {}
lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes) { return NULL; }
void lv_mem_remove_pool(lv_mem_pool_t pool) {}

void *lv_malloc_core(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(size);
}

void *lv_realloc_core(void *p, size_t new_size)
{
    void *n = heap_caps_realloc(p, new_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return n ? n : realloc(p, new_size);
}

void lv_free_core(void *p)
{
    free(p);
}

void lv_mem_monitor_core(lv_mem_monitor_t *mon_p) {}
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    pip_settings_load();

    ESP_LOGI(TAG, "%s %s starting", PIP_OS_NAME, PIP_OS_VERSION);
    if (!bsp_display_start()) {
        ESP_LOGE(TAG, "display init failed");
        return;
    }
    pip_settings_apply_brightness();

    pip_power_init();
    if (!pip_imu_init()) ESP_LOGW(TAG, "IMU not available");
    pip_net_init();
    pip_improv_start();
#if PIP_ENABLE_ASSISTANT
    pip_assistant_init();
#endif
    pip_os_start();
    ESP_LOGI(TAG, "ready");
}
