# Known Issues & Pitfalls

Environment, process and engine facts that cost real time and are not bugs in the
game. Bug narratives live in [`research.md`](research.md); gate failures live in
[`verification.md`](verification.md) and [`plan.md`](plan.md). This file is the
"why did my run do that" reference.

## The build wipes `build-cycle/mods/state.toml`

Every `cmake --build` re-copies the mod catalog beside the executable **without**
the `state.toml` — the window's feature selection is player state, not repo
state. A build therefore leaves every feature **off**, and the run reads "0
handled" with half the callback count, which looks like an engine regression.
For any mod run, restore your enabled state first (re-tick in the launcher — it
persists there — or write a `state.toml` you keep). The pristine all-off state
is simply a build with no `state.toml` at all.

## Never run two `nes_game` against one mod catalog

`build-cycle/mods/state.toml` is shared mutable state. Four concurrent gate runs
once left a capture's `state.toml` with all features `enabled = false`, and the
next replay silently ran stock — a different guest, reported as 77 changed
frames. Copy the catalog per run; never overlap runs that share it.

## A capture's config must carry the player's input map

`play_record.sh` writes the window config from scratch so the picture cannot drift
with the launcher, but bindings are not picture state: they decide who can play.
The compiled defaults put player 1 on the keyboard and player 2 on a **gamepad
with no keyboard keys** (`cyc_bindings_default`, `cyc_input.c`), so a config that
drops `[Input]`/`[Keyboard.PlayerN]` leaves a launcher-configured keyboard player
2 unbound — those P2 keys work in game, do nothing while recording, and the
vector comes out P1-only (`2:` lines absent). The script copies the input sections
out of `${BUILD_DIR}/config.ini` (`SDB_BINDINGS=launcher`, the default);
`SDB_BINDINGS=default` is the stock reproduction. Before blaming the game, check a
played vector for `2:` lines.

## Windowed `--present-out` runs the game in slow motion — pin the capture resolution

**Measured, not inferred.** 600–900 windowed frames under Xvfb, same schedule;
ideal is 60.0988 fps (29781 cycles/frame).

| config | fps |
|---|---|
| stock, nothing on | 55.6 |
| + widescreen + reveal + flicker, **no** `--present-out` | 54.5 |
| fullscreen, `WindowScale = 3` (1080p), `--present-every 4` | 41.5 |
| `WindowScale = 3` (1278×720), `--present-every 1` | 29.4 |
| `WindowScale = 2` (852×480), `--present-every 1` | 40.9 |
| **`WindowScale = 1` (426×240), `--present-every 1`** | **54.1** |

The cost scales with the **renderer's pixel count**, not the file size:
`present_shot()` (`cyc_sdl.c`) does `SDL_RenderReadPixels` on the output size, so
upscaling costs frames and adds no information. Not vsync; not fixable by
compressing the PNG (the readback dominates). Mechanism: the pacing loop's
"fell behind, don't catch up" fallback fires, so the run drops to ~2/3 speed
**with the audio**. It is not a correctness problem, but the game is unplayable
and runs are incomparable on wall clock.

**Fix: pin the capture resolution** by deriving a config rather than
hand-writing one (keep `Player1Source` — it decides which port the player is on):

```bash
sed -e 's/^WindowScale = .*/WindowScale = 1/' \
    -e 's/^Fullscreen = .*/Fullscreen = 0/' \
    -e 's/^VSync = .*/VSync = 0/' \
    build-cycle/config.ini > tmp/<name>/config.ini
# then pass --config tmp/<name>/config.ini
```

Widescreen is `--widescreen 16:9`, independent of `WindowScale`. Use
`tools/play_record.sh` (`SDB_SCALE`, `SDB_SHOT_EVERY`, `SDB_UNLIMITED`) rather
than assembling this by hand. Never pass `--present-out` at fullscreen scale.

## `--present-every` is not a screenshot-density knob — it throttles presenting

It decides how often the frame is presented at all, and the compositor only runs
on a presented frame. At `--present-every 200` over 1200 frames the compositor
ran ~6 times and `margin sprites:` read **167 drawn** instead of 33885.

- **Every `drawn` / `composed` figure is stride-dependent and only comparable at
  stride 1.** One at another stride is not a regression, it is meaningless.
- **Never widen the stride to save disk or time.** Halve the frame count, or
  write somewhere you can delete.
- A run with **no** `--present-out` at all never runs the compositor either —
  it prints no `widescreen:` line, which looks like the feature doing nothing.

## A windowed capture and a headless replay are different machines

Two windowed runs of one schedule are byte-identical. A headless replay of that
recorded vector is **not**: frames 0–3 match, then it diverges at **frame 4**
(`sdbc` scroll 32 vs 256) and ends on a different game state (2666 vs 2121
off-edge captures, 32200 vs 15504 margin sprites drawn, 769 vs 752 frames
composed). Pacing cannot cause it; it is not the input; the divergence starts
before the first press. **Cause is unattributed — do not guess.**

**Analyse a windowed capture where it was made.** `trace.log` is the ground
truth and `tools/widescreen/margin_track.py` reads it directly, needing no
replay. A replay comparison cannot decide whether a margin change is safe — it
once reported **0 differing pixels over 1263 frames** on a build that visibly
doubled a running player, while the played capture differed on **267 frames**.

### A save state gets you back onto the same machine — for a while

`tools/play_record.sh` writes a save state with every capture; loading it puts a
headless replay **exactly** back on the played run (CPU, RAM, PPU, picture,
mods' records, byte for byte — `tools/state/`, research §33).

| capture | anchor | guest drift at +3 | at +9 |
|---|---|---|---|
| `sdb_throw.input`, scripted | 605 | 0 bytes | **85 bytes** |
| a played session | 604 | 0 bytes | **0 bytes** |

The drift onset is **content-dependent — never quote it as a frame count.** Two
states cannot be taken closer than ~6 frames apart, so the verification probe
(`SDB_ANCHOR_PROBE`) defaults off. Ruled out: an index error, the APU, and
input timing. This is a measurement of the divergence, not an explanation of it.

## Trace/capture index traps

- **`--present-out` indexes one frame ahead of the trace.** Capture file `N`
  holds host frame `N+1`; a frame's native block sits at `x0[N-1]` or `x0[N]`.
  Hedge with the union of the two windows **and** require the narrow reading to
  be clean, or an off-by-one disguises itself as band/seam failures.
- **A windowed capture's file number matches the trace's frame number; a
  headless one is one different** (file N is the trace's `sdbw` N+1). Tools that
  pair a picture with a trace line take the union of the candidate windows.
- **`SDB_TRACE_CAPTURES` narrows a trace, it does not start one** — it is gated
  behind `SDB_TRACE=1`.
- **`--load-state` restarts the mod's `s_frame` at 0**, so trace windows are
  relative to the *loaded* frame, not the host frame number.

## Tooling traps that cost a run each

- **`NESRECOMP_NO_LAUNCHER=1` does not apply `[feature.values]`.** The launcher
  applies them; pass `aspect` and `camera` as CLI flags. The reverse also bites:
  `build-cycle/mods/state.toml` carrying `camera = "locked"` makes a "follow"
  gate run locked and pass for the wrong reason. **Derive a catalog per run.**
- **The game's camera clamp is one-sided, on the *target*.** `$A6AF: LDA #$28 /
  CMP $61 / BCC` skips the store when `$61` is already below 40, so `$C3` can be
  lower than 40. Measured `$C3` spans **[32, 216]**, not the nominal [40, 224];
  a leftward throw holds 32 for 32 frames. Any bound written against `[40,224]`
  as a hard limit is wrong on the left.
- **`bounds_gate.py` cannot be run under `--camera locked`** — it derives world
  columns from the presented scroll, which the anchor changes. Run it in follow
  mode.
- **The launcher applies `camera`/`aspect` even when the feature is disabled.**
  An all-off catalog still runs a locked-camera, widescreen-configured game
  unless it carries `aspect = "stock"` and `camera = "follow"` — gate 8 is vacuous
  otherwise.
- **A `state.toml` naming a feature this build does not have hard-fails the
  whole catalog.** Delete it and let the launcher rewrite it.

## The Windows gate's launcher check cannot pass on this machine

`tools/release/gate-mingw.sh` gate 5, "the launcher opens", needs a GL context
under Xvfb. This machine's Xvfb cannot make one: the launcher prints its SDL
runtime line and then dies with `X_GLXCreateContext ... BadValue`, and
`DISPLAY=:98 glxinfo` fails with the same error, so it is the X server's GL
stack rather than the binary. Gates 1–4 still run and pass — including the one
that matters, the guest state byte-identical to the Linux build over 3000
frames — so a release built here is verified up to the launcher window, and the
notes should not claim the fifth gate. A release built where GLX works gets all
five.

That check used to run the executable by `${WIN_EXE}` with the *copy's*
directory as the cwd, so a relative `--build-dir` pointed at a path that did not
exist from there and Wine answered `failed to open ... c0000135` — which reads
like a binary missing a DLL. It now runs the copy it made.

## A path with a space breaks an unquoted expansion

This repository's own path contains one: `/home/alex/Documents/Super Dodgeball
Recomp`. Quote every path expansion, and use an **array** for a variable holding
a program plus its arguments (`LINUXDEPLOY=(… --appimage-extract-and-run)`) — a
string is split on whitespace. When a script is given an absolute path for the
first time, that is when to find this class of bug.

## A tile index is only art together with its CHR bank

Both mod sprite layers hold tile indices across frames (the margin's parked
objects; the flicker mod's published list), and the mapper remaps CHR under them
(the boot churns banks every frame or two; the win transition flips at frame
1507 — research §40). Every stored tile index carries a **CHR epoch**
(`sdb_chr_sample`, one fingerprint of 64 CHR samples per frame at frame begin);
consumers refuse a part or entry whose epoch is dead — frame-begin retires
stale parts outright, and when the published list dies the mod stands its own
layer down and presents the machine's picture. The machine's own transient
garble at a bank switch is authentic guest behaviour and stays.

**A list is not one bank wide.** Refusing only the *dead* entries is not
enough: a build straddles the switch. Measured on Bean Ball's SELECT PLAYERS
screen, a build that starts late in frame N finishes early in N+1 with 32
entries under the old bank and 16 under the new. Keeping only the 16 drew one
row of six characters and left the other two rows blank for that frame
(1644 pixels against stock at frame 186). So **any** entry off the live bank
now stands the whole layer down, partial keep included, and the frame presents
the machine's picture — the PPU painted each scanline with the bank live for
it, so that picture has both halves right. The same test covers the fresh list:
a build that spans a switch is that list, and its old-bank half cannot be
repainted either.

**A build boundary is not "the previous frame had no captures".** The
character-select screen emits every frame, so the capture run never resets and
`run == 1` missed the boundary: builds split 40 + 8, the 8 were one character,
and that character vanished every other frame. `sdb_publish()` now records the
boundary itself (`s_restarted`), which is what the present tests; the second
frame of a build has no boundary and presents the new list whole.

## Court input timings, measured — and input aimed earlier is silently dropped

Three separate repro attempts failed because of these; they are recorded because
they cost real time:

- **412** — the court appears (camera 128 shows up; display records populate at 421).
- **594** — the input window opens. Direction presses before this are **dropped**,
  not queued (a vector aimed at frame 500 appears to do nothing).
- **617** — a single left tap starts a run.

`tas/vectors/sdb_bar.input` is built on these; anything aimed at a court input
must start after 594.

## A played session is the only way to find the band bugs

`nes_game --record-input FILE` records the live controller to a plain `--input`
schedule; `tools/play_record.sh <name> [frames]` wraps it with `SDB_TRACE=1`,
per-frame screenshots and a save state. Hand-written vectors have all failed for
reasons unreadable in the code — the input window, the width of the pan, the
need for the player to actually run. Ten of the eleven margin bugs were found by
playing; the eleventh (a seam that flickered while the camera panned) was on a
committed vector all along but invisible to an audit that compares the margin
against itself. **Replay in a window, never headless** — a headless replay is a
different machine from frame 4.

## The margin gates do not reproduce their recorded baselines — gate with a pre/post comparison

None of the failures is caused by recent changes; all three fail identically on
the build before. Plan item 19 covers the fix. The number to carry across
builds is **136 px inside the machine's own run** on six of 400 sweep frames
(band 0-14 and seam 248-255 are the feature working; `tools/widescreen/native_cols.py`
reports the three regions separately and fails only on the third). `dupes.py`
and `margin_track.py` report 574/934 and 20/12 where their baselines said
37/367 and one/none — the baselines were taken over a frame range nothing
records. **Until re-established, neither tool's verdict means anything; gate
margin changes with a pre/post comparison of two builds.**

## Model notes (cycle backend, verified)

- Sprite palette entry-0 bytes (`$3F10/$3F14/$3F18/$3F1C`) read stale power-on
  bytes in snapshots (hardware mirrors them to the backdrop). Masked in the TAS
  diff; rendering unaffected. Upstream-noted, not ours to fix.
- Uninitialized CIRAM differs at power-on (`--ram-init` covers CPU RAM only);
  the game fills nametables within frames. Boot-frame diffs are init modeling.
- **The native share over a match is 99.8%** (0.0% from ROM, 0.1–0.2% from RAM —
  the game's own routines executing from RAM, which no compiled view covers).
  Informational, never a gate. It costs no measurable speed.
- **The interpreted and native paths produce identical guest state — measured.**
  Over 3000 frames on four vectors the `--frame-log` is byte-identical between
  the two builds (381,900,012 bytes each), cycle count included, and identical
  with the three mods enabled (107,417 hook callbacks, 157 handled, both builds).
- **A mod hook in interpreted code compiles, binds and never fires.** All twelve
  of our sites are native. The *content-mismatch* count differs between builds
  and is build-dependent — never make a gate of it.
- **The shipped tree is seeded** (`src/cycle_seeds.txt`): a release build is
  99.8% native and executes the same code as the dev tree.
- Boot staging order differs from Mesen; content converges from file 1.
  Same-index comparison stands.
- **Never publish the generated C.** The codegen folds constant ROM bytes into
  immediates, so ~28% of the cartridge's PRG appears in `game_cyc*.c` as literal
  constants. The release carries the compiled translation only — **publish the
  verification, not the translation.**
- Sprite flickering is **not** the PPU's sprite-limit; the game throttles its own
  sprites three ways (64-sprite budget with a bail at `$84B6`; an object culling
  gate on `$43 & $70 == $20`; two emitter shapes no cursor bump sees). Full
  analysis: research §2, §2.1.
- **The controller port is console hardware, not audio.** `apu_cycle()` carried
  the pad's strobe latch and shift register, and the extra blank scanlines of
  the PPU overclock freeze that clock on purpose. A pad poll that lands in the
  added window (an overclocked CPU gets there sooner) then reads one bit
  sixteen times: measured, sixteen 1s, `$F5=0xEF`, and Bean Ball's SELECT
  PLAYERS started by itself on both cartridges. `apu_controller_cycle()` is the
  controller half, clocked from `clock_cpu_devices()` whenever
  `hw_extra_timing.active`; `apu_cycle()` is unchanged, so stock timing cannot
  move. Patch 006. Any future clock that freezes the APU has to say what
  happens to the pad.

## Current constraints (`src/game.toml`)

- No discovery tuning (the stock ROM needs none) and no `[[mod_function_hook]]`
  beyond the twelve sites (ten flicker, plus `$8483` and `$8302` for the widescreen
  margins). Its `cycle_seed_file` (`src/cycle_seeds.txt`) is **not optional** — a
  hook in interpreted code compiles, binds and never fires.
- **Never add hook content keys as `bytes`** unless you intend to commit
  ROM-derived bytes — use `length` + `crc32`.
- Hook sites declare **no `id`**: they bind to plugins by address; sharing one
  `id` across sites fails `cyc_hooks_validate`.
- No `sram_map` (no-battery MMC1 has no SRAM code).
- The demo system is not a replacement for the TAS tools (plan.md item 26).
- The nesrecomp submodule tracks pristine `origin/master`; the working tree
  carries exactly the three active patches (005, 006, 007), applied by
  `setup.sh` and never committed in. Any dirt beyond those is yours. When
  the pin moves, re-roll the patches against the new base and verify with
  plain `git apply` — a failed `git apply --check` is skipped silently.
