#!/usr/bin/env python3
"""find_untranslated.py - which Japanese runs does the sidecar not cover?

The translation is only as complete as the sidecar's entries, and a missing
entry is invisible: the font patch has already overwritten the kana range with
Latin glyphs, so an untranslated run does not look Japanese on screen -- it
looks like garbled Latin ("DIFF: QG5"). "It looks right" therefore cannot be the
coverage check, and neither can "no kana tile survives": the sidecar's English
is written *as* tile indices in that same 0xC5..0xF8 range, so a cell can be
English and still hold a kana-range value.

What can be checked is the claim the unit makes: run the sidecar's own gate over
a Japanese log, frame by frame, and report every cell of the picture it did not
write that still holds a kana-range tile. Those are the runs that render as
garbage, with the frame they first appear on, so the entry can be added.

    python3 tools/text/find_untranslated.py JA.bin [--frames A-B] [--rows 0-29]
                                                  [--min-frames N] [--sidecar FILE]

JA.bin is `nes_game ... --frame-log FILE` of a Japanese run (no `--language`).
Exit 0 when nothing is uncovered, 1 when runs are listed, 2 when it read no
frames -- a clean-looking pass over zero frames is this project's recurring
false green, so it is an error and not a success.

Run it on a capture of the screen in question, not on a whole playthrough: the
play field's *background* is nametable art and a good part of it lives in the
kana range, so a gameplay frame lists scenery as well as text. A menu frame is
solid background and every run on it is text.
"""
import argparse
import binascii
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check_translation as ct  # noqa: E402
import jp_text  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_SIDECAR = ROOT / "text" / "sdb_text_jp_en.txt"

KANA_LO, KANA_HI = 0xC5, 0xF8


def kana_runs(ciram, written, nt, row_lo, row_hi):
    """Runs of cells the sidecar left alone that still hold a kana-range tile.

    `written` is the set of absolute CIRAM offsets an entry wrote this frame,
    so what is scanned is the part of the picture the unit did not touch. An
    entry may cover part of a line (the kana half of "EXHIBITION (1P PLAY)"),
    and the group reported is the *uncovered* group, which is what an entry
    has to be written for -- reporting the whole line instead buries a single
    missed cell inside a line that is otherwise translated.
    """
    base = nt * 1024
    out = []
    for row in range(row_lo, row_hi + 1):
        off = base + row * 32
        col = 0
        while col < 32:
            if ciram[off + col] == 0 or (off + col) in written:
                col += 1
                continue
            start = col
            while (col < 32 and ciram[off + col] != 0
                   and (off + col) not in written):
                col += 1
            cells = ciram[off + start:off + col]
            if not any(KANA_LO <= v <= KANA_HI for v in cells):
                continue
            out.append((nt, row, start, bytes(cells)))
    return out


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("ja", help="--frame-log of a Japanese run")
    ap.add_argument("--sidecar", default=str(DEFAULT_SIDECAR))
    ap.add_argument("--frames", help="only these frames, as A-B (inclusive)")
    ap.add_argument("--rows", default="0-29", help="nametable rows, as A-B")
    ap.add_argument("--min-frames", type=int, default=1,
                    help="only runs seen on at least this many frames")
    args = ap.parse_args(argv)

    if args.frames:
        lo, _, hi = args.frames.partition("-")
        f_lo, f_hi = int(lo), int(hi or lo)
    else:
        f_lo, f_hi = 0, 1 << 30
    r_lo, _, r_hi = args.rows.partition("-")
    r_lo, r_hi = int(r_lo), int(r_hi or r_lo)

    entries = ct.load_sidecar(pathlib.Path(args.sidecar))
    print("sidecar: %d entries" % len(entries))

    seen = {}          # (nt,row,col,crc) -> [n, frames, first, last, cells, left]
    frames = 0
    for rec in ct.cycframe.records(args.ja, want=("frame", "ciram")):
        if rec.frame < f_lo:
            continue
        if rec.frame > f_hi:
            break
        frames += 1
        ja = bytes(rec.ciram)
        written = set()
        for e in entries:
            off, span = e.off, e.span
            if off + span > len(ja):
                continue
            if ct.crc32(ja[off:off + e.n]) != e.crc:
                continue
            written.update(range(off, off + span))
        for nt in (0, 1):
            for r_nt, row, col, cells in kana_runs(ja, written, nt, r_lo, r_hi):
                key = (r_nt, row, col, ct.crc32(cells))
                s = seen.get(key)
                if s is None:
                    seen[key] = [len(cells), 1, rec.frame, rec.frame, cells]
                else:
                    s[1] += 1
                    s[3] = rec.frame

    if frames == 0:
        print("nothing examined: no frames in that range", file=sys.stderr)
        return 2

    rows = [(k, v) for k, v in seen.items() if v[1] >= args.min_frames]
    rows.sort(key=lambda kv: (-kv[1][1], kv[0][0], kv[0][1], kv[0][2]))

    for (nt, row, col, crc), (n, count, first, last, cells) in rows:
        text = "".join(jp_text.decode(v) for v in cells)
        print("nt%d r%-2d c%-2d n=%-2d %s  frames=%-5d f=%-5d..%-5d | %s"
              % (nt, row, col, n, "%02x" % crc, count, first, last, text))

    print("%d frames examined, %d uncovered run(s)" % (frames, len(rows)))
    return 1 if rows else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
