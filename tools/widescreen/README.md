# tools/widescreen — analysis behind research.md §25 and §26

A set of scripts, and one of them is a library rather than a tool. Several read
a `--frame-log` binary or a trace and back a specific claim in
`docs/research.md`; `json_trace.py` reads the `SDB_TRACE_JSON` stream
instead, and `bounds_gate.py`, `anchor_gate.py`, `native_cols.py`,
`cmp_captures.py` and `margin_delta.py` read the `--present-out` PNGs rather
than a log, and `zp_writers.py` is a ROM byte scan rather than either.
`cycframe.py` is the `--frame-log` reader the others sit on.
Nothing here runs the emulator; make the log first.

**`gate_margin.sh` is the exception and it does run the emulator**: it is a
pre/post harness for a margin change, because the margin's recorded baselines
do not reproduce and a comparison of two builds needs none. It runs the four
vectors against a given binary (`SDB_GATE_BIN=…`) under one tag
(`bash tools/widescreen/gate_margin.sh <outdir> <tag>`), one private catalog
per run, and writes the trace and the summary counters under
`tmp/gate-margin/<tag>/`. Run it once per binary with a different tag, then
compare the two directories. It is the gate research §36's fixes were measured
with.

**Two of these tools' recorded baselines do not reproduce** — `dupes.py` and
`margin_track.py` both report failures on the committed build over the window
these docs give (research §34, plan item 19). **Run them against a known-good
build before believing either verdict**, and prefer a pre/post comparison of two
builds where you have them: that needs no baseline at all, and it is how the Bean
Ball margin fix was gated.

## Make the logs

```bash
mkdir -p tmp/ws
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" --frames 1100 \
  --input tas/vectors/sdb_throw.input --ram-init zeros \
  --frame-log tmp/ws/throw.bin --frame-log-frames 0:1099
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" --frames 1100 \
  --input tas/vectors/sdb_idle.input --ram-init zeros \
  --frame-log tmp/ws/idle.bin --frame-log-frames 0:1099
```

The logs are ~127 MiB each; `tmp/` is scratch, so regenerate rather than commit
them. Use a **copy** of the mods dir if you also pass `--mods-root`, because
`state.toml` is shared mutable state.

## `cycframe.py` — the `--frame-log` reader (a library, not a tool)

Four of the scripts here each re-implemented the same twenty lines of CYCFRAME
header parsing. That is not a style complaint. A change to the format breaks
three of them **silently**, and a tool that reads nothing reports nothing wrong
— the same failure the project has already paid for twice with its own trace
(research.md §26). One reader, one place to be wrong.

Format, from `runner/cyc/cyc_host.c` `write_frame_log()`:

```
"CYCFRAME"  u32 version(2)
per frame:  u32 frame, u32 cycles lo, u32 cycles hi, u32 lengths[6]
            u8 palette[32], u8 oam[256], then ram, ciram, cart, chr, picture, audio
```

`lengths` is CPU RAM, CIRAM, cartridge RAM, CHR RAM, picture bytes, FDS sound
state. The picture is 256x240 little-endian u16 colour indices (`index |
emphasis << 6`). Version 1 had neither the FDS length nor its blob.

```python
import sys; sys.path.insert(0, "tools/widescreen")
from cycframe import records, picture_indices, backdrop
for r in records(path, want=("frame", "cycles", "ram")):
    ...
```

- **`want`** names the fields to materialise; everything else is `seek`-ed past.
  That is free, and it is **not a speedup for this game**: its cart has no
  cartridge RAM and no CHR RAM blobs, so `blank_extent.py` skips 4 KiB of a
  127 KiB record and the timings are unchanged. The saving is real on a cartridge
  that has them. `want` is worth having for the honesty, not the microseconds.
- **`r.cycles`** is the per-frame cycle count, which every one of the four
  parsers was discarding as an unnamed unpack field. Measured on a 400-frame
  `sdb_sweep` log: **29780.5 cycles/frame**, against the documented NTSC 29781.
  That is a free cross-check on any `--frame-log`.
- **Truncation is bounds-checked.** Seeking past EOF succeeds in Python and the
  next read just returns `b''`, so a log cut mid-record would otherwise still
  yield that record — silently, on exactly the runs where the data is short. The
  original four all had that hole. Verified: cutting 1 B … 400 KB off a 400-frame
  log yields exactly `400 - floor(cut / 127300)` records for every `want`-set.
- A bad magic or an unknown version is a `SystemExit` naming the path, not a
  traceback.

## `nametable.py` — why the margins can be read, not remembered

```bash
python3 tools/widescreen/nametable.py tmp/ws/throw.bin --rows 14,16,18,24,28
python3 tools/widescreen/nametable.py tmp/ws/throw.bin --stability 640 760 6,7,8,16,17,27
```

Claims it backs:

- **The court is a 512-pixel-wide looping stadium.** The 64-tile span across both
  nametables reads as `C0 C0 C0 C0 | 4E 4D … | 04 03 … | 2C 2B … | C0 C0 C0 C0` —
  backdrop, left sideline, crowd, right sideline, backdrop. That is why the
  widescreen compositor resolves margin pixels from the nametable instead of
  remembering them the way wideNES does, and why it needs no world cache, no
  isolated guest call and no hook sites.
- **The world is static for the whole match.** `--stability` reports the number
  of differing tile bytes frame to frame; it is 0 over a match, so the nametable
  a margin column needs is already correct at present time.
- **Attributes live at page offset `0x3C0`, not `$2800`.** The last line of every
  dump is the attribute region. This cart is horizontally mirroring, so `$2800`
  aliases `$2000` and the textbook attribute address reads tile bytes.

## `blank_extent.py` — how much overscan may be cropped

```bash
python3 tools/widescreen/blank_extent.py tmp/ws/throw.bin tmp/ws/idle.bin
```

Reports, per row and per column, how many frames carry a non-backdrop pixel. A
band that is 0 in **every** frame can be cropped with certainty; anything else
cannot. Measured result for Super Dodge Ball over 2112 frames with ink:

| band | frames with ink | verdict |
|---|---|---|
| columns 0–7 | **0 / 2112** | removable |
| columns 248–255 | 1372+ | content — keep |
| rows 0–15 | 2 / 2112 | frame 420 only |
| rows 232–239 | 2 / 2112 | frame 420 only |

The two are the **same frame in both vectors**: frame 420, a full-screen wipe
whose top and bottom are deliberately filled. So the vertical bands are not
lossless and the mod does not offer a vertical crop; it *reveals* the 8 clipped
left columns instead, because cutting them would splice the world (see
research.md §25).

## `objects.py` — how many objects the game culls off-screen

```bash
python3 tools/widescreen/objects.py tmp/ws/objs.bin --cull
python3 tools/widescreen/objects.py tmp/ws/objs.bin --records 610
```

Claims it backs (research.md §26):

- **The game places every sprite in a 16-bit screen coordinate and then hides
  anything outside `[4, 255]`.** `$8483` is the last instruction before the cull
  at `$8488`–`$849A`; `$84A1` is where the 16-bit X is truncated to an OAM byte
  (`OAM X = X16 - 4`). The single-sprite emitters reach the identical cull at
  `$8302`/`$8342`. Measured on the running binary: X16 = 208 lands at OAM `$CC`,
  Y16 = 82 at `$99`.
- **This is not an edge case.** Over 61 match frames, **61/61 have at least one
  object off-screen** and **293/732 objects (40.0%) are off-screen at any time**,
  with 12 objects and 6 off-screen in the worst frames. `--records <frame>` prints
  the per-object table with each object's screen column, including negative ones.

The record layout read here is the one the *builder* writes (`$E378`–`$E3A1`):
bytes 0–2 are the state byte and two selectors, bytes 3–4 a 16-bit
camera-relative X, bytes 5–6 a 16-bit absolute value. `--cull` subtracts the
camera from bytes 3–4 to get each object's screen column.

One thing `--cull` cannot show, which cost an afternoon: the record is refreshed
by the game **every frame for every object**, whether or not the object is on the
display list at `$067C` — and most off-screen objects are *not*. Over frames
600–700 of the pan vector `$8231` fires for record 2 four times and record 8 once,
and those are the two objects standing in the margins. So the record, not the
emission, is what the margin sprites are placed from, and any lifetime measured in
emissions blinks exactly those two objects out.

## `margin_track.py` — per-sprite audit of the margin sprites

```bash
mkdir -p tmp/mt
SDB_TRACE_CAPTURES=500-1200 ./build-cycle/nes_game \
  "roms/Super Dodge Ball (USA).nes" --frames 1200 \
  --input tas/vectors/sdb_sweep.input --ram-init zeros --widescreen 16:9 \
  --overscan --present-out tmp/mt/w_ --present-every 1 >/dev/null 2>tmp/mt/trace.log
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" --frames 1200 \
  --input tas/vectors/sdb_sweep.input --ram-init zeros \
  --frame-log tmp/mt/sweep.bin --frame-log-frames 0:1199
python3 tools/widescreen/margin_track.py tmp/mt/trace.log --records tmp/mt/sweep.bin
```

`SDB_TRACE_CAPTURES` prints one `sdbw` line per presented frame listing every
margin sprite the compositor painted, with the object index and the screen column
it landed on. That line is the ground truth for "what ended up in the margins",
and this reads it the way an eye cannot: one row per object, one column per frame.

| report | means |
|---|---|
| `gone` | a live record, off-screen, nothing drawn — the blink |
| `ghost` | two parts of one object within a pixel of each other on a row |
| `shift` | the object moved further than its record and the camera did |
| `part` | a wholly off-screen object holding fewer parts than it held |

Current baseline: **701 sweep frames, eleven objects, no anomalies**, at 16:9 and
32:9, with and without `--overscan`, and with the character-flicker feature on.
Objects 2 and 8 — the two the display list almost never contains — read **701/701**.

**That baseline is not the whole story, and the gap has a name.** An object
*straddling* the band is not judged by any of the four checks: `part` only fires
for objects wholly outside the viewport, and an object at screen column 5 holding
2 parts instead of 8 reads clean. That is exactly the shape of the seventh bug in
research §26 — a ghost sprite the game never emitted, drawn in the band and
clipped at column 8. The audit cannot see it; only the trace can, which is what
`oam-band:` on the `sdbw` line is for.

**Use a played session for anything you cannot schedule.** The four vectors here
are hand-written and all four missed it. `tools/play_record.sh` records one:

```bash
tools/play_record.sh bar-artifact 2000
# then, instead of this script's own replay commands:
SDB_TRACE_CAPTURES=1140-1180 nes_game ROM --config tmp/bar-artifact/config.ini \
    --virtual-pad <converted vector> --ram-init zeros --widescreen 16:9 --overscan \
    > tmp/bar-artifact/replay.log 2>&1
python3 tools/widescreen/margin_track.py tmp/bar-artifact/replay.log
```

`Player1Source = 2` is required for a `--virtual-pad` replay — player 1 is the
keyboard and player 2 the controller, and getting it wrong leaves the guest
sitting at the title screen looking like the feature does nothing.

## `band_fault.py` — bar discontinuity across the revealed band

```bash
python3 tools/widescreen/band_fault.py tmp/bf --frames 500:700
```

Needs an `on_*.png` / `off_*.png` pair from the same schedule. Reports, per
frame, any band column whose bar rows disagree with the machine's own columns
immediately right of the band, split into reconstruction (present with
`--margin-sprites 0`) and margin-sprite (only present with them on).

**Its `BAR` colour is a placeholder and its output means nothing until you sample
the real one** — the constant is a guess written before the tool was ever run, and
a wrong colour makes every frame read as "continuous across the band edge",
which is a clean bill of health for a picture you never looked at. Sample the
bar's RGB off a frame first, or use a diff against a `--margin-sprites 0` run
instead, which needs no colour at all and is what actually located the ghost.

**Use `sdb_sweep`, not `sdb_idle`.** A still camera hides every boundary artefact
in this feature; all six of the bugs in research.md §26 needed a character to walk
clean across an edge.

**`ghost` is the one to take seriously.** A character is sixteen columns of two
eight-wide sprites, so two halves placed on different bases come out one pixel
apart and the player is drawn at a sixteenth of his width — which reads as "shifted
a pixel, slightly the wrong size", and comes and goes as the two bases drift in and
out of agreement.

What it deliberately does **not** check is a margin sprite drawn on top of the
machine's own copy. Tile-and-row matching against OAM reports thousands of false
hits (every player shares the same tiles), and matching the OAM *slot* cannot work
at all, because `$0617` only advances for sprites the game actually draws. That
property is proved structurally instead: the blit is clipped to the columns the
machine does not own, so a margin-sprite run and a `--margin-sprites 0` run must
differ by **0 pixels** across the machine's 256 columns, every frame.

## `json_trace.py` — the structured trace (`SDB_TRACE_JSON`)

The other four read prose. This reads the machine-readable stream, which exists
because two of the seven §26 bugs were the prose lying rather than the feature
misbehaving: a missing newline made `margin_track.py`'s regex match nothing on
exactly the runs where you enabled the trace to run it, and a `part` check that
only fired for wholly off-screen objects let the seventh bug through. Both were
parsing and ordering faults. `json.loads` per line cannot care where a closer
was printed.

```bash
mkdir -p tmp/jt
SDB_TRACE_JSON=600-660 ./build-cycle/nes_game \
  "roms/Super Dodge Ball (USA).nes" --frames 661 \
  --input tas/vectors/sdb_sweep.input --ram-init zeros --widescreen 16:9 \
  --overscan --present-out tmp/jt/p_ --present-every 1 >/dev/null 2>tmp/jt/trace.log
python3 tools/widescreen/json_trace.py summary tmp/jt/trace.log
python3 tools/widescreen/json_trace.py flicker tmp/jt/trace.log
python3 tools/widescreen/json_trace.py margin  tmp/jt/trace.log --objects 2,8
```

Three record kinds, discriminated by `"k"`, on one line each:

| kind | when | carries |
|---|---|---|
| `f` | frame begin | flicker counters, `scr`/`cam`, and **every live OAM entry** |
| `m` | composite | what this presented frame painted, per object, per part |
| `r` | exit | run totals |

`f` and `m` describe different instants and do not share a frame — the
compositor runs after the frame it is presenting. Join them on `"f"` knowing
that.

Each margin part carries the branch the draw site took: **`drawn`**, `machine`
(the machine owns those columns), `ghost` (in the revealed band with no OAM
entry behind it — §26's seventh bug), `clip` (straddles into columns we do not
own), `oob`. A recycled record is emitted as `"stale": n` with an **empty**
`parts`, because the draw site skips that object before any placement decision
exists for it.

**`flicker` is the instrument plan item 14 is waiting on.** It prints live OAM
against the mod's published list in the same frame, which is the question that
bug turns on — does the game emit fewer sprites in Bean Ball, or does the mod
drop them? `pub` is the presented list, `oamn` the live OAM count. It only
prints the interpretation on a ≥30% collapse, because `pub` jitters by a few
sprites per frame and a hint that fires on every run trains you to ignore it.

**What it does not replace.** `margin_track.py`'s *temporal* checks — `gone`,
`shift`, a `ghost` that persists across frames — are still its job. This gives
you the per-frame truth without a regex; that script gives you the trend.

Verified inert: with `SDB_TRACE_JSON` unset, 1937 human trace lines and 661
presented PNGs are byte-identical to a run with it set, and the JSON stream is
simply absent (0 records vs 123).

## `bounds_gate.py` — nothing is drawn past the court's own bounds

The bounds are **`[40,480)`**, and they come out of the game rather than off the
art: `$C3/$C4` is the camera, clamped at `$E6AB` to `[$28,$E0]` = `[40,224]`, so
the machine can only ever display `[40, 224+256)`. There is no per-level table.
See research.md §25 for the disassembly and for why an earlier nametable-based
version was wrong.

This asserts the property on the **presented frames**, not on a counter:

```bash
mkdir -p tmp/bg
SDB_TRACE=1 ./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" --frames 1200 \
  --input tas/vectors/sdb_sweep.input --ram-init zeros \
  --mods-root build-cycle/mods --widescreen 16:9 \
  --present-out tmp/bg/s_%05d.png --present-every 1 2>tmp/bg/trace.log
python3 tools/widescreen/bounds_gate.py tmp/bg 16:9 s 40 480 tmp/bg/trace.log 430
```

Every margin column whose world column falls outside the bounds must be the
frame's own backdrop. Results:

| capture | frames | judged at | result |
|---|---|---|---|
| stadium sweep | 770 court | `[40,480)` | **0 fail** |
| level 2, second attempt | 2617 | `[40,480)` | **0 fail** |
| level 2, first attempt (old build) | 681 | `[0,512)` | 0 fail |
| level 2, first attempt (old build) | 681 | `[40,480)` | **275 fail** |

The last row is the control: same capture, same gate, new bounds — and the
failures bracket the reported frame 4172.

**It was wrong five times, and every error was a false POSITIVE**, which is the
safer direction to be wrong in and still not a reason to believe it. In order:
the backdrop is not always black (it is palette entry 0, a per-screen value —
hardcoding it reported 635 of 4355 frames as overrun when the margin was entirely
backdrop); the scroll alignment was assumed rather than measured (substituting a
camera of 40 for one of 216 reported 20550 px on a frame that is exactly clean);
`native_x0` is in image pixels while 256 is in canvas columns, so the right margin
started 128 columns early at scale 2 and swept the machine's own picture into the
check; the output prefix has three observed forms so it globs rather than formats;
and it exits **2** rather than 0 when it examined nothing.

`from_frame` skips boot/title/menu, where there is no court to bound.

## `zp_writers.py` — every instruction that writes a zero-page byte

A raw byte scan for `STA`/`STX`/`STY`/`INC`/`DEC`/`ASL`… against a zero-page
address. It is how `$C3/$C4` was found to be written by seven separate
routines, one of which (`$E6AB`) turned out to be the camera clamp:

```bash
python3 tools/widescreen/zp_writers.py C3 C4
python3 tools/dis65.py "roms/Super Dodge Ball (USA).nes" E5D8 20 $((16 + 7*16384 + 0x25D8))
```

It reports **data that looks like an opcode as well as code** — a linear sweep
cannot tell them apart, and the output is a list of candidates to disassemble,
not a list of answers. Confirm every hit with `dis65.py`.

## `anchor_gate.py` — did the camera lock hold still, and change nothing?

For `widescreen`'s `camera = locked` option (research §28). Three claims:

1. **The view does not move.** `anchor` is the world column at canvas column 0;
   locked it is one value for the whole run, derived from the width alone.
2. **The anchor changes nothing else.** Each run's own machine block is compared
   against the *same* stock frame using *each run's own* recorded anchor, and the
   per-frame differences must be identical. The machine's own 256 columns are the
   strongest thing to check, and this form of the check has no frame-alignment
   assumption in it.
3. **The court is on its own picture.** Canvas column 0 holds world `anchor`, so
   the court's edges are at `40 - anchor` and `480 - anchor`; both must be inside
   the canvas on every frame.

`--stock` is not optional. `SDB_TRACE_JSON` must be on for the anchor records —
they are emitted as `{"k":"anchor",...}`, one per composed frame.

```bash
mkdir -p tmp/anchor
for m in locked follow; do
  d=tmp/anchor/$m; mkdir -p $d; extra=""; [ $m = locked ] && extra="--camera locked"
  SDB_TRACE=1 SDB_TRACE_JSON=400-760 ./build-cycle/nes_game ROM --frames 760 \
    --input tas/vectors/sdb_sweep.input --ram-init zeros --widescreen 32:9 $extra \
    --present-out $d/f --present-every 1 >/dev/null 2>$d/trace.log
done
mkdir -p tmp/anchor/stock
SDB_TRACE=1 ./build-cycle/nes_game ROM --frames 760 --input tas/vectors/sdb_sweep.input \
  --ram-init zeros --present-out tmp/anchor/stock/f --present-every 1 >/dev/null 2>&1
python3 tools/widescreen/anchor_gate.py --frames tmp/anchor/locked \
  --trace tmp/anchor/locked/trace.log --follow tmp/anchor/follow \
  --follow-trace tmp/anchor/follow/trace.log --stock tmp/anchor/stock \
  --frame-from 421 --expect locked --reveal
```

**Run it against the follow capture as well. It must FAIL**, on claim 1, with a
list of anchor values. A gate that only ever passes is not a gate, and claim 1
is one integer that a broken run would report as a constant.

Baseline: **339/339 frames, one anchor, 0 off-canvas, machine block identical on
every frame** at both 32:9 and 21:9; 1800 frames of `sdb_throw` give one anchor
over 1379 anchored frames, the other 373 being menus and pre-court frames left
centred on purpose.

The gate treats the two regimes separately, using the per-frame `here` flag:
frames the anchor engaged on must share one anchor, and frames it declined must
have `x0 == xh`. That second half is the menu check — a title screen or a menu
has a scroll of 0, which is outside the game's camera window `[40, 224]`, so the
court bound does not describe it and the anchor stands down. Without the split, a
run that examines menus would report their centred positions as "the view moved".

### Two traps, both of which produce a failure that is not there

- **The anchor record with `f = N` was written by the compose that produced
  presented file `N-1`.** Pair it with file `N` and the gate reports 26
  failures, every one a camera-stepping frame, each looking exactly like a
  7-pixel placement bug. It is only visible when the scroll *changes*, because
  otherwise a one-frame offset compares two identical pictures. To settle it,
  scan the canvas for where the block actually is: file 596's block is where
  anchor **597** says.
- **Never compare one run's pixels to another's.** Claim 2 reads as "locked
  canvas == follow canvas translated", which is true and was measured directly,
  but it needs both runs' presented indices to agree and they do not reliably.
  Compare each run to the same stock frame instead.
- **The flicker mod has to be ON for a compositor gate.** Every scripted widescreen
  check runs with it off, and with it off the wide path in `sdb_present` copies
  the compositor's canvas straight through — `redraw` is false and no copy is
  made. That is how the camera anchor shipped a compositor bug (the HUD sliding,
  because `sdb_present` stamped all 240 rows at the court's one offset while the
  compositor places the court and held bands at two) with 701/701 frames
  byte-identical and two clean aspect gates. Gate the pair.

`--reveal` / `--no-reveal` says whether the run revealed the 8 clipped columns,
because that changes what the machine's block contains: widescreen leaves them
reconstructed rather than stamping the machine's picture over them. The reveal is
**on by default on every path** now (`--widescreen`, the launcher, `--mods-root`),
so `--reveal` is right for the command above and `--no-reveal` is right for a
`SDB_OVERSCAN=0` run.

## `native_cols.py` — the machine's own 256 columns, in three parts

Research §34. Compares a `--present-out` run with margin sprites **on** against
the same run with `--margin-sprites 0`, and reports where the pictures differ.

```bash
mkdir -p tmp/nc/on tmp/nc/off
for ms in 1 0; do
  d=tmp/nc/$([ $ms = 1 ] && echo on || echo off)
  cp -r build-cycle/mods tmp/nc/mods
  SDB_TRACE=1 SDB_TRACE_CAPTURES=0-399 ./build-cycle/nes_game \
    "roms/Super Dodge Ball (USA).nes" --frames 400 \
    --input tas/vectors/sdb_sweep.input --ram-init zeros --widescreen 16:9 \
    --margin-sprites $ms --present-out $d/p --present-every 1 \
    >/dev/null 2>tmp/nc/$ms.log
done
python3 tools/widescreen/native_cols.py tmp/nc/on tmp/nc/off tmp/nc/1.log
```

**Why it exists: the gate it replaces could not pass.** docs/verification.md asked whether
the machine's 256 columns "differ by 0 pixels on every frame". On the committed
build, 400 frames of `sdb_sweep` at 16:9 with the reveal on:

| region | px | what it is |
|---|---|---|
| native 0-14 | 13229 | the PPUMASK band the reveal exists to fill, plus the sprite parts that bleed out of it |
| native 248-255 | 3338 | the right seam, where the machine's buffer clips at 255 |
| **native 15-247** | **136** | the machine's own run — **this is the number that matters** |

Only the third is a failure, and it is **136 on six frames of 400 on this build
and on the one before it** — so it is the figure to compare when gating a change.
A gate that cannot pass cannot have been run; this one can.

**The index trap.** `--present-out` writes capture file `N` for host frame `N+1`,
so a frame's native block sits at `x0[N-1]` or `x0[N]`. The first version took the
**union** of those two windows, which is wider than the block and reported 35
failures that were entirely band and seam. It now takes the union **and** requires
the narrow reading to be clean, so being off by one cannot make it pass. The same
care belongs in any tool pairing a capture with a trace line.

Exit 0 clean, 1 pixels inside the machine's own run, **2 measured nothing** — and
a clean pass over zero frames is the failure this project keeps paying for, so
read the frame count in the output.

## `cmp_captures.py` — two captures, frame by frame

Research §39. The **pre/post instrument**: the same schedule on two builds,
compared pixel for pixel. The margin's recorded baselines do not reproduce
(research §34, plan item 19), so a verdict against a quoted number means
little — a comparison of two builds on the same inputs needs no baseline at
all.

```bash
python3 tools/widescreen/cmp_captures.py tmp/before tmp/after
python3 tools/widescreen/cmp_captures.py tmp/before tmp/after --regions
```

Both arguments are directories of `w_<frame>.png` files, as `--present-out`
writes them. Exit 0 identical, 1 they differ, 2 nothing was compared — and a
clean pass over zero frames is the failure this project keeps paying for, so
read the frame count in the output.

**Compare a windowed capture with a windowed capture.** A headless replay of
the same vector is a different machine (docs/known-issues.md), so the two differ by the
game state as well as by the frame index, and neither difference is what you
are looking for.

## `margin_delta.py` — what the margin contributed to a frame

Research §39. The margin draws the characters the game culled off-screen; what
it *contributed* is the difference between a run with the margin sprites on
and the same run with `--margin-sprites 0`.

```bash
python3 tools/widescreen/margin_delta.py tmp/on tmp/off 452 453 588 589
```

Per frame: the differing pixel count and the column bands it is in. Two uses:
comparing **two frames of one run** answers "did the margin change between
these?", and a jump in the contribution is the margin redrawing something — a
doubled character, a body that went missing, a character that vanished for two
frames. Comparing **two builds** answers "did my change move the margin's
contribution?".

**The count is a POSITION measure, not a layering one.** A character walking
off the machine's left edge takes its green pixels with it, so the count falls
with the position even when nothing about the layering changed. Read the
layering on the machine's own picture (`--margin-sprites 0`) and on the frames
where both characters are still inside it.

## `layer_order.py` — the depth rule, as a gate

Research §39. The court is drawn in perspective, so the character further UP
the screen is the one BEHIND and the one further down is in front. The margin
paints into a canvas where the last one painted is on top, so it must paint
its objects **top to bottom**.

```bash
python3 tools/widescreen/layer_order.py tmp/after/trace.log
```

The `sdbw` line lists the objects in the order the margin painted them, and
each object's header carries the row it was sorted by (`r=`), so the order can
be read off the trace and compared with the rule. Exit 0 in order, 1 out of
order, 2 nothing checked.

## `menu_toggle.py` — flip a mod feature in the in-game menu, mid-game

Every toggle in the menu runs a **full activation pass** — all reset callbacks,
then all committed plugins — so toggling the upscaler re-runs the widescreen
callbacks, and anything `sdb_ws_disable` destroys is destroyed by a feature
nobody touched (docs/verification.md, "Reproducing a mod toggle mid-game"). The menu exists
only in the windowed host, it pauses the game, and the only scriptable door into
it is the host's TCP `menu` command, which navigates by KEY and not by name — so
this tool takes row **counts** and leaves the eye on a screenshot to confirm the
row.

```bash
SDB_VECTOR=tas/vectors/sdb_sweep.input SDB_FRAMES=900 SDB_ANCHOR=0 \
  SDB_TCP=9097 SDB_CAPTURES=400-900 tools/play_record.sh repro 900

python3 tools/widescreen/menu_toggle.py --port 9097 --at 700 \
  --section-downs 6 --row-downs 6 --toggle --shot tmp/repro/menu.png
```

Sections: Display, Graphics, Audio, System, Controls, Cheats, Mods (6 DOWNs).
Mods rows: Remove character flicker, CRT/Composite, Diorama, Camera pitch, PPU
overclocking, Extra scanlines, **Upscaler (6)**, Algorithm, …

It resizes the window to 1100×700 first, because at the capture's pinned
`WindowScale = 1` the right pane is clipped and a `layer=ui` shot shows
"Display" and nothing else; and it paces the keys ~0.12 s apart, because the
menu drops batched ones. Neither changes guest state. Exit 0 when every step was
accepted, 1 on the first refusal, 2 if the debug port never came up.

## `margin_parts.py` — how many margin parts exist, per frame

The per-frame instrument for a **reset**: `sdbw f=N … [o3n=8 …][o4n=8 …]` is the
compositor's own statement of what it holds, so summing the groups gives what a
placement gate cannot see.

```bash
python3 tools/widescreen/margin_parts.py tmp/repro/trace.log --from 690 --to 760
python3 tools/widescreen/margin_parts.py tmp/repro/trace.log --zeros
```

`--zeros` prints each run of empty frames with the count held just before it, and
exits 1 when there is one. The mid-game toggle reads **71 parts over 11 objects →
0 for four frames (726–729) → 28 → 59**. The run's exit summary says nothing
about it (`23158 drawn, peak 60`) because the store refills in a second of play —
which is why this is measured per frame or not at all. Exit 2 when the trace
holds no `sdbw` lines, i.e. `SDB_TRACE=1` was not set or nothing presented.

## Attribution

Written for this project, with no third-party code. `cycframe.py` reads the
`--frame-log` format documented in `runner/cyc/cyc_host.c` (`write_frame_log`);
`anchor_gate.py` reads the presented PNGs the host writes and the compositor's own
JSON trace lines, both of which it documents the shape of inline; `native_cols.py`
reads the same PNGs and the `sdbw f=N x0=M:` trace line. Pillow is the
system package the rest of `tools/` already uses.