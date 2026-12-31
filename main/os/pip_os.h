/*
 * PIP OS — маленькая «операционная оболочка» для круглых часов-платы
 * Waveshare ESP32-S3-Touch-AMOLED-1.75C.
 *
 * Здесь описано всё, что нужно приложению:
 *   - структура приложения pip_app_t (как добавить свою программу);
 *   - настройки (яркость, часовой пояс, мышь…);
 *   - батарея/питание, Wi-Fi и время, гироскоп.
 *
 * Правило LVGL: функции lv_* можно вызывать только из потока LVGL
 * (колбэки событий и lv_timer — уже там) либо под bsp_display_lock().
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PIP_OS_NAME     "PIP OS"
#define PIP_OS_VERSION  "0.23.0"
#define PIP_SCREEN_SIZE 466           /* круглый экран 466×466 */
#define PIP_ICON_SIZE   92            /* сторона картинки-значка */
#define PIP_CENTER      (PIP_SCREEN_SIZE / 2)

/* ---------- Шрифты (с кириллицей и значками) ---------- */
LV_FONT_DECLARE(pip_font_20);
LV_FONT_DECLARE(pip_font_28);
LV_FONT_DECLARE(pip_font_clock);
LV_FONT_DECLARE(pip_font_icons);
LV_FONT_DECLARE(pip_font_44);      /* цифры, «:», «?», «!», X, O */
LV_FONT_DECLARE(pip_font_hands);   /* камень/бумага/ножницы/сердце, 110 px */

/* Значки Font Awesome, которых нет среди стандартных LV_SYMBOL_* */
#define PIP_SYMBOL_TV          "\xEF\x89\xAC" /* 0xF26C */
#define PIP_SYMBOL_POINTER     "\xEF\x89\x85" /* 0xF245 */
#define PIP_SYMBOL_SUN         "\xEF\x86\x85" /* 0xF185 */
#define PIP_SYMBOL_MOON        "\xEF\x86\x86" /* 0xF186 */
#define PIP_SYMBOL_INFO        "\xEF\x81\x9A" /* 0xF05A */
#define PIP_SYMBOL_CROSSHAIRS  "\xEF\x81\x9B" /* 0xF05B */
#define PIP_SYMBOL_UNDO        "\xEF\x83\xA2" /* 0xF0E2 */
#define PIP_SYMBOL_CLOCK       "\xEF\x80\x97" /* 0xF017 */
#define PIP_SYMBOL_HAND        "\xEF\x89\x9A" /* 0xF25A */
#define PIP_SYMBOL_ROCK        "\xEF\x89\x95" /* 0xF255 */
#define PIP_SYMBOL_PAPER       "\xEF\x89\x96" /* 0xF256 */
#define PIP_SYMBOL_SCISSORS    "\xEF\x89\x97" /* 0xF257 */
#define PIP_SYMBOL_HASHTAG     "\xEF\x8A\x92" /* 0xF292 */
#define PIP_SYMBOL_DOT_CIRCLE  "\xEF\x86\x92" /* 0xF192 */
#define PIP_SYMBOL_ARROWS      "\xEF\x82\xB2" /* 0xF0B2 */
#define PIP_SYMBOL_GAMEPAD     "\xEF\x84\x9B" /* 0xF11B */
#define PIP_SYMBOL_HEART       "\xEF\x80\x84" /* 0xF004 */
#define PIP_SYMBOL_MIC         "\xEF\x84\xB0" /* 0xF130 */

/* ---------- Приложения ---------- */
typedef struct pip_app {
    const char *name;    /* подпись в лаунчере, по-русски */
    const char *icon;    /* значок (символ из pip_font_icons) */
    const lv_font_t *icon_font; /* другой шрифт для icon; NULL — pip_font_icons */
    uint32_t    color;   /* цвет кружка-иконки, 0xRRGGBB */
    const lv_image_dsc_t *image; /* круглая картинка вместо icon (tools/icons); NULL — кружок со значком */
    /* Построить интерфейс на готовом экране screen (466×466, чёрный фон). */
    void (*create)(lv_obj_t *screen);
    /* Освободить ресурсы перед закрытием (экран удалит сама ОС). Можно NULL. */
    void (*destroy)(void);
    /* «Назад» (свайп вправо / кнопка BOOT). Вернуть true, если приложение
     * обработало его само; false — ОС закроет приложение. Можно NULL. */
    bool (*on_back)(void);
} pip_app_t;

/* Списки для экранов «Приложения» и «Игры» (apps/apps.c) */
extern const pip_app_t *const pip_apps[];
extern const size_t pip_apps_count;
extern const pip_app_t *const pip_games[];
extern const size_t pip_games_count;

/* Экран «Дом»: умные устройства по комнатам (apps/home/home.c) */
void pip_home_build(lv_obj_t *tile);

void pip_os_start(void);                 /* построить домашний экран */
void pip_app_open(const pip_app_t *app);
void pip_app_close(void);                /* вернуться на домашний экран */
const pip_app_t *pip_app_current(void);

/* Экран не гаснет, пока on == true (например, во время калибровки). */
void pip_keep_awake(bool on);
bool pip_screen_is_on(void);
void pip_screen_wake(void);

/* Помощники для круглой вёрстки */
lv_obj_t *pip_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text);
lv_obj_t *pip_round_button(lv_obj_t *parent, int size, uint32_t color, const char *symbol,
                           const lv_font_t *font);
void pip_toast(const char *text);        /* всплывающая подсказка на 2 с */

/* ---------- «Лицо» PIP: мультяшные глаза с эмоциями (os/face.c) ---------- */
typedef enum {
    PIP_EMO_NEUTRAL, PIP_EMO_HAPPY, PIP_EMO_JOY, PIP_EMO_SAD, PIP_EMO_ANGRY,
    PIP_EMO_SURPRISED, PIP_EMO_SLEEPY, PIP_EMO_SUSPICIOUS, PIP_EMO_LOVE, PIP_EMO_SCARED,
    PIP_EMO_DIZZY, PIP_EMO_WINK, PIP_EMO_CONFUSED, PIP_EMO_BORED,
    PIP_EMO_COUNT
} pip_emotion_t;

lv_obj_t *pip_face_create(lv_obj_t *parent);      /* 466×466, прозрачный фон */
void pip_face_set_mood(pip_emotion_t e);           /* постоянное настроение */
void pip_face_react(pip_emotion_t e, uint32_t ms); /* эмоция на время, потом обратно */
void pip_face_look(float x, float y);              /* −1..1, куда смотрят зрачки */
const char *pip_emotion_name(pip_emotion_t e);

/* Голосовой помощник пока заморожен (решение Михаила, 12.12.2026): код остаётся,
 * но не запускается и не виден в приложениях. Включить — поставить 1. */
#ifndef PIP_ENABLE_ASSISTANT
#define PIP_ENABLE_ASSISTANT 0
#endif

/* ---------- Голосовой помощник (os/assistant.c) ----------
 * Держите глаза на главном экране → запись → Groq Whisper (текст) → Claude (ответ). */
typedef enum {
    PIP_AS_IDLE, PIP_AS_LISTENING, PIP_AS_THINKING, PIP_AS_ANSWER, PIP_AS_ERROR,
} pip_assistant_state_t;
typedef enum { PIP_AI_KEY_CLAUDE, PIP_AI_KEY_GROQ } pip_ai_key_t;

void pip_assistant_init(void);
bool pip_assistant_configured(void);                 /* оба ключа заданы */
bool pip_assistant_has_key(pip_ai_key_t which);
void pip_assistant_key_hint(pip_ai_key_t which, char *buf, size_t n); /* «задан (…abcd)» */
bool pip_assistant_set_key(pip_ai_key_t which, const char *key);      /* "" — удалить */
void pip_assistant_listen_start(void);
void pip_assistant_listen_stop(void);
void pip_assistant_dismiss(void);                    /* скрыть ответ/ошибку */
/* seq растёт при каждой смене состояния — по нему видно, что пора обновить экран */
pip_assistant_state_t pip_assistant_state(uint32_t *seq);
int  pip_assistant_level(void);                      /* громкость 0..100 во время записи */
void pip_assistant_result(char *text, size_t n, pip_emotion_t *emo);
/* Страница настройки ключей по Wi-Fi (http://<IP часов>/) */
void pip_assistant_web_start(void);
void pip_assistant_web_stop(void);
uint32_t pip_assistant_web_saves(void);              /* сколько раз сохраняли */

/* ---------- PIP-тамагочи: потребности задают настроение глаз (os/pet.c) ---------- */
typedef enum { PIP_PET_FOOD, PIP_PET_FUN, PIP_PET_ENERGY, PIP_PET_STAT_COUNT } pip_pet_stat_t;
typedef enum {
    PIP_PET_FEED, PIP_PET_PLAY, PIP_PET_SLEEP,   /* кнопки ухода (SLEEP второй раз — разбудить) */
    PIP_PET_STROKE, PIP_PET_SHAKE,               /* погладили / потрясли */
    PIP_PET_TALK, PIP_PET_GAME,                  /* поговорили с помощником / сыграли в игру */
} pip_pet_action_t;

void pip_pet_init(void);
void pip_pet_update(void);                       /* раз в секунду: убыль, автосон, сохранение */
float pip_pet_stat(pip_pet_stat_t s);            /* 0..100 */
bool pip_pet_sleeping(void);
/* Настроение по потребностям; status — фраза («PIP хочет есть») или NULL, если всё хорошо */
pip_emotion_t pip_pet_mood(const char **status);
/* Сделать действие; вернуть эмоцию-реакцию, say — короткая фраза или NULL */
pip_emotion_t pip_pet_do(pip_pet_action_t a, const char **say);

/* ---------- Настройки (хранятся в NVS) ---------- */
typedef struct {
    uint8_t  brightness;        /* 5..100 % */
    uint16_t screen_timeout_s;  /* 0 = никогда не гаснуть */
    uint8_t  tz_index;          /* индекс в pip_timezones */
    uint8_t  mouse_speed;       /* 1..10 */
    bool     mouse_invert_x;
    bool     mouse_invert_y;
    uint8_t  mouse_mode;        /* 0 = поворот руки (гироскоп), 1 = наклон (джойстик), 2 = палец (тачпад) */
} pip_settings_t;

typedef struct {
    const char *label;          /* «Москва (UTC+3)» */
    const char *posix;          /* POSIX TZ-строка */
} pip_timezone_t;

extern const pip_timezone_t pip_timezones[];
extern const size_t pip_timezones_count;

void pip_settings_load(void);
void pip_settings_save(void);
pip_settings_t *pip_settings(void);
void pip_settings_apply_brightness(void);

/* ---------- Питание (AXP2101) ---------- */
typedef struct {
    bool     ok;          /* микросхема питания ответила */
    bool     battery;     /* аккумулятор подключён */
    bool     charging;
    bool     usb;         /* есть питание от USB */
    int      percent;     /* 0..100, -1 если неизвестно */
    uint16_t battery_mv;
} pip_power_t;

void pip_power_init(void);
pip_power_t pip_power_get(void);
bool pip_power_key_short_pressed(void);  /* «съедает» событие нажатия PWR */
void pip_power_off(void);

/* ---------- Сеть и время ---------- */
void pip_net_init(void);
bool pip_net_connected(void);
bool pip_net_has_credentials(void);
const char *pip_net_ssid(void);
void pip_net_ip_str(char *buf, size_t len);
/* Подключиться к новой сети; блокирует до timeout_ms. true — получен IP. */
bool pip_net_connect_blocking(const char *ssid, const char *pass, int timeout_ms);
void pip_net_forget(void);
void pip_time_apply_tz(void);
bool pip_time_valid(void);

/* Improv Wi-Fi через USB: настройка Wi-Fi прямо со страницы прошивки */
void pip_improv_start(void);

/* ---------- Гироскоп/акселерометр QMI8658 ---------- */
bool pip_imu_init(void);
bool pip_imu_ok(void);
/* acc — в g (1.0 = сила тяжести), gyro — в градусах/с. */
bool pip_imu_read(float acc[3], float gyro[3]);

/* ---------- Звук (динамик через ES8311, os/sound.c) ---------- */
/* Поставить тон в очередь (hz = 0 — пауза). Не блокирует. */
void pip_sound_tone(uint16_t hz, uint16_t ms);
void pip_sound_stop(void);                  /* оборвать звук и очистить очередь */

/* ---------- Хранилище чисел для игр: рекорды и т. п. (os/store.c) ---------- */
uint32_t pip_store_get(const char *key, uint32_t def);   /* ключ — до 15 символов */
void pip_store_set(const char *key, uint32_t value);
/* То же для структур (сохранённая партия). get вернёт false, если записи нет
 * или её размер другой (сменилась версия структуры). */
bool pip_store_get_blob(const char *key, void *data, size_t size);
void pip_store_set_blob(const char *key, const void *data, size_t size);

#ifdef __cplusplus
}
#endif
