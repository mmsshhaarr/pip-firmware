/*
 * «Зомби-мост»: сестра или брат ведёт отряд по мосту, навстречу по двум полосам
 * идут зомби, щиты с бойцами, оружие, бочки и ловушки. Отряд стреляет сам,
 * палец двигает его влево и вправо: за какой полосой стоишь, ту и обстреливаешь.
 * Число на синем щите от попаданий растёт, красный лучше объехать. В конце
 * каждого уровня — босс: замахнулся — уходи на другую полосу.
 *
 * Чтобы часы успевали: небо, вода и асфальт лежат в фоне и не перерисовываются,
 * фигуры — готовые картинки (tools/icons/sprites.py), которые только
 * масштабируются по дальности; число зомби и пуль ограничено, а если кадры всё
 * же идут медленно, отключаются тени и часть мелочей.
 */
#include "arcade.h"
#include "../../icons/spr_bridge.h"

#define HY      92.0f                /* горизонт */
#define PY      356.0f               /* где на экране стоит отряд */
#define DEPTH   620.0f               /* на такой дальности всё вдвое меньше */
#define HW      172.0f               /* половина ширины моста */
#define LANE    86.0f                /* середина полосы */
#define MAX_X   112.0f
#define FAR_Z   2100.0f
#define WALL_Z  210.0f               /* ближе этого разделителя нет */
#define N_ENT   60
#define N_SHOT  30
#define N_BOOM  5
#define MAX_Z   40                   /* зомби одновременно */
#define SHOWN   11                   /* бойцов на экране, остальные — числом */

enum { E_NONE, E_ZOMB, E_GATE, E_CRATE, E_BARREL, E_BOSS };
enum { Z_WALK, Z_RUN, Z_ARM, Z_FAT };
enum { G_MEN, G_DMG, G_X2, G_HALF, G_SLOW };
enum { W_RIFLE, W_SHOT, W_MINI, W_ROCKET, W_LASER };
enum { B_COME, B_IDLE, B_WIND, B_SMASH };

typedef struct { float x, z, hp, max, t, acc; int val; uint8_t type, kind, lane, state; float flash; } ent_t;
typedef struct { float x, z, vx, dmg, left; uint8_t kind; bool on; } shot_t;
typedef struct { float x, z, t, r; } boom_t;
typedef struct {
    ent_t e[N_ENT];
    shot_t s[N_SHOT];
    boom_t b[N_BOOM];
    uint8_t *px;
    uint16_t pal[256], lit[256];     /* обычная палитра и посветлее — когда попали */
    float x, want, fx, scroll, next, fire, ammo, slow, time, power, lost, clear, avg, gift;
    int hero, men, level, beat, beats, weapon, n_z, theme;
    bool pick, drag, boss, lod;
} st_t;
static st_t *g;

static const struct { uint32_t top, low, sea, near, far, city, sun; } THEME[4] = {
    { 0x3E8EE0, 0xFFE0A8, 0x2F86B8, 0x5A5E68, 0x8E929C, 0x7E9AC0, 0xFFF6C8 },    /* утро */
    { 0x3A2A6E, 0xFF8A4A, 0x4A3A78, 0x4C4656, 0x8A6468, 0x4E3A66, 0xFFD060 },    /* закат */
    { 0x142A30, 0x7ACC4A, 0x2E5A38, 0x484E48, 0x6A7E58, 0x2A4A3A, 0xD8FF90 },    /* токсичный туман */
    { 0x0A1030, 0x4A64A8, 0x1A2A50, 0x3E4454, 0x5C6A8C, 0x1E2A4C, 0xF4F8FF },    /* ночь */
};
static const char *WNAME[] = { "", "Дробовик!", "Пулемёт!", "Ракеты!", "Лазер!" };
static const uint32_t WCOL[] = { 0xFFE27A, 0xFFB040, 0xFFD23A, 0xFF7A3A, 0x40E8FF };

/* ---------- картинки ---------- */

static void unpack(const uint8_t *s, uint32_t n, uint8_t *d)
{
    const uint8_t *e = s + n;
    while (s < e) {
        int k = *s++;
        if (k < 128) {
            memcpy(d, s, k + 1);
            s += k + 1;
            d += k + 1;
        } else {
            const uint8_t *q = d - (s[0] | s[1] << 8);
            s += 2;
            for (k -= 125; k > 0; k--) *d++ = *q++;
        }
    }
}

/* Картинка: x, y — где ступни, k — масштаб; flash — посветлеть от попадания */
static void spr(int id, float x, float y, float k, bool flash, bool flip)
{
    const spr_t *p = &spr_bridge[id];
    int w = (int)(p->w * k), h = (int)(p->h * k);
    if (w < 2 || h < 2) return;
    int ox, oy;
    ar_offset_get(&ox, &oy);
    int x0 = (int)(x - (flip ? p->w - p->ox : p->ox) * k) + ox, y0 = (int)y - h + oy, st = (int)(65536 / k);
    int a = x0 < 0 ? 0 : x0, b = x0 + w > AR_W ? AR_W : x0 + w, t = y0 < 0 ? 0 : y0, e = y0 + h > AR_W ? AR_W : y0 + h;
    if (a >= b || t >= e) return;
    ar_touched(a, t, b - 1, e - 1);
    uint16_t *dst = ar_pixels();
    const uint8_t *src = g->px + p->at;
    const uint16_t *pal = flash ? g->lit : g->pal;
    for (int j = t; j < e; j++) {
        int sy = (j - y0) * st >> 16;
        if (sy >= p->h) break;
        const uint8_t *r = src + sy * p->w;
        uint16_t *d = dst + j * AR_W;
        int u = (a - x0) * st, du = st;
        if (flip) { u = (p->w << 16) - 1 - u; du = -st; }
        for (int i = a; i < b && u >> 16 < p->w; i++, u += du) {
            int c = r[u >> 16];
            if (c) d[i] = pal[c];
        }
    }
}

static inline float scale(float z) { return DEPTH / (DEPTH + z); }
static inline float sx(float x, float s) { return AR_C + x * s; }
static inline float sy(float s) { return HY + (PY - HY) * s; }

/* Четырёхугольник, лежащий на дороге */
static void flat(float x0, float x1, float z0, float z1, uint32_t c)
{
    float a = scale(z0), b = scale(z1);
    float p[8] = { sx(x0, a), sy(a), sx(x1, a), sy(a), sx(x1, b), sy(b), sx(x0, b), sy(b) };
    ar_poly(p, 4, c);
}

/* Стенка вдоль дороги: x — где стоит, h0..h1 — высота */
static void side(float x, float h0, float h1, float z0, float z1, uint32_t c)
{
    float a = scale(z0), b = scale(z1);
    float p[8] = { sx(x, a), sy(a) - h0 * a, sx(x, b), sy(b) - h0 * b, sx(x, b), sy(b) - h1 * b, sx(x, a), sy(a) - h1 * a };
    ar_poly(p, 4, c);
}

static void backdrop(void)
{
    int t = g->theme;
    ar_bg_begin();
    for (int y = 0; y < 100; y += 2) ar_rect(AR_C, y + 1, AR_W + 4, 3, 0, ar_mix(THEME[t].top, THEME[t].low, y / 96.0f));
    ar_disc(318, 58, 21, ar_mix(THEME[t].sun, THEME[t].low, 0.5f));
    ar_disc(318, 58, 17, THEME[t].sun);
    uint32_t h = 77 + t;
    for (int i = 0; i < 40; i++) {       /* город на том берегу */
        h = h * 1103515245u + 12345u;
        float x = i * 12 + (h >> 16 & 7), w = 12 + (h >> 20 & 7), top = 14 + (h >> 24 & 31);
        uint32_t c = ar_mix(THEME[t].city, THEME[t].low, i & 1 ? 0.35f : 0.12f);
        ar_rect(x, HY - top / 2 + 4, w, top + 8, 0, c);
        for (int k = 0; k < 3; k++) if (h >> (k + 5) & 1) ar_rect(x - 3 + (k & 1) * 5, HY - top + 6 + k * 7, 2, 3, 0, ar_mix(c, THEME[t].sun, 0.6f));
    }
    for (int y = (int)HY; y < AR_W; y += 2) {
        float s = (y + 1 - HY) / (PY - HY), k = ar_clamp(s * 1.5f, 0, 1);
        uint32_t sea = ar_mix(THEME[t].low, THEME[t].sea, 0.45f + 0.55f * k);
        if ((int)(60 / (s + 0.05f)) % 5 == 0) sea = ar_mix(sea, 0xFFFFFF, 0.12f);
        ar_rect(AR_C, y + 1, AR_W + 4, 3, 0, sea);
        ar_rect(AR_C, y + 1, 2 * (HW + 22) * s, 3, 0, ar_mix(THEME[t].far, 0x000000, 0.45f));
        ar_rect(AR_C, y + 1, 2 * HW * s, 3, 0, ar_mix(THEME[t].far, THEME[t].near, k));
        for (int i = -1; i <= 1; i += 2) ar_rect(AR_C + i * (HW - 9) * s, y + 1, 5 * s, 3, 0, 0xE8E8E0);
    }
    for (int i = -1; i <= 1; i += 2) {   /* перила и разделитель */
        side(i * (HW + 8), 0, 30, -200, 5000, ar_mix(THEME[t].near, THEME[t].city, 0.5f));
        side(i * (HW + 8), 30, 37, -200, 5000, 0xD8DCE4);
    }
    for (int i = -1; i <= 1; i += 2) side(i * 8, 0, 20, WALL_Z, 5000, i < 0 ? 0xA8ACB4 : 0x989CA6);
    float a = scale(WALL_Z), b = scale(5000);
    float q[8] = { sx(-8, a), sy(a) - 20 * a, sx(8, a), sy(a) - 20 * a, sx(8, b), sy(b) - 20 * b, sx(-8, b), sy(b) - 20 * b };
    ar_poly(q, 4, 0xD8DCE4);
    ar_rect(AR_C, sy(a) - 10 * a, 16 * a, 20 * a, 0, 0xE8B020);
    ar_bg_end();
}

/* ---------- появление ---------- */

static ent_t *add(int type, int kind, float x, float z, float hp)
{
    for (int i = 0; i < N_ENT; i++) {
        if (g->e[i].type) continue;
        g->e[i] = (ent_t){ .type = type, .kind = kind, .x = x, .z = z, .hp = hp, .max = hp, .t = ar_rnd(0, 4), .lane = x > 0 };
        if (type == E_ZOMB) g->n_z++;
        return &g->e[i];
    }
    return NULL;
}

static float dps(void) { return (6 + 2.6f * powf(g->men, 0.85f)) * g->power; }

static void horde(int lane, int n, float z)
{
    static const float HP[4] = { 1.0f, 0.8f, 2.6f, 5.5f };
    float base = 1.7f * powf(1.38f, g->level - 1), cx = lane ? LANE : -LANE;
    if (n > MAX_Z - g->n_z) n = MAX_Z - g->n_z;
    for (int i = 0; i < n; i++) {
        int q = ar_irnd(100), k = Z_WALK;
        if (q < 6 + g->level * 3 && g->level > 2) k = Z_FAT;
        else if (q < 20 + g->level * 5 && g->level > 1) k = Z_ARM;
        else if (q > 78) k = Z_RUN;
        add(E_ZOMB, k, cx + ar_rnd(-56, 56), z + (i / 4) * 62 + ar_rnd(0, 40), base * HP[k]);
    }
}

static void gate(int lane, float z, int kind)
{
    int v = 1 + ar_irnd(3);
    if (kind == G_MEN && g->level + g->beat > 3 && ar_irnd(3) == 0) v = -(2 + ar_irnd(2 + g->level));    /* сначала в минусе — отстрели */
    if (kind == G_DMG) v = 10;
    ent_t *e = add(E_GATE, kind, lane ? LANE : -LANE, z, 1);
    if (e) e->val = v;
}

static void crate(int lane, float z)
{
    int w = 1 + ar_irnd(g->level < 2 ? 2 : 4);
    add(E_CRATE, w, lane ? LANE : -LANE, z, fmaxf(12, dps() * ar_rnd(1.7f, 2.5f)));
}

static void spawn_beat(void)
{
    int a = ar_irnd(2), b = !a, n = (g->level < 2 ? 5 : 8 + g->level) + ar_irnd(5);
    if (n > 20) n = 20;
    bool easy = g->level == 1 && g->beat < 3;      /* начало — мягкое */
    switch (g->beat == 0 ? 0 : ar_irnd(easy ? 3 : 8)) {
    case 0: gate(a, FAR_Z, G_MEN); horde(b, n / 2 + 1, FAR_Z); break;
    case 1: crate(a, FAR_Z); horde(b, n, FAR_Z - 60); break;
    case 2: gate(a, FAR_Z, G_MEN); gate(b, FAR_Z, G_DMG); horde(ar_irnd(2), n / 2, FAR_Z + 140); break;
    case 3: horde(a, n, FAR_Z); add(E_BARREL, 0, a ? LANE : -LANE, FAR_Z + 60, dps() * 0.4f); gate(b, FAR_Z + 200, G_MEN); break;
    case 4: horde(a, n * 2 / 3, FAR_Z); horde(b, n * 2 / 3, FAR_Z + 220); break;
    case 5: gate(a, FAR_Z, g->level > 1 && ar_irnd(2) ? G_HALF : G_SLOW); crate(b, FAR_Z); horde(a, n / 2, FAR_Z + 120); break;
    case 6: gate(a, FAR_Z, ar_irnd(2) ? G_X2 : G_MEN); horde(a, n, FAR_Z - 240); gate(b, FAR_Z, G_MEN); break;
    default: crate(a, FAR_Z); gate(b, FAR_Z, G_MEN); horde(b, n / 2, FAR_Z + 130); break;
    }
}

static void next_level(void)
{
    char s[32];
    g->level++;
    g->beat = 0;
    g->beats = g->level < 7 ? 5 + g->level : 11;
    g->next = g->scroll + 60;
    g->boss = false;
    if (g->theme != (g->level - 1) / 2 % 4 || g->level == 1) {
        g->theme = (g->level - 1) / 2 % 4;
        backdrop();
    }
    if (g->level == 1) {                 /* чтобы не ждать первых гостей */
        gate(1, 900, G_MEN);
        horde(0, 3, 800);
        horde(1, 3, 1200);
    }
    snprintf(s, sizeof(s), "Уровень %d", g->level);
    ar_title(s, 0xFFFFFF);
}

static bool init(void)
{
    g = ar_alloc(sizeof(*g));
    if (!g) return false;
    g->px = ar_alloc(SPR_RAW + 4);
    if (!g->px) return false;
    unpack((const uint8_t *)spr_bridge_zip, SPR_ZIP, g->px);
    memcpy(g->pal, spr_bridge_pal, sizeof(g->pal));
    for (int i = 0; i < 256; i++) {
        int c = g->pal[i], a = c >> 11, b = c >> 5 & 63, d = c & 31;
        g->lit[i] = (uint16_t)((a + (31 - a) * 2 / 5) << 11 | (b + (63 - b) * 2 / 5) << 5 | (d + (31 - d) * 2 / 5));
    }
    g->hero = (int)pip_store_get("arc_br_hero", 0) & 1;
    g->men = 3;
    g->power = 1;
    g->pick = true;
    g->avg = 0.02f;
    backdrop();
    return true;
}

/* ---------- бой ---------- */

static void boom(float x, float z, float r)
{
    int k = 0;
    for (int i = 1; i < N_BOOM; i++) if (g->b[i].t < g->b[k].t) k = i;
    g->b[k] = (boom_t){ x, z, 1, r };
}

static void lose(int n)
{
    char s[16];
    if (g->clear > 0) return;
    if (g->men < n) {
        if (g->men == 0) {               /* отряда уже нет — досталось герою */
            ar_burst(sx(g->x, 1), PY - 40, 24, 0xFF5A4A, 260);
            ar_shake(10);
            ar_over();
            return;
        }
        n = g->men;
    }
    g->men -= n;
    snprintf(s, sizeof(s), "-%d", n);
    if (g->lost <= 0 || n > 2) ar_pop(sx(g->x, 1), PY - 80, 0xFF5A4A, s);
    g->lost = 0.4f;
    ar_beep(170, 40);
}

static void gain(int n)
{
    char s[16];
    g->men += n;
    if (g->men > 99) g->men = 99;
    snprintf(s, sizeof(s), "+%d", n);
    ar_pop(sx(g->x, 1), PY - 90, 0x7AE0FF, s);
    ar_beep2(700, 1100, 40);
}

static void drop(ent_t *e)
{
    if (e->type == E_ZOMB) g->n_z--;
    e->type = E_NONE;
}

static void blast(float x, float z, float rx, float rz, float dmg);

static void die(ent_t *e)
{
    static const uint8_t PTS[4] = { 10, 15, 25, 40 };
    float s = scale(e->z), x = sx(e->x, s), y = sy(s) - 34 * s;
    int type = e->type, kind = e->kind;
    float ex = e->x, ez = e->z;
    drop(e);
    if (type == E_ZOMB) {
        ar_score += PTS[kind];
        ar_burst(x, y, g->lod ? 2 : 4, 0x9ADB4A, 60 + 160 * s);
        ar_beep(260 + ar_irnd(80), 12);
    } else if (type == E_BARREL) {
        blast(ex, ez, 100, 210, 14 * g->power * (1 + g->men * 0.1f));
    } else if (type == E_CRATE) {
        g->weapon = kind;
        g->ammo = 12;
        ar_title(WNAME[kind], WCOL[kind]);
        ar_burst(x, y, 14, WCOL[kind], 220);
        ar_beep2(600, 1200, 60);
    } else if (type == E_BOSS) {
        char b[40];
        int pts = 300 + 200 * g->level;
        ar_score += pts;
        snprintf(b, sizeof(b), "Босс повержен! +%d", pts);
        ar_title(b, 0xFFD60A);
        ar_burst(x, y, 40, 0xFFD23A, 380);
        ar_shake(12);
        ar_jingle(true);
        boom(ex, ez, 150);
        g->clear = 2.0f;
        for (int i = 0; i < N_ENT; i++) if (g->e[i].type == E_ZOMB) { ar_score += 5; drop(&g->e[i]); }
    }
}

static void hit(ent_t *e, float dmg)
{
    if (e->type == E_GATE) {             /* щит от попаданий меняет число */
        if (e->kind == G_X2) return;
        float need = dps() * (e->kind == G_DMG ? 0.25f : 0.3f + 0.09f * abs(e->val));
        e->acc += dmg;
        e->flash = 0.06f;
        while (e->acc >= need) {
            e->acc -= need;
            if (e->kind == G_MEN && e->val < 12 + g->level) e->val++;
            else if (e->kind == G_DMG && e->val < 25) e->val++;
        }
        return;
    }
    e->hp -= dmg;
    e->flash = 0.07f;
    if (e->hp <= 0) die(e);
}

static void blast(float x, float z, float rx, float rz, float dmg)
{
    boom(x, z, rx);
    ar_beep2(140, 80, 50);
    ar_shake(3);
    for (int i = 0; i < N_ENT; i++) {
        ent_t *e = &g->e[i];
        if (e->type && e->type != E_GATE && fabsf(e->x - x) < rx && fabsf(e->z - z) < rz) hit(e, dmg);
    }
}

static void fire(float dt)
{
    static const float RATE[] = { 0.11f, 0.34f, 0.065f, 0.42f, 0 };
    static const float MULT[] = { 1.0f, 1.7f, 2.1f, 1.3f, 1.5f };
    float d = dps() * MULT[g->weapon] * (g->slow > 0 ? 0.5f : 1);
    if (g->weapon == W_LASER) {          /* луч бьёт всех на своей линии */
        for (int i = 0; i < N_ENT; i++) {
            ent_t *e = &g->e[i];
            float w = e->type == E_ZOMB ? 24 : 74;
            if (e->type && e->z > 0 && e->z < 1500 && fabsf(e->x - g->x) < w) hit(e, d * dt);
        }
        if ((g->fire -= dt) <= 0) { g->fire = 0.12f; ar_beep(1500, 10); }
        return;
    }
    g->fire -= dt;
    if (g->fire > 0) return;
    float rate = RATE[g->weapon];
    g->fire += rate;
    int n = g->weapon == W_SHOT ? 5 : g->weapon == W_ROCKET ? 1 : g->men > 7 ? 2 : 1;
    float spread = g->men > 9 ? 40 : 14 + g->men * 3;
    for (int k = 0; k < n; k++)
        for (int i = 0; i < N_SHOT; i++) {
            shot_t *s = &g->s[i];
            if (s->on) continue;
            *s = (shot_t){ g->x + (g->weapon == W_SHOT ? 0 : ar_rnd(-spread, spread)), 60, g->weapon == W_SHOT ? (k - 2) * 75 : 0,
                           d * rate / n, g->weapon == W_SHOT ? 800 : 1500, g->weapon, true };
            break;
        }
    ar_beep(g->weapon == W_ROCKET ? 200 : g->weapon == W_SHOT ? 320 : 820, 8);
}

static void shots(float dt)
{
    for (int i = 0; i < N_SHOT; i++) {
        shot_t *s = &g->s[i];
        if (!s->on) continue;
        float z1 = s->z + (s->kind == W_ROCKET ? 1000 : 1700) * dt;
        ent_t *best = NULL;
        s->x += s->vx * dt;
        for (int k = 0; k < N_ENT; k++) {
            ent_t *e = &g->e[k];
            float w = e->type == E_ZOMB ? (e->kind == Z_FAT ? 30 : 22) : e->type == E_BARREL ? 30 : 74;
            if (!e->type || e->z < s->z - 40 || e->z > z1 || fabsf(e->x - s->x) > w) continue;
            if (!best || e->z < best->z) best = e;
        }
        s->z = z1;
        s->left -= 1700 * dt;
        if (best) {
            s->on = false;
            if (s->kind == W_ROCKET) blast(best->x, best->z, 80, 130, s->dmg);
            else hit(best, s->dmg);
        } else if (s->left < 0 || fabsf(s->x) > HW) {
            s->on = false;
        }
    }
}

static void pass_gate(ent_t *e)
{
    char s[24];
    if (e->kind == G_MEN) {
        if (e->val > 0) gain(e->val);
        else if (e->val < 0) lose(-e->val);
    } else if (e->kind == G_X2) {
        gain(g->men < 20 ? g->men : 20);
    } else if (e->kind == G_DMG) {
        g->power *= 1 + e->val / 100.0f;
        snprintf(s, sizeof(s), "Урон +%d%%", e->val);
        ar_pop(sx(g->x, 1), PY - 90, 0xFFD23A, s);
        ar_beep2(600, 1300, 40);
    } else if (e->kind == G_HALF) {
        lose((g->men + 1) / 2);
        ar_shake(5);
    } else {
        g->slow = 6;
        ar_pop(sx(g->x, 1), PY - 90, 0xFF8A7A, "Оружие клинит");
        ar_beep2(400, 200, 80);
    }
}

static void boss_step(ent_t *e, float dt)
{
    float lane = e->lane ? LANE : -LANE;
    e->acc += dt;
    e->x += ar_clamp(lane - e->x, -170 * dt, 170 * dt);
    if (e->state == B_COME) {
        e->z -= 330 * dt;
        if (e->z < 330) { e->state = B_IDLE; e->acc = 0; }
    } else if (e->state == B_IDLE) {
        if (e->acc < fmaxf(0.9f, 1.9f - g->level * 0.08f) || fabsf(lane - e->x) > 4) return;
        e->state = B_WIND;
        e->acc = 0;
        ar_beep2(500, 700, 60);
    } else if (e->state == B_WIND) {
        if (e->acc < fmaxf(0.55f, 0.95f - g->level * 0.03f)) return;
        e->state = B_SMASH;
        e->acc = 0;
        ar_shake(9);
        ar_beep2(120, 70, 90);
        boom(e->x, 60, 90);
        if ((g->x > 0) == e->lane) lose(2 + g->men * 2 / 5);
        if (ar_irnd(2)) horde(!e->lane, 3 + g->level / 2, 1100);
    } else if (e->acc > 0.45f) {
        e->state = B_IDLE;
        e->acc = 0;
        e->lane = ar_irnd(4) ? g->x > 0 : !e->lane;      /* чаще идёт за тобой */
    }
}

static void touch(ar_touch_t ev, float x, float y)
{
    if (g->pick) {
        if (ev != AR_DOWN) return;
        g->hero = x > AR_C;
        pip_store_set("arc_br_hero", g->hero);
        g->pick = false;
        ar_beep2(700, 1000, 50);
        next_level();
        return;
    }
    if (ev == AR_DOWN) g->drag = true;
    else if (g->drag) g->want = ar_clamp(g->want + (x - g->fx) * 1.35f, -MAX_X, MAX_X);
    if (ev == AR_UP) g->drag = false;
    g->fx = x;
}

static void step(float dt)
{
    g->time += dt;
    g->avg += (dt - g->avg) * 0.03f;
    if (g->avg > 0.036f) g->lod = true;  /* кадры тяжёлые — рисуем проще */
    else if (g->avg < 0.028f) g->lod = false;
    if (g->pick) return;
    g->x += (g->want - g->x) * fminf(1, dt * 16);
    if (g->lost > 0) g->lost -= dt;
    if (g->slow > 0) g->slow -= dt;
    if (g->weapon && (g->ammo -= dt) <= 0) g->weapon = W_RIFLE;
    for (int i = 0; i < N_BOOM; i++) if (g->b[i].t > 0) g->b[i].t -= dt * 2.6f;
    float v = (190 + fminf(g->level * 9, 90)) * (g->boss ? 0.45f : 1);
    g->scroll += v * dt;
    if (g->clear > 0) {
        g->clear -= dt;
        if (g->clear <= 0) next_level();
    } else if (!g->boss && g->scroll >= g->next) {
        if (g->beat < g->beats) {
            spawn_beat();
            g->beat++;
            g->next = g->scroll + 560;
        } else {
            bool busy = false;
            for (int i = 0; i < N_ENT; i++) busy |= g->e[i].type && g->e[i].z > 200;
            if (!busy) {
                float hp = fmaxf(70 * g->level, dps() * (7.5f + g->level * 0.6f));
                add(E_BOSS, (g->level - 1) % 3, ar_irnd(2) ? LANE : -LANE, FAR_Z, hp);
                g->boss = true;
                g->gift = 3;
                ar_title("БОСС!", 0xFF5A4A);
                ar_beep2(300, 200, 140);
            }
        }
    }
    if (g->boss && g->clear <= 0 && (g->gift -= dt) <= 0) {      /* в бою с боссом подкидываем подмогу */
        g->gift = 6.5f;
        if (ar_irnd(3)) gate(ar_irnd(2), 1100, G_MEN);
        else crate(ar_irnd(2), 1100);
    }
    fire(dt);
    shots(dt);
    static const float OWN[4] = { 45, 150, 40, 15 };
    for (int i = 0; i < N_ENT; i++) {
        ent_t *e = &g->e[i];
        if (!e->type) continue;
        if (e->flash > 0) e->flash -= dt;
        e->t += dt;
        if (e->type == E_BOSS) { boss_step(e, dt); continue; }
        e->z -= (v + (e->type == E_ZOMB ? OWN[e->kind] : g->boss ? 150 : 0)) * dt;
        if (e->type == E_ZOMB) {
            float r = 26 + fminf(g->men, 10) * 2.2f;
            if (e->z < 420) e->x += ar_clamp(g->x - e->x, -95 * dt, 95 * dt);
            if (e->z > WALL_Z && fabsf(e->x) < 22) e->x = e->lane ? 22 : -22;     /* сквозь разделитель нельзя */
            if (e->z < 30 && e->z > -50 && fabsf(e->x - g->x) < r) {
                int n = e->kind == Z_FAT ? 3 : 1;
                ar_burst(sx(e->x, 1), PY - 30, 5, 0x9ADB4A, 160);
                drop(e);
                lose(n);
            } else if (e->z < -90) {
                drop(e);
            }
            continue;
        }
        if (e->z > 24) continue;
        bool here = (g->x > 0) == (e->x > 0);
        if (e->type == E_GATE) {
            if (here) pass_gate(e);
            drop(e);
        } else if (e->type == E_BARREL) {
            if (here) { boom(e->x, 20, 90); ar_shake(8); lose(3); }
            drop(e);
        } else {
            if (here) { ar_burst(sx(e->x, 1), PY - 20, 10, 0xD89A50, 200); lose(2); }
            drop(e);
        }
    }
}

/* ---------- рисование ---------- */

static void label(float x, float y, float s, uint32_t c, const char *t)
{
    if (s < 0.26f) return;
    const lv_font_t *f = s > 0.78f ? &pip_font_44 : s > 0.45f ? &pip_font_28 : &pip_font_20;
    ar_text(x + 1, y + 2, f, 0x10182C, t);
    ar_text(x, y, f, c, t);
}

static void draw_gate(const ent_t *e, float s)
{
    char t[20];
    bool good = e->kind == G_MEN ? e->val > 0 : e->kind <= G_X2;
    uint32_t c = good ? (e->kind == G_DMG ? 0xF0A81E : 0x1E9CFF) : 0xE83428;
    float x = sx(e->x, s), y = sy(s), w = 148 * s, h = 84 * s;
    ar_alpha(e->flash > 0 ? 0.8f : 0.55f);
    ar_rect(x, y - h / 2 - 4 * s, w, h, 3, c);
    ar_alpha(1);
    ar_rect(x, y - h - 4 * s, w + 8 * s, 6 * s, 2, ar_mix(c, 0xFFFFFF, 0.65f));
    for (int i = -1; i <= 1; i += 2) {
        ar_rect(x + i * w / 2, y - h / 2 - 3 * s, 8 * s, h + 12 * s, 2, ar_mix(c, 0xFFFFFF, 0.35f));
        ar_rect(x + i * w / 2, y - 2 * s, 18 * s, 7 * s, 2, ar_mix(c, 0x000000, 0.3f));
    }
    if (e->kind == G_MEN) snprintf(t, sizeof(t), "%+d", e->val);
    else if (e->kind == G_DMG) snprintf(t, sizeof(t), "+%d%%", e->val);
    else snprintf(t, sizeof(t), "%s", e->kind == G_X2 ? "X2" : e->kind == G_HALF ? ":2" : "клин");
    label(x, y - h * (e->kind == G_DMG ? 0.72f : 0.52f), s * (e->kind == G_SLOW || e->kind == G_DMG ? 0.7f : 1), 0xFFFFFF, t);
    if (e->kind == G_DMG && s > 0.4f) ar_text(x, y - h * 0.24f, &pip_font_20, 0xFFFFFF, "урон");
}

static void draw_boss(const ent_t *e, float s)
{
    static const int ID[3] = { SPR_B_CHEF0, SPR_B_GYM0, SPR_B_SNOW0 };
    int f = e->state == B_WIND ? 2 : e->state == B_SMASH ? 3 : (int)(e->t * 3) & 1;
    if (e->state == B_WIND && fmodf(e->acc, 0.2f) < 0.12f)       /* сейчас ударит сюда */
        flat(e->lane ? 6 : -HW + 14, e->lane ? HW - 14 : -6, -60, 230, 0xD83A2A);
    float x = sx(e->x, s), y = sy(s);
    ar_ellipse(x, y - 4 * s, 80 * s, 16 * s, ar_mix(THEME[g->theme].near, 0x000000, 0.45f));
    spr(ID[e->kind] + f, x, y, s * 1.5f, e->flash > 0.04f, false);
}

static void draw_ent(const ent_t *e)
{
    static const int ZID[4] = { SPR_Z_WALK0, SPR_Z_RUN0, SPR_Z_ARM0, SPR_Z_FAT0 };
    static const int WID[5] = { 0, SPR_W_SHOT, SPR_W_MINI, SPR_W_ROCKET, SPR_W_LASER };
    float s = scale(e->z), x = sx(e->x, s), y = sy(s);
    char t[16];
    uint32_t dark = ar_mix(THEME[g->theme].near, 0x000000, 0.4f);
    switch (e->type) {
    case E_ZOMB:
        if (!g->lod && s > 0.35f) ar_ellipse(x, y - 2 * s, 24 * s, 7 * s, dark);
        spr(ZID[e->kind] + ((int)(e->t * (e->kind == Z_RUN ? 11 : 7)) & 3), x, y, s, e->flash > 0.03f, false);
        break;
    case E_GATE: draw_gate(e, s); break;
    case E_BARREL:
        ar_ellipse(x, y - 2 * s, 32 * s, 9 * s, dark);
        spr(SPR_BARREL, x, y, s * 1.2f, e->flash > 0.03f, false);
        break;
    case E_CRATE: {                      /* ящик, над ним светящееся оружие */
        uint32_t c = WCOL[e->kind];
        float p[8] = { x - 64 * s, y - 40 * s, x + 64 * s, y - 40 * s, x + 54 * s, y - 56 * s, x - 54 * s, y - 56 * s };
        ar_rect(x, y - 20 * s, 128 * s, 40 * s, 2, e->flash > 0.03f ? 0xD89858 : 0xA86A34);
        ar_poly(p, 4, 0xD09050);
        for (int i = -1; i <= 1; i += 2) ar_rect(x + i * 58 * s, y - 20 * s, 11 * s, 40 * s, 0, 0x74441C);
        ar_ellipse(x, y - 48 * s, 46 * s, 7 * s, c);
        spr(WID[e->kind], x, y - 50 * s - 4 * s * (1 + sinf(e->t * 5)), s * 1.6f, false, false);
        snprintf(t, sizeof(t), "%d", (int)ceilf(e->hp));
        label(x, y - 19 * s, s * 0.75f, 0xFFFFFF, t);
        break;
    }
    case E_BOSS: draw_boss(e, s); break;
    default: break;
    }
}

static void draw_road(void)              /* то, что бежит навстречу */
{
    float o = fmodf(g->scroll, 200);
    for (int i = 0; i < 6; i++) {        /* штрихи посередине каждой полосы и стыки */
        float z = 60 + i * 200 - o;
        if (z > -150)
            for (int k = -1; k <= 1; k += 2) flat(k * LANE - 3, k * LANE + 3, z, z + 70, 0xE8E8E0);
    }
    for (int i = 0; i < 7; i++) {        /* столбики перил, полоски на разделителе */
        float z = -90 + i * 200 - o, s;
        if (z < -170) continue;
        s = scale(z);
        for (int k = -1; k <= 1; k += 2) ar_rect(sx(k * (HW + 8), s), sy(s) - 20 * s, 9 * s, 44 * s, 1, 0xF0B42A);
        if (z > WALL_Z) ar_rect(AR_C, sy(s) - 19 * s, 15 * s, 5 * s, 0, 0xE8503A);
    }
    float z = 1500 - fmodf(g->scroll, 1500), s = scale(z);
    if (z > 40 && !g->lod) {                        /* пилон моста с тросами */
        uint32_t c = ar_mix(0xC8402E, THEME[g->theme].low, ar_clamp(z / 2600, 0, 0.6f));
        for (int k = -1; k <= 1; k += 2) {
            ar_rect(sx(k * (HW + 26), s), sy(s) - 230 * s, 24 * s, 460 * s, 0, c);
            ar_rect(sx(k * (HW + 20), s), sy(s) - 230 * s, 6 * s, 460 * s, 0, ar_mix(c, 0xFFFFFF, 0.3f));
        }
        ar_rect(AR_C, sy(s) - 400 * s, 2 * (HW + 30) * s, 26 * s, 0, c);
        ar_rect(AR_C, sy(s) - 330 * s, 2 * (HW + 14) * s, 12 * s, 0, ar_mix(c, 0x000000, 0.25f));
    }
}

static void draw_squad(void)
{
    static const int8_t POS[SHOWN][2] = { { -27, 2 }, { 27, 2 }, { 0, -34 }, { -44, -28 }, { 44, -28 }, { -22, -56 }, { 22, -56 }, { -58, 0 }, { 58, 0 }, { -56, -62 }, { 56, -62 } };
    float s = 1.0f, x = sx(g->x, s), y = PY;
    int f = (int)(g->time * 10);
    int n = g->men < SHOWN ? g->men : SHOWN;
    bool lit = g->fire > 0.03f && g->weapon != W_LASER;
    /* от дальних к ближним: герой впереди, поэтому он первым */
    float hy = y - 14;
    if (!g->lod) ar_ellipse(x, hy, 24, 7, 0x2E323A);
    spr((g->hero ? SPR_H_BRO0 : SPR_H_SIS0) + (f & 3), x, hy, 1.0f, g->lost > 0.3f && !g->men, false);
    if (lit) ar_star(x + 14, hy - 62, 10, g->time * 20, 0xFFF0A0);
    for (int pass = 0; pass < 4; pass++)
        for (int i = 0; i < n; i++) {
            int row = POS[i][1] > 0 ? 0 : POS[i][1] > -20 ? 1 : POS[i][1] > -40 ? 2 : 3;
            if (row != pass) continue;
            float k = scale(POS[i][1]), px = AR_C + (g->x + POS[i][0]) * k, py = sy(k);
            spr(SPR_SOLDIER0 + ((f + i) & 3), px, py, k * 0.86f, false, false);
            if (lit && ((f + i) & 3) == 0) ar_star(px + 5, py - 50, 7, g->time * 20 + i, 0xFFE27A);
        }
    char t[16];
    snprintf(t, sizeof(t), "%d", g->men + 1);
    float ty = PY + 44;                  /* под отрядом, чтобы не закрывать щиты */
    ar_rect(x, ty, 46, 25, 12, 0x1668C8);
    ar_text(x, ty, &pip_font_20, 0xFFFFFF, t);
}

static void draw(void)
{
    char t[24];
    if (g->pick) {
        ar_text(AR_C + 1, 86, &pip_font_28, 0x10182C, "Кто идёт на мост?");
        ar_text(AR_C, 84, &pip_font_28, 0xFFFFFF, "Кто идёт на мост?");
        for (int i = 0; i < 2; i++) {
            float x = i ? 326 : 140;
            ar_ellipse(x, 322, 62, 16, i == g->hero ? 0xFFD23A : 0x3A4250);
            spr((i ? SPR_H_BRO0 : SPR_H_SIS0) + ((int)(g->time * 7) & 3), x, 322, 1.9f, false, false);
            ar_text(x + 1, 357, &pip_font_28, 0x10182C, i ? "Брат" : "Сестра");
            ar_text(x, 355, &pip_font_28, 0xFFFFFF, i ? "Брат" : "Сестра");
        }
        return;
    }
    draw_road();
    uint8_t ord[N_ENT];
    int n = 0;
    const ent_t *boss = NULL;
    for (int i = 0; i < N_ENT; i++) {
        if (!g->e[i].type) continue;
        if (g->e[i].type == E_BOSS) boss = &g->e[i];
        int k = n++;
        while (k > 0 && g->e[ord[k - 1]].z < g->e[i].z) { ord[k] = ord[k - 1]; k--; }
        ord[k] = (uint8_t)i;
    }
    int i = 0;
    for (; i < n && g->e[ord[i]].z > 10; i++) draw_ent(&g->e[ord[i]]);
    if (g->weapon == W_LASER) {
        float a = scale(70), b = scale(1500);
        ar_line(sx(g->x, a) + 12, sy(a) - 52 * a, sx(g->x, b), sy(b) - 34 * b, 9 + 3 * sinf(g->time * 40), 0x28B8E8);
        ar_line(sx(g->x, a) + 12, sy(a) - 52 * a, sx(g->x, b), sy(b) - 34 * b, 4, 0xE8FFFF);
    }
    for (int k = 0; k < N_SHOT; k++) {
        const shot_t *q = &g->s[k];
        if (!q->on) continue;
        float a = scale(q->z), b = scale(q->z + 70);
        ar_line(sx(q->x, a), sy(a) - 46 * a, sx(q->x + q->vx * 0.04f, b), sy(b) - 46 * b, (q->kind == W_ROCKET ? 11 : 5) * a + 1, WCOL[q->kind]);
    }
    draw_squad();
    for (; i < n; i++) draw_ent(&g->e[ord[i]]);
    for (int k = 0; k < N_BOOM; k++) {
        const boom_t *b = &g->b[k];
        if (b->t <= 0) continue;
        float s = scale(b->z), r = b->r * s * (1.1f - b->t * 0.7f);
        ar_alpha(b->t);
        ar_disc(sx(b->x, s), sy(s) - 24 * s, r, 0xFF8A2A);
        ar_disc(sx(b->x, s), sy(s) - 28 * s, r * 0.6f, 0xFFE88A);
        ar_alpha(1);
    }
    snprintf(t, sizeof(t), "%d", ar_score);
    ar_text(AR_C + 1, 25, &pip_font_28, 0x10182C, t);
    ar_text(AR_C, 23, &pip_font_28, 0xFFFFFF, t);
    if (boss) {
        float q = ar_clamp(boss->hp / boss->max, 0, 1);
        ar_rect(AR_C, 51, 176, 16, 8, 0x2A1014);
        ar_rect(AR_C - 85 * (1 - q), 51, 170 * q, 10, 5, 0xFF3A2A);
    } else {
        for (int k = 0; k <= g->beats; k++)              /* сколько осталось до босса */
            ar_disc(AR_C + (k - g->beats / 2.0f) * 12, 48, k == g->beats ? 5 : 3, k < g->beat ? 0xFFD23A : k == g->beats ? 0xFF4A3A : 0x4A5468);
    }
    if (g->weapon) {
        float q = g->ammo / 12;
        ar_arc(AR_C, AR_C, 226, 7, AR_PI / 2 - 0.5f, AR_PI / 2 - 0.5f + q, WCOL[g->weapon]);
    }
}

static void art(float x, float y, float t)
{
    ar_disc(x, y, 60, 0x86C25A);
    ar_disc(x - 20, y - 8, 14, 0xFFF6C8);
    ar_disc(x + 20, y - 8, 11, 0xFFF6C8);
}

extern const ar_cover_t cover_bridge;

const arc_game_t arc_bridge = {
    .name = "Зомби-мост",
    .how = "Веди отряд пальцем: куда\nвстал, туда и стреляешь.\nСиние щиты помогают!",
    .key = "arc_bridge", .color = 0x7ED94A,
    .init = init, .step = step, .draw = draw, .touch = touch, .art = art, .cover = &cover_bridge,
};
