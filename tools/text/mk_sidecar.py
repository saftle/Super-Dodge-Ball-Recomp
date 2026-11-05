#!/usr/bin/env python3
"""Build text/sdb_text_jp_en.txt from a --frame-log capture of the JP build.

Every line of the sidecar is a nametable substitution:

    NT <nt> <row> <col> [@<ram>] = <len>:<crc32hex> | <English>

`len:crc32` is the length (in cells) and CRC-32 of the run the game itself
wrote there -- it is the gate that stops the English landing on a screen
that put something else in those cells. The gate is a hash, not the bytes:
the repository carries no ROM-derived bytes, so a screen that reuses these
cells is found by hashing whatever the nametable holds and comparing, which
is the same test without shipping the cartridge's text. Edit TRANSLATIONS
below and re-run to regenerate.

`@<ram>` is added automatically when the run is also found in CPU RAM at that
frame, exactly once: the game keeps its own copy of the row in a buffer and
copies it back to the nametable every few frames, which overwrites a
nametable-only substitution. Only the match HUD does this; every other screen is
drawn from ROM once and gets no `@`. A run that is absent from RAM, or appears
in more than one place, gets no `@` -- an ambiguous hit is not evidence of a
buffer, and poking the wrong address would write Latin tiles into game state.

A seventh element on an entry forces the address instead of discovering it. That
is for the one case the search cannot resolve by construction: a mirror match,
where both teams are the same team and the same name sits in both buffers. The
two hits are then not ambiguous, they are the answer, and the entry says which
column it belongs to.

An eighth element says "this run is not here, it is there": the entry is
written at its own cells but gated on the run found at `src=(frame, row, col)`,
and the run's length is measured there. The match HUD needs it because the name
it shows is the roster's own run, cell for cell -- the game copies it out of the
same table -- so the roster is where the Japanese can be read and the HUD is
only where it is written.

    python3 tools/text/mk_sidecar.py /tmp/jp_fl.bin
"""
import binascii
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "widescreen"))
import cycframe  # noqa: E402

# (frame, nt, row, col, span, English[, ram[, src]])
#
# The frame number is only the screen the run was read off -- it is not part of
# the output. `span` is how many nametable cells the Japanese run occupies; the
# English may be longer, and it then extends past the run into blank cells (the
# substitution pads to whichever is longer).
#
# `ram` is almost never written: the game's own copy of a run is discovered by
# searching CPU RAM, and only a run that exists twice (a mirror match) needs to
# be told which copy belongs to the column it is substituting.
TRANSLATIONS = [
    # --- frame 70: mode select + difficulty -------------------------------
    # The mode lines run to the game's own "(", "1P PLAY" and ")" tiles, so
    # the whole line is replaced rather than just the kana run -- otherwise
    # the English abuts the bracket.
    (70, 0, 5, 6, 21, "SELECT GAME MODE"),
    (70, 0, 8, 6, 21, "EXHIBITION (1P PLAY)"),
    (70, 0, 10, 6, 21, "VERSUS (2P PLAY)"),
    (70, 0, 12, 6, 21, "CLUB (1-4P PLAY)"),
    (70, 0, 23, 7, 19, "SELECT DIFFICULTY"),
    (70, 0, 26, 6, 4, "EASY"),
    (70, 0, 26, 14, 6, "NORMAL"),
    (70, 0, 26, 21, 6, "HARD"),

    # --- frame 78: stage card --------------------------------------------
    (78, 0, 4, 7, 19, "EXHIBITION (1P PLAY)"),
    (78, 0, 8, 12, 8, "NEKKETSU HIGH"),
    (78, 0, 14, 9, 14, "NIPPON HANAZONO HIGH"),
    (78, 0, 26, 10, 10, "DIFFICULTY: NORMAL"),

    # --- frame 264: difficulty select, alternate layout (Layout C) -------
    # Same screen as frame 70 but the options land at different columns:
    # the label "DIFF:" at col 10 (5 cells) and the value "EASY" at col 17
    # (4 cells). The CRC of the Japanese run is the gate; column is part of
    # the key so the same Japanese at a different column needs its own entry.
    (264, 0, 26, 10, 5, "DIFF:"),
    (264, 0, 26, 17, 4, "EASY"),

    # --- frame 100: team select ------------------------------------------
    (100, 0, 3, 7, 19, "CHANGE POSITIONS?"),
    (100, 0, 5, 15, 2, "YES"),
    (100, 0, 6, 15, 3, "NO"),
    (100, 0, 9, 4, 8, "NEKKETSU"),
    (100, 0, 9, 20, 8, "HANAZONO"),
    (100, 0, 12, 2, 12, "NAME  POSITION"),
    (100, 0, 12, 18, 12, "NAME  POSITION"),
    (100, 0, 14, 2, 3, "KUNIO"),
    (100, 0, 14, 18, 2, "RIKI"),
    (100, 0, 15, 2, 3, "HIROSHI"),
    (100, 0, 15, 18, 3, "TOORU"),
    (100, 0, 16, 2, 4, "KOSHI"),
    (100, 0, 16, 18, 3, "AKIRA"),
    (100, 0, 17, 2, 4, "ICHIROU"),
    (100, 0, 17, 18, 4, "MASAHIKO"),
    (100, 0, 18, 2, 4, "SHINICHI"),
    (100, 0, 18, 18, 4, "NARITAKA"),
    (100, 0, 19, 2, 4, "MITSUHIRO"),
    (100, 0, 19, 18, 5, "SHINTAROU"),

    # --- the match HUD ------------------------------------------------
    # Not here: the HUD shows three of a team's six names, so it needs every
    # name of every team in every row. That table is HUD_NAMES below, and the
    # entries it makes are generated rather than written out.

    # --- the seven stage cards: the opponent's name ----------------------
    # Row 14, and the column moves with the length of the name because the
    # game centres it: five cells for ENGLAND, seven for ICELAND. The English
    # is written from the run's first cell, so a longer word simply extends
    # into the blank cells to its right -- measured free on every card.
    (1832, 0, 14, 13, 5, "ENGLAND"),
    (3481, 0, 14, 14, 4, "INDIA"),
    (4813, 0, 14, 12, 7, "ICELAND"),
    (6554, 0, 14, 13, 6, "CHINA"),
    (9050, 0, 14, 14, 3, "USSR"),
    (9898, 0, 14, 14, 4, "AFRICA"),
    (11553, 0, 14, 14, 4, "AMERICA"),

    # --- the seven team-select screens: the same name, in the VS line ----
    (1847, 0, 9, 21, 5, "ENGLAND"),
    (3524, 0, 9, 22, 4, "INDIA"),
    (4890, 0, 9, 20, 7, "ICELAND"),
    (6614, 0, 9, 21, 6, "CHINA"),
    (9095, 0, 9, 22, 3, "USSR"),
    (9964, 0, 9, 22, 4, "AFRICA"),
    (11605, 0, 9, 22, 4, "AMERICA"),

    # --- the seven rosters: six opponent names, column 18 ----------------
    # The position digits beside them are sprites, not tiles, and sit at
    # column 27, so a name has columns 18-26 to itself.
    (1847, 0, 14, 18, 5, "JAMES"),
    (1847, 0, 15, 18, 4, "SCOTT"),
    (1847, 0, 16, 18, 5, "HOWARD"),
    (1847, 0, 17, 18, 5, "GEORGE"),
    (1847, 0, 18, 18, 5, "ROBERT"),
    (1847, 0, 19, 18, 5, "RICHARD"),

    (3524, 0, 14, 18, 5, "RAHMAN"),
    (3524, 0, 15, 18, 5, "MUHAMMAD"),
    (3524, 0, 16, 18, 5, "SATTAR"),
    (3524, 0, 17, 18, 4, "HEDDA"),
    (3524, 0, 18, 18, 5, "AFDARA"),
    (3524, 0, 19, 18, 5, "SULTAN"),

    (4890, 0, 14, 18, 5, "HEILMANN"),
    (4890, 0, 15, 18, 5, "RIMSSON"),
    (4890, 0, 16, 18, 5, "JOHANSEN"),
    (4890, 0, 17, 18, 4, "NAIMANN"),
    (4890, 0, 18, 18, 5, "THORSEN"),
    (4890, 0, 19, 18, 5, "KEKKONEN"),

    (6614, 0, 14, 18, 5, "LAOCHEN"),
    (6614, 0, 15, 18, 5, "WENHAO"),
    (6614, 0, 16, 18, 5, "LIFAN"),
    (6614, 0, 17, 18, 5, "DAWEI"),
    (6614, 0, 18, 18, 5, "SHAOCHIN"),
    (6614, 0, 19, 18, 5, "YUNTSAI"),

    (9095, 0, 14, 18, 5, "MORDOV"),
    (9095, 0, 15, 18, 5, "KORIANOV"),
    (9095, 0, 16, 18, 5, "MIRENIN"),
    (9095, 0, 17, 18, 5, "IRUCHOV"),
    (9095, 0, 18, 18, 5, "ROFSKY"),
    (9095, 0, 19, 18, 5, "MALENKOV"),

    (9964, 0, 14, 18, 5, "NJOMO"),
    (9964, 0, 15, 18, 3, "MBA"),
    (9964, 0, 16, 18, 5, "BILIMANA"),
    (9964, 0, 17, 18, 5, "MIKOMBE"),
    (9964, 0, 18, 18, 5, "NIPALERE"),
    (9964, 0, 19, 18, 4, "MOKKI"),

    (11605, 0, 14, 18, 5, "WILLIAM"),
    (11605, 0, 15, 18, 4, "JOHN"),
    (11605, 0, 16, 18, 4, "MICHAEL"),
    (11605, 0, 17, 18, 5, "RANDY"),
    (11605, 0, 18, 18, 3, "BILL"),
    (11605, 0, 19, 18, 5, "STEVE"),

    # The match HUD is not a list of lines: see HUD_NAMES below.
]


# --- the match HUD ------------------------------------------------------
# The HUD shows three of a team's six players, in the order the roster picked
# them, so a name can turn up in any of the three rows. Every name of every
# team therefore needs an entry in every row: 6 names x 3 rows x 10 team
# columns = 180 entries, against the 30 the seven matches happened to show.
#
# THE HUD'S RUN IS THE ROSTER'S RUN. Measured cell for cell on the JP capture:
# the game copies the name straight out of the same table the roster screen
# draws from, so `こ う し` at roster row 16 is the same four tiles at HUD row
# 2. Each entry therefore takes its gate from the roster cell it names (the
# `src` element) instead of repeating a hash, and its English is written as a
# PREFIX of the roster's English. That is the guarantee this table exists to
# keep: the two screens can never disagree the way the roster's "MICHAEL" and
# the HUD's "MIKE" did.
#
# THE FIELD IS FIVE CELLS WIDE in both columns -- the left names sit at columns
# 3-7 and the right at 17-21, because the health bar starts at column 8 and 22
# -- so a short form is at most five characters. The name is left-aligned at
# its column; the "1" and "C" markers the game draws at columns 2 and 16 are
# its own glyphs, outside the patched range, and appear and disappear (the "1"
# marks the player holding the ball, the "C" the captain from the second round
# on), so they are not part of a run.
#
# THE LEFT COLUMN is the player's team and in 1P play is only ever NEKKETSU.
# THE RIGHT COLUMN is the opponent; the mirror match puts NEKKETSU there too,
# which is why that team is listed twice.
HUD_LEFT = (100, 2)
HUD_RIGHT = [
    (100, 18),    # HANAZONO
    (1847, 18),   # ENGLAND
    (3524, 18),   # INDIA
    (4890, 18),   # ICELAND
    (6614, 18),   # CHINA
    (9095, 18),   # USSR
    (9964, 18),   # AFRICA
    (11605, 18),  # AMERICA
    (100, 2),     # the mirror match: the same team again, on the right
]

# (roster frame, roster column) -> [(roster name, HUD characters), ...], in
# roster order, i.e. rows 14-19. The name must equal the roster entry's
# English (checked), and the HUD form is its first `HUD characters`.
HUD_NAMES = {
    (100, 2): [("KUNIO", 5), ("HIROSHI", 4), ("KOSHI", 5),
               ("ICHIROU", 4), ("SHINICHI", 4), ("MITSUHIRO", 5)],
    (100, 18): [("RIKI", 4), ("TOORU", 5), ("AKIRA", 5),
                ("MASAHIKO", 4), ("NARITAKA", 4), ("SHINTAROU", 4)],
    (1847, 18): [("JAMES", 5), ("SCOTT", 5), ("HOWARD", 5),
                 ("GEORGE", 5), ("ROBERT", 5), ("RICHARD", 5)],
    (3524, 18): [("RAHMAN", 5), ("MUHAMMAD", 5), ("SATTAR", 5),
                 ("HEDDA", 5), ("AFDARA", 5), ("SULTAN", 5)],
    (4890, 18): [("HEILMANN", 5), ("RIMSSON", 5), ("JOHANSEN", 5),
                 ("NAIMANN", 5), ("THORSEN", 5), ("KEKKONEN", 5)],
    (6614, 18): [("LAOCHEN", 5), ("WENHAO", 5), ("LIFAN", 5),
                 ("DAWEI", 5), ("SHAOCHIN", 5), ("YUNTSAI", 5)],
    (9095, 18): [("MORDOV", 5), ("KORIANOV", 5), ("MIRENIN", 5),
                 ("IRUCHOV", 5), ("ROFSKY", 5), ("MALENKOV", 5)],
    (9964, 18): [("NJOMO", 5), ("MBA", 3), ("BILIMANA", 5),
                 ("MIKOMBE", 5), ("NIPALERE", 5), ("MOKKI", 5)],
    (11605, 18): [("WILLIAM", 5), ("JOHN", 4), ("MICHAEL", 5),
                  ("RANDY", 5), ("BILL", 4), ("STEVE", 5)],
}

# The three HUD rows' buffers, per column: the game keeps each row in its own
# 8-byte buffer and copies it to the nametable every few frames, so a
# nametable write alone loses. The left buffer holds `name 00 f9 f9 f9` (the
# bar's tiles follow the name), the right one `name 00 00 ...`.
HUD_ROWS = (2, 3, 4)
HUD_RAM_LEFT = (0x010b, 0x012b, 0x014b)
HUD_RAM_RIGHT = (0x0119, 0x0139, 0x0159)
HUD_COL_LEFT = 3
HUD_COL_RIGHT = 17
HUD_WIDTH = 5


def hud_entries(ciram, roster):
    """Expand HUD_NAMES into sidecar entries.

    `roster` maps (frame, row, col) -> the English the roster entry writes
    there; it is what makes the prefix rule checkable rather than a promise.
    """
    out = []
    columns = (([HUD_LEFT], HUD_COL_LEFT, HUD_RAM_LEFT),
               (HUD_RIGHT, HUD_COL_RIGHT, HUD_RAM_RIGHT))
    for teams, hud_col, rams in columns:
        for frame, col in teams:
            for i, (name, hud_len) in enumerate(HUD_NAMES[(frame, col)]):
                row = 14 + i
                base = row * 32 + col
                span = 0
                while col + span < 32 and ciram[frame][base + span]:
                    span += 1
                if span < 2:
                    sys.exit("hud: roster f%d r%d c%d has a %d-cell run"
                             % (frame, row, col, span))
                known = roster.get((frame, row, col))
                if known != name:
                    sys.exit("hud: f%d r%d c%d is %r in the roster, %r here"
                             % (frame, row, col, known, name))
                if not 1 <= hud_len <= min(HUD_WIDTH, len(name)):
                    sys.exit("hud: %s: %d of %d characters does not fit"
                             % (name, hud_len, len(name)))
                for hrow, ram in zip(HUD_ROWS, rams):
                    out.append((frame, 0, hrow, hud_col, span, name[:hud_len],
                                ram, (frame, row, col)))
    return out


def find_source(ram, orig):
    """Where in CPU RAM the game keeps its own copy of this run, or None.

    The buffer entry is `[marker][run][0]`, so the byte before the run is a
    marker or a blank and never a glyph -- that is the only structural check
    available, and it is what keeps a coincidental match in unrelated data from
    being poked with English. Ambiguous (more than one hit) is treated as
    "no buffer": a hit that cannot be told apart from another is not evidence.
    """
    key = orig.rstrip(b"\x00")
    if len(key) < 2:
        return None, 0
    hits = []
    i = ram.find(key)
    while i >= 0:
        hits.append(i)
        i = ram.find(key, i + 1)
    if len(hits) != 1:
        return None, len(hits)
    off = hits[0]
    if off == 0:
        return None, 1
    prev = ram[off - 1]
    if 0xD0 <= prev <= 0xF8:          # a glyph: we are inside a longer run
        return None, 1
    return off, 1


def main():
    log = sys.argv[1] if len(sys.argv) > 1 else "/tmp/jp_fl.bin"
    out = pathlib.Path(__file__).resolve().parents[2] / "text" / "sdb_text_jp_en.txt"

    frames = {t[0] for t in TRANSLATIONS}
    ciram, ram = {}, {}
    for r in cycframe.records(log, want=("frame", "ciram", "ram")):
        if r.frame in frames:
            ciram[r.frame] = r.ciram
            ram[r.frame] = r.ram
    missing = frames - ciram.keys()
    if missing:
        sys.exit("frames not in %s: %s" % (log, sorted(missing)))

    lines = [
        "# English substitutions for the Japanese build.",
        "#",
        "# One line per run of text:",
        "#   NT <nt> <row> <col> [@<ram>] = <len>:<crc32hex> | <English>",
        "#",
        "# len:crc32hex is the length in cells, and the CRC-32, of the run",
        "# the game itself wrote there in Japanese. It is the gate: the",
        "# English is only written while those cells hash to it, so a screen",
        "# that reuses the cells for something else is left alone. The hash",
        "# is the cartridge's own text as a number, not as bytes -- the tree",
        "# carries no ROM-derived bytes.",
        "# The English may be longer than the run; it then extends into the",
        "# blank cells to the right.",
        "#",
        "# @<ram> is the CPU RAM address of the game's own copy of the run. The",
        "# match HUD is held in a buffer and copied back to the nametable every",
        "# few frames, so a nametable write alone loses to that copy; the buffer",
        "# is written too, and then the copy is English. Screens drawn once from",
        "# ROM carry no @.",
        "#",
        "# The match HUD's names are the roster's own names cut to the five cells",
        "# the field has, so the two screens always show the same name -- the",
        "# roster's or a longer one -- and never 'MICHAEL' against 'MIKE'.",
        "#",
        "# Generated by tools/text/mk_sidecar.py -- edit TRANSLATIONS there.",
        "",
    ]
    roster = {(t[0], t[2], t[3]): t[5] for t in TRANSLATIONS if 14 <= t[2] <= 19}
    entries = list(TRANSLATIONS) + hud_entries(ciram, roster)
    for entry in entries:
        frame, nt, row, col, span, en = entry[:6]
        forced = entry[6] if len(entry) > 6 else None
        src = entry[7] if len(entry) > 7 else None
        if src is not None:
            frame, srow, scol = src
            base = nt * 1024 + srow * 32 + scol
            span = 0
            while scol + span < 32 and ciram[frame][base + span]:
                span += 1
        else:
            base = nt * 1024 + row * 32 + col
        orig = bytes(ciram[frame][base:base + span])
        if not any(orig):
            print("warning: frame %d r%d c%d is all blank; the run cannot hash"
                  " to anything but zeros -- skipped" % (frame, row, col),
                  file=sys.stderr)
            continue
        if len(orig) < 2:
            print("warning: frame %d r%d c%d: a one-cell run is not a gate, skipped"
                  % (frame, row, col), file=sys.stderr)
            continue
        hexs = "%d:%08x" % (len(orig), binascii.crc32(orig))
        addr, nhits = find_source(ram[frame], bytes(orig))
        if forced is not None:
            addr = forced
        field = " @%04x" % addr if addr is not None else ""
        lines.append("NT %d %2d %2d%s = %s | %s" % (nt, row, col, field, hexs, en))
        if addr is not None:
            print("  %-22s -> @%04x%s" % (en[:22], addr,
                                          " (forced)" if forced is not None else ""))
        elif nhits > 1:
            print("  %-22s -> %d RAM hits, ambiguous, no @" % (en[:22], nhits),
                  file=sys.stderr)
        if col + max(span, len(en)) > 32:
            print("warning: f%d r%d c%d: %d chars runs past the row"
                  % (frame, row, col, len(en)), file=sys.stderr)
    out.write_text("\n".join(lines) + "\n")
    print("wrote %s (%d lines)" % (out, len(entries)))


if __name__ == "__main__":
    main()
