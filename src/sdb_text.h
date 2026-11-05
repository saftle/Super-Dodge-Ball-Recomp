/* sdb_text.h - what sdb_host_extras.c calls in sdb_text.c.
 *
 * The Japanese original (Nekketsu Koukou Dodgeball-bu) ships its text in a
 * kana font that has no Latin glyphs, so presenting it in English takes two
 * halves and both are data:
 *
 *   1. THE FONT. Latin glyphs are written into the kana slots through
 *      cyc_mod_apply_cart_data_payload(), the cycle backend's data-only
 *      payload path: it refuses any byte cyc_native_prg_code_byte() reports
 *      as code, so native dispatch is preserved. CHR is past that map, which
 *      is why the font can go through it at all. The tile->letter map is the
 *      USA build's own layout -- tiles 208-233 = A-Z, 234-243 = 0-9, then
 *      the punctuation (see the table in sdb_text.c) -- and the glyphs
 *      pasted there are redrawn 2bpp shapes, ours, not cartridge bytes.
 *
 *   2. THE STRINGS, which cannot go through the payload: the recompiler
 *      folds a string's bytes into compiled C, so there is no ROM read left
 *      to substitute. They are rewritten into CIRAM at frame end instead,
 *      from text/sdb_text_jp_en.txt beside the executable.
 *
 * That is why this is a separate unit from the presentation mods (which
 * never touch the guest) and from the cheats (which poke RAM): this one
 * rewrites part of the cartridge image the machine runs, and the nametable
 * the player sees.
 *
 * Selection is hostile to stale state in the same way the cheats are: the
 * default is the cartridge's own language, and English is a host option or
 * the launcher's Language row, never a baked-in binary property. A JP binary
 * with no language selection therefore runs stock Japanese, byte-identical.
 */
#pragma once

#include <stddef.h>

/* Host option. Contract as sdb_cheats_option: 1 ours+accepted, 0 ours+refused
 * (host exits 2), -1 not ours. */
int sdb_text_option(const char *name, const char *value);

/* Apply the selected language at power-on. No-op when English is not
 * selected, and a reported no-op on the USA build, whose text is already
 * Latin. Returns 1 when a patch was applied, 0 when stock is in force. */
int sdb_text_power_on(void);

/* SDB_TRACE=1 handed over at power-on. */
void sdb_text_set_trace(int on);

/* One line at exit, under SDB_TRACE. */
void sdb_text_report(void);

/* Per-frame hook for sdb_host_extras.c's frame_end. Rewrites the roster
 * CIRAM with the English names when English is selected. */
void sdb_text_frame_end(void *ctx);
