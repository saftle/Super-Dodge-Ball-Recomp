/*
 * sdb_display.h - what sdb_host_extras.c calls in sdb_display.c.
 *
 * The picture filters: the CRT/composite presentation and the pixel-art
 * scaler. They are a third kind of consumer of the host, beside the cheats
 * (which write guest RAM) and the diorama (which re-presents the picture as
 * a 3D scene): these take the picture the rest of the chain produced and
 * change how it is presented, and nothing else.
 *
 * Two features, two packages, one present stage:
 *
 *   super-dodge-ball.crt        the CRT/composite filter (vendored; sdb_crt_filter.c)
 *   super-dodge-ball.upscaler   the pixel-art upscaler (sdb_epx.c, sdb_mmpx.c
 *                               and sdb_xbr.c); its `kind` option picks EPX,
 *                               MMPX or xBR at level 2 or 3, its `scale` the
 *                               factor (which only xBR honours)
 *
 * They compose: the upscaler scales the picture, the CRT filter draws the
 * phosphor mask over it. See sdb_display.c for the order and why.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The last stage of the present chain: filter the picture the chain produced.
 * Returns `in` unchanged whenever it declines (both features off, an
 * unsupported size, or an allocation failure) -- callers keep no special case
 * for it. */
const uint32_t *sdb_display_present(const uint32_t *in, int *width, int *height);

/* Mod activation/reset callbacks for the two features. The reset callback
 * runs before every activation pass, so a disabled feature always lands on
 * an unfiltered picture. */
void sdb_display_enable_crt(void);
void sdb_display_disable_crt(void);
void sdb_display_enable_scaler(void);
void sdb_display_disable_scaler(void);

/* Host options, the same contract as sdb_cheats_option: 1 when the option
 * was ours and accepted, 0 when it was ours and refused (the host exits 2),
 * -1 when it was not ours at all. */
int sdb_display_option(const char *name, const char *value);

/* SDB_TRACE=1 handed over at power-on. */
void sdb_display_set_trace(int on);

/* One line at exit, under SDB_TRACE. */
void sdb_display_report(void);

#ifdef __cplusplus
}
#endif
