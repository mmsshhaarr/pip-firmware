/*
 * PIP — тамагочи. Это не отдельное приложение: питомец и есть «лицо» PIP
 * на главном экране. Три потребности — сытость, радость, бодрость — понемногу
 * убывают и задают настроение глаз; кормить, играть и укладывать спать можно
 * с главного экрана (смахнуть глаза вверх), погладить — коснуться глаз.
 *
 * Время, пока часы были выключены, учитывается, если часы знают время (Wi-Fi).
 * Работает только в потоке LVGL.
 */
#include <time.h>
#include <string.h>
#include "esp_timer.h"
#include "pip_os.h"

/* убыль (из 100) за час */
#define FOOD_PER_H          12.0f
#define FUN_PER_H           14.0f
#define ENERGY_PER_H        6.0f
#define SLEEP_ENERGY_PER_H  25.0f
#define SLEEP_FOOD_PER_H    4.0f
#define MAX_AWAY_S          (7 * 24 * 3600)
#define SAVE_EVERY_US       (60 * 1000000LL)
#define NIGHT_IDLE_MS       (3 * 60 * 1000)

static float s_stat[PIP_PET_STAT_COUNT];
static bool s_sleep, s_auto_sleep, s_inited;
static int64_t s_last_us, s_saved_us;

static float clampf(float v)
{
    return v < 0 ? 0 : (v > 100 ? 100 : v);
}

static void add(pip_pet_stat_t s, float d)
{
    s_stat[s] = clampf(s_stat[s] + d);
}

static void elapse(float sec)
{
    while (sec > 0) {                       /* по часу за шаг — сон заканчивается вовремя */
        float step = sec > 3600 ? 3600 : sec, h = step / 3600.0f;
        if (s_sleep) {
            add(PIP_PET_ENERGY, SLEEP_ENERGY_PER_H * h);
            add(PIP_PET_FOOD, -SLEEP_FOOD_PER_H * h);
            if (s_stat[PIP_PET_ENERGY] >= 100) s_sleep = s_auto_sleep = false;   /* выспался */
        } else {
            add(PIP_PET_FOOD, -FOOD_PER_H * h);
            add(PIP_PET_FUN, -FUN_PER_H * h);
            add(PIP_PET_ENERGY, -ENERGY_PER_H * h);
        }
        sec -= step;
    }
}

static void save(void)
{
    pip_store_set("pet_food", (uint32_t)(s_stat[PIP_PET_FOOD] * 100));
    pip_store_set("pet_fun", (uint32_t)(s_stat[PIP_PET_FUN] * 100));
    pip_store_set("pet_energy", (uint32_t)(s_stat[PIP_PET_ENERGY] * 100));
    pip_store_set("pet_sleep", s_sleep);
    pip_store_set("pet_time", pip_time_valid() ? (uint32_t)time(NULL) : 0);
    pip_store_set("pet_init", 1);
    s_saved_us = esp_timer_get_time();
}

void pip_pet_init(void)
{
    s_inited = true;
    s_last_us = s_saved_us = esp_timer_get_time();
    if (!pip_store_get("pet_init", 0)) {
        for (int i = 0; i < PIP_PET_STAT_COUNT; i++) s_stat[i] = 80;
        return;
    }
    s_stat[PIP_PET_FOOD] = pip_store_get("pet_food", 8000) / 100.0f;
    s_stat[PIP_PET_FUN] = pip_store_get("pet_fun", 8000) / 100.0f;
    s_stat[PIP_PET_ENERGY] = pip_store_get("pet_energy", 8000) / 100.0f;
    s_sleep = pip_store_get("pet_sleep", 0) != 0;
    /* сколько часы были выключены — посчитаем, когда появится точное время */
}

static bool is_night(int *hour)
{
    if (!pip_time_valid()) return false;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (hour) *hour = tm.tm_hour;
    return tm.tm_hour >= 23 || tm.tm_hour < 7;
}

void pip_pet_update(void)
{
    if (!s_inited) pip_pet_init();
    int64_t now = esp_timer_get_time();
    elapse((now - s_last_us) / 1e6f);
    s_last_us = now;

    /* время выключения: один раз, как только часы узнали время */
    static bool s_away_done;
    if (!s_away_done && pip_time_valid()) {
        s_away_done = true;
        uint32_t then = pip_store_get("pet_time", 0);
        time_t t = time(NULL);
        if (then && t > (time_t)then) {
            float away = (float)(t - then) - (now - s_saved_us) / 1e6f;   /* без уже посчитанного */
            if (away > MAX_AWAY_S) away = MAX_AWAY_S;
            if (away > 0) elapse(away);
        }
        save();
    }

    /* ночью сам засыпает, если его давно не трогали; утром сам просыпается */
    int hour = 12;
    bool night = is_night(&hour);
    if (night && !s_sleep && lv_display_get_inactive_time(NULL) > NIGHT_IDLE_MS) {
        s_sleep = s_auto_sleep = true;
        save();
    } else if (!night && s_auto_sleep && s_sleep && hour >= 7) {
        s_sleep = s_auto_sleep = false;
    }

    if (now - s_saved_us > SAVE_EVERY_US) save();
}

float pip_pet_stat(pip_pet_stat_t s)
{
    return s < PIP_PET_STAT_COUNT ? s_stat[s] : 0;
}

bool pip_pet_sleeping(void)
{
    return s_sleep;
}

pip_emotion_t pip_pet_mood(const char **status)
{
    const char *st = NULL;
    pip_emotion_t m;
    if (s_sleep) {
        m = PIP_EMO_SLEEPY;
        st = "PIP спит… z Z";
    } else if (s_stat[PIP_PET_FOOD] < 20) {
        m = PIP_EMO_SAD;
        st = "PIP хочет есть";
    } else if (s_stat[PIP_PET_ENERGY] < 20) {
        m = PIP_EMO_SLEEPY;
        st = "PIP хочет спать";
    } else if (s_stat[PIP_PET_FUN] < 20) {
        m = PIP_EMO_BORED;
        st = "PIP скучает";
    } else if (s_stat[PIP_PET_FOOD] < 40 || s_stat[PIP_PET_FUN] < 40 || s_stat[PIP_PET_ENERGY] < 40) {
        m = PIP_EMO_NEUTRAL;
    } else {
        m = PIP_EMO_HAPPY;
    }
    if (status) *status = st;
    return m;
}

static pip_emotion_t wake(const char **say)
{
    s_sleep = s_auto_sleep = false;
    if (s_stat[PIP_PET_ENERGY] < 50) {
        *say = "Ну зачем разбудил…";
        return PIP_EMO_ANGRY;
    }
    *say = "Доброе утро!";
    return PIP_EMO_HAPPY;
}

pip_emotion_t pip_pet_do(pip_pet_action_t a, const char **say)
{
    static const char *dummy;
    if (!say) say = &dummy;
    *say = NULL;
    if (!s_inited) pip_pet_init();
    pip_emotion_t r = PIP_EMO_HAPPY;

    if (s_sleep && a != PIP_PET_SLEEP && a != PIP_PET_TALK && a != PIP_PET_GAME) {
        r = wake(say);
        save();
        return r;
    }
    switch (a) {
    case PIP_PET_FEED:
        if (s_stat[PIP_PET_FOOD] > 90) {
            *say = "Я сыт!";
            return PIP_EMO_CONFUSED;
        }
        add(PIP_PET_FOOD, 25);
        *say = "Ням-ням!";
        pip_sound_tone(523, 70);
        pip_sound_tone(0, 40);
        pip_sound_tone(523, 70);
        pip_sound_tone(0, 40);
        pip_sound_tone(784, 120);
        r = PIP_EMO_HAPPY;
        break;
    case PIP_PET_PLAY:
        if (s_stat[PIP_PET_ENERGY] < 10) {
            *say = "Нет сил играть…";
            return PIP_EMO_SLEEPY;
        }
        add(PIP_PET_FUN, 20);
        add(PIP_PET_ENERGY, -8);
        add(PIP_PET_FOOD, -4);
        *say = "Ура, играем!";
        {
            static const uint16_t tune[] = {659, 784, 880, 1047, 880, 1047};
            for (size_t i = 0; i < sizeof(tune) / sizeof(tune[0]); i++) pip_sound_tone(tune[i], 90);
        }
        r = PIP_EMO_JOY;
        break;
    case PIP_PET_SLEEP:
        if (s_sleep) {
            r = wake(say);
            break;
        }
        s_sleep = true;
        s_auto_sleep = false;
        *say = "Спокойной ночи…";
        pip_sound_tone(392, 160);
        pip_sound_tone(330, 160);
        pip_sound_tone(262, 300);
        r = PIP_EMO_SLEEPY;
        break;
    case PIP_PET_STROKE:
        add(PIP_PET_FUN, 2);
        r = PIP_EMO_LOVE;
        break;
    case PIP_PET_SHAKE:
        add(PIP_PET_FUN, -2);
        r = PIP_EMO_DIZZY;
        break;
    case PIP_PET_TALK:
        add(PIP_PET_FUN, 5);
        return PIP_EMO_HAPPY;
    case PIP_PET_GAME:
        add(PIP_PET_FUN, 10);
        add(PIP_PET_ENERGY, -3);
        return PIP_EMO_JOY;
    }
    save();
    return r;
}
