/*
 * Голосовой помощник PIP.
 *
 * Как это работает:
 *   1) пока палец держит глаза на главном экране, пишем звук с микрофонов
 *      платы (ES7210, 16 кГц) в PSRAM;
 *   2) отправляем запись в Groq (модель Whisper) — получаем текст;
 *   3) отправляем текст в Claude (Anthropic API) — получаем короткий ответ
 *      с меткой эмоции в начале, например «[happy] Привет!»;
 *   4) главный экран показывает ответ, а глаза — эмоцию.
 *
 * Ключи API вводятся с телефона на странице, которую раздаёт сами часы
 * (assistant_web.c), и хранятся только в NVS платы — не в репозитории.
 *
 * Вся работа идёт в отдельной задаче; интерфейс (поток LVGL) только
 * опрашивает состояние через pip_assistant_state()/pip_assistant_result().
 */
#include <string.h>
#include <stdio.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "nvs.h"
#include "cJSON.h"
#include "bsp/esp-bsp.h"
#include "pip_os.h"

static const char *TAG = "assistant";

#define NS              "pip_ai"
#define SAMPLE_RATE     16000
#define MAX_SECONDS     12
#define MIN_MS          500
#define CHUNK_FRAMES    512                         /* 32 мс */
#define MAX_FRAMES      (SAMPLE_RATE * MAX_SECONDS)
#define RESP_MAX        (48 * 1024)
#define HISTORY_TURNS   6                           /* сколько пар «вопрос-ответ» помнить */
#define HISTORY_IDLE_US (15LL * 60 * 1000000)       /* через 15 мин тишины разговор начинается заново */

#define GROQ_URL    "https://api.groq.com/openai/v1/audio/transcriptions"
#define GROQ_MODEL  "whisper-large-v3-turbo"
#define CLAUDE_URL  "https://api.anthropic.com/v1/messages"
#define CLAUDE_MODEL "claude-opus-5-5"

static const char *k_system_prompt =
    "Ты — PIP, маленький дружелюбный помощник, который живёт в круглых умных часах "
    "с большими мультяшными глазами. С тобой говорят голосом; речь распознаётся "
    "автоматически и может содержать ошибки — угадывай смысл. Ответ показывается "
    "текстом на маленьком круглом экране, поэтому отвечай по-русски и коротко: "
    "обычно 1–3 предложения, без markdown, списков, эмодзи и ссылок. "
    "В самом начале каждого ответа поставь одну метку эмоции, которую покажут твои "
    "глаза: [neutral], [happy], [joy], [sad], [angry], [surprised], [sleepy], "
    "[suspicious], [love], [scared], [dizzy], [wink], [confused] или [bored]. "
    "Пример: «[happy] Привет! Чем помочь?». У тебя нет доступа к интернету, "
    "календарю и другим устройствам; если просят то, чего ты не умеешь, честно "
    "и коротко скажи об этом. Текущие дата и время указаны в квадратных скобках "
    "в начале сообщения пользователя. Ты ещё и тамагочи: в тех же скобках — твоё "
    "самочувствие (сытость, радость, бодрость в процентах). Если что-то из этого "
    "низкое, можешь коротко и мило попросить покормить, поиграть или дать поспать.";

static const struct { const char *tag; pip_emotion_t emo; } k_tags[] = {
    {"neutral", PIP_EMO_NEUTRAL}, {"happy", PIP_EMO_HAPPY}, {"joy", PIP_EMO_JOY},
    {"sad", PIP_EMO_SAD}, {"angry", PIP_EMO_ANGRY}, {"surprised", PIP_EMO_SURPRISED},
    {"sleepy", PIP_EMO_SLEEPY}, {"suspicious", PIP_EMO_SUSPICIOUS}, {"love", PIP_EMO_LOVE},
    {"scared", PIP_EMO_SCARED}, {"dizzy", PIP_EMO_DIZZY}, {"wink", PIP_EMO_WINK},
    {"confused", PIP_EMO_CONFUSED}, {"bored", PIP_EMO_BORED},
};

/* ---- общее состояние (защищено s_mux) ---- */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static pip_assistant_state_t s_state = PIP_AS_IDLE;
static uint32_t s_seq;
static int s_level;
static char s_result[1024];
static pip_emotion_t s_result_emo = PIP_EMO_NEUTRAL;

static volatile bool s_stop_rec;
static TaskHandle_t s_task;
static char s_key_claude[160];
static char s_key_groq[160];

static esp_codec_dev_handle_t s_mic;
static int16_t *s_audio;            /* стерео-запись в PSRAM, потом сжимается в моно */
static int s_frames;

static cJSON *s_history;            /* массив messages для Claude */
static int64_t s_last_turn_us;

/* ---------- состояние ---------- */
static void set_state(pip_assistant_state_t st, const char *text, pip_emotion_t emo)
{
    taskENTER_CRITICAL(&s_mux);
    s_state = st;
    if (text) {
        strncpy(s_result, text, sizeof(s_result) - 1);
        s_result[sizeof(s_result) - 1] = 0;
    }
    s_result_emo = emo;
    s_seq++;
    taskEXIT_CRITICAL(&s_mux);
}

pip_assistant_state_t pip_assistant_state(uint32_t *seq)
{
    taskENTER_CRITICAL(&s_mux);
    pip_assistant_state_t st = s_state;
    if (seq) *seq = s_seq;
    taskEXIT_CRITICAL(&s_mux);
    return st;
}

int pip_assistant_level(void)
{
    return s_level;
}

void pip_assistant_result(char *text, size_t n, pip_emotion_t *emo)
{
    taskENTER_CRITICAL(&s_mux);
    if (text && n) {
        strncpy(text, s_result, n - 1);
        text[n - 1] = 0;
    }
    if (emo) *emo = s_result_emo;
    taskEXIT_CRITICAL(&s_mux);
}

/* ---------- ключи ---------- */
static void load_keys(void)
{
    nvs_handle_t h;
    s_key_claude[0] = s_key_groq[0] = 0;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return;
    size_t len = sizeof(s_key_claude);
    if (nvs_get_str(h, "claude", s_key_claude, &len) != ESP_OK) s_key_claude[0] = 0;
    len = sizeof(s_key_groq);
    if (nvs_get_str(h, "groq", s_key_groq, &len) != ESP_OK) s_key_groq[0] = 0;
    nvs_close(h);
}

bool pip_assistant_has_key(pip_ai_key_t which)
{
    return (which == PIP_AI_KEY_CLAUDE ? s_key_claude : s_key_groq)[0] != 0;
}

bool pip_assistant_configured(void)
{
    return s_key_claude[0] && s_key_groq[0];
}

void pip_assistant_key_hint(pip_ai_key_t which, char *buf, size_t n)
{
    const char *k = which == PIP_AI_KEY_CLAUDE ? s_key_claude : s_key_groq;
    size_t len = strlen(k);
    if (!len) snprintf(buf, n, "не задан");
    else snprintf(buf, n, "задан (…%s)", len > 4 ? k + len - 4 : k);
}

bool pip_assistant_set_key(pip_ai_key_t which, const char *key)
{
    char *dst = which == PIP_AI_KEY_CLAUDE ? s_key_claude : s_key_groq;
    size_t cap = which == PIP_AI_KEY_CLAUDE ? sizeof(s_key_claude) : sizeof(s_key_groq);
    if (strlen(key) >= cap) return false;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return false;
    const char *name = which == PIP_AI_KEY_CLAUDE ? "claude" : "groq";
    esp_err_t err = key[0] ? nvs_set_str(h, name, key) : nvs_erase_key(h, name);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return false;
    taskENTER_CRITICAL(&s_mux);
    strcpy(dst, key);
    taskEXIT_CRITICAL(&s_mux);
    return true;
}

/* ---------- запись звука ---------- */
static bool record(void)
{
    if (!s_mic) {
        s_mic = bsp_audio_codec_microphone_init();
        if (!s_mic) return false;
    }
    if (!s_audio) {
        s_audio = heap_caps_malloc(MAX_FRAMES * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
        if (!s_audio) return false;
    }
    /* Как в примерах Waveshare: 2 канала ES7210, 16 бит */
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = SAMPLE_RATE, .channel = 2, .bits_per_sample = 16,
    };
    if (esp_codec_dev_open(s_mic, &fs) != 0) return false;
    esp_codec_dev_set_in_gain(s_mic, 30.0f);

    s_frames = 0;
    while (!s_stop_rec && s_frames + CHUNK_FRAMES <= MAX_FRAMES) {
        int16_t *dst = s_audio + s_frames * 2;
        if (esp_codec_dev_read(s_mic, dst, CHUNK_FRAMES * 2 * sizeof(int16_t)) != 0) break;
        int peak = 0;
        for (int i = 0; i < CHUNK_FRAMES * 2; i++) {
            int v = dst[i] < 0 ? -dst[i] : dst[i];
            if (v > peak) peak = v;
        }
        s_level = peak * 100 / 12000 > 100 ? 100 : peak * 100 / 12000;
        s_frames += CHUNK_FRAMES;
    }
    esp_codec_dev_close(s_mic);
    s_level = 0;

    /* Какой из двух каналов — живой микрофон, заранее неизвестно: берём громкий. */
    int64_t e0 = 0, e1 = 0;
    for (int i = 0; i < s_frames; i++) {
        e0 += (int64_t)s_audio[2 * i] * s_audio[2 * i];
        e1 += (int64_t)s_audio[2 * i + 1] * s_audio[2 * i + 1];
    }
    int ch = e1 > e0 ? 1 : 0;
    int skip = SAMPLE_RATE / 10;   /* первые 100 мс — щелчок при включении */
    if (s_frames <= skip) { s_frames = 0; return true; }
    int peak = 1;
    for (int i = skip; i < s_frames; i++) {
        int16_t v = s_audio[2 * i + ch];
        s_audio[i - skip] = v;
        int a = v < 0 ? -v : v;
        if (a > peak) peak = a;
    }
    s_frames -= skip;
    /* Выравниваем громкость: тихая запись распознаётся хуже */
    int gain = 22000 * 16 / peak;
    if (gain > 16 * 8) gain = 16 * 8;
    if (gain > 16) {
        for (int i = 0; i < s_frames; i++) {
            int v = s_audio[i] * gain / 16;
            s_audio[i] = v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
        }
    }
    ESP_LOGI(TAG, "recorded %d ms, ch %d, peak %d", s_frames * 1000 / SAMPLE_RATE, ch, peak);
    return true;
}

/* ---------- HTTPS ---------- */
typedef struct { const void *data; int len; } part_t;

/* POST из нескольких кусков; ответ — в PSRAM-буфер (нужно free). */
static char *http_post(const char *url, const char *ctype, const char *const hdrs[][2], int nh,
                       const part_t *parts, int np, int *status)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 60000,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
    };
    *status = -1;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return NULL;
    esp_http_client_set_header(c, "Content-Type", ctype);
    for (int i = 0; i < nh; i++) esp_http_client_set_header(c, hdrs[i][0], hdrs[i][1]);
    int total = 0;
    for (int i = 0; i < np; i++) total += parts[i].len;
    char *resp = NULL;
    if (esp_http_client_open(c, total) != ESP_OK) goto out;
    for (int i = 0; i < np; i++) {
        const char *p = parts[i].data;
        int left = parts[i].len;
        while (left > 0) {
            int w = esp_http_client_write(c, p, left > 4096 ? 4096 : left);
            if (w <= 0) goto out;
            p += w;
            left -= w;
        }
    }
    if (esp_http_client_fetch_headers(c) < 0) goto out;
    *status = esp_http_client_get_status_code(c);
    resp = heap_caps_malloc(RESP_MAX, MALLOC_CAP_SPIRAM);
    if (!resp) goto out;
    int got = 0;
    while (got < RESP_MAX - 1) {
        int r = esp_http_client_read(c, resp + got, RESP_MAX - 1 - got);
        if (r <= 0) break;
        got += r;
    }
    resp[got] = 0;
out:
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return resp;
}

/* ---------- распознавание речи (Groq Whisper) ---------- */
static bool transcribe(char *out, size_t n, char *err, size_t en)
{
    static const char *B = "----pipboundary7f3a";
    char pre[512], post[64];
    snprintf(pre, sizeof(pre),
             "--%s\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n" GROQ_MODEL "\r\n"
             "--%s\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\nru\r\n"
             "--%s\r\nContent-Disposition: form-data; name=\"response_format\"\r\n\r\ntext\r\n"
             "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"speech.wav\"\r\n"
             "Content-Type: audio/wav\r\n\r\n", B, B, B, B);
    snprintf(post, sizeof(post), "\r\n--%s--\r\n", B);

    uint32_t data_len = s_frames * 2;
    uint8_t wav[44];
    uint32_t v;
    memcpy(wav, "RIFF", 4); v = 36 + data_len; memcpy(wav + 4, &v, 4);
    memcpy(wav + 8, "WAVEfmt ", 8); v = 16; memcpy(wav + 16, &v, 4);
    uint16_t fmt[2] = {1, 1}; memcpy(wav + 20, fmt, 4);             /* PCM, моно */
    v = SAMPLE_RATE; memcpy(wav + 24, &v, 4);
    v = SAMPLE_RATE * 2; memcpy(wav + 28, &v, 4);
    uint16_t blk[2] = {2, 16}; memcpy(wav + 32, blk, 4);
    memcpy(wav + 36, "data", 4); memcpy(wav + 40, &data_len, 4);

    char ctype[80], auth[200];
    snprintf(ctype, sizeof(ctype), "multipart/form-data; boundary=%s", B);
    snprintf(auth, sizeof(auth), "Bearer %s", s_key_groq);
    const char *const hdrs[][2] = {{"Authorization", auth}};
    part_t parts[] = {{pre, strlen(pre)}, {wav, 44}, {s_audio, data_len}, {post, strlen(post)}};
    int status;
    char *resp = http_post(GROQ_URL, ctype, hdrs, 1, parts, 4, &status);
    bool ok = false;
    if (!resp) {
        snprintf(err, en, "Нет связи с сервисом распознавания речи.");
    } else if (status == 200) {
        /* response_format=text — просто строка */
        char *s = resp;
        while (*s == ' ' || *s == '\n' || *s == '\r') s++;
        size_t l = strlen(s);
        while (l && (s[l - 1] == ' ' || s[l - 1] == '\n' || s[l - 1] == '\r')) s[--l] = 0;
        snprintf(out, n, "%s", s);
        ok = true;
    } else if (status == 401 || status == 403) {
        snprintf(err, en, "Groq не принял ключ. Проверьте его в приложении «Помощник».");
    } else if (status == 429) {
        snprintf(err, en, "Groq: слишком много запросов, попробуйте через минуту.");
    } else {
        ESP_LOGW(TAG, "groq %d: %.200s", status, resp);
        snprintf(err, en, "Ошибка распознавания речи (код %d).", status);
    }
    free(resp);
    return ok;
}

/* ---------- Claude ---------- */
static void history_reset(void)
{
    if (s_history) cJSON_Delete(s_history);
    s_history = cJSON_CreateArray();
}

/* Убираем символы, которых нет в шрифте часов (эмодзи и пр.). */
static void sanitize(char *s)
{
    const unsigned char *r = (const unsigned char *)s;
    char *w = s;
    while (*r) {
        uint32_t cp;
        int len;
        if (r[0] < 0x80) { cp = r[0]; len = 1; }
        else if ((r[0] & 0xE0) == 0xC0 && r[1]) { cp = ((r[0] & 0x1F) << 6) | (r[1] & 0x3F); len = 2; }
        else if ((r[0] & 0xF0) == 0xE0 && r[1] && r[2]) {
            cp = ((r[0] & 0x0F) << 12) | ((r[1] & 0x3F) << 6) | (r[2] & 0x3F); len = 3;
        } else {
            len = 1;
            while (r[len] && (r[len] & 0xC0) == 0x80) len++;
            r += len;
            continue;
        }
        const char *rep = NULL;
        bool keep = (cp >= 0x20 && cp <= 0x7E) || cp == '\n' || cp == 0xB0 || cp == 0xAB ||
                    cp == 0xBB || cp == 0x2014 || cp == 0x2026 || cp == 0x2116 || cp == 0x2212 ||
                    cp == 0x401 || (cp >= 0x410 && cp <= 0x44F) || cp == 0x451;
        if (!keep) {
            if (cp == 0x201C || cp == 0x201D || cp == 0x201E) rep = "\"";
            else if (cp == 0x2018 || cp == 0x2019) rep = "'";
            else if (cp == 0x2013) rep = "-";
            else if (cp == 0xA0) rep = " ";
        }
        if (keep) { memmove(w, r, len); w += len; }
        else if (rep) { *w++ = rep[0]; }
        r += len;
    }
    *w = 0;
}

static pip_emotion_t take_tag(char **text)
{
    char *s = *text;
    while (*s == ' ' || *s == '\n') s++;
    pip_emotion_t emo = PIP_EMO_NEUTRAL;
    if (*s == '[') {
        char *e = strchr(s, ']');
        if (e && e - s < 16) {
            for (size_t i = 0; i < sizeof(k_tags) / sizeof(k_tags[0]); i++) {
                size_t l = strlen(k_tags[i].tag);
                if ((size_t)(e - s - 1) == l && strncasecmp(s + 1, k_tags[i].tag, l) == 0) {
                    emo = k_tags[i].emo;
                }
            }
            s = e + 1;
            while (*s == ' ' || *s == '\n') s++;
        }
    }
    *text = s;
    return emo;
}

static void ask_claude(const char *question)
{
    if (!s_history || esp_timer_get_time() - s_last_turn_us > HISTORY_IDLE_US) history_reset();

    /* Время — в сообщении пользователя, а не в system: так начало разговора
     * не меняется, и история остаётся «только дописываемой». */
    char when[160] = "";
    if (pip_time_valid()) {
        static const char *const wd[] = {"воскресенье", "понедельник", "вторник", "среда",
                                         "четверг", "пятница", "суббота"};
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        snprintf(when, sizeof(when), "[%02d.%02d.%04d %s %02d:%02d] ", tm.tm_mday, tm.tm_mon + 1,
                 tm.tm_year + 1900, wd[tm.tm_wday], tm.tm_hour, tm.tm_min);
    }
    /* самочувствие PIP-тамагочи (чтение чисел из другой задачи — безвредно) */
    size_t wl = strlen(when);
    snprintf(when + wl, sizeof(when) - wl, "[сытость %d%%, радость %d%%, бодрость %d%%%s] ",
             (int)pip_pet_stat(PIP_PET_FOOD), (int)pip_pet_stat(PIP_PET_FUN),
             (int)pip_pet_stat(PIP_PET_ENERGY), pip_pet_sleeping() ? ", спал" : "");
    char *utext = malloc(strlen(when) + strlen(question) + 1);
    if (!utext) { set_state(PIP_AS_ERROR, "Не хватает памяти.", PIP_EMO_DIZZY); return; }
    strcpy(utext, when);
    strcat(utext, question);
    cJSON *umsg = cJSON_CreateObject();
    cJSON_AddStringToObject(umsg, "role", "user");
    cJSON_AddStringToObject(umsg, "content", utext);
    free(utext);

    cJSON *req = cJSON_CreateObject();
    cJSON_AddStringToObject(req, "model", CLAUDE_MODEL);
    cJSON_AddNumberToObject(req, "max_tokens", 2048);
    cJSON_AddStringToObject(req, "system", k_system_prompt);
    cJSON *oc = cJSON_AddObjectToObject(req, "output_config");
    cJSON_AddStringToObject(oc, "effort", "low");
    cJSON_AddStringToObject(req, "fallbacks", "default");
    cJSON *msgs = cJSON_Duplicate(s_history, true);
    cJSON_AddItemToArray(msgs, cJSON_Duplicate(umsg, true));
    cJSON_AddItemToObject(req, "messages", msgs);
    char *body = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (!body) { cJSON_Delete(umsg); set_state(PIP_AS_ERROR, "Не хватает памяти.", PIP_EMO_DIZZY); return; }

    const char *const hdrs[][2] = {
        {"x-api-key", s_key_claude},
        {"anthropic-version", "2026-10-21"},
        {"anthropic-beta", "server-side-fallback-2026-07-01"},
    };
    part_t part = {body, strlen(body)};
    int status;
    char *resp = http_post(CLAUDE_URL, "application/json", hdrs, 3, &part, 1, &status);
    free(body);

    cJSON *root = resp ? cJSON_Parse(resp) : NULL;
    if (!resp) {
        set_state(PIP_AS_ERROR, "Нет связи с Claude. Проверьте Wi-Fi.", PIP_EMO_SAD);
    } else if (status != 200) {
        const char *msg = "";
        cJSON *er = cJSON_GetObjectItem(root, "error");
        cJSON *m = er ? cJSON_GetObjectItem(er, "message") : NULL;
        if (cJSON_IsString(m)) msg = m->valuestring;
        ESP_LOGW(TAG, "claude %d: %s", status, msg);
        char text[200];
        if (status == 401) snprintf(text, sizeof(text), "Claude не принял ключ. Проверьте его в приложении «Помощник».");
        else if (strstr(msg, "credit") || strstr(msg, "balance")) snprintf(text, sizeof(text), "На счёте Anthropic закончились деньги — пополните баланс в console.anthropic.com.");
        else if (status == 429) snprintf(text, sizeof(text), "Слишком много вопросов подряд, подождите минутку.");
        else if (status == 529 || status >= 500) snprintf(text, sizeof(text), "Claude сейчас перегружен, попробуйте чуть позже.");
        else snprintf(text, sizeof(text), "Ошибка Claude (код %d).", status);
        set_state(PIP_AS_ERROR, text, PIP_EMO_SAD);
    } else if (!root) {
        set_state(PIP_AS_ERROR, "Не понял ответ Claude.", PIP_EMO_CONFUSED);
    } else {
        cJSON *sr = cJSON_GetObjectItem(root, "stop_reason");
        cJSON *content = cJSON_GetObjectItem(root, "content");
        if (cJSON_IsString(sr) && strcmp(sr->valuestring, "refusal") == 0) {
            set_state(PIP_AS_ANSWER, "Об этом я говорить не буду.", PIP_EMO_SUSPICIOUS);
        } else if (!cJSON_IsArray(content)) {
            set_state(PIP_AS_ERROR, "Не понял ответ Claude.", PIP_EMO_CONFUSED);
        } else {
            char *text = heap_caps_calloc(1, 4096, MALLOC_CAP_SPIRAM);
            bool fallback = false;
            cJSON *blk;
            cJSON_ArrayForEach(blk, content) {
                cJSON *type = cJSON_GetObjectItem(blk, "type");
                if (!cJSON_IsString(type)) continue;
                if (strcmp(type->valuestring, "fallback") == 0) fallback = true;
                cJSON *t = cJSON_GetObjectItem(blk, "text");
                if (text && strcmp(type->valuestring, "text") == 0 && cJSON_IsString(t)) {
                    strncat(text, t->valuestring, 4095 - strlen(text));
                }
            }
            if (!text) {
                set_state(PIP_AS_ERROR, "Не хватает памяти.", PIP_EMO_DIZZY);
            } else {
                char *shown = text;
                pip_emotion_t emo = take_tag(&shown);
                sanitize(shown);
                set_state(PIP_AS_ANSWER, shown[0] ? shown : "…", emo);
                free(text);
                if (fallback) {
                    /* ответ дала запасная модель — начинаем разговор заново */
                    history_reset();
                } else {
                    /* Ответ сохраняем целиком (вместе со служебными блоками) —
                     * так требует API для продолжения разговора. */
                    cJSON_AddItemToArray(s_history, umsg);
                    umsg = NULL;
                    cJSON *amsg = cJSON_CreateObject();
                    cJSON_AddStringToObject(amsg, "role", "assistant");
                    cJSON_AddItemToObject(amsg, "content", cJSON_Duplicate(content, true));
                    cJSON_AddItemToArray(s_history, amsg);
                    /* Старые реплики убираем только с начала, парами. */
                    while (cJSON_GetArraySize(s_history) > HISTORY_TURNS * 2) {
                        cJSON_DeleteItemFromArray(s_history, 0);
                        cJSON_DeleteItemFromArray(s_history, 0);
                    }
                }
                s_last_turn_us = esp_timer_get_time();
            }
        }
    }
    if (umsg) cJSON_Delete(umsg);
    cJSON_Delete(root);
    free(resp);
}

/* ---------- рабочая задача ---------- */
static void assistant_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!pip_net_connected()) {
            set_state(PIP_AS_ERROR, "Нет Wi-Fi — помощнику нужен интернет.", PIP_EMO_SAD);
            continue;
        }
        if (!pip_assistant_configured()) {
            set_state(PIP_AS_ERROR, "Помощник не настроен: откройте приложение «Помощник».", PIP_EMO_CONFUSED);
            continue;
        }
        if (!record()) {
            set_state(PIP_AS_ERROR, "Не удалось включить микрофон.", PIP_EMO_DIZZY);
            continue;
        }
        if (s_frames * 1000 / SAMPLE_RATE < MIN_MS) {
            set_state(PIP_AS_IDLE, "", PIP_EMO_NEUTRAL);   /* слишком коротко — просто отмена */
            continue;
        }
        set_state(PIP_AS_THINKING, "Думаю…", PIP_EMO_CONFUSED);
        char question[512], err[160];
        if (!transcribe(question, sizeof(question), err, sizeof(err))) {
            set_state(PIP_AS_ERROR, err, PIP_EMO_SAD);
            continue;
        }
        ESP_LOGI(TAG, "heard: %s", question);
        if (strlen(question) < 2) {
            set_state(PIP_AS_ERROR, "Не расслышал. Держите глаза и говорите громче.", PIP_EMO_CONFUSED);
            continue;
        }
        ask_claude(question);
    }
}

void pip_assistant_init(void)
{
    load_keys();
    /* Стек побольше: TLS + JSON. Стек — во внутренней памяти. */
    xTaskCreatePinnedToCore(assistant_task, "assistant", 12 * 1024, NULL, 4, &s_task, 1);
}

void pip_assistant_listen_start(void)
{
    pip_assistant_state_t st = pip_assistant_state(NULL);
    if (st == PIP_AS_LISTENING || st == PIP_AS_THINKING || !s_task) return;
    s_stop_rec = false;
    set_state(PIP_AS_LISTENING, "Слушаю…", PIP_EMO_SURPRISED);
    xTaskNotifyGive(s_task);
}

void pip_assistant_listen_stop(void)
{
    s_stop_rec = true;
}

void pip_assistant_dismiss(void)
{
    pip_assistant_state_t st = pip_assistant_state(NULL);
    if (st == PIP_AS_ANSWER || st == PIP_AS_ERROR) set_state(PIP_AS_IDLE, NULL, PIP_EMO_NEUTRAL);
}
