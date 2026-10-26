#!/usr/bin/env python3
"""margin_delta.py — what the margin sprites contributed to a frame.

The margin draws the characters the game culled off-screen, into the
revealed band and the reconstructed margins. What it *contributed* is the
difference between a run with the margin sprites on and the same run with
`--margin-sprites 0`, and that difference is the only way to see what the
margin did: the machine's own picture is in both runs and the margin's
contribution is what is left over.

    python3 tools/widescreen/margin_delta.py ON_DIR OFF_DIR FRAME [FRAME...]

It prints, per frame, the differing pixel count and the column bands it is
in. Two uses, both of which earned their place here:

- **A frame-to-frame comparison of the SAME run** answers "did the margin
  change between these two frames?" A jump in the contribution is the margin
  redrawing something — a doubled character, a body part that went missing, a
  character that vanished for two frames.
- **A comparison across two builds** answers "did my change move the
  margin's contribution?" — which is the shape of every fix in research §39.

**A caveat that cost a day: the contribution count is a POSITION measure, not
a layering one.** A character walking off the machine's left edge takes its
green pixels with it, so the count falls with the position even when nothing
about the layering changed. Read the layering on the machine's own picture
(`--margin-sprites 0`) and on the frames where both characters are still
inside it. See `layer_order.py` for the order itself.
"""
import os
import sys
from PIL import Image


def find(directory, frame):
    """The capture file for a frame.

    `--present-out` writes `<prefix><frame>.png`, and the prefix is whatever
    the caller passed -- `w_` here, so the files are `w__00001.png`. Match on
    the frame number at the end of the name rather than on a prefix.
    """
    suffix = f"{frame:05d}.png"
    for name in sorted(os.listdir(directory)):
        if name.endswith(suffix):
            return os.path.join(directory, name)
    return None


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    on_dir, off_dir = sys.argv[1], sys.argv[2]
    frames = [int(v) for v in sys.argv[3:]]
    for f in frames:
        a_path = find(on_dir, f)
        b_path = find(off_dir, f)
        if not a_path or not b_path:
            print(f"f={f}: no capture")
            continue
        a = Image.open(a_path).convert("RGB")
        b = Image.open(b_path).convert("RGB")
        if a.size != b.size:
            print(f"f={f}: size {a.size} vs {b.size}")
            continue
        pa, pb = a.load(), b.load()
        w, h = a.size
        diff = [(x, y) for y in range(h) for x in range(w) if pa[x, y] != pb[x, y]]
        if not diff:
            print(f"f={f}: 0 px")
            continue
        xs = sorted({x for x, _ in diff})
        ys = sorted({y for _, y in diff})
        bands = []
        start = prev = xs[0]
        for x in xs[1:]:
            if x - prev <= 2:
                prev = x
            else:
                bands.append((start, prev))
                start = prev = x
        bands.append((start, prev))
        bs = " ".join(f"{a}-{b}" for a, b in bands)
        print(f"f={f}: {len(diff)} px, cols {bs}, rows {ys[0]}..{ys[-1]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
