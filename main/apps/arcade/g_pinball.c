/*
 * «Пинбол» на круглом столе. Касание слева/справа — левый/правый флиппер,
 * посередине — оба. Наклон часов слегка подталкивает шарик.
 *  - три бампера; две боковые «рогатки»;
 *  - шесть мишеней на стенках: сбей все — ещё два шарика;
 *  - три лампы наверху: зажги все — множитель очков растёт (до ×5);
 *  - за боковыми стенками — желоба: первый раз шарик оттуда выбьет обратно
 *    (горит зелёная стрелка), второй раз — потеря;
 *  - иногда появляется звезда — поймай её шариком.
 */
#include "arcade.h"

#define TABLE_R   225.0f
#define BALL_R    9.0f
#define N_BALLS   3
#define GRAV      560.0f
#define V_MAX     980.0f
#define FL_LEN    62.0f
#define FL_W      7.0f               /* полутолщина флиппера */
#define FL_REST   0.44f
#define FL_UP     (-0.52f)
#define PIV_X     79.0f              /* ось флиппера от середины */
#define PIV_Y     386.0f
#define N_TARGETS 6
#define N_WALLS   5

typedef struct { float x, y, vx, vy, still; bool on; } ball_t;
typedef struct { float x, y, r, hit; uint32_t c; } bumper_t;
typedef struct { float x0, y0, x1, y1, hit; bool sling; } wall_t;

static bumper_t s_bump[3];
static wall_t s_wall[N_WALLS];
static ball_t s_ball[N_BALLS];
static ar_sprite_t s_spr;
static const float TARGET_A[N_TARGETS] = { 2.88f, 3.14159f, 3.40f, 0.26f, 0.0f, -0.26f };
static const float LAMP_X[3] = { 183, 233, 283 }, LAMP_Y[3] = { 66, 54, 66 };
static bool s_target[N_TARGETS], s_lamp[3];
static float s_target_hit[N_TARGETS];
static float s_fl[2], s_flw[2];      /* угол и угловая скорость флипперов */
static bool s_press[2], s_wait, s_first;
static bool s_kick[2];               /* выбиватель в желобе ещё заряжен */
static float s_save_t, s_star_t, s_star_x, s_star_y, s_gx, s_tilt0, s_tilt_t, s_time;
static int s_lives, s_mult, s_next_life;
static bool s_star, s_dirty;

static void add(int pts, float x, float y, bool show)
{
    pts *= s_mult;
    ar_score += pts;
    if (show) {
        char b[32];
        snprintf(b, sizeof(b), "+%d", pts);
        ar_pop(x, y, 0xFFE08A, b);
    }
    if (ar_score >= s_next_life) {
        s_next_life *= 3;
        if (s_lives < 5) {
            s_lives++;
            ar_title("Ещё шарик!", 0xFF4D6A);
        }
    }
}

static void place_ball(void)
{
    s_ball[0] = (ball_t){ .x = AR_C + 214, .y = AR_C + 26, .on = true };
    s_wait = true;
    s_save_t = 0;
    s_kick[0] = s_kick[1] = s_dirty = true;
}

static void launch(void)
{
    s_ball[0].vx = 0;
    s_ball[0].vy = -ar_rnd(680, 860);
    s_wait = false;
    s_save_t = 9;
    ar_beep2(300, 700, 50);
}

/* Бамперы и рогатки: в покое — часть фона, в кадре рисуются только при ударе */
static void draw_bumpers(bool all)
{
    for (int i = 0; i < 3; i++) {
        bumper_t *q = &s_bump[i];
        if (!all && q->hit <= 0) continue;
        float k = q->hit > 0 ? q->hit / 0.18f : 0, r = q->r + 3 * k;
        ar_disc(q->x + 2, q->y + 4, r, 0x0A0520);
        ar_disc(q->x, q->y, r, ar_mix(q->c, 0xFFFFFF, k));
        ar_disc(q->x, q->y, r - 6, 0xF4F0FF);
        ar_disc(q->x, q->y, r - 10, ar_mix(q->c, 0xFFFFFF, k * 0.6f));
        ar_star(q->x, q->y, r - 13, 0, 0xFFFFFF);
    }
    for (int i = 0; i < N_WALLS; i++) {
        wall_t *w = &s_wall[i];
        if (!w->sling || (!all && w->hit <= 0)) continue;
        ar_line(w->x0, w->y0, w->x1, w->y1, 11, w->hit > 0 ? 0xFFFFFF : 0x30D158);
        ar_line(w->x0, w->y0, w->x1, w->y1, 4, w->hit > 0 ? 0xFFFFFF : 0xB8FFCB);
    }
}

/* Лампы, мишени и стрелки меняются редко — перекрашиваем их прямо в фоне */
static void draw_lights(void)
{
    ar_bg_begin();
    for (int i = 0; i < 3; i++) {
        ar_disc(LAMP_X[i], LAMP_Y[i], 10, s_lamp[i] ? 0xFFF3A0 : 0x3A2470);
        ar_disc(LAMP_X[i], LAMP_Y[i], 6.5f, s_lamp[i] ? 0xFFD60A : 0x5A3CA0);
    }
    for (int i = 0; i < N_TARGETS; i++) {
        uint32_t c = s_target_hit[i] > 0 ? 0xFFFFFF : s_target[i] ? 0x30D158 : 0xFF5A3C;
        ar_arc(AR_C, AR_C, 224, 9, TARGET_A[i] - 0.09f, TARGET_A[i] + 0.09f, c);
    }
    for (int i = 0; i < 2; i++) {
        float x = AR_C + (i ? 180 : -180), y = 352;
        uint32_t c = s_kick[i] ? 0x30D158 : 0x3A2470;
        ar_line(x, y - 8, x - 7, y + 1, 4, c);
        ar_line(x, y - 8, x + 7, y + 1, 4, c);
    }
    ar_bg_end();
    s_dirty = false;
}

static void draw_table(void)
{
    ar_bg_begin();
    ar_bg_radial(0x23104A, 0x0A0620);
    /* узор стола: лучи и звёздочки */
    for (int i = 0; i < 12; i++) {
        float a = i * AR_PI / 6 + 0.26f;
        ar_alpha(0.12f);
        ar_line(AR_C + 60 * cosf(a), 250 + 60 * sinf(a), AR_C + 200 * cosf(a), 250 + 200 * sinf(a), 10, 0x8C5CFF);
    }
    ar_alpha(0.35f);
    ar_ring(AR_C, 250, 52, 3, 0x8C5CFF);
    ar_alpha(1);
    for (int i = 0; i < 24; i++) {
        float a = ar_rnd(0, 6.28f), r = ar_rnd(70, 205);
        ar_disc(AR_C + r * cosf(a), AR_C + r * sinf(a), ar_rnd(0.7f, 1.6f), 0x9C86E8);
    }
    ar_ring(AR_C, AR_C, 230, 7, 0x6B46D9);
    ar_ring(AR_C, AR_C, 227, 2, 0xC9B4FF);
    /* пол по бокам от флипперов */
    for (int i = 0; i < N_WALLS; i++) {
        const wall_t *w = &s_wall[i];
        if (w->sling) continue;
        ar_line(w->x0, w->y0, w->x1, w->y1, 10, 0x6B46D9);
        ar_line(w->x0, w->y0 - 2, w->x1, w->y1 - 2, 3, 0xC9B4FF);
    }
    draw_bumpers(true);
    ar_bg_end();
    draw_lights();
}

static bool init(void)
{
    if (!ar_ball_make(&s_spr, BALL_R, 0xC8D4E8)) return false;
    s_bump[0] = (bumper_t){ 233, 132, 27, 0, 0xFF4D8D };
    s_bump[1] = (bumper_t){ 166, 194, 24, 0, 0x40C8FF };
    s_bump[2] = (bumper_t){ 300, 194, 24, 0, 0xFFB020 };
    s_wall[0] = (wall_t){ 60, 334, AR_C - PIV_X, PIV_Y, 0, false };
    s_wall[1] = (wall_t){ 406, 334, AR_C + PIV_X, PIV_Y, 0, false };
    s_wall[2] = (wall_t){ 86, 268, 118, 322, 0, true };
    s_wall[3] = (wall_t){ 380, 268, 348, 322, 0, true };
    s_wall[4] = (wall_t){ 134, 28, 151, 62, 0, false };   /* стопор: запущенный шарик падает к бамперам */
    memset(s_ball, 0, sizeof(s_ball));
    memset(s_target, 0, sizeof(s_target));
    memset(s_target_hit, 0, sizeof(s_target_hit));
    memset(s_lamp, 0, sizeof(s_lamp));
    s_fl[0] = s_fl[1] = FL_REST;
    s_flw[0] = s_flw[1] = 0;
    s_press[0] = s_press[1] = false;
    s_lives = 3;
    s_mult = 1;
    s_next_life = 25000;
    s_star = false;
    s_star_t = 12;
    s_gx = s_tilt_t = s_time = 0;
    s_tilt0 = 1000;                      /* «ноль» наклона снимем на первом шаге */
    for (int i = 0; i < 3; i++) s_bump[i].hit = 0;
    place_ball();
    draw_table();
    s_first = true;
    return true;
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (ev == AR_UP) {
        s_press[0] = s_press[1] = false;
        return;
    }
    if (ev == AR_DOWN && s_wait) {
        launch();
        return;
    }
    if (s_wait) return;
    bool l = x < AR_C + 45, r = x > AR_C - 45;
    if ((l && !s_press[0]) || (r && !s_press[1])) ar_beep(180, 15);
    s_press[0] = l;
    s_press[1] = r;
}

static void tilt(float dt)
{
    s_tilt_t -= dt;
    if (s_tilt_t > 0) return;
    s_tilt_t = 0.05f;
    float a[3], w[3];
    if (!pip_imu_read(a, w)) {
        s_gx = 0;
        return;
    }
    if (s_tilt0 > 100) s_tilt0 = a[1];
    s_gx = ar_clamp((a[1] - s_tilt0) * 420, -170, 170);
}

static void multiball(void)
{
    int src = 0;
    for (int i = 0; i < N_BALLS; i++) if (s_ball[i].on) src = i;
    float x = s_ball[src].x, y = s_ball[src].y;
    for (int i = 0; i < N_BALLS; i++)
        if (!s_ball[i].on) s_ball[i] = (ball_t){ x, y, ar_rnd(-300, 300), ar_rnd(-420, -200), 0, true };
    s_save_t = 3;
    ar_title("Мультибол!", 0x40C8FF);
    ar_jingle(true);
    add(500, x, y, true);
}

/* Отбить шарик от поверхности с нормалью (nx, ny), движущейся со скоростью (sx, sy) */
static float bounce(ball_t *b, float nx, float ny, float sx, float sy, float e)
{
    float vn = (b->vx - sx) * nx + (b->vy - sy) * ny;
    if (vn >= 0) return 0;
    b->vx -= (1 + e) * vn * nx;
    b->vy -= (1 + e) * vn * ny;
    return -vn;
}

static void hit_segment(ball_t *b, float x0, float y0, float x1, float y1, float h, float *t, float *d,
                        float *nx, float *ny)
{
    float dx = x1 - x0, dy = y1 - y0;
    *t = ar_clamp(((b->x - x0) * dx + (b->y - y0) * dy) / (dx * dx + dy * dy), 0, 1);
    float ex = b->x - x0 - *t * dx, ey = b->y - y0 - *t * dy, l = sqrtf(ex * ex + ey * ey) + 0.0001f;
    *nx = ex / l;
    *ny = ey / l;
    *d = l - h - BALL_R;
}

static void collide(ball_t *b)
{
    float t, d, nx, ny;
    /* обод стола */
    float dx = b->x - AR_C, dy = b->y - AR_C, r = sqrtf(dx * dx + dy * dy);
    if (r > TABLE_R - BALL_R && b->y < PIV_Y + 6) {
        nx = -dx / r;
        ny = -dy / r;
        b->x = AR_C - nx * (TABLE_R - BALL_R);
        b->y = AR_C - ny * (TABLE_R - BALL_R);
        bounce(b, nx, ny, 0, 0, 0.35f);
        float a = atan2f(dy, dx);
        for (int i = 0; i < N_TARGETS; i++) {
            if (s_wait || s_target[i] || fabsf(ar_wrap(a - TARGET_A[i])) > 0.12f) continue;
            /* скользящий вдоль стенки шарик мишень не сбивает только при пуске */
            if (s_save_t > 8.5f) continue;
            s_target[i] = true;
            s_target_hit[i] = 0.3f;
            s_dirty = true;
            add(100, b->x, b->y - 14, true);
            ar_beep2(1000, 1300, 30);
            bool all = true;
            for (int k = 0; k < N_TARGETS; k++) all &= s_target[k];
            if (all) {
                memset(s_target, 0, sizeof(s_target));
                multiball();
            }
        }
    }
    for (int i = 0; i < 3; i++) {
        bumper_t *q = &s_bump[i];
        dx = b->x - q->x;
        dy = b->y - q->y;
        r = sqrtf(dx * dx + dy * dy) + 0.0001f;
        if (r > q->r + BALL_R) continue;
        nx = dx / r;
        ny = dy / r;
        b->x = q->x + nx * (q->r + BALL_R);
        b->y = q->y + ny * (q->r + BALL_R);
        bounce(b, nx, ny, 0, 0, 0.6f);
        float vn = b->vx * nx + b->vy * ny;
        if (vn < 430) {
            b->vx += (430 - vn) * nx;
            b->vy += (430 - vn) * ny;
        }
        q->hit = 0.18f;
        add(25, b->x, b->y, false);
        ar_burst(b->x - nx * BALL_R, b->y - ny * BALL_R, 5, q->c, 150);
        ar_shake(1.5f);
        ar_beep(600 + i * 130, 25);
    }
    for (int i = 0; i < N_WALLS; i++) {
        wall_t *w = &s_wall[i];
        hit_segment(b, w->x0, w->y0, w->x1, w->y1, 5, &t, &d, &nx, &ny);
        if (d > 0) continue;
        b->x -= nx * d;
        b->y -= ny * d;
        float v = bounce(b, nx, ny, 0, 0, w->sling ? 0.4f : 0.25f);
        if (w->sling && v > 60 && w->hit <= 0) {
            b->vx += nx * 330;
            b->vy += ny * 330 - 60;
            w->hit = 0.18f;
            add(10, b->x, b->y, false);
            ar_beep(480, 25);
        }
    }
    for (int i = 0; i < 2; i++) {
        float side = i ? -1 : 1, px = AR_C - side * PIV_X, a = s_fl[i];
        float cx = side * cosf(a), cy = sinf(a);
        hit_segment(b, px, PIV_Y, px + cx * FL_LEN, PIV_Y + cy * FL_LEN, FL_W, &t, &d, &nx, &ny);
        if (d > 0) continue;
        b->x -= nx * d;
        b->y -= ny * d;
        /* скорость точки флиппера: d/dt (side·cos a, sin a)·l */
        float l = t * FL_LEN, w = s_flw[i];
        bounce(b, nx, ny, -side * sinf(a) * w * l, cosf(a) * w * l, w != 0 ? 0.35f : 0.2f);
    }
}

static void sub(float h)
{
    for (int i = 0; i < 2; i++) {
        float want = s_press[i] ? FL_UP : FL_REST, w = s_press[i] ? -17.0f : 11.0f;
        s_flw[i] = 0;
        if ((w < 0 && s_fl[i] > want) || (w > 0 && s_fl[i] < want)) {
            s_fl[i] += w * h;
            s_flw[i] = w;
            if ((w < 0 && s_fl[i] < want) || (w > 0 && s_fl[i] > want)) s_fl[i] = want;
        }
    }
    for (int i = 0; i < N_BALLS; i++) {
        ball_t *b = &s_ball[i];
        if (!b->on || (s_wait && i == 0)) continue;
        b->vy += GRAV * h;
        b->vx += s_gx * h;
        float v = sqrtf(b->vx * b->vx + b->vy * b->vy);
        if (v > V_MAX) {
            b->vx *= V_MAX / v;
            b->vy *= V_MAX / v;
        }
        b->x += b->vx * h;
        b->y += b->vy * h;
        collide(b);
    }
}

static void balls_collide(void)
{
    for (int i = 0; i < N_BALLS; i++)
        for (int k = i + 1; k < N_BALLS; k++) {
            ball_t *a = &s_ball[i], *b = &s_ball[k];
            if (!a->on || !b->on || s_wait) continue;
            float dx = b->x - a->x, dy = b->y - a->y, d = sqrtf(dx * dx + dy * dy);
            if (d >= 2 * BALL_R || d < 0.01f) continue;
            float nx = dx / d, ny = dy / d, p = (2 * BALL_R - d) / 2;
            a->x -= nx * p;
            a->y -= ny * p;
            b->x += nx * p;
            b->y += ny * p;
            float v = (b->vx - a->vx) * nx + (b->vy - a->vy) * ny;
            if (v < 0) {
                a->vx += v * nx;
                a->vy += v * ny;
                b->vx -= v * nx;
                b->vy -= v * ny;
            }
        }
}

static void play(float dt)
{
    s_time += dt;
    if (s_first) {                       /* первый шарик вылетает сразу после «старт» */
        s_first = false;
        launch();
    }
    tilt(dt);
    if (s_save_t > 0 && !s_wait) s_save_t -= dt;
    for (int i = 0; i < 3; i++) if (s_bump[i].hit > 0) s_bump[i].hit -= dt;
    for (int i = 0; i < N_WALLS; i++) if (s_wall[i].hit > 0) s_wall[i].hit -= dt;
    for (int i = 0; i < N_TARGETS; i++) if (s_target_hit[i] > 0 && (s_target_hit[i] -= dt) <= 0) s_dirty = true;

    int n = (int)(dt / 0.0032f) + 1;
    for (int k = 0; k < n; k++) sub(dt / n);
    balls_collide();

    int alive = 0;
    for (int i = 0; i < N_BALLS; i++) {
        ball_t *b = &s_ball[i];
        if (!b->on) continue;
        if (b->y > AR_W + 12) {
            if (s_save_t > 0) {          /* защита: шарик возвращается сам */
                *b = (ball_t){ AR_C + 214, AR_C + 26, 0, -ar_rnd(680, 860), 0, true };
                ar_title("Спасён!", 0x30D158);
                ar_beep2(700, 1000, 50);
            } else {
                b->on = false;
                continue;
            }
        }
        alive++;
        if (s_wait) continue;
        for (int k = 0; k < 3; k++) {
            float dx = b->x - LAMP_X[k], dy = b->y - LAMP_Y[k];
            bool in = dx * dx + dy * dy < 18 * 18;
            if (in && !s_lamp[k]) {
                s_lamp[k] = s_dirty = true;
                add(50, b->x, b->y + 20, true);
                ar_beep(1200, 30);
                if (s_lamp[0] && s_lamp[1] && s_lamp[2]) {
                    memset(s_lamp, 0, sizeof(s_lamp));
                    if (s_mult < 5) s_mult++;
                    char t[32];
                    snprintf(t, sizeof(t), "Очки x%d", s_mult);
                    ar_title(t, 0xFFD60A);
                    ar_jingle(true);
                }
            }
        }
        if (s_star && (b->x - s_star_x) * (b->x - s_star_x) + (b->y - s_star_y) * (b->y - s_star_y) < 26 * 26) {
            s_star = false;
            s_star_t = ar_rnd(10, 18);
            add(400, s_star_x, s_star_y, true);
            ar_burst(s_star_x, s_star_y, 16, 0xFFD60A, 260);
            ar_beep2(1300, 1700, 60);
        }
        int side = b->x > AR_C;
        if (b->y > 346 && fabsf(b->x - AR_C) > 160 && s_kick[side]) {
            s_kick[side] = false;
            s_dirty = true;
            b->x = AR_C + (side ? 190 : -190);
            b->y = 318;
            b->vx = 0;
            b->vy = -ar_rnd(560, 760);
            ar_burst(b->x, b->y + 10, 14, 0x30D158, 240);
            ar_beep2(400, 900, 45);
            add(50, b->x, b->y, true);
        }
        /* шарик где-то замер (не на поднятом флиппере) — подтолкнуть */
        bool slow = b->vx * b->vx + b->vy * b->vy < 14 * 14;
        b->still = slow && !s_press[0] && !s_press[1] ? b->still + dt : 0;
        if (b->still > 1.2f) {
            b->vx = ar_rnd(-160, 160);
            b->vy = -220;
            b->still = 0;
        }
    }
    s_star_t -= dt;
    if (s_star_t <= 0) {
        s_star = !s_star;
        s_star_t = s_star ? 9 : ar_rnd(9, 15);
        s_star_x = ar_rnd(180, 286);
        s_star_y = ar_rnd(236, 296);
    }
    if (!alive) {
        s_lives--;
        s_mult = 1;
        memset(s_lamp, 0, sizeof(s_lamp));
        ar_shake(8);
        if (s_lives <= 0) {
            ar_over();
            return;
        }
        ar_beep2(330, 200, 100);
        s_press[0] = s_press[1] = false;
        place_ball();
    }
}

static void step(float dt)
{
    play(dt);
    if (s_dirty) draw_lights();
}

static void draw(void)
{
    char buf[24];
    ar_alpha(0.8f);
    snprintf(buf, sizeof(buf), "%d", ar_score);
    ar_text(AR_C, 246, &pip_font_28, 0xFFFFFF, buf);
    if (s_mult > 1) {
        snprintf(buf, sizeof(buf), "x%d", s_mult);
        ar_text(AR_C, 274, &pip_font_20, 0xFFD60A, buf);
    }
    ar_alpha(1);
    for (int i = 0; i < s_lives; i++) ar_disc(AR_C + (i - (s_lives - 1) / 2.0f) * 16, 448, 4.5f, 0xC8D4E8);

    draw_bumpers(false);
    if (s_star) {
        float k = s_star_t < 2.5f && fmodf(s_star_t, 0.3f) < 0.15f ? 0.6f : 1;
        ar_star(s_star_x, s_star_y, (17 + 2 * sinf(s_time * 6)) * k, s_time * 1.5f, 0xFFD60A);
    }
    for (int i = 0; i < 2; i++) {
        float side = i ? -1 : 1, px = AR_C - side * PIV_X;
        float ex = px + side * cosf(s_fl[i]) * FL_LEN, ey = PIV_Y + sinf(s_fl[i]) * FL_LEN;
        ar_line(px, PIV_Y, ex, ey, FL_W * 2, 0xFF4D8D);
        ar_line(px, PIV_Y - 2, ex, ey - 2, 5, 0xFFC2DA);
        ar_disc(px, PIV_Y, 5, 0xFFFFFF);
    }
    if (s_save_t > 0 && !s_wait) ar_line(AR_C - 14 * s_save_t / 9, 430, AR_C + 14 * s_save_t / 9, 430, 4, 0x30D158);
    for (int i = 0; i < N_BALLS; i++)
        if (s_ball[i].on && s_ball[i].y < AR_W + 10) ar_blit(&s_spr, s_ball[i].x, s_ball[i].y);
    if (s_wait && fmodf(s_time, 0.9f) < 0.6f) ar_text(AR_C, 318, &pip_font_20, 0xFFFFFF, "Коснись — пуск");
}

static void art(float x, float y, float t)
{
    ar_disc(x - 38, y - 38, 24, 0x40C8FF);
    ar_disc(x - 38, y - 38, 15, 0xF4F0FF);
    ar_disc(x + 38, y - 38, 24, 0xFFB020);
    ar_disc(x + 38, y - 38, 15, 0xF4F0FF);
    ar_disc(x, y + 6, 20, 0xFF4D8D);
    ar_disc(x, y + 6, 12, 0xF4F0FF);
    float p = fmodf(t, 1.2f) / 1.2f, up = p < 0.12f ? -0.5f : 0.4f;
    ar_line(x - 62, y + 56, x - 62 + 46 * cosf(up), y + 56 + 46 * sinf(up), 13, 0xFF4D8D);
    ar_line(x + 62, y + 56, x + 62 - 46 * cosf(0.4f), y + 56 + 46 * sinf(0.4f), 13, 0xFF4D8D);
    float by = y + 48 - 118 * 4 * p * (1 - p);
    ar_disc(x - 28 - 34 * sinf(p * AR_PI), by, 9, 0xC8D4E8);
    ar_disc(x - 31 - 34 * sinf(p * AR_PI), by - 3, 3, 0xFFFFFF);
}

extern const ar_cover_t cover_pinball;

const arc_game_t arc_pinball = {
    .name = "Пинбол",
    .how = "Касание слева и справа —\nфлипперы, посередине — оба.\nНаклон подталкивает шарик",
    .key = "arc_pinball", .color = 0xFF4D8D,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_pinball,
};
