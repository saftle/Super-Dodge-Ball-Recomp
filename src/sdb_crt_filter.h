/*
 * sdb_crt_filter.h - the CRT/composite presentation filter.
 *
 * VENDORED CODE, with one modification. Provenance and licence: NOTICE.md.
 * The original is runner/src/crt_filter.c in NJH-1001's fork of nesrecomp
 * (a546dfe), which is where the RCRness CRT/composite presentation lives; that
 * fork is PolyForm Noncommercial 1.0.0, the same licence this project uses.
 * Upstream nesrecomp has no CRT filter at all, and the fork's copy sits in the
 * legacy function-level runner, which this project retired -- so the filter is
 * ported here rather than shared.
 *
 * MODIFIED BY SDB: the replication scale is a parameter. Upstream hard-wired
 * 3x, because there the mask is the only thing that scales the picture. Here
 * the mask is also applied to a picture ANOTHER filter already scaled (the
 * pixel-art scaler), and there the mask belongs at 1:1 -- at 3x on top of a
 * 3x picture the whole frame would come out nine times too big.
 */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Host-only CRT/composite presentation filter. The source framebuffer is
 * never modified. It is resampled to presentation_width before the phosphor
 * mask is applied, so aspect correction cannot unevenly stretch RGB cells.
 *
 *   src            the picture, source_width x height, ARGB8888
 *   presentation_width  the width the mask is drawn over. Equal to
 *                   source_width for no resampling; a different value
 *                   stretches the picture evenly first.
 *   scale          output pixels per presentation pixel (1, 2 or 3). The
 *                   JVC slot mask spans a 6x6 block of output pixels, so at
 *                   scale 3 one mask cell covers two picture pixels.
 *   dst, scratch   each hold (presentation_width * scale) * (height * scale)
 *                   ARGB pixels. The source framebuffer is not modified.
 */
void sdb_crt_filter_apply(const uint32_t *src, int source_width, int height,
                          int presentation_width, int scale,
                          uint32_t *dst, uint32_t *scratch);

#ifdef __cplusplus
}
#endif
