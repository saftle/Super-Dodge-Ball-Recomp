#!/usr/bin/env python3
"""margin_parts.py - per-frame count of the margin's captured parts, from a trace.

WHAT IT MEASURES
----------------
Each `sdbw f=N x0=...: [o3n=8 r=160 ...][o4n=8 ...]` line is the compositor's
own statement of what it is about to draw: one `o<object>n=<parts>` group per
object it holds. Summing them gives, per frame, how many margin sprites exist at
all -- which is the instrument that sees a *reset* rather than a placement error.

This is how the mid-game mod-toggle bug was measured (AGENTS.md, "Reproducing a
mod toggle mid-game"): 71 parts over 11 objects at frame 725, then **0 parts over
0 objects** for frames 726-729, then 28 and 59 as the capture rebuilt. The exit
summary cannot see it -- the run still ends at `23158 drawn, peak 60` -- because
the store refills within seconds of play.

It reads the trace, not the pictures, so it needs no `--present-out` files and
survives a capture whose PNGs have been deleted.

USAGE
    python3 tools/widescreen/margin_parts.py TRACE [--from F] [--to F]
                                            [--every N] [--zeros]

    --from/--to   frame window (default: the whole trace)
    --every N     print only every Nth frame (default 1)
    --zeros       print only the frames whose part count is 0 and were preceded
                  by a frame holding parts, i.e. the reset signature, and exit 1
                  when there are any. Exit 0 when there are none.

Exit 2 when the trace holds no `sdbw` lines at all: a clean-looking pass over
zero frames is this project's recurring failure mode, and it is what a trace
taken without `SDB_TRACE=1` or without presenting looks like.
"""
import argparse
import re
import sys

LINE = re.compile(r"^sdbw f=(\d+)(.*?)(?=sdb[a-z]|$)")
PART = re.compile(r"o(\d+)n=(\d+)")


def read_parts(path):
    """[ (frame, objects, parts) ] in file order, one per sdbw line."""
    out = []
    with open(path, "r", errors="replace") as fh:
        for line in fh:
            m = LINE.match(line)
            if not m:
                continue
            groups = PART.findall(m.group(2))
            out.append((int(m.group(1)), len(groups), sum(int(n) for _, n in groups)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("trace")
    ap.add_argument("--from", dest="frm", type=int, default=None)
    ap.add_argument("--to", type=int, default=None)
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--zeros", action="store_true")
    a = ap.parse_args()

    rows = read_parts(a.trace)
    if not rows:
        print(f"margin_parts: no sdbw lines in {a.trace} "
              f"(was SDB_TRACE=1 set, and was anything presented?)", file=sys.stderr)
        return 2

    rows = [r for r in rows
            if (a.frm is None or r[0] >= a.frm) and (a.to is None or r[0] <= a.to)]

    if a.zeros:
        # A toggle frames a re-apply pass, and the frame that carries it can
        # print two sdbw lines (one before the pass, one after), so collapse
        # runs rather than counting lines.
        runs = []
        run = None
        last = None
        for f, o, p in rows:
            if p == 0:
                if run and f <= run[1] + 1:
                    run[1] = max(run[1], f)
                    run[2] += 1
                else:
                    run = [f, f, 1, last]
                    runs.append(run)
            last = (f, o, p)
        for f0, f1, n, before in runs:
            held = f"{before[2]} over {before[1]} objects" if before else "nothing"
            print(f"  f={f0}..{f1}: {n} empty line(s); the frame before held {held}")
        print(f"margin_parts: {len(runs)} reset run(s) over {len(rows)} lines "
              f"({a.frm if a.frm is not None else rows[0][0]}"
              f"..{a.to if a.to is not None else rows[-1][0]})")
        return 1 if runs else 0

    for i, (f, o, p) in enumerate(rows):
        if i % a.every:
            continue
        print(f"  f={f:<6} objects={o:<3} parts={p}")
    peak = max(rows, key=lambda r: r[2])
    print(f"margin_parts: {len(rows)} frames, parts min {min(r[2] for r in rows)} "
          f"max {peak[2]} (f={peak[0]}), {sum(1 for r in rows if r[2] == 0)} frames empty")
    return 0


if __name__ == "__main__":
    sys.exit(main())
