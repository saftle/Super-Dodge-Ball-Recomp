#!/usr/bin/env python3
"""Read the Japanese build's on-screen text out of a --frame-log CIRAM dump.

The JP build writes kana tile indices into the nametable; CHR bank 0 holds the
glyphs. This prints, per nametable row, the tile index and its romaji at each
column, which is how the English substitutions in src/sdb_text.c are chosen.

    python3 tools/text/jp_text.py FRAMELOG FRAME [FRAME ...]
    python3 tools/text/jp_text.py FRAMELOG 100 --render /tmp/f100.png

FRAMELOG is what `nes_game ... --frame-log FILE` writes (CYCFRAME-v2). The
romaji table is measured from the cartridge's own CHR bank 0 (rendered to an
image and read off); no tile bytes are kept in the tree.
"""
import argparse
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "widescreen"))
import cycframe  # noqa: E402

# CHR bank 0, tiles 0xC5..0xF8: the kana run, measured from the rendered strip
# and cross-checked against the sidecar generator's own decode of every run in
# the 12,860-frame JP reproduction. Small kana and the dakuten/handakuten
# combining tiles are kept distinct because they print as their own cells.
KANA = {
    0xC5: "a", 0xC6: "i", 0xC7: "u", 0xC8: "e", 0xC9: "o",
    0xCA: "ka", 0xCB: "ki", 0xCC: "ku", 0xCD: "ke", 0xCE: "ko",
    0xCF: "sa", 0xD0: "shi", 0xD1: "su", 0xD2: "se", 0xD3: "so",
    0xD4: "ta", 0xD5: "chi", 0xD6: "tsu", 0xD7: "te", 0xD8: "to",
    0xD9: "na", 0xDA: "ni", 0xDB: "nu", 0xDC: "ne", 0xDD: "no",
    0xDE: "ha", 0xDF: "hi", 0xE0: "fu", 0xE1: "he", 0xE2: "ho",
    0xE3: "ma", 0xE4: "mi", 0xE5: "mu", 0xE6: "me", 0xE7: "mo",
    0xE8: "ya", 0xE9: "yu", 0xEA: "yo", 0xEB: "ra", 0xEC: "ri",
    0xED: "ru", 0xEE: "re", 0xEF: "ro", 0xF0: "wa", 0xF1: "wo",
    0xF2: "n", 0xF3: "tt", 0xF4: "ya", 0xF5: "yu", 0xF6: "yo",
    0xF7: "*", 0xF8: "o",
}
OTHER = {0xF9: "(", 0xFA: "=", 0xFB: "C", 0xFC: ":", 0xFD: "1", 0xFE: "2", 0xFF: " "}


def decode(t):
    if t == 0:
        return " "
    if t in KANA:
        return KANA[t]
    if t in OTHER:
        return OTHER[t]
    return "<%02x>" % t


def rows_of(rec):
    """The two nametables, 32 rows each, as lists of 32 tile indices."""
    ciram = rec.ciram
    return [list(ciram[nt * 1024 + r * 32: nt * 1024 + r * 32 + 32])
            for nt in (0, 1) for r in range(30)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("framelog")
    ap.add_argument("frames", nargs="+", type=int)
    ap.add_argument("--render", help="write a PNG of the decoded tiles here")
    args = ap.parse_args()

    want = ("frame", "ciram")
    by_frame = {}
    for rec in cycframe.records(args.framelog, want=want):
        if rec.frame in args.frames:
            by_frame[rec.frame] = rec

    for f in args.frames:
        rec = by_frame.get(f)
        print("=== frame %d ===" % f)
        if rec is None:
            print("  (not in this log)")
            continue
        for i, row in enumerate(rows_of(rec)):
            nz = [(c, t) for c, t in enumerate(row) if t]
            if not nz:
                continue
            text = "".join(decode(t) for t in row).rstrip()
            if not text.strip():
                continue
            cols = " ".join("%d:%02x" % (c, t) for c, t in nz)
            print("  nt%d row%2d | %s" % (i // 30, i % 30, text))
            print("               %s" % cols)
        print()


if __name__ == "__main__":
    main()
