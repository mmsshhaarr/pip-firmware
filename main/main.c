/*
 * PIP OS — точка входа.
 * Порядок запуска: память настроек → экран и тач (BSP Waveshare) →
 * питание, гироскоп → Wi-Fi и время → Improv (настройка Wi-Fi по USB) → оболочка.
 */
#include "nvs_flash.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"

static const char *TAG = "main";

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
    pip_assistant_init();
    pip_os_start();
    ESP_LOGI(TAG, "ready");
}
