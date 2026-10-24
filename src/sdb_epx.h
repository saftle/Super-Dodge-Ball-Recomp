/*
 * sdb_epx.h - the EPX 3x pixel-art scaler for the presented picture.
 *
 * EPX ("Eric's Pixel Expansion", Eric Johnston, LucasArts, ~1992), in the
 * rule-table form Wikipedia's "Pixel-art scaling algorithms" article
 * publishes as Scale3x / AdvMAME3x. The 2x table (Scale2x / AdvMAME2x) is
 * published there too and 4x is EPX applied twice, which the same article
 * states; neither is implemented, because the upscaler is fixed at 3x.
 *
 * WHY IT IS WRITTEN HERE AND NOT VENDORED. The family this was originally
 * asked for was xBRZ, whose implementations are GPL (the SourceForge xBRZ
 * project and atheros/xbrzscale are GPL-3.0; libretro's and RetroArch's are
 * GPL-2), and this project is PolyForm Noncommercial, which GPL and
 * PolyForm cannot be combined under. The same is true of Aseprite, the
 * reference home of EPX. So the rules are implemented here from the
 * published tables, the way the Game Genie decoder in sdb_cheats.c is
 * implemented from the published scheme rather than from libretro's copy of
 * it. (xBR itself -- the algorithm behind xBRZ -- has a separate, MIT
 * implementation and lives in sdb_xbr.c beside this.)
 *
 * The rules never invent a colour: every output pixel is one of the source's.
 * xBR does blend, which is one of the ways the two differ.
 */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Scale an ARGB8888 picture 3x.
 *
 *   src  the picture, w x h. Never modified.
 *   dst  (w*3) x (h*3) pixels.
 *
 * Returns 0 when it refuses (a bad argument), in which case dst is untouched. */
int sdb_epx_scale(const uint32_t *src, int w, int h, uint32_t *dst);

#ifdef __cplusplus
}
#endif
