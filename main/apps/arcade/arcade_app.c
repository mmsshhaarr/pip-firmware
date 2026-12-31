/*
 * «Аркады»: оболочка сборника — меню-карусель, старт, пауза, конец игры.
 *
 * Меню: листай пальцем влево/вправо, коснись — играть. По ряду точек внизу
 * можно провести пальцем и сразу попасть на нужную игру. На первой странице
 * свайп вправо закрывает приложение. В игре кнопка BOOT — пауза.
 */
#include "esp_heap_caps.h"
#include "../games/game_util.h"
#include "arcade.h"

#define TICK_MS   16
#define N_PARTS   90
#define N_POPS    8
#define N_ALLOCS  48

typedef enum { ST_MENU, ST_READY, ST_PLAY, ST_PAUSE, ST_OVER } state_t;

typedef struct { float x, y, vx, vy, t, life, r; uint32_t c; } part_t;
typedef struct { float x, y, t; uint32_t c; char s[24]; } pop_t;

static const arc_game_t *const GAMES[] = {
    &arc_eggs, &arc_bridge, &arc_hamster, &arc_roll, &arc_beads, &arc_flask, &arc_slice, &arc_bun, &arc_warp, &arc_rocks,
    &arc_vortex, &arc_knives, &arc_stack,
    &arc_pinball, &arc_slimes, &arc_bricks, &arc_bubbles, &arc_bombs, &arc_moles,
};
#define N_GAMES ((int)(sizeof(GAMES) / sizeof(GAMES[0])))
#define DOTS_Y  410
#define DOT_GAP (N_GAMES > 11 ? 230.0f / (N_GAMES - 1) : 20.0f)

int ar_score;

static lv_timer_t *s_tick;
static state_t s_state;
static int s_sel, s_best[N_GAMES], s_n_alloc;
static bool s_record, s_open, s_down, s_moved, s_scrub;
static void *s_alloc[N_ALLOCS];
static part_t s_part[N_PARTS];
static pop_t s_pop[N_POPS];
static uint32_t s_last_ms, s_beep_until, s_title_c;
static float s_t, s_state_t, s_scroll, s_drag, s_down_x, s_down_y, s_title_t, s_shake;
static char s_title[32];

/* ---------- услуги для игр ---------- */

void *ar_alloc(size_t size)
{
    if (s_n_alloc >= N_ALLOCS) return NULL;
    void *p = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p) s_alloc[s_n_alloc++] = p;
    return p;
}

static void free_all(void)
{
    while (s_n_alloc > 0) free(s_alloc[--s_n_alloc]);
}

void ar_beep(int hz, int ms)
{
    uint32_t now = lv_tick_get();
    if ((int32_t)(s_beep_until - now) > 0) return;
    s_beep_until = now + ms;
    pip_sound_tone(hz, ms);
}

static void beep_first(int total_ms)
{
    uint32_t now = lv_tick_get();
    if ((int32_t)(s_beep_until - now) > 0) pip_sound_stop();
    s_beep_until = now + total_ms;
}

void ar_beep2(int hz1, int hz2, int ms)
{
    beep_first(ms * 2);
    pip_sound_tone(hz1, ms);
    pip_sound_tone(hz2, ms);
}

void ar_jingle(bool good)
{
    static const uint16_t up[] = { 659, 784, 988, 1319 }, down[] = { 587, 494, 392, 294 };
    beep_first(400);
    for (int i = 0; i < 4; i++) pip_sound_tone(good ? up[i] : down[i], i == 3 ? 160 : 80);
}

void ar_burst(float x, float y, int n, uint32_t color, float speed)
{
    for (int i = 0; i < N_PARTS && n > 0; i++) {
        part_t *p = &s_part[i];
        if (p->life > 0) continue;
        float a = ar_rnd(0, 2 * AR_PI), v = ar_rnd(0.3f, 1) * speed;
        *p = (part_t){ x, y, v * cosf(a), v * sinf(a), 0, ar_rnd(0.3f, 0.7f), ar_rnd(1.5f, 4), color };
        n--;
    }
}

void ar_pop(float x, float y, uint32_t color, const char *text)
{
    pop_t *o = &s_pop[0];
    for (int i = 0; i < N_POPS; i++) {
        if (s_pop[i].t <= 0) {
            o = &s_pop[i];
            break;
        }
        if (s_pop[i].t < o->t) o = &s_pop[i];
    }
    o->x = ar_clamp(x, 70, AR_W - 70);
    o->y = ar_clamp(y, 50, AR_W - 40);
    o->t = 0.8f;
    o->c = color;
    snprintf(o->s, sizeof(o->s), "%s", text);
}

void ar_title(const char *text, uint32_t color)
{
    snprintf(s_title, sizeof(s_title), "%s", text);
    s_title_c = color;
    s_title_t = 1.4f;
}

void ar_shake(float k) { s_shake = fmaxf(s_shake, k); }

void ar_hud(int y, int lives)
{
    char buf[40];
    snprintf(buf, sizeof(buf), "%d", ar_score);
    ar_text(AR_C, y, &pip_font_28, 0xFFFFFF, buf);
    if (lives < 0) return;
    float x = AR_C - (lives - 1) * 11;
    for (int i = 0; i < lives; i++) ar_text(x + i * 22, y + 26, &pip_font_20, 0xFF4D6A, PIP_SYMBOL_HEART);
}

/* ---------- состояния ---------- */

static void set_state(state_t st)
{
    s_state = st;
    s_state_t = 0;
}

static void to_menu(void)
{
    free_all();
    memset(s_part, 0, sizeof(s_part));
    memset(s_pop, 0, sizeof(s_pop));
    s_title_t = s_shake = 0;
    ar_clip_bottom(AR_W);
    ar_bg_radial(0x1A1C2C, 0x000000);
    s_scroll = s_sel;
    s_drag = 0;
    pip_store_set("arc_sel", s_sel);
    set_state(ST_MENU);
}

static void start_game(void)
{
    free_all();
    memset(s_part, 0, sizeof(s_part));
    memset(s_pop, 0, sizeof(s_pop));
    s_title_t = s_shake = 0;
    ar_score = 0;
    s_record = false;
    if (!GAMES[s_sel]->init()) {
        ar_bg_end();
        pip_toast("Не хватает памяти");
        to_menu();
        return;
    }
    set_state(ST_READY);
}

void ar_save(void)                       /* запомнить счёт, не заканчивая игру */
{
    if (ar_score <= (int)s_best[s_sel]) return;
    s_best[s_sel] = ar_score;
    pip_store_set(GAMES[s_sel]->key, ar_score);
}

void ar_over(void)
{
    if (s_state != ST_PLAY) return;
    s_record = ar_score > s_best[s_sel];
    if (s_record) {
        s_best[s_sel] = ar_score;
        pip_store_set(GAMES[s_sel]->key, ar_score);
    }
    ar_jingle(s_record);
    pip_pet_do(PIP_PET_GAME, NULL);
    set_state(ST_OVER);
}

/* ---------- рисование ---------- */

static void multiline(float x, float y, float dy, const lv_font_t *f, uint32_t c, const char *text)
{
    char buf[64];
    while (*text) {
        size_t n = strcspn(text, "\n");
        snprintf(buf, sizeof(buf), "%.*s", (int)n, text);
        ar_text(x, y, f, c, buf);
        y += dy;
        text += n;
        if (*text) text++;
    }
}

static void draw_menu(void)
{
    /* страницы едут за пальцем и сами доезжают до места */
    int near = (int)lroundf(s_scroll);
    for (int i = near - 1; i <= near + 1; i++) {
        if (i < 0 || i >= N_GAMES) continue;
        float off = (i - s_scroll) * AR_W;
        if (fabsf(off) > AR_W - 20) continue;
        const arc_game_t *g = GAMES[i];
        float y = 192;
        ar_offset(off, 0);
        if (g->cover) {
            /* картинка чуть плывёт и отстаёт от пальца — кажется объёмной */
            ar_cover(g->cover, AR_C, y, 117, 4 * sinf(s_t * 0.7f) - ar_clamp(off * 0.03f, -4, 4), 3 * sinf(s_t * 0.9f));
            ar_ring(AR_C, y, 118, 4, g->color);
        } else {
            ar_disc(AR_C, y, 116, ar_mix(g->color, 0x000000, 0.78f));
            ar_ring(AR_C, y, 118, 4, g->color);
            ar_offset(0, 0);
            g->art(AR_C + off, y, s_t);
        }
        ar_offset(off, 0);
        ar_alpha(1);
        ar_clip_bottom(AR_W);
        ar_text(AR_C, 338, &pip_font_28, 0xFFFFFF, g->name);
        char buf[32];
        if (s_best[i] > 0) snprintf(buf, sizeof(buf), "Рекорд %d", s_best[i]);
        else snprintf(buf, sizeof(buf), "Коснись — играть");
        ar_text(AR_C, 370, &pip_font_20, 0xFFD60A, buf);
        ar_offset(0, 0);
    }
    for (int i = 0; i < N_GAMES; i++) {
        bool on = i == near;
        ar_disc(AR_C + (i - (N_GAMES - 1) / 2.0f) * DOT_GAP, DOTS_Y, on ? (s_scrub ? 8 : 5.5f) : 3.2f, on ? 0xFFFFFF : 0x5A5A66);
    }
    ar_text(AR_C, 34, &pip_font_20, 0x9A9AA0, "Аркады");
}

static void panel(float h, uint32_t color)
{
    ar_alpha(0.85f);
    ar_rect(AR_C, AR_C, 360, h, 34, 0x0C0D14);
    ar_alpha(1);
    ar_rect(AR_C, AR_C - h / 2 + 3, 110, 5, 2, color);
}

static void draw_overlay(void)
{
    const arc_game_t *g = GAMES[s_sel];
    bool blink = fmodf(s_t, 1.0f) < 0.65f;
    char buf[48];
    if (s_state == ST_READY) {
        panel(226, g->color);
        ar_text(AR_C, AR_C - 78, &pip_font_28, g->color, g->name);
        multiline(AR_C, AR_C - 38, 27, &pip_font_20, 0xE6E6EE, g->how);
        ar_text(AR_C, AR_C + 50, &pip_font_20, 0x8A8A98, "Кнопка BOOT — пауза");
        if (blink) ar_text(AR_C, AR_C + 84, &pip_font_28, 0xFFFFFF, "Коснись — старт");
    } else if (s_state == ST_PAUSE) {
        panel(190, g->color);
        ar_text(AR_C, AR_C - 54, &pip_font_28, 0xFFFFFF, "Пауза");
        ar_text(AR_C, AR_C - 6, &pip_font_20, 0xE6E6EE, "Коснись — играть дальше");
        ar_text(AR_C, AR_C + 26, &pip_font_20, 0xE6E6EE, "Свайп вправо — в меню");
    } else if (s_state == ST_OVER) {
        panel(230, g->color);
        ar_text(AR_C, AR_C - 78, &pip_font_28, s_record ? 0xFFD60A : 0xFFFFFF,
                s_record ? "Новый рекорд!" : "Игра окончена");
        /* счёт набегает */
        snprintf(buf, sizeof(buf), "%d", (int)(ar_score * ar_clamp(s_state_t / 0.6f, 0, 1)));
        ar_text(AR_C, AR_C - 24, &pip_font_44, g->color, buf);
        if (!s_record) {
            snprintf(buf, sizeof(buf), "Рекорд %d", s_best[s_sel]);
            ar_text(AR_C, AR_C + 20, &pip_font_20, 0xFFD60A, buf);
        }
        if (s_state_t > 0.8f) {
            if (blink) ar_text(AR_C, AR_C + 54, &pip_font_20, 0xFFFFFF, "Коснись — ещё раз");
            ar_text(AR_C, AR_C + 84, &pip_font_20, 0x8A8A98, "Свайп вправо — в меню");
        }
    }
}

static void effects(float dt)
{
    for (int i = 0; i < N_PARTS; i++) {
        part_t *p = &s_part[i];
        if (p->life <= 0) continue;
        p->t += dt;
        if (p->t >= p->life) {
            p->life = 0;
            continue;
        }
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->vx *= 1 - 2.5f * dt;
        p->vy = p->vy * (1 - 2.5f * dt) + 160 * dt;
        ar_disc(p->x, p->y, p->r * (1 - 0.7f * p->t / p->life), p->c);
    }
    for (int i = 0; i < N_POPS; i++) {
        pop_t *o = &s_pop[i];
        if (o->t <= 0) continue;
        o->t -= dt;
        o->y -= 46 * dt;
        ar_alpha(o->t * 3);
        ar_text(o->x + 1, o->y + 2, &pip_font_20, 0x000000, o->s);
        ar_text(o->x, o->y, &pip_font_20, o->c, o->s);
        ar_alpha(1);
    }
    if (s_title_t > 0) {
        s_title_t -= dt;
        float in = ar_clamp((1.4f - s_title_t) * 6, 0, 1);
        ar_alpha(fminf(in, s_title_t * 4));
        ar_text(AR_C + 2, AR_C - 40 * in + 2, &pip_font_28, 0x000000, s_title);
        ar_text(AR_C, AR_C - 40 * in, &pip_font_28, s_title_c, s_title);
        ar_alpha(1);
    }
}

static void tick(lv_timer_t *t)
{
    uint32_t now = lv_tick_get();
    float dt = ar_clamp((now - s_last_ms) / 1000.0f, 0.001f, 0.04f);
    s_last_ms = now;
    if (!pip_screen_is_on()) {           /* экран погасили — игра ждёт */
        if (s_state == ST_PLAY) set_state(ST_PAUSE);
        return;
    }
    s_t += dt;
    s_state_t += dt;
    if (s_state == ST_PLAY) GAMES[s_sel]->step(dt);

    ar_frame_begin();
    if (s_state == ST_MENU) {
        float want = s_down && !s_scrub ? ar_clamp(s_sel - s_drag / AR_W, -0.15f, N_GAMES - 0.85f) : s_sel;
        s_scroll += (want - s_scroll) * fminf(1, dt * (s_down && !s_scrub ? 30 : 13));
        if (fabsf(want - s_scroll) < 0.002f) s_scroll = want;
        draw_menu();
    } else {
        if (s_shake > 0.3f) {
            ar_offset(ar_rnd(-s_shake, s_shake), ar_rnd(-s_shake, s_shake));
            s_shake *= 1 - fminf(1, dt * 9);
        }
        GAMES[s_sel]->draw();
        ar_alpha(1);
        ar_clip_bottom(AR_W);
        effects(s_state == ST_PLAY || s_state == ST_OVER ? dt : 0);
        ar_offset(0, 0);
        draw_overlay();
    }
    ar_frame_end();
}

/* ---------- касания ---------- */

static void tap(float x)
{
    switch (s_state) {
    case ST_MENU:
        if (x < 90 && s_sel > 0) s_sel--;
        else if (x > AR_W - 90 && s_sel < N_GAMES - 1) s_sel++;
        else {
            ar_beep2(660, 990, 40);
            start_game();
            return;
        }
        ar_beep(900, 20);
        break;
    case ST_READY:
    case ST_PAUSE:
        if (s_state_t > 0.2f) set_state(ST_PLAY);
        break;
    case ST_OVER:
        if (s_state_t > 0.8f) start_game();
        break;
    default:
        break;
    }
}

/* Палец на ряду точек: сразу к игре под ним */
static void scrub(float x)
{
    int i = (int)lroundf((x - AR_C) / DOT_GAP + (N_GAMES - 1) / 2.0f);
    i = i < 0 ? 0 : i >= N_GAMES ? N_GAMES - 1 : i;
    if (i == s_sel) return;
    s_sel = i;
    ar_beep(900, 12);
}

static void touch_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    float x = 0, y = 0;
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED &&
        code != LV_EVENT_PRESS_LOST) return;
    if (!s_open) return;
    bool pt = gu_touch_point(&x, &y);
    x += AR_C;
    y += AR_C;
    if (code == LV_EVENT_PRESSED) {
        s_down = true;
        s_moved = false;
        s_down_x = x;
        s_down_y = y;
        s_drag = 0;
        s_scrub = s_state == ST_MENU && pt && y > DOTS_Y - 22;
        if (s_scrub) scrub(x);
        if (s_state == ST_PLAY && pt) GAMES[s_sel]->touch(AR_DOWN, x, y);
        return;
    }
    if (!s_down) return;
    if (s_scrub) {
        if (code == LV_EVENT_PRESSING) {
            if (pt) scrub(x);
        } else {
            s_down = s_scrub = false;
        }
        return;
    }
    if (code == LV_EVENT_PRESSING) {
        s_drag = x - s_down_x;
        if (fabsf(s_drag) > 16 || fabsf(y - s_down_y) > 16) s_moved = true;
        if (s_state == ST_PLAY && pt) GAMES[s_sel]->touch(AR_MOVE, x, y);
        return;
    }
    /* палец убрали */
    s_down = false;
    if (s_state == ST_PLAY) {
        GAMES[s_sel]->touch(AR_UP, x, y);
        return;
    }
    if (!s_moved) {
        if (code == LV_EVENT_RELEASED) tap(x);
        return;
    }
    if (s_state == ST_MENU) {
        if (s_drag < -45 && s_sel < N_GAMES - 1) s_sel++;
        else if (s_drag > 45) {
            if (s_sel == 0) {
                pip_app_close();
                return;
            }
            s_sel--;
        }
    } else if (s_drag > 60 && fabsf(y - s_down_y) < s_drag && (s_state != ST_OVER || s_state_t > 0.5f)) {
        to_menu();
    }
}

/* Кнопка BOOT: в игре — пауза, дальше — в меню, из меню — выход */
static bool app_back(void)
{
    if (!s_open || s_state == ST_MENU) return false;
    if (s_state == ST_PLAY) {
        GAMES[s_sel]->touch(AR_UP, AR_C, AR_C);
        set_state(ST_PAUSE);
    } else {
        to_menu();
    }
    return true;
}

/* ---------- приложение ---------- */

static void app_create(lv_obj_t *scr)
{
    pip_keep_awake(true);
    s_open = ar_gfx_open(scr);
    if (!s_open) {
        lv_obj_center(pip_label(scr, &pip_font_28, 0xFFFFFF, "Не хватает памяти"));
        return;
    }
    s_down = s_scrub = false;
    s_beep_until = lv_tick_get();
    for (int i = 0; i < N_GAMES; i++) s_best[i] = (int)pip_store_get(GAMES[i]->key, 0);
    s_sel = (int)pip_store_get("arc_sel", 0);
    if (s_sel < 0 || s_sel >= N_GAMES) s_sel = 0;
    to_menu();
    gu_touch_layer(scr, touch_cb);
    s_last_ms = lv_tick_get();
    s_tick = lv_timer_create(tick, TICK_MS, NULL);
    tick(s_tick);
}

static void app_destroy(void)
{
    if (s_tick) lv_timer_delete(s_tick);
    s_tick = NULL;
    s_open = false;
    free_all();
    pip_keep_awake(false);
}

extern const lv_image_dsc_t icon_arcade;

const pip_app_t arcade_app = {
    .name = "Аркады",
    .icon = PIP_SYMBOL_GAMEPAD,
    .color = 0xBF3DF2,
    .image = &icon_arcade,
    .create = app_create,
    .destroy = app_destroy,
    .on_back = app_back,
};
