/*
 * sdb_text.c - runtime English for the Japanese build: the game's kana text
 * presented in English, without a rebuild and without changing the game's
 * logic.
 *
 * TWO HALVES, BOTH NEEDED. The English alphabet has to exist as tiles, and
 * the screens have to point at those tiles instead of the kana ones.
 *
 *   (1) THE FONT is CHR data, and CHR is the one part of the cartridge a
 *       mod may rewrite: cyc_mod_apply_cart_data_payload() (cyc_mod.h)
 *       refuses any changed byte the native code map claims, and CHR sits
 *       past that map entirely. So the patch writes Latin glyphs into the
 *       kana slots and the guest keeps running native.
 *
 *   (2) THE STRINGS cannot be patched that way. The recompiler folds a
 *       string's bytes into compiled C constants in generated/game_cyc.c,
 *       so the bytes the game "reads" are not in the cartridge copy any
 *       more: neither the payload nor cyc_mod_set_prg_read_override() can
 *       reach them. What CAN be reached is the nametable. The substitution
 *       therefore runs at frame end and writes the English tiles over the
 *       Japanese ones.
 *
 * A NAMETABLE WRITE ALONE LOSES TO THE GAME. The engine composes a frame's
 * picture and only then runs this hook, so anything the game writes in the
 * next frame's vblank lands on top of the English before that frame is drawn.
 * Most screens are drawn once from ROM and never touched again, and for them
 * the nametable write is the whole story. The match HUD is not: the game keeps
 * the whole row (marker, name, health bar) in a CPU RAM buffer and copies it
 * back every few frames, which put a Japanese name -- or, worse, an English
 * one with its last character chopped off, since the run grows past the
 * Japanese field -- on screen for a frame at a time, four times a second.
 * Those rows therefore also carry the buffer's address ("@XXXX") and the
 * English is written into the game's own copy, so the copy itself is English
 * and the race stops existing. The poke is gated on the buffer still holding
 * the Japanese run, so a row the game has re-used is never overwritten with a
 * stale name.
 *
 * THE FONT IS FOUND, NOT ASSUMED. The kana glyphs are not in one CHR bank.
 * They sit in banks 0-4 at both pattern tables, and in banks 5 and 12 at
 * the upper one -- the text screens map those, which is why patching banks
 * 0-4 alone left the mode-select screen in Japanese. So sdb_text_apply()
 * scans every pattern-table half and patches each one whose kana run
 * matches CHR bank 0's, rather than carrying a bank list that a different
 * cartridge revision would silently invalidate. Measured on this ROM:
 * copies match 28-41 of 41 tiles, art halves match 0.
 *
 * THE GLYPHS ARE OURS. Each is drawn by hand to fit the 8x8 slot, written out
 * as bit patterns in the table below -- data, not cartridge bytes. No tile is
 * copied out of either ROM into the tree, which is the rule that keeps a
 * recompilation from shipping any of the game.
 *
 * THE STRINGS LIVE IN A SIDECAR (text/sdb_text_jp_en.txt), one
 * `NT <nt> <row> <col> [@<ram>] = <len>:<crc32> | <English>` per line,
 * loaded beside the executable the way the cheat file is. A line carries a
 * CRC-32 of the Japanese it expects to find, so a screen that reuses those
 * cells for something else is left alone -- and the repository carries no
 * ROM-derived bytes to do it. Without the sidecar the font patch still
 * lands and English simply does not appear: loudly, on stderr, not
 * silently. A sidecar in the wrong shape is reported, not applied.
 *
 * LANGUAGE SELECTION. The launcher owns the surface: patches/005 gives
 * CycSettings a `Language` index and passes the game's declared label list
 * (HOST_EXTRAS.language_labels; this build declares Japanese/English, the
 * USA build declares none, so no row shows there) to GameInfo, so the row
 * defaults to Japanese, persists as [Display] Language in config.ini, and
 * exports SDB_LANGUAGE for this unit to read. --language
 * japanese|english on the command line beats it, the same asymmetry every
 * other host option here has.
 */
#include "sdb_text.h"

#include "cyc_core.h"
#include "cyc_mod.h"
#include "cyc_recomp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Why the strings cannot ride the payload with the font. The recompiler folds
 * a string's bytes into the compiled C for the routine that copies it, so the
 * cartridge copy is no longer what the guest reads: cyc_mod_apply_cart_data_payload()
 * would be refused (the bytes are inside a function the native code map
 * claims), and cyc_mod_set_prg_read_override() -- the Game Genie substitution
 * on the value the CPU reads -- never sees a read to substitute, because
 * there is none. Hence the nametable rewrite at frame end, below. */

/* The kana slots the Latin glyphs go into, in the tile numbering the
 * cartridge's own text uses. Measured by comparing the JP and USA payloads
 * tile by tile: banks 0-4 differ at exactly these two runs, because the USA
 * build's Latin font lives there (A-Z at 208-233, 0-9 at 234-243, then the
 * punctuation) where the JP build holds kana. Every other tile in those
 * banks matches, and the art in banks 5-15 differs for reasons that are not
 * text. The two runs are the same glyphs at the two pattern tables: tile 208
 * with the $1000 base is byte offset 464. */
#define SDB_FONT_TILE_FIRST     208
#define SDB_FONT_TILE2_FIRST    464

static int s_trace;
static int s_selected;          /* 1 = English requested */
static int s_cli_set;           /* 1 = --language said so; the env must not */
static int s_applied;           /* 1 = a payload went in this run */
static long s_patched_bytes;
static int s_font_halves;       /* pattern-table halves the font was found in */

/* Latin tile for a letter: 0xD0=A .. 0xE9=Z, 0xEA=0 .. 0xF3=9, 0xF4=-,
 * 0xF5=., 0xF6=:, 0xF7=?, 0xF8=space (the USA build's font layout, which the
 * font patch writes the glyphs into). The brackets are the game's own
 * characters at 0x1F / 0x2F, which the patch does not touch -- they are
 * already the shapes the JP screens use around "1P PLAY". */
static uint8_t sdb_text_latin(char c)
{
    if (c >= 'A' && c <= 'Z') return 0xD0 + (c - 'A');
    if (c >= 'a' && c <= 'z') return 0xD0 + (c - 'a');
    if (c >= '0' && c <= '9') return 0xEA + (c - '0');
    switch (c) { case '-': return 0xF4; case '.': return 0xF5;
                 case ':': return 0xF6; case '?': return 0xF7;
                 case ' ': return 0xF8; case '(': return 0x1F;
                 case ')': return 0x2F; }
    return 0;
}

/* CRC-32 (IEEE, reflected, as zlib's crc32) of a run of cells. The engine
 * builds without zlib -- cyc_png.c hand-implements its checksums for the same
 * reason -- so this is the table-free bitwise form; a run is at most 32 bytes
 * and the whole table is consulted at most a few hundred times per frame,
 * which is noise next to the PPU. */
static uint32_t sdb_text_crc32(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

/* One nametable substitution: where the Japanese run sits, a hash of what the
 * game wrote there (so a screen that reuses the cells for something else is
 * left alone), and the English to put there instead. The English may be
 * longer than the run; the tail is padded with the blank tile, and the write
 * spans whichever is longer. `n` is the run's cell count. */
typedef struct {
    uint8_t  nt, row, col;
    uint32_t crc;
    size_t   n;
    uint8_t *en;
    size_t   m;
    /* Where the game keeps its own copy of this run, in CPU RAM, or 0 when the
     * screen is drawn straight from ROM (which is most of them). The match HUD
     * is the exception: the game holds the whole row -- marker, name, health
     * bar -- in a buffer and copies it to the nametable again every few frames,
     * so a nametable-only override loses its last character on every copy.
     * Rewriting the buffer is what makes the row stay English. */
    uint16_t ram;
} sdb_text_line;

static sdb_text_line *s_lines;
static size_t s_n_lines;

/* The substitution runs at frame end, after the game has finished writing this
 * frame's nametable and before the next frame renders. Measured on the JP play
 * capture: CIRAM changes on only 32 of 400 frames, so a write here survives
 * until the game itself redraws the screen -- and a redraw is what the match
 * test below detects, so a screen that takes the cells back is not overwritten
 * by a stale line. */
/* Does this line still belong on screen? Two ways, and they are different
 * questions, so they are asked separately.
 *
 * The JAPANESE RUN: the cells hash to the run the game wrote, which is every
 * cell and no blanks tolerated. Strict on purpose. A loose test once
 * matched a *neighbouring* run instead: the last letter of "INDIA" is tile
 * 0xD0, which is also the first kana of the England roster's じえむす -- a
 * run sharing a prefix with another screen's was enough to write the English
 * where it did not belong, measured on the India stage card at frame 3481.
 * The gate is a CRC-32 of the cells rather than the bytes themselves, so the
 * repository carries the game's text as a number, not as tile data, and the
 * test is unchanged: every cell in the run must be the Japanese for the
 * substitution to fire.
 *
 * THE ENGLISH WE PUT THERE: every cell must hold it, or be blank. Blank is
 * tolerated here and only here, because the game rewrites its own padding
 * cells (it clears the blank column before the difficulty list every frame,
 * which punched a hole in "NORMAL" and then never re-armed when this test
 * demanded the English be intact). A cell holding anything else means a
 * different screen owns these cells.
 *
 * AND THE ENGLISH MUST START AT ITS FIRST CELL. A blank is tolerated only
 * after the run has started, never before it. Without that, a run's tail can
 * match the *last* letter of a neighbour, measured at frame 1844 where
 * "INDI" landed on the England roster. A run occupies the cells from its
 * first one onwards; a match that starts in the middle is a different run. */
static int sdb_text_line_matches(const sdb_text_line *L, const uint8_t *ciram, size_t off)
{
    if (sdb_text_crc32(ciram + off, L->n) == L->crc)
        return 1;

    int started = 0;
    for (size_t i = 0; i < L->m; i++) {
        uint8_t c = ciram[off + i];
        if (!c) {
            if (!started) return 0;
            continue;
        }
        if (c != L->en[i]) return 0;
        started = 1;
    }
    return started;
}

/* Does the nametable still hold the Japanese run itself (as opposed to the
 * English we put there)? This is the "the game just drew it again" test, and it
 * is what gates the source poke: rewriting the game's own copy while its
 * nametable copy is already English would keep an old name alive after the
 * game had replaced it. */
static int sdb_text_line_is_orig(const sdb_text_line *L, const uint8_t *ciram, size_t off)
{
    return sdb_text_crc32(ciram + off, L->n) == L->crc;
}

/* Rewrite the game's own copy of the run. Only when the buffer still holds the
 * Japanese: if it holds anything else the screen has moved on, and poking the
 * English over it would put a stale name on a row the game is about to draw. */
static void sdb_text_poke_source(const sdb_text_line *L)
{
    if (!L->ram) return;
    uint8_t buf[64];
    if (L->n > sizeof buf) return;
    for (size_t i = 0; i < L->n; i++) {
        uint8_t v;
        if (!cyc_mod_peek_ok((uint16_t)(L->ram + i), &v)) return;
        buf[i] = v;
    }
    if (sdb_text_crc32(buf, L->n) != L->crc) return;
    size_t span = L->n > L->m ? L->n : L->m;
    for (size_t i = 0; i < span; i++)
        cyc_mod_poke((uint16_t)(L->ram + i), i < L->m ? L->en[i] : 0);
}

void sdb_text_frame_end(void *ctx)
{
    (void)ctx;
    if (!s_selected || !s_applied || !s_lines || !s_n_lines) return;

    size_t len = 0;
    const uint8_t *ciram = cyc_ppu_ciram(&len);
    if (!ciram || len < 1024) return;

    uint8_t buf[64];
    for (size_t i = 0; i < s_n_lines; i++) {
        const sdb_text_line *L = &s_lines[i];
        size_t off = (size_t)L->nt * 1024u + (size_t)L->row * 32u + L->col;
        size_t span = L->n > L->m ? L->n : L->m;
        if (span > sizeof buf || off + span > len) continue;
        if (!sdb_text_line_matches(L, ciram, off)) continue;
        if (L->ram && sdb_text_line_is_orig(L, ciram, off)) sdb_text_poke_source(L);
        memset(buf, 0, span);
        memcpy(buf, L->en, L->m);
        if (!cyc_mod_ciram_upload(off, buf, span))
            return;
    }
}

/* The Latin set, as it sits at the tile indices the patch writes them to:
 * CHR bank 0, tiles 208-233 = A-Z, 234-243 = 0-9, 244 = -, 245 = .,
 * 246 = :, 247 = ?, 248 = space (the USA build's own font layout, measured
 * by rendering its CHR). Each entry is the 16-byte 2bpp tile; these shapes
 * are OURS, drawn to fit the slot, not extracted glyph outlines. The top
 * half and the bottom half (464-504) carry the same glyphs.
 *
 * The glyphs occupy rows 0-6 and ROW 7 IS ALWAYS BLANK, which is the game's
 * own font metric -- its kana sit in rows 0-6 and leave row 7 empty. That is
 * not a style choice: the roster (rows 14-19) and the match HUD (rows 2-4)
 * stack text on an 8-pixel pitch, so a full-height glyph touches the row
 * below it and six names read as one merged block. Measured on the England
 * roster: with a glyph that used row 7, "KUNIO" ended in the same columns
 * "HIROSHI" started in, and the two joined into a continuous vertical bar.
 * A 5x7 shape in a 5-pixel column (bits 6..2) keeps the blank row and reads
 * cleanly at both the 16-pixel pitch of the menu screens and the 8 of these. */
static const uint8_t SDB_FONT_LATIN[][16] = {
    /* A (208) */ { 0x38,0x44,0x44,0x7c,0x44,0x44,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* B */ { 0x78,0x44,0x44,0x78,0x44,0x44,0x78,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* C */ { 0x38,0x44,0x40,0x40,0x40,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* D */ { 0x78,0x44,0x44,0x44,0x44,0x44,0x78,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* E */ { 0x7c,0x40,0x40,0x78,0x40,0x40,0x7c,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* F */ { 0x7c,0x40,0x40,0x78,0x40,0x40,0x40,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* G */ { 0x38,0x44,0x40,0x5c,0x44,0x44,0x3c,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* H */ { 0x44,0x44,0x44,0x7c,0x44,0x44,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* I */ { 0x38,0x10,0x10,0x10,0x10,0x10,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* J */ { 0x1c,0x08,0x08,0x08,0x08,0x48,0x30,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* K */ { 0x44,0x48,0x50,0x60,0x50,0x48,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* L */ { 0x40,0x40,0x40,0x40,0x40,0x40,0x7c,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* M */ { 0x44,0x6c,0x54,0x54,0x44,0x44,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* N */ { 0x44,0x64,0x54,0x4c,0x44,0x44,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* O */ { 0x38,0x44,0x44,0x44,0x44,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* P */ { 0x78,0x44,0x44,0x78,0x40,0x40,0x40,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* Q */ { 0x38,0x44,0x44,0x44,0x54,0x48,0x34,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* R */ { 0x78,0x44,0x44,0x78,0x50,0x48,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* S */ { 0x3c,0x40,0x40,0x38,0x04,0x04,0x78,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* T */ { 0x7c,0x10,0x10,0x10,0x10,0x10,0x10,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* U */ { 0x44,0x44,0x44,0x44,0x44,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* V */ { 0x44,0x44,0x44,0x44,0x44,0x28,0x10,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* W */ { 0x44,0x44,0x44,0x54,0x54,0x6c,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* X */ { 0x44,0x44,0x28,0x10,0x28,0x44,0x44,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* Y */ { 0x44,0x44,0x28,0x10,0x10,0x10,0x10,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* Z (233) */ { 0x7c,0x04,0x08,0x10,0x20,0x40,0x7c,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 0 (234) */ { 0x38,0x44,0x4c,0x54,0x64,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 1 */ { 0x10,0x30,0x10,0x10,0x10,0x10,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 2 */ { 0x38,0x44,0x04,0x08,0x10,0x20,0x7c,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 3 */ { 0x7c,0x08,0x10,0x08,0x04,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 4 */ { 0x08,0x18,0x28,0x48,0x7c,0x08,0x08,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 5 */ { 0x7c,0x40,0x78,0x04,0x04,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 6 */ { 0x18,0x20,0x40,0x78,0x44,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 7 */ { 0x7c,0x04,0x08,0x10,0x20,0x20,0x20,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 8 */ { 0x38,0x44,0x44,0x38,0x44,0x44,0x38,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* 9 (243) */ { 0x38,0x44,0x44,0x3c,0x04,0x08,0x30,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* - (244) */ { 0x00,0x00,0x00,0x7c,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* . (245) */ { 0x00,0x00,0x00,0x00,0x00,0x30,0x30,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* : (246) */ { 0x00,0x30,0x30,0x00,0x30,0x30,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* ? (247) */ { 0x38,0x44,0x04,0x08,0x10,0x00,0x10,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    /* space (248) */ { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
};

static int lang_is_english(const char *v)
{
    if (!v || !*v) return 0;
    while (isspace((unsigned char)*v)) v++;
    return !strcasecmp(v, "en") || !strcasecmp(v, "english") ||
           !strcasecmp(v, "en-us") || !strcasecmp(v, "en-US");
}

static int lang_is_default(const char *v)
{
    /* Anything that is not English is "the cartridge's own language". The
     * option handler refuses unknown words on the command line; the
     * environment is read leniently, which is the same reading
     * SDB_OVERSCAN gets. */
    return !lang_is_english(v);
}

/* Load the English table beside the executable, the same way the cheat file is
 * found (text/<game>.en.txt, ../text/<game>.en.txt). Each line is
 *
 *     NT <nt> <row> <col> [@<ram>] = <len>:<crc32> | <English>
 *
 * `nt` is the nametable (0 or 1), `row`/`col` the tile cell the run starts at,
 * and `len:crc32` is the length in cells and the CRC-32 of the run the game
 * wrote there in Japanese -- it is the gate that stops the English landing on
 * a screen that put something else in those cells. The gate is a hash, not the
 * tiles: the tree carries no ROM-derived bytes. The optional `@<ram>` is the
 * CPU RAM address of the game's own copy of that run, for a row the game
 * redraws from a buffer (the match HUD); see sdb_text_poke_source(). '#' and
 * ';' start a comment. A sidecar in the wrong shape is reported and not
 * applied, so a broken table is loud rather than half-written. */
static int sdb_text_load_sidecar(void)
{
    const char *game = cyc_native_display_name;
    char names[4][1024];
    int n = 0;
    if (game && *game) {
        snprintf(names[n++], sizeof names[0], "text/%s.en.txt", game);
        snprintf(names[n++], sizeof names[0], "../text/%s.en.txt", game);
    }
    snprintf(names[n++], sizeof names[0], "text/sdb_text_jp_en.txt");
    snprintf(names[n++], sizeof names[0], "../text/sdb_text_jp_en.txt");

    FILE *f = NULL;
    for (int i = 0; i < n; i++) {
        f = fopen(names[i], "rb");
        if (f) break;
    }
    if (!f) return 0;

    size_t cap = 0, len = 0;
    char line[4096];
    int lineno = 0;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        char *p = line;
        while (isspace((unsigned char)*p)) p++;
        if (!*p || *p == '#' || *p == ';') continue;

        unsigned nt = 0, row = 0, col = 0;
        if (sscanf(p, "NT %u %u %u", &nt, &row, &col) != 3) {
            fprintf(stderr, "text: %s:%d: not \"NT <nt> <row> <col> [@<ram>] = <len>:<crc32> | <english>\"\n",
                    names[0], lineno);
            goto fail;
        }
        char *eq = strchr(p, '=');
        char *bar = eq ? strchr(eq, '|') : NULL;
        if (!eq || !bar) {
            fprintf(stderr, "text: %s:%d: needs '=' and '|'\n", names[0], lineno);
            goto fail;
        }
        /* Optional "@XXXX" before the '=': the CPU RAM address of the game's
         * own copy of the run. Absent means "this screen is drawn from ROM and
         * the nametable override is enough". */
        unsigned ram = 0;
        {
            char *at = memchr(p, '@', (size_t)(eq - p));
            if (at) {
                if (sscanf(at + 1, "%x", &ram) != 1 || ram == 0 || ram >= 0x800) {
                    fprintf(stderr, "text: %s:%d: \"@\" needs a CPU RAM address (0001-07FF)\n",
                            names[0], lineno);
                    goto fail;
                }
            }
        }
        /* The run the game wrote there, as a length and a CRC-32, measured
         * off that run by tools/text/mk_sidecar.py. Hashing is the gate:
         * every cell must be the Japanese run for the substitution to fire,
         * and the tree carries no tile bytes to do it. */
        unsigned run_len = 0, run_crc = 0;
        {
            char spec[64];
            char *q = eq + 1;
            while (q < bar && isspace((unsigned char)*q)) q++;
            size_t slen = (size_t)(bar - q);
            if (slen >= sizeof spec || slen == 0) {
                fprintf(stderr, "text: %s:%d: bad substitution gate\n", names[0], lineno);
                goto fail;
            }
            memcpy(spec, q, slen);
            spec[slen] = '\0';
            if (sscanf(spec, "%u:%8x", &run_len, &run_crc) != 2 ||
                run_len == 0 || run_len > 32) {
                fprintf(stderr, "text: %s:%d: gate needs <len>:<crc32> (len 1..32)\n",
                        names[0], lineno);
                goto fail;
            }
        }
        uint8_t *en = NULL;
        size_t n_en = 0;
        char *e = bar + 1;
        while (isspace((unsigned char)*e)) e++;
        char *end = e + strlen(e);
        while (end > e && isspace((unsigned char)end[-1])) end--;
        n_en = (size_t)(end - e);
        en = malloc(n_en ? n_en : 1);
        if (!en) goto fail;
        for (size_t k = 0; k < n_en; k++) {
            uint8_t t = sdb_text_latin(e[k]);
            if (!t) {
                fprintf(stderr, "text: %s:%d: \"%c\" is not in the Latin font\n",
                        names[0], lineno, e[k]);
                free(en);
                goto fail;
            }
            en[k] = t;
        }
        if (nt > 1 || row > 29 || col > 31 || col + ((size_t)run_len > n_en ? (size_t)run_len : n_en) > 32) {
            fprintf(stderr, "text: %s:%d: nt %u row %u col %u does not fit a 32x30 nametable\n",
                    names[0], lineno, nt, row, col);
            free(en);
            goto fail;
        }
        if (len + 1 > cap) {
            cap = cap ? cap * 2 : 32;
            sdb_text_line *nl = realloc(s_lines, cap * sizeof *nl);
            if (!nl) { free(en); goto fail; }
            s_lines = nl;
        }
        s_lines[len].nt = (uint8_t)nt;
        s_lines[len].row = (uint8_t)row;
        s_lines[len].col = (uint8_t)col;
        s_lines[len].crc = (uint32_t)run_crc;
        s_lines[len].n = run_len;
        s_lines[len].en = en;
        s_lines[len].m = n_en;
        s_lines[len].ram = (uint16_t)ram;
        len++;
    }
    fclose(f);
    s_n_lines = len;
    return len > 0;

fail:
    if (s_lines) {
        for (size_t i = 0; i < s_n_lines; i++) free(s_lines[i].en);
        free(s_lines);
        s_lines = NULL;
    }
    s_n_lines = 0;
    fclose(f);
    return 0;
}

static int sdb_text_apply(void)
{
    /* Only the JP build has kana to replace. The USA build's text is
     * already Latin, so an English selection there is a reported no-op,
     * mirroring the cheat file rule: a build whose file does not exist
     * runs without the feature rather than arming the other one's map. */
    const char *game = cyc_native_display_name;
    int is_jp = game && strstr(game, "Nekketsu") != NULL;
    if (!is_jp) {
        fprintf(stderr, "text: %s is already Latin; English selection is a no-op\n",
                game ? game : "(unnamed)");
        return 0;
    }

    size_t payload_size = cyc_mod_copy_cart_payload(NULL, 0);
    if (!payload_size) {
        fprintf(stderr, "text: cartridge payload is not loaded yet\n");
        return 0;
    }
    uint8_t *payload = malloc(payload_size);
    if (!payload) {
        fprintf(stderr, "text: out of memory for payload copy\n");
        return 0;
    }
    if (cyc_mod_copy_cart_payload(payload, payload_size) != payload_size) {
        fprintf(stderr, "text: payload copy refused\n");
        free(payload);
        return 0;
    }

    /* Font only: paste the Latin glyphs into the kana slots of CHR banks 0-4.
     * The payload layout is PRG (131072) then CHR (131072); CHR bank b
     * starts at prg_len + b*8192. PRG bytes are left untouched here, so the
     * data-only payload's code-map check passes -- the strings go through the
     * PPU write hook instead (the recompiler folds them into compiled C
     * constants, so neither the payload nor ROM read substitution can reach
     * them). */
    size_t prg_len = 131072;
    const size_t glyphs = sizeof SDB_FONT_LATIN / sizeof SDB_FONT_LATIN[0];
    /* The kana font is not in one bank. It sits in CHR banks 0-4 at BOTH
     * pattern tables, and in banks 5 and 12 at the upper one (the text screens
     * map those, which is why patching banks 0-4 alone left the mode-select
     * screen in Japanese). So the patch looks for the font instead of naming
     * banks: a half whose 41 slots mostly equal CHR bank 0's own kana run is a
     * copy of the font, and every copy gets the Latin glyphs. The two
     * populations are far apart -- copies match 28-41 of 41, art matches 0 --
     * so the threshold is not a tuning knob. */
    uint8_t *chr = payload + prg_len;
    const size_t ref_lo = (size_t)SDB_FONT_TILE_FIRST * 16u;
    const size_t ref_hi = (size_t)SDB_FONT_TILE2_FIRST * 16u;
    /* Snapshot the reference first: the scan patches as it goes, and comparing
     * against a half that has already been overwritten finds nothing. */
    uint8_t ref_tiles[2][41][16];
    for (int half = 0; half < 2; half++) {
        size_t ref = half ? ref_hi : ref_lo;
        for (size_t i = 0; i < glyphs; i++)
            memcpy(ref_tiles[half][i], chr + ref + i * 16, 16);
    }
    long written = 0;
    int halves = 0;
    for (int bank = 0; bank < 16; bank++) {
        for (int half = 0; half < 2; half++) {
            size_t base = (size_t)bank * 8192u;
            size_t ref = half ? ref_hi : ref_lo;
            int match = 0;
            for (size_t i = 0; i < glyphs; i++)
                if (memcmp(chr + base + (ref + i * 16), ref_tiles[half][i], 16) == 0)
                    match++;
            if (match < (int)(glyphs * 2 / 3)) continue;
            halves++;
            for (size_t i = 0; i < glyphs; i++) {
                memcpy(chr + base + ref + i * 16, SDB_FONT_LATIN[i], 16);
                written += 16;
            }
        }
    }
    if (!halves) {
        fprintf(stderr, "text: no kana font found in CHR; the cartridge is not the one "
                        "this table was measured on\n");
        free(payload);
        return 0;
    }

    if (!cyc_mod_apply_cart_data_payload(payload, payload_size)) {
        fprintf(stderr, "text: font payload refused (geometry does not match); running stock JP\n");
        free(payload);
        return 0;
    }

    s_patched_bytes = written;
    s_font_halves = halves;
    s_applied = 1;
    return 1;
}

/* Report whether an English table loaded, without applying anything: the
 * strings are substituted from CIRAM at frame end, because the recompiler
 * folds them into compiled C constants and neither the payload nor ROM read
 * substitution can reach them. */
static int sdb_text_sidecar_present(void)
{
    return s_n_lines > 0;
}

int sdb_text_option(const char *name, const char *value)
{
    if (!name) return -1;
    if (strcmp(name, "--language") == 0) {
        if (!value || !*value) {
            fprintf(stderr, "--language needs a value: japanese or english\n");
            return 0;
        }
        if (lang_is_english(value)) { s_selected = 1; s_cli_set = 1; return 1; }
        if (!strcasecmp(value, "jp") || !strcasecmp(value, "japanese")) {
            s_selected = 0;
            s_cli_set = 1;
            return 1;
        }
        fprintf(stderr, "--language: japanese or english, got \"%s\"\n", value);
        return 0;
    }
    if (strcmp(name, "--no-language") == 0) {
        s_selected = 0;
        s_cli_set = 1;
        return 1;
    }
    return -1;
}

int sdb_text_power_on(void)
{
    /* The command line beats the launcher, the launcher beats the default --
     * the same asymmetry every other host option here has. The launcher's
     * choice arrives as SDB_LANGUAGE (patches/005), so it must not overwrite a
     * --language already given: options run before power_on. */
    const char *env = getenv("SDB_LANGUAGE");
    if (!s_cli_set && env && *env) s_selected = lang_is_english(env) ? 1 : 0;

    if (!s_selected) {
        return 0;
    }
    s_patched_bytes = 0;
    /* The font goes through the data-only payload; the strings are rewritten
     * from CIRAM at frame_end (the recompiler folds them into compiled C
     * constants, so neither the payload nor ROM read substitution can reach
     * them). */
    int applied = sdb_text_apply();
    if (applied) sdb_text_load_sidecar();
    if (applied && !sdb_text_sidecar_present())
        fprintf(stderr, "text: font patched; no usable English table beside the "
                        "executable, so the strings stay Japanese\n");
    if (applied) {
        if (s_trace)
            fprintf(stderr, "text: English patch applied (%ld bytes in %d font halves, "
                            "%zu strings), native execution kept\n",
                    s_patched_bytes, s_font_halves, s_n_lines);
        return 1;
    }
    fprintf(stderr, "text: English patch failed; running stock Japanese\n");
    return 0;
}

void sdb_text_set_trace(int on) { s_trace = on; }

void sdb_text_report(void)
{
    if (s_trace)
        fprintf(stderr, "text: English %s\n", s_applied ? "applied" : "not applied");
}
