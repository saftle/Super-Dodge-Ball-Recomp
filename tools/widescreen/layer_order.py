#!/usr/bin/env python3
"""layer_order.py — the margin's paint order, and the depth rule it must obey.

The court is drawn in perspective: the character further UP the screen is the
one BEHIND, and the one further down is in front. The margin paints into a
canvas where the LAST one painted is on top, so it must paint its objects
**top to bottom** -- the lowest one last. Getting this wrong shows one
character's legs across another's face (research §39).

This checks the rule against the trace. The `sdbw` line lists the objects in
the order the margin painted them, and each object's header carries the row
it was sorted by (`r=`), so the order can be read off the trace and compared
with the rule.

    python3 tools/widescreen/layer_order.py TRACE [FRAME...]

Exit 0 when every frame checked obeys the rule, 1 when one does not, and 2
when nothing was checked.

**What it cannot see.** The rows are the previous frame's sprite list (the
margin paints the list the picture was rendered from), so a character that has
just moved is one frame behind in the rule's own terms. That is the same
one-frame delay as everything else in the margin and it is deliberate; it is
not a flicker.
"""
import re
import sys

SDBW = re.compile(r"^sdbw f=(\d+) x0=(-?\d+):")
HEAD = re.compile(r"\[o(\d+)n=(\d+)(?: r=(-?\d+))?")


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    path = sys.argv[1]
    want = {int(v) for v in sys.argv[2:]} if len(sys.argv) > 2 else None

    order = []          # (object index, sort row), in paint order
    frame = None
    bad = 0
    checked = 0
    no_row = 0

    def finish():
        nonlocal order, bad, checked, no_row
        if frame is None:
            return
        if want and frame not in want:
            order = []
            return
        checked += 1
        seq = [(r, o) for o, r in order if r >= 0]
        if not seq:
            order = []
            return
        for i in range(1, len(seq)):
            if seq[i][0] < seq[i - 1][0]:
                print(f"  frame {frame}: WRONG -- object {seq[i][1]} (top row "
                      f"{seq[i][0]}) is painted after object {seq[i-1][1]} (top row "
                      f"{seq[i-1][0]}) but is HIGHER on the screen, so it is BEHIND "
                      f"and must be painted FIRST")
                bad += 1
        order = []

    with open(path, errors="replace") as fh:
        for raw in fh:
            line = raw.rstrip("\n")
            m = SDBW.match(line)
            if not m:
                continue
            finish()
            frame = int(m.group(1))
            for mm in HEAD.finditer(line):
                o = int(mm.group(1))
                r = int(mm.group(3)) if mm.group(3) is not None else -1
                if r < 0:
                    no_row += 1
                order.append((o, r))
    finish()

    if not checked:
        print("no sdbw lines matched — nothing checked", file=sys.stderr)
        return 2
    if no_row:
        print(f"({no_row} object headers carry no row — this trace predates the "
              f"rule, or the object had no parts)")
    print(f"{checked} frames checked, {bad} out of order")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
