/*
 * sdb_epx.c - the EPX 3x pixel-art scaler for the presented picture.
 *
 * See sdb_epx.h for what this is and why it is written here rather than
 * vendored. The rule table is the published one, Scale3x / AdvMAME3x: with
 * the pixel's eight neighbours written A (north-west), B (north), C
 * (north-east), D (west), E (the pixel), F (east), G (south-west), H (south)
 * and I (south-east):
 *
 *   1 = E; 2 = E; 3 = E; 4 = E; 5 = E; 6 = E; 7 = E; 8 = E; 9 = E;
 *   IF D==B AND D!=H AND B!=F => 1=D
 *   IF (D==B AND D!=H AND B!=F AND E!=C)
 *      OR (B==F AND B!=D AND F!=H AND E!=A) => 2=B
 *   IF B==F AND B!=D AND F!=H => 3=F
 *   IF (H==D AND H!=F AND D!=B AND E!=A)
 *      OR (D==B AND D!=H AND B!=F AND E!=G) => 4=D
 *   5 = E
 *   IF (B==F AND B!=D AND F!=H AND E!=I)
 *      OR (F==H AND F!=B AND H!=D AND E!=C) => 6=F
 *   IF H==D AND H!=F AND E!=B => 7=D
 *   IF (F==H AND F!=B AND H!=D AND E!=G)
 *      OR (H==D AND H!=F AND E!=B AND E!=I) => 8=H
 *   IF F==H AND F!=B AND H!=D => 9=F
 *
 * The article also publishes the 2x table (EPX / Scale2x / AdvMAME2x) and
 * states that 4x is EPX applied twice. Neither is implemented: the upscaler
 * the player sees is 3x -- the window's default scale -- and 2x/4x were
 * offered as choices and removed because they look worse than 3x and left
 * two code paths nothing selected.
 *
 * A neighbour outside the picture is the pixel itself, so an edge never
 * invents a colour it cannot see.
 */
#include "sdb_epx.h"
#include <stddef.h>

int sdb_epx_scale(const uint32_t *src, int w, int h, uint32_t *dst)
{
    if (!src || !dst || w <= 0 || h <= 0) return 0;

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
    return 1;
}
