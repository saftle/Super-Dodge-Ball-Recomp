#!/usr/bin/env python3
"""Render the kana rows of a --frame-log frame as glyphs, so the Japanese can
be read off directly. Diagnostic aid for choosing the English in sdb_text.c."""
import argparse
import pathlib
import sys

from PIL import Image, ImageDraw

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "widescreen"))
import cycframe  # noqa: E402

ROM = pathlib.Path(__file__).resolve().parents[2] / "roms"


def chr_bank0(rom_path):
    data = pathlib.Path(rom_path).read_bytes()[16:]
    return data[131072:131072 + 8192]


def glyph(chr0, t, scale):
    raw = chr0[t * 16:t * 16 + 16]
    img = Image.new("L", (8, 8), 0)
    for y in range(8):
        lo, hi = raw[y], raw[y + 8]
        for x in range(8):
            v = ((lo >> (7 - x)) & 1) | (((hi >> (7 - x)) & 1) << 1)
            img.putpixel((x, y), 0 if v == 0 else (110 if v == 1 else 255))
    return img.resize((8 * scale, 8 * scale), Image.NEAREST)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("framelog")
    ap.add_argument("frame", type=int)
    ap.add_argument("--rom", default=str(ROM / "Nekketsu Koukou Dodgeball-bu (Japan).nes"))
    ap.add_argument("--out", required=True)
    ap.add_argument("--scale", type=int, default=6)
    ap.add_argument("--nt", type=int, default=0)
    args = ap.parse_args()

    chr0 = chr_bank0(args.rom)
    rec = None
    for r in cycframe.records(args.framelog, want=("frame", "ciram")):
        if r.frame == args.frame:
            rec = r
            break
    if rec is None:
        sys.exit("frame %d not in %s" % (args.frame, args.framelog))

    s = args.scale
    base = args.nt * 1024
    rows = [r for r in range(30) if any(rec.ciram[base + r * 32: base + r * 32 + 32])]
    W = 32 * 8 * s + 60
    H = len(rows) * (8 * s + 6)
    img = Image.new("L", (W, H), 30)
    dr = ImageDraw.Draw(img)
    for j, r in enumerate(rows):
        y = j * (8 * s + 6)
        dr.text((2, y + 8), "r%d" % r, fill=200)
        for c in range(32):
            t = rec.ciram[base + r * 32 + c]
            img.paste(glyph(chr0, t, s), (60 + c * 8 * s, y))
    img.save(args.out)
    print("%s  %dx%d" % (args.out, W, H))


if __name__ == "__main__":
    main()
