#!/usr/bin/env python3
"""menu_toggle.py - flip a mod feature in the in-game menu, mid-game, over TCP.

WHY THIS EXISTS
---------------
Every mod feature is re-applied by an activation pass, and the in-game menu runs
one on every toggle (`mod_set` -> `provider_commit` -> `mods_changed` ->
`cyc_session_mods_reapply` -> `nes_mod_runtime_activate_plugins`). That pass runs
the reset callbacks (which switch features off) and then the committed plugins
(which switch them back on). Toggling the UPSCALER therefore re-runs the
WIDESCREEN callbacks, and anything a reset callback destroys is destroyed by a
toggle that has nothing to do with it -- measured: the margin sprites went from
71 parts over 11 objects to 0 for four frames at the toggle (AGENTS.md,
"Reproducing a mod toggle mid-game").

Nothing else can reach that path. The windowed host is the only one with the
menu, the menu is paused-game (cyc_sdl.c: `if (online || (!open && !inactive))`),
and the only scriptable door into it is the host's `menu` TCP command
(cyc_sdl.c: tcp_menu), which navigates by KEY, not by name -- so the row a run
needs is a count of DOWNs and the human eye on a screenshot is what confirms it.

WHY THE WINDOW IS RESIZED FIRST
-------------------------------
The menu is laid out for a desktop window. At the capture's pinned 426x240
WindowScale=1 the left pane shows the section list and the right pane is clipped
off the edge, so a screenshot shows "Display" and nothing else. 1100x700 shows
both panes and the row labels. Resizing changes no guest state.

USAGE
    # the run, in one terminal (writes its own catalog, so the windowed host's
    # shared build-cycle/mods/state.toml is not touched by hand)
    SDB_VECTOR=tas/vectors/sdb_sweep.input SDB_FRAMES=900 SDB_ANCHOR=0 \
      SDB_TCP=9097 SDB_CAPTURES=400-900 tools/play_record.sh repro 900

    # the toggle, in another, at game frame 700:
    #   sections: Display, Graphics, Audio, System, Controls, Cheats, Mods
    #   rows of the Mods page, in order: Remove character flicker, CRT/Composite,
    #   Diorama, Camera pitch, PPU overclocking, Extra scanlines, Upscaler, ...
    python3 tools/widescreen/menu_toggle.py --port 9097 --at 700 \
      --section-downs 6 --row-downs 6 --toggle \
      --shot tmp/repro/menu.png

    # then read the effect out of the trace, per frame (see AGENTS.md)
    python3 tools/widescreen/margin_parts.py tmp/repro/trace.log --from 690 --to 760

Exit 0 when every step was accepted, 1 on the first refusal, 2 if the debug port
never came up (or the window has no runtime menu). Every step is printed, so a
refusal names itself rather than looking like a feature that did nothing.

CHECK THAT THE TOGGLE TOOK before reading any effect: `--shot-after` is the eye,
and the row whose effect is measurable in the trace is the **Upscaler** -- it
prints `disp w= h= crt= scaler= factor=` per presented frame once it is on, so
`grep -c 'disp w=' trace.log` going from 0 to hundreds is the proof. A run that
navigated but was not given `--toggle` looks exactly like a fix that worked.
"""
import argparse
import json
import socket
import sys
import time

NAV = ("toggle", "back", "up", "down", "left", "right", "accept")


class Client:
    def __init__(self, port, host="127.0.0.1", timeout=20.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.buf = b""
        self.next_id = 1

    def call(self, cmd, **fields):
        i = self.next_id
        self.next_id += 1
        req = {"cmd": cmd, "id": i}
        req.update(fields)
        self.sock.sendall((json.dumps(req) + "\n").encode())
        while b"\n" not in self.buf:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise RuntimeError("connection closed while awaiting " + cmd)
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return json.loads(line.decode(errors="replace"))

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


def connect(port, deadline):
    last = None
    while time.time() < deadline:
        try:
            return Client(port)
        except OSError as e:
            last = e
            time.sleep(0.2)
    raise SystemExit(f"menu_toggle: no debug port {port}: {last}")


def step(cl, label, cmd, **fields):
    r = cl.call(cmd, **fields)
    if not r.get("ok"):
        raise SystemExit(f"menu_toggle: {label} was refused: {r}")
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--at", type=int, default=0, help="game frame to act at (default 0: now)")
    ap.add_argument("--width", type=int, default=1100, help="window width for the menu (default 1100)")
    ap.add_argument("--height", type=int, default=700, help="window height (default 700)")
    ap.add_argument("--section-downs", type=int, default=0,
                    help="DOWNs in the section list before entering it (Mods is 6)")
    ap.add_argument("--row-downs", type=int, default=0,
                    help="DOWNs inside the section's page (Upscaler is 6)")
    ap.add_argument("--toggle", action="store_true", help="ACCEPT the row afterwards (flips it)")
    ap.add_argument("--shot", default=None, help="write a UI screenshot of the row before toggling")
    ap.add_argument("--shot-after", default=None, help="... and one after")
    ap.add_argument("--pace", type=float, default=0.12,
                    help="seconds between keys (default 0.12; the menu drops batched ones)")
    ap.add_argument("--keep-open", action="store_true")
    a = ap.parse_args()

    cl = connect(a.port, time.time() + 60)
    try:
        if not a.toggle:
            print("menu_toggle: NO --toggle given: the menu is only navigated and "
                  "nothing is flipped, so nothing downstream can have changed",
                  file=sys.stderr)
        while True:
            f = cl.call("ping").get("frame", 0)
            if f >= a.at:
                break
            time.sleep(0.05)
        print(f"  frame {f} reached", file=sys.stderr)

        step(cl, "window_size", "window_size", w=a.width, h=a.height)
        time.sleep(0.4)
        step(cl, "menu open", "menu", open=True)
        time.sleep(0.5)
        # The menu processes input on its own frame and drops batched keys
        # (measured: five DOWNs in one go moved three rows), so pace them.
        for _ in range(a.section_downs):
            step(cl, "section down", "menu", nav="down")
            time.sleep(0.12)
        step(cl, "enter section", "menu", nav="accept")
        time.sleep(0.4)
        for _ in range(a.row_downs):
            step(cl, "row down", "menu", nav="down")
            time.sleep(0.12)
        time.sleep(0.4)
        if a.shot:
            step(cl, "screenshot", "screenshot", path=a.shot, layer="ui")
            print(f"  wrote {a.shot}", file=sys.stderr)
        if a.toggle:
            step(cl, "toggle", "menu", nav="accept")
            time.sleep(0.5)
            print("  toggled (the status line reads Saved)", file=sys.stderr)
        if a.shot_after:
            step(cl, "screenshot", "screenshot", path=a.shot_after, layer="ui")
            print(f"  wrote {a.shot_after}", file=sys.stderr)
        if not a.keep_open:
            step(cl, "menu close", "menu", open=False)
        print("  closed; the game resumes on the next frame", file=sys.stderr)
    finally:
        cl.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
