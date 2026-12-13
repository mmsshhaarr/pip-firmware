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

/* Клавиши клавиатуры (USB HID Keyboard, стр. 0x07) — телевизоры понимают стрелки и Enter */
#define KEY_ENTER      0x28
#define KEY_ESC        0x29
#define KEY_BACKSPACE  0x2A
#define KEY_RIGHT      0x4F
#define KEY_LEFT       0x50
#define KEY_DOWN       0x51
#define KEY_UP         0x52

#define CC_POWER        0x0030
#define CC_MENU         0x0040
#define CC_CHANNEL_UP   0x009C
#define CC_CHANNEL_DOWN 0x009D
#define CC_NEXT         0x00B5
#define CC_PREV         0x00B6

/* Запустить Bluetooth и начать «рекламу» (видимость для ТВ). Повторный вызов безопасен. */
void ble_mouse_start(void);
bool ble_mouse_started(void);
bool ble_mouse_starting(void);   /* идёт запуск (в фоне) */
bool ble_mouse_failed(void);     /* запуск не удался */
bool ble_mouse_connected(void);

/* Движение: dx, dy — в «пикселях», wheel — щелчки колеса. */
void ble_mouse_move(int8_t dx, int8_t dy, int8_t wheel);
/* Состояние кнопок (битовая маска MOUSE_BTN_*). */
void ble_mouse_buttons(uint8_t buttons);
void ble_mouse_click(uint8_t button);
/* Нажать и отпустить мультимедийную клавишу. */
void ble_mouse_consumer(uint16_t usage);
/* Нажать и отпустить клавишу клавиатуры (KEY_*). */
void ble_mouse_key(uint8_t keycode);
/* Подписаться на события GAP (event = esp_gap_ble_cb_event_t,
 * param = esp_ble_gap_cb_param_t *). Нужен «Ленте» для поиска устройств:
 * в Bluedroid обработчик GAP может быть только один, и он здесь. */
typedef void (*ble_mouse_gap_hook_t)(int event, void *param);
void ble_mouse_set_gap_hook(ble_mouse_gap_hook_t hook);

/* Удалить все сохранённые пары. */
void ble_mouse_forget_all(void);
