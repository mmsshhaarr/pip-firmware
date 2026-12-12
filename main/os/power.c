/*
 * Питание: микросхема AXP2101 (адрес 0x34 на общей шине I2C).
 * Регистры взяты из официального примера Waveshare 01_AXP2101 и библиотеки
 * XPowersLib. Напряжения шин питания НЕ трогаем — только читаем состояние.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"

static const char *TAG = "power";

#define AXP2101_ADDR          0x34
#define REG_STATUS1           0x00   /* bit5 VBUS good, bit3 battery present */
#define REG_STATUS2           0x01   /* bit6..5: 01 заряд, 10 разряд, 00 ожидание; bit3 = VBUS не используется */
#define REG_COMMON_CONFIG     0x10   /* bit0 — программное выключение */
#define REG_IC_TYPE           0x03
#define REG_ADC_CTRL          0x30   /* bit0 — АЦП напряжения батареи */
#define REG_ADC_VBAT_H        0x34
#define REG_ADC_VBAT_L        0x35
#define REG_INTEN2            0x41
#define REG_INTSTS2           0x49
#define IRQ2_PKEY_SHORT       (1 << 3)
#define REG_BAT_PERCENT       0xA4

static i2c_master_dev_handle_t s_dev;
static bool s_ok;

static esp_err_t rd(uint8_t reg, uint8_t *val)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, val, 1, 50);
}

static esp_err_t wr(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(s_dev, buf, 2, 50);
}

static void set_bit(uint8_t reg, uint8_t bit, bool on)
{
    uint8_t v;
    if (rd(reg, &v) == ESP_OK) {
        v = on ? (v | (1 << bit)) : (v & ~(1 << bit));
        wr(reg, v);
    }
}

void pip_power_init(void)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP2101_ADDR,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &s_dev) != ESP_OK) {
        ESP_LOGE(TAG, "AXP2101: cannot add I2C device");
        return;
    }
    uint8_t id = 0;
    if (rd(REG_IC_TYPE, &id) != ESP_OK) {
        ESP_LOGE(TAG, "AXP2101 not responding");
        return;
    }
    ESP_LOGI(TAG, "AXP2101 chip id 0x%02x", id);
    s_ok = true;
    set_bit(REG_ADC_CTRL, 0, true);              /* измерять напряжение батареи */
    set_bit(REG_INTEN2, 3, true);                /* событие «короткое нажатие PWR» */
    wr(REG_INTSTS2, IRQ2_PKEY_SHORT);            /* сбросить старое событие */
}

pip_power_t pip_power_get(void)
{
    pip_power_t p = {.ok = s_ok, .percent = -1};
    if (!s_ok) return p;
    uint8_t st1 = 0, st2 = 0, pct = 0, h = 0, l = 0;
    if (rd(REG_STATUS1, &st1) != ESP_OK || rd(REG_STATUS2, &st2) != ESP_OK) {
        p.ok = false;
        return p;
    }
    p.battery = st1 & (1 << 3);
    p.usb = (st1 & (1 << 5)) && !(st2 & (1 << 3));
    p.charging = ((st2 >> 5) & 0x03) == 0x01;
    if (p.battery) {
        if (rd(REG_BAT_PERCENT, &pct) == ESP_OK && pct <= 100) p.percent = pct;
        if (rd(REG_ADC_VBAT_H, &h) == ESP_OK && rd(REG_ADC_VBAT_L, &l) == ESP_OK) {
            p.battery_mv = ((h & 0x1F) << 8) | l;
        }
    }
    return p;
}

bool pip_power_key_short_pressed(void)
{
    if (!s_ok) return false;
    uint8_t v = 0;
    if (rd(REG_INTSTS2, &v) != ESP_OK) return false;
    if (v & IRQ2_PKEY_SHORT) {
        wr(REG_INTSTS2, IRQ2_PKEY_SHORT);         /* запись 1 сбрасывает флаг */
        return true;
    }
    return false;
}

void pip_power_off(void)
{
    if (!s_ok) return;
    ESP_LOGW(TAG, "power off");
    set_bit(REG_COMMON_CONFIG, 0, true);
}
