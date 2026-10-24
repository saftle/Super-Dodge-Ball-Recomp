/*
 * sdb_mmpx.c - the MMPX 2x pixel-art scaler for the presented picture.
 *
 * PROVENANCE AND LICENCE. MMPX is Morgan McGuire and Mara Gagiu's "MMPX
 * Style-Preserving Pixel Art Magnification", Journal of Computer Graphics
 * Techniques 10(2), 2021, <https://casual-effects.com/research/
 * McGuire2021PixelArt/>. The authors publish the complete rule set in the
 * paper and a reference implementation in C under the MIT licence. The
 * copyright notice and permission notice below are kept verbatim, as MIT
 * requires. NOTICE.md records the same.
 *
 *   Copyright 2020 Morgan McGuire & Mara Gagiu.
 *   Available under the MIT license.
 *   https://casual-effects.com/research/McGuire2021PixelArt/index.html
 *
 *   Permission is hereby granted, free of charge, to any person obtaining a
 *   copy of this software and associated documentation files (the
 *   "Software"), to deal in the Software without restriction, including
 *   without limitation the rights to use, copy, modify, merge, publish,
 *   distribute, sublicense, and/or sell copies of the Software, and to permit
 *   persons to whom the Software is furnished to do so, subject to the
 *   following conditions:
 *
 *   The above copyright notice and this permission notice shall be included
 *   in all copies or substantial portions of the Software.
 *
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 *   OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 *   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 *   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 *   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 *   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 *   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * WHAT THIS IS, IN ONE PARAGRAPH. Each source pixel E becomes four output
 * pixels J K / L M. Every one starts as E; a set of rules then replaces
 * some of them with a neighbour, so the picture's palette is preserved
 * exactly -- no blend ever appears, which is the difference between this and
 * xBR in sdb_xbr.c. The rules read a 3x3 core and, when they need it, a ring
 * out to three pixels. They come in three families: 1:1 slope rules (a
 * diagonal edge through the pixel), intersection rules (a line meeting a
 * corner), and 2:1 slope rules (a two-pixel run meeting a one-pixel one).
 * The 2:1 family is luma-aware, which is what lets MMPX follow a line drawn
 * in a colour close to its background instead of erasing it.
 *
 *       P            P  is (x, y-2)     P2 is (x, y-3)
 *   A   B   C        Q  is (x-2, y)     Q2 is (x-3, y)
 * Q D   E   F R      R  is (x+2, y)     R2 is (x+3, y)
 *   G   H   I        S  is (x, y+2)     S2 is (x, y+3)
 *       S            the rest are the ring cells at +/-2 diagonals.
 *
 * The rule table, in the paper's own ordering. `all_eqN(p, a..)` means p
 * equals every listed cell, `any_eqN` that it equals at least one,
 * `none_eqN` that it equals none, and `luma(a)` is the alphaless brightness
 * the 2:1 rules compare. Nothing here is rounded, thresholded or
 * interpolated: every test is an exact colour comparison or a luma
 * comparison of the same kind.
 *
 *   1:1 slope
 *     D==B && D!=H && D!=F && (El>=Dl || E==A) && any(E,A,C,G)
 *        && (El<Dl || A!=D || E!=P || E!=Q)                          -> J=D
 *     B==F && B!=D && B!=H && (El>=Bl || E==C) && any(E,A,C,I)
 *        && (El<Bl || C!=B || E!=P || E!=R)                          -> K=B
 *     H==D && H!=F && H!=B && (El>=Hl || E==G) && any(E,A,G,I)
 *        && (El<Hl || G!=H || E!=S || E!=Q)                          -> L=H
 *     F==H && F!=B && F!=D && (El>=Fl || E==I) && any(E,C,G,I)
 *        && (El<Fl || I!=H || E!=R || E!=S)                          -> M=F
 *
 *   intersection
 *     E!=F && all(E,C,I,D,Q) && all(F,B,H) && F!=src(x+3,y)     -> K=M=F
 *     E!=D && all(E,A,G,F,R) && all(D,B,H) && D!=src(x-3,y)     -> J=L=D
 *     E!=H && all(E,G,I,B,P) && all(H,D,F) && H!=src(x,y+3)     -> L=M=H
 *     E!=B && all(E,A,C,H,S) && all(B,D,F) && B!=src(x,y-3)     -> J=K=B
 *     Bl<El && all(E,G,H,I,S) && none(E,A,D,C,F)                -> J=K=B
 *     Hl<El && all(E,A,B,C,P) && none(E,D,G,I,F)                -> L=M=H
 *     Fl<El && all(E,A,D,G,Q) && none(E,B,C,I,H)                -> K=M=F
 *     Dl<El && all(E,C,F,I,R) && none(E,B,A,G,H)                -> J=L=D
 *
 *   2:1 slope, horizontal pair (H != B)
 *     H!=A && H!=E && H!=C
 *       && all(H,G,F,R)     && none(H,D,src(x+2,y-1))           -> L=M
 *       && all(H,I,D,Q)     && none(H,F,src(x-2,y-1))           -> M=L
 *     B!=I && B!=G && B!=E
 *       && all(B,A,F,R)     && none(B,D,src(x+2,y+1))           -> J=K
 *       && all(B,C,D,Q)     && none(B,F,src(x-2,y+1))           -> K=J
 *
 *   2:1 slope, vertical pair (F != D)
 *     D!=I && D!=E && D!=C
 *       && all(D,A,H,S)     && none(D,B,src(x+1,y+2))           -> J=L
 *       && all(D,G,B,P)     && none(D,H,src(x+1,y-2))           -> L=J
 *     F!=E && F!=A && F!=G
 *       && all(F,C,H,S)     && none(F,B,src(x-1,y+2))           -> K=M
 *       && all(F,I,B,P)     && none(F,H,src(x-1,y-2))           -> M=K
 *
 * WHAT THE PORT CHANGES, exhaustively:
 *
 *   1. 2x only, and no factor argument. The paper defines one output pixel
 *      per quadrant; there is no XBR_SCALE-style factor anywhere in the
 *      rule set to raise, so a second application is a different filter
 *      (MMPX over an MMPX picture), not a 4x MMPX. sdb_mmpx_scale() has no
 *      factor parameter for that reason.
 *   2. Sampling past the picture clamps to the nearest pixel, both ends.
 *      This is a deviation from the authors' C reference in one direction
 *      only: its `clamp` helper's upper-bound branch tests `min > max`,
 *      which is constant false, so its right and bottom ring cells
 *      (src(x+3,y) at the last three columns, src(x,y+3) at the last two
 *      rows) read past the end of the buffer. Clamping both ends is what
 *      the paper's border rule says and what the reference intended.
 *      Verified against the reference on the picture's interior, where the
 *      two are identical, rather than at its edges, where they cannot be.
 *   3. Neighbourhood retrieval. The reference carries the 3x3 and ring
 *      cells along each row as it scans. This port fetches per pixel. The
 *      results are identical by construction (the cells fetched are the
 *      same cells) and it removes a class of error the reference's own
 *      shift-by-one at the row end is careful about. MMPX is cheap enough
 *      that the reuse is not worth the state -- see the cost table in
 *      docs/research.md section 38.2.
 *   4. The all-neighbours-equal guard is kept as a fast path: when E and its
 *      eight neighbours are one colour no rule can fire, because every rule
 *      is gated on an inequality with one of them, and J K L M are already
 *      E. It is the paper's own default, not an approximation.
 *   5. Colours are ARGB8888 and every comparison is on the whole word, as in
 *      the reference, so two pixels that differ only in alpha are not
 *      equal. The presented picture is fully opaque (alpha 0xFF) throughout,
 *      so luma()'s alpha term is the identity on it; the formula is kept
 *      general because it is the paper's.
 *
 * PRESENTATION ONLY: nothing here touches the guest. It runs on the picture
 * the rest of the present chain produced.
 */
#include "sdb_mmpx.h"

#include <stddef.h>

/* The picture's brightness, as the paper defines it: the three channels
 * summed, plus one, weighted by (256 - alpha). On an opaque picture (every
 * pixel this project presents) the weight is 1.
 *
 * Only the ORDER of two luminances matters to the rules, so the +1 and the
 * alpha weight change no decision on a fully opaque picture; they are kept
 * because they are the published measure and because a future caller with
 * translucent pixels would need them. */
static uint32_t luma(uint32_t c)
{
    const uint32_t alpha = (c & 0xFF000000u) >> 24;
    const uint32_t rgb = ((c >> 16) & 0xFFu) + ((c >> 8) & 0xFFu) + (c & 0xFFu) + 1u;
    return rgb * (256u - alpha);
}

static int all_eq2(uint32_t p, uint32_t a, uint32_t b)
{
    return ((p ^ a) | (p ^ b)) == 0;
}

static int all_eq3(uint32_t p, uint32_t a, uint32_t b, uint32_t c)
{
    return ((p ^ a) | (p ^ b) | (p ^ c)) == 0;
}

static int all_eq4(uint32_t p, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    return ((p ^ a) | (p ^ b) | (p ^ c) | (p ^ d)) == 0;
}

static int any_eq3(uint32_t p, uint32_t a, uint32_t b, uint32_t c)
{
    return p == a || p == b || p == c;
}

static int none_eq2(uint32_t p, uint32_t a, uint32_t b)
{
    return p != a && p != b;
}

static int none_eq4(uint32_t p, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    return p != a && p != b && p != c && p != d;
}

/* A pixel, with a neighbour outside the picture clamped to the nearest one. */
static uint32_t at(const uint32_t *src, int w, int h, int x, int y)
{
    if (x < 0) x = 0;
    else if (x >= w) x = w - 1;
    if (y < 0) y = 0;
    else if (y >= h) y = h - 1;
    return src[(size_t)y * w + x];
}

/* Fetch a cell of E's neighbourhood by offset. The rule table above is
 * written in offsets, so the code that transcribes it is too. */
#define NBR(dx, dy) at(src, w, h, x + (dx), y + (dy))

int sdb_mmpx_scale(const uint32_t *src, int w, int h, uint32_t *dst)
{
    if (!src || !dst || w <= 0 || h <= 0) return 0;

    const int ow = w * SDB_MMPX_FACTOR;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint32_t A = NBR(-1, -1), B = NBR(0, -1), C = NBR(1, -1);
            const uint32_t D = NBR(-1, 0),  E = NBR(0, 0),  F = NBR(1, 0);
            const uint32_t G = NBR(-1, 1),  H = NBR(0, 1),  I = NBR(1, 1);

            uint32_t J = E, K = E, L = E, M = E;

            /* No rule can fire when the whole 3x3 is one colour: every one
             * is gated on an inequality with E or with a cell already
             * proven equal to it. J K L M are E already. */
            if (((A ^ E) | (B ^ E) | (C ^ E) | (D ^ E) | (F ^ E) |
                 (G ^ E) | (H ^ E) | (I ^ E)) != 0) {
                const uint32_t P2 = NBR(0, -2), S2 = NBR(0, 2);
                const uint32_t Q2 = NBR(-2, 0), R2 = NBR(2, 0);

                const uint32_t Bl = luma(B), Dl = luma(D), El = luma(E);
                const uint32_t Fl = luma(F), Hl = luma(H);

                /* 1:1 slope rules. */
                if (D == B && D != H && D != F && (El >= Dl || E == A) &&
                    any_eq3(E, A, C, G) &&
                    (El < Dl || A != D || E != P2 || E != Q2))
                    J = D;
                if (B == F && B != D && B != H && (El >= Bl || E == C) &&
                    any_eq3(E, A, C, I) &&
                    (El < Bl || C != B || E != P2 || E != R2))
                    K = B;
                if (H == D && H != F && H != B && (El >= Hl || E == G) &&
                    any_eq3(E, A, G, I) &&
                    (El < Hl || G != H || E != S2 || E != Q2))
                    L = H;
                if (F == H && F != B && F != D && (El >= Fl || E == I) &&
                    any_eq3(E, C, G, I) &&
                    (El < Fl || I != H || E != R2 || E != S2))
                    M = F;

                /* Intersection rules. */
                if (E != F && all_eq4(E, C, I, D, Q2) && all_eq2(F, B, H) &&
                    F != NBR(3, 0))
                    K = M = F;
                if (E != D && all_eq4(E, A, G, F, R2) && all_eq2(D, B, H) &&
                    D != NBR(-3, 0))
                    J = L = D;
                if (E != H && all_eq4(E, G, I, B, P2) && all_eq2(H, D, F) &&
                    H != NBR(0, 3))
                    L = M = H;
                if (E != B && all_eq4(E, A, C, H, S2) && all_eq2(B, D, F) &&
                    B != NBR(0, -3))
                    J = K = B;
                if (Bl < El && all_eq4(E, G, H, I, S2) &&
                    none_eq4(E, A, D, C, F))
                    J = K = B;
                if (Hl < El && all_eq4(E, A, B, C, P2) &&
                    none_eq4(E, D, G, I, F))
                    L = M = H;
                if (Fl < El && all_eq4(E, A, D, G, Q2) &&
                    none_eq4(E, B, C, I, H))
                    K = M = F;
                if (Dl < El && all_eq4(E, C, F, I, R2) &&
                    none_eq4(E, B, A, G, H))
                    J = L = D;

                /* 2:1 slope rules, the pair across the top and bottom. */
                if (H != B) {
                    if (H != A && H != E && H != C) {
                        if (all_eq3(H, G, F, R2) &&
                            none_eq2(H, D, NBR(2, -1)))
                            L = M;
                        if (all_eq3(H, I, D, Q2) &&
                            none_eq2(H, F, NBR(-2, -1)))
                            M = L;
                    }
                    if (B != I && B != G && B != E) {
                        if (all_eq3(B, A, F, R2) &&
                            none_eq2(B, D, NBR(2, 1)))
                            J = K;
                        if (all_eq3(B, C, D, Q2) &&
                            none_eq2(B, F, NBR(-2, 1)))
                            K = J;
                    }
                }

                /* 2:1 slope rules, the pair across the left and right. */
                if (F != D) {
                    if (D != I && D != E && D != C) {
                        if (all_eq3(D, A, H, S2) &&
                            none_eq2(D, B, NBR(1, 2)))
                            J = L;
                        if (all_eq3(D, G, B, P2) &&
                            none_eq2(D, H, NBR(1, -2)))
                            L = J;
                    }
                    if (F != E && F != A && F != G) {
                        if (all_eq3(F, C, H, S2) &&
                            none_eq2(F, B, NBR(-1, 2)))
                            K = M;
                        if (all_eq3(F, I, B, P2) &&
                            none_eq2(F, H, NBR(-1, -2)))
                            M = K;
                    }
                }
            }

            uint32_t *d = &dst[(size_t)(y * SDB_MMPX_FACTOR) * ow +
                               x * SDB_MMPX_FACTOR];
            d[0] = J;
            d[1] = K;
            d[ow] = L;
            d[ow + 1] = M;
        }
    }
    return 1;
}

#undef NBR
