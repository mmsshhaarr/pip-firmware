/*
 * Страница настройки помощника, которую раздают сами часы по Wi-Fi.
 * Открывается с телефона (в той же сети) по адресу http://<IP часов>/ —
 * адрес показывает приложение «Помощник». Работает, только пока это
 * приложение открыто. Сохранённые ключи страница не показывает, только
 * последние 4 символа.
 */
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include "esp_http_server.h"
#include "esp_log.h"
#include "pip_os.h"

static const char *TAG = "ai_web";
static httpd_handle_t s_srv;
static volatile uint32_t s_saved_count;

static const char *k_head =
    "<!DOCTYPE html><html lang=ru><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>PIP — помощник</title><style>"
    "body{font-family:system-ui,sans-serif;background:#111;color:#eee;max-width:560px;margin:auto;padding:16px;line-height:1.45}"
    "h1{font-size:22px}a{color:#8ab4f8}label{display:block;margin-top:18px;font-weight:600}"
    "input{width:100%;box-sizing:border-box;padding:12px;font-size:16px;border-radius:10px;border:1px solid #444;background:#222;color:#eee}"
    "button{margin-top:22px;width:100%;padding:14px;font-size:17px;border:0;border-radius:12px;background:#0a84ff;color:#fff}"
    ".s{color:#9a9aa0;font-size:14px}.ok{color:#34c759}ol{padding-left:20px}"
    "</style></head><body>";

static void url_decode(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++) {
        if (*r == '+') *w++ = ' ';
        else if (*r == '%' && isxdigit((unsigned char)r[1]) && isxdigit((unsigned char)r[2])) {
            char hex[3] = {r[1], r[2], 0};
            *w++ = (char)strtol(hex, NULL, 16);
            r += 2;
        } else *w++ = *r;
    }
    *w = 0;
}

/* Убираем пробелы по краям: при копировании ключа их легко захватить. */
static void trim(char *s)
{
    char *b = s;
    while (*b && isspace((unsigned char)*b)) b++;
    memmove(s, b, strlen(b) + 1);
    size_t l = strlen(s);
    while (l && isspace((unsigned char)s[l - 1])) s[--l] = 0;
}

static esp_err_t page_get(httpd_req_t *req)
{
    char claude[48], groq[48];
    pip_assistant_key_hint(PIP_AI_KEY_CLAUDE, claude, sizeof(claude));
    pip_assistant_key_hint(PIP_AI_KEY_GROQ, groq, sizeof(groq));
    const char *saved = strstr(req->uri, "saved") ? "<p class=ok>Сохранено! Можно возвращаться к часам.</p>" : "";
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(req, k_head);
    char buf[1400];
    snprintf(buf, sizeof(buf),
        "<h1>Помощник PIP</h1>%s"
        "<p>Помощнику нужны два ключа. Они хранятся только в памяти часов.</p>"
        "<form method=post action=/save>"
        "<label>1. Ключ Claude (ответы)</label>"
        "<p class=s>Сейчас: %s. Где взять: <a href='https://console.anthropic.com/settings/keys' target=_blank>console.anthropic.com</a> → "
        "API Keys → Create Key. Сервис платный: нужно пополнить баланс (Billing), "
        "на короткие вопросы уходят центы.</p>"
        "<input name=claude type=password autocomplete=off placeholder='sk-ant-…  (пусто — не менять)'>"
        "<label>2. Ключ Groq (распознавание речи)</label>"
        "<p class=s>Сейчас: %s. Где взять: <a href='https://console.groq.com/keys' target=_blank>console.groq.com/keys</a> → "
        "Create API Key. Есть бесплатный тариф.</p>"
        "<input name=groq type=password autocomplete=off placeholder='gsk_…  (пусто — не менять)'>"
        "<button type=submit>Сохранить</button></form>",
        saved, claude, groq);
    httpd_resp_sendstr_chunk(req, buf);
    httpd_resp_sendstr_chunk(req,
        "<form method=post action=/clear><button style='background:#3a3a3c'>Удалить оба ключа</button></form>"
        "<p class=s>Как пользоваться: на главном экране часов нажмите и держите глаза, "
        "говорите, затем отпустите. Ответ появится на экране.</p></body></html>");
    httpd_resp_sendstr_chunk(req, NULL);
    return ESP_OK;
}

static void redirect(httpd_req_t *req, const char *to)
{
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", to);
    httpd_resp_sendstr(req, "");
}

static esp_err_t save_post(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > 1024) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad size");
        return ESP_FAIL;
    }
    char body[1025];
    int got = 0;
    while (got < (int)req->content_len) {
        int r = httpd_req_recv(req, body + got, req->content_len - got);
        if (r <= 0) return ESP_FAIL;
        got += r;
    }
    body[got] = 0;
    char val[256];
    static const struct { const char *name; pip_ai_key_t key; } fields[] = {
        {"claude", PIP_AI_KEY_CLAUDE}, {"groq", PIP_AI_KEY_GROQ},
    };
    for (int i = 0; i < 2; i++) {
        if (httpd_query_key_value(body, fields[i].name, val, sizeof(val)) == ESP_OK) {
            url_decode(val);
            trim(val);
            if (val[0] && !pip_assistant_set_key(fields[i].key, val)) ESP_LOGW(TAG, "save failed");
        }
    }
    s_saved_count++;
    redirect(req, "/?saved");
    return ESP_OK;
}

static esp_err_t clear_post(httpd_req_t *req)
{
    char tmp[64];
    while (httpd_req_recv(req, tmp, sizeof(tmp)) > 0) {}
    pip_assistant_set_key(PIP_AI_KEY_CLAUDE, "");
    pip_assistant_set_key(PIP_AI_KEY_GROQ, "");
    s_saved_count++;
    redirect(req, "/");
    return ESP_OK;
}

void pip_assistant_web_start(void)
{
    if (s_srv) return;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 6144;
    cfg.lru_purge_enable = true;
    if (httpd_start(&s_srv, &cfg) != ESP_OK) {
        s_srv = NULL;
        return;
    }
    const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = page_get},
        {.uri = "/save", .method = HTTP_POST, .handler = save_post},
        {.uri = "/clear", .method = HTTP_POST, .handler = clear_post},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) httpd_register_uri_handler(s_srv, &uris[i]);
    ESP_LOGI(TAG, "config page started");
}

void pip_assistant_web_stop(void)
{
    if (!s_srv) return;
    httpd_stop(s_srv);
    s_srv = NULL;
}

uint32_t pip_assistant_web_saves(void)
{
    return s_saved_count;
}
