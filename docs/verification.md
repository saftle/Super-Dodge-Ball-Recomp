# Verification & Testing

How to check a change in this repository. The user-facing summary is in
[`README.md` → Verification](../README.md#verification); this file is the full gate manual.

Ground rules:

- **A gate that cannot run is not a pass.** Most instruments here print a
  per-object table or an explicit count; silence is a broken instrument, not a
  clean picture.
- **Compare builds, not absolute numbers.** The margin gates' recorded
  baselines do not reproduce (plan.md item 19); pre/post comparison of two
  builds is the sound gate.
- **`--present-every 1`** on every captured run — it throttles presenting, not
  just screenshots, and at any stride above 1 the compositor is skipped and the
  counts are meaningless.
- **Headless runs are stock unless you pass `--mods-root`** — that is the
  intended A/B. The window always reads the catalog beside the executable.
- **One `nes_game` per mod catalog.** The catalog's `state.toml` is shared
  mutable state; two concurrent runs can turn the features off silently.
- **A windowed capture is not a headless replay.** They are different machines
  from frame 4 (research §22, §33). Analyse a capture where it was made.
- **State bytes decide.** RAM/OAM/palette/CIRAM are byte-exact vs MesenCE;
  pixels are informational across renderers.
- **`--ram-init zeros` on every comparison run.**

## Iterative Testing Procedure

After any `src/game.toml` change (display name, discovery, seeds, **or a `[[mod_function_hook]]` site**):

1. **Rebuild**: `cmake --build build-cycle -j$(nproc)` (configure re-triggers codegen; each revision gets its own generated dir)
2. **TAS**: `python3 tools/tas/run_tas.py --tas tas/sdb_4976.tas.json --frames 400 --out tas/runs/rXXX` + `diff_tas.py` — liveness 400/400 exit 0, state MATCH (mirrors masked)
3. **FAIL criteria**: nonzero exit, logged frames != requested, any state diff outside the masked mirrors

**Known baseline**: cycle 400 TAS frames → team-select, state byte-exact vs Mesen (RAM/OAM/palette/CIRAM); blargg cpu tier 25/25.

## Verifying the character-flicker mod

`--frame-log`/`--screenshot` capture the machine's native frame and never see the mod's
presentation. Check it with `--present-out`, which writes what the window would show:

```bash
# same input both ways: mod on vs off is the whole test (the feature is off
# by default, so mod-on runs pass --remove-character-flicker explicitly)
SDB_TRACE=1 ./build-cycle/nes_game ROM --frames 1100 \
  --input tas/vectors/sdb_idle.input --ram-init zeros --mods-root build-cycle/mods \
  --remove-character-flicker \
  --present-out tmp/mod/on_%05d.png --present-every 1
./build-cycle/nes_game ROM --frames 1100 --input tas/vectors/sdb_idle.input \
  --ram-init zeros --present-out tmp/mod/off_%05d.png --present-every 1
```

**Set `SDB_TRACE=1` on every mod run.** It prints one line per frame and is what turns "the
screen looked wrong somewhere" into a frame number. A healthy frame is tens of sprites; watch
the peak-list column, not the pictures.

Gates:

1. **No runaway list** — peak list size stays under ~100 and the overflow column is 0. A peak
   that climbs frame after frame is the list-boundary failure (Known Issues); it ends in a
   trail of stale sprites. The backstop column must also be 0.
2. **Flicker gone** — pick a character's on-screen box, count non-background pixels per frame:
   stdev must fall well under stock's. Truncation 8.7 → ≤1; culling (Enemy B, frames 700-909)
   55.0 → 16.6, with **0** frames at stock's culled value.
   **The roster screen is the sharpest case** (`tas/vectors/sdb_beanball.input`, USA; the JP
   vector reaches the same screen at 652): all six character boxes must hold ink on every
   presented frame from 186 on (the JP vector from 658), and no frame may carry more than
   200 pixels fewer than stock (or than the OC-only run when the overclock is on). Before
   the fix the screen flickered on every other frame: a half-built list lost one character
   (40 + 8 builds), and a list spanning a CHR switch lost two rows. `<stock>__NNNNN.png`
   and `<mod>__NNNNN.png` at `--present-every 1` are enough; the six boxes are at
   y87/135/183, x104 and x208, 16×32 each.
3. **No new artefacts** — inside the affected character's box the mod matches stock where
   stock drew him (frame 866: 0 differing pixels in B's box). Whole-frame sameness is NOT
   the gate: the culling fix shifts guest timing, so blink-phase elements (menu cursor,
   roster scroll) sit a frame apart between runs with identical game flow. Regional ink
   plus eyeballing decides.
4. **Mod off is stock** — byte-identical output with the feature disabled (1100/1100 frames,
   empty catalog vs no catalog).
5. **Play it** — a scripted idle run never reaches the states that break list bookkeeping.
   Throw (`B`; `A` passes, `A+B` jumps) from frame 445 and watch (`tas/vectors/sdb_throw.input`,
   8000-frame stress: max list 77, 0 overflow, 0 backstop). See research.md §2.1.
6. **Numbers present** — damage digits drawn every frame the guest holds them in OAM
   (108/108 steady, throw vector); menu position digits pixel-identical (menu frames 100-400).
7. **No ghost on a menu transition** — the page-clear gate (see the Known Issues
   section). `SDB_TRACE=1` prints `sdbq f= n= ret= hid=`; on a match `hid` must stay
   below 64 on every frame that holds a list, and the exit line must read
   `flicker: 1 of N presented list entries withheld` (frame 40, machine empty) and
   `margin sprites: ... 0 withheld (page cleared)`. A `hid=64` frame in the middle
   of a match is a regression: it means a sprite the machine is drawing was withheld.

Comparison numbers must come from the *same* schedule and `--ram-init`; a different input changes the match and the figures are meaningless.

**Guest state: not a pass/fail gate, but do record it.** The truncation half is presentation
only. The culling half makes the guest emit sprites it had dropped, so OAM differs (sprite slot
0 never does), per-object timers settle at a constant offset, and the picture (CIRAM) is
identical on 899 of 910 frames. Cycle count moves by 1-2 over 910 frames. "Cannot observe" is
not "byte-identical" — do not write that it is.

**One nes_game per mods dir.** `build-cycle/mods/state.toml` is shared mutable state: two
concurrent runs (e.g. a `--miss-log` run beside a mod run) can leave the feature `enabled =
false`, and the whole run silently goes native. Never overlap runs that share a mods dir.

**The TAS gate is not currently trustworthy.** Super Dodge Ball is a random game, so a fixed input schedule does not reproduce the same run: RNG divergence between the cycle backend and Mesen puts the two sides on different paths, and a red `diff_tas.py` may be that rather than a real defect. Until pre-seeding exists (pin both sides to the same RNG state before frame 0), treat TAS diffs as advisory — investigate the first divergent frame, don't assume a regression. Blargg is unaffected and remains the real engine gate.

## Verifying the PPU overclock

The extra scanlines sit at PPU line 240, between the visible picture and the NMI.
The CPU keeps running there; the APU clock (and with it the controller shift
register) is deliberately frozen. Two gates, both headless (`--ram-init zeros`),
both cartridges:

```bash
# USA: the vector reaches SELECT PLAYERS at frame 175 and holds no key after 179.
./build-cycle/nes_game ROM --input tas/vectors/sdb_beanball.input --ram-init zeros \
  --ppu-overclock 262 --frames 300 --frame-log tmp/oc/frame.log --present-out tmp/oc/p_%05d.png --present-every 1
# Japan: the same screen is reached at frame 652.
./build-jp/nes_game JP_ROM --input tas/vectors/sdb_jp_beanball.input --ram-init zeros \
  --ppu-overclock 262 --frames 1100 --frame-log tmp/oc/frame.log --present-out tmp/oc/p_%05d.png --present-every 1
```

1. **No spurious input.** `$06B2` must stay `0x00` and `$F5` must not become
   `0xEF` while the screen is waiting: USA through frame 300, Japan through
   frame 1000 (the vector's real START is at 998). This is the pad-in-the-extra-
   window bug (Known Issues, patch 006); the pre-fix signature was `$06B2=0x80`
   at frame 185 (USA) / 659 (Japan) with `$F5=0xEF`.
2. **A real press still lands.** Hold A over frames 198–220 and `$06B2` must
   become `0x80` with `$F5=0x80` (USA, frame ~201); stock does it at ~205.
   In Japan the vector's START at 998 does it at ~1003; stock at ~1004. The
   game loop runs slightly ahead under the overclock, so compare the *event*,
   not the frame number.

Pixels are not the gate — the menu cursor blinks and the group's loop runs
faster. `$06B2`/`$F5` decide. At stock timing (`--ppu-overclock 0`, or no flag)
the controller path is untouched: `apu_cycle()` is the only clock and patch 006
is a no-op.

## Verifying the widescreen mod

`SDB_TRACE=1` prints `widescreen: N composed, M pillarboxed, seam diff D px`, and whenever
widescreen is drawing the margin sprites also
`margin sprites: N captured (M off-edge), D drawn, peak P, backstop B`.
**Pillarboxed rising while composed stays flat means the reconstruction is wrong** — that
counter is the gate, and it is how the four bugs in research.md §25 were found. A healthy
match frame is `composed` with a seam diff of 1-2 px out of 61440. **A missing
`margin sprites:` line means the capture is off** (see the gate list below); **`drawn`
staying at 0 while `off-edge` rises means they are captured but not painted** — check the
`native_x0` mapping.

```bash
SDB_TRACE=1 ./build-cycle/nes_game ROM --frames 900 --input tas/vectors/sdb_throw.input \
  --ram-init zeros --mods-root build-cycle/mods --widescreen 32:9 \
  --present-out tmp/wide/on_%05d.png --present-every 1
```

Gates:

1. **Mod off = stock** — with the catalog present and every feature off, the `--present-out`
   frame is byte-identical to a run with no `--mods-root` at all. Point `--mods-root` at a
   **copy** with an empty `state.toml`; that file is shared mutable state.
   **When hand-writing `state.toml`, `[feature.values]` binds to the `[[feature]]` declared
   immediately above it** — put it after the wrong feature and the option is silently
   dropped, the feature falls back to its manifest default, and nothing warns. (`fit`
   headless also resolves to stock 256, so a lost aspect looks like "the mod did nothing".)
2. **Stock centre** — the presented native 256 columns must be pixel-identical to a stock
   run at every aspect (array-compare; the compositor copies the machine's picture back over
   its own). The one exception is widescreen's 8 revealed columns, which is the
   point of that feature.
3. **Widths** — 426/560/854 for 240 rows, using the engine's rounding. Truncating turns
   32:9 into 852 and 3.55:1.
4. **Frame 0 pillarboxes** in every mode — the background capture is not available until
   after the first frame, so the compositor declines rather than claiming an unchecked seam.
5. **No black gutter** — measure fully-black column runs in the output. The game's PPUMASK
   left-column clip puts one at the margin boundary unless the reveal is on (it is, with
   `widescreen`; `SDB_OVERSCAN=0` in the environment turns it off for this measurement).
   **And no holes in the revealed band.** Screen columns 0-7 are PPUMASK-clipped, so the
   PPU never paints them and a sprite standing there is drawn ONLY by the margin path.
   Do **not** reintroduce a `sdb_oam_has`-style test that skips a band part when OAM
   lacks it: that reads "the machine did not emit it this frame", which is the truncation
   this mod exists to undo, and it punches background-coloured holes through sprites that
   flicker as the camera pans (research §26).
6. **Nothing drawn past the court's own bounds** — the bounds are **`[40,480)`, read out of the
   game, not measured off the art**. `$C3/$C4` is the camera (`$823E/$8246: SEC / SBC $C3 / SBC
   $C4` is how OAM X is made, and the trace's `cam=` reads exactly those bytes); it is clamped at
   `$E6AB` to `[$28,$E0]` = `[40,224]`, so the machine can only ever display `[40, 224+256)`.
   Two immediate operands — **there is no per-level table**, and both courses agree: the camera
   stays inside `[40,224]`, resting at 40, max observed 216. `SDB_TRACE=1` prints the bounds in
   force on the `widescreen:` line. **Do not re-derive this from the nametable**: an earlier
   version measured how many tiles repeat the edge column and was right on the stadium *by luck*,
   while the London course's edge column varies immediately, hit a one-tile floor and got **no
   bound at all** for a whole 4355-frame played session. The end wall's tiles are also not the
   backdrop — `$C0` is 70 set bits in CHR and renders an arch, which is what painted a row of
   blue arches on black at both ends. **The bound applies to margin columns and margin sprites
   only**; inside the native 256 it would trip the seam check on a camera position that
   legitimately shows the end wall and pillarbox a correct frame. Gate it on the output with
   `tools/widescreen/bounds_gate.py`, which reads the PNGs: every margin column whose world
   column is outside the bounds must be the frame's **own backdrop**, which is palette entry 0
   and therefore not always black. Results: stadium `sdb_sweep` 770 court frames **0 fail**; a
   level-2 played session on the new build (the first to reach camera 224) 2617 frames **0
   fail**. The control is the *same* level-2 session on the old build, judged at the new bounds: **275 of
   681 fail**, top hits 4176–4183, bracketing the reported 4172 — judged at the bounds it
   actually ran with (`[0,512)`) it is 0 fail, which is what "no bound was in force" looks like.
   **This gate was wrong five times and every error produced a false POSITIVE**, so treat a new
   failure as suspect until the capture is re-derived: the backdrop is per-screen, the scroll
   alignment is measured rather than assumed, and `native_x0` is in image pixels while 256 is in
   canvas columns.
7. **Play it** — a scripted run never reaches team-select, the roster screens or the
   innings changes, which are exactly the states the seam gate has to hold through.

## Verifying the cheats (research §32)

Unlike the three presentation mods, **a cheat changes the guest on purpose** — so
every gate here is about the *engine* being correct, not about how it looks.

1. **Cheats off is byte-identical to stock.** Two `--hash-out` runs, with and
   without the cheat file loaded, same vector: `cmp` them. Baseline
   `cycles=17865922 native_cycles=13225160 (74.0%)` over `sdb_throw.input`.
   Every entry ships disabled, so *loading* the file must change nothing at all.
2. **All four code kinds land.** `AAAA:VV`, several codes on one line,
   `AAAA?CC:VV`, 8-hex PAR, Game Genie. Read the bytes back with `--mem-frame`
   and `tools/flicker/memdiff.py` — a run that *reports* a cheat is not evidence
   it fired. **The conditional must be checked both ways**: it skips when the
   compare holds nothing, and writes when it does.
3. **Game Genie ≡ the raw spelling.** `--cheat NYGEAE` and `--cheat 8048:FF` must
   be byte-identical over a run. Two spellings of one substitution, so they had
   better agree.
4. **The decoder matches the specification, not itself.**
   `tools/cheats/gg_selftest.py` asks the **real binary** over TCP and checks the
   notes' own worked examples (`GOSSIP`→`$D1DD`/`$14`, `ZEXPYGLA`→`$94A7`/compare
   `$03`). **Never check it with a Python copy** — a copy passes even when the C
   has drifted, which is the whole failure this gate exists to catch.
5. **Arm and disarm.** `tools/cheats/toggle_probe.py`. **This is the half that
   shipped broken once**: a freeze writes every frame, so "off" has to restore the
   byte it displaced, or the effect outlives the toggle with the row reading `Off`.
   The in-game menu is a mouse-driven widget, so **nothing else can drive this** —
   the TCP `cheat` command exists because this path otherwise has no gate at all.
6. **Undecodable codes are reported, not ignored.** A `.cht` with a nonsense code
   must name it on stderr. A cheat that loads and does nothing is worse than one
   that fails loudly.

## Verifying the demo system

The demo system is a separate unit from the presentation mods — it records and replays guest state, not pixels. Gates:

1. **Recording captures the RNG anchor.** `--demo-record NAME` takes a save state at frame 0 (post `sdb_power_on`). The state must include a `cyc.background` record (because `sdb_demo_start()` calls `cyc_render_capture_background(true)` before saving), so the load-side validation hook accepts it.
2. **Loading handles both old and new formats.** `sdb_demo_load()` tries loading with background capture disabled first (for demos saved without the record), then retries with it enabled (for demos saved with it). Both paths must succeed.
3. **Replay feeds inputs through both paths.** `sdb_demo_feed()` calls `cyc_session_logical_input()` (for the host's logical input) AND `cyc_set_controller()` (for the hardware `$4016`/`$4017` registers). The game reads the APU's hardware shift registers, not `g_logical_input`. Without the second call, the host's input overrides the replay.
4. **Pause blocks host input.** When paused, `sdb_demo_frame_begin()` calls `sdb_demo_feed(-1)` which processes no new input steps but still calls `cyc_set_controller()` with the held buttons, blocking host input.
5. **Full cycle via TCP.** `demo_start` → `demo_stop` → `demo_load` → `demo_pause` → `demo_resume` → `demo_stop_playback` → `demo_state`. All state transitions verified: idle → recording → idle → playing → paused → playing → idle.
6. **Browser opens and closes.** TCP `demo browse` opens the ImGui overlay; loading a replay closes it (`s_open = false`); the game continues running with `SDB_DEMO_PLAYING`.
7. **Not a replacement for `play_record.sh`.** The demo system captures only inputs and a single state — no screenshots, no trace, no two-state anchor+probe verification. See plan.md item 26.

## Verifying the translation (research §42, §42.2, §42.3)

The translation rewrites the picture, so "it looks right" is not a gate. What can be
checked is the exact claim the unit makes, frame by frame, against the same input
vector run in Japanese:

```bash
./build-jp/nes_game ROM --frames 33500 --input VECTOR --ram-init zeros \
  [--cheat …] --frame-log /tmp/ja.bin --frame-log-frames 0:33499
./build-jp/nes_game ROM --frames 33500 --input VECTOR --ram-init zeros \
  [--cheat …] --language english --frame-log /tmp/en.bin --frame-log-frames 0:33499
python3 tools/text/check_translation.py /tmp/ja.bin /tmp/en.bin
```

**Pass the same `--cheat` flags to both runs.** A baseline that skipped them is a
different machine from frame 858 on, and the tool then reports tens of millions of
"failures" that are entirely the two runs being different games.

1. **The English picture is the Japanese picture with the sidecar applied, byte for
   byte.** The tool simulates `sdb_text_frame_end()` over the JA log (each entry in
   file order, gated on `len:crc32`, English written over `max(run, english)` cells)
   and requires the EN CIRAM to equal it exactly. Measured over the full 33,500-frame
   played vector: **0 cells off**, 991,441 written (29.6 a frame).
2. **CPU RAM differs only inside a declared `@<ram>` buffer** — 881,010 bytes, all
   declared, **0 deferred**. Cycles, palette and OAM must be identical, and are.
3. **No Japanese survives.** A cell that holds kana in *both* logs is a run the unit
   never touched. Rows 2-9 (the game's text zone) have **none** over 33,500 frames;
   the only survivors anywhere are the boot screen's power-on CIRAM pattern (frames
   0-2) and the title screen's logo (frames 80-81), both graphics. This is the check
   the sidecar's own entries cannot make — it is coverage, not correctness.
4. **Japanese mode is untouched**: a run without `--language` emits no `text:` line
   and is byte-identical to the build before this work.
5. **Look at the screens.** The roster (rows 14-19) and the match HUD (rows 2-4) are
   two different populations and only a played capture shows them: every team's roster
   reads English, and every HUD name is the **roster's name or a prefix of it** — the
   roster's `MICHAEL` against the HUD's `MIKE` is the bug that rule exists to prevent,
   and `KOUSHI` is `KOSHI` on both screens for the same reason. The VS team-select
   screen shows the chosen team's name on row 9 and its roster at column 2 in **both**
   columns (the players may pick the same team), so check the left side too: the left
   HUD is the same test at column 3.
6. **Coverage is a separate instrument.** `tools/text/find_untranslated.py JA.bin`
   runs the same gate over a Japanese `--frame-log` and prints every uncovered group
   of cells still holding a kana-range tile, with the frame it was seen on. Story-mode
   rows 2-9 report none; the survivors anywhere else are graphics (boot CIRAM, title
   logo). The Bean Ball menus, the 2-player menus and the stage-card difficulty line
   are covered by the five recorded vectors that reach them
   (`tas/vectors/sdb_jp*.input`, plan.md item 27): all five report **0 uncovered
   runs**. Run it before adding entries, not after: an untranslated run does not look
   Japanese on screen, it looks like garbled Latin, so it is invisible to the eye and
   to every other gate.

## Verifying the camera anchor (`camera = locked`, research §28)

`--camera locked`, the launcher's `camera` option, or `SDB_CAMERA=locked`. Follow is
stock and the default, so **every baseline above is a follow baseline** — re-run any of
them and nothing should move.

One command, and it needs three runs (the gate is a comparison, not a single file):

```bash
python3 tools/widescreen/anchor_gate.py --frames tmp/anchor/locked \
  --trace tmp/anchor/locked/trace.log --follow tmp/anchor/follow \
  --follow-trace tmp/anchor/follow/trace.log --stock tmp/anchor/stock \
  --frame-from 421 --expect locked --reveal
```

`--reveal` / `--no-reveal` must match the run: the reveal is on by default now,
so the CLI runs above reveal the 8 clipped columns and `--reveal` is correct. A
`SDB_OVERSCAN=0` run needs `--no-reveal`.

Gates, all measured on the sweep vector (`--present-every 1`, `SDB_TRACE_JSON` on — the
anchor records are JSON lines, and without them the tool exits 2 rather than passing):

1. **One anchor value on every frame the anchor engaged on.** `32` at 16:9, `-20` at
   21:9, `-167` at 32:9. **It is a function of the width alone and never of the
   camera** — that is the whole contract, and it was violated for a long time:
   `if (s > s_ws_court) s = s_ws_court;` made the anchor inherit every camera step
   while the left clamp was engaged, which pinned `x0` to 0 and made the world
   slide under a fixed block. Measured on a played court-cam session: **4 distinct
   anchor values over 681 frames** and four jerks, the visible one 93 columns.
   Fixed; the anchor is now derived from the width and the *measured* camera range
   and clamped once. Research §28, "The anchor itself moved".
   **Baseline after the fix: 1 value and 0 mid-match changes on all four vectors at
   all three aspects** (sweep/pan/idle/throw × 16:9/21:9/32:9). The menu→court
   transition legitimately changes it once, so the gate's check is on frames where
   `here` was true on both sides — a run that counts the transition as a move will
   report 1 and pass nothing. `x0` legitimately runs past the canvas room at 16:9
   (measured 8..192 against a room of 170) and the three consumers clip; that is not
   a failure, and a gate that asserts `x0 <= cw-256` is asserting the bug.
   **Frames the anchor declined must have `x0 == xh`** — that is the menu fix as a check,
   and it is what catches a title screen rendering left of centre. The gate reports both
   counts; a run that examines menus and sees several anchor values is not movement.
   **The court-frame test must tolerate the camera going left of `CAM_MIN`.** The
   game's clamp at `$A6AF` is on the *target* `$61` and is one-sided (`BCC` skips the
   store when `$61` is already below 40), so `$C3` receives a lower value verbatim;
   measured `$C3` spans **[32, 216]**, not the nominal [40, 224]. A throw holds 32
   for 32 frames, and a test with no slack stands the anchor down there, which
   re-centres the picture — a 93-column jump. `SDB_WS_CAM_SLACK` (8) covers it.
2. **The court is on its own picture, every frame.** 0 failures. It goes wrong silently
   if a clamp is dropped. **And the block is allowed to hang off a canvas edge** — at
   16:9 it must, because the court is 440 wide, the canvas holds 170 and the camera
   spans 184. The seam check, the stamp `memcpy` and the owner map all clip. An
   unclipped `memcpy` writes past the end of the buffer on the last row, and an
   unclipped seam check reads the next row and pillarboxes 33 frames of 670
   (measured 1192 px).
3. **The anchor is not only the compositor's business.** `sdb_present` — the flicker
   mod's own presentation path, which runs earlier in the file — must use the same per-row
   offsets, and it originally did not: it stamped all 240 rows at one x0, so rows 0-47
   (the skyline, the names and the health bars) slid with the camera while the court sat
   still. **Every scripted gate in this project runs with the flicker mod off**, and with
   it off the wide path copies the compositor's canvas straight through, so no
   single-mod gate can see this class at all. Verified fixed: at sweep frame 649, where
   the two bands are 48 columns apart, the flicker-on run's rows 0-48 now align with the
   flicker-off run's at **shift 0, 0 bytes differ**; they were shifted exactly +48.
   **Any new work on the compositor has to be gated with the flicker mod ON as well.**
4. **The machine's own 256 columns are unchanged**, compared per run against the *same*
   stock frame using each run's own recorded anchor. Baseline **339/339** at 32:9 and
   21:9. This is the strictest thing to check and the only one that would catch a
   placement error.
5. **Follow mode is unchanged by the camera work** — 701 of 701 presented frames
   byte-identical to the build before it, and every counter. Not a fresh baseline: if it
   moves, the *option* changed stock. (Follow mode did change with the reveal fix, below,
   and that is deliberate.)
6. **`drawn` and `off-edge` do NOT move with the camera.** Locked and following read
   **12507** and **1795** to the byte at both aspects, with `peak 59, backstop 0`, because
   both count sprites outside the *machine's* run and the anchor moves that run without
   resizing it. Every prediction that the anchor re-baselines these was wrong. They DO
   move with the reveal (9372 / 1458 with `SDB_OVERSCAN=0`).

Two ways this instrument lies, both of which report a failure that is not there:

- **The anchor record with `f = N` belongs to presented file `N-1`.** Pair it with file
  `N` and the gate reports 26 failures, every one a camera-stepping frame, each looking
  exactly like a 7-pixel placement bug. It only shows when the scroll *changes*, because
  otherwise a one-frame offset compares two identical pictures. Never fix an index
  ambiguity with a probe window.
- **Never compare one run's pixels to another's.** "Locked canvas == follow canvas
  translated" is true — 0 of 76,970 pixels at the predicted shift, ~40% at every other —
  but as a gate it needs both runs' presented indices to agree, and they do not reliably.

And **run it against the follow capture as well: it must FAIL**, listing many anchor
values. A gate that only ever passes is not a gate.

## Verifying the margin sprites (part of `widescreen`, not a separate feature)

It reads the game's own placement, so its gate is **not** "does it look right" — it is
"does the guest notice". Everything else follows from that being true.

**First check, and it is the one that was failed: does it turn on at all?** This was a
separate `margin-sprites` feature, defaulted off, and the window ran it off — so the
player saw the background-only picture and the feature looked nonexistent, while every
other gate was green because the gates measured the flag rather than the output. It is
now part of `widescreen` and cannot be missed. Verify by running the way the window
runs (`--mods-root`, no CLI flags, a `state.toml` with only `widescreen` ticked) and
checking that `margin sprites:` appears in the trace. **A run with no `margin sprites:`
line means the capture is off, not that there is nothing to capture.**


1. **Guest untouched** — the strictest gate in the project. Two `--frame-log`
   runs, margin sprites off and on, same schedule, `cmp` them: **byte-identical**.
   That covers CPU RAM, CIRAM, palette, OAM and the whole 256×240 picture. The cycle
   count must also match (`mode=native ... cycles=` identical). Both callbacks return
   0, the site's own instruction and the game's own cull still run, and `$0617` is
   untouched because the culled path branches past the cursor bump at `$84B6`. Run
   it on all four vectors and **with and without the reveal** (`SDB_OVERSCAN=0`).
2. **Machine columns untouched — and this is also the no-doubling proof.** Compare
   a `--present-out` run with margin sprites on against the same run with
   `--margin-sprites 0`. **Do not use "0 pixels in the 256 columns" as the
   criterion: it has never been true** and a gate that cannot pass cannot have
   been run. On the committed build, 400 frames of `sdb_sweep` at 16:9 with the
   reveal on, the difference breaks down as band 0-14 **13229 px**, right seam
   248-255 **3338 px**, and **136 px inside the machine's own run (15-247) on six
   frames**. The first two are the feature working — the revealed band exists to
   be drawn, and the right seam exists because the machine clips at 255. **The
   figure to carry across builds is the third one: 136, and it is 136 on both
   sides of the Bean Ball fix.** Use `tools/widescreen/native_cols.py`, which
   reports the three regions separately and fails only on the third. At every
   aspect and both reveal states. It holds by construction (the blit is clipped to
   the columns the machine does not own), but measure it, do not reason about it.
   **Note the tool's exit 2** — it means it compared nothing, and a clean-looking
   pass over zero frames is the failure mode this project keeps hitting.
3. **Per-sprite audit** — `tools/widescreen/margin_track.py`. This is the gate that
   catches the artifacts the others cannot see, and it is the one to reach for when
   something looks wrong near an edge:

   **It has a known blind spot, and it is the shape of research §26's seventh
   bug.** `part` only fires for objects *wholly* outside the viewport. An object
   **straddling** the band — screen column 5, 2 parts instead of 8 — passes with
   `no anomalies`. So a clean audit is necessary, not sufficient: if something is
   visibly wrong *at* the band edge rather than out in the margin, go to the
   `sdbw` trace and the `oam-band:` line, which will say whether the game put a
   sprite in OAM at that column at all. A part with no OAM entry is a ghost —
   the game never emitted it and the margin is drawing something that does not
   exist.

   ```bash
   SDB_TRACE_CAPTURES=500-1200 ./build-cycle/nes_game ROM --frames 1200 \
     --input tas/vectors/sdb_sweep.input --ram-init zeros --widescreen 16:9 \
     --present-out tmp/mt/w_ --present-every 1 >/dev/null 2>tmp/mt/trace.log
   ./build-cycle/nes_game ROM --frames 1200 --input tas/vectors/sdb_sweep.input \
     --ram-init zeros --frame-log tmp/mt/sweep.bin --frame-log-frames 0:1199
   python3 tools/widescreen/margin_track.py tmp/mt/trace.log --records tmp/mt/sweep.bin
   ```

   It reports per object, per frame: `gone` (live record, off-screen, nothing
   drawn), `ghost` (two parts of one object within a pixel of each other on a row),
   `shift` (the object moved further than its record and the camera did), `part`
   (a wholly off-screen object holding fewer parts than it did). Current baseline:
   **701 sweep frames, eleven objects, one `cshift` and nothing else**, at 16:9 and
   32:9, with and without the reveal, and with the character-flicker feature on —
   **and no anomalies on `sdb_pan`**, which is the vector to add whenever this gate
   is re-run. A `cshift` is a shift the compositor's own printed correction
   explains (`[corr+N]`/`[corry+N]` on the `sdbw` line); it exits 0, but each one
   wants eyes once, because a wrong correction lands there too. Objects 2
   and 8 — the two the game's display list almost never contains — must read
   **701/701**. **A `ghost` is the one to take seriously**: a character is sixteen
   columns of two eight-wide sprites, so two halves placed on different bases come
   out one pixel apart and the player is drawn at a sixteenth of his width.

   **What this audit cannot see, and it is not small.** It checks the margin against
   *itself*: are an object's parts evenly spaced and consistently placed? A margin
   that is perfectly self-consistent and a whole camera step from the **machine** is
   reported clean, and that was exactly the seam doubling — it survived this gate on
   701 sweep frames *and* on the pan vector, while the picture showed a duplicated
   character at frames 624-625. Only a margin-vs-machine comparison finds it, and the
   one that works is a whole-object one (two parts must agree on one distance, or a
   coincidental match with a neighbouring player passes for one). See research §26.
   Treat "no anomalies" from this tool as "the margin is not self-inconsistent", not
   as "the margin is correct".
4. **Declaring the sites is free** — with margin sprites off, the run must equal the
   committed baseline exactly (cycles *and* native cycles, 0 callbacks). Extra
   `[[mod_function_hook]]` sites must cost nothing when disabled.
5. **They actually fire** — `off-edge` must be non-zero (3951 over 1200 sweep frames
   with the flicker mod on) and `drawn` must follow it (**33885**; **104769** over 3000
   `sdb_throw` frames). **All four figures are `--present-every 1` figures** — see
   the stride warning above; at any other stride they read far lower and mean
   nothing. A callback count of 4150 with `off-edge` at 0 means the CRC
   key is wrong. **33885** and **104769** (re-baselined 2026-10-14).
   History, because the numbers moved four times and two of the moves were
   mistakes: the sweep figure was **33855 before research §26's `sdb_oam_has()`
   ghost filter and 33726 after it**, a difference of exactly **129** parts — and
   that ordering was the wrong way round. The filter was the bug, so 33855 was
   restored when it was removed. A band anchor then moved it to **33816** and was
   itself removed (tile matching is ambiguous); the basis correction moved it to
   **33874**, then the cull-bit mask plus the row/reach corrections to **33885**.
   The later moves go the *other* way because they put parts back in the
   machine's hands (correct skipping, not loss) or restore culled objects' parts.
   Research §26 keeps the full chain. The
   previous throw figure of 104240 is **not** explained: it is 279 *below* what
   this binary produces while that vector's ghost count is only 93, and no
   configuration reproduces it (aspect, reveal, flicker mod and vector length
   all ruled out — `off-edge` pins throw to flicker-on + reveal at 3237).
   Treat 104240 as stale and do not expect it back.
6. **`peak` and `backstop`** — peak around 64 and backstop **0**. `SDB_MARGIN_PARTS`
   is 24, not 8: objects 9 and 11 legitimately emit more than a character's eight, and
   at 8 they lost sprites on 15 frames per 3000. Any non-zero backstop count means
   the per-object slots are not being reset when `$0617` restarts a list.
7. **The revealed columns carry sprites** — with the reveal on, the 8 columns the
   PPU hides must differ from a `--margin-sprites 0` run on some frames (344 of
   1200, mean 74 px, max 627). Zero means the band is showing the reconstructed
   background only, i.e. the capture's PPUMASK branch is inverted again. The
   `withheld (page cleared)` field on the `margin sprites:` line must be **0** on a
   match: the page-clear gate stands the margin down only when the machine is
   painting nothing, and a non-zero count mid-match means a sprite the machine owns
   was dropped.
8. **Mod off = stock** — the catalog present with every feature disabled must be
   byte-identical to no `--mods-root` at all. The launcher's real `state.toml` is
   the reference; a hand-written one silently drops `[feature.values]` if it is not
   attached to the feature it belongs to. **And `[feature.values]` are applied
   whether or not the feature is `enabled`** — an all-off catalog carrying
   `aspect = "fit"` / `camera = "locked"` still runs a locked-camera,
   widescreen-configured game (`s_ws_lock=1`, `s_ws_aspect=4`, every feature
   `false`). **An all-off catalog needs `aspect = "stock"` and `camera = "follow"`
   to be stock at all**, or the comparison is between two equally non-stock runs
   and passes vacuously. Gate 8 is the gate most easily satisfied by measuring
   nothing (research §29).
9. **Cadence and continuity — the two checks that actually catch things.** This
   game emits its sprite list over two frames and then leaves OAM alone for three
   to six more, so anything assuming a per-frame rebuild is wrong.
   - *Cadence*: compare frame-to-frame churn of the margins against the native
     centre over a match window. The margin must read zero on **exactly** the
     frames the native centre reads zero. If the margins change on a frame the
     centre does not, something is rebuilding per frame. This caught the blink:
     `drawn` went 1300 → 21068 once the list stopped being cleared per frame.
   - *Continuity*: `SDB_TRACE_CAPTURES=<from>-<to>` dumps the list the compositor
     drew, one line per frame. A character's column must march in even steps
     across builds (−6, −18, −30, −41 …). A sprite appearing where the previous
     build did not have it is what the user sees as "appears in a random
     location".
   Both bugs that produced this were boundary/hold errors, not placement errors:
   presenting the *published* list on a quiet frame (it is one build behind by
   construction — on a quiet frame the build in progress IS the complete one),
   and firing the boundary on `cur == SDB_FIRST_SLOT` once per sprite in a run
   of culled ones, since `$0617` only advances for sprites the game actually
   draws. See research.md §26.
10. **Content mismatches are expected and benign here** — these sites report ~386
   mismatches where the flicker sites report 0. `cyc_hooks_due()` tests the address bit
   alone, so a site at `$8483` is entered whenever the PC is `$8483` in **any** MMC1
   bank; `holds()` then rejects on the bytes in the *mapped* bank. Do not "fix" this by
   changing the CRC — a mismatched site is the content key doing its job. It is proven
   benign by gate 1. The flicker sites report 0 only because their addresses happen not
   to be reached with a foreign bank mapped.
11. **Play it** — off-screen players are most of the pitch, so this is visible on every
   match frame; but the *interesting* states are the culls at the very edge of the
   512-pixel world, where a sprite legitimately lands over backdrop.
12. **A re-identified slot drops the previous occupant's parts** — see the Known
   Issue below. Gate: 3000 frames each of `sdb_sweep`/`sdb_throw`/`sdb_pan` with the
   fix off against on. **498 / 391 / 382 frames differ and every one is a removal**
   (a pale mis-palette'd copy of a player, 117-136 px). `captured` and `off-edge`
   must be **identical to the digit** or the guest moved, and `drawn` must not
   *rise*. `sdbR` traces each re-identification; expect 9-10 in the first 1200
   frames and none after. **Print the compared file count beside any "0 frames
   differ"** — the first version of this gate reported a clean zero over an empty
   set.

## Reproducing a mod toggle mid-game (the in-game menu over TCP)

**Every toggle runs a full activation pass, so toggling ANY feature re-runs EVERY feature's callbacks.** `mod_set` → `provider_commit` → `s_host.mods_changed` → `cyc_session_mods_reapply` → `nes_mod_runtime_activate_plugins` runs all reset callbacks and then all committed plugins (`mod_runtime.cpp:2773`). A toggle of the upscaler therefore re-runs `sdb_ws_disable`/`sdb_ws_enable`, and anything a reset callback destroys is destroyed by a feature nobody touched. Measured: the margin's captured parts went **71 over 11 objects → 0 for four frames → 28 → 59** with no guest frame between (the menu pauses the game). The flicker mod's published list is untouched by the same toggle (`sdbq n=` holds at 61), so the blank is the margin store alone — `sdb_ws_disable`'s `memset(s_margin_obj, …)`.

**Only a windowed run can reproduce it.** The menu exists only in the windowed host, a headless run has no menu and no re-apply, and the only door into the menu from a script is the host's TCP `menu` command. Two runs, two terminals:

```bash
# 1. the run (writes its own catalog; never share build-cycle/mods between runs)
SDB_VECTOR=tas/vectors/sdb_sweep.input SDB_FRAMES=900 SDB_ANCHOR=0 \
  SDB_TCP=9097 SDB_CAPTURES=400-900 tools/play_record.sh repro 900

# 2. the toggle, at a game frame (sections: Display, Graphics, Audio, System,
#    Controls, Cheats, Mods = 6 DOWNs; the Mods page's rows in order are
#    Remove character flicker, CRT/Composite, Diorama, Camera pitch, PPU
#    overclocking, Extra scanlines, Upscaler = 6 DOWNs, Algorithm, ...)
python3 tools/widescreen/menu_toggle.py --port 9097 --at 700 \
  --section-downs 6 --row-downs 6 --toggle --shot tmp/repro/menu.png \
  --shot-after tmp/repro/menu-after.png

# 3. read the effect per frame, which is the instrument for this class
python3 tools/widescreen/margin_parts.py tmp/repro/trace.log --from 690 --to 760
python3 tools/widescreen/margin_parts.py tmp/repro/trace.log --zeros   # exit 1 on a reset
```

Verified A/B on the sweep vector, same vector and catalog, `--section-downs 6 --row-downs 6 --toggle` at the same point (32 margin parts over 4 objects either side):

| build | f=549 | f=550 | f=551 | f=552 | exit counters |
|---|---|---|---|---|---|
| pre-fix | 32 | **0** | 16 | 32 | 23019 drawn |
| fixed | 32 | 32 | 32 | 32 | 23099 drawn |

Every other counter is identical to the digit (`captured` 900, `off-edge` 2179, `peak` 48, `backstop` 0, `withheld` 208, `stood down` 1309); `drawn` moves by exactly **+80**, which is the parts the wipe had thrown away and the capture had to rebuild. The pre-fix behaviour is reproduced by making `sdb_ws_disable` call `sdb_margin_forget()` — one line — so the A/B is one variable.

Traps, each of which cost a run here:

- **THE MENU DOES NOT SCROLL, so only the rows in view at 1100×700 can be selected at all** — the ImGui child never scrolls to the selection (`runtime_ui_imgui.cpp`, no `SetScrollHereY`), and the Mods page shows 8 rows while it has more below the fold. Arrow keys stop at the last visible one; there is no page key and no wrap. The Upscaler row (6) is in view and prints `disp … scaler=` when it turns on, which makes it the row to use; **the Widescreen row is below the fold and cannot be toggled in-game or scripted at all** — an upstream recomp-ui gap, not ours.
- **The menu PAUSES the game** (`cyc_sdl.c`: a frame runs only while the menu is closed), so a toggle takes effect on the first frame after you close it — `tools/cheats/ui_shot.py`'s docstring says the opposite and is wrong. It also means a toggle has no guest frame between the reset and the re-apply, which is why the store *can* legitimately be kept.
- **Resize the window before a `layer=ui` screenshot.** At the capture's pinned `WindowScale = 1` (426×240) the right pane is clipped and the shot shows "Display" and nothing else. `menu_toggle.py` sends `window_size 1100 700` first; it changes no guest state.
- **Pace the navigation (~0.12 s per key).** The menu reads input on its own frame and drops batched keys — five DOWNs in one burst moved three rows.
- **The exit summary cannot see this.** The run still ends at `23158 drawn, peak 60` because the store refills within a second of play. Per-frame part counts or nothing.
- **One `nes_game` per mods dir**, and `play_record.sh` rewrites `build-cycle/mods/state.toml` — back it up somewhere you keep if the window's own settings matter (the pristine all-off state is simply a build with no `state.toml` at all).

## Five traps in the margin placement, each producing a *different* artefact

All five are the same mistake wearing different clothes, and all five were made
here before they were measured. Read this before touching the draw site.

0. **The margin's part and the machine's copy of the same sprite must be on the
   same clock, and the clock is the EMISSION, not the record.** The game writes
   an OAM entry and the PPU draws it at that column until the game rewrites it;
   the game rewrites an object's sprites every four frames and its display
   record every frame. Placing a part from the **live** record therefore runs it
   ahead of the machine's copy the moment the object moves, and a character
   straddling the machine's 256-column edge comes apart down the middle. Take
   the anchor from the capture (`SdbMargin.rec_x`), not from the record at draw
   time. Measured on a played 16:9 session: a four-column gap through a player
   for two frames, and a different collapse on the frame after — research §35.
   The **camera's** movement since the emission is the other half of the same
   disagreement and is **not** fixed by this; see research §35 and the open item
   in `docs/plan.md`.

0b. **The ownership map must answer the question the picture asks.** The map
   (`sdb_ws_build_owner`) is built from the machine's **fresh** frame, but with
   the flicker mod on the presented sprite layer inside the native 256 is the
   mod's **published list, one build old**. "The machine painted here" (fresh)
   and "the picture shows something here" (one build old) are different
   questions, and the margin's blit clips against the first while painting
   into the second — so a part can be skipped for a column that shows nothing,
   and the sprite vanishes. Measured: a player's head missing, 247 px at the
   right seam and 44 px at the left band (research §35). It is **not** the
   flicker mod alone — a control with the flicker feature off shows the same
   head missing — so the flicker mod is a party to the mismatch, not the cause.
   **Any change to the margin's placement has to be gated with the flicker mod
   ON as well**, and the symptom to look for is a sprite *vanishing*, not one in
   the wrong place.

1. **`cyc_render_line_scroll_x` is the basis — but not the only one, and
   "only that" cost a bug.** `$C3/$C4` is what the game subtracted to make OAM X,
   it looks authoritative, and at composite time it already holds the camera for
   the frame *after* the one being presented — one 6-7 px step away on the frames
   where the camera is stepping. Placing wholesale with it is measurably **worse**,
   not a wash: over 1581 whole-object comparisons on the pan vector the scroll gets
   ~75% of the camera-stepping frames right and `$C3/$C4` ~33%. The authority for
   that default is the game's own behaviour — the machine glues its sprites to its
   background (world-aligned frames match to a mean absolute difference of 0.00).
   **But on roughly a quarter of the stepping frames a whole object sits exactly
   one camera step from the machine's copy of it**, and that is the seam doubling:
   a duplicated sprite at the band that flickered with the pan. `sdb_object_delta`
   moves such an object onto the machine's columns, and the reach check is what
   makes it safe — every part must sit where the machine cannot paint (outside
   [8,251]) *before* the move. An earlier gate required the disagreement to be
   exactly the camera step; that admitted a crowd mismatch (sweep 618, head jogged
   against body) and refused the real d=0 case, so it was replaced. Never relax
   the reach check: live OAM is unreliable in exactly the way this
   mod exists to fix, and acting on it unconditionally cuts characters in half.
2. **Never split parts across the two bases.** It reads like a refinement — "use the
   machine's basis for the part it holds, the scroll's for the part it does not" —
   and it collapses a character from sixteen columns to one, because its two
   eight-wide halves stop being eight apart. Measured at sweep frame 1060: object
   10's rows 184, 168 and 176 one pixel apart instead of eight, correct again at 1063
   when the bases happened to agree. The intermittency is the tell. **Any correction
   is per OBJECT, never per part** — doing it per part measured 22 `ghost`s on the
   sweep, which is this same collapse.
3. **`$04/$05` is the accumulator, not a column.** `$84A1: SEC / SBC #$04` makes OAM X
   from it, so the screen column is that minus 4. Leaving the 4 in moves every part
   across the boundary test below, which both *drops* parts the margin owns (a stripe
   missing through a sprite) and *draws* parts the machine owns (a doubled player).
4. **Rows leapfrog the same way columns do.** The margin's row comes from the
   capture, the machine's from the latest emission, and the two sample different
   frames — so they sit 1-2 px apart while the columns agree exactly, and the
   sprite reads as split anyway. Same modal vote as the columns (two parts must
   agree, window ±2 so a different animation cel is never touched), painted as
   `corry`. The flicker-side matcher needed the same widening for the same reason:
   exact-row matching left 771 moved-and-re-emitted entries unmatched.

One more, about the data rather than the arithmetic: **do not try to prove
"no doubling" by matching sprites against OAM.** Every player shares the same tiles,
so tile-and-row matching reports thousands of false hits, and matching the OAM slot
cannot work at all because `$0617` only advances for sprites the game draws, so a
run of culled sprites shares one cursor value. Gate 2 proves it structurally instead
— the blit is clipped to the columns the machine does not own, so the machine's
columns differ by 0 px.

## A re-identified slot resurrects the previous occupant's sprites — RESOLVED

**The identity gate at the three draw sites was the only thing keeping a
recycled slot's old parts hidden, and stamping the new identity is what made them
visible.** `sdb_margin_capture` writes `o->id0/id1` on every capture; the draw
sites skip an object whose live record disagrees with it. So the parts the
*previous* occupant left in `o->parts` were suppressed by exactly the mechanism
whose job is to suppress them — until the game emitted the new occupant, the
capture refreshed the identity, the gate started agreeing, and the old parts came
back wearing the new one's name.

From a played stage-2 session (captured with `tools/play_record.sh`), object slot 0
in three lines:

```
f=96     n=8   identity 00/48    the menu's object
f=1081   n=19  identity 00/48    eleven more parts arrive, same identity
f=1676   n=19  identity 02/31    stage 2's object takes the slot
```

Nothing in 2100 frames ever emits object 0 at rows 152/160. The eleven parts were
captured at 1081 for the menu's object and were undrawable until 1676, then
appeared as a 48×16 strip at columns 72..112 that **slides out of the left edge,
grows until 1693, and stays** — parts do not move unless re-emitted, so the strip
holds its captured columns while the camera carries it, and it appears exactly as
it crosses out of the machine's 256.

**The fix: clear `o->n` when the captured identity changes**, before appending.
Byte 0 is compared with **`$70` masked out** or the game's own culling-bit flips
read as a re-identification and drop a character mid-match — the same trap as the
`$E35F-$E36C` rule below. Byte 1 whole, as the draw sites compare it. `sdbR`
traces each one.

Gate: 3000 frames each of `sdb_sweep`/`sdb_throw`/`sdb_pan`, fix off vs on —
**498 / 391 / 382 frames differ, every one a removal** (a pale mis-palette'd copy
of a player, 117-136 px), `captured` and `off-edge` identical to the digit,
`drawn` down 124719→124506 / 146443→145606 / 126573→126249. Not one frame got
worse. Full write-up and the re-identification frame list in research.md §26b.

**Not verified on the recording itself** — a headless replay of `mysession3` is
~600 frames behind by that point, so a re-record is the only way to see it there.

**The first attempt at that gate said "0 of 900 frames differ" and it was
vacuous**: the comparison looked for the wrong filenames and matched nothing, so
`len(diffs)` was 0 out of an empty set. Print the file count beside any "0 differ".

**The compositor only runs when something presents the picture** — `--present-out` or the
window. A headless run with neither prints no `widescreen:` line and no `margin sprites:`
line, which looks like the feature did nothing and is not. Always pass `--present-out` when
testing this. Note this bit twice: it is the same class of mistake as the off-by-default
feature — a green run that was measuring nothing. **Passing `--present-out` is not on its
own sufficient:** `--present-every N` with `N > 1` also skips the compositor, silently and
with no warning. Use `--present-every 1` (see the stride warning under Known Issues).

Reproduce the off-screen population: `python3 tools/widescreen/objects.py LOG --cull`.

## Engine-change procedure (submodule bumps)

Game checks can't isolate engine regressions, so engine changes get both gates:

1. **Game gate**: TAS 400 + diff MATCH per above (must stay green).
2. **Engine gate**: `python3 tools/blargg/run_blargg.py --tier cpu` — 25/25 (20 PASS + 5 screen-confirmed) required; any flip blocks. See `tools/blargg/README.md`.

**Never run blargg without being asked.** It takes many minutes and it is *upstream's* gate, not this project's: blargg tests nesrecomp's CPU/PPU model against blargg's test ROMs and says nothing about Super Dodge Ball. Running it "to be safe", or as an automatic step of a submodule bump, is wasted time here — the owner runs it when they want to know the new engine still passes. Same for TAS: see the advisory note above. Ask before running either.

## Round-trip decompilation (ROM → Assembly → ROM)

The current `run_roundtrip.py` uses `nesasm` to convert ROM bytes to `.db` directives and reassemble. This is a trivial byte-preservation check — it proves the assembler works, NOT that the recompilation is correct. See `docs/research.md` section 12 for proper verification approaches.

## Verification approach:

The project uses **co-simulation** against MesenCE as the primary verification method:
- Compare cycle state snapshots (`--frame-log`: RAM, CIRAM, palette indices, OAM) byte-exact against MesenCE bins per video-frame (`diff_tas.py`; mirrors masked)
- Compare screenshots tolerance-based (`tools/compare_frames.py`): exact RGB differs by palette emulation, structural diff is the metric, state bytes decide
- Disassemble with `tools/dis65.py` (venv pip is broken — no capstone/py65)

**C→x86→ROM comparison is unsound** — the recompiled C compiles to x86-64, making assembly-level comparison to original 6502 code meaningless. No recompilation project uses this approach.

## 6502 disassembly (for analysis, not verification):

```bash
python3 tools/dis65.py "roms/Super Dodge Ball (USA).nes" 831C 4 $((16 + 0*16384 + 0x831C - 0x8000))
# args: ROM file, hex CPU addr, instruction count, file offset of addr
```

Official opcodes only, linear sweep (no resync after data). System `python3` (venv lacks PIL needed for frame work).

## Build & run verification:

```bash
# Rebuild cycle backend
cmake --build build-cycle -j$(nproc)

# Headless scripted run with screenshots + memory snapshot
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" --frames 100 \
  --shot-every 1 --screenshot cyc_shots/shot.png --mem-frame 99 --mem-out mem.txt
```

## Frame comparison pipeline:

```bash
# Generate reference frames with MesenCE
./tools/frame_gen/run_frames.sh "roms/Super Dodge Ball (USA).nes" 100 nes_reference

# Generate cycle-backend frames (shot_00000.png scheme; rename to frame_XXXX.png first)
./build_and_run.sh --frames 100 --shot-every 1 --screenshot cyc_shots/shot.png

# Compare
python3 tools/compare_frames.py --ref nes_reference --recomp cyc_shots --frames 100
```

**Critical: Frame 11 is the title screen.** Frame 0 is blank. Pixels never match exactly across renderers (palette emulation differs) — compare structure tolerance-based, and let state bytes (`diff_tas.py`: RAM/OAM/palette/CIRAM byte-exact) decide. Do NOT cite frame 0 as success.

Current: cycle state matches Mesen byte-exact from boot through team-select (400 TAS frames); title pixels are structurally the same screen in both renderers.

## MesenCE testrunner (Lua API — MesenCE 2.2.1):

The MesenCE 2.2.1 Lua API is completely different from older versions. **Never use `emu.frame()`, `video.exportFrame()`, or `input.set()`** — these do not exist. (`os.getenv` works and is used for script parametrization.)

Correct API:
- `emu.addEventCallback(func, emu.eventType.endFrame)` — register callback
- `emu.getScreenBuffer()` — returns table of RGB integers
- `emu.getScreenSize()` — returns `{width, height}`
- `emu.setInput(subport, port, table)` — set controller input
- `emu.stop()` — stops emulation
- **`emu.resume()` and `emu.reset()` crash with exit code 255** in --testrunner mode

When launched with `--testRunner rom.lua`, MesenCE runs frames automatically. The Lua script only registers callbacks — do NOT call `emu.resume()` or `emu.step()`.

Required `settings.json` for headless operation:
- `EnableTestMode: true`
- `Debug.ScriptWindow.AllowIoOsAccess: true`
- `Debug.ScriptWindow.ScriptTimeout: 60`
- `Debugger.BreakOnCpuCrash: false`
- **Remove `mesen.lock`** from `external/mesence/` before running

**MesenCE reads `settings.json` from the directory its binary sits in — NOT from `$HOME`.**
Overriding `HOME` does nothing; the real user config is silently used instead. The sandbox must
own the *executable*: copy `Mesen` + `MesenCore.so` + `lib*.so` + `settings.json` into a temp dir
and run that copy. Verified by control: `Nes.Region=Pal` only moved cycles/frame 29781 → 33248
once `settings.json` sat beside a copied binary. `tools/frame_gen/run_frames.sh` does this.

Two more traps in the same script, both of which look like "Mesen produced nothing":
- **`xvfb-run` word-splits the program path.** It execs via `sh -c`, so a path containing spaces
  (this repo's own path has one) breaks *even when quoted*. `cd` into the sandbox and run `./Mesen`.
- **After `cd`, relative ROM paths stop resolving.** Pass an absolute ROM path.

Also: `PpuExtraScanlinesBeforeNmi` exists under **both** `Nes` and `Snes` in the shipped settings.
A naive `grep` matches whichever comes first in the file and reports the wrong console's value —
read it back with a JSON parser scoped to the section. See `docs/research.md` §23.

## MesenCE as Oracle

Frame reference generation uses the **prebuilt MesenCE binary** (`external/mesence/Mesen`) with `--testRunner` mode and a Lua script (`tools/frame_gen/export_frames.lua`). Deeper oracle work (PPU dumps, per-NMI flag logs) uses `tools/frame_gen/oracle_dump.lua` — see `docs/research.md` §16. Headless runs need `xvfb-run` plus a sandbox that owns the Mesen *binary* and its `settings.json` (see the config-location note above; isolating `HOME` alone does not work).

## Known limitations:
- The NESRecomp toolchain is one-way (ROM → C). No built-in way to compile C back to ROM.
- `nesasm` works via Python API only; CLI `nesasm asm` has a `.db` directive bug
- MesenCE testrunner exits with code 255 when `emu.resume()` or `emu.reset()` is called

