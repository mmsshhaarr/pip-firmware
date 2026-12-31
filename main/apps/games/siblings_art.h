/*
 * Брат и сестра в пиксель-арте: рисунки-строки (16×24) и сборка из них
 * картинок LVGL (ARGB8888 в PSRAM) с белой обводкой-«наклейкой».
 * Используются в играх «Бегун» и «Полёт».
 */
#pragma once
#include <math.h>
#include "pip_os.h"

#define ART_W 16
#define ART_H 24
enum { HERO_SIS, HERO_BRO };

/* ---------- пиксель-арт ---------- */

/* Сестра: длинные светлые волосы, чёрный верх с золотой цепочкой */
static const char *const ART_SIS[ART_H] = {
    "......hHHh......",
    "....hHHHHHHh....",
    "...hHHHhhHHHh...",
    "..hHHSSSSSSHHh..",
    "..HHSSSSSSSSHH..",
    "..HHSEeSSEeSHH..",
    "..HHSEESSEESHH..",
    "..HHpSSssSSpHH..",
    "..HHHSSMMSSHHH..",
    "..HHHHTTTTHHHH..",
    ".HHHtTTTTTTtHHH.",
    ".HHtTGTTTTGTtHH.",
    ".HHtTTGTTGTTtHH.",
    ".HhtTTTGGTTTthH.",
    ".hHtTTTTTTTTtHh.",
    "..htTTTTTTTTth..",
    "..hSTTTTTTTTSh..",
    "....TTTTTTTT....",
    "....DDDDDDDD....",
    "....DDD..DDD....",
    "....DDD..DDD....",
    "....DDD..DDD....",
    "...FFFF..FFFF...",
    "................",
};
static const char *const ART_SIS_UP[ART_H] = {
    ".S............S.",
    ".t....hHHh....t.",
    ".tthHHHHHHHhtt..",
    "..thHHHhhHHHht..",
    "..hHHSSSSSSHHh..",
    "..HHSSSSSSSSHH..",
    "..HHSEeSSEeSHH..",
    "..HHSEESSEESHH..",
    "..HHpSSMMSSpHH..",
    ".HHHHSSSSSSHHHH.",
    ".HHHHHTTTTHHHHH.",
    "HHHH.TTTTTT.HHHH",
    "HHh.TGTTTTGT.hHH",
    "Hh..TTGTTGTT..hH",
    "h...TTTGGTTT...h",
    "....TTTTTTTT....",
    "....TTTTTTTT....",
    "....TTTTTTTT....",
    "....DDDDDDDD....",
    "...DDD....DDD...",
    "..DDD......DDD..",
    "..DD........DD..",
    ".FFF........FFF.",
    "................",
};
/* Брат: короткие русые волосы, тёмно-синий свитер на молнии, белый воротник */
static const char *const ART_BRO[ART_H] = {
    "................",
    "......bBBBBb....",
    "....bBBBBBBBBb..",
    "...bBBBBBBBBBBb.",
    "...BBBBBBBBbBBB.",
    "...BSSSBBBBSSSB.",
    "..sSSSSSSSSSSSs.",
    "..sSEeSSSSEeSSs.",
    "...SEESSSSEESS..",
    "...SSSSssSSSSS..",
    "....SSSMMSSSS...",
    "....WWSSSSSWW...",
    "...NWWWSSSWWWN..",
    "..NnNWWWZWWWnNN.",
    "..NNnNNNZNNNrnN.",
    "..NnNnNNZNNnNnN.",
    "..NNnNNNZNNNnNN.",
    "..SnNnNNZNNnNnS.",
    "....JJJJJJJJ....",
    "....JJJ..JJJ....",
    "....JJJ..JJJ....",
    "....jjj..jjj....",
    "...ffff..ffff...",
    "................",
};
static const char *const ART_BRO_UP[ART_H] = {
    ".S............S.",
    ".N....bBBBBb..N.",
    ".Nn.bBBBBBBBBnN.",
    "..NbBBBBBBBBBBN.",
    "..nBBBBBBBBbBBn.",
    "...BSSSBBBBSSSB.",
    "..sSSSSSSSSSSSs.",
    "..sSEeSSSSEeSSs.",
    "...SEESSSSEESS..",
    "...SSSSssSSSSS..",
    "....SSSMMSSSS...",
    "....WWSSSSSWW...",
    "...NWWWSSSWWWN..",
    "...NNWWWZWWWNN..",
    "...nNNNNZNNNrn..",
    "...NnNNNZNNNnN..",
    "...nNnNNZNNnNn..",
    "...NNNnNZNnNNN..",
    "....JJJJJJJJ....",
    "...JJJ....JJJ...",
    "..JJJ......JJJ..",
    "..jj........jj..",
    ".fff........fff.",
    "................",
};

static inline int32_t art_color(char c)
{
    switch (c) {
    case 'H': return 0xEAD39E;   /* светлые волосы */
    case 'h': return 0xC9A866;
    case 'B': return 0x9C7248;   /* русые волосы */
    case 'b': return 0x6B4A2C;
    case 'S': return 0xF7D5C2;   /* кожа */
    case 's': return 0xE3AE98;
    case 'E': return 0x2E3448;   /* глаза */
    case 'e': return 0xFFFFFF;
    case 'M': return 0xD9787E;   /* рот */
    case 'p': return 0xF0A8A8;   /* румянец */
    case 'T': return 0x1C1C22;   /* чёрный верх */
    case 't': return 0x4A4A58;   /* рукава-сеточка */
    case 'G': return 0xF0C040;   /* золотая цепочка */
    case 'N': return 0x1F2C52;   /* синий свитер */
    case 'n': return 0x34467A;   /* «косы» вязки */
    case 'W': return 0xF6F6F6;   /* воротник */
    case 'Z': return 0xA8AEB8;   /* молния */
    case 'r': return 0xD8303A;   /* значок */
    case 'J': return 0x3C5488;   /* джинсы */
    case 'j': return 0x2C3E68;
    case 'D': return 0x26262E;   /* тёмные брюки */
    case 'F': return 0x111114;   /* чёрная обувь */
    case 'f': return 0xEDEDED;   /* белые кеды */
    case 'C': return 0xE5383B;   /* плащ брата */
    case 'c': return 0xA4161A;
    case 'V': return 0xC04DE0;   /* плащ сестры */
    case 'v': return 0x7E2A9A;
    default:  return -1;         /* прозрачно */
    }
}

static inline lv_image_dsc_t *img_alloc(int w, int h)
{
    lv_image_dsc_t *d = lv_malloc_zeroed(sizeof(lv_image_dsc_t));
    lv_color32_t *px = lv_malloc_zeroed((size_t)w * h * sizeof(lv_color32_t));
    if (!d || !px) {
        lv_free(d);
        lv_free(px);
        return NULL;
    }
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_ARGB8888;
    d->header.w = w;
    d->header.h = h;
    d->header.stride = w * sizeof(lv_color32_t);
    d->data_size = (uint32_t)w * h * sizeof(lv_color32_t);
    d->data = (const uint8_t *)px;
    return d;
}

/* Рисунок aw×ah из строк: каждый символ — квадрат scale×scale, вокруг — белая
 * «наклейка»-обводка толщиной ol, чтобы герой читался на любом фоне. */
static inline lv_image_dsc_t *img_from_rows(const char *const *rows, int aw, int ah, int scale, int ol)
{
    int w = aw * scale + 2 * ol, h = ah * scale + 2 * ol;
    lv_image_dsc_t *d = img_alloc(w, h);
    if (!d) return NULL;
    lv_color32_t *px = (lv_color32_t *)d->data;
    for (int ay = 0; ay < ah; ay++) {
        for (int ax = 0; ax < aw; ax++) {
            int32_t c = art_color(rows[ay][ax]);
            if (c < 0) continue;
            lv_color32_t v = { .blue = c & 0xFF, .green = (c >> 8) & 0xFF, .red = (c >> 16) & 0xFF, .alpha = 255 };
            for (int dy = 0; dy < scale; dy++)
                for (int dx = 0; dx < scale; dx++)
                    px[(ol + ay * scale + dy) * w + ol + ax * scale + dx] = v;
        }
    }
    const lv_color32_t white = { .blue = 0xFF, .green = 0xFF, .red = 0xFF, .alpha = 254 };
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (px[y * w + x].alpha) continue;
            bool near = false;
            for (int dy = -ol; dy <= ol && !near; dy++) {
                for (int dx = -ol; dx <= ol && !near; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (dx * dx + dy * dy > ol * ol + 1 || xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    near = px[yy * w + xx].alpha == 255;
                }
            }
            if (near) px[y * w + x] = white;
        }
    }
    return d;
}

/* То же для обычных рисунков ART_W×ART_H */
static inline lv_image_dsc_t *img_from_art(const char *const *rows, int scale, int ol)
{
    return img_from_rows(rows, ART_W, ART_H, scale, ol);
}
