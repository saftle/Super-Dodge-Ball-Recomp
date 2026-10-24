/*
 * sdb_xbr.h - xBR pixel-art scalers for the presented picture.
 *
 * Two levels of Hyllian's xBR: level 2 (xbr-lv2.glsl) and level 3
 * (xbr-lv3.glsl), ported to CPU C at 2x, 3x or 4x. See sdb_xbr.c for the
 * provenance and the port's deviations.
 */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Levels the port implements. */
#define SDB_XBR_LEVEL_2 2
#define SDB_XBR_LEVEL_3 3

/* Scale an ARGB8888 picture with xBR.
 *
 *   src     the picture, w x h. Never modified.
 *   dst     (w*factor) x (h*factor) pixels.
 *   level   SDB_XBR_LEVEL_2 or SDB_XBR_LEVEL_3.
 *   factor  2, 3 or 4.
 *
 * Returns 0 when it refuses (a bad argument, an unknown level or a factor
 * outside 2..4), in which case dst is untouched. */
int sdb_xbr_scale(const uint32_t *src, int w, int h, uint32_t *dst, int level,
                  int factor);

#ifdef __cplusplus
}
#endif
