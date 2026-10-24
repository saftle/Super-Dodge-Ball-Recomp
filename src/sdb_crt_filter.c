/*
 * sdb_crt_filter.c - the CRT/composite presentation filter.
 *
 * VENDORED CODE. Provenance and licence: NOTICE.md. The original is
 * runner/src/crt_filter.c in NJH-1001's fork of nesrecomp (a546dfe), where
 * the RCRness CRT/composite presentation lives; that fork is PolyForm
 * Noncommercial 1.0.0, the same licence this project uses. Upstream
 * nesrecomp has no CRT filter, and the fork's copy sits in the legacy
 * function-level runner, which this project retired -- so it is ported here.
 *
 * MODIFIED BY SDB, in one place only: the replication scale is a parameter
 * instead of a hard-wired 3x, because the mask is also applied to a picture
 * another filter already scaled, and there it belongs at 1:1. Everything else
 * -- the composite bleed, the halation, the midtone lift, the JVC slot mask,
 * the beam reconstruction and the Gaussian -- is upstream's, unchanged.
 *
 * The filter's model, in upstream's words: a MiSTer-style JVC display preset
 * with a monochrome JVC 001 mask rather than an aperture grille, mild
 * horizontal composite bleed (green stays a little sharper, red and blue
 * bleed sideways), warm halation from bright neighbours, soft rounded pixel
 * envelopes, and a light Gaussian bloom. It reads a frame, never a guest
 * register: presentation only.
 */
#include "sdb_crt_filter.h"
#include <string.h>

static int clamp8(int v) {
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

static int channel(uint32_t p, int shift) {
    return (int)((p >> shift) & 0xFF);
}

static int luma(uint32_t p) {
    return (channel(p, 16) * 54 + channel(p, 8) * 183 +
            channel(p, 0) * 19) >> 8;
}

/* Gentle CRT-like midtone lift: brightens color without raising true black or
 * clipping highlights as aggressively as a linear gain. */
static int phosphor_pop(int v) {
    return clamp8(v + ((v * (255 - v)) >> 9));
}

/* Resample the artwork before drawing the phosphor mask. Applying the mask at
 * native width and then stretching 256 to 320 made some RGB cells 1.25 times
 * wider than others, producing visible low-frequency vertical beat bands. */
static uint32_t sample_scaled(const uint32_t *src, int source_width,
                              int presentation_width, int y, int x) {
    if (source_width == presentation_width)
        return src[y * source_width + x];

    int64_t numerator = (int64_t)x * (source_width - 1) * 256;
    int pos = presentation_width > 1
                  ? (int)(numerator / (presentation_width - 1))
                  : 0;
    int x0 = pos >> 8;
    int fraction = pos & 255;
    int x1 = x0 + 1 < source_width ? x0 + 1 : x0;
    uint32_t a = src[y * source_width + x0];
    uint32_t b = src[y * source_width + x1];
    int r = (channel(a, 16) * (256 - fraction) +
             channel(b, 16) * fraction) >> 8;
    int g = (channel(a, 8) * (256 - fraction) +
             channel(b, 8) * fraction) >> 8;
    int bl = (channel(a, 0) * (256 - fraction) +
              channel(b, 0) * fraction) >> 8;
    return 0xFF000000u | ((uint32_t)r << 16) |
           ((uint32_t)g << 8) | (uint32_t)bl;
}

void sdb_crt_filter_apply(const uint32_t *src, int source_width, int height,
                          int presentation_width, int scale,
                          uint32_t *dst, uint32_t *scratch) {
    if (!src || !dst || source_width <= 0 || presentation_width <= 0 ||
        height <= 0 || scale <= 0) return;
    const int out_width = presentation_width * scale;
    const int out_height = height * scale;

    /* 4:3 presentation resamples 256 columns to 320. The reconstructed beam
     * reads each center/neighbor pixel many times, so doing that interpolation
     * at every read dominated the entire frame on low-power CPUs. Cache the
     * presentation-width picture once in the beginning of scratch; the later
     * Gaussian pass can safely reuse/overwrite it after dst is complete. */
    const uint32_t *picture = src;
    if (source_width != presentation_width && scratch) {
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < presentation_width; x++) {
                scratch[y * presentation_width + x] =
                    sample_scaled(src, source_width, presentation_width, y, x);
            }
        }
        picture = scratch;
    }

    for (int y = 0; y < height; y++) {
        int yu = y > 0 ? y - 1 : y;
        int yd = y + 1 < height ? y + 1 : y;
        for (int x = 0; x < presentation_width; x++) {
            int xl = x > 0 ? x - 1 : x;
            int xr = x + 1 < presentation_width ? x + 1 : x;
            uint32_t c = picture[y * presentation_width + x];
            uint32_t l = picture[y * presentation_width + xl];
            uint32_t r = picture[y * presentation_width + xr];
            uint32_t u = picture[yu * presentation_width + x];
            uint32_t d = picture[yd * presentation_width + x];

            /* Mild composite bandwidth loss: green stays a little sharper,
             * while red/blue bleed horizontally. */
            int cr = (channel(c, 16) * 10 + channel(l, 16) * 3 +
                      channel(r, 16) * 3) >> 4;
            int cg = (channel(c, 8) * 12 + channel(l, 8) * 2 +
                      channel(r, 8) * 2) >> 4;
            int cb = (channel(c, 0) * 10 + channel(l, 0) * 3 +
                      channel(r, 0) * 3) >> 4;

            /* Bright pixels bloom into neighboring phosphor and the glass.
             * The warm weighting gives halation without a foggy full-frame blur. */
            int glow = (luma(l) + luma(r) + luma(u) + luma(d)) >> 2;
            cr = clamp8(cr + ((glow * 10) >> 8));
            cg = clamp8(cg + ((glow * 6) >> 8));
            cb = clamp8(cb + ((glow * 3) >> 8));
            cr = phosphor_pop(cr);
            cg = phosphor_pop(cg);
            cb = phosphor_pop(cb);

            for (int oy = 0; oy < scale; oy++) {
                /* MiSTer's JVC display preset uses a monochrome JVC 001 mask,
                 * not an aperture grille. Its 1440-line tile is a staggered
                 * 6x6 field of two-pixel-wide slots. Repeating that geometry
                 * across the output makes the physical mask span multiple
                 * picture pixels instead of lining up one RGB triad per pixel. */
                static const uint8_t jvc_slot_mask[6][6] = {
                    { 1, 1, 0, 1, 1, 0 },
                    { 1, 1, 0, 1, 1, 0 },
                    { 1, 1, 0, 0, 0, 0 },
                    { 1, 1, 0, 1, 1, 0 },
                    { 1, 1, 0, 1, 1, 0 },
                    { 0, 0, 0, 1, 1, 0 }
                };
                for (int ox = 0; ox < scale; ox++) {
                    /* Sample a little way toward adjacent picture pixels at
                     * cell edges, and farther toward the diagonal at corners.
                     * Flat colors stay flat, while isolated pixels acquire a
                     * rounded, softly blended silhouette independent of the
                     * grille pattern.
                     *
                     * SDB: at scale 1 there is no edge to sample toward, so
                     * the beam reconstruction is the centre pixel alone --
                     * which is right when another filter already rounded the
                     * picture's edges. At scale 3 this is upstream's code
                     * unchanged: the first and last sub-pixel take the
                     * neighbour, the middle one the centre. */
                    int edge_x = scale > 1 && (ox == 0 || ox == scale - 1);
                    int edge_y = scale > 1 && (oy == 0 || oy == scale - 1);
                    uint32_t h = c;
                    uint32_t v = c;
                    uint32_t diagonal = c;
                    int hw = 0;
                    int vw = 0;
                    int dw = 0;
                    if (edge_x) {
                        h = (ox == 0) ? l : r;
                        hw = 32;
                    }
                    if (edge_y) {
                        v = (oy == 0) ? u : d;
                        vw = 32;
                    }
                    if (edge_x && edge_y) {
                        int diagonal_y = oy == 0 ? yu : yd;
                        int diagonal_x = ox == 0 ? xl : xr;
                        diagonal = picture[diagonal_y * presentation_width +
                                           diagonal_x];
                        dw = 20;
                    }
                    int cw = 256 - hw - vw - dw;
                    int shaped_r = (cr * cw + channel(h, 16) * hw +
                                    channel(v, 16) * vw +
                                    channel(diagonal, 16) * dw) >> 8;
                    int shaped_g = (cg * cw + channel(h, 8) * hw +
                                    channel(v, 8) * vw +
                                    channel(diagonal, 8) * dw) >> 8;
                    int shaped_b = (cb * cw + channel(h, 0) * hw +
                                    channel(v, 0) * vw +
                                    channel(diagonal, 0) * dw) >> 8;

                    /* JVC 001's bright cells are 100%; its dim cells are 75%.
                     * Applying one neutral multiplier to all channels preserves
                     * color balance and leaves chromatic softness to the beam
                     * reconstruction rather than the grille. */
                    int out_x = x * scale + ox;
                    int out_y = y * scale + oy;
                    int mask = jvc_slot_mask[out_y % 6][out_x % 6] ? 256 : 192;
                    int rr = clamp8((shaped_r * mask) >> 8);
                    int gg = clamp8((shaped_g * mask) >> 8);
                    int bb = clamp8((shaped_b * mask) >> 8);
                    dst[(size_t)out_y * out_width + out_x] =
                        0xFF000000u | ((uint32_t)rr << 16) |
                        ((uint32_t)gg << 8) | (uint32_t)bb;
                }
            }
        }
    }

    if (!scratch) return;

    /* A light 3x3 Gaussian softens the reconstructed pixel edges and rounds
     * phosphor corners. A small additive luma term retains the glassy glow
     * without turning the whole image foggy. */
    for (int y = 0; y < out_height; y++) {
        int yu = y > 0 ? y - 1 : y;
        int yd = y + 1 < out_height ? y + 1 : y;
        for (int x = 0; x < out_width; x++) {
            int xl = x > 0 ? x - 1 : x;
            int xr = x + 1 < out_width ? x + 1 : x;
            uint32_t c = dst[(size_t)y * out_width + x];
            uint32_t l = dst[(size_t)y * out_width + xl];
            uint32_t r = dst[(size_t)y * out_width + xr];
            uint32_t u = dst[(size_t)yu * out_width + x];
            uint32_t d = dst[(size_t)yd * out_width + x];
            uint32_t ul = dst[(size_t)yu * out_width + xl];
            uint32_t ur = dst[(size_t)yu * out_width + xr];
            uint32_t dl = dst[(size_t)yd * out_width + xl];
            uint32_t dr = dst[(size_t)yd * out_width + xr];
            int br = (channel(l, 16) + channel(r, 16) +
                      channel(u, 16) + channel(d, 16)) >> 2;
            int bg = (channel(l, 8) + channel(r, 8) +
                      channel(u, 8) + channel(d, 8)) >> 2;
            int bb = (channel(l, 0) + channel(r, 0) +
                      channel(u, 0) + channel(d, 0)) >> 2;
            int dr8 = (channel(ul, 16) + channel(ur, 16) +
                       channel(dl, 16) + channel(dr, 16)) >> 2;
            int dg8 = (channel(ul, 8) + channel(ur, 8) +
                       channel(dl, 8) + channel(dr, 8)) >> 2;
            int db8 = (channel(ul, 0) + channel(ur, 0) +
                       channel(dl, 0) + channel(dr, 0)) >> 2;
            int bloom_luma = (br * 54 + bg * 183 + bb * 19) >> 8;
            int rr = clamp8((channel(c, 16) * 218 + br * 28 + dr8 * 10 +
                             bloom_luma * 4) >> 8);
            int gg = clamp8((channel(c, 8) * 218 + bg * 28 + dg8 * 10 +
                             bloom_luma * 4) >> 8);
            int bl = clamp8((channel(c, 0) * 218 + bb * 28 + db8 * 10 +
                             bloom_luma * 4) >> 8);
            scratch[(size_t)y * out_width + x] = 0xFF000000u |
                ((uint32_t)rr << 16) | ((uint32_t)gg << 8) | (uint32_t)bl;
        }
    }
    memcpy(dst, scratch, (size_t)out_width * out_height * sizeof(uint32_t));
}
