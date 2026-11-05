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
only where it is written. The VS team-select screens need it too: both players
may pick the same team, so the left column carries the same runs as the right,
and one measurement per run gates both columns.

    python3 tools/text/mk_sidecar.py /tmp/jp_fl.bin [/tmp/other_fl.bin ...]
    python3 tools/text/mk_sidecar.py --base text/sdb_text_jp_en.txt LOG [LOG ...]

Each log is searched for the frames TRANSLATIONS names; the screens live on
different input vectors, so a menu set that is not reachable in one run can be
measured from one log per vector. If two logs carry the same frame number the
later one wins.

--base keeps every NT line already in that sidecar and only adds or replaces
the entries whose source frames are present in the logs. Use it when the full
played capture that produced the existing CRCs is not at hand -- regenerating
from a different run would rewrite every one of them. The HUD table is left
alone in this mode. **Pass deliberately narrow logs** (`--frame-log-frames F:F`
around the screen being added): a log that also contains an old entry's frame
would re-measure that entry from the wrong picture and replace its CRC.

    python3 tools/text/mk_sidecar.py --left text/sdb_text_jp_en.txt

--left adds the VS team-select screens' left column to an existing sidecar and
touches nothing else. Both players pick on the same screen and may pick the
same team, so a left-column cell holds the same run as the right-hand cell the
sidecar already gates. The gate (length + CRC) is therefore copied from that
right-hand line -- the same measurement at a cell that holds the same bytes --
so no frame log is needed and no existing line changes. The left HUD lines get
the left column's buffer address (`@010b`/`@012b`/`@014b`). The mode is
add-only and idempotent: lines already present are skipped, which is why the
frame-100 NEKKETSU column is not duplicated.
"""
import binascii
import pathlib
import re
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

    # --- the stage-card difficulty line, all three variants --------------
    # The label is "DIFFICULTY", right-aligned to end at col 14 with the value
    # still starting at col 17 (owner's request). The unit writes from a run's
    # first cell and only to the right, so the label entry starts at col 5:
    # the five blank cells before the Japanese label are part of the gated
    # run. That is stricter, not looser -- the padding must still be blank --
    # and it is the only way to grow the line leftwards with the existing
    # one-run primitive.
    #
    # The old 10-cell "DIFFICULTY: NORMAL" at col 10 is dead: the 5-cell label
    # entry ran first and rewrote cols 10-14, so its gate could never match
    # again. It is replaced by the entries below. The values are the same
    # kana runs the frame-70 layout uses, which is why EASY/NORMAL/HARD share
    # their CRCs with the mode-select options -- column is part of the key, so
    # the col-17 copies need their own lines.
    (501, 0, 26, 5, 10, "DIFFICULTY"),   # sdb_jpdiff: EASY stage card
    (501, 0, 26, 17, 4, "EASY"),
    (249, 0, 26, 17, 3, "NORMAL"),       # sdb_jpstage_normal
    (252, 0, 26, 17, 6, "HARD"),         # sdb_jpstage_hard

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

    # --- Bean Ball menus (sdb_jp_beanball) --------------------------------
    # The header is くらぶ かつどう (1-4P PLAY): the run is the decorative icon,
    # the kana, and the player-count tail, measured as one 21-cell line so the
    # tail cannot be left as an orphan "PLAY)". It is written as "CLUB
    # ACTIVITY"; the player count is already on the four options directly
    # below, and the row is left-aligned from the run's start like every other
    # substitution.
    (401, 0, 3, 6, 21, "CLUB ACTIVITY"),

    # Character select: どの選手を操作しますか, one measured 20-cell line
    # (spaces are zero cells, so the run includes them). "WHICH PLAYER TO
    # USE?" is exactly the 20 cells from col 6 to col 25.
    (701, 0, 4, 6, 20, "WHICH PLAYER TO USE?"),
    (701, 0, 7, 12, 8, "NEKKETSU HIGH"),
    # Six names on both sides, the roster's own runs and the roster's English
    # so the two screens cannot disagree.
    (701, 0, 11, 7, 3, "KUNIO"),
    (701, 0, 11, 20, 3, "HIROSHI"),
    (701, 0, 17, 7, 4, "KOSHI"),
    (701, 0, 17, 20, 4, "ICHIROU"),
    (701, 0, 23, 7, 4, "SHINICHI"),
    (701, 0, 23, 20, 4, "MITSUHIRO"),

    # --- two-player (VS) menus (sdb_jp_vs2p) -----------------------------
    # The row-3 header is たいこう しあい = "VS MATCH". Measured as one run
    # including the word space (col 6-16): writing the two kana runs separately
    # would either abut ("VERSUSMATCH") or leave a ragged gap, because the unit
    # only grows a run to the right. The bracket and player count after it are
    # the game's own glyphs, outside the kana range, and stay as drawn.
    (201, 0, 3, 6, 11, "VS MATCH"),

    # The stage/team list: column heads at row 7, then the eight stage names
    # on both sides. The left head starts at col 6, the right at col 19; the
    # 3f cell before a head is the game's selection cursor, so the right-hand
    # entries start one cell later and leave it alone.
    (201, 0, 7, 6, 8, "NEKKETSU"),
    (201, 0, 7, 19, 8, "NEKKETSU"),
    (201, 0, 9, 6, 8, "HANAZONO"),
    (201, 0, 9, 19, 8, "HANAZONO"),
    (201, 0, 11, 6, 5, "ENGLAND"),
    (201, 0, 11, 19, 5, "ENGLAND"),
    (201, 0, 13, 6, 4, "INDIA"),
    (201, 0, 13, 19, 4, "INDIA"),
    (201, 0, 15, 6, 7, "ICELAND"),
    (201, 0, 15, 19, 7, "ICELAND"),
    (201, 0, 17, 6, 6, "CHINA"),
    (201, 0, 17, 19, 6, "CHINA"),
    (201, 0, 19, 6, 3, "USSR"),
    (201, 0, 19, 19, 3, "USSR"),
    (201, 0, 21, 6, 4, "AFRICA"),
    (201, 0, 21, 19, 4, "AFRICA"),
    (201, 0, 23, 6, 4, "AMERICA"),
    (201, 0, 23, 19, 4, "AMERICA"),

    # Mirror match: NEKKETSU on the right too, and the player's own roster in
    # the right-hand column. The story-mode col-18 names do not cover these;
    # the runs are the roster's, so the English is the roster's as well.
    (351, 0, 9, 20, 8, "NEKKETSU"),
    (351, 0, 14, 18, 3, "KUNIO"),
    (351, 0, 15, 18, 3, "HIROSHI"),
    (351, 0, 16, 18, 4, "KOSHI"),
    (351, 0, 17, 18, 4, "ICHIROU"),
    (351, 0, 18, 18, 4, "SHINICHI"),
    (351, 0, 19, 18, 4, "MITSUHIRO"),

    # The match HUD is not a list of lines: see HUD_NAMES below.
]


def left_column_entries(translations=TRANSLATIONS):
    """The VS team-select screens' left column, from the right-hand runs.

    Both players pick on the same screen and may pick the same team, so the
    left column carries exactly the runs the right column does: the player's
    team name in row 9 and its six names in rows 14-19 at column 2. The English
    is the right-hand entry's English and the gate is the right-hand cell
    (`src`); measuring a run once is enough because it is the same run.

    The game centres each team name in its half of row 9, so the left start
    column follows the run's length: 8 - ceil(span/2), measured on every team
    (HANAZONO 4, ENGLAND 5, INDIA 6, ICELAND 4, CHINA 5, USSR 6, AFRICA 6,
    AMERICA 6). Roster names always start at column 2.

    A run whose English already sits at the left cell is skipped: the mirror
    match's right-hand NEKKETSU block is, kana for kana, the frame-100 left
    column, which TRANSLATIONS already covers.
    """
    seen = {(t[1], t[2], t[3], t[5]) for t in translations}
    out = []
    for t in translations:
        frame, nt, row, col, span, en = t[:6]
        if row == 9 and col >= 20:
            lcol = 8 - (span + 1) // 2
            key = (nt, row, lcol, en)
            if key in seen:
                continue
            seen.add(key)
            out.append((frame, nt, row, lcol, span, en, None, (frame, row, col)))
        elif 14 <= row <= 19 and col == 18:
            key = (nt, row, 2, en)
            if key in seen:
                continue
            seen.add(key)
            out.append((frame, nt, row, 2, 0, en, None, (frame, row, col)))
    return out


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
# THE LEFT COLUMN is the player's team and the RIGHT is the opponent, but in a
# two-player match either side can be any team, and the two may be the same.
# The HUD copies the name out of the roster's own table, so a team is named by
# the (frame, column) of its roster run and that pair is the same whichever
# column the HUD shows it in. Both columns therefore iterate the same list.
HUD_TEAMS = [
    (100, 2),     # NEKKETSU
    (100, 18),    # HANAZONO
    (1847, 18),   # ENGLAND
    (3524, 18),   # INDIA
    (4890, 18),   # ICELAND
    (6614, 18),   # CHINA
    (9095, 18),   # USSR
    (9964, 18),   # AFRICA
    (11605, 18),  # AMERICA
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

    `roster` is the set of (frame, row, col, English) the roster entries write;
    it is what makes the prefix rule checkable rather than a promise. It is a
    set, not a map, because a cell can hold one team or another (the VS
    screen's left column is shared by all eight), each with its own gate.
    """
    out = []
    columns = ((HUD_TEAMS, HUD_COL_LEFT, HUD_RAM_LEFT),
               (HUD_TEAMS, HUD_COL_RIGHT, HUD_RAM_RIGHT))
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
                if (frame, row, col, name) not in roster:
                    have = sorted(en for f, r, c, en in roster
                                  if (f, r, c) == (frame, row, col))
                    sys.exit("hud: f%d r%d c%d is %s in the roster, %r here"
                             % (frame, row, col, have or "absent", name))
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


def sidecar_key(line):
    """(nt, row, col, english) for an NT line, or None for anything else."""
    if not line.startswith("NT "):
        return None
    try:
        left, en = line.split("|", 1)
        f = left.split()
        return (int(f[1]), int(f[2]), int(f[3]), en.strip())
    except (ValueError, IndexError):
        return None


_NT_LINE = re.compile(
    r"^NT (\d+)\s+(\d+)\s+(\d+)"
    r"(?:\s+@([0-9a-fA-F]{4}))?\s*=\s*(\d+):([0-9a-fA-F]{8})\s*\|\s*(.*)$")


def parse_nt(line):
    """(nt, row, col, ram, span, crc, english) for an NT line, or None."""
    m = _NT_LINE.match(line)
    if not m:
        return None
    nt, row, col, ram, span, crc, en = m.groups()
    return (int(nt), int(row), int(col),
            int(ram, 16) if ram else None, int(span), crc.lower(), en.strip())


def add_left_column(base):
    """Append the VS screens' left column to an existing sidecar.

    In a VS match both players pick on the same screen and may pick the same
    team, so the left column carries exactly the runs the right column does:
    the team name in row 9 and the six roster names in rows 14-19 at column 2.
    A team name is centred in its half of row 9, at 8 - ceil(span/2) (measured
    on all eight teams: HANAZONO 4, ENGLAND 5, INDIA 6, ICELAND 4, CHINA 5,
    USSR 6, AFRICA 6, AMERICA 6); roster names always start at column 2.

    The gate is copied from the sidecar's own right-hand line, not measured
    again: it is the same run, cell for cell, and a CRC is a hash of the run,
    so the copy is the original measurement applied to a second cell. That is
    what lets this run without the capture the right-hand gates came from.
    Lines already in the sidecar are skipped, so the frame-100 NEKKETSU column
    (and the 18 NEKKETSU HUD lines) are left exactly as they are.

    The HUD's left-hand cells get one entry per team name and row, gated on the
    right HUD's line for the same short form and written to the left buffer.
    Two different long names can share a short form (SHINICHI and SHINTAROU are
    both 'SHIN'); they keep separate gates, which is why this derives every
    matching line rather than one per (cell, English).
    """
    path = pathlib.Path(base)
    base_lines = path.read_text().splitlines()

    cells = {}          # (nt, row, col) -> [(english, span, crc), ...]
    have = set()        # (nt, row, col, english, span, crc), the exact lines
    for line in base_lines:
        p = parse_nt(line)
        if p is None:
            continue
        nt, row, col, ram, span, crc, en = p
        cells.setdefault((nt, row, col), []).append((en, span, crc))
        have.add((nt, row, col, en, span, crc))

    out = []

    def add(nt, row, col, span, crc, en, ram=None):
        ident = (nt, row, col, en, span, crc)
        if ident in have:
            return
        have.add(ident)
        field = " @%04x" % ram if ram is not None else ""
        out.append("NT %d %2d %2d%s = %d:%s | %s"
                   % (nt, row, col, field, span, crc, en))

    def gate(nt, row, col, en):
        """The one base line at (nt, row, col) whose English is `en`."""
        hits = [t for t in cells.get((nt, row, col), []) if t[0] == en]
        if len(hits) != 1:
            sys.exit("left column: %d base lines at nt%d r%d c%d | %s, want 1"
                     % (len(hits), nt, row, col, en))
        return hits[0][1], hits[0][2]

    for entry in TRANSLATIONS:
        frame, nt, row, col, span, en = entry[:6]
        if row == 9 and col >= 20:
            span, crc = gate(nt, row, col, en)
            add(nt, row, 8 - (span + 1) // 2, span, crc, en)
        elif 14 <= row <= 19 and col == 18:
            span, crc = gate(nt, row, col, en)
            add(nt, row, 2, span, crc, en)

    for frame, col in HUD_TEAMS:
        for name, hud_len in HUD_NAMES[(frame, col)]:
            en = name[:hud_len]
            for hrow, ram in zip(HUD_ROWS, HUD_RAM_LEFT):
                hits = [t for t in cells.get((0, hrow, HUD_COL_RIGHT), [])
                        if t[0] == en]
                if not hits:
                    sys.exit("left column: no right HUD line r%d | %s"
                             % (hrow, en))
                for span, crc in {(t[1], t[2]) for t in hits}:
                    add(0, hrow, HUD_COL_LEFT, span, crc, en, ram)

    path.write_text("\n".join(base_lines + out) + "\n")
    print("added %d left-column lines to %s" % (len(out), path))


def main():
    argv = sys.argv[1:]
    out = pathlib.Path(__file__).resolve().parents[2] / "text" / "sdb_text_jp_en.txt"

    # --left FILE adds the VS screens' left column to that sidecar from its
    # own right-hand lines; see add_left_column(). No frame log is read.
    if argv and (argv[0] == "--left" or argv[0].startswith("--left=")):
        if argv[0] == "--left":
            if len(argv) != 2:
                sys.exit("--left needs a sidecar")
            add_left_column(argv[1])
        else:
            add_left_column(argv[0].split("=", 1)[1])
        return

    # --base FILE keeps the entries already in the sidecar and only adds or
    # replaces the ones whose source frames are present in the logs given.
    # The full played capture is not always available, and regenerating from a
    # different run would rewrite every CRC. The HUD table is left alone in
    # this mode (it lives entirely in the base).
    base = None
    if argv and (argv[0] == "--base" or argv[0].startswith("--base=")):
        if argv[0] == "--base":
            if len(argv) < 3:
                sys.exit("--base needs a sidecar and at least one log")
            base, argv = argv[1], argv[2:]
        else:
            base, argv = argv[0].split("=", 1)[1], argv[1:]
    logs = argv or ["/tmp/jp_fl.bin"]

    # With overlapping logs a later one wins; the caller passes the run that
    # owns a frame last. In --base mode the entries that are missing from
    # every log are exactly the old ones, and the base supplies them.
    frames = {t[0] for t in TRANSLATIONS}
    ciram, ram = {}, {}
    for log in logs:
        for r in cycframe.records(log, want=("frame", "ciram", "ram")):
            if r.frame in frames:
                ciram[r.frame] = r.ciram
                ram[r.frame] = r.ram
    if not base:
        missing = frames - ciram.keys()
        if missing:
            sys.exit("frames not in %s: %s" % (", ".join(logs), sorted(missing)))

    base_lines = []
    base_index = {}
    if base:
        base_lines = pathlib.Path(base).read_text().splitlines()
        for i, line in enumerate(base_lines):
            k = sidecar_key(line)
            if k is not None:
                base_index[k] = i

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
    if base:
        lines = []          # the base already carries the header
        entries = list(TRANSLATIONS) + left_column_entries()
    else:
        entries = list(TRANSLATIONS) + left_column_entries()
        roster = {(t[0], t[2], t[3], t[5])
                  for t in entries if 14 <= t[2] <= 19}
        entries += hud_entries(ciram, roster)
    for entry in entries:
        frame, nt, row, col, span, en = entry[:6]
        forced = entry[6] if len(entry) > 6 else None
        src = entry[7] if len(entry) > 7 else None
        key = (nt, row, col, en)
        gate_frame = frame
        if src is not None:
            gate_frame, srow, scol = src
            if gate_frame not in ciram:
                if base and key in base_index:
                    continue
                sys.exit("source frame %d not in the logs" % gate_frame)
            base_off = nt * 1024 + srow * 32 + scol
            span = 0
            while scol + span < 32 and ciram[gate_frame][base_off + span]:
                span += 1
        else:
            if frame not in ciram:
                if base and key in base_index:
                    continue
                sys.exit("frame %d not in %s" % (frame, ", ".join(logs)))
            base_off = nt * 1024 + row * 32 + col
        orig = bytes(ciram[gate_frame][base_off:base_off + span])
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
        addr, nhits = find_source(ram[gate_frame], bytes(orig))
        if forced is not None:
            addr = forced
        field = " @%04x" % addr if addr is not None else ""
        line = "NT %d %2d %2d%s = %s | %s" % (nt, row, col, field, hexs, en)
        if base and key in base_index:
            base_lines[base_index[key]] = line
        else:
            lines.append(line)
        if addr is not None:
            print("  %-22s -> @%04x%s" % (en[:22], addr,
                                          " (forced)" if forced is not None else ""))
        elif nhits > 1:
            print("  %-22s -> %d RAM hits, ambiguous, no @" % (en[:22], nhits),
                  file=sys.stderr)
        if col + max(span, len(en)) > 32:
            print("warning: f%d r%d c%d: %d chars runs past the row"
                  % (frame, row, col, len(en)), file=sys.stderr)
    if base:
        text = "\n".join(base_lines + lines) + "\n"
        out.write_text(text)
        print("updated %s (%d entries kept, %d new)" % (out, len(base_lines), len(lines)))
    else:
        out.write_text("\n".join(lines) + "\n")
        print("wrote %s (%d lines)" % (out, len(entries)))


if __name__ == "__main__":
    main()
