/*
 * sdb_display.c - the picture filters: CRT/composite and the pixel-art
 * upscaler (EPX, MMPX, or xBR at level 2 or 3).
 *
 * PRESENTATION ONLY. Nothing here touches the guest: no cycle, no RAM, no
 * PPU register. The filters run on the picture the rest of the present chain
 * produced (the widescreen canvas with the flicker mod's sprite layer, and
 * the diorama scene when that feature is on), at the very end, so both the
 * window and the headless --present-out capture see the same pixels.
 *
 * WHY ONE STAGE AND NOT TWO. A filter that scales the picture changes the
 * size of what the window shows, and the window's size follows the picture
 * (cyc_sdl.c: apply_settings sizes the window from the texture). So two
 * filters that each scaled the picture would multiply: a 3x scaler under a
 * 3x CRT filter is a 9x picture, and the window's own scale multiplies on
 * top of that again. One stage, one scale, decided once.
 *
 * THE SCALER'S FACTOR. The player picks the algorithm and, for xBR, the
 * factor. xBR is written for an arbitrary factor and honours 2x, 3x and 4x.
 * The other two are fixed by their algorithms rather than by this stage:
 * EPX is implemented at 3x only, because its 2x and 4x output looks worse
 * than 3x on this picture and those code paths were removed, and MMPX is a
 * 2x filter by definition -- its rule set has no factor in it at all. A
 * choice neither algorithm implements is reported and ignored, not silently
 * misapplied.
 *
 * THE ORDER, AND WHY THE CRT FILTER CAN BE SECOND. The CRT filter is not
 * only a mask: upstream it also rescales the picture to 4:3 and draws the
 * JVC slot mask at three times that. So it is an upscaler in its own right,
 * and putting it after a scaler would multiply the two. The vendored copy
 * carries one modification for this (see sdb_crt_filter.h): the replication
 * scale is a parameter, so the mask can be drawn at 1:1 over a picture the
 * scaler already scaled. The mask geometry is then the same as upstream's --
 * the JVC cell is six output pixels wide either way, which is two picture
 * pixels at 3x and two picture pixels at 1x of a 3x picture -- and the beam
 * reconstruction, which rounds the pixel edges, is left to whichever filter
 * is doing the scaling.
 *
 * So:
 *   scaler off, CRT on   the picture is resampled and masked at 3x. This is
 *                        upstream's own look.
 *   scaler on, CRT off   the scaler rounds the picture's edges (EPX, MMPX)
 *                        or interpolates along them (xBR) and the pixels
 *                        are simply bigger.
 *   both on              the scaler scales, the CRT filter masks the result
 *                        at 1:1.
 *
 * The filters are separate FEATURES in separate packages, so the player
 * picks them separately; they are not exclusive, because they compose.
 */
#include "sdb_display.h"

#include "sdb_crt_filter.h"
#include "sdb_epx.h"
#include "sdb_mmpx.h"
#include "sdb_xbr.h"

#include "mod_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The upscaler's algorithm. EPX is fixed at 3x and MMPX at 2x; xBR honours
 * s_scaler_scale. */
enum {
    SDB_UPSCALER_EPX = 0,
    SDB_UPSCALER_XBR2,
    SDB_UPSCALER_XBR3,
    SDB_UPSCALER_MMPX
};

/* The factor an algorithm actually runs at, whatever the player chose. The
 * two fixed algorithms are fixed by their own definitions, not by this
 * stage: EPX's 2x and 4x output was measured worse than its 3x and removed,
 * and MMPX has no factor in its rule set at all. */
static int scaler_factor(int kind, int scale)
{
    if (kind == SDB_UPSCALER_EPX) return 3;
    if (kind == SDB_UPSCALER_MMPX) return SDB_MMPX_FACTOR;
    return scale;
}

/* The features' state. */
static int s_crt;             /* the CRT/composite filter is on */
static int s_scaler;          /* the pixel-art upscaler is on */
/* xBR level 2 unless the launcher or the command line says otherwise: it is
 * the default the package ships, and what a bare --upscaler turns on. */
static int s_scaler_kind = SDB_UPSCALER_XBR2;
/* xBR's factor. EPX is fixed at 3x and MMPX at 2x, and both ignore this. */
static int s_scaler_scale = 3;
static int s_trace;

/* What the run did, for the report at exit. */
static long s_frames;
static long s_crt_frames;
static long s_scaler_frames;
static int s_last_w;
static int s_last_h;
/* The size the last warning was printed for, so it is printed once per
 * change and not once per frame. */
static int s_warned_w;
static int s_warned_h;

/* The work buffers. They are grown on demand and kept: the picture's size
 * changes only when the widescreen feature or the window does, and the
 * filters run on every presented frame. */
static uint32_t *s_scale_buf;
static size_t s_scale_cap;
static uint32_t *s_crt_buf;
static size_t s_crt_cap;
static uint32_t *s_crt_scratch;
static size_t s_crt_scratch_cap;

static uint32_t *s_grow(uint32_t **buf, size_t *cap, size_t need)
{
    if (*cap < need) {
        uint32_t *grown = (uint32_t *)realloc(*buf, need * sizeof(uint32_t));
        if (!grown) return NULL;
        *buf = grown;
        *cap = need;
    }
    return *buf;
}

static const char *scaler_option_name(int kind)
{
    switch (kind) {
    case SDB_UPSCALER_XBR2: return "xbr2";
    case SDB_UPSCALER_XBR3: return "xbr3";
    case SDB_UPSCALER_MMPX: return "mmpx";
    default: return "epx";
    }
}

static const char *scaler_label(int kind)
{
    switch (kind) {
    case SDB_UPSCALER_XBR2: return "xBR level 2";
    case SDB_UPSCALER_XBR3: return "xBR level 3";
    case SDB_UPSCALER_MMPX: return "MMPX";
    default: return "EPX";
    }
}

const uint32_t *sdb_display_present(const uint32_t *in, int *width, int *height)
{
    if (!in || !width || !height) return in;
    if (!s_crt && !s_scaler) return in;

    const int w = *width;
    const int h = *height;
    if (w <= 0 || h <= 0 || w > 2048 || h > 1024) return in;

    const uint32_t *pic = in;
    int pw = w;
    int ph = h;

    /* 1. The upscaler: EPX at 3x, MMPX at 2x, xBR at the chosen factor. */
    if (s_scaler) {
        const int f = scaler_factor(s_scaler_kind, s_scaler_scale);
        const size_t need = (size_t)(w * f) * (size_t)(h * f);
        uint32_t *out = s_grow(&s_scale_buf, &s_scale_cap, need);
        if (!out) return in;
        int ok;
        if (s_scaler_kind == SDB_UPSCALER_EPX)
            ok = sdb_epx_scale(in, w, h, out);
        else if (s_scaler_kind == SDB_UPSCALER_MMPX)
            ok = sdb_mmpx_scale(in, w, h, out);
        else if (s_scaler_kind == SDB_UPSCALER_XBR3)
            ok = sdb_xbr_scale(in, w, h, out, SDB_XBR_LEVEL_3, f);
        else
            ok = sdb_xbr_scale(in, w, h, out, SDB_XBR_LEVEL_2, f);
        if (!ok) return in;
        pic = out;
        pw = w * f;
        ph = h * f;
    }

    /* 2. The CRT filter. With the scaler off it scales the picture itself
     * (3x, upstream's look); with the scaler on it masks the picture the
     * scaler produced, at 1:1. */
    if (s_crt) {
        const int scale = s_scaler ? 1 : 3;
        const size_t need = (size_t)(pw * scale) * (size_t)(ph * scale);
        uint32_t *out = s_grow(&s_crt_buf, &s_crt_cap, need);
        uint32_t *scratch = s_grow(&s_crt_scratch, &s_crt_scratch_cap, need);
        if (!out || !scratch) return in;
        sdb_crt_filter_apply(pic, pw, ph, pw, scale, out, scratch);
        *width = pw * scale;
        *height = ph * scale;
    } else {
        *width = pw;
        *height = ph;
    }

    s_frames++;
    if (s_crt) s_crt_frames++;
    if (s_scaler) s_scaler_frames++;
    s_last_w = *width;
    s_last_h = *height;
    /* The window's size follows the picture (cyc_sdl.c: apply_settings sizes
     * it from the texture) and is then multiplied by the window's OWN scale.
     * So a filter that scales the picture and a window left at scale 3 make a
     * window nine times the area, which is the difference between a game and
     * a slideshow. The game cannot read the window's scale, so it says the
     * thing that is true and leaves the number to the player. */
    if (*width != s_warned_w || *height != s_warned_h) {
        s_warned_w = *width;
        s_warned_h = *height;
        fprintf(stderr, "display: the picture is now %dx%d (%dx the machine's "
                        "256x240). The window follows the picture and is then "
                        "multiplied by the window's own scale: set the scale to "
                        "1 (the filter IS the scale) or the window is that many "
                        "times bigger again.\n",
                *width, *height, (*width + 127) / 256);
    }
    if (s_trace)
        fprintf(stderr, "disp w=%d h=%d crt=%d scaler=%s factor=%d\n",
                *width, *height, s_crt,
                s_scaler ? scaler_option_name(s_scaler_kind) : "off",
                s_scaler ? scaler_factor(s_scaler_kind, s_scaler_scale) : 0);
    return s_crt ? s_crt_buf : s_scale_buf;
}

/* ---- features ---------------------------------------------------------- */

void sdb_display_enable_crt(void)
{
    s_crt = 1;
    fprintf(stderr, "display: CRT filter on -- the picture is now 3x bigger "
                    "(768x720 at the stock width). The window follows the picture "
                    "and is then multiplied by the window's own scale: set the "
                    "scale to 1 (the filter IS the scale) or the window is that "
                    "many times bigger again.\n");
}

void sdb_display_disable_crt(void)
{
    s_crt = 0;
}

/* Turn the upscaler on with one of the four algorithms and a factor. */
static void scaler_activate(int kind, int scale)
{
    s_scaler_kind = kind;
    s_scaler_scale = (scale >= 2 && scale <= 4) ? scale : 3;
    s_scaler = 1;
    /* Two of the algorithms have no factor to choose: EPX's 2x/4x paths were
     * removed because they look worse than its 3x on this picture, and MMPX
     * is a 2x filter by definition. Say so rather than pretending the choice
     * took effect. */
    const int f = scaler_factor(kind, s_scaler_scale);
    if (f != s_scaler_scale) {
        if (kind == SDB_UPSCALER_MMPX)
            fprintf(stderr, "display: MMPX is a 2x filter with no other factor; "
                            "the scale setting (%dx) does not apply to it (the "
                            "xBR algorithms honour it).\n",
                    s_scaler_scale);
        else
            fprintf(stderr, "display: EPX is implemented at 3x only; the %dx "
                            "scale is ignored for it (the xBR algorithms honour "
                            "it).\n",
                    s_scaler_scale);
    }
    fprintf(stderr, "display: upscaler on (%s) at %dx -- the picture is %d "
                    "times bigger. The window follows the picture and is then "
                    "multiplied by the window's own scale: set the scale to 1 "
                    "(the scaler IS the scale) or the window is that many times "
                    "bigger again.\n", scaler_label(kind), f, f);
}

/* The algorithm and factor the launcher asked for, falling back to the
 * current values. */
static void scaler_read_launcher(int *kind, int *scale)
{
    char buf[24] = "";
    if (nes_mod_option_value("super-dodge-ball.upscaler", "upscaler", "kind",
                             buf, sizeof buf)) {
        if (strcmp(buf, "epx") == 0) *kind = SDB_UPSCALER_EPX;
        else if (strcmp(buf, "mmpx") == 0) *kind = SDB_UPSCALER_MMPX;
        else if (strcmp(buf, "xbr2") == 0) *kind = SDB_UPSCALER_XBR2;
        else if (strcmp(buf, "xbr3") == 0) *kind = SDB_UPSCALER_XBR3;
    }
    if (nes_mod_option_value("super-dodge-ball.upscaler", "upscaler", "scale",
                             buf, sizeof buf)) {
        const int v = atoi(buf);
        if (v >= 2 && v <= 4) *scale = v;
    }
}

void sdb_display_enable_scaler(void)
{
    /* The launcher's choices, when it made them. The command line overrides
     * them afterwards (the host runs the options after the mods activate). */
    int kind = s_scaler_kind;
    int scale = s_scaler_scale;
    scaler_read_launcher(&kind, &scale);
    scaler_activate(kind, scale);
}

void sdb_display_disable_scaler(void)
{
    s_scaler = 0;
}

void sdb_display_set_trace(int on)
{
    s_trace = on ? 1 : 0;
}

void sdb_display_report(void)
{
    if (!s_trace) return;
    if (!s_frames) return;
    fprintf(stderr, "display: %ld frames filtered (crt %ld, scaler %ld); "
                    "last picture %dx%d\n",
            s_frames, s_crt_frames, s_scaler_frames, s_last_w, s_last_h);
}

/* ---- host options ------------------------------------------------------ */

int sdb_display_option(const char *name, const char *value)
{
    int on;

    if (!name) return -1;
    if (strcmp(name, "--crt") == 0) {
        /* Same reading as --diorama: 1 (or any non-zero) is on, 0 is off. */
        on = value == NULL || value[0] == '\0' || atoi(value) != 0;
        if (on) sdb_display_enable_crt();
        else sdb_display_disable_crt();
        return 1;
    }
    if (strcmp(name, "--upscaler") == 0) {
        const char *v = value ? value : "";
        /* The algorithm, which also turns it on; "off" turns it off. A bare
         * flag or "1" turns on whatever the launcher selected, so the old
         * on/off habit still works. */
        if (v[0] == '\0' || strcmp(v, "1") == 0) {
            sdb_display_enable_scaler();
            return 1;
        }
        if (strcmp(v, "0") == 0 || strcmp(v, "off") == 0 ||
            strcmp(v, "none") == 0) {
            sdb_display_disable_scaler();
            return 1;
        }
        if (strcmp(v, "epx") == 0) scaler_activate(SDB_UPSCALER_EPX, s_scaler_scale);
        else if (strcmp(v, "mmpx") == 0) scaler_activate(SDB_UPSCALER_MMPX, s_scaler_scale);
        else if (strcmp(v, "xbr2") == 0) scaler_activate(SDB_UPSCALER_XBR2, s_scaler_scale);
        else if (strcmp(v, "xbr3") == 0) scaler_activate(SDB_UPSCALER_XBR3, s_scaler_scale);
        else return 0; /* refused: the host exits 2 */
        return 1;
    }
    if (strcmp(name, "--upscaler-scale") == 0) {
        const int v = value ? atoi(value) : 0;
        if (v < 2 || v > 4) return 0; /* refused: the host exits 2 */
        s_scaler_scale = v;
        if (s_scaler) scaler_activate(s_scaler_kind, v);
        return 1;
    }
    return -1;
}
