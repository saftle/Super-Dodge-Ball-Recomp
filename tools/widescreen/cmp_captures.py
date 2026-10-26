#!/usr/bin/env python3
"""cmp_captures.py — compare two `--present-out` captures frame by frame.

THE PRE/POST INSTRUMENT. The margin's recorded baselines do not reproduce
(research §34, plan item 19), so a gate that says "pass" against a quoted
number means little and a gate that says "fail" means even less. What means
something is **the same schedule on two builds**: the same frames, the same
inputs, and the pixels that differ between them.

    python3 tools/widescreen/cmp_captures.py BEFORE AFTER [FRAMES]

BEFORE and AFTER are directories of `w_<frame>.png` files, as
`--present-out` writes them. The exit status is 0 when the captures are
identical, 1 when they differ, and 2 when nothing was compared (no frames in
common), so a script can gate on it.

`--regions` prints the column bands that differ on the frames that differ,
which is what you want when a change is expected: it says WHERE the change
is, and a change in one place is a different claim from a change everywhere.

**A windowed capture and a headless replay of the same vector are not the
same machine** (AGENTS.md), so compare a windowed capture with a windowed
capture and a replay with a replay. The two differ by a frame's index as well
as by the game state, and neither difference is what you are looking for.
"""
import sys
from PIL import Image


def load(path):
    im = Image.open(path).convert("RGB")
    return im, im.load()


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    regions = "--regions" in sys.argv
    if len(args) < 2:
        print(__doc__)
        return 2
    a_dir, b_dir = args[0], args[1]
    limit = int(args[2]) if len(args) > 2 else 0

    import os
    names = sorted(n for n in os.listdir(a_dir) if n.endswith(".png"))
    rows = []
    compared = 0
    for name in names:
        b_path = os.path.join(b_dir, name)
        if not os.path.exists(b_path):
            continue
        try:
            f = int(name[2:7]) if name.startswith("w_") else int(os.path.splitext(name)[0])
        except ValueError:
            f = 0
        if limit and f > limit:
            continue
        a_img, pa = load(os.path.join(a_dir, name))
        b_img, pb = load(b_path)
        if a_img.size != b_img.size:
            rows.append((f, -1, [], f"size {a_img.size} vs {b_img.size}"))
            compared += 1
            continue
        w, h = a_img.size
        diff = [(x, y) for y in range(h) for x in range(w) if pa[x, y] != pb[x, y]]
        compared += 1
        if not diff:
            continue
        xs = sorted({x for x, _ in diff})
        bands = []
        start = prev = xs[0]
        for x in xs[1:]:
            if x - prev <= 2:
                prev = x
            else:
                bands.append((start, prev))
                start = prev = x
        bands.append((start, prev))
        rows.append((f, len(diff), bands, ""))

    if not compared:
        print("no frames in common — nothing compared", file=sys.stderr)
        return 2
    print(f"{len(rows)} of {compared} frames differ")
    total = sum(r[1] for r in rows if r[1] > 0)
    print(f"total differing pixels: {total}")
    rows.sort(key=lambda r: -r[1])
    if regions:
        for f, n, bands, note in rows:
            bs = " ".join(f"{a}-{b}" for a, b in bands)
            print(f"  frame {f}: {n} px, cols {bs} {note}")
    else:
        print("largest changes (frame, px):")
        for f, n, bands, note in rows[:25]:
            print(f"  {f}: {n}")
        print("frames differing, in order:",
              " ".join(str(r[0]) for r in sorted(rows)))
    return 1 if rows else 0


if __name__ == "__main__":
    sys.exit(main())
