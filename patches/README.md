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

Three active: **005, 006 and 007**. Patches 001–004 landed upstream
(PRs #92, #93, #94) and were deleted when the pins moved to nesrecomp
`2cd4149` / recomp-ui `0e41fc2` (2026-12-10); their entries below record
what upstream changed while taking them, and the gates that were re-run on
the new pins. (That is the whole discipline this file has always stated: a
new field must default to the old behaviour, or it is a silent change for
everyone who has not heard of it. Patch 001 was first written as a positive
`sprite_shadows` flag, which would have turned the shadows *off* for every
profile that did not set it — the same question, asked at the wrong level.)

The numbering is the filename order of the active series. `006`–`008` were the
filenames of patches that landed upstream and were removed (PRs #66, #67, #69 —
see the table below); 006 is reused by the controller-clock patch, and 007 is
the title-default audio synthesis that 003's upstreaming made necessary.

**005 is the launcher's language row** and follows the same rule: the new
`CycSettings.language_index` defaults to 0, and the row appears only when a
game declares a label list (`CycHostExtras.language_labels`); a game that
declares none draws no row. (The key still persists as `[Display] Language`
either way.)

**006 clocks the controller ports during the extra blank scanlines** and is a
strict no-op at stock timing: `apu_controller_cycle()` is only called from
`clock_cpu_devices()` when `hw_extra_timing.active`, a flag that is never set
unless the game asked for extra scanlines. At stock timing the APU clock is the
only clock, exactly as before.

**007 lets a title declare its default audio synthesis** and follows the same
rule: `audio_synthesis_default` zero is the engine default (legacy), and the
seed it provides is only ever overwritten by an explicit `[Audio] Synthesis`
key in config.ini — so a game that declares nothing behaves exactly as
upstream PR #93 left it, and a player's saved choice is never overridden.

### 001 + 002 — voxel screen profile flags (upstreamed, PR #92)

**Upstream.** Merged 2026-11-08 as
[#92](https://github.com/mstan/nesrecomp/pull/92), commit `b75c7fb`
(*Add optional sprite profile controls with compatible field ordering*),
plus a new `cyc_voxel_profile_test`. Deleted here when the pin passed the
merge (nesrecomp `2cd4149`, 2026-12-10).

**Diff against our patches.** The `.c` hunks are byte-identical to ours.
The header differs in one deliberate way: upstream appends both fields at
the **end** of `NesVoxelScreenProfile` (after `sprite_members_visible`),
where ours inserted them mid-struct before `terrain_layout`. The commit
message says why — existing positional initializers keep their meaning.
Ours was safe here only because `src/sdb_diorama.c` assigns by field after
a `memset`; no positional initializer of this struct exists in this repo.
Upstream's test pins exactly that compatibility.

**Gates re-run on `2cd4149`.** `cyc_voxel_profile_test` passes (shadow
NULL/non-NULL and masked-pixel policy, both fields). In-game: diorama
frame-log gate 2 (400 `sdb_idle` frames, on vs off, byte-identical) and a
windowed `--present-out` A/B on `sdb_throw` — stand-down frames 0–390
pixel-identical, match frames 420+ differ (the scene is rendered through
the upstream fields). See `docs/diorama.md` gates.

### 003 — band-limited audio (upstreamed, PR #93)

**Upstream.** Merged 2026-11-08 as
[#93](https://github.com/mstan/nesrecomp/pull/93), commit `b3c8d51`
(*Add optional band-limited audio with a saved runtime selector*), and
carried forward since (snapshot schema, cold-start reset, unobserved-frame
skip). Deleted here at the `2cd4149` pin bump.

**Diff against our patch.** The synthesizer itself — `hw_apu.c` kernel,
`audio_band_advance()` through the constant-output fast path in
`constant_output_run()`, the `CycAudioSynthesis` API — is ours, unchanged.
Upstream added what our patch deliberately did not: a **saved selector**.
`[Audio] Synthesis = legacy|band-limited` in `config.ini`, an Audio-menu
row, and `apply_settings()` in `cyc_sdl.c` re-applying the setting whenever
settings change — including once at window creation, before the audio
device opens.

**The one behavioural consequence, measured.** `apply_settings()` compares
the game's requested synthesis against the setting. SDB requests
band-limited in `sdb_power_on`, but the setting's default is legacy, so in
the **window** the request was silently overwritten: live TCP state read
`audio_synthesis=legacy` on the new pin, while headless (no settings
loader) correctly stayed band-limited. Deleting 003 outright would have
changed SDB's shipped windowed sound. That is what patch **007** (below)
exists for: the title declares the default, a saved key still wins.

**Gates re-run on `2cd4149` (headless, `sdb_throw`, 1800 frames).**
Band-limited: 1,437,537 samples, RMS 978.6, peak 7,080. Legacy
(`SDB_AUDIO_SYNTH=legacy`): 1,437,568 samples, RMS 969.2, peak 7,045.
Delta −31 samples (the lookahead), correlation 0.997821 at lag 0,
centroid 2596/2992 Hz — the pre-fast-path baseline numbers from
`docs/research.md` §37, reproduced to the digit, and `--hash-out`
identical between modes (machine state does not move). With 007,
windowed TCP state reads `band-limited` from a keyless config and
`legacy` from a config carrying `Synthesis = legacy`.

**Re-roll history.** The patch was written against an older base and
stopped applying cleanly long before `e8091c8`; `setup.sh` treated a
failed `git apply --check` as "already applied or conflicts" and **skipped
silently**, so the band-limited audio was not in the tree at all while the
build log said nothing. It was re-rolled against `e8091c8` for that pin.
If a patch ever needs a 3-way merge again, re-roll it — do not leave the
set depending on `git apply --3way`.

### 004 — game-UI overlay hook (upstreamed, PR #94)

**Upstream.** Merged 2026-11-08 as
[#94](https://github.com/mstan/nesrecomp/pull/94), commit `e42ec55`
(*Support game-owned paused overlays with keyboard and controller
navigation*), plus `ui_overlay_extras` test fixtures. Deleted here at the
`2cd4149` pin bump.

**Diff against our patch.** A strict superset. The `CycHostExtras` fields,
the three guarded call sites in `cyc_ui_menu.c`, and the render guard in
`cyc_ui_imgui.cpp` are ours verbatim; upstream additionally toggles
ImGui's keyboard/gamepad navigation flags while a game overlay is open
(ours left them off, so the overlay rendered but could not be navigated
from the pad). Nothing of ours was dropped or changed in meaning.

**Gate status on `2cd4149`.** The upstream binary
(`cyc_window_overlay`) builds. Its CTest harness does not run at this pin
for an unrelated upstream reason: `tools/cyc/test_cyc_overlay.py` (and
several sibling window tests) invoke `fds_hle_fixtures.py`, which no
longer exists in the tree (the disk tests now expect it via
`NESRECOMP_TEST_DISK_TOOLS`). The SDB side is exercised by building both
cartridges against the upstream fields and by windowed runs of the demo
browser's host path; the pause/navigation assertions themselves were
upstream's at merge time and need their fixture restored to re-run.

### 005-launcher-language

**What.** One field on `CycSettings` — `language_index` — a `[Display] Language`
key in `config.ini` (load and save), the transfer of that field to and from
`RecompLauncherCSettings` in `cyc_ui_launcher.c`, two borrowed-list fields on
`CycHostExtras` (`language_labels`/`num_languages`) that the launcher copies
into its game info when a game declares them, and one
`setenv("SDB_LANGUAGE", …)` after the launcher closes so the game can read the
player's choice without a new host option.

**Why.** recomp-ui already draws a Language row, persists `language_index` in
`RecompLauncherCSettings` and cycles it with `launcher_model_cycle_language()`
— but it draws nothing when `GameInfo.num_languages` is 0, and the cycle host
had no settings field to carry the choice in or out. Every game project that
localizes would otherwise have to patch the same four places.

**Blast radius.** `language_index` defaults to 0 and is only transferred when
the launcher runs. The row appears only for a game that declares labels in its
extras; `[Display] Language` is written as `0` either way — a value no other
key or code path reads. A game that declares no list is byte-identical.

**In this project the row is the Japanese cartridge's alone.** The USA game
is already English and `sdb_text` applies only to the JP image, so declaring
the list unconditionally (as the pre-`2cd4149` patch did) showed a Language
row on the USA build that did nothing. The JP build now declares the labels
from `sdb_host_extras.c` under `SDB_JP`, which the root `CMakeLists.txt`
defines only for the `game.jp.toml` configuration; the USA build declares
none. Measured on the new pins: the capitalized label strings exist in the
JP binary and not in the USA binary; a JP windowed run writes
`Language = 0` to a fresh config; and `SDB_LANGUAGE=english` produces a
frame-log byte-identical to `--language english` (the unit's own gate,
`tools/text/check_translation.py`, passes JA vs EN over 4,000 frames of
`sdb_jp_vs2p`). The row itself was not click-driven — no X automation is
available here — so that last inch rests on recomp-ui's model (row drawn
iff `num_languages > 0`; commit copies the whole settings struct).

**Re-rolled for `2cd4149`.** `cyc_settings_default()` now memsets the struct,
so the old explicit `language_index = 0` line is gone (zero is the memset);
the launcher file grew its game-info fields around the insertion points but
every hunk landed in the same place semantically.

**Heading for upstream.** A generic localization carrier for the cycle host's
launcher: one settings field, one config key, one extras declaration, one
`setenv` hand-off. The launcher side already exists in recomp-ui and is not
touched by this patch.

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

**Re-rolled for `2cd4149`.** The controller half now lives in
`apu_cycle_run()`, and its latch block sits under an `if (!apu.put)` gate
that did not exist at the old pin. The re-roll keeps the standalone
ungated: `apu.put` never toggles inside the extra window, so gating on it
would latch only when the window froze on a get half. Ungated, the latch
lands at most a cycle earlier than stock; while the strobe is low both
forms only clear `apu.strobed`, which the `$4016` write and the read path
also clear. `clock_cpu_devices()` now calls `apu_clock()` (which may defer
to the operation scheduler), but the `else` still calls the standalone
directly — during the extra window there is no deferred APU work to
account, and the beanball gates below were re-run green on the new pin
(USA A-hold: `$06B2=0x80` with `$F5=0x80` at frame 201, no `$EF`; JP: real
START at 998 lands at 1003, nothing at 659).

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

### 007-game-default-audio-synthesis

**What.** One field on `CycHostExtras` — `audio_synthesis_default`, a
`CycAudioSynthesis` value whose zero is the engine default (legacy) — and a
four-line seed in `cyc_sdl_prelaunch()`: before `config.ini` is loaded, the
host copies the declared default into `s_set.audio_synthesis`. The load then
overwrites it only if the file actually carries an `[Audio] Synthesis` key.

**Why.** PR #93 made synthesis a saved setting applied by
`apply_settings()` — including once at window creation. A game that asks for
band-limited synthesis in its `power_on` (as SDB has since patch 003) is
therefore overridden by the setting's legacy default in the window, while
headless honours the request: the same binary has two sounds depending on
host. Measured on `2cd4149` before this patch: windowed TCP state read
`audio_synthesis=legacy` with SDB's band-limited request outstanding.
Every localizing-by-sound title that ships a preferred synthesis hits the
same gap.

**Blast radius.** The field's zero value is today's behaviour for every
game that does not set it, and the seed runs before the load, so a saved
`Synthesis` key — the player's menu choice — always wins over the title's
declaration. Nothing else reads the field.

**Evidence.** Dev build (TCP debug), hidden window, USA cartridge:
fresh config with no `Synthesis` key → `audio_synthesis=band-limited`;
config carrying `Synthesis = legacy` → `legacy`. Headless is untouched
(the seed lives in the windowed prelaunch; `sdb_power_on`'s request still
governs there, and the 1800-frame hash/WAV A/B numbers are unchanged).

**Heading for upstream.** The companion to PR #93 the selector always
needed: a title's declared default, below the player's saved choice.

## Example commit messages (if upstreamed)

Each patch is self-contained and ready to be submitted as a single PR. The
commit message for each should read roughly like this.

### 005-launcher-language

```
cyc launcher: carry a Language choice from config to the game

recomp-ui draws a Language row and persists language_index in
RecompLauncherCSettings, but draws nothing when GameInfo.num_languages
is 0 and the cycle host had no settings field to carry the choice in or
out. Every localizing title would otherwise patch the same four places.

Add CycSettings.language_index ([Display] Language in config.ini),
transfer it in to_launcher/from_launcher, pass a title-declared label
list (CycHostExtras.language_labels) into the launcher's game info, and
export the choice in the environment after the launcher closes.

A title that declares no list draws no row and behaves exactly as
before; the key persists as 0, which nothing else reads.
```

### 006-controller-clock-during-extra-scanlines

```
cyc apu: clock the controller ports during the extra blank scanlines

cyc_set_extra_scanlines() freezes the APU clock while the added lines
run, so the audio rate the lines promise holds. The controller shift
register lives in the APU struct and froze with it: a pad poll inside
the window (an overclocked CPU reaches its poll there) read the same
bit sixteen times -- measured as a spurious button press that advanced
a menu by itself.

Extract the controller half of apu_cycle_run() into
apu_controller_cycle() and call it from clock_cpu_devices() exactly
when the audio clock is frozen. The latch is not put-gated: apu.put
never toggles inside the window. At stock timing nothing calls it, so
no title's machine state can move.
```

### 007-game-default-audio-synthesis

```
cyc host: let a title declare its default audio synthesis

apply_settings() applies the [Audio] Synthesis setting at window
creation, before the audio device opens. A game that requested
band-limited synthesis in its power_on is therefore overridden by the
setting's legacy default in the window, while headless honours the
request: one binary, two sounds.

Add CycHostExtras.audio_synthesis_default (zero is the engine default)
and seed s_set.audio_synthesis from it in cyc_sdl_prelaunch() before
config.ini loads. A saved Synthesis key overwrites the seed, so the
player's menu choice always wins; a title that declares nothing
behaves exactly as today.
```

| Patch | Upstream PR | What it is now |
|---|---|---|
| `001-voxel-screen-sprite-shadows-toggle` + `002-voxel-screen-keep-sprite-pixels` | [#92](https://github.com/mstan/nesrecomp/pull/92) | `suppress_sprite_shadows` and `keep_sprite_pixels` on `NesVoxelScreenProfile`. The `.c` hunks are byte-identical to ours; upstream appends the fields at the **end** of the struct (ours were mid-struct) so positional initializers keep their meaning, and adds `cyc_voxel_profile_test` pinning that. Safe here: SDB assigns by field after a `memset`. |
| `003-band-limited-audio` | [#93](https://github.com/mstan/nesrecomp/pull/93) | The synthesizer is ours, unchanged (`CYC_AUDIO_SYNTH_BAND_LIMITED`, `audio_band_advance()` through the constant-output fast path). Upstream added a saved selector on top — `[Audio] Synthesis`, a menu row, `apply_settings()` re-applying it — whose window-creation pass overrides a game's requested synthesis with the legacy default. Patch 007 below is the follow-up that closes that gap. |
| `004-game-ui-overlay` | [#94](https://github.com/mstan/nesrecomp/pull/94) | `ui_is_open`/`ui_render` on `CycHostExtras` with the same three guarded call sites. A strict superset: upstream also toggles ImGui's keyboard/gamepad navigation flags while a game overlay is open. (Its CTest harness no longer runs at the current pin — `fds_hle_fixtures.py` moved out of tree.) |
| `006_ppu_overclock_mmc1` | [#66](https://github.com/mstan/nesrecomp/pull/66) | `cyc_extra_scanlines_supported()` accepts mapper 1 as well as 4. Upstream took it and went further: the `--extra-scanlines` refusal now reads *"requires an MMC1 or MMC3 cartridge"*, and `runner/cyc/PROJECTS.md` documents both boards. |
| `007_window_vsync` | [#67](https://github.com/mstan/nesrecomp/pull/67) | `[Display] VSync` in `config.ini`, `gi.has_vsync` lighting up the launcher's Graphics row. **Upstream rewrote the implementation** rather than taking ours: the renderer is created without `SDL_RENDERER_PRESENTVSYNC` and the setting is applied at run time with `SDL_RenderSetVSync()` (SDL 2.0.18+), so fast-forward and uncapped runs can turn blocking presents off. It also decoupled the guest's frame deadline from the display (`runner/cyc/cyc_frame_pacing.h`, with a unit test). Ours set the flag at renderer creation, which cannot be undone. |
| `008_rom_read_substitution` | [#69](https://github.com/mstan/nesrecomp/pull/69) | `cyc_mod_set_rom_read_override()` and a table consulted on every ROM-space CPU read, from `hw_bus_read()` and from `hw_read_rom()`. Our `cyc_mod.c`/`cyc_mod.h` are byte-identical to upstream's. Upstream also carried a hunk **our patch did not have**: `runner/cyc/cpu6502.h` had to start using `hw_read_rom()`'s return value. |

**This project's upstream PRs are eight, not three.** PRs
[#21](https://github.com/mstan/nesrecomp/pull/21) and
[#22](https://github.com/mstan/nesrecomp/pull/22) — the NES-to-runner PPUMASK
bit translation layer, and forcing rendering on when it is enabled — were
merged upstream in September 2026, before this project carried any patch at
all, and they touch `runner/src/runtime.c` (the legacy function-level runner,
retired here in 2026-10) rather than the cycle backend. Upstream later revised
#22's forcing (commit `a671d53`). PRs #92–#94 (2026-11-08) are patches
001–004 above, taken upstream by their author and deleted here at the
`2cd4149` pin bump. The full attribution is in `NOTICE.md`.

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
