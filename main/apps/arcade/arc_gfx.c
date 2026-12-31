/*
 * «Аркады»: рисование. См. описание кадра в arcade.h.
 */
#include "esp_heap_caps.h"
#include "arcade.h"

#define TILE   32
#define TILES  ((AR_W + TILE - 1) / TILE)
#define MAX_AREAS 20                 /* LVGL держит до 32 областей — оставляем запас */

static uint16_t *s_fb, *s_bg, *s_dst;
static lv_obj_t *s_canvas;
static lv_draw_buf_t *s_glyph;
static uint16_t s_prev[TILES], s_cur[TILES], s_restore[TILES];
static uint32_t s_a = 32;
static float s_ox, s_oy;
static int s_cy1 = AR_W;

/* ---------- буферы ---------- */

/* Экран ещё рисуется во время анимации закрытия, поэтому память отдаём
 * только когда LVGL удалит сам холст. */
static void canvas_deleted(lv_event_t *e)
{
    free(lv_event_get_user_data(e));
}

static void glyph_deleted(lv_event_t *e)
{
    lv_draw_buf_destroy((lv_draw_buf_t *)lv_event_get_user_data(e));
}

bool ar_gfx_open(lv_obj_t *scr)
{
    const size_t one = AR_W * AR_W * 2;
    uint16_t *mem = heap_caps_aligned_calloc(64, 1, one * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mem) return false;
    s_glyph = lv_draw_buf_create(80, 80, LV_COLOR_FORMAT_A8, 0);
    if (!s_glyph) {
        free(mem);
        return false;
    }
    s_fb = mem;
    s_bg = mem + AR_W * AR_W;
    s_dst = s_fb;
    s_canvas = lv_canvas_create(scr);
    lv_canvas_set_buffer(s_canvas, s_fb, AR_W, AR_W, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(s_canvas, 0, 0);
    lv_obj_remove_flag(s_canvas, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_canvas, canvas_deleted, LV_EVENT_DELETE, mem);
    lv_obj_add_event_cb(s_canvas, glyph_deleted, LV_EVENT_DELETE, s_glyph);
    memset(s_prev, 0, sizeof(s_prev));
    memset(s_cur, 0, sizeof(s_cur));
    memset(s_restore, 0xFF, sizeof(s_restore));
    s_a = 32;
    s_ox = s_oy = 0;
    s_cy1 = AR_W;
    return true;
}

static void mark(uint16_t *m, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= AR_W) x1 = AR_W - 1;
    if (y1 >= AR_W) y1 = AR_W - 1;
    if (x0 > x1 || y0 > y1) return;
    uint16_t bits = (uint16_t)((2u << (x1 / TILE)) - (1u << (x0 / TILE)));
    for (int t = y0 / TILE; t <= y1 / TILE; t++) m[t] |= bits;
}

void ar_touched(int x0, int y0, int x1, int y1)
{
    mark(s_dst == s_bg ? s_restore : s_cur, x0, y0, x1, y1);
}

void ar_bg_changed(int x0, int y0, int x1, int y1) { mark(s_restore, x0, y0, x1, y1); }
uint16_t *ar_pixels(void) { return s_dst; }
void ar_bg_begin(void) { s_dst = s_bg; }
void ar_bg_end(void) { s_dst = s_fb; }

/* Вернуть фон туда, где рисовали в прошлый раз */
void ar_frame_begin(void)
{
    for (int ty = 0; ty < TILES; ty++) {
        uint16_t m = s_restore[ty] | s_prev[ty];
        s_restore[ty] = m;
        s_cur[ty] = 0;
        int y1 = (ty + 1) * TILE < AR_W ? (ty + 1) * TILE : AR_W;
        for (int tx = 0; tx < TILES;) {
            if (!(m >> tx & 1)) {
                tx++;
                continue;
            }
            int t1 = tx;
            while (t1 < TILES && (m >> t1 & 1)) t1++;
            int x0 = tx * TILE, x1 = t1 * TILE < AR_W ? t1 * TILE : AR_W;
            for (int y = ty * TILE; y < y1; y++)
                memcpy(s_fb + y * AR_W + x0, s_bg + y * AR_W + x0, (x1 - x0) * 2);
            tx = t1;
        }
    }
}

/* Отдать LVGL изменившиеся клетки, склеив их в прямоугольники */
void ar_frame_end(void)
{
    uint16_t m[TILES];
    lv_area_t ar[MAX_AREAS];
    int n = 0;
    bool full = false;
    for (int t = 0; t < TILES; t++) {
        m[t] = s_restore[t] | s_cur[t];
        s_prev[t] = s_cur[t];
        s_restore[t] = 0;
    }
    for (int ty = 0; ty < TILES && !full; ty++) {
        for (int tx = 0; tx < TILES; tx++) {
            if (!(m[ty] >> tx & 1)) continue;
            int t1 = tx;
            while (t1 < TILES && (m[ty] >> t1 & 1)) t1++;
            uint16_t bits = (uint16_t)((1u << t1) - (1u << tx));
            int y1 = ty;
            while (y1 < TILES && (m[y1] & bits) == bits) m[y1++] &= (uint16_t)~bits;
            if (n == MAX_AREAS) {
                full = true;
                break;
            }
            ar[n++] = (lv_area_t){ tx * TILE, ty * TILE, t1 * TILE - 1, y1 * TILE - 1 };
        }
    }
    if (full) {
        lv_obj_invalidate(s_canvas);
        return;
    }
    lv_area_t c;
    lv_obj_get_coords(s_canvas, &c);     /* при анимации открытия экран сдвинут */
    for (int i = 0; i < n; i++) {
        lv_area_move(&ar[i], c.x1, c.y1);
        lv_obj_invalidate_area(s_canvas, &ar[i]);
    }
}

/* ---------- цвет ---------- */

uint16_t ar_565(uint32_t c)
{
    return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}

uint32_t ar_mix(uint32_t a, uint32_t b, float k)
{
    int q = (int)(ar_clamp(k, 0, 1) * 256);
    int r = (int)(a >> 16 & 255) + ((((int)(b >> 16 & 255) - (int)(a >> 16 & 255)) * q) >> 8);
    int g = (int)(a >> 8 & 255) + ((((int)(b >> 8 & 255) - (int)(a >> 8 & 255)) * q) >> 8);
    int l = (int)(a & 255) + ((((int)(b & 255) - (int)(a & 255)) * q) >> 8);
    return (uint32_t)(r << 16 | g << 8 | l);
}

uint32_t ar_hue(float h, float sat, float v)
{
    float k[3];
    for (int i = 0; i < 3; i++) {
        float p = h + (i == 0 ? 1.0f : i == 1 ? 2.0f / 3 : 1.0f / 3);
        p = fabsf((p - floorf(p)) * 6 - 3) - 1;
        k[i] = v * (1 - sat + sat * ar_clamp(p, 0, 1)) * 255;
    }
    return (uint32_t)k[0] << 16 | (uint32_t)k[1] << 8 | (uint32_t)k[2];
}

/* Смешать два пикселя RGB565, a = 0..32 */
static inline uint16_t blend(uint16_t bg, uint16_t fg, uint32_t a)
{
    uint32_t b = (bg | (uint32_t)bg << 16) & 0x07E0F81F;
    uint32_t f = (fg | (uint32_t)fg << 16) & 0x07E0F81F;
    uint32_t r = (b + (((f - b) * a) >> 5)) & 0x07E0F81F;
    return (uint16_t)(r | r >> 16);
}

static inline void put(uint16_t *p, uint16_t c, uint32_t a)
{
    if (a >= 32) *p = c;
    else if (a) *p = blend(*p, c, a);
}

static inline uint32_t cover(float k)    /* доля пикселя → непрозрачность */
{
    return k >= 1 ? s_a : k <= 0 ? 0 : (uint32_t)(k * s_a + 0.5f);
}

void ar_alpha(float a) { s_a = (uint32_t)(ar_clamp(a, 0, 1) * 32 + 0.5f); }
void ar_offset(float x, float y) { s_ox = x; s_oy = y; }
void ar_offset_get(int *x, int *y) { *x = (int)lroundf(s_ox); *y = (int)lroundf(s_oy); }
void ar_clip_bottom(float y) { s_cy1 = (int)ar_clamp(y, 0, AR_W); }

/* Рамка фигуры → целые границы внутри экрана; false — рисовать нечего */
static bool box(float x0, float y0, float x1, float y1, int *ix0, int *iy0, int *ix1, int *iy1)
{
    *ix0 = x0 < 0 ? 0 : (int)x0;
    *iy0 = y0 < 0 ? 0 : (int)y0;
    *ix1 = x1 >= AR_W - 1 ? AR_W - 1 : (int)x1 + 1;
    *iy1 = y1 >= s_cy1 - 1 ? s_cy1 - 1 : (int)y1 + 1;
    if (x1 < 0 || y1 < 0 || *ix0 > *ix1 || *iy0 > *iy1 || s_a == 0) return false;
    ar_touched(*ix0, *iy0, *ix1, *iy1);
    return true;
}

static void span(uint16_t *row, int x0, int x1, uint16_t c)
{
    if (s_a >= 32) for (int x = x0; x <= x1; x++) row[x] = c;
    else for (int x = x0; x <= x1; x++) row[x] = blend(row[x], c, s_a);
}

/* ---------- фигуры ---------- */

void ar_ellipse(float x, float y, float rx, float ry, uint32_t c)
{
    int x0, y0, x1, y1;
    x += s_ox;
    y += s_oy;
    if (rx < 0.5f || ry < 0.5f || !box(x - rx - 1, y - ry - 1, x + rx + 1, y + ry + 1, &x0, &y0, &x1, &y1)) return;
    uint16_t col = ar_565(c);
    float ox = rx + 0.5f, oy = ry + 0.5f, ix = rx - 0.5f, iy = ry - 0.5f, rm = fminf(rx, ry);
    for (int py = y0; py <= y1; py++) {
        float dy = py - y, k = 1 - dy * dy / (oy * oy);
        if (k <= 0) continue;
        uint16_t *row = s_dst + py * AR_W;
        float ho = ox * sqrtf(k), q = iy > 0.1f ? 1 - dy * dy / (iy * iy) : -1;
        float hi = q > 0 ? ix * sqrtf(q) : -1;
        int a = (int)ceilf(x - ho), b = (int)floorf(x + ho);
        int ia = hi >= 0 ? (int)ceilf(x - hi) : b + 1, ib = hi >= 0 ? (int)floorf(x + hi) : b;
        if (a < x0) a = x0;
        if (b > x1) b = x1;
        float ey = dy / ry;
        for (int px = a; px <= b; px++) {
            if (px >= ia && px <= ib) {
                int e = ib < b ? ib : b;
                span(row, px, e, col);
                px = e;
                continue;
            }
            float ex = (px - x) / rx;
            put(&row[px], col, cover((1 - sqrtf(ex * ex + ey * ey)) * rm + 0.5f));
        }
    }
}

void ar_cover(const ar_cover_t *c, float x, float y, float r, float dx, float dy)
{
    int x0, y0, x1, y1;
    x += s_ox;
    y += s_oy;
    if (!box(x - r, y - r, x + r, y + r, &x0, &y0, &x1, &y1)) return;
    int ox = (int)lroundf(x + dx) - AR_COVER / 2, oy = (int)lroundf(y + dy) - AR_COVER / 2;
    for (int py = y0; py <= y1; py++) {
        float k = r * r - (py - y) * (py - y);
        int sy = py - oy;
        if (k <= 0 || sy < 0 || sy >= AR_COVER) continue;
        float h = sqrtf(k);
        int a = (int)ceilf(x - h), b = (int)floorf(x + h);
        if (a < x0) a = x0;
        if (a < ox) a = ox;
        if (b > x1) b = x1;
        if (b > ox + AR_COVER - 1) b = ox + AR_COVER - 1;
        uint16_t *row = s_dst + py * AR_W;
        const uint8_t *src = c->px + sy * AR_COVER - ox;
        for (int px = a; px <= b; px++) row[px] = c->pal[src[px]];
    }
}

void ar_disc(float x, float y, float r, uint32_t c) { ar_ellipse(x, y, r, r, c); }

void ar_ring(float x, float y, float r, float w, uint32_t c)
{
    int x0, y0, x1, y1;
    x += s_ox;
    y += s_oy;
    float h = w / 2, ro = r + h + 0.5f, ri = fmaxf(0, r - h - 0.5f);
    if (r < 1 || !box(x - ro, y - ro, x + ro, y + ro, &x0, &y0, &x1, &y1)) return;
    uint16_t col = ar_565(c);
    for (int py = y0; py <= y1; py++) {
        float dy = py - y, k = ro * ro - dy * dy;
        if (k <= 0) continue;
        uint16_t *row = s_dst + py * AR_W;
        float ho = sqrtf(k), q = ri * ri - dy * dy, hi = q > 0 ? sqrtf(q) : -1;
        for (int px = (int)fmaxf(x0, ceilf(x - ho)); px <= x1 && px <= x + ho; px++) {
            float dx = px - x;
            if (fabsf(dx) < hi) {            /* дырка */
                px = (int)(x + hi);
                continue;
            }
            put(&row[px], col, cover(h + 0.5f - fabsf(sqrtf(dx * dx + dy * dy) - r)));
        }
    }
}

void ar_glow(float x, float y, float r, uint32_t c)
{
    int x0, y0, x1, y1;
    x += s_ox;
    y += s_oy;
    if (r < 1 || !box(x - r, y - r, x + r, y + r, &x0, &y0, &x1, &y1)) return;
    uint16_t col = ar_565(c);
    float k = 1 / (r * r);
    for (int py = y0; py <= y1; py++) {
        uint16_t *row = s_dst + py * AR_W;
        float dy2 = (py - y) * (py - y);
        for (int px = x0; px <= x1; px++) {
            float q = 1 - ((px - x) * (px - x) + dy2) * k;
            if (q > 0) put(&row[px], col, (uint32_t)(q * q * s_a));
        }
    }
}

void ar_line(float ax, float ay, float bx, float by, float w, uint32_t c)
{
    int x0, y0, x1, y1;
    ax += s_ox; bx += s_ox;
    ay += s_oy; by += s_oy;
    float h = w / 2, m = h + 0.5f;
    if (!box(fminf(ax, bx) - m, fminf(ay, by) - m, fmaxf(ax, bx) + m, fmaxf(ay, by) + m, &x0, &y0, &x1, &y1)) return;
    uint16_t col = ar_565(c);
    float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy, inv = l2 > 0.001f ? 1 / l2 : 0;
    /* на сколько пикселей по горизонтали может уходить толщина линии */
    float slope = fabsf(dy) > 0.5f ? dx / dy : 0;
    float ext = fabsf(dy) > 0.5f ? m * sqrtf(1 + slope * slope) + 1 : 1e6f;
    for (int py = y0; py <= y1; py++) {
        uint16_t *row = s_dst + py * AR_W;
        float mid = ax + (ar_clamp(py, fminf(ay, by), fmaxf(ay, by)) - ay) * slope;
        int a = (int)fmaxf(x0, mid - ext), b = (int)fminf(x1, mid + ext);
        float qy = py - ay;
        for (int px = a; px <= b; px++) {
            float qx = px - ax, t = ar_clamp((qx * dx + qy * dy) * inv, 0, 1);
            float ex = qx - t * dx, ey = qy - t * dy, d2 = ex * ex + ey * ey;
            if (d2 < m * m) put(&row[px], col, cover(m - sqrtf(d2)));
        }
    }
}

/* Дуга из коротких отрезков; рассчитана на непрозрачный цвет */
void ar_arc(float x, float y, float r, float w, float a0, float a1, uint32_t c)
{
    int n = (int)(fabsf(a1 - a0) * r / sqrtf(2 * r)) + 1;     /* отклонение от круга — до 1/4 пикселя */
    float px = x + r * cosf(a0), py = y + r * sinf(a0);
    for (int i = 1; i <= n; i++) {
        float a = a0 + (a1 - a0) * i / n, qx = x + r * cosf(a), qy = y + r * sinf(a);
        ar_line(px, py, qx, qy, w, c);
        px = qx;
        py = qy;
    }
}

void ar_rect(float x, float y, float w, float h, float r, uint32_t c)
{
    int x0, y0, x1, y1;
    x += s_ox;
    y += s_oy;
    float hw = w / 2, hh = h / 2;
    r = fminf(r, fminf(hw, hh));
    if (!box(x - hw - 1, y - hh - 1, x + hw + 1, y + hh + 1, &x0, &y0, &x1, &y1)) return;
    uint16_t col = ar_565(c);
    for (int py = y0; py <= y1; py++) {
        uint16_t *row = s_dst + py * AR_W;
        float qy = fabsf(py - y) - (hh - r);
        for (int px = x0; px <= x1; px++) {
            float qx = fabsf(px - x) - (hw - r), d;
            if (qx <= 0 && qy <= -1) {       /* середина строки — без расчётов */
                int e = (int)fminf(x1, x + hw - r);
                if (e >= px) {
                    span(row, px, e, col);
                    px = e;
                    continue;
                }
            }
            if (qx > 0 && qy > 0) d = sqrtf(qx * qx + qy * qy) - r;
            else d = fmaxf(qx, qy) - r;
            put(&row[px], col, cover(0.5f - d));
        }
    }
}

/* Пятиконечная звезда: точка внутри, если она внутри хотя бы 4 из 5 полуплоскостей */
void ar_star(float x, float y, float r, float rot, uint32_t c)
{
    int x0, y0, x1, y1;
    x += s_ox;
    y += s_oy;
    if (!box(x - r - 1, y - r - 1, x + r + 1, y + r + 1, &x0, &y0, &x1, &y1)) return;
    uint16_t col = ar_565(c);
    float nx[5], ny[5], in = r * 0.309f;
    for (int i = 0; i < 5; i++) {
        float a = rot + AR_PI / 2 + i * 2 * AR_PI / 5;
        nx[i] = cosf(a);
        ny[i] = sinf(a);
    }
    for (int py = y0; py <= y1; py++) {
        uint16_t *row = s_dst + py * AR_W;
        for (int px = x0; px <= x1; px++) {
            float m1 = -1e9f, m2 = -1e9f;    /* два самых больших выхода наружу */
            for (int i = 0; i < 5; i++) {
                float d = (px - x) * nx[i] + (py - y) * ny[i] - in;
                if (d > m1) {
                    m2 = m1;
                    m1 = d;
                } else if (d > m2) {
                    m2 = d;
                }
            }
            put(&row[px], col, cover(0.5f - m2));
        }
    }
}

/* Выпуклый многоугольник: точка внутри, если она по нужную сторону всех рёбер.
 * В каждой строке расстояние до ребра линейно, поэтому границы сплошной части
 * считаются сразу, а по пикселям проходим только сглаженные края. */
void ar_poly(const float *xy, int n, uint32_t c)
{
    float nx[16], ny[16], nd[16], area = 0;
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    if (n < 3 || n > 16) return;
    for (int i = 0; i < n; i++) {
        const float *p = xy + i * 2, *q = xy + (i + 1) % n * 2;
        area += p[0] * q[1] - q[0] * p[1];
        minx = fminf(minx, p[0]); maxx = fmaxf(maxx, p[0]);
        miny = fminf(miny, p[1]); maxy = fmaxf(maxy, p[1]);
    }
    int x0, y0, x1, y1, m = 0;
    if (fabsf(area) < 1 || !box(minx + s_ox - 1, miny + s_oy - 1, maxx + s_ox + 1, maxy + s_oy + 1, &x0, &y0, &x1, &y1)) return;
    float sg = area > 0 ? 1 : -1;
    for (int i = 0; i < n; i++) {
        const float *p = xy + i * 2, *q = xy + (i + 1) % n * 2;
        float ex = q[0] - p[0], ey = q[1] - p[1], l = sqrtf(ex * ex + ey * ey);
        if (l < 0.01f) continue;
        nx[m] = -ey / l * sg;
        ny[m] = ex / l * sg;
        nd[m] = -(nx[m] * (p[0] + s_ox) + ny[m] * (p[1] + s_oy));
        m++;
    }
    uint16_t col = ar_565(c);
    for (int py = y0; py <= y1; py++) {
        float lo = x0, hi = x1, slo = x0, shi = x1;      /* край и сплошная часть */
        for (int i = 0; i < m && lo <= hi; i++) {
            float k = ny[i] * py + nd[i];
            if (fabsf(nx[i]) < 0.001f) {
                if (k < -0.5f) hi = lo - 1;
                if (k < 0.5f) shi = slo - 1;
            } else if (nx[i] > 0) {
                lo = fmaxf(lo, (-0.5f - k) / nx[i]);
                slo = fmaxf(slo, (0.5f - k) / nx[i]);
            } else {
                hi = fminf(hi, (-0.5f - k) / nx[i]);
                shi = fminf(shi, (0.5f - k) / nx[i]);
            }
        }
        if (lo > hi) continue;
        uint16_t *row = s_dst + py * AR_W;
        int a = (int)ceilf(lo), b = (int)floorf(hi);
        int sa = slo <= shi ? (int)ceilf(slo) : b + 1, sb = slo <= shi ? (int)floorf(shi) : b;
        for (int px = a; px <= b; px++) {
            if (px >= sa && px <= sb) {
                span(row, px, sb, col);
                px = sb;
                continue;
            }
            float d = 1;
            for (int i = 0; i < m; i++) d = fminf(d, nx[i] * px + ny[i] * py + nd[i] + 0.5f);
            put(&row[px], col, cover(d));
        }
    }
}

void ar_half(float x, float y, float r, float a, uint32_t c)
{
    float p[28];
    for (int i = 0; i < 14; i++) {
        p[i * 2] = x + r * cosf(a + AR_PI * i / 13);
        p[i * 2 + 1] = y + r * sinf(a + AR_PI * i / 13);
    }
    ar_poly(p, 14, c);
}

/* ---------- спрайты ---------- */

bool ar_ball_make(ar_sprite_t *s, float r, uint32_t c)
{
    int n = (int)(r * 2) + 3;
    s->w = s->h = n;
    s->px = ar_alloc(n * n * 2);
    s->a = ar_alloc(n * n);
    if (!s->px || !s->a) return false;
    float m = (n - 1) / 2.0f;
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            float dx = (x - m) / r, dy = (y - m) / r, d = sqrtf(dx * dx + dy * dy);
            float l = sqrtf((dx + 0.35f) * (dx + 0.35f) + (dy + 0.4f) * (dy + 0.4f));
            uint32_t k = ar_mix(ar_mix(c, 0xFFFFFF, 0.35f), ar_mix(c, 0x000000, 0.5f), l / 1.45f);
            if (d > 0.72f && dy > 0) k = ar_mix(k, c, (d - 0.72f) * 1.6f);     /* отсвет снизу */
            if (l < 0.3f) k = ar_mix(0xFFFFFF, k, l / 0.3f);                  /* блик */
            s->px[y * n + x] = ar_565(k);
            s->a[y * n + x] = (uint8_t)(ar_clamp((1 - d) * r + 0.5f, 0, 1) * 32);
        }
    }
    return true;
}

void ar_blit(const ar_sprite_t *s, float x, float y)
{
    int ox = (int)lroundf(x + s_ox - (s->w - 1) / 2.0f), oy = (int)lroundf(y + s_oy - (s->h - 1) / 2.0f);
    int x0 = ox < 0 ? -ox : 0, y0 = oy < 0 ? -oy : 0;
    int x1 = ox + s->w > AR_W ? AR_W - ox : s->w, y1 = oy + s->h > s_cy1 ? s_cy1 - oy : s->h;
    if (x0 >= x1 || y0 >= y1 || !s_a) return;
    ar_touched(ox + x0, oy + y0, ox + x1 - 1, oy + y1 - 1);
    for (int j = y0; j < y1; j++) {
        uint16_t *d = s_dst + (oy + j) * AR_W + ox;
        const uint16_t *p = s->px + j * s->w;
        const uint8_t *a = s->a + j * s->w;
        for (int i = x0; i < x1; i++) put(&d[i], p[i], s_a >= 32 ? a[i] : (a[i] * s_a) >> 5);
    }
}

/* ---------- текст ---------- */

static uint32_t next_char(const char **p)
{
    const uint8_t *s = (const uint8_t *)*p;
    uint32_t c = *s++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) c &= 0x3F >> more;
    while (more-- && *s) c = c << 6 | (*s++ & 0x3F);
    *p = (const char *)s;
    return c;
}

int ar_text_width(const lv_font_t *f, const char *text)
{
    int w = 0;
    while (*text) {
        uint32_t c = next_char(&text);
        const char *q = text;
        w += lv_font_get_glyph_width(f, c, *q ? next_char(&q) : 0);
    }
    return w;
}

void ar_text(float x, float y, const lv_font_t *f, uint32_t c, const char *text)
{
    int w = ar_text_width(f, text), px = (int)lroundf(x + s_ox) - w / 2;
    int top = (int)lroundf(y + s_oy) - lv_font_get_line_height(f) / 2;
    uint16_t col = ar_565(c);
    if (!s_a) return;
    while (*text) {
        uint32_t ch = next_char(&text);
        const char *q = text;
        lv_font_glyph_dsc_t g;
        if (!lv_font_get_glyph_dsc(f, &g, ch, *q ? next_char(&q) : 0)) continue;
        if (g.box_w && g.box_h && g.box_w <= 80 && g.box_h <= 80) {
            lv_draw_buf_reshape(s_glyph, LV_COLOR_FORMAT_A8, g.box_w, g.box_h, 0);
            const lv_draw_buf_t *bm = lv_font_get_glyph_bitmap(&g, s_glyph);
            if (bm) {
                int gx = px + g.ofs_x;
                int gy = top + (f->line_height - f->base_line) - g.box_h - g.ofs_y;
                ar_touched(gx, gy, gx + g.box_w - 1, gy + g.box_h - 1);
                for (int j = 0; j < g.box_h; j++) {
                    if (gy + j < 0 || gy + j >= AR_W) continue;
                    const uint8_t *src = bm->data + j * bm->header.stride;
                    uint16_t *d = s_dst + (gy + j) * AR_W;
                    for (int i = 0; i < g.box_w; i++)
                        if (gx + i >= 0 && gx + i < AR_W) put(&d[gx + i], col, ((src[i] + 4) * s_a) >> 8);
                }
            }
            lv_font_glyph_release_draw_data(&g);
        }
        px += g.adv_w;
    }
}

/* ---------- фон ---------- */

/* Плавный круг с упорядоченным размытием (Байер 4×4) — иначе на тёмных
 * цветах в RGB565 видны полосы. */
void ar_bg_radial(uint32_t in, uint32_t out)
{
    static const uint8_t bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    int r0 = in >> 16 & 255, g0 = in >> 8 & 255, b0 = in & 255;
    int r1 = out >> 16 & 255, g1 = out >> 8 & 255, b1 = out & 255;
    for (int y = 0; y < AR_W; y++) {
        for (int x = 0; x < AR_W; x++) {
            int dx = x - PIP_CENTER, dy = y - PIP_CENTER;
            int k = (dx * dx + dy * dy) * 256 / (PIP_CENTER * PIP_CENTER);
            if (k > 256) k = 256;
            int d = bayer[(y & 3) * 4 + (x & 3)];
            int r = r0 + (((r1 - r0) * k) >> 8) + d / 2, g = g0 + (((g1 - g0) * k) >> 8) + d / 4;
            int b = b0 + (((b1 - b0) * k) >> 8) + d / 2;
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            s_bg[y * AR_W + x] = (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
        }
    }
    memset(s_restore, 0xFF, sizeof(s_restore));
}
