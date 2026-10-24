/*
 * sdb_mmpx.h - the MMPX 2x pixel-art scaler for the presented picture.
 *
 * MMPX is Morgan McGuire and Mara Gagiu's "MMPX Style-Preserving Pixel Art
 * Magnification" (JCGT 10(2), 2021, <https://casual-effects.com/research/
 * McGuire2021PixelArt/>). It is defined at **2x only**: the paper presents
 * one magnified pixel for each source pixel's four quadrants, and unlike
 * xBR there is no factor in any of its rules to raise. So this scaler has
 * no `scale` argument at all, and a factor the player picked for it is
 * refused the way EPX's 3x is.
 *
 * Unlike EPX, MMPX reads a wider neighbourhood (a 3x3 core plus a ring out
 * to three pixels away) and its rules are *luma-aware*, so it can tell a
 * flat run of one colour from a one-pixel-wide line drawn in it. It still
 * never invents a colour: every output pixel is one of the source's, which
 * is the "style-preserving" half of the paper's claim and the reason it is
 * offered beside xBR rather than as a quality level of it.
 *
 * See sdb_mmpx.c for the algorithm's rule table, its provenance and licence
 * (MIT, the paper's own), and the deviations from the authors' C reference.
 */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The only factor MMPX defines. */
#define SDB_MMPX_FACTOR 2

/* Scale an ARGB8888 picture 2x.
 *
 *   src  the picture, w x h. Never modified.
 *   dst  (w*2) x (h*2) pixels.
 *
 * Returns 0 when it refuses (a bad argument), in which case dst is untouched. */
int sdb_mmpx_scale(const uint32_t *src, int w, int h, uint32_t *dst);

#ifdef __cplusplus
}
#endif
