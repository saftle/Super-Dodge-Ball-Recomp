/*
 * sdb_epx.c - a pixel-art scaler for the presented picture.
 *
 * See sdb_epx.h for what this is and why it is written here rather than
 * vendored. The rule tables are the published ones:
 *
 *   2x  EPX / Scale2x / AdvMAME2x. With the four diagonal neighbours of the
 *       pixel being scaled written A (north-west), B (north-east), C
 *       (south-west) and D (south-east), and P the pixel itself:
 *
 *           1 = P; 2 = P; 3 = P; 4 = P;
 *           IF C==A AND C!=D AND A!=B => 1=A
 *           IF A==B AND A!=C AND B!=D => 2=B
 *           IF D==C AND D!=B AND C!=A => 3=C
 *           IF B==D AND B!=A AND D!=C => 4=D
 *
 *       where 1..4 are the output block's top-left, top-right, bottom-left
 *       and bottom-right.
 *
 *   3x  Scale3x / AdvMAME3x. With the pixel's eight neighbours written A
 *       (north-west), B (north), C (north-east), D (west), E (the pixel),
 *       F (east), G (south-west), H (south) and I (south-east):
 *
 *           1 = E; 2 = E; 3 = E; 4 = E; 5 = E; 6 = E; 7 = E; 8 = E; 9 = E;
 *           IF D==B AND D!=H AND B!=F => 1=D
 *           IF (D==B AND D!=H AND B!=F AND E!=C)
 *              OR (B==F AND B!=D AND F!=H AND E!=A) => 2=B
 *           IF B==F AND B!=D AND F!=H => 3=F
 *           IF (H==D AND H!=F AND D!=B AND E!=A)
 *              OR (D==B AND D!=H AND B!=F AND E!=G) => 4=D
 *           5 = E
 *           IF (B==F AND B!=D AND F!=H AND E!=I)
 *              OR (F==H AND F!=B AND H!=D AND E!=C) => 6=F
 *           IF H==D AND H!=F AND E!=B => 7=D
 *           IF (F==H AND F!=B AND H!=D AND E!=G)
 *              OR (H==D AND H!=F AND E!=B AND E!=I) => 8=H
 *           IF F==H AND F!=B AND H!=D => 9=F
 *
 *   4x  EPX applied twice, which the same article states is what
 *       AdvMAME4x / Scale4x is.
 *
 * A neighbour outside the picture is the pixel itself, so an edge never
 * invents a colour it cannot see.
 */
#include "sdb_epx.h"
#include <stddef.h>

static void epx_2x(const uint32_t *src, int w, int h, uint32_t *dst)
{
    const int ow = w * 2;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint32_t p = src[(size_t)y * w + x];
            const uint32_t nw = (x > 0 && y > 0)
                                    ? src[(size_t)(y - 1) * w + (x - 1)] : p;
            const uint32_t ne = (x + 1 < w && y > 0)
                                    ? src[(size_t)(y - 1) * w + (x + 1)] : p;
            const uint32_t sw = (x > 0 && y + 1 < h)
                                    ? src[(size_t)(y + 1) * w + (x - 1)] : p;
            const uint32_t se = (x + 1 < w && y + 1 < h)
                                    ? src[(size_t)(y + 1) * w + (x + 1)] : p;
            uint32_t o[4];
            o[0] = p;
            o[1] = p;
            o[2] = p;
            o[3] = p;
            if (sw == nw && sw != se && nw != ne) o[0] = nw;
            if (nw == ne && nw != sw && ne != se) o[1] = ne;
            if (se == sw && se != ne && sw != nw) o[2] = sw;
            if (ne == se && ne != nw && se != sw) o[3] = se;
            uint32_t *d = &dst[(size_t)(y * 2) * ow + x * 2];
            d[0] = o[0];
            d[1] = o[1];
            d[ow] = o[2];
            d[ow + 1] = o[3];
        }
    }
}

static void epx_3x(const uint32_t *src, int w, int h, uint32_t *dst)
{
    const int ow = w * 3;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint32_t p = src[(size_t)y * w + x];
            const uint32_t nw = (x > 0 && y > 0)
                                    ? src[(size_t)(y - 1) * w + (x - 1)] : p;
            const uint32_t n = (y > 0) ? src[(size_t)(y - 1) * w + x] : p;
            const uint32_t ne = (x + 1 < w && y > 0)
                                    ? src[(size_t)(y - 1) * w + (x + 1)] : p;
            const uint32_t wst = (x > 0)
                                    ? src[(size_t)y * w + (x - 1)] : p;
            const uint32_t e = (x + 1 < w) ? src[(size_t)y * w + (x + 1)] : p;
            const uint32_t sw = (x > 0 && y + 1 < h)
                                    ? src[(size_t)(y + 1) * w + (x - 1)] : p;
            const uint32_t s = (y + 1 < h) ? src[(size_t)(y + 1) * w + x] : p;
            const uint32_t se = (x + 1 < w && y + 1 < h)
                                    ? src[(size_t)(y + 1) * w + (x + 1)] : p;
            uint32_t o[9];
            for (int i = 0; i < 9; i++) o[i] = p;
            if (wst == n && wst != s && n != e) o[0] = wst;
            if ((wst == n && wst != s && n != e && p != ne) ||
                (n == e && n != wst && e != s && p != nw))
                o[1] = n;
            if (n == e && n != wst && e != s) o[2] = e;
            if ((s == wst && s != e && wst != n && p != nw) ||
                (wst == n && wst != s && n != e && p != sw))
                o[3] = wst;
            if ((n == e && n != wst && e != s && p != se) ||
                (e == s && e != n && s != wst && p != ne))
                o[5] = e;
            if (s == wst && s != e && p != n) o[6] = wst;
            if ((e == s && e != n && s != wst && p != sw) ||
                (s == wst && s != e && p != n && p != se))
                o[7] = s;
            if (e == s && e != n && s != wst) o[8] = e;
            uint32_t *d = &dst[(size_t)(y * 3) * ow + x * 3];
            for (int r = 0; r < 3; r++) {
                d[r * ow + 0] = o[r * 3 + 0];
                d[r * ow + 1] = o[r * 3 + 1];
                d[r * ow + 2] = o[r * 3 + 2];
            }
        }
    }
}

int sdb_epx_scale(const uint32_t *src, int w, int h, int factor,
                  uint32_t *dst, uint32_t *scratch)
{
    if (!src || !dst || w <= 0 || h <= 0) return 0;
    switch (factor) {
    case 2:
        epx_2x(src, w, h, dst);
        return 1;
    case 3:
        epx_3x(src, w, h, dst);
        return 1;
    case 4:
        /* EPX twice. The intermediate is the 2x picture. */
        if (!scratch) return 0;
        epx_2x(src, w, h, scratch);
        epx_2x(scratch, w * 2, h * 2, dst);
        return 1;
    default:
        return 0;
    }
}
