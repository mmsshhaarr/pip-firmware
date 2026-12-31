/* Собрано tools/icons/sprites.py --pack — руками не править */
#pragma once
#include <stdint.h>
enum { SPR_B_CHEF0, SPR_B_CHEF1, SPR_B_CHEF2, SPR_B_CHEF3, SPR_B_GYM0, SPR_B_GYM1, SPR_B_GYM2, SPR_B_GYM3, SPR_B_SNOW0, SPR_B_SNOW1, SPR_B_SNOW2, SPR_B_SNOW3, SPR_BARREL, SPR_H_BRO0, SPR_H_BRO1, SPR_H_BRO2, SPR_H_BRO3, SPR_H_SIS0, SPR_H_SIS1, SPR_H_SIS2, SPR_H_SIS3, SPR_SOLDIER0, SPR_SOLDIER1, SPR_SOLDIER2, SPR_SOLDIER3, SPR_W_LASER, SPR_W_MINI, SPR_W_ROCKET, SPR_W_SHOT, SPR_Z_ARM0, SPR_Z_ARM1, SPR_Z_ARM2, SPR_Z_ARM3, SPR_Z_FAT0, SPR_Z_FAT1, SPR_Z_FAT2, SPR_Z_FAT3, SPR_Z_RUN0, SPR_Z_RUN1, SPR_Z_RUN2, SPR_Z_RUN3, SPR_Z_WALK0, SPR_Z_WALK1, SPR_Z_WALK2, SPR_Z_WALK3, SPR_COUNT };
typedef struct { uint32_t at; uint8_t w, h, ox; } spr_t;      /* где в общем куске, размер, середина низа */
#define SPR_RAW 306594
#define SPR_ZIP 102870
extern const spr_t spr_bridge[SPR_COUNT];
extern const uint32_t spr_bridge_pal[], spr_bridge_zip[];       /* палитра RGB565 (0 — прозрачный) и сжатые пиксели */
