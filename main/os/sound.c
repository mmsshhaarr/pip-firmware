/*
 * Простые звуки для игр: тоны через кодек ES8311 и динамик платы.
 *
 * pip_sound_tone() только ставит тон в очередь и сразу возвращается —
 * играет отдельная маленькая задача. Через 1,5 с тишины кодек и усилитель
 * выключаются (меньше шипения и расход батареи).
 */
#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"

static const char *TAG = "sound";

#define RATE        16000
#define CHUNK       256
#define AMPLITUDE   9000
#define VOLUME      75
#define FADE        64                  /* ~4 мс плавного начала/конца — без щелчков */

typedef struct {
    uint16_t hz, ms;
} tone_t;

static QueueHandle_t s_q;
static esp_codec_dev_handle_t s_spk;
static bool s_open;
static volatile bool s_stop;
static int16_t s_buf[CHUNK];

static bool open_codec(void)
{
    if (s_open) return true;
    if (!s_spk) {
        s_spk = bsp_audio_codec_speaker_init();
        if (!s_spk) {
            ESP_LOGW(TAG, "speaker init failed");
            return false;
        }
    }
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = RATE, .channel = 1, .bits_per_sample = 16,
    };
    if (esp_codec_dev_open(s_spk, &fs) != 0) return false;
    esp_codec_dev_set_out_vol(s_spk, VOLUME);
    s_open = true;
    return true;
}

static void close_codec(void)
{
    if (!s_open) return;
    esp_codec_dev_close(s_spk);
    s_open = false;
}

static void play(const tone_t *t)
{
    int total = RATE * t->ms / 1000;
    float phase = 0, step = 2.0f * (float)M_PI * t->hz / RATE;
    int done = 0;
    while (done < total && !s_stop) {
        int n = total - done < CHUNK ? total - done : CHUNK;
        for (int i = 0; i < n; i++) {
            int k = done + i;
            float v = 0;
            if (t->hz) {
                /* синус + немного третьей гармоники: звонче на маленьком динамике */
                v = sinf(phase) + 0.3f * sinf(3 * phase);
                phase += step;
                if (phase > 2 * (float)M_PI) phase -= 2 * (float)M_PI;
                float env = 1.0f;
                if (k < FADE) env = (float)k / FADE;
                else if (total - k < FADE) env = (float)(total - k) / FADE;
                v *= env;
            }
            s_buf[i] = (int16_t)(v * AMPLITUDE);
        }
        esp_codec_dev_write(s_spk, s_buf, n * sizeof(int16_t));
        done += n;
    }
}

static void sound_task(void *arg)
{
    tone_t t;
    for (;;) {
        if (xQueueReceive(s_q, &t, s_open ? pdMS_TO_TICKS(1500) : portMAX_DELAY) != pdTRUE) {
            close_codec();
            continue;
        }
        s_stop = false;
        if (!open_codec()) continue;
        play(&t);
    }
}

void pip_sound_tone(uint16_t hz, uint16_t ms)
{
    if (!s_q) {
        s_q = xQueueCreate(24, sizeof(tone_t));
        if (!s_q) return;
        if (xTaskCreate(sound_task, "pip_sound", 3072, NULL, 4, NULL) != pdPASS) {
            vQueueDelete(s_q);
            s_q = NULL;
            return;
        }
    }
    tone_t t = {hz, ms};
    xQueueSend(s_q, &t, 0);
}

void pip_sound_stop(void)
{
    if (!s_q) return;
    xQueueReset(s_q);
    s_stop = true;
}
