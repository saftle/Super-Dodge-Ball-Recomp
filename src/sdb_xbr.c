/*
 * sdb_xbr.c - xBR pixel-art scalers, ported to CPU C at 2x, 3x or 4x.
 *
 * PROVENANCE AND LICENCE. This is a transcription of Hyllian's xBR shaders
 * (xbr-lv2.glsl and xbr-lv3.glsl) as published in libretro/glsl-shaders,
 * <https://github.com/libretro/glsl-shaders/tree/master/xbr/shaders>, which
 * are MIT-licensed. The copyright notice and permission notice below are
 * kept verbatim, as MIT requires. NOTICE.md records the same.
 *
 *   Hyllian's xBR-lv2 / xBR-lv3 Shader
 *
 *   Copyright (C) 2011-2016 Hyllian - sergiogdb@gmail.com
 *
 *   Permission is hereby granted, free of charge, to any person obtaining a copy
 *   of this software and associated documentation files (the "Software"), to deal
 *   in the Software without restriction, including without limitation the rights
 *   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 *   copies of the Software, and to permit persons to whom the Software is
 *   furnished to do so, subject to the following conditions:
 *
 *   The above copyright notice and this permission notice shall be included in
 *   all copies or substantial portions of the Software.
 *
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 *   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 *   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 *   THE SOFTWARE.
 *
 *   Incorporates some of the ideas from SABR shader. Thanks to Joshua Street.
 *
 * WHAT THE PORT CHANGES, exhaustively:
 *
 *   1. Scale. The shaders are written for an arbitrary factor; xbr-lv2.glsl
 *      fixes XBR_SCALE 3.0 and xbr-lv3.glsl hardcodes 3x-looking geometry,
 *      but every use of the factor is in the sub-pixel position
 *      fract(texCoord * TextureSize) and, at level 2, in delta = 1/XBR_SCALE.
 *      This port takes the factor as a parameter (2, 3 or 4) and derives both
 *      of those from it, exactly as raising XBR_SCALE in the shader would.
 *      The sub-pixel position for output pixel ox of a factor-f picture is
 *      ((ox % f) + 0.5) / f -- the fragment centre, not the corner -- and
 *      that is what is computed here.
 *   2. Sampler edges. The shaders sample a texture; this port clamps a
 *      neighbour outside the picture to the nearest pixel, which is the
 *      ClampToEdge behaviour libretro gives its samplers.
 *   3. Uniform blocks. A source pixel whose 3x3 neighbourhood is one colour
 *      produces that colour f*f times over in both shaders (irlv0 multiplies
 *      notEqual(e, f) by notEqual(e, h), and both are zero, so every mask and
 *      every mix weight is zero), so such a pixel takes a fast path. It is an
 *      identity, not an approximation.
 *   3b. Pixels with no edge restriction at all get the same treatment: when
 *      every lane of the level-2 edr/edri masks, or of the level-3 edr mask,
 *      is zero, every mix weight the sub-pixel loop could produce is zero and
 *      the block is E f*f times over. Again the shader's own answer, and
 *      again checked rather than assumed.
 *   4. Shared work. Level 2's shader evaluates its masks once per FRAGMENT;
 *      this port evaluates them once per SOURCE PIXEL and then only the
 *      fx/fy-dependent interpolation per sub-pixel. The masks do not read
 *      fx/fy, and every operation on them is unchanged and in the same
 *      order, so the results are bit-identical to doing it f*f times.
 *   5. Level 3's `pix1`/`pix2` are left UNINITIALISED when no `nc` lane is
 *      true, which GLSL makes undefined. This port defines that case as the
 *      source pixel (blend 0), which is also what level 2 produces there.
 *   6. Default parameters. Level 2: XBR_EQ_THRESHOLD 15, CORNER_C (which is
 *      the #else branch), SMOOTH_TIPS. Level 3: XBR_EQ_THRESHOLD 10,
 *      XBR_EQ_THRESHOLD2 2, XBR_LV2_COEFFICIENT 2, corner_type 3. These are
 *      the shaders' own compiled defaults with no parameter uniforms set.
 *   7. Colours are ARGB8888, 8 bits per channel, and are mixed as 0..1
 *      floats exactly as the shader mixes them; the output is rounded back
 *      to 8 bits. The shader works on the render target's float colours and
 *      leaves rounding to the display; an 8-bit target rounds the same way.
 *
 * The luma weights are the shaders' own: level 2 writes them out as
 * rgbw = (14.352, 28.176, 5.472), level 3 computes XBR_Y_WEIGHT * yuv[0] =
 * 48 * (0.299, 0.587, 0.114), which is the same vector.
 *
 * PRESENTATION ONLY: nothing here touches the guest. It runs on the picture
 * the rest of the present chain produced.
 */
#include "sdb_xbr.h"

#include <math.h>
#include <stddef.h>

/* ---- vector helpers --------------------------------------------------- */

typedef struct { float r, g, b; } rgb;

/* A GLSL vec4, which the shaders use as four independent candidates -- one
 * per diagonal orientation -- rather than as geometric lanes. */
typedef struct { float v[4]; } v4;

static v4 v4mk(float x, float y, float z, float w)
{
    v4 r;
    r.v[0] = x;
    r.v[1] = y;
    r.v[2] = z;
    r.v[3] = w;
    return r;
}

static v4 v4splat(float x)
{
    return v4mk(x, x, x, x);
}

static v4 v4add(v4 a, v4 b)
{
    return v4mk(a.v[0] + b.v[0], a.v[1] + b.v[1],
                a.v[2] + b.v[2], a.v[3] + b.v[3]);
}

static v4 v4sub(v4 a, v4 b)
{
    return v4mk(a.v[0] - b.v[0], a.v[1] - b.v[1],
                a.v[2] - b.v[2], a.v[3] - b.v[3]);
}

static v4 v4mul(v4 a, v4 b)
{
    return v4mk(a.v[0] * b.v[0], a.v[1] * b.v[1],
                a.v[2] * b.v[2], a.v[3] * b.v[3]);
}

static v4 v4muls(v4 a, float s)
{
    return v4mk(a.v[0] * s, a.v[1] * s, a.v[2] * s, a.v[3] * s);
}

static v4 v4div(v4 a, v4 b)
{
    return v4mk(a.v[0] / b.v[0], a.v[1] / b.v[1],
                a.v[2] / b.v[2], a.v[3] / b.v[3]);
}

/* df(A, B) -- the componentwise distance. */
static v4 v4df(v4 a, v4 b)
{
    return v4mk(fabsf(a.v[0] - b.v[0]), fabsf(a.v[1] - b.v[1]),
                fabsf(a.v[2] - b.v[2]), fabsf(a.v[3] - b.v[3]));
}

static v4 v4max(v4 a, v4 b)
{
    return v4mk(a.v[0] > b.v[0] ? a.v[0] : b.v[0],
                a.v[1] > b.v[1] ? a.v[1] : b.v[1],
                a.v[2] > b.v[2] ? a.v[2] : b.v[2],
                a.v[3] > b.v[3] ? a.v[3] : b.v[3]);
}

static v4 v4clamp01(v4 a)
{
    v4 r;
    for (int i = 0; i < 4; i++) {
        r.v[i] = a.v[i] < 0.0f ? 0.0f : (a.v[i] > 1.0f ? 1.0f : a.v[i]);
    }
    return r;
}

/* step(edge, x), componentwise: 0 where x < edge, 1 elsewhere. */
static v4 v4step(v4 edge, v4 x)
{
    return v4mk(x.v[0] < edge.v[0] ? 0.0f : 1.0f,
                x.v[1] < edge.v[1] ? 0.0f : 1.0f,
                x.v[2] < edge.v[2] ? 0.0f : 1.0f,
                x.v[3] < edge.v[3] ? 0.0f : 1.0f);
}

static v4 v4stepe(float edge, v4 x)
{
    return v4step(v4splat(edge), x);
}

/* eq(A, B) by a threshold: df(A, B) <= t. Level 2 uses step(df, t). */
static v4 v4eq(v4 a, v4 b, float t)
{
    const v4 d = v4df(a, b);
    return v4mk(d.v[0] <= t ? 1.0f : 0.0f, d.v[1] <= t ? 1.0f : 0.0f,
                d.v[2] <= t ? 1.0f : 0.0f, d.v[3] <= t ? 1.0f : 0.0f);
}

/* Level 3's eq(): strict lessThan(df, t). */
static v4 v4eq_strict(v4 a, v4 b, float t)
{
    const v4 d = v4df(a, b);
    return v4mk(d.v[0] < t ? 1.0f : 0.0f, d.v[1] < t ? 1.0f : 0.0f,
                d.v[2] < t ? 1.0f : 0.0f, d.v[3] < t ? 1.0f : 0.0f);
}

static v4 v4neq(v4 a, v4 b, float t)
{
    v4 r = v4eq(a, b, t);
    for (int i = 0; i < 4; i++) r.v[i] = 1.0f - r.v[i];
    return r;
}

static v4 v4neq_strict(v4 a, v4 b, float t)
{
    v4 r = v4eq_strict(a, b, t);
    for (int i = 0; i < 4; i++) r.v[i] = 1.0f - r.v[i];
    return r;
}

/* notEqual(A, B): exact inequality, which the shaders use for the base
 * restriction (irlv0 in level 2, the e/f and e/h tests in level 3) and for
 * the level-2 restriction tests. Distinct from the thresholded neq above. */
static v4 v4neq_exact(v4 a, v4 b)
{
    return v4mk(a.v[0] != b.v[0] ? 1.0f : 0.0f,
                a.v[1] != b.v[1] ? 1.0f : 0.0f,
                a.v[2] != b.v[2] ? 1.0f : 0.0f,
                a.v[3] != b.v[3] ? 1.0f : 0.0f);
}

/* Boolean lane operations on 0/1 vectors, as the shaders' bvec4 helpers. */
static v4 v4and(v4 a, v4 b) { return v4mul(a, b); }

static v4 v4or(v4 a, v4 b)
{
    v4 r;
    for (int i = 0; i < 4; i++) r.v[i] = (a.v[i] != 0.0f || b.v[i] != 0.0f) ? 1.0f : 0.0f;
    return r;
}

static v4 v4not(v4 a)
{
    v4 r;
    for (int i = 0; i < 4; i++) r.v[i] = a.v[i] != 0.0f ? 0.0f : 1.0f;
    return r;
}

/* GLSL bvec4(float): true when the float is not zero. */
static v4 v4truthy(v4 a)
{
    v4 r;
    for (int i = 0; i < 4; i++) r.v[i] = a.v[i] != 0.0f ? 1.0f : 0.0f;
    return r;
}

static v4 v4lt(v4 a, v4 b)
{
    return v4mk(a.v[0] < b.v[0] ? 1.0f : 0.0f, a.v[1] < b.v[1] ? 1.0f : 0.0f,
                a.v[2] < b.v[2] ? 1.0f : 0.0f, a.v[3] < b.v[3] ? 1.0f : 0.0f);
}

static v4 v4le(v4 a, v4 b)
{
    return v4mk(a.v[0] <= b.v[0] ? 1.0f : 0.0f, a.v[1] <= b.v[1] ? 1.0f : 0.0f,
                a.v[2] <= b.v[2] ? 1.0f : 0.0f, a.v[3] <= b.v[3] ? 1.0f : 0.0f);
}

static v4 v4ge(v4 a, v4 b)
{
    return v4mk(a.v[0] >= b.v[0] ? 1.0f : 0.0f, a.v[1] >= b.v[1] ? 1.0f : 0.0f,
                a.v[2] >= b.v[2] ? 1.0f : 0.0f, a.v[3] >= b.v[3] ? 1.0f : 0.0f);
}

/* Is any lane non-zero? */
static int v4any(v4 a)
{
    return a.v[0] != 0.0f || a.v[1] != 0.0f || a.v[2] != 0.0f || a.v[3] != 0.0f;
}

/* ---- colour helpers --------------------------------------------------- */

static rgb rgbmix(rgb a, rgb b, float t)
{
    rgb r;
    r.r = a.r + (b.r - a.r) * t;
    r.g = a.g + (b.g - a.g) * t;
    r.b = a.b + (b.b - a.b) * t;
    return r;
}

/* c_df(vec3, vec3): the shaders' unweighted colour distance. */
static float cdf(rgb a, rgb b)
{
    return fabsf(a.r - b.r) + fabsf(a.g - b.g) + fabsf(a.b - b.b);
}

/* The lane weight both shaders use: level 2's rgbw and level 3's
 * XBR_Y_WEIGHT * yuv[0] are the same numbers. */
static float wgt(rgb c)
{
    return c.r * 14.352f + c.g * 28.176f + c.b * 5.472f;
}

/* smoothstep(e0, e1, x) with e0 < e1, as GLSL defines it. */
static float smoothstepf(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    else if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

/* ---- the neighbourhood ------------------------------------------------ */

/*     A1 B1 C1
 * A0   A  B  C C4
 * D0   D  E  F F4
 * G0   G  H  I I4
 *     G5 H5 I5                                                  */
typedef struct {
    uint32_t A1, B1, C1;
    uint32_t A0, A, B, C, C4;
    uint32_t D0, D, E, F, F4;
    uint32_t G0, G, H, I, I4;
    uint32_t G5, H5, I5;
} nbr;

/* The same neighbourhood as 0..1 floats. */
typedef struct {
    rgb A1, B1, C1;
    rgb A0, A, B, C, C4;
    rgb D0, D, E, F, F4;
    rgb G0, G, H, I, I4;
    rgb G5, H5, I5;
} nb;

static uint32_t px_at(const uint32_t *src, int w, int h, int x, int y)
{
    if (x < 0) x = 0;
    else if (x >= w) x = w - 1;
    if (y < 0) y = 0;
    else if (y >= h) y = h - 1;
    return src[(size_t)y * w + x];
}

/* The 3x3 the algorithms' own masks read first. Fetched on its own because
 * most source pixels need nothing else -- see nbr_core_uniform(). */
static void nbr_fetch_core(const uint32_t *src, int w, int h, int x, int y, nbr *n)
{
    n->A  = px_at(src, w, h, x - 1, y - 1);
    n->B  = px_at(src, w, h, x,     y - 1);
    n->C  = px_at(src, w, h, x + 1, y - 1);
    n->D  = px_at(src, w, h, x - 1, y);
    n->E  = px_at(src, w, h, x,     y);
    n->F  = px_at(src, w, h, x + 1, y);
    n->G  = px_at(src, w, h, x - 1, y + 1);
    n->H  = px_at(src, w, h, x,     y + 1);
    n->I  = px_at(src, w, h, x + 1, y + 1);
}

/* The outer ring, only needed once the 3x3 is known not to be one colour. */
static void nbr_fetch_ring(const uint32_t *src, int w, int h, int x, int y, nbr *n)
{
    n->A1 = px_at(src, w, h, x - 1, y - 2);
    n->B1 = px_at(src, w, h, x,     y - 2);
    n->C1 = px_at(src, w, h, x + 1, y - 2);
    n->A0 = px_at(src, w, h, x - 2, y - 1);
    n->C4 = px_at(src, w, h, x + 2, y - 1);
    n->D0 = px_at(src, w, h, x - 2, y);
    n->F4 = px_at(src, w, h, x + 2, y);
    n->G0 = px_at(src, w, h, x - 2, y + 1);
    n->I4 = px_at(src, w, h, x + 2, y + 1);
    n->G5 = px_at(src, w, h, x - 1, y + 2);
    n->H5 = px_at(src, w, h, x,     y + 2);
    n->I5 = px_at(src, w, h, x + 1, y + 2);
}

/* One colour across the 3x3: the result is that colour in both shaders, for
 * every sub-pixel and whatever the outer ring holds.
 *
 * That is not an assumption about the shaders, it is their own algebra: both
 * gate every mask on irlv0 / interp_restriction_lv1, which multiply
 * notEqual(e, f) by notEqual(e, h), and f and h are two of the eight pixels
 * this test has just proved equal to e. Every mask is therefore zero, every
 * mix weight is zero, and each sub-pixel is mix(E, anything, 0) = E. */
static int nbr_core_uniform(const nbr *n)
{
    const uint32_t e = n->E;
    const uint32_t diff = (n->A ^ e) | (n->B ^ e) | (n->C ^ e) |
                          (n->D ^ e) | (n->F ^ e) |
                          (n->G ^ e) | (n->H ^ e) | (n->I ^ e);
    return diff == 0;
}

/* The same colour f x f times, which is what the shaders produce for such a
 * pixel and for any pixel whose edge masks all come out zero. */
static void fill_block(uint32_t *dst, int stride, int factor, uint32_t px)
{
    for (int row = 0; row < factor; row++) {
        uint32_t *line = dst + row * stride;
        for (int col = 0; col < factor; col++) line[col] = px;
    }
}

static rgb rgb_from(uint32_t p)
{
    rgb c;
    c.r = (float)((p >> 16) & 0xFF) * (1.0f / 255.0f);
    c.g = (float)((p >> 8) & 0xFF) * (1.0f / 255.0f);
    c.b = (float)(p & 0xFF) * (1.0f / 255.0f);
    return c;
}

static void nb_convert(const nbr *r, nb *n)
{
    n->A1 = rgb_from(r->A1); n->B1 = rgb_from(r->B1); n->C1 = rgb_from(r->C1);
    n->A0 = rgb_from(r->A0); n->A  = rgb_from(r->A);  n->B  = rgb_from(r->B);
    n->C  = rgb_from(r->C);  n->C4 = rgb_from(r->C4);
    n->D0 = rgb_from(r->D0); n->D  = rgb_from(r->D);  n->E  = rgb_from(r->E);
    n->F  = rgb_from(r->F);  n->F4 = rgb_from(r->F4);
    n->G0 = rgb_from(r->G0); n->G  = rgb_from(r->G);  n->H  = rgb_from(r->H);
    n->I  = rgb_from(r->I);  n->I4 = rgb_from(r->I4);
    n->G5 = rgb_from(r->G5); n->H5 = rgb_from(r->H5); n->I5 = rgb_from(r->I5);
}

static uint32_t rgb_pack(rgb c)
{
    int r = (int)(c.r * 255.0f + 0.5f);
    int g = (int)(c.g * 255.0f + 0.5f);
    int b = (int)(c.b * 255.0f + 0.5f);
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

/* ---- xBR level 2 ------------------------------------------------------ */

static void xbr2_block(const nb *n, uint32_t e_px, uint32_t *dst, int stride,
                       int factor)
{
    /* The shader's lane vectors. Each lane is one diagonal orientation. */
    const v4 e = v4splat(wgt(n->E));
    const v4 b = v4mk(wgt(n->B), wgt(n->D), wgt(n->H), wgt(n->F));
    const v4 c = v4mk(wgt(n->C), wgt(n->A), wgt(n->G), wgt(n->I));
    const v4 d = v4mk(b.v[1], b.v[2], b.v[3], b.v[0]); /* b.yzwx */
    const v4 f = v4mk(b.v[3], b.v[0], b.v[1], b.v[2]); /* b.wxyz */
    const v4 g = v4mk(c.v[2], c.v[3], c.v[0], c.v[1]); /* c.zwxy */
    const v4 h = v4mk(b.v[2], b.v[3], b.v[0], b.v[1]); /* b.zwxy */
    const v4 i = v4mk(c.v[3], c.v[0], c.v[1], c.v[2]); /* c.wxyz */

    const v4 i4 = v4mk(wgt(n->I4), wgt(n->C1), wgt(n->A0), wgt(n->G5));
    const v4 i5 = v4mk(wgt(n->I5), wgt(n->C4), wgt(n->A1), wgt(n->G0));
    const v4 h5 = v4mk(wgt(n->H5), wgt(n->F4), wgt(n->B1), wgt(n->D0));
    const v4 f4 = v4mk(h5.v[1], h5.v[2], h5.v[3], h5.v[0]); /* h5.yzwx */

    static const v4 Ao = {{ 1.0f, -1.0f, -1.0f, 1.0f }};
    static const v4 Bo = {{ 1.0f,  1.0f, -1.0f, -1.0f }};
    static const v4 Co = {{ 1.5f,  0.5f, -0.5f, 0.5f }};
    static const v4 Ax = {{ 1.0f, -1.0f, -1.0f, 1.0f }};
    static const v4 Bx = {{ 0.5f,  2.0f, -0.5f, -2.0f }};
    static const v4 Cx = {{ 1.0f,  1.0f, -0.5f, 0.0f }};
    static const v4 Ay = {{ 1.0f, -1.0f, -1.0f, 1.0f }};
    static const v4 By = {{ 2.0f,  0.5f, -2.0f, -0.5f }};
    static const v4 Cy = {{ 2.0f,  0.0f, -1.0f, 0.5f }};
    static const v4 Ci = {{ 0.25f, 0.25f, 0.25f, 0.25f }};

    const v4 delta = v4splat(1.0f / (float)factor);
    const float d1 = 1.0f / (float)factor;
    const v4 delta_l = v4mk(0.5f * d1, d1, 0.5f * d1, d1);
    const v4 delta_u = v4mk(d1, 0.5f * d1, d1, 0.5f * d1);
    const float lv2_cf = 2.0f;

    /* wd(a,b,c,d,e,f,g,h) = df(a,b)+df(a,c)+df(d,e)+df(d,f)+4*df(g,h). */
    const v4 wd1 = v4add(v4add(v4df(e, c), v4df(e, g)),
                         v4add(v4add(v4df(i, h5), v4df(i, f4)),
                                v4muls(v4df(h, f), 4.0f)));
    const v4 wd2 = v4add(v4add(v4df(h, d), v4df(h, i5)),
                         v4add(v4add(v4df(f, i4), v4df(f, b)),
                                v4muls(v4df(e, i), 4.0f)));

    const v4 irlv0 = v4and(v4neq_exact(e, f), v4neq_exact(e, h));

    /* CORNER_C, which the shader selects when CORNER_A is not defined. */
    const v4 corner = v4add(
        v4add(v4and(v4neq(f, b, 15.0f), v4neq(f, c, 15.0f)),
              v4and(v4neq(h, d, 15.0f), v4neq(h, g, 15.0f))),
        v4add(v4add(v4and(v4eq(e, i, 15.0f),
                          v4add(v4and(v4neq(f, f4, 15.0f), v4neq(f, i4, 15.0f)),
                                v4and(v4neq(h, h5, 15.0f), v4neq(h, i5, 15.0f)))),
                    v4eq(e, g, 15.0f)),
              v4eq(e, c, 15.0f)));
    const v4 irlv1 = v4mul(irlv0, corner);

    const v4 irlv2l = v4and(v4neq_exact(e, g), v4neq_exact(d, g));
    const v4 irlv2u = v4and(v4neq_exact(e, c), v4neq_exact(b, c));

    const v4 edri = v4mul(v4step(wd1, wd2), irlv0);
    const v4 edr = v4mul(v4step(v4add(wd1, v4splat(0.1f)), wd2),
                         v4stepe(0.5f, irlv1));
    const v4 edr_l = v4mul(v4mul(v4step(v4muls(v4df(f, g), lv2_cf), v4df(h, c)),
                                 irlv2l), edr);
    const v4 edr_u = v4mul(v4mul(v4step(v4muls(v4df(h, c), lv2_cf), v4df(f, g)),
                                 irlv2u), edr);

    const v4 px = v4step(v4df(e, f), v4df(e, h));

    /* Every mix weight below is edr, edr_l/edr_u (both subsets of edr) or
     * edri times something, so when all three are zero every sub-pixel is
     * mix(E, anything, 0) = E. Filling the block is the shader's own answer,
     * not an approximation of it. */
    if (!v4any(edr) && !v4any(edri)) {
        fill_block(dst, stride, factor, e_px);
        return;
    }

    for (int k = 0; k < factor * factor; k++) {
        /* fract(texCoord * TextureSize) for a fragment centre: the fragment
         * is at sub-pixel k of f, its centre is at (k + 0.5) / f. */
        const float fx = ((float)(k % factor) + 0.5f) / (float)factor;
        const float fy = ((float)(k / factor) + 0.5f) / (float)factor;

        const v4 fxv = v4add(v4muls(Ao, fy), v4muls(Bo, fx));
        const v4 fx_l = v4add(v4muls(Ax, fy), v4muls(Bx, fx));
        const v4 fx_u = v4add(v4muls(Ay, fy), v4muls(By, fx));

        v4 fx45i = v4clamp01(v4div(v4sub(v4sub(v4add(fxv, delta), Co), Ci),
                                   v4muls(delta, 2.0f)));
        v4 fx45 = v4clamp01(v4div(v4sub(v4add(fxv, delta), Co),
                                  v4muls(delta, 2.0f)));
        v4 fx30 = v4clamp01(v4div(v4sub(v4add(fx_l, delta_l), Cx),
                                  v4muls(delta_l, 2.0f)));
        v4 fx60 = v4clamp01(v4div(v4sub(v4add(fx_u, delta_u), Cy),
                                  v4muls(delta_u, 2.0f)));

        fx45 = v4mul(edr, fx45);
        fx30 = v4mul(edr_l, fx30);
        fx60 = v4mul(edr_u, fx60);
        fx45i = v4mul(edri, fx45i);

        /* SMOOTH_TIPS is defined whenever CORNER_A is not, which is the
         * shader's default. */
        const v4 maximos = v4max(v4max(fx30, fx60), v4max(fx45, fx45i));

        rgb res1 = n->E;
        res1 = rgbmix(res1, rgbmix(n->H, n->F, px.v[0]), maximos.v[0]);
        res1 = rgbmix(res1, rgbmix(n->B, n->D, px.v[2]), maximos.v[2]);

        rgb res2 = n->E;
        res2 = rgbmix(res2, rgbmix(n->F, n->B, px.v[1]), maximos.v[1]);
        res2 = rgbmix(res2, rgbmix(n->D, n->H, px.v[3]), maximos.v[3]);

        const float t = cdf(n->E, res1) <= cdf(n->E, res2) ? 1.0f : 0.0f;
        dst[(k / factor) * stride + (k % factor)] = rgb_pack(rgbmix(res1, res2, t));
    }
}

/* ---- xBR level 3 ------------------------------------------------------ */

static void xbr3_block(const nb *n, uint32_t e_px, uint32_t *dst, int stride,
                       int factor)
{
    const v4 e = v4splat(wgt(n->E));
    const v4 b = v4mk(wgt(n->B), wgt(n->D), wgt(n->H), wgt(n->F));
    const v4 c = v4mk(wgt(n->C), wgt(n->A), wgt(n->G), wgt(n->I));
    const v4 d = v4mk(b.v[1], b.v[2], b.v[3], b.v[0]); /* b.yzwx */
    const v4 f = v4mk(b.v[3], b.v[0], b.v[1], b.v[2]); /* b.wxyz */
    const v4 g = v4mk(c.v[2], c.v[3], c.v[0], c.v[1]); /* c.zwxy */
    const v4 h = v4mk(b.v[2], b.v[3], b.v[0], b.v[1]); /* b.zwxy */
    const v4 i = v4mk(c.v[3], c.v[0], c.v[1], c.v[2]); /* c.wxyz */

    const v4 i4 = v4mk(wgt(n->I4), wgt(n->C1), wgt(n->A0), wgt(n->G5));
    const v4 i5 = v4mk(wgt(n->I5), wgt(n->C4), wgt(n->A1), wgt(n->G0));
    const v4 h5 = v4mk(wgt(n->H5), wgt(n->F4), wgt(n->B1), wgt(n->D0));
    const v4 f4 = v4mk(h5.v[1], h5.v[2], h5.v[3], h5.v[0]); /* h5.yzwx */
    const v4 c1 = v4mk(i4.v[1], i4.v[2], i4.v[3], i4.v[0]); /* i4.yzwx */
    const v4 g0 = v4mk(i5.v[3], i5.v[0], i5.v[1], i5.v[2]); /* i5.wxyz */
    const v4 b1 = v4mk(h5.v[2], h5.v[3], h5.v[0], h5.v[1]); /* h5.zwxy */
    const v4 d0 = v4mk(h5.v[3], h5.v[0], h5.v[1], h5.v[2]); /* h5.wxyz */

    static const v4 Ao = {{ 1.0f, -1.0f, -1.0f, 1.0f }};
    static const v4 Bo = {{ 1.0f,  1.0f, -1.0f, -1.0f }};
    static const v4 Co = {{ 1.5f,  0.5f, -0.5f, 0.5f }};
    static const v4 Ax = {{ 1.0f, -1.0f, -1.0f, 1.0f }};
    static const v4 Bx = {{ 0.5f,  2.0f, -0.5f, -2.0f }};
    static const v4 Cx = {{ 1.0f,  1.0f, -0.5f, 0.0f }};
    static const v4 Ay = {{ 1.0f, -1.0f, -1.0f, 1.0f }};
    static const v4 By = {{ 2.0f,  0.5f, -2.0f, -0.5f }};
    static const v4 Cy = {{ 2.0f,  0.0f, -1.0f, 0.5f }};
    static const v4 Az = {{ 6.0f, -2.0f, -6.0f, 2.0f }};
    static const v4 Bz = {{ 2.0f,  6.0f, -2.0f, -6.0f }};
    static const v4 Cz = {{ 5.0f,  3.0f, -3.0f, -1.0f }};
    static const v4 Aw = {{ 2.0f, -6.0f, -2.0f, 6.0f }};
    static const v4 Bw = {{ 6.0f,  2.0f, -6.0f, -2.0f }};
    static const v4 Cw = {{ 5.0f, -1.0f, -3.0f, 3.0f }};

    const v4 delta = v4splat(0.4f);
    const float eq_thr = 10.0f;
    const float eq2_thr = 2.0f;
    const float lv2_cf = 2.0f;

    /* wd(a,b,c,d,e,f,g,h) as in level 2. */
    const v4 wd1 = v4add(v4add(v4df(e, c), v4df(e, g)),
                         v4add(v4add(v4df(i, h5), v4df(i, f4)),
                                v4muls(v4df(h, f), 4.0f)));
    const v4 wd2 = v4add(v4add(v4df(h, d), v4df(h, i5)),
                         v4add(v4add(v4df(f, i4), v4df(f, b)),
                                v4muls(v4df(e, i), 4.0f)));

    /* interp_restriction_lv1 for corner_type 3 (the shader's default). */
    const v4 irlv1 = v4and(
        v4and(v4neq_exact(e, f), v4neq_exact(e, h)),
        v4or(v4or(v4and(v4neq_strict(f, b, eq_thr), v4neq_strict(f, c, eq_thr)),
                  v4and(v4neq_strict(h, d, eq_thr), v4neq_strict(h, g, eq_thr))),
              v4or(v4and(v4eq_strict(e, i, eq_thr),
                         v4or(v4and(v4neq_strict(f, f4, eq_thr),
                                    v4neq_strict(f, i4, eq_thr)),
                              v4and(v4neq_strict(h, h5, eq_thr),
                                    v4neq_strict(h, i5, eq_thr)))),
                    v4or(v4eq_strict(e, g, eq_thr),
                         v4eq_strict(e, c, eq_thr)))));

    const v4 lv2_left = v4and(v4neq_exact(e, g), v4neq_exact(d, g));
    const v4 lv2_up = v4and(v4neq_exact(e, c), v4neq_exact(b, c));

    const v4 lv3_left = v4and(v4eq_strict(g, g0, eq2_thr),
                              v4not(v4eq_strict(d0, g0, eq2_thr)));
    const v4 lv3_up = v4and(v4eq_strict(c, c1, eq2_thr),
                            v4not(v4eq_strict(b1, c1, eq2_thr)));

    const v4 edr = v4and(v4lt(wd1, wd2), irlv1);
    const v4 edr_left = v4and(v4le(v4muls(v4df(f, g), lv2_cf), v4df(h, c)), lv2_left);
    const v4 edr_up = v4and(v4ge(v4df(f, g), v4muls(v4df(h, c), lv2_cf)), lv2_up);

    const v4 px = v4le(v4df(e, f), v4df(e, h));

    /* Every nc mask is and-ed with edr, so with edr clear no lane is set,
     * pix1/pix2 keep the E default and both blends stay 0: E, f x f times. */
    if (!v4any(edr)) {
        fill_block(dst, stride, factor, e_px);
        return;
    }

    for (int k = 0; k < factor * factor; k++) {
        const float fx = ((float)(k % factor) + 0.5f) / (float)factor;
        const float fy = ((float)(k / factor) + 0.5f) / (float)factor;

        const v4 fxv = v4add(v4muls(Ao, fy), v4muls(Bo, fx));
        const v4 fx_left = v4add(v4muls(Ax, fy), v4muls(Bx, fx));
        const v4 fx_up = v4add(v4muls(Ay, fy), v4muls(By, fx));
        const v4 fx3_left = v4add(v4muls(Az, fy), v4muls(Bz, fx));
        const v4 fx3_up = v4add(v4muls(Aw, fy), v4muls(Bw, fx));

        v4 sm45, sm30, sm60, sm15, sm75;
        for (int l = 0; l < 4; l++) {
            sm45.v[l] = smoothstepf(Co.v[l] - 0.4f, Co.v[l] + 0.4f, fxv.v[l]);
            sm30.v[l] = smoothstepf(Cx.v[l] - 0.4f, Cx.v[l] + 0.4f, fx_left.v[l]);
            sm60.v[l] = smoothstepf(Cy.v[l] - 0.4f, Cy.v[l] + 0.4f, fx_up.v[l]);
            sm15.v[l] = smoothstepf(Cz.v[l] - 0.4f, Cz.v[l] + 0.4f, fx3_left.v[l]);
            sm75.v[l] = smoothstepf(Cw.v[l] - 0.4f, Cw.v[l] + 0.4f, fx3_up.v[l]);
        }

        const v4 nc45 = v4and(edr, v4truthy(sm45));
        const v4 nc30 = v4and(edr, v4and(edr_left, v4truthy(sm30)));
        const v4 nc60 = v4and(edr, v4and(edr_up, v4truthy(sm60)));
        const v4 nc15 = v4and(v4and(edr, edr_left), v4and(lv3_left, v4truthy(sm15)));
        const v4 nc75 = v4and(v4and(edr, edr_up), v4and(lv3_up, v4truthy(sm75)));

        const v4 nc = v4or(v4or(nc75, nc15), v4or(nc30, v4or(nc60, nc45)));

        const v4 final45 = v4mul(nc45, sm45);
        const v4 final30 = v4mul(nc30, sm30);
        const v4 final60 = v4mul(nc60, sm60);
        const v4 final15 = v4mul(nc15, sm15);
        const v4 final75 = v4mul(nc75, sm75);
        const v4 maximo = v4max(v4max(v4max(final15, final75),
                                      v4max(final30, final60)), final45);

        /* pix1 takes the first true lane from x; pix2 the first from w. Lane
         * 0 picks px ? F : H, lane 1 B/F, lane 2 D/B, lane 3 H/D. The case
         * where no lane is true is left undefined by GLSL; here it is E --
         * see the deviation note at the top. */
        const rgb *trues[4] = { &n->F, &n->B, &n->D, &n->H };
        const rgb *falses[4] = { &n->H, &n->F, &n->B, &n->D };

        rgb pix1 = n->E, pix2 = n->E;
        float blend1 = 0.0f, blend2 = 0.0f;
        for (int l = 0; l < 4; l++) {
            if (nc.v[l] != 0.0f) {
                pix1 = *(px.v[l] != 0.0f ? trues[l] : falses[l]);
                blend1 = maximo.v[l];
                break;
            }
        }
        for (int l = 3; l >= 0; l--) {
            if (nc.v[l] != 0.0f) {
                pix2 = *(px.v[l] != 0.0f ? trues[l] : falses[l]);
                blend2 = maximo.v[l];
                break;
            }
        }

        const rgb res1 = rgbmix(n->E, pix1, blend1);
        const rgb res2 = rgbmix(n->E, pix2, blend2);
        const float t = cdf(n->E, res1) <= cdf(n->E, res2) ? 1.0f : 0.0f;
        dst[(k / factor) * stride + (k % factor)] = rgb_pack(rgbmix(res1, res2, t));
    }
}

/* ---- entry point ------------------------------------------------------ */

int sdb_xbr_scale(const uint32_t *src, int w, int h, uint32_t *dst, int level,
                  int factor)
{
    if (!src || !dst || w <= 0 || h <= 0) return 0;
    if (level != SDB_XBR_LEVEL_2 && level != SDB_XBR_LEVEL_3) return 0;
    if (factor < 2 || factor > 4) return 0;

    const int ow = w * factor;
    for (int sy = 0; sy < h; sy++) {
        for (int sx = 0; sx < w; sx++) {
            nbr r;
            nbr_fetch_core(src, w, h, sx, sy, &r);
            uint32_t *block = &dst[(size_t)(sy * factor) * ow + sx * factor];
            if (nbr_core_uniform(&r)) {
                fill_block(block, ow, factor, r.E);
                continue;
            }
            nbr_fetch_ring(src, w, h, sx, sy, &r);
            nb n;
            nb_convert(&r, &n);
            if (level == SDB_XBR_LEVEL_2) xbr2_block(&n, r.E, block, ow, factor);
            else xbr3_block(&n, r.E, block, ow, factor);
        }
    }
    return 1;
}
