/* Гироскоп + акселерометр QMI8658 (адрес 0x6B, как в примере Waveshare 04_Immersive_block). */
#include <stdlib.h>
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"
#undef M_PI   /* qmi8658.h объявляет свой M_PI */
#include "qmi8658.h"

static const char *TAG = "imu";
static qmi8658_dev_t *s_dev;

bool pip_imu_init(void)
{
    s_dev = calloc(1, sizeof(qmi8658_dev_t));
    if (!s_dev) return false;
    esp_err_t err = qmi8658_init(s_dev, bsp_i2c_get_handle(), QMI8658_ADDRESS_HIGH);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "QMI8658 at 0x6B failed (%s), trying 0x6A", esp_err_to_name(err));
        err = qmi8658_init(s_dev, bsp_i2c_get_handle(), QMI8658_ADDRESS_LOW);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "QMI8658 not found");
        free(s_dev);
        s_dev = NULL;
        return false;
    }
    /* Диапазоны: ±4g, ±512°/с, 500 Гц — достаточно для «воздушной мыши». */
    qmi8658_set_accel_range(s_dev, QMI8658_ACCEL_RANGE_4G);
    qmi8658_set_accel_odr(s_dev, QMI8658_ACCEL_ODR_500HZ);
    qmi8658_set_gyro_range(s_dev, QMI8658_GYRO_RANGE_512DPS);
    qmi8658_set_gyro_odr(s_dev, QMI8658_GYRO_ODR_500HZ);
    qmi8658_set_accel_unit_mg(s_dev, true);
    qmi8658_set_gyro_unit_dps(s_dev, true);
    /* Встроенные фильтры нижних частот для акселерометра и гироскопа */
    qmi8658_write_register(s_dev, QMI8658_CTRL5, 0x11);
    ESP_LOGI(TAG, "QMI8658 ready");
    return true;
}

bool pip_imu_ok(void)
{
    return s_dev != NULL;
}

bool pip_imu_read(float acc[3], float gyro[3])
{
    if (!s_dev) return false;
    qmi8658_data_t d;
    if (qmi8658_read_sensor_data(s_dev, &d) != ESP_OK) return false;
    acc[0] = d.accelX / 1000.0f;
    acc[1] = d.accelY / 1000.0f;
    acc[2] = d.accelZ / 1000.0f;
    gyro[0] = d.gyroX;
    gyro[1] = d.gyroY;
    gyro[2] = d.gyroZ;
    return true;
}
