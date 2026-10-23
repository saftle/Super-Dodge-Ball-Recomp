/*
 * sdb_diorama.h - what sdb_host_extras.c calls in sdb_diorama.c.
 *
 * The diorama view is its own translation unit, like sdb_cheats.c, because it
 * is a different kind of consumer of the host: it takes the whole present
 * chain's output (widescreen's canvas, the flicker mod's sprite layer) and
 * re-presents it as a 2.5D scene through the engine's own voxel renderer.
 * It shares nothing with the other presentation mods but the wiring, so
 * keeping it separate makes that boundary obvious rather than a matter of
 * which quarter of a shared file you are reading.
 *
 * docs/diorama.md is the plan, the profile decisions and the gates.
 */
#pragma once

#include <stdint.h>

/* The last stage of the window's present: view `in` as a diorama when the
 * feature is on. Returns `in` unchanged whenever it declines (feature off,
 * title screens and menus per the profile's visible gate, any width v0 does
 * not take) -- callers keep no special case for it. */
const uint32_t *sdb_diorama_present(const uint32_t *in, int *width, int *height);

/* CycHostExtras.event, verbatim signature: gameplay SDL events with the
 * owning controller player index. Feeds the scene's orbit camera. */
void sdb_diorama_event(void *ctx, const void *event, int player);

/* Mod activation/reset callbacks for the "super-dodge-ball.diorama" plugin.
 * The reset callback runs before every activation pass, so a disabled
 * feature always lands on a disarmed view. */
void sdb_diorama_enable(void);
void sdb_diorama_disable(void);

/* Host options, the same contract as sdb_cheats_option: 1 when the option was
 * ours and accepted, 0 when it was ours and refused (the host exits 2), -1
 * when it was not ours at all. */
int sdb_diorama_option(const char *name, const char *value);

/* SDB_TRACE=1 handed over at power-on. */
void sdb_diorama_set_trace(int on);

int sdb_diorama_enabled(void);

/* The character-flicker mod's list as it was PRESENTED this frame, four
 * bytes per entry (y, tile, attr, x) in OAM entry order. Defined in
 * sdb_host_extras.c.
 *
 * WHY THE DIORAMA NEEDS IT. The engine's scene draws one standing card per
 * OAM entry, and the game hides a culled object by writing Y = $F8 into its
 * slot -- so the object has no card, and the flicker mod restores it by
 * painting it flat into the picture, which the diorama reads as its floor.
 * The result is a character who lies down instead of standing, and who flips
 * between the two as the game's own culling comes and goes. The list is
 * where the restored objects are: the mod draws them from it, and the
 * diorama can give them cards from the same source. */
int sdb_flicker_presented_list(uint8_t *out, int max);
