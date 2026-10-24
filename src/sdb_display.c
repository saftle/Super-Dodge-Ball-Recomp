/*
 * sdb_display.c - the picture filters: CRT/composite and the pixel-art
 * scaler.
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
 *   scaler on, CRT off   EPX rounds the picture's edges and the pixels are
 *                        simply bigger.
 *   both on              EPX scales, the CRT filter masks the result at 1:1.
 *
 * The filters are separate FEATURES in separate packages, so the player
 * picks them separately; they are not exclusive, because they compose.
 */
#include "sdb_display.h"

#include "sdb_crt_filter.h"
#include "sdb_epx.h"

#include "mod_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The features' state. */
static int s_crt;             /* the CRT/composite filter is on */
static int s_scaler;          /* the pixel-art scaler is on */
static int s_scaler_factor = 3;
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
static uint32_t *s_scale_scratch;
static size_t s_scale_scratch_cap;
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

    /* 1. The scaler. */
    if (s_scaler) {
        const int f = s_scaler_factor;
        const size_t need = (size_t)(w * f) * (size_t)(h * f);
        uint32_t *out = s_grow(&s_scale_buf, &s_scale_cap, need);
        if (!out) return in;
        uint32_t *scratch = NULL;
        if (f == 4) {
            /* 4x is EPX applied twice and needs the intermediate. */
            const size_t mid = (size_t)(w * 2) * (size_t)(h * 2);
            scratch = s_grow(&s_scale_scratch, &s_scale_scratch_cap, mid);
            if (!scratch) return in;
        }
        if (!sdb_epx_scale(in, w, h, f, out, scratch)) return in;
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
        fprintf(stderr, "disp w=%d h=%d crt=%d scaler=%d\n",
                *width, *height, s_crt, s_scaler ? s_scaler_factor : 0);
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

void sdb_display_enable_scaler(void)
{
    /* The launcher's factor, when it gave one. The command line overrides
     * it afterwards (the host runs the options after the mods activate). */
    char buf[16] = "";
    int factor = s_scaler_factor;
    if (nes_mod_option_value("super-dodge-ball.epx", "epx", "scale",
                             buf, sizeof buf)) {
        const int v = atoi(buf);
        if (v == 2 || v == 3 || v == 4) factor = v;
    }
    s_scaler_factor = factor;
    s_scaler = 1;
    fprintf(stderr, "display: EPX scaler on at %dx -- the picture is that many "
                    "times bigger. The window follows the picture and is then "
                    "multiplied by the window's own scale: set the scale to 1 "
                    "(the scaler IS the scale) or the window is that many times "
                    "bigger again.\n", factor);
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
    if (strcmp(name, "--epx") == 0) {
        on = value == NULL || value[0] == '\0' || atoi(value) != 0;
        if (on) sdb_display_enable_scaler();
        else sdb_display_disable_scaler();
        return 1;
    }
    if (strcmp(name, "--epx-scale") == 0) {
        const int v = value ? atoi(value) : 0;
        if (v != 2 && v != 3 && v != 4) return 0; /* refused: the host exits 2 */
        s_scaler_factor = v;
        return 1;
    }
    return -1;
}
