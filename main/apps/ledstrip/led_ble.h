/*
 * Управление Bluetooth-контроллерами LED-лент семейства ELK-BLEDOM / MELK / LEDBLE
 * (приложения LotusLamp X, Lotus Lantern, duoCo Strip, Happy Lighting).
 *
 * Часы подключаются к контроллеру как телефон (GATT-клиент) и пишут в
 * характеристику 0xFFF3 (или 0xFFE1) короткие команды «7E … EF».
 * Bluetooth-мышь/пульт ТВ при этом продолжает работать.
 * Протокол взят из открытой интеграции Home Assistant dave-code-ruiz/elkbledom.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LED_ST_IDLE,        /* приложение закрыто */
    LED_ST_BT_START,    /* поднимаем Bluetooth */
    LED_ST_SCANNING,    /* ищем ленту */
    LED_ST_CONNECTING,  /* подключаемся */
    LED_ST_READY,       /* подключено, можно управлять */
    LED_ST_NOT_FOUND,   /* ленты рядом не видно (повторим поиск) */
    LED_ST_FAILED,      /* Bluetooth не запустился */
} led_state_t;

/* Начать работу (поиск + подключение) / закончить (отключиться). */
void led_ble_begin(void);
void led_ble_end(void);

led_state_t led_ble_state(void);
const char *led_ble_name(void);          /* имя найденной ленты */
const char *led_ble_dialect_name(void);  /* вариант протокола */
/* После подключения лента точно включена (MELK: «приветствие» + включение) */
bool led_ble_on_after_connect(void);
/* Имена устройств, увиденных при последнем поиске (для подсказки, если лента не нашлась). */
void led_ble_seen(char *buf, int n);

/* Забыть сохранённую ленту и искать заново. */
void led_ble_forget(void);
/* Перебрать вариант протокола вручную (если лента не реагирует). */
void led_ble_next_dialect(void);

/* Команды (не блокируют; отправляет фоновая задача) */
void led_ble_power(bool on);
void led_ble_color(uint8_t r, uint8_t g, uint8_t b);
void led_ble_brightness(uint8_t percent);  /* 1..100 */
void led_ble_speed(uint8_t percent);       /* 0..100 */
void led_ble_effect(int index);            /* индекс в списке эффектов */
int led_ble_effect_count(void);
const char *led_ble_effect_name(int index);
