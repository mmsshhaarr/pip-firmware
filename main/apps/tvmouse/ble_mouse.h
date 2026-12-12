/*
 * Bluetooth LE HID: часы притворяются обычной беспроводной мышью
 * (плюс «мультимедийные» кнопки: громкость, Назад, Домой).
 * Телевизор Samsung (Tizen) видит устройство «PIP Mouse».
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define BLE_MOUSE_NAME "PIP Mouse"

/* Кнопки мыши */
#define MOUSE_BTN_LEFT   0x01
#define MOUSE_BTN_RIGHT  0x02
#define MOUSE_BTN_MIDDLE 0x04

/* Коды Consumer Control (USB HID Usage Tables, стр. 0x0C) */
#define CC_VOLUME_UP    0x00E9
#define CC_VOLUME_DOWN  0x00EA
#define CC_MUTE         0x00E2
#define CC_PLAY_PAUSE   0x00CD
#define CC_AC_HOME      0x0223
#define CC_AC_BACK      0x0224

/* Запустить Bluetooth и начать «рекламу» (видимость для ТВ). Повторный вызов безопасен. */
void ble_mouse_start(void);
bool ble_mouse_started(void);
bool ble_mouse_connected(void);

/* Движение: dx, dy — в «пикселях», wheel — щелчки колеса. */
void ble_mouse_move(int8_t dx, int8_t dy, int8_t wheel);
/* Состояние кнопок (битовая маска MOUSE_BTN_*). */
void ble_mouse_buttons(uint8_t buttons);
void ble_mouse_click(uint8_t button);
/* Нажать и отпустить мультимедийную клавишу. */
void ble_mouse_consumer(uint16_t usage);
/* Удалить все сохранённые пары. */
void ble_mouse_forget_all(void);
