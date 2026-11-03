#!/usr/bin/env python3
"""Write a mod catalog state.toml for a gate run.

The launcher persists the player's feature selection in `build-cycle/mods/state.toml`,
which is shared mutable state: two concurrent runs against it can leave a feature
switched off and the whole run silently goes native. So every gate run that needs
a particular configuration writes its OWN catalog beside its own mods copy.

Usage: mk_catalog.py <path> <aspect> <camera> [flicker on]

`aspect` and `camera` are the widescreen feature's choice options; pass `stock`/`follow`
for an all-off catalog.
"""
import sys
if len(sys.argv) < 4:
    print(__doc__); sys.exit(2)
import sys
pkgs = ["character-flicker", "crt", "diorama", "ppu-overclock", "upscaler", "widescreen"]
aspect, camera = sys.argv[2], sys.argv[3]
L = ["format_version = 1", ""]
for p in pkgs:
    L += ["[[package]]", 'id = "super-dodge-ball.%s"' % p, 'version = "1.0.0"', ""]
def feat(pid, fid, on, vals=None):
    L.append("[[feature]]")
    L.append('package_id = "super-dodge-ball.%s"' % pid)
    L.append('id = "%s"' % fid)
    L.append("enabled = %s" % ("true" if on else "false"))
    if vals:
        L.append("[feature.values]")
        for k, v in vals.items():
            L.append('%s = "%s"' % (k, v))
    L.append("")
feat("character-flicker", "remove-character-flicker", False)
feat("crt", "crt", False); feat("diorama", "diorama", False)
feat("ppu-overclock", "ppu-overclock", False); feat("upscaler", "upscaler", False)
feat("widescreen", "widescreen", True, {"aspect": aspect, "camera": camera})
open(sys.argv[1], "w").write("\n".join(L))