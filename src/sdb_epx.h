/*
 * sdb_epx.h - a pixel-art scaler for the presented picture.
 *
 * EPX ("Eric's Pixel Expansion", Eric Johnston, LucasArts, ~1992), in the
 * rule-table form Wikipedia's "Pixel-art scaling algorithms" article
 * publishes as EPX / Scale2x / AdvMAME2x, with the 3x rule table from the
 * same article (Scale3x / AdvMAME3x) and 4x as EPX applied twice, which that
 * article states outright.
 *
 * WHY IT IS WRITTEN HERE AND NOT VENDORED. Every implementation of xBRZ --
 * the family this was originally asked for -- is GPL (the SourceForge xBRZ
 * project and atheros/xbrzscale are GPL-3.0; libretro's and RetroArch's are
 * GPL-2), and this project is PolyForm Noncommercial, which GPL and PolyForm
 * cannot be combined under. The same is true of Aseprite, the reference home
 * of EPX. So the rules are implemented here from the published tables, the
 * way the Game Genie decoder in sdb_cheats.c is implemented from the
 * published scheme rather than from libretro's copy of it.
 *
 * The rules never invent a colour: every output pixel is one of the source's.
 */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Scale an ARGB8888 picture by an integer factor (2, 3 or 4).
 *
 *   src    the picture, w x h. Never modified.
 *   dst    (w*factor) x (h*factor) pixels.
 *   scratch (w*factor/2) x (h*factor/2) pixels; only the 4x path uses it
 *          (4x is EPX applied twice, so it needs an intermediate), and it may
 *          be NULL for factors 2 and 3.
 *
 * Returns 0 for an unsupported factor, in which case dst is untouched. */
int sdb_epx_scale(const uint32_t *src, int w, int h, int factor,
                  uint32_t *dst, uint32_t *scratch);

#ifdef __cplusplus
}
#endif
