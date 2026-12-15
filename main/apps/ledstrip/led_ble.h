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

/* Варианты протокола, которые можно задать заранее (см. led_ble.c) */
#define LED_DIALECT_AUTO    (-1)
#define LED_DIALECT_ELK     0
#define LED_DIALECT_MELK_OX 3   /* MELK-OA10/OC10/OF10 */

/* Какое устройство искать: начало имени в эфире (NULL — любое подходящее)
 * и вариант протокола (LED_DIALECT_AUTO — по имени). Вызывать до led_ble_begin(). */
void led_ble_set_target(const char *name_prefix, int dialect);
/* Сколько команд ушло успешно / с ошибкой (для отладки на экране) */
void led_ble_stats(uint32_t *ok, uint32_t *err);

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

/* Экран управления лентой (ledstrip_app.c): title — имя для экрана («Лампа диван»),
 * ble_prefix и dialect — как в led_ble_set_target(). */
void ledstrip_open(const char *title, const char *ble_prefix, int dialect);
