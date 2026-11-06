# patches/

Active patches (`*.patch`) are applied to the NESRecomp submodule by
`setup.sh`, in filename order, after every submodule checkout, so the
submodule tree can stay pinned to pristine `origin/master` while a change that
still needs upstreaming is usable here.

Dormant ones live in `archived/` and are deliberately **not** applied — they
target the retired legacy runner. See `archived/archived-patches.md`.

Rules:

- **Active patches must be strictly additive.** They may enable something that
  was refused; they must not change behaviour for a game that did not ask. They
  are headed for upstream PRs, so a reviewer has to be able to read the diff and
  see that no existing title moves.
- Each one documents what, why, blast radius, evidence, and what happens if
  upstream takes it.
- The submodule tree itself stays pinned and clean between setup runs; a patch
  never gets committed inside `external/nesrecomp`.

## Active patches

Six. **001 and 002 are for the diorama work** (`src/sdb_diorama.c`) and are
**strict no-ops for every other profile**: a zero-initialized profile behaves
exactly as it did before, because each new field is an *opt-in* and never an
opt-out. (That is the whole discipline: a new flag must default to the old
behaviour, or it is a silent change for everyone who has not heard of it.
Patch 001 was first written as a positive `sprite_shadows` flag, which
would have turned the shadows *off* for every profile that did not set it —
the same question, asked at the wrong level.)

The numbering is the filename order of the active series. `006`–`008` were the
filenames of patches that landed upstream and were removed (PRs #66, #67, #69 —
see the table below); 006 is reused by the controller-clock patch.

**003 is the audio synthesizer** and follows the same rule at the engine API
instead of the profile: `CYC_AUDIO_SYNTH_LEGACY` stays the default, so any game
that does not ask for the new mode produces byte-identical PCM.

**004 is the game-UI overlay hook** and follows the same rule: both new
callbacks default to NULL/0, so a game that does not set them behaves exactly
as before — the render guard and the menu/nav checks all short-circuit on NULL.

**005 is the launcher's language row** and follows the same rule: the new
`CycSettings.language_index` defaults to 0 and the launcher declares no
language list unless the game asks for one, so a game that does not set
`gi.language_labels`/`gi.num_languages` draws no Language row and writes no
new config key.

**006 clocks the controller ports during the extra blank scanlines** and is a
strict no-op at stock timing: `apu_controller_cycle()` is only called from
`clock_cpu_devices()` when `hw_extra_timing.active`, a flag that is never set
unless the game asked for extra scanlines. At stock timing the APU clock is the
only clock, exactly as before.

### 001-voxel-screen-sprite-shadows-toggle

**What.** One field on `NesVoxelScreenProfile` — `suppress_sprite_shadows` —
and one line in the adapter: the adapter passes its hardcoded
`screen_sprite_shadow` callback to the renderer unless the profile asks for
the shadows to be suppressed (a NULL callback, the renderer's only
off-switch). Zero (the default) draws them, exactly as before.

**Why.** SDB's pieces sit in tight 8-px groups (a character is 2×4 pieces
across 16×32 px), so the per-piece contact shadows read as four separate
dark blocks under each character. Until there is a grouped one-piece shadow
to draw instead, the game profile wants none at all.

**Blast radius.** `grep` finds no consumer of `voxel_screen_profile.h`
besides the adapter itself — in the whole submodule, no other game, test or
example builds a profile. The renderer's tile-billboard shadow fields keep
their existing zero-means-off default and are untouched.

**Heading for upstream.** The engine's own `docs/VOXEL_RENDERER.md` already
describes `sprite_shadow` as a per-game policy callback; this is the profile
switch that lets a game turn it off.

### 002-voxel-screen-keep-sprite-pixels

**What.** A second profile field, `NesVoxelScreenProfile.keep_sprite_pixels`
(default zero = today's behaviour), and one branch in the adapter's tile
sampler: a pixel the sprite mask covers is taken from the source picture
instead of being replaced by the cell's dominant colour.

**Why.** The sprite mask covers a sprite's whole OAM box, and the cell's
dominant colour is computed from the cell's *unmasked* pixels — so a cell a
sprite covers completely has none, and the substitution falls back to the
backdrop. The floor of the scene therefore has a **hole** where the sprite
was, and since the sprite is drawn as a *standing* card the hole does not
line up with it: the result is a dark block beside every character, in the
shape of the character's piece boxes (four of them, in odd shapes, under one
2×4-piece character). Super Dodge Ball's profile now puts the machine's own
sprite-free background (`cyc_render_background()`) under the sprites in the
picture it hands the scene, so keeping the source pixels puts the *court*
there and the standing card is the only copy of the character.

**Blast radius.** Same as 001: no other consumer of the profile exists, and
the default path is byte-for-byte the old one.

**Heading for upstream.** Two profile-level switches on the same adapter
(`suppress_sprite_shadows`, `keep_sprite_pixels`) are the natural shape of
the API: the adapter decides how the game profile's picture is turned into
a floor, and the game profile says how.

### 003-band-limited-audio

**What.** A second synthesis mode, `CYC_AUDIO_SYNTH_BAND_LIMITED`, selected
with `cyc_set_audio_synthesis()` before `cyc_audio_enable()` and reported by
`cyc_audio_synthesis()` (`cyc_core.h`, with no-audio stubs in
`tric_core.cpp`). It replaces the legacy per-output-sample **box average** with
**band-limited step synthesis** of the post-mixer waveform: each per-cycle
level change is spread over a 65-tap windowed-sinc kernel (four-term
Blackman-Harris window, 256 tabulated phases, linear interpolation, unit DC
per phase) and accumulated in a 256-slot delta ring. `CYC_AUDIO_SYNTH_LEGACY`
is the enum's zero value and remains the default.

**Why.** The legacy path is a boxcar decimator: average the mixer level over
the ~37.29 CPU cycles between 48 kHz samples and keep one. It does not
low-pass before the rate reduction, so mixer edges above the output Nyquist
fold back into the audible band. Measured through the engine's own test, a
30 kHz mixer sine leaves an 18 kHz alias at **23.1%** of its amplitude and a
47 kHz one leaves 1 kHz at **1.88%**; with the new mode both are **below
1e-6**. That folded energy is the grit/edge in the old output. Exact pitch was
never wrong — channel clocks, the nonlinear mixer and the analog output stage
are untouched.

**Blast radius.** The selection is copied from a process-static request at
`apu_audio_enable()`, and no other code path changes. Every game that does not
call the setter gets the old PCM byte for byte. Super Dodge Ball calls it once
in `sdb_power_on`. Machine state is unchanged: `cyc_console_audio_test` compares
30 frames of `cyc_mem_state_hash() ^ cyc_hw_state_hash() * 31` across all four
{NES, Famicom} × {legacy, band-limited} combinations, and SDB's 1800-frame
`--hash-out` is identical between modes. `--frame-log` never carried audio, so
TAS and save-state gates are unaffected.

**Cost and timing.** 65 multiply-adds per mixer-level change. Measured on SDB:
**14.73 s** vs **14.54 s** over 1800 headless frames including WAV encoding
(+1.3%). The kernel is centred on the exact sub-sample transition, so the
sample time base is unchanged; the only new delay is the fixed 32-output-sample
lookahead (0.67 ms at 48 kHz, gone at startup) and a stream that ends 31
samples shorter over the same frame count.

**The APU's constant-output fast path must advance the synthesizer too, and
that is not optional.** Upstream's `apu_native_interval_run()` runs spans whose
mixer level cannot change without calling `apu_cycle()` at all: it advances
`audio.acc`/`audio.phase` inline in `constant_output_run()`. A synthesizer that
only advances inside `audio_output_cycle()` therefore **stalls for the whole
span** — no `audio_emit()`, `band.cycles` frozen — and the output is silently
wrong while every guest-state gate still passes (audio is not in `--frame-log`).
`audio_band_advance()` is that half: no transition to integrate, so it only
flushes the samples the span made ready. Measured on SDB: 300,593 spans /
7.17M cycles of the 1800-frame `sdb_throw` run take the fast path, and the WAV
reproduces the pre-fast-path baseline **to the digit** (1,437,568 / 1,437,537
samples, RMS 969.2 / 978.6, peak 7,045 / 7,080, all four band shares, centroid
2596 / 2992 Hz, correlation 0.997821 at lag 0). Any future engine change that
batches the output clock needs the same treatment, and the gate that sees it is
`tools/audio/wav_compare.py` against the numbers above — not the hash compare.

**Re-rolled for the `e8091c8` pin.** The patch was written against an older base
and stopped applying cleanly long before that; `setup.sh` treats a failed
`git apply --check` as "already applied or conflicts" and **skips silently**, so
the band-limited audio was not in the tree at all while the build log said
nothing. Re-rolled against `e8091c8` and verified by applying all five patches,
in order, to a pristine `git archive e8091c8` and diffing the result against the
working tree (identical). If a patch ever needs a 3-way merge again, re-roll it
— do not leave the set depending on `git apply --3way`.

**Heading for upstream.** A generic opt-in audio mode, not a game hook: the
engine's existing console output stage, channel clocks and mixer are shared.
The kernel is **clean-room** from the sampling theorem and the standard
four-term Blackman-Harris window; no `blip_buf`, Blargg or other copyleft
source is used or copied.

**Evidence.** `cyc_console_audio_test` (183 checks: in-band gain, alias
rejection, and machine state across the four combinations); an 1800-frame
`sdb_throw` A/B where explicit legacy is byte-identical to the pre-change WAV;
`docs/research.md` §37; `tools/audio/`.

### 004-game-ui-overlay-hook

**What.** Two fields on `CycHostExtras` — `ui_is_open` and `ui_render` — and
three call sites in the engine's recomp-ui layer (`cyc_ui_imgui.cpp` and
`cyc_ui_menu.c`). When `ui_is_open` returns true (default NULL → false):
`cyc_ui_menu_open()` reports the menu as open (pausing the game), `cyc_ui_nav()`
passes keyboard/controller navigation through to ImGui instead of the runtime
menu, `cyc_ui_render()` skips its early-out and calls `ui_render()` between
`ImGui::NewFrame()` and `ImGui::Render()`.

**Why.** The cycle host's ImGui overlay is built into the engine
(`cyc_ui_imgui.cpp`), which hardcodes the `cyc_state_ui` browser. A game with a
dynamic in-game browser (not a static engine slot) has no way to render an
ImGui window: its `HOST_EXTRAS` sources are C, the ImGui context is C++ only,
and the host never calls into game code from `cyc_ui_render`. This patch
closes the gap with one pair of callbacks and three two-line call sites.

**Blast radius.** Both callbacks default to NULL/0. `cyc_ui_render` guards on
non-NULL before calling; `cyc_ui_menu_open` and `cyc_ui_nav` guard on
`ui_is_open` being non-NULL before checking it. A game that sets neither gets
byte-identical behaviour. The `cyc_ui_menu.c` `run_action` change adds a
post-callback check (if the game opened an overlay, close the runtime menu)
that only fires when `ui_is_open` is non-NULL and returns true after a
`run_action` that succeeded — it does not change the return value or the
control flow for any other row.

**Heading for upstream.** A minimal, generic game-overlay hook for the cycle
host's ImGui pipeline: one opt-in callback pair, three guarded call sites.
The `run_action` close-on-open mirrors the existing `cyc.states` /
`cyc.rewind` pattern (line 368-371 of `cyc_ui_menu.c`).

### 005-launcher-language

**What.** One field on `CycSettings` — `language_index` — a `[Display] Language`
key in `config.ini` (load and save), the transfer of that field to and from
`RecompLauncherCSettings` in `cyc_ui_launcher.c`, a two-entry language list
(`Japanese`, `English`) declared on the launcher's game info, and one
`setenv("SDB_LANGUAGE", …)` after the launcher closes so the game can read the
player's choice without a new host option.

**Why.** recomp-ui already draws a Language row, persists `language_index` in
`RecompLauncherCSettings` and cycles it with `launcher_model_cycle_language()`
— but it draws nothing when `GameInfo.num_languages` is 0, and the cycle host
had no settings field to carry the choice in or out. Every game project that
localizes would otherwise have to patch the same four places.

**Blast radius.** `language_index` defaults to 0 and is only transferred when
the launcher runs. `gi.num_languages` is 0 unless a game sets it, so the row
does not appear and `[Display] Language` is written as `0` — a value no other
key or code path reads. A game that does not localize is byte-identical.

**Heading for upstream.** A generic localization carrier for the cycle host's
launcher: one settings field, one config key, one `setenv` hand-off. The
launcher side already exists in recomp-ui and is not touched by this patch.

### 006-controller-clock-during-extra-scanlines

**What.** One function, `apu_controller_cycle()`, in `hw_apu.c`, one prototype
in `hw_internal.h`, and a one-line `else` in `clock_cpu_devices()`
(`hw_machine.c`): when the extra blank scanlines are active, clock the
controller ports' latch and shift register instead of leaving them frozen with
the audio clock. The function is the controller half of `apu_cycle()` — the
strobe latch and the per-read shift — with no APU or audio work.

**Why.** `cyc_set_extra_scanlines()` inserts the added lines at PPU scanline
240, and `clock_cpu_devices()` deliberately skips `apu_cycle()` while they are
active so the audio clock stays frozen. The controller shift register lives in
the APU struct and was clocked by the same call, so it froze too. A game whose
pad poll lands in that window then reads the same bit sixteen times. Measured
on Super Dodge Ball's Bean Ball SELECT PLAYERS screen: the poll returned
sixteen 1s, `$F5` became `$EF` (a spurious A press), the cursor row advanced to
8, and the match started around frame 191 where stock stays on the screen
indefinitely. The same run on the Japanese cartridge diverged at frame 659.
The extra window is precisely where an overclocked CPU has spare time to
poll, so this is not a corner case for a game that is fast enough.

**Blast radius.** `apu_controller_cycle()` is byte-for-byte the controller
branch of `apu_cycle()`; nothing calls it unless `hw_extra_timing.active` is
set, which `cyc_set_extra_scanlines()` only allows for a non-zero request on an
MMC1/MMC3 cartridge. At stock timing `apu_cycle()` runs exactly as before, so
no game's machine state can move. The APU's audio path is untouched
(`apu_cycle()` is unchanged), so the frozen-audio contract of the extra lines
still holds.

**Evidence.** `tas/vectors/sdb_beanball.input` (USA) and
`tas/vectors/sdb_jp_beanball.input` (Japan), headless, `--ram-init zeros`:

- Pre-fix OC: USA `$06B2=0x80` at frame 185 with `$F5=0xEF`; JP `$06B2=0x80`
  at frame 659 with `$F5=0xEF`.
- Post-fix OC: neither vector leaves SELECT PLAYERS without input; a real A
  held at frames 198–220 starts the match at frame 201 (USA) and the real START
  at 998 starts it at frame 1003 (Japan), as stock does at 205 / 1004.
- `--present-out` frame counts: stock and OC both hold the screen
  (roughly 4140–4215 non-background pixels), no blanked frame.

**Heading for upstream.** Console hardware, not audio: the pad's 4021 is
clocked by the CPU's own reads, while the APU timer is the only thing the extra
lines are meant to freeze. The natural upstream shape is to split the
controller clock out of `apu_cycle()` and call it on both paths, which is what
this patch does.

## Example commit messages (if upstreamed)

Each patch is self-contained and ready to be submitted as a single PR. The
commit message for each should read roughly like this.

### 001-voxel-screen-sprite-shadows-toggle

```
voxel_screen_profile: let a game profile turn sprite contact shadows off

The adapter unconditionally registers the hardcoded screen_sprite_shadow
callback (one contact shadow per sprite piece, 0.60 scale / 0.32 opacity),
and the renderer's only off-switch is a NULL callback or zero strength. A
game profile had no way to suppress them.

Add a `suppress_sprite_shadows` field to NesVoxelScreenProfile and gate the
callback in nes_voxel_screen_update:

    scene.sprite_shadow = profile->suppress_sprite_shadows
        ? NULL : screen_sprite_shadow;

A zero-initialized profile keeps the existing behaviour (shadows drawn), so
no existing title moves. Super Dodge Ball's pieces sit in tight 8-px
groups -- a character is 2x4 pieces across 16x32 px -- so the per-piece
shadows read as four separate dark blocks under each character; its profile
sets the field.

Strictly additive: one field, one line, no change to a profile that does
not ask.
```

### 002-voxel-screen-keep-sprite-pixels

```
voxel_screen_profile: let a profile keep the source pixels under sprites

The adapter's sprite mask covers a sprite's whole OAM box, and the cell's
dominant colour (the substitute written into a masked pixel) is computed
from the cell's UNMASKED pixels. A cell a sprite covers completely has
none, so the substitute falls back to the backdrop -- a hole in the floor
that reads as a dark block beside every character.

Add a `keep_sprite_pixels` field. When it is set, a masked pixel keeps the
source picture's pixel instead of the substitute. A profile that has put
the game's own background under the sprites (the machine's sprite-free
background) gets the court there, and the standing card is the only copy
of the character.

Default zero keeps today's behaviour, so no existing title moves. Strictly
additive: one field, one branch.
```

### 003-band-limited-audio

```
cyc audio: add opt-in band-limited synthesis of the mixer waveform

The cycle backend's audio output averages the mixer level over the ~37.3
CPU cycles between output samples and keeps one. That boxcar decimates
without a low-pass, so mixer edges above the output Nyquist fold back:
a 30 kHz input leaves an 18 kHz alias at 23% of its amplitude, and 47 kHz
leaves 1 kHz at 1.9% (measured through the engine's own test).

Add CYC_AUDIO_SYNTH_BAND_LIMITED, selected with
cyc_set_audio_synthesis() before cyc_audio_enable(). Each per-cycle level
change is convolved with a 65-tap windowed-sinc kernel (four-term
Blackman-Harris, 256 tabulated phases, linear interpolation, unit DC per
phase) into a delta ring. The kernel is centred on the exact sub-sample
transition, so the output time base is unchanged; only the lookahead
(HALF = 32 output samples, 0.67 ms at 48 kHz) is new.

CYC_AUDIO_SYNTH_LEGACY remains the default and is bit-identical to the
old path, so no existing title moves. The console output stage, channel
clocks and nonlinear mixer are shared, and machine state is unchanged
across the four console x synthesis combinations over 30 frames. In-band
gain is unchanged (1 kHz within 0.2%); 30 kHz and 47 kHz aliases fall
below 1e-6.
```

### Notes on 001 and 002

- Both patches are strictly additive: a zero-initialized profile behaves
  exactly as it did before (001 because the flag is a *suppress*, 002
  because zero keeps the substitute). That is the discipline applied here
  after the first version of 001 turned the shadows off for everyone.
- Both change the struct layout (two new fields), so any positional
  initializer of `NesVoxelScreenProfile` breaks at compile time rather
  than silently. There is no other consumer of the struct in the tree today
  (`grep` finds none), so there is no build breakage to land.
- They are independent: 001 can be taken alone (it touches only the
  adapter's callback line), and 002 can be taken alone (it touches only
  the adapter's tile sampler). Taking both gives a profile the full set
  of controls over how its picture is turned into a floor.
- The docs in `docs/VOXEL_RENDERER.md` describe `sprite_shadow` as a
  per-game policy callback; 001 is the profile switch that doc implies. 002
  adds a genuinely new control and would need a line there.
- Evidence for both is in `docs/diorama.md` (the v0 profile section and
  the traps) and in the project's own captures: the dark blocks under the
  characters are the masked cells, and the contact shadows read as four
  separate dark blocks because a character is 2x4 pieces across 16x32 px.
- If upstream prefers shadows by default, 001's natural landing is an
  explicit enum (`sprite_shadows = DEFAULT | ON | OFF`) rather than a
  suppress flag; the current form is the smallest change that preserves
  the old behaviour.

### Note on 003

- The default is the proof of no regression: `CYC_AUDIO_SYNTH_LEGACY` is
  value zero, and `cyc_audio_enable()` copies the request only when audio
  starts, so no existing title's samples move. The SDB A/B confirms it
  byte-for-byte, not just by inspection.
- The lookahead is a property of a causal implementation of a symmetric
  kernel, not a second timing model. A reader comparing sample counts sees
  `N - (HALF - 1)` samples over the same frame count and a first sample that
  still corresponds to output time 0.
- If upstream already has a resampler preference, the mode belongs behind
  that API rather than a second one. The synthesizer itself is independent of
  any buffer library: it needs only the per-cycle level, the output rate and
  a delta ring.

| Patch | Upstream PR | What it is now |
|---|---|---|
| `006_ppu_overclock_mmc1` | [#66](https://github.com/mstan/nesrecomp/pull/66) | `cyc_extra_scanlines_supported()` accepts mapper 1 as well as 4. Upstream took it and went further: the `--extra-scanlines` refusal now reads *"requires an MMC1 or MMC3 cartridge"*, and `runner/cyc/PROJECTS.md` documents both boards. |
| `007_window_vsync` | [#67](https://github.com/mstan/nesrecomp/pull/67) | `[Display] VSync` in `config.ini`, `gi.has_vsync` lighting up the launcher's Graphics row. **Upstream rewrote the implementation** rather than taking ours: the renderer is created without `SDL_RENDERER_PRESENTVSYNC` and the setting is applied at run time with `SDL_RenderSetVSync()` (SDL 2.0.18+), so fast-forward and uncapped runs can turn blocking presents off. It also decoupled the guest's frame deadline from the display (`runner/cyc/cyc_frame_pacing.h`, with a unit test). Ours set the flag at renderer creation, which cannot be undone. |
| `008_rom_read_substitution` | [#69](https://github.com/mstan/nesrecomp/pull/69) | `cyc_mod_set_rom_read_override()` and a table consulted on every ROM-space CPU read, from `hw_bus_read()` and from `hw_read_rom()`. Our `cyc_mod.c`/`cyc_mod.h` are byte-identical to upstream's. Upstream also carried a hunk **our patch did not have**: `runner/cyc/cpu6502.h` had to start using `hw_read_rom()`'s return value. |

**This project's upstream PRs are five, not three.** PRs
[#21](https://github.com/mstan/nesrecomp/pull/21) and
[#22](https://github.com/mstan/nesrecomp/pull/22) — the NES-to-runner PPUMASK
bit translation layer, and forcing rendering on when it is enabled — were
merged upstream in September 2026, before this project carried any patch at
all, and they touch `runner/src/runtime.c` (the legacy function-level runner,
retired here in 2026-10) rather than the cycle backend. Upstream later revised
#22's forcing (commit `a671d53`). The full attribution is in `NOTICE.md`.

### The lesson from 008, and why it is worth a line here

`hw_read_rom()` returns the substituted value, and the *folded* read path
(`cpu_read_rom()` in `runner/cyc/cpu6502.h`) was calling it for its side
effect only — `hw_read_rom(addr, value);` — and then returning the original
folded constant. So a substitution applied to a **folded** read was computed
and thrown away, while the same substitution on a **run-time** read (through
`hw_bus_read()`) landed. Over Super Dodge Ball's generated code that is 1405
`cpu_read()` against 3327 `cpu_read_rom()`, so 70% of PRG reads were blind.

The symptom is not "the cheat does nothing". It is **the same cheat producing
two different games** depending on which path executed the read: native and
`--interp-only` runs of one vector disagreed. Measure it that way, not by
asking whether the cheat changed anything.

### What to do when a patch lands upstream

1. Delete the patch file (the upstream commit is the durable record).
2. Bump the submodule pin past the merge commit.
3. **Diff the upstream implementation against the patch, hunk by hunk.** A
   merge that "looks like" our patch can carry a fix ours lacked — 008's
   `cpu6502.h` hunk is the example, and it was the one that mattered.
4. Re-run the gates the patch was written for, on the upstream build.
5. Update the references in the docs (AGENTS.md and docs/).

### A patch for the engine that is not carried here

The **frame-state capture**: an opt-in snapshot of the frame's own nametables,
palette and pattern window, taken at dot 1 of visible line 0, with accessors
that read it (`cyc_render_capture_frame_state()`,
`cyc_render_frame_nametable/chr/palette/color`). The problem it solves is
real: the live `cyc_render_nametable()`, `cyc_render_chr()` and
`cyc_render_palette()` return the **next** frame's state at a host callback on
a frame boundary, because a game writes them in vblank and no callback sits
inside that gap. In another cartridge the live reads made the widescreen
reconstruction disagree with the machine's own background on more than half the
picture.

**It applies cleanly to our pin** (the pre-image blob hashes are unchanged
upstream) and it is **upstreamable as-is** — but it is **not needed here**,
and that is measured rather than assumed: switching this project's margin
reconstruction and its flicker-mod blit to the frame-state accessors changes
**0 of 1201** presented frames on `sdb_sweep` and **0 of 3001** on `sdb_throw`,
at 16:9 and at 32:9. The reason, the instrument and the numbers are in
`docs/research.md` §25 ("The reconstruction reads LIVE state, and that is
correct here — measured"). Carrying it would be carrying a dependency this
cartridge does not need, and an engine change that is not upstreamed is a
patch `setup.sh` has to keep applying.

Retired with the cycle switch (2026-10-02), kept as a record:

| Patch | What | Fate |
|---|---|---|
| `002_interp_ram_dummy` | RAM-trampoline interp RTS pops live-caller bytes; pre-push dummy pair | Legacy runner; **proposed upstream** (research §19.1, draft in `docs/plan.md`) |
| `003_interp_rom_clamp` | ROM-miss pop guard (002's companion) | Legacy runner; lapsed |
| `004_nmi_tunnel_unwind` | Start-tunnel longjmp unwind | Game-specific; lapsed |
| `005_hang_watchdog_default` | 90 s idle auto-kill default | Taste call; lapsed |
| `001_nmi_tail_unwind` | NMI-tail unwind for the `$FCB3` spin | Dormant, never fired |
