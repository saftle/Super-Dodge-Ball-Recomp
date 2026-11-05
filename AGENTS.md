# Super Dodge Ball NES Recompilation

## Maintaining This File

- Everything here is a present-tense directive, constraint, or fact an agent needs *today*.
- Do NOT add changelog entries, "previously X, now Y" framing, or bug postmortems.
- When a bug is fixed, encode the lesson as a rule below, then delete the narrative.
- Keep entries concise. Prefer "Do X" / "Never do Y" over paragraphs.
- If a pitfall was a one-time infrastructure fix with no lasting constraint, remove it entirely.
- **Ask before installing packages, deleting venv, or committing.** Never assume.
- Use `todowrite` at the start of every session to track what's done and what's pending. Mark items complete as you verify them. Commit when a todo item is verified complete, not when everything feels done.
- Don't re-run tests that already passed — same binary + same inputs = same results.
- Check `git status` once at session start, then work from the known state.
- If a test times out, try a smaller version or accept the partial result. Don't retry with a longer timeout on the same approach.
- Don't re-read files you already read this session — you know the content, move on.
- **Never stop to narrate, to summarize, or to "report back" mid-task.** If the task you were asked to do is still open, keep going: the next tool call is the expected next message, not a status report. A text-only message in the middle of a task means the user has to re-prompt you, which is a failure. Only reply with a summary when the task is complete, blocked on something you cannot do yourself, or waiting on a user decision.

## Overview

NESRecomp recompiles NES 6502 → native C via a two-part system:

- **Recompiler** (`external/nesrecomp/recompiler/`): Per-instruction codegen (`cyc_codegen.c`) — one labeled C block per ROM instruction with every CPU cycle's bus activity spelled out, entered per (PRG bank, CPU address).
- **Cycle backend** (`external/nesrecomp/runner/cyc/`): Cycle-accurate console model (6502, PPU, APU, DMAs, mappers in `hw_*.c`) + host (`cyc_host.c`: input schedules, screenshots, frame-logs, TCP). Built per game into `build-cycle/nes_game`.
- **`src/game.toml`**: Recompiler config — display `name` (window title), a `cycle_seed_file`, plus twelve content-keyed `[[mod_function_hook]]` sites: the ten the character-flicker mod hooks, plus two (`$8483`, `$8302`) that read the game's off-screen sprite cull for the widescreen margins. No discovery tuning; the stock ROM needs none.
- **`src/cycle_seeds.txt`**: Recompiler discovery roots. Two parts: six curated roots for the sprite emitters (a mod hook site only exists in recompiled code, and `$8040`/`$821E`/`$E32D`/`$966D`/`$A36C` ran on the interpreter — a hook there compiled, bound and never fired), and a coverage list of the 14,087 other addresses that ran interpreted, merged from eight vectors' `--miss-log` runs. With it the native share over a match is **99.8%** and the guest cannot tell (byte-identical `--frame-log`); total cycle count unchanged.
- **`src/sdb_host_extras.c`**: Our three presentation/timing mods (`HOST_EXTRAS`). **(1) character-flicker**: captures every OAM sprite the game emits and presents them host-side, and overrides the game's own object culling (three gates). The truncation half is presentation only (identical cycle count; only `$02FD`/`$02FF` differ); the culling half is **not** — it makes the guest emit sprites it had dropped. **(2) PPU overclocking** (section 5): picks a value for `cyc_set_extra_scanlines` so the guest gets more CPU time per frame and runs faster; re-applied it from `power_on`, because `cyc_power_on()` zeroes the field after mods activate. **(3) widescreen** (section 4): a compositor that presents 426/560/854 columns, filling the margins from the nametable, CHR and the frame's own scroll, with a per-frame seam check against the machine's own background capture; it also draws the sprites the game placed outside its own viewport (research.md §26), which is part of what widescreen means, not a separate feature. No engine patch needed — the engine already ships the widths and the compositor API. See research.md §25 and §26. (VSync started as a mod here and moved to the launcher's Graphics section — research §24.)
- **`src/sdb_demo.c` / `src/sdb_demo.h` / `src/sdb_demo_ui.cpp`**: The **demo capture/replay system** (`HOST_EXTRAS`, separate unit like `sdb_cheats.c`). Records a play session to a self-contained `.sdbdemo` archive (state + inputs + meta + mods/state.toml) and replays it from the same point with the same inputs. Three surfaces: the in-game "**Browse Replays**" menu row (opens an ImGui overlay, or `Escape` → **Replays**), CLI options (`--demo-record`/`--demo-play`/`--demo-list`), and TCP commands (`demo_start`/`demo_stop`/`demo_load`/`demo_pause`/`demo_resume`/`demo_stop_playback`/`demo_browse`/`demo_state`). Uses the engine's save-state API (`cyc_state_save_file`/`cyc_state_load_file`) as the RNG anchor — the same technique `tools/play_record.sh` + `tools/state/` use, but built into the game binary with no build environment needed. Two bugs found and fixed during implementation: the game reads controllers via `$4016`/`$4017` hardware registers (`apu.buttons`), not `g_logical_input`, so `sdb_demo_feed()` must call `cyc_set_controller()` in addition to `cyc_session_logical_input()`; and the `cyc.background` savestate hook rejects a state without a background record when capture is enabled, which broke loading demos recorded without it — fixed by trying load with capture disabled first, then enabled. **Not a replacement for the TAS tools** — see plan.md item 26.
- **`src/sdb_cheats.c`**: RetroArch/libretro `.cht` cheats (research.md §32). **A separate unit from the other three because it is a different kind of thing: it WRITES guest RAM.** Four code kinds — `AAAA:VV`, `AAAA?CC:VV`, 8-hex Pro Action Replay, 6/8-char Game Genie. Game Genie needs the engine's **ROM read substitution** (`cyc_mod_set_rom_read_override`), which is upstream now (PR #69) — the backend had no way to substitute a value the CPU *reads*. Reached through the **in-game menu** (`Escape` → `Cheats`, one toggle per entry), not the Mods screen; the `super-dodge-ball.cheats` package only says the game has cheats. `--cheat` / `--cheats` / `--no-cheats` for headless, plus a `cheat` TCP command. **Two traps that cost a real bug each:** a freeze writes every frame, so switching it off must *restore the byte it displaced* or the effect outlives the toggle; and the restore point must be captured immediately before the first clobbering write, **not at arm time** (a `.cht` entry shipping `enable = true` arms at power-on, before the game has computed anything).
- **`src/sdb_text.c` / `src/sdb_text.h`**: The **runtime Japanese→English translation** for the JP cartridge (research.md §42, §42.2, §42.3). A fan-made translation — the Japanese cartridge has no English release — and it is in progress (item 27). Separate unit like `sdb_cheats.c` because it is a fourth kind of consumer: it rewrites the *picture's text* and the game's own copy of it. Two halves. **(1) The font**, applied through `cyc_mod_apply_cart_data_payload()`: 41 Latin glyphs pasted over the kana run `$D0–$F8` in **12 CHR halves** (7872 bytes), found by content (a 41-slot kana match) rather than by bank name, so native execution is kept and no ROM-derived bytes enter the tree. The glyphs are **5x7 in rows 0-6 with row 7 blank**, matching the game's own kana metric, because the roster and the match HUD stack text on an 8-pixel pitch. **(2) The strings**, `text/sdb_text_jp_en.txt`: one line per run, `NT <nt> <row> <col> [@<ram>] = <len>:<crc32> | <English>`, written to CIRAM at frame end. The gate is the **length and CRC-32 of the Japanese run**, not the tiles: the English is only written while those cells hash to what the game wrote, so the tree carries no ROM-derived bytes. `@<ram>` adds the game's own CPU RAM copy of the row, which the match HUD needs (it holds each row in a stack-page buffer and copies it back every few frames, so a CIRAM write alone loses). **The match HUD is 180 entries, not 30** (research §42.3): the roster picks three of a team's six names at random, so every name needs an entry in every one of the three rows, and each one's gate is taken from the **roster cell it copies** (the run is identical, cell for cell) with its English written as a **prefix of the roster's name** — never an abbreviation — so the two screens cannot disagree the way the roster's `MICHAEL` and the HUD's `MIKE` did. That is why `KOUSHI` is `KOSHI` on both screens. **A run is matched strictly on the Japanese side (every cell, blanks included) and from its first cell on the English side** — both halves of that rule are the same collision: tile `0xD0` is both the letter `A` and the kana し, so a loose test wrote JAMES over the India stage card and "INDI" over the England roster. Generated by `tools/text/mk_sidecar.py`; the sidecar is preloaded beside the executable by `CMakeLists.txt` with the mods and cheats. **Coverage is not complete**: the Bean Ball and 2-player menus and the stage-card difficulty values are untranslated — plan.md item 27 has the list and the repro vectors (`tas/vectors/sdb_jp*.input`), research.md §42.4 the measurements. **Selected by `--language japanese|english`, `SDB_LANGUAGE` from the launcher's `Language` row, or the default Japanese** (CLI beats the launcher, the launcher beats the default). Japanese mode does nothing at all: no font patch, no sidecar, and the guest is byte-identical.
- **`mods/packages/super-dodge-ball.widescreen/`**: The widescreen package (manifest-only like the others), carrying ONE off-by-default feature, `widescreen` (with an `aspect` **choice** option — stock / 16:9 / 21:9 / 32:9 / fit — and a `camera` **choice**, follow / locked). Enabling it also reveals the 8 blank left-hand columns the game hides with PPUMASK and draws the players the game culled off-screen (research.md §26): all three are done by the same compositor, so they are not separable. It used to carry `overscan` as a second feature and was folded in, because the combination the toggle permitted — widescreen on, reveal off — is a wide frame with a black band at its edge, which is the artefact the feature exists to remove. `SDB_OVERSCAN=0` in the environment still forces the clip back for the gate 5 measurement.
- **`camera = locked`** (same feature, §28): the canvas becomes a fixed window on the court instead of one centred on the camera. The court is `[40,480)` = 440 columns, so at 21:9 and 32:9 the whole court is **already on screen at every camera position play reaches** — the panning adds motion and no information. Presentation only: `$C3/$C4`, OAM and the machine's own 256 columns are untouched, the block is placed elsewhere on the canvas via `cyc_render_set_native_origin` (which exists for exactly this and had no caller). The **anchor is a function of the canvas width alone** — it must never read the camera, or the whole picture moves with it (that was a real 93-column jerk on a throw; §28, "The anchor itself moved"). Two consequences worth knowing before touching it: the **camera's real range is [32, 216]**, not the nominal [40, 224], because the game's clamp at `$A6AF` is on the *target* and one-sided; and at 16:9 the block **must hang off a canvas edge** at the far end of a pan (the court is 440 wide, the canvas holds 170, the camera spans 184), so the seam check, the stamp `memcpy` and the owner map all clip. `native_x0` is **per row** because the game splits its scroll mid-frame — rows 0-47 hold scroll 0 and carry the skyline/scoreboard, so anchoring the whole canvas would slide the HUD 6-7 px a step. The **sprite layer is NOT per row**: one origin for the whole layer, or objects crossing row 48 come apart or step 84 columns (§28). Gate: `tools/widescreen/anchor_gate.py`.
- **`mods/packages/super-dodge-ball.character-flicker/`**: The mod *package* — a `manifest.toml` only, copied beside the executable at build time. Data-only by design; `.nesmod` archives may not carry native code, so the package is a declaration and the implementation is `src/sdb_host_extras.c`. Off by default, toggleable in the launcher's Mods screen.
- **There is no `super-dodge-ball.cheats` package.** Cheats are not a mod: they change guest state on purpose, and a Mods-screen toggle in front of per-cheat toggles carried no information. The cheat file loads at power-on unconditionally, each entry is its own switch in the in-game Cheats menu, and `--cheat` / `--cheats` / `--no-cheats` cover the headless path. The Mods screen does not mention cheats; the in-game menu does.
- **`mods/packages/super-dodge-ball.ppu-overclock/`**: The PPU-overclocking package (same data-only design). Integer `[[option]]` so the launcher exposes the scanline count. Off by default because it changes console timing. Works on our MMC1 cart because upstream's `cyc_extra_scanlines_supported()` accepts mapper 1 (PR #66); the refusal message is now *"requires an MMC1 or MMC3 cartridge"*.
- **The engine needs five patches.** The three this project carried earlier (MMC1 overclock, window VSync, ROM read substitution) all landed upstream and the pin is now past them, so `external/nesrecomp` is pristine `origin/master` apart from **`patches/001-voxel-screen-sprite-shadows-toggle.patch`**, **`patches/002-voxel-screen-keep-sprite-pixels.patch`**, **`patches/003-band-limited-audio.patch`**, **`patches/004-game-ui-overlay.patch`** and **`patches/005-launcher-language.patch`**. **001/002** are two additive profile fields on the voxel screen adapter, and **both are strict no-ops for any other profile** (`suppress_sprite_shadows` turns the per-piece sprite contact shadows off; `keep_sprite_pixels` keeps the picture's pixels under the sprite mask instead of substituting a colour, which is what put the dark blocks in the diorama's floor). **003** adds an opt-in audio synthesis mode — a 65-tap windowed-sinc band-limited step synthesizer — while the existing box average stays the engine default (`CYC_AUDIO_SYNTH_LEGACY`), so any game that does not ask produces byte-identical PCM; SDB selects it at power-on and `SDB_AUDIO_SYNTH=legacy` restores the old path in the same binary. **003 has one hard constraint against the engine's own fast path**: `apu_native_interval_run()` runs spans of unchangeable mixer level without ever calling `apu_cycle()`, so a synthesizer that only advances inside `audio_output_cycle()` stalls for the whole span and the PCM is silently wrong while every guest-state gate still passes — `audio_band_advance()` is the half that flushes it, and `tools/audio/wav_compare.py` against `patches/README.md`'s numbers is the gate that sees it. **004** adds two optional callbacks to `CycHostExtras` (`ui_is_open` and `ui_render`) with three guarded call sites in `cyc_ui_imgui.cpp`/`cyc_ui_menu.c` — both default NULL/0, so games that don't set them are byte-identical. It is what the demo system's in-game browser uses. **005** adds the launcher's `Language` row: one `CycSettings.language_index`, a `[Display] Language` config key, a two-entry language list on the launcher's game info, and a `setenv("SDB_LANGUAGE", …)` hand-off after the launcher closes — the launcher half already exists in recomp-ui, which draws nothing when a game declares no languages, so a game that does not localize is byte-identical. Each change is an *opt-in*, never an opt-out: a zero-initialized profile and a fresh engine behave exactly as before. `setup.sh` applies all five after every checkout; `patches/README.md` has the details. What upstream took, and what it changed while taking it:
  - **PR #66 — MMC1 PPU overclocking.** `cyc_extra_scanlines_supported()` accepts mapper 1 as well as 4. Upstream also fixed the `--extra-scanlines` refusal message and `runner/cyc/PROJECTS.md`.
  - **PR #67 — window VSync.** `[Display] VSync` in `config.ini` and `has_vsync` lighting up the launcher's Graphics row. **Upstream rewrote the implementation** rather than taking ours: the renderer is created *without* `SDL_RENDERER_PRESENTVSYNC` and the setting is applied at run time with `SDL_RenderSetVSync()` (SDL 2.0.18+), so fast-forward and uncapped runs can turn blocking presents off, and the guest's frame deadline is decoupled from the display (`runner/cyc/cyc_frame_pacing.h`). Ours set the flag at renderer creation, which could not be undone. The startup line changed with it: **`vsync available: disabled while fast-forwarding or uncapped`**, not *"vsync on: presenting at display refresh"*.
  - **PR #69 — ROM read substitution.** `cyc_mod_set_rom_read_override(addr, value)`, a substitution on the value the CPU *reads* out of PRG ROM, which is the whole of what a Game Genie code is. Hooked at **two** sites and both are needed: `hw_bus_read()` for a byte the recompiler left computed at run time, `hw_read_rom()` for one it folded to a constant. Over SDB's generated code that is **1405 `cpu_read()` against 3327 `cpu_read_rom()`**, so a hook on the bus read alone would be blind to 70% of the ROM and look like it worked. NULL-guarded, so every game without a cheat pays one load and a branch. Upstream also carried a hunk **our patch did not have**: `runner/cyc/cpu6502.h` had to use `hw_read_rom()`'s *return value*, because the folded path was calling it for its side effect and returning the original constant — so a substitution on a folded read was computed and thrown away, and **the same cheat produced two different games** depending on which path executed the read. See `patches/README.md`.
  - **Two more, from before this project carried any patch**: upstream PRs **#21** (the NES-to-runner PPUMASK bit translation layer, `nes_ppumask_to_runner()` / `g_ppumask_translate`, opt-in) and **#22** (forcing rendering on when that layer is enabled — since revised upstream by `a671d53`, which removed the forcing and left the translation layer). Both touch `runner/src/runtime.c`, the **legacy function-level runner** this project retired in 2026-10, so neither reaches the cycle backend.
- **`CMakeLists.txt`** (repo root): our game project — includes the submodule's `runner/cyc/project.cmake` but adds `CXX`, `MODS`, `GAME_ID` and `HOST_EXTRAS` (two files: `sdb_host_extras.c` and `sdb_cheats.c`), which the submodule's own `runner/cyc/project/CMakeLists.txt` cannot express. This is why we wrap the submodule rather than editing it. Also copies `cheats/` beside the executable, for the same reason RetroArch keeps a `cheats/` directory.
- **`build-cycle/`**: Generated per-instruction C (gitignored, one revision dir per ROM/config) + `nes_game` runner, `config.ini`, and the preloaded `mods/` and `cheats/` catalogs.
- **`external/recomp-ui/`**: Shared recomp-ui launcher (pre-boot settings dashboard) + in-game menu, compiled into the windowed `nes_game`.

Build: `./build_and_run.sh` (windowed) or pass host flags (`--frames`, `--input`, `--shot-every`) for headless scripted runs. Game config changes re-trigger codegen at configure time (each revision gets its own generated dir). **`SDB_ROM=jp` builds the Japanese cartridge** (`build-jp/`, `src/game.jp.toml`) — see the Japanese version section below. A headless run does **not** read the mod catalog unless you pass `--mods-root build-cycle/mods`; without it mods stay off and the output is byte-identical to stock. That is the intended way to A/B the mod, and it is what the "mod off" baselines below were measured against.

### The launcher (recomp-ui)

nesrecomp already integrates recomp-ui for the cycle host (`runner/cyc/project.cmake` auto-detects a checkout; the glue is `cyc_ui_launcher.c`/`cyc_ui_menu.c`/`cyc_ui_imgui.cpp`). **The work here is pointing it at our checkout, not writing a launcher.** Nothing game-specific: console identity, bindings, and the picture all come from nesrecomp's adapter.

- Both `build_and_run.sh` and `setup.sh` pass `-DNESRECOMP_RECOMP_UI="$PWD/external/recomp-ui"`. The framework's auto-detect only looks in `${CMAKE_SOURCE_DIR}/recomp-ui`, so passing our real path explicitly is load-bearing, not belt-and-braces.
- `-DNESRECOMP_RECOMP_UI=OFF` builds the window without launcher or menu. `NESRECOMP_NO_LAUNCHER=1` skips the launcher at runtime (for debugging).
- Windowed only. A headless run (`--frames` and friends) sets headless before `cyc_sdl_prelaunch()`, so the launcher is never reached — verified: recomp-ui ON and OFF builds emit byte-identical `--frame-log` output over the 400-frame TAS.
- Settings, bindings and the launcher state live in `build-cycle/config.ini` beside the executable. The Menu shortcut (Escape by default) opens the in-game menu.
- **Pin the submodule.** The launcher's C ABI is append-only and heavily churned; headers and sources must come from one revision. Bump deliberately and rebuild whole. See `NOTICE.md` for provenance.

### ROM Specifications
- **ROM**: `roms/Super Dodge Ball (USA).nes` — iNES 2.0 format
- **Mapper**: 1 (MMC1 / NES-SLROM PCB, MMC1B2 variant)
- **PRG ROM**: 128 KB (8 × 16KB banks) · **CHR ROM**: 128 KB (16 × 8KB banks)
- **Mirroring**: Horizontal · **TV System**: NTSC · **Battery**: None
- **Payload CRC32**: `689971F9` (the cartridge data after the 16-byte iNES header — the identity the mod packages target) · **file SHA-1**: `75dad8b461864ddd396c75bdb68378bb2bc47d99` · **file CRC32**: `9400BA7F` · **file SHA-256**: `36fe18ef11f9dc7ac1dc563f4b4a6af84fb48a04660f2cabe7885dc24983fa3a` (what the build log prints) · **payload SHA-256**: `28ce7c337755f30a99cfbd1ad0bed56c8e43ee18b461b6dfcbbf77b7ddbcd035` (what the launcher checks)
- **File size**: 262,160 bytes (16-byte header + 262,144 data)

### Japanese version (Nekketsu Koukou Dodgeball-bu)

The Japanese original is the same engine on the same mapper, but a different
build: 19.96% of the payload differs, and the code is not at the same addresses
in every bank. It is a first-class target, not a curiosity.

- **ROM**: `roms/Nekketsu Koukou Dodgeball-bu (Japan).nes` — iNES 2.0, 262,160 bytes
- **Payload CRC32**: `62C67984` (what the mod packages target) · **file SHA-1**: `a18badb09635b1d90ec574defc2742fb1d9ca7d3` · **file CRC32**: `FECA5C1A` · **file SHA-256**: `ab78baadfdd5e590e5bd5b96ee26694be1cab9247826734d6f4bb1802f09efce` (what the build log prints) · **payload SHA-256**: `3aee07f35644c68301c29e6da1c9a8d9ad1fae19a52bd08303f3973d897ddc65` (what the launcher checks)
- **Build**: `SDB_ROM=jp ./build_and_run.sh` → `src/game.jp.toml` → `build-jp/`. `SDB_ROM=usa` (default) is unchanged. The two cartridges never share a build tree: generated code is per (ROM, config) revision. `tools/play_record.sh` and `tools/tas/run_tas.py` both take `SDB_ROM=jp` the same way, and the demo system is ROM-agnostic (built into the binary, calls `cyc_state_save_file`/`cyc_set_controller` directly).
- **The launcher verifies the ROM this binary was built from.** Each binary bakes in `CYC_LAUNCHER_ROM_SHA256` — the payload SHA-256 of its own cartridge (`build-jp` carries `3aee07f3…`, `build-cycle` carries `28ce7c33…`) — and the launcher hashes the picked file's payload and compares. So `build-jp/nes_game` + JP ROM = "ROM verified"; the same binary + the USA ROM, or `build-cycle/nes_game` + the JP ROM, is `LNG_ROM_WRONG`. A build cannot run the other cartridge through the launcher, and it should not: the mod identity is the build's own payload CRC, which is why each package needs a `[[target]]` per cartridge. `build_and_run.sh` passes the ROM on the command line, so the launcher only opens when you run the binary bare (`./build-jp/nes_game`) and then pick the JP file.
- **Hook sites are resolved by content key, not by address.** All twelve sites' 10-byte content keys are identical between the cartridges; only five addresses move:
  `$A2F7→$A227`, `$A330→$A260`, `$96B9→$969F`, `$A394→$A2C4` (all bank 4), `$E378→$E3E5` (bank 7). `src/sdb_host_extras.c`'s `sdb_site_addr()` looks the address up in the program's own declared `cyc_native_hook_sites[]` by crc32, with the USA constant as a fallback, so one binary serves both. Bank 5 (the whole sprite system) is byte-identical apart from 31 table bytes.
- **`src/cycle_seeds.txt` is shared.** The JP-only addresses that ran interpreted (99, bank 4 at `$8E28`+ and banks 1D/1E/1F) are appended under their own heading. With them the JP build is 99.8% native and its `--frame-log` over 1200 frames of `sdb_sweep` is byte-identical to the build without them.
- **Cheat file is named after the ROM.** `sdb_cheats_load_default()` builds the path from `cyc_native_display_name`, so a JP build loads no cheats instead of arming USA RAM addresses. The USA name and the shipped file's name are the same string.
- **Verified on JP**, same vectors and `--ram-init zeros` as the USA baselines:
  - machine fidelity vs MesenCE over 600 frames (CPU RAM / OAM / palette / CIRAM; f=0 is the known power-on PPU-init difference, identical on the USA control);
  - gate 1 — `--frame-log` byte-identical with the presentation mods on vs off (flicker culling off), 1200 frames of `sdb_sweep`;
  - gate 2 — flicker **on**: 0 own-run pixels (JP and USA identical behaviour; flicker **off** breaks both, which is the documented ownership-map/layer interaction, not a JP regression);
  - gate 3 — `margin_track.py`: 1 `cshift` on 800 frames (USA reads 20+ on the same window);
  - bounds gate — 0 frames carry ink past the court's own `[40,480)` at 16:9;
  - layer order — 0 of 800 frames out of order;
  - anchor gate — PASS at 32:9 (one anchor value, 0 court-off-picture frames, machine's 256 columns identical on 770/770) and the positive control correctly FAILS against the follow capture;
  - `drawn`/`off-edge` byte-identical between `camera = locked` and `camera = follow` (52540 / 2112), as the anchor contract requires.

### Key References
- **`docs/research.md`** — ROM specs, NESRecomp framework details, sprite flickering analysis (§2, §2.1), PPU overclocking (§23), VSync (§24), widescreen (§25), margin sprites (§26), the pan judder (§27), Zelda/SMB/MesenCE research, input-frontier dossier (§18 pre-fix, §19 resolution), **the Bean Ball margin fix (§34), the margin gates that do not reproduce their baselines (§34, plan item 19), band-limited audio (§37), and the picture filters (§38)**
- **`docs/plan.md`** — Consolidated project plan and todo list (merged from plan.md + todo.md)
- **`docs/diorama.md`** — The diorama (2.5D) presentation mod's plan: the decision record (the engine's own voxel renderer already exists, so "HD-2D vs voxel" collapsed into one in-tree path), the v0 profile (flat floor, HUD band preserved, menus stand down, stock width only), the gates and the traps. Implementation is `src/sdb_diorama.c` + `mods/packages/super-dodge-ball.diorama/`
- **The picture filters** — `src/sdb_display.c` + `src/sdb_crt_filter.c` + `src/sdb_epx.c` + `src/sdb_mmpx.c` + `src/sdb_xbr.c`, packages `super-dodge-ball.crt` and `super-dodge-ball.upscaler`. The last stage of the present chain (after the diorama): a CRT/composite filter and a pixel-art upscaler (EPX, MMPX, or xBR at level 2 or 3). Two packages, one feature each, because they are independent and differently licensed; they **compose** (the scaler scales, the CRT filter masks the result). Presentation only.
- **`README.md`** — Project overview, MesenCE installation options, frame comparison pipeline, TAS differential harness
- **RetroPortingToolKit Docs**: https://github.com/RetroPortingToolKit/RetroPortingToolkit.com/tree/main/data/docs

## Setup & Build

```bash
./build_and_run.sh                                    # windowed, play it
./build_and_run.sh --frames 400 --input tas/cyc400.input --screenshot out.png
```

```bash
./setup.sh    # Handles venv, submodule update, MesenCE, blargg test-ROM checkout, cycle backend build
```

- **Venv**: `venv/` with `nesasm` 0.0.8 — use `venv/bin/python3` for nesasm work only. Venv pip is broken (no installs possible).
- **System `python3`** has Pillow + numpy — use it for `compare_frames.py` and frame analysis.
- **Never recreate `venv/`** — it is pre-configured
- **Never `pip install`, `apt install`, or run any package installer without asking first**
- **New packages go in `pyproject.toml` first** — but venv pip is currently broken, so verify installs work before depending on them
- **Never commit without asking** — always present what changed and ask

### MesenCE installation
Three options (setup.sh uses Option C by default):
- **Download pre-built** binary from MesenCE releases → extract to `external/mesence/Mesen`
- **Build from source**: `cd external/mesence && USE_GCC=true make -j$(nproc)`
- **`./setup.sh`** handles everything (clones submodule, builds MesenCE, builds runner)

### Build scripts
- `./setup.sh` — Full setup (venv, submodules, MesenCE, runner, cycle backend)
- `./build_and_run.sh` — Quick build + run on the cycle backend (windowed; pass `--frames`/`--input`/`--screenshot` for headless scripted runs)
- `./build_and_run_jp.sh` — The Japanese cartridge (Nekketsu Koukou Dodgeball-bu), `build-jp/`

## Running

```bash
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" [--frames N] [--input schedule] [--shot-every N --screenshot shot.png] [--mem-frame N --mem-out mem.txt] [--miss-log seeds.txt] [--align 0-3] [--mods-root DIR] [--present-out FILE --present-every N --present-size WxH] [--ppu-overclock N] [--widescreen MODE] [--margin-sprites 0] [--cheat CODE] [--cheats FILE] [--no-cheats] [--demo-record NAME] [--demo-play FILE] [--demo-list] [--language japanese|english]
```

- **Two builds, two scripts.** The Japanese cartridge is a separate build with its own config and its own tree:
  ```bash
  ./build_and_run.sh            # USA:  roms/Super Dodge Ball (USA).nes, src/game.toml,  build-cycle/
  ./build_and_run_jp.sh         # Japan: roms/Nekketsu Koukou Dodgeball-bu (Japan).nes,
                                #         src/game.jp.toml, build-jp/
  ```
  Both source `tools/release/cartridge.sh`, which is the single source of truth for both cartridges' ROM, config and SHA-1 -- the release chain sources it too, so the two can never drift apart. The options below are identical on either build; the only difference is the ROM the launcher verifies and the cheat file it looks for.
- **Interactive**: bare run — window opens (`[game] name` is the title), keyboard/gamepad input works
- **Headless**: any of `--frames`/`--input`/`--screenshot` implies headless — no display needed
- **Deterministic**: always pass `--ram-init zeros` for comparable runs (default pattern RAM otherwise)
- **ROM** must be at `roms/Super Dodge Ball (USA).nes` (gitignored)
- **Snapshots**: `--frame-log-at mesen --frame-log frames.bin` writes per-frame CYCFRAME-v2 snapshots (CPU RAM, CIRAM, palette indices, OAM, picture indices) for the TAS diff
- **Mods**: the window picks them up via the launcher. Headless needs `--mods-root build-cycle/mods` explicitly, or mods stay off and the run is stock. **`--mods-root` is HEADLESS-ONLY: the windowed host has no such option and always reads the catalog beside the executable** (`build-cycle/mods/`, `cyc_sdl.c:202-205`), so a windowed run's aspect, camera and scanline count are whatever the **launcher** last wrote there. Pass them on the **command line** instead — our option handler runs after the mods activate, so a command-line value beats the launcher's. `tools/play_record.sh` does this and writes `run-args.txt` beside the capture; research §36.
- **PPU overclocking**: `--ppu-overclock <0..262>` (blank scanlines before NMI). Supported on our MMC1 cart by upstream (PR #66); the backend's refusal message is *"requires an MMC1 or MMC3 cartridge"*. Deliberately changes timing; 0 is stock. The mod's manifest feature does the same thing for the window.
- **Audio synthesis**: this game selects the engine's band-limited step synthesizer at power-on (patch 003); the engine default stays the legacy box average, so other games are byte-identical. `SDB_AUDIO_SYNTH=legacy` (or `boxcar`) selects the old path in the same binary for an A/B. The selection is applied at `cyc_audio_enable`, changes no guest state, and shares the console's analog output stage. `--wav-out` captures either. The new mode adds a fixed 32-output-sample lookahead (0.67 ms at 48 kHz) and makes a finite run end 31 samples shorter. Research §37, `tools/audio/`.
- **VSync**: the launcher's Graphics section (upstream, PR #67 — the row is present in the engine now). Off by default; persisted as `[Display] VSync` in `build-cycle/config.ini`. Presentation only — guest timing untouched. The startup line reads **`vsync available: disabled while fast-forwarding or uncapped`** (upstream applies it with `SDL_RenderSetVSync` at run time, not with a renderer flag, so it can be turned off again).
- **Widescreen**: `--widescreen stock|16:9|21:9|32:9|fit` (or the Mods screen). Widths come from the engine's `common/nes_video_geometry.h` — 426/560/854 — never hardcode them. Needs no patch.
- **Camera**: `--camera follow|locked` (or the feature's `camera` option; `SDB_CAMERA=locked` for the headless path). `follow` is stock. `locked` pins the canvas to the court (§28) and does nothing at stock width, where the compositor is never called. **The launcher's option wins whenever the widescreen feature is enabled** — same asymmetry as `--widescreen` itself.
- **Reveal follows widescreen.** The clipped-column reveal is on by default whenever widescreen is, on **every** path — `--widescreen`, the launcher, `--mods-root`. It used to be set only by `sdb_ws_enable` (the activation plugin), so a bare `--widescreen` presented an 8-column black gutter the launcher did not. One resolver, `sdb_ws_reveal_ask`, consulted by `sdb_ws_apply`, with the precedence **explicit `--overscan` → `SDB_OVERSCAN` → on**; stock width resolves to off. Both obvious shapes of the fix are wrong: stamping it from the `--widescreen` handler makes the flags order-dependent, and reading `SDB_OVERSCAN` in the plugin regresses the A/B on the CLI path (280 of 701 frames). It is **on under `camera = locked` too** — turning it off there is worse, see below. Research §28.
- **The 8-column band is the BLOCK's own PPUMASK-hidden native 0–7, and it is always `SDB_WS_CLIP` wide.** `sdb_ws_band_native(rx0)` returns how many native columns the stamp must not put back: all eight when the block is on the canvas, `rx0 + SDB_WS_CLIP` when it hangs off the left. Three things here each cost a bug. **(1) Never guard it on `rx0 >= SDB_WS_CLIP`** — that reads as "the hidden columns are off-canvas" under a locked camera and as "the block is centred" under a follow one; a guard built on it changed **650 of 701** follow frames. **(2) The band must take the same `sdb_ws_in_bounds` test as the margin**, even though it sits inside the native 256 where the test is deliberately skipped: canvas columns 0–7 are world 32–39 under `camera = locked` at *either* camera position, but the block only covers them when flush left, so without the test the same eight world columns read black on one side of a camera step and drew 745 nametable pixels on the other. **(3) Never turn the reveal off under a locked camera** — that drops the skip, the machine's PPUMASK backdrop goes back, and the band reappears as a hard 8-column bar that sweeps left and right with the camera. Gate: black count in columns 0–7 is 1912 on every frame of a 100-frame court-cam window, **0 transitions**. Research §28.
- **Cheats**: `--cheat AAAA:VV` arms one code now, repeatable, several joined with `;`. `--cheats FILE` loads a `.cht` (supersedes any `--cheat`); `--no-cheats` drops the set and restores every byte a freeze was holding. In the window, `Escape` → **Cheats** is a section with one toggle per entry, applied on the spot. **The menu pauses the game** (`cyc_sdl.c:1451`: a frame only runs when the menu is closed), so a toggle takes effect on the first frame after you close it — not while you sit in the menu. Rows are built once at `cyc_ui_menu_create()`, so cheats must be parsed before the menu is built; they are, at session start.
- **Language (JP cartridge only)**: `--language japanese|english`, or the launcher's **LOCALIZATION → Language** row, which hands the choice over as `SDB_LANGUAGE` and persists it as `[Display] Language` in `config.ini`. **The default is Japanese**, so a bare run of the JP build is the Japanese game; `--language english` (or `SDB_LANGUAGE=en`) patches the font and substitutes the strings. Precedence is CLI > launcher > default, the same asymmetry every other host option here has. `SDB_TRACE=1` prints `text: English patch applied (7872 bytes in 12 font halves, N strings)`, and a build tree with no `text/` beside the executable says so and leaves the strings Japanese. **The USA build ignores the option entirely** — it is already English.
- **Demo capture/replay**: `--demo-record NAME` starts recording from power-on (frame 0 anchor), `--demo-play FILE` loads and replays a `.sdbdemo` from the anchor state, `--demo-list` lists available captures and exits. In the window, `Escape` → **Replays** → **Browse Replays** opens an ImGui overlay browser (TCP `demo browse` does the same). `demo_start`/`demo_stop`/`demo_load`/`demo_pause`/`demo_resume`/`demo_stop_playback`/`demo_state` over TCP. The capture is a self-contained `.sdbdemo` (state + inputs + meta + mods/state.toml) — no screenshots, no trace, no build environment. **Not a replacement for `tools/play_record.sh`** — see plan.md item 26.
- **Picture filters**: `--crt 1` / `--upscaler epx|mmpx|xbr2|xbr3|off` / `--upscaler-scale 2|3|4` (or the Mods screen). Two packages, one feature each: `super-dodge-ball.crt` (RCRness's CRT/composite filter, **vendored** — PolyForm Noncommercial, the same licence as this project; NOTICE.md) and `super-dodge-ball.upscaler` (the pixel-art upscaler, whose `kind` option picks EPX — **ours**, from the published Scale3x/AdvMAME3x rule table, 3x only — MMPX — a **MIT** transcription of Morgan McGuire and Mara Gagiu's published C reference, 2x only — or xBR at level 2 or 3 — a CPU port of Hyllian's **MIT** shaders in `src/sdb_xbr.c`, which honours 2x/3x/4x. **Not xBRZ**, which is GPL everywhere and this project is PolyForm Noncommercial; xBR is the MIT original xBRZ derives from). **EPX and MMPX never invent a colour**; xBR blends. They run in the **last** stage of the present chain, after the diorama, and they **compose**: the scaler scales the picture and the CRT filter masks the result at 1:1, so the picture's size is the scaler's factor alone. **Both change the picture's size**, so the window's own scale must be **1** to match (the filter IS the scale) — the window's size follows the picture (`cyc_sdl.c: apply_settings`). **They are not free**: the CRT filter costs 10.3 ms/frame at the stock picture and 34 ms at 32:9, EPX 0.5 and 0.8, MMPX 1.0 and 1.4, xBR level 2 at 3x 6.7 and 11.0, level 3 at 3x 9.2 and 13.9 (2x and 4x in README.md's table); the window under Xvfb, 300 frames, no screenshots: 55.4 fps plain, 28.6 with the CRT filter, 39.5 with EPX. Both are off by default. Guest untouched: `--frame-log` byte-identical with either or both on.
- **Presentation**: `--present-out` saves what the *window* would show — the only path that exercises the character-flicker mod. `--screenshot`/`--frame-log` capture the machine's native frame and ignore it. `--present-every N` sets the **present** interval, not a screenshot interval: the compositor only runs on a presented frame, so `N > 1` skips it and every `drawn`/`composed` count drops accordingly. Measure at `N = 1` (see the stride warning under Known Issues). **The PNG's size is the window's output size, not the picture's** — a window the WM has constrained short (a played session produced 1905 captures at 426x239 for a 426x240 picture) is a capture, not a picture change: check whether the odd columns hold picture colours before believing a screen artefact. **A letterboxed window's outer columns are the window's black edge, not the picture**, so a 1-2px dark line at the extreme left or right of a capture is not something the player sees and is not a bug in the presentation. (`present_shot()` does `SDL_RenderReadPixels(NULL)`, which reads the viewport rather than the drawable, into a `malloc`'d buffer sized from `SDL_GetRendererOutputSize` — so on that geometry the unwritten columns are uninitialised heap. It is a real capture-path defect and it is upstream's; it changes no pixel anyone sees.)

## Releases

`tools/release/` builds and packages what the releases page publishes. The full recipe is in `tools/release/README.md`.

- **The archive carries no ROM; the BUILD needs one.** The build recompiles the cartridge's code, so the ROM is a build input; the published artifact has none, and the launcher asks the player for their own copy. **The release is built and published BY HAND, on the machine that owns the ROM** — `tools/release/release.sh`, one command (both cartridges by default; `--cartridge usa|jp` for one) — and **the ROM never leaves that machine**: not into the repository, not into a secret store, not onto a CI runner, not into an artifact. **There is no release workflow**, and the split-secrets route (one secret cannot hold this ROM: 349,548 bytes of base64 against a 48 KB cap) was built, tested and **deliberately not taken** — `docs/plan.md` item 21 says why. A rights holder's real objection is to a copy of the game travelling, and the project's whole posture is that less of it does.
- **The clean-tree rule belongs to PUBLISHING, not to building.** `tools/release/release.sh` records the tree's state when it starts and checks it again at the end: if the tree **changed** during the build, the artifacts are not what was built, and the run stops. If the tree is dirty at the start, the build is refused — unless `--allow-dirty` is passed, which builds anyway (for testing) and says loudly that the artifacts name a commit they do not match. **The publish step refuses a dirty tree whatever the preflight let through.** The reason: the build bakes the commit it came from into the binary (`NESRECOMP_BUILD_REVISION`) and prints it in the startup log, so an artifact built from a dirty tree names a commit that is not what you shipped.
- **The cartridge has FOUR identities and they had been conflated.** The file's SHA-1 `75dad8b4…` and CRC-32 `9400BA7F`; the **payload's** (after the 16-byte iNES header) CRC-32 `689971F9`, which is what the mod packages target; and the payload's SHA-256 `28ce7c33…`, which is what the launcher checks. The SHA-1 this project used to document — `42f954e9…` — **matches nothing** and was in a player-facing file; it is gone. The JP cartridge has its own four: file SHA-1 `a18badb09…`, file CRC-32 `FECA5C1A`, payload CRC-32 `62C67984`, payload SHA-256 `3aee07f3…`.
- **The cartridge identity lives in one file.** `tools/release/cartridge.sh` (`cartridge_spec <tag>`) is the single source of truth for both cartridges' ROM path, config, SHA-1, display name, tag and release slug. Every release script and `build_and_run_jp.sh` source it, so the ROM, config and SHA-1 can never drift apart. Archives are named by slug: USA is `super-dodge-ball-recomp-<v>-…`, JP is `nekketsu-koukou-dodgeball-bu-<v>-…`; tags are `v<v>` and `v<v>-jp`.
- **The engine writes BESIDE ITS EXECUTABLE** — `config.ini`, the mod catalog's `state.toml`, `rom.cfg` — resolved from `/proc/self/exe`. **A read-only payload therefore cannot start the game**: it exits 2 with *"mods: cannot write mod state"*. The AppImage and the Flatpak both run the game from a writable copy (`tools/release/appimage/AppRun.in`), and `test_appimage_layout.sh` asserts the run left a settings file and a mod state in a writable directory — the check the reference layout test omits.
- **Never ship `mods/state.toml`.** It is the player's (which features they have switched on). The packages ship; the state does not.
- **`tools/release/package.py` refuses** an archive holding a ROM or player data (`.nes`, `.fds`, `.qd`, `.sav`, `.srm`, `.state`, `.cycstate`, `rom.cfg`, `config.ini`, `keybinds.ini`, `state.toml`, `launcher-window.ini`). That guard is a hard failure, not a warning.
- **The version lives in `VERSION`** and is baked in through `NESRECOMP_GAME_VERSION`; `NESRECOMP_BUILD_REVISION` carries the git revision. Both appear in the startup log.
- **The shipped executable's name lives in `tools/release/exe.name`** and everything reads it — the build, the packager, the AppImage's payload and desktop entry, and the Flatpak manifest. **The CMake target stays `nes_game`**: that is the engine's convention, every recomp project has `build-cycle/nes_game`, and this project's own tools and gates point at it. `OUTPUT_NAME` renames the *file* (`SuperDodgeBallRecomp`), so the dev tree is untouched and the shipped artifact carries the project's name.
- **The Windows build is CROSS-COMPILED from Linux with mingw-w64, and that is the only Windows route.** `tools/release/build-mingw.sh` needs **no ROM secret at all** — which matters, because one GitHub Actions secret cannot hold this ROM (349,548 bytes of base64 against a 48 KB cap; `docs/plan.md` item 21). The cross build's five gates are in `tools/release/gate-mingw.sh`, and the fourth — the `--frame-log` over 3000 frames **byte-identical to the Linux build's 381,900,012 bytes** — is the one that says the cross build executes the same machine. The fifth checks that the **launcher window opens**, because that is a different code path (Direct2D, DirectWrite, OpenGL, SDL's window) that a headless run never touches. **There is no MSVC route**: it needed a Windows machine, nothing here could run it, and it could not be verified before it shipped. The cost is stated plainly — a mingw binary is not the artifact SMB and Zelda ship (different CRT, different `SDL2.dll`, different compiler).
- **Three traps in the Windows cross build, each of which reads like a broken build.** (1) **The engine's vendored MSVC SDL2 wins the `find_package(SDL2 CONFIG)` search on every platform** (its cmake dir is on `CMAKE_PREFIX_PATH`), so `-DSDL2_DIR` at the *mingw* package is not optional and the config it finds otherwise names an MSVC import library; `build-mingw.sh` checks the CMake cache took the mingw path and fails the build if it did not. (2) **Wine's `wine` wrapper prefers the 32-bit loader** and answers a 64-bit PE with *"Bad EXE format"*, which reads like a broken executable and is not; the 64-bit loader is `/usr/lib/wine/wine64` (the `wine64` package) and a prefix made by the 32-bit loader is refused by it. (3) **SDL's video driver is named for the target, not the display** — a Windows SDL2 has no `x11` driver, so the launcher gate must *unset* `SDL_VIDEODRIVER` rather than set it: `dummy` fails to create a window and `x11` says *"x11 not available"*. A fourth, less likely: a **posix-thread** mingw imports `libwinpthread-1.dll` and the ZIP would need one more file — Ubuntu's is the `win32` model, so it does not.
- **Name the platform's own SDL2** (`-DSDL2_DIR`). The engine vendors a **Windows x64** SDL2 and puts its cmake dir on `CMAKE_PREFIX_PATH`, where `find_package(SDL2 CONFIG)` finds it first — a Linux or macOS link against it fails.
- **The AppImage tooling is pinned to versioned releases with their SHA-256** (linuxdeploy 1-alpha-20251107-1, appimagetool 1.9.1). "Continuous" releases are rebuilt upstream and their checksums stop matching, which breaks a release build for a reason that has nothing to do with the game.
- **The launcher's hero art is OURS** (`docs/assets/boxart.tga` for USA, `docs/assets/boxart-jp.tga` for JP, both drawn by `tools/release/make_boxart.py`). The JP art uses Noto Sans CJK JP (selected automatically when the title contains CJK) and says `FAMICOM`, not `NES`, in the footer. Do not vendor the retail box cover: it carries the Nintendo Seal of Quality and the line *"Licensed by Nintendo for Play on The Nintendo Entertainment System"*, and this program is neither licensed nor endorsed by Nintendo. A player's own scan is used instead when `art/boxart.tga` exists (gitignored).

## Critical Rules

### Never do these without asking the user first:

1. Never install packages (apt, pip, snap, flatpak) without explicit approval
2. Never recreate `venv/`
3. Never run `sudo apt-get install` without asking
4. Never commit without asking — always present what changed first
5. Never remove pip packages without asking
6. Never download .deb files or extract packages without asking
7. Never modify generated C code in `generated/` directly — regenerate via NESRecomp
8. **Never run `git checkout HEAD -- <file>` or `git restore <file>` on modified files** — always back up to `/tmp/` first (e.g., `cp <file> /tmp/<file>.bak`)
9. **Never revert working changes without asking** — `git checkout`, `git restore`, and `git stash` all destroy uncommitted work
10. Never embed ROM-derived bytes in tracked source — no tile/CHR/nametable/attribute/palette arrays, no `.db` dumps, no multi-line disassembly excerpts. Addresses, sizes, and hashes are facts and fine; bulk bytes are not.

### System state:

- **MesenCE binary is prebuilt** at `external/mesence/Mesen` — no build needed. xvfb-run + isolated HOME with `settings.json` for headless `--testRunner`.
- **Available Python packages**: venv holds `nesasm` 0.0.8 only (pip broken — `pyproject.toml` entries like capstone/py65 never installed). System `python3` has Pillow + numpy.
- Build output is in `build-cycle/` (gitignored; windowed SDL build — the vendored SDL2 ships Windows libs only, so configure passes `-DSDL2_DIR=/usr/lib/x86_64-linux-gnu/cmake/SDL2`; see `build_and_run.sh`)
- ROM files are gitignored and must be placed in `roms/` manually
- **MesenCE is the oracle** for this project. Frame reference generation uses MesenCE binary directly with `--testRunner` mode and Lua API (`emu.getScreenBuffer()`). Co-simulation compares cycle-backend state (`--frame-log`) and screenshots against MesenCE references.

### Code and build constraints:

- `external/nesrecomp` is a git submodule — changes there need a separate `git commit`
- `external/mesence` is a git submodule — the MesenCE emulator source, requires .NET 10 SDK + SDL2 dev
- `external/recomp-ui` is a git submodule — never edit it in place, never commit in it. Build it from the pinned revision; do not mix headers across revisions (append-only ABI)
- Adding recomp-ui needs no SDL of its own (nesrecomp provides it) but does pull in OpenGL + Threads at configure time
- Generated C code (`generated/`) is gitignored — do not edit directly
- `make clean && USE_GCC=true make -j$(nproc)` builds the entire MesenCE with UI
- Use venv Python (`venv/bin/python3`) for nesasm work, system `python3` for Pillow/numpy scripts — never mix them up
- `src/` ships **config + our own C only** — `game.toml` and `sdb_host_extras.c`. No game bytes: the cycle project reads the user's ROM at configure time (identity-checked) and the binary takes the ROM path at launch. Hooks identify code by `crc32`, never by `bytes`. Precedents: `tools/rom_to_asm.py`, `tools/frame_gen/oracle_dump.lua`
- Debug byte dumps belong in `tmp/` (gitignored scratch), never in `src/`. Confirm offsets with `tools/dis65.py` plus a python byte-compare against the ROM before coding
- **Every screenshot/frame-dump run gets its own subfolder under `tmp/`** (`tmp/<what-it-is>/`), never the shared `tmp/` top level and never an existing investigation's folder. A per-frame `--present-out`/`--screenshot`/`--frame-log` run writes tens of thousands of files and gigabytes; loose in `tmp/` they are impossible to tell apart and impossible to delete selectively. Delete the folder when the investigation is over, and say what it was before you do
- `tmp/` is scratch, so **anything a reproduction depends on does not live there**: input schedules and vectors go in `tas/vectors/`, analysis scripts that back a research.md claim go in `tools/`
- **Never cite a `tmp/` capture as the source of a number in a tracked file.** A capture is scratch and gets deleted; the durable record is the figure, the vector that reproduces it (`tas/vectors/`) and the tool that derives it (`tools/`). Write "a played session, captured with `tools/play_record.sh`" and keep the number — naming the folder makes the claim unverifiable the moment the folder is gone, and the repo already carried dozens of them pointing at captures that no longer exist. Naming a `tmp/` path in a tracked file is fine when **a command in that same file creates it** (a recipe's own output directory, an `--out`/`--present-out`/`--frame-log` argument, a redirect); it is not fine when the path is the *evidence*.
- Pre-commit self-check: `git status --short` and `git ls-files | grep -Ei '\.(nes|png|ppm|bin)$'` must show no game-derived blobs; any new `static const uint8_t …[]` in `src/` needs ROM-provenance justification or gets rejected. Also `git grep -n 'tmp/[a-z0-9-]' -- '*.md'` — read every hit and confirm a command in the same file creates that folder
- Every third-party addition ships with provenance + license + posture, recorded at add time (never as later cleanup): who made it, under what license (or "no license file found"), and how redistribution is avoided — submodule pointer (own license, never vendored), gitignored + user-fetched (test ROMs, oracle binaries), or credited test fixture (vectors keep in-file + README author credit, link pages instead of re-hosting). Code/deps go in `NOTICE.md`; test data goes in the nearest README
- Installed packages (pip/apt) are not distributed — no attribution needed. Code you write from specs (parsers, harnesses) is yours. Data files you didn't create keep their credits intact — never strip author info
- **nesrecomp submodule tracks pristine `origin/master`** (currently `mstan/nesrecomp` @ `e8091c8` — the pin must stay fetchable upstream; never commit in the submodule). **The tree is expected to contain exactly the active patches and nothing else**: `setup.sh` applies `patches/*.patch` after every checkout, so `git -C external/nesrecomp status --short` must list only the files those patches touch. Dirt beyond them is yours. Any patch must be **strictly additive** and headed for an upstream PR — see `patches/README.md`. **When the pin moves, re-roll every patch against the new base and verify with plain `git apply`**: `setup.sh` treats a failed `git apply --check` as "already applied or conflicts" and **skips it silently**, so a patch that stopped applying is simply absent from the tree with nothing in the build log to say so. Verify by applying the whole set, in order, to a pristine `git archive <pin>` and diffing the result against the working tree.

## Known Issues (Current State)

### The build's "Preloading mod packages" step recreates `build-cycle/mods` and wipes the player state

**Every `cmake --build` re-copies the catalog beside the executable and the
catalog arrives without a `state.toml`** — the window's feature selection is
player state, not repo state, so a build leaves every feature off. Two runs
here read "mod hooks: … **0 handled**" with half the callback count and looked
like an engine regression before the catalog was compared. The build's own
output — no `state.toml` at all — IS the pristine all-off state; for any mod
run, restore your enabled state first by re-ticking the features in the
launcher (persisted there) or by writing a `state.toml` you keep yourself.
For the win-transition A/B specifically, the `sed` recipe in
`tas/vectors/sdb_win.input`'s header derives the run's config, and the
enabled catalog is re-tickable in the launcher.

### A tile index is only art together with its CHR bank

**Both mod sprite layers hold tile indices across frames** — the margin's
parts (parked objects survive long past the object) and the flicker mod's
published list (one build behind by construction) — and the mapper remaps CHR
under them: the game's boot churns banks every frame or two, and the win
transition flips at frame 1507 (research §40, which has the measured windows
and the numbers). Tile indices are stamped with a **CHR epoch**
(`sdb_chr_sample`, one fingerprint of 64 `cyc_render_chr` samples **per
frame, at frame begin**), and every consumer of a stored tile refuses a part
or entry whose epoch is not the current one: frame-begin retires stale parts
out of the margin store outright; `sdb_present_base` filters the published
list and, **when the whole list dies** (the guest re-emits everything on the
new bank), stands the mod's own layer down and presents the machine's picture
rather than punching the sprites out of it. One probe per frame — sampling at
capture and present time measured an epoch churn a frame (19 changes over a
600-frame sweep), because the mapper is mid-juggle mid-frame. The reset line
is `sdbE f= …` in the trace; exit summary totals refused entries and
withheld parts. The machine's own transient garble at a bank switch is
authentic guest behaviour and stays.

### A path with a space breaks an unquoted expansion — and this repository's own path has one

**The repository lives at `/home/alex/Documents/Super Dodgeball Recomp`.** Any
shell expansion of a path that is not quoted splits at that space, and the
first word becomes a command. The symptom is unmistakable once you have seen
it once: `/home/alex/Documents/Super: Is a directory`.

It bit `tools/release/appimage/build_appimage.sh`, where
`${LINUXDEPLOY}` held a path *and* an argument
(`linuxdeploy-x86_64.AppImage --appimage-extract-and-run`) and was used
unquoted. **It had worked for a long time** because the script was only ever
called with a *relative* build directory; the moment the release script
called it with an absolute one, it broke. A command that has only ever been
run one way is untested the other way.

Rules: quote every path expansion, and use an **array** when a variable
holds a program plus its arguments (`LINUXDEPLOY=(… --appimage-extract-and-run)`
— a string is split on whitespace, which a path cannot survive). The same
applies to `release.sh`'s `FLATPAK_BUILDER`. When a script is given an
absolute path for the first time, that is the moment to find this class of
bug — not the moment somebody else finds it.

### Windowed `--present-out` runs the game in slow motion — pin the capture resolution

**Measured, not inferred.** All figures are 600–900 windowed frames under Xvfb
with the same schedule; ideal is 60.0988 fps (29781 cycles/frame).

| config | fps |
|---|---|
| stock, nothing on | 55.6 |
| + widescreen + reveal + flicker, **no** `--present-out` | 54.5 |
| fullscreen, `WindowScale = 3` (1080p), `--present-every 4` | 41.5 |
| `WindowScale = 3` (1278×720), `--present-every 1` | 29.4 |
| `WindowScale = 2` (852×480), `--present-every 1` | 40.9 |
| **`WindowScale = 1` (426×240), `--present-every 1`** | **54.1** |

**The cost scales with the RENDERER's pixel count, not the file size.**
`present_shot()` (`cyc_sdl.c:1093`) does `SDL_RenderReadPixels` on
`SDL_GetRendererOutputSize`, so `WindowScale` upscaling costs frames and adds no
information — a 1080p PNG of a 426×240 picture is 14.87 MB of the same pixels
stretched. That is also why it *gets worse over a run*: the dirty-page writeback
queue fills.

**Not vsync** — identical with `VSync = 0` and `VSync = 1` (10.19 s vs 10.19 s per
600 frames). **Not fixable by compressing the PNG** — 32.0 fps compressed vs
24.0 stored at scale 3 stride 1, i.e. the readback dominates and the encode is
minor. Do not "fix" it in `cyc_png.c`: upstream `README.md:354` states *pure
C11 with no external dependencies*, and `cyc_png.c` hand-implements CRC-32 and
Adler-32 precisely because zlib is absent, so pulling zlib in contradicts a
documented policy.

Mechanism: the pacing loop's "fell behind, don't try to catch up" fallback
(`cyc_sdl.c:1540`) fires, so the run drops to ~2/3 speed **with the audio**,
because audio is generated per emulated frame. It is not a correctness problem —
the guest state is unaffected — but it makes the game unplayable and makes any
two runs incomparable on wall clock.

**Fix: pin the capture resolution**, by deriving a config rather than
hand-writing one:

```bash
sed -e 's/^WindowScale = .*/WindowScale = 1/' \
    -e 's/^Fullscreen = .*/Fullscreen = 0/' \
    -e 's/^VSync = .*/VSync = 0/' \
    build-cycle/config.ini > tmp/<name>/config.ini
# then pass --config tmp/<name>/config.ini
```

**Keep `Player1Source`.** Deriving from the real `config.ini` (rather than
writing a minimal one) is the point: player 1 is the **keyboard** and player 2 is
the controller (`cyc_bindings_default`, `cyc_input.c:30`), and a config that
loses that records the entire session on port 2 — verified, every press landing
on `2:` while the guest saw nothing.

**Widescreen is `--widescreen 16:9` and is independent of `WindowScale`.**
Scale 1 is still 16:9 at 426×240; the scale only decides how big the window is.

Use `tools/play_record.sh` (`SDB_SCALE`, `SDB_SHOT_EVERY`, `SDB_UNLIMITED`) rather
than assembling this by hand. Never pass `--present-out` at fullscreen scale.
`SDB_UNLIMITED=1` omits `--exit-after` and runs until the window is closed — for
when you do not know the frame count in advance.

**`--present-every` is NOT a screenshot-density knob — it throttles
*presenting*.** It decides how often the frame is presented at all, and the
compositor only runs when something presents. So a large stride skips the
compositor entirely: at `--present-every 200` over 1200 frames the compositor ran
~6 times and `margin sprites:` read **167 drawn** instead of 33885. Verified
2026-10-13. Consequences:

- **Every `drawn` / `margin sprites:` figure is stride-dependent and only
  comparable at stride 1.** One taken at another stride is not "different", it is
  meaningless — it reads as a real regression in the feature.
- **Never widen the stride to save disk or time while measuring anything.** Halve
  the frame count, or write the PNGs somewhere you can delete them.
- The table above lists `--present-every 4` next to `WindowScale` because both
  affect fps. They are not interchangeable: scale changes the **size** of each
  readback, stride changes **how many** there are, and only the first is a
  fidelity concern.
- This is also the second half of "the compositor only runs when something
  presents" further down — that note covers *not passing `--present-out` at all*,
  this one covers passing it at a stride that skips frames.

### Windowed and headless run different guest state — analyse captures in place

Two windowed runs of one schedule are **byte-identical** (same recorded vector,
same trace). A **headless replay of that recorded vector is not**: frames 0–3
match, then it diverges at **frame 4** (`sdbc` scroll 32 vs 256), ending on
different game state — 2666 vs 2121 off-edge captures, 32200 vs 15504 margin
sprites drawn, 769 vs 752 frames composed, seam diff 0 vs 2 px.

**Pacing cannot cause this.** A cycle model runs a fixed cycle count per frame
regardless of how fast the host loop spins, so host speed cannot change what the
guest computed; this is unaffected by the slowness above and is a separate
thing. It is also not the input: the recorded frames are exactly the frames the
schedule fired on, and the divergence starts four frames *before* the first
press. **Cause is unattributed** — do not guess.

Consequence for tooling: **analyse a windowed capture where it was made.**
`tools/widescreen/margin_track.py` reads `trace.log` directly and needs no
replay. `research.md` §22's "windowed == headless" claim was 5 sampled frames
at 256×240 with no mods and does not hold this far in; treat it as superseded.

**A replay is not merely unfaithful for the margin — it is confidently wrong
about it, which is worse.** A windowed replay of a *recorded* follow-camera
vector, comparing a good build against one that visibly doubles a running player,
reported **0 differing pixels over 1263 frames**. The played capture of the same
configuration differs on **267 frames / 243912 px**. A replay therefore cannot
decide whether a margin change is safe, and a green replay comparison is not
evidence of anything: the failure mode is a false pass on the exact thing under
test (research §30).

### A save state gets you back onto the same machine — and how long that holds is not a frame count

`tools/play_record.sh` writes a save state with every capture, and loading it puts
a headless replay **exactly** on the played run: CPU, RAM, PPU, picture and the
mods' records byte for byte (`tools/state/`, research §33). This is the way out of
the frame-4 divergence, and it is measured — with one number that must never be
quoted as a frame count:

| capture | anchor | guest drift at +3 | at +9 |
|---|---|---|---|
| `sdb_throw.input`, scripted | 605 | 0 bytes | **85 bytes** |
| a played session | 604 | 0 bytes | **0 bytes** |

**The drift onset is content-dependent.** Both are exact at the anchor and at +3;
at +9 one has drifted and the other has not. Any figure written down as "the
anchor holds N frames" is wrong, and the probe that would measure it cannot even
be taken that close (two states cost the window 3–6 frames each).

Ruled out by measurement, so nobody redoes them: **an index error** (both states
carry the frame in their own header at offset 28, and sliding ±10 frames puts the
minimum exactly on the frame the window reported — which is how `--save-state F-1`
was *confirmed* rather than assumed), **the APU** (~15–24 bytes differ from the
first frame after the anchor while every other chunk is identical there, and
`--wav-out` does not remove it), and **input timing** (both hosts latch input
before `cyc_session_frame_begin`). So this is a second *measurement* of the
divergence above, from a known-good starting point — **not an explanation of it**,
and not a licence to validate windowed features at a replay.

Two things it does not buy: everything **before** the anchor is still a different
run, and **our own mods put nothing in the save state** — `CycHostExtras` has no
savestate hook and `src/sdb_host_extras.c` registers none, so the flicker mod's
published sprite list arrives empty and rebuilds over the first frame or two.

### Three margin gates do not reproduce their own recorded baselines — believe a pre/post comparison instead

Found while gating the Bean Ball margin fix, and **none of it is caused by that
fix** — every one fails identically on the build before it. Plan item 19.

1. **"The machine's 256 columns must differ by 0 pixels" has never been true.**
   On the committed build, 400 frames of `sdb_sweep` at 16:9 with the reveal on:
   band 0-14 **13229 px**, right seam 248-255 **3338 px**, and **136 px inside
   the machine's own run on six frames of 400**. The first two are the feature
   working. **A gate that cannot pass cannot have been run.** Use
   `tools/widescreen/native_cols.py`: it reports the three regions separately
   and fails only on the third. **The number to carry across builds is 136 — it
   is 136 before and after the Bean Ball fix.**
2. **`dupes.py` fails on the committed build**: 574 stacked pairs on `sdb_sweep`,
   934 on `sdb_pan`, against `--max-stacked 500` and a baseline recorded below as
   37 follow / 367 locked. 0 same-row clusters and 0 drifting on both, so it is
   not the doubling artefact the tool exists for.
3. **`margin_track.py` does not reproduce either**: 20 anomalies on `sdb_sweep`
   and 12 on `sdb_pan`, where this file records "one `cshift` on the sweep … and
   none on the pan vector".

(2) and (3) are almost certainly the same root cause — **the baselines were taken
over a frame range nothing records**, and the documented command reproduces a
different one. Until they are re-established against a stated window, **neither
tool's verdict means anything**, and the honest way to gate a change here is a
**pre/post comparison of the same two builds**, which is what the Bean Ball fix
was gated with and which does not depend on a baseline at all.

### `--present-out` indexes one frame ahead of the trace — any tool pairing the two must handle it

Capture file `N` holds host frame `N+1`, so a frame's native block sits at
`x0[N-1]` or `x0[N]`. The first version of `native_cols.py` hedged by taking the
**union** of the two windows, which is wider than the block and reported 35
failures that were entirely band and seam — hedging an index this way makes a
tool stricter than the thing it measures, and the strictness lands in the wrong
place. It now takes the union **and** requires the narrow reading to be clean, so
being off by one cannot make it pass. The same care belongs in any tool that
pairs a capture with a trace line.

### The menu ghost — RESOLVED. The signal is "is anything on screen at all", not "did the screen change"

A menu screen's roster is retired by the game writing `y=$F0` over every OAM slot
and then emitting nothing. `s_build_count` is not reset per frame (the build spans
two), so the flicker mod repainted its frozen list for as long as the silence —
**90 frames** on a played level-1 session (captured with `tools/play_record.sh`),
the whole roster around a between-rounds menu. The margin repainted one of them too, from the display records it never
re-checks against OAM.

`src/sdb_host_extras.c:sdb_page_clear()` — all 64 OAM slots hidden means the
machine is painting nothing, so present nothing. Gates the flicker list, the
margin blit and the right-seam pass. Gates: the match is 262/262 frames
bit-identical to the pre-fix build; `hid == 64` with a list held happens once in
3000 frames on each of throw/sweep/idle/pan; margin withheld on a match is 0.
`SDB_TRACE=1` prints `sdbq f= n= ret= hid=` per frame.

**Traps, each of which cost a real bug or a false pass here.**

- **Read `cyc_render_oam()`, never `$0200`.** `$0200` is the DMA *source*, so it is
  a frame ahead of the presented picture: at throw-vector frames 45-50 it is
  all-$F0 while live OAM holds 21 visible sprites, and asking it blanked six frames
  of title screen at the start of every run.
- **Never make it per-entry, on the entry's own OAM slot.** That fires on slot 63
  alone for 107 frames of ordinary play — slot 63 is where the mod's own cursor pin
  parks the game, so the game's tail-hide lands on entries the mod must draw — and
  the picture is a character losing its legs. The global test reads 64 or it reads
  1..63; on the played level-1 session the only 64s are the 90 menu frames.
- **`--load-state` restarts `s_frame` at 0**, so `SDB_TRACE_CAPTURES=a-b` and
  `SDB_TRACE_JSON=a-b` are relative to the *loaded* frame, not the host frame
  number. Asking for 600-900 on a run loaded at 605 prints nothing and
  `margin_track.py` reports `no sdbw lines in that log`.
- **`--present-out` indexes one frame ahead of the trace's frame counter** — replay
  frame *f* is capture frame *f+1*. Both captures above were misread for several
  passes because of it.
- **Never run two `nes_game` against one mods dir**, not even two `--mods-root`
  copies of the same catalog state. Four concurrent gate runs left
  one capture's `mods/state.toml` with all three features `enabled = false` and the
  next replay ran stock — a different guest, so the diff reported 77 frames
  "changed" that had not. Copy the catalog per run.

### A played session is the only way to find the band bugs — `--record-input`

`nes_game --record-input FILE` records the live controller to an `--input` vector
as you play, via `CycHostExtras::input` ("final NES controller bytes, after host
mapping and before latching"). Both host loops call it immediately before
`cyc_session_frame_begin()` (`cyc_sdl.c:1470`, `cyc_host.c:1602`), so `s_frame`
there is the index of the frame about to run — exactly what `input_tick()` matches
steps against. It writes the plain `--input` schedule format, not a new one.
`tools/play_record.sh <name> [frames]` wraps it with `SDB_TRACE=1`,
per-frame screenshots, and a save state (`tools/state/`), so the session can be
replayed rather than merely re-executed.

**The demo system is the built-in alternative** (`--demo-record`/`--demo-play`,
TCP `demo_start`/`demo_stop`/`demo_load`, or `Escape` → **Replays** →
**Browse Replays**). It records to a self-contained `.sdbdemo` (state + inputs +
meta + mods/state.toml) with no screenshots, no trace, and no build environment.
It is not a replacement for `play_record.sh` — see plan.md item 26.

**Do not hand-write a court or margin repro vector.** Three have been tried here
and all three were wrong for reasons unreadable in the code: the input window
opens at frame 594 and presses before it are silently dropped; a margin boundary
artifact needs the camera to pan the *whole width*; and the Bean Ball list
degeneration needs the player to *run*, not stand still. None is expressible as a
schedule someone typed. The seventh margin-sprite bug (research §26, the ghost in
the band) survived the sweep, pan, idle and throw vectors and was found by a
played session in about a minute.

**Two windowed runs of one schedule are byte-identical** (same vector, same
trace), which is what makes a played session reproducible. A *headless* replay of
that vector is **not** — see the windowed/headless section above. So replay in a
window (`--virtual-pad` over a converted vector) and never headless.

`Player1Source` is the keyboard for player 1 and the controller for player 2, so
a `--virtual-pad` replay needs `Player1Source = 2` in the config or the guest
never sees the input and the run sits at the title screen — which looks exactly
like "the feature does nothing".

**Upstream changed the arrangement (PR #70).** A keyboard player 1 now *also*
reads the first controller that no player has named, and the next controller
goes to player 2; a controller a player names in the launcher is still claimed
first. So a plugged-in pad now feeds **player 1** as well as the keyboard,
where it used to be player 2 only. Headless runs are unaffected (no pads),
but a **played** session on a machine with a pad attached is a different
machine from one without — and the guest sees pad input it did not see before.
`Player1Source = 2` in a replay config still means "player 1 is the pad", and
that still works.

### Four facts about the margin seam that cost a rebuild each (research §29)

- **The compositor cannot paint inside the native 256 — `sdb_present` undoes it.**
  `sdb_present` stamps `s_picture` over `[native_x0+keep, native_x0+256)` *after*
  `cyc_render_present` has run the compositor. Anything the compositor drew there
  is discarded. Never fix a seam there; fix it in `sdb_ws_margin_pass`, which runs
  after the stamp. Three compositor-side fixes measured **0 differing pixels over
  890 frames** before that was found.
- **OAM is not where sprites are painted.** `cyc_render_sprites` takes a
  `CycSpritePlaceFn` `place` callback and the flicker mod moves sprites onto their
  published list's positions. Build any "did the machine paint this" map from the
  **rendered frame** against `s_ws_native_bg`, never from OAM — an OAM map marks
  columns owned that the machine left as background, which is the wrong way round.
- **The PPU clips at column 255 and does not wrap.** `visible = max(0, 256 - X)`
  and **X=248 is fully visible**; clipping starts at 249. The game's cull admits
  OAM X 0..251, so on a wide canvas a sprite starting at 249/250/251 loses 7/6/5
  columns *in the middle of the court*. The "X ≥ 252 is not displayed" folklore is
  one ambiguous sentence on the NESdev PPU_OAM page and is wrong.
- **Never read `cyc_render_line_scroll_x` at capture time to mirror the draw
  site's test.** It is a different value at a different moment. Doing so costs a
  left-margin player 82 of 149 ink pixels at frame 817, on lag-zero frames too.
  And never widen the capture either: 12 wrong frames against 2, because the
  margin's copy and the machine's sit a column apart and ownership reads those
  columns unowned.

### A margin part is identified by `(column, row)`, and a running player drifts in ROW (research §30)

- **Never tune a column threshold against an object whose row drifts.** `SDB_PART_TTL` and `SDB_PART_NEAR` each fixed the seam and each doubled a *running* player: a running player's animation moves the part's ROW between builds, so the replacement cannot match the part it replaces, appends instead, and the old part survives the expiry. Object 11 (player 1) goes 8 → 17 → 24 parts and pins at `SDB_MARGIN_PARTS`, with `backstop` firing — parts refused, not merely misplaced.
- **"The game's parts are exactly 8 apart" is a COLUMN fact, not a part identity.** 15717 same-row pairs and a single histogram bucket. It bounds a column match window and says nothing about rows. Carrying it one step further is what produced a 1-pixel version and a 7-pixel version that both looked right and both shipped the same bug.
- **The per-object part count is the instrument that works.** 8 is a character; 24 is a slot that filled up. Check it against the game's own count on every run — `peak`, `drawn` and `backstop` were all plausible while the doubling was on screen.
- **A part is owed only where the machine COULD have painted and did not.** `sdb_ws_build_owner` marks native columns `0-7` free *unconditionally* (`x < SDB_WS_CLIP ||`), because PPUMASK clips them and the machine can never paint there. Testing them says every band part is owed on every frame, so a retained band part never retires: measured, f=817's left-margin player goes 149 → 244 ink pixels and f=813 picks up 295 of pure stale copy.
- **Retire a part only when the OBJECT was itself captured this build.** The game's display list does not contain most off-screen objects (§26), so retiring on age rather than on the object's activity empties exactly the sprites the margin exists to draw.
- **Carrying the previous build and not carrying it trade places exactly** (research §30): v1 gets obj 3's nine frames clean on the locked capture and 6 drifting clusters on the follow one, v2 the reverse, same code. So "still owed" and "superseded" are not separable by age, column, row, or the ownership map. Do not reach for a fifth threshold; the discriminator has to come from outside the capture.
- **A margin part is identified by the game's own sprite index, `$4D`, not by its position.** `(dx, row)` is arithmetic we perform and is not an identity: the offset drifts (the record anchor and the emitter sample different frames — one running player's part offset measured −59 → −67 over four frames) and a running player's animation moves the ROW every build, so a re-emission never matched what it replaced and both survived. `$4D` runs 0..7 per object per list and is stable across movement, animation and camera; at f=808 the game's own cull splits it, `$4D` 1,3,5,7 to the margin and 0,2,4,6 to the machine, which is the handover itself (research §31).
- **`$4D` does NOT index at the solo emitters.** It holds a constant across `$8302` (measured `$4D=8`), so keying on it there puts every solo sprite of an object in one slot. The strip walk keys on `$4D`; the solo emitters keep `(dx, row)` and the boundary wipe. Check that before using it, not after.
- **Take the game's fresh geometry on EVERY emission, including the ones it does not cull.** The claiming branch used to keep only the claim and discard the position, so the carried part stayed stale in both column and row and every question asked of it was asked in the wrong place — f=813, a player drawn as a 131 px sliver.
- **Retire a part only when the machine owns ALL of it.** Three kinds of column are never owned and each one, if treated as owned, retires a part that is still owed: `0..7` (PPUMASK clips them and `sdb_ws_build_owner` marks them free unconditionally — cost f=817, a left-margin character losing two body rows), `256+` (the machine's buffer ends at 255 — cost f=712/f=716, object 3 losing the parts at c=257 and c=256), and any in-block column left as background.
- **The left and right margins are NOT mirrors.** The right seam needs a pass because the machine's 256-wide buffer *clips* a sprite at 255 and the columns it loses are ones it HAD. On the left PPUMASK clips 0–7 so the machine delivers none of them and `completes` is already their renderer — there was nothing to port. The game's cull boundary is tighter than the PPU's clip on the left and looser on the right.
- **`SDB_TRACE_CAPTURES` NARROWS a trace, it does not START one.** It is gated behind `SDB_TRACE=1` (the `SDB_CAP_TRACE` macro). Read as an enabler it printed `sdbw f=478 x0=158: n=0` and `oam-band:` twice a frame for a whole session on a plain `./build_and_run.sh` — twice, because an exported shell variable outlives the capture and nothing objected. `tools/play_record.sh` passes it INLINE for its own run via `SDB_CAPTURES` for the same reason.
- **`NESRECOMP_NO_LAUNCHER=1` does not apply `[feature.values]`.** The launcher is what applies them, so `aspect` and `camera` must be passed as CLI flags. A `state.toml` reading `camera = "follow"` was silently ignored and the trace reported `camera locked`. **The same asymmetry runs the other way: `build-cycle/mods/state.toml` carries `camera = "locked"`, so a "follow" gate run without editing the catalog runs LOCKED and passes for the wrong reason.** Derive a catalog per run.
- **The game's camera clamp is on the TARGET, and it is one-sided.** `$A6AF: LDA #$28 / CMP $61 / BCC` skips the store when `$61` is already below 40, so `$C3` receives a lower value verbatim. Measured `$C3` range over 3457 in-match samples is **[32, 216]**, not the nominal `[40, 224]`; a leftward throw holds 32 for 32 frames. Any test, bound or clamp written against `[40, 224]` as a hard limit is wrong on the left, and the failure is silent because the guest is fine — it is our presentation that stands down and re-centres.
- **`bounds_gate.py` cannot be run under `--camera locked`.** It derives world columns from the presented scroll, which is exactly what the anchor changes. It reports ~9400 px of violation on **769 of 769** frames on builds both before and after the anchor fix, so its locked-mode failure is pre-existing and not a regression. Run it in follow mode, where its docstring puts it.
- **`--camera locked` does not beat `state.toml`** — see the launcher trap above. Every locked-mode gate needs `--mods-root` pointed at a catalog whose `camera` is what the gate is about.

### A stale sprite in the margin: the guest's own state byte says so, and the margin was not listening

**Found 2026-10-22** on a played capture (research §36): the margin drew a ball the guest had retired, for 289 frames, and drew a second copy of a sprite the machine was already holding, seven columns away.

- **The guest distinguishes the two cases and the margin was ignoring it.** The display record's byte 0 is the state byte `$43`, and `($43 & $70) == $20` is §2.1's cull gate — the game's own "I am not showing this". There are two kinds: the **blink** (one object at a time, the bit in runs of exactly FOUR frames, 4-in-9, measured) and the **retirement** (the same bit held for hundreds of frames: the ball, 517 frames). The margin's identity test masks `$70` out — correctly, the bits flip while the object is the same object — so it never saw the difference. **The two are separated by the SILENCE, not by the bit**: a hidden object the game is still emitting is the blink, a hidden object the game stopped emitting is retired. `SDB_MARGIN_HIDDEN_STALE` is that rule.
- **Ask the machine's questions in the machine's columns.** The ownership map is the machine's SCREEN, so "did the machine paint this sprite?" must be asked at the OAM column the game wrote (`SdbMargin.oam_x`), not at the margin's placement. The margin's placement is the part's world position through the frame's scroll, and the two differ by one camera step whenever the camera has stepped since the emission — research §35's open class. Asked at the wrong column, the test reads "free" for a sprite the machine is holding, and the margin keeps and draws a second copy of it.
- **THE PRUNE MUST RUN WHEN THE GAME CLAIMS A PART.** It only ran when the object's BUILD changed, and the build changes in the *culled* path and in nobody else — so a part the game took over was never tested against the machine's picture at all. **A fix to the test is inert without this**: the two changes are one fix, and the audit on the four vectors is what says so (12/8/4/1 anomalies → 0/4/0/0).
- **A correction that is per PART is a collapse.** Drawing a band part at the machine's column instead of the margin's fixes the visible half-ball and **splits the character**: its two halves then sit on two bases, one pixel apart — the same collapse research §30 measured, in the same shape. **Per OBJECT, never per part.**
- **It is not the ball.** Over one capture there were **205 visible silences** across all thirteen objects (the roster going quiet at the round transitions, and the ball's own dead periods). The ball is the most conspicuous of the family.
- **The per-object 240 stand-down was wrong — the non-hidden gate is GLOBAL silence.** An idle court object the game parked off its display list had its own 240 elapse and the margin emptied over a live match (the "662-704" vanish, frame for frame). At the between-rounds screens the court emitters keep firing through the roster, so `seen` refreshed itself and the old gate never fired there anyway. The gate is now: hidden → 16 frames (SDB_MARGIN_HIDDEN_STALE, unchanged); otherwise stand down only when **no** object (`s_margin_last_cap`) was captured within `SDB_MARGIN_STALE`. **Guard the stamp like `seen`** — out-of-range `cur_obj` (the cursor pin) must not keep a menu alive.
- **An in-cull `$8302` solo capture must touch the store.** The solo emitters were handled only on the culled side, so a visible solo never refreshed, claimed or dropped anything — the old flight's shadow stayed on screen for 130+ frames past the handover. `$4D` is a constant at this site, so the claim is keyed by proximity: |Δdx| ≤ 16 / |Δrow| ≤ 2 against the stored unkeyed part (two solos per object exist — the damage-digit pair, 8 apart — so the window must beat 8), **claim and refresh the close one, drop every other unkeyed part**. In a 3727-frame replay it fired twice and both stores were fossils.
- **An unconfirmed claim dies: `SDB_MARGIN_CLAIM_STALE` (16 prune passes).** A claimed part the map never confirms (the guest's 64-sprite budget truncating the emission, or a retired pose) is its only copy, kept forever at a spot the record has left — measured, objects 2/4/5/7 held matches with `reason=2` for 430+ consecutive passes. Sixteen passes is far past the machine's own catch-up (one to two presents) and shorter than any visible blip.
- **A sprite is placed from the camera's scroll, never its own row's scroll.** Rows 0-47 hold scroll 0 (the game's own mid-frame split) while the machine still places sprites at OAM X — a part inside the band landed the whole camera-width right of the machine's copy (`sx = oam_x + 92` at camera 92). Margin sprite placement reads a fixed court row (`SDB_MARGIN_SCROLL_ROW` = 160); for rows ≥ 48 it is the same value as before.
- **`SDB_TRACE_PARTS=1` is the per-part instrument for this section.** Alongside the usual lines it prints: a per-object bookkeeping header `[oNb p c s]`, one part token `{k own w i x d}` per part = (keyed, machine-owns, OAM X, strip id, stored dx, record anchor — 7 specs read 6 args, so the printed `r` value garbage); `sdbg f= cam= sc0= sc160=` (camera + scroll at rows 0/160); `sdbm` lines for every claim (`$4D=N MATCH/MISS`) and solo sweep; `sdpw f= obj= partN idI t owed reason col prow mx use` once per part per prune pass, where `reason` 0/1/2 = below band / beyond 255 / owner 0xFF and `use` = own flag. Same class of trap as `sdbg`'s cousins: `sdbg` lines **glue inside the `sdbw` prefix**, so an instrumented trace does not parse with `margin_track.py` — for machine reading use `SDB_TRACE_JSON`, which cannot care where a closer was printed.
- **What is still open** — two things, both with established directions, neither measured to a threshold: the §35 camera-lag term (per OBJECT, see the per-part collapse above), and an object the game truly stopped emitting with its record still standing (rule 1 now keeps it *drawn* by design — the record is the authority; what would retire it is §26's per-object threshold, which needs its own warm-up rule and measurement).

### The margin's capture is ONE FRAME AHEAD of the picture — the delay is the fix, not a band-aid

**Found 2026-10-26** on a played session (4125 frames, 16:9, follow camera, all three mods). Four separate symptoms, two causes.

- **THE GAME BUILDS ITS SPRITE LIST DURING FRAME N AND THE PPU RENDERS IT IN FRAME N+1.** So the capture at frame N describes frame N+1's picture, while the picture being presented at frame N was rendered from the list built a frame earlier. **The margin painted the next frame's list into this frame's picture.** The margin's copy of a sprite and the machine's copy of it were a frame apart, and a camera step apart in columns — which is the whole of research §35's "camera-lag term", and it was never a camera problem.
- **The symptom is a DOUBLED character.** At frame 453 the game re-emitted object 1 with a new pose and the margin drew it at once, while the machine still had the old pose in OAM. The margin's copy of the same column landed 3-4 columns from the machine's, so the upper-left and lower-left characters were drawn twice, in two poses, for one frame.
- **And it is a MISSING BODY PART.** The prune asks "did the machine paint this sprite?" at the part's own OAM column — but the part's OAM column was the NEXT frame's (12) while the machine's column was this frame's (5). Columns 12-19 were painted, by the machine's *other* sprites, so the margin retired its copy of a part the machine was NOT holding, and the band columns it was the only renderer of went blank. Frame 589, and again at 593 and 621.
- **THE FIX IS TO PAINT THE PREVIOUS FRAME'S LIST.** Every part keeps its previous frame's values (`SdbMargin`'s `p_*` fields) and the draw sites paint those (`sdb_margin_prev`). That is the same one-frame delay the character-flicker mod already uses for its published list ("present the last complete list only on the first capture frame"), and it makes the margin's copy and the machine's copy land on the same columns. **A part the game has only just started emitting has no previous value and is not painted** — the picture has no such sprite in it.
- **THE DEPTH ORDER IS BY SCREEN ROW: TOP TO BOTTOM.** The court is drawn in perspective, so the character further UP the screen is the one BEHIND and the one further down is in front. The margin paints into a canvas where the last one painted is on top, so it paints the objects from the top of the screen to the bottom and the lowest one wins. **Measured on the same played session, frames 1756-1775:** the green character's green pixels in the band region hold at 105 from 1758 to 1773 and drop only at 1774, when the character actually leaves; the slot order had them fall from 106 to 56 at frame 1762 -- the flip -- and stay there, which is the character that is supposed to be behind going in front.
- **The order the objects are VISITED in, or EMITTED in, is NOT the depth order.** The game's display list is sorted by its own key (the team/id byte), not by the row, and the two overlapping characters come out the other way round. The display list at `$067C` cannot be read for it either: it is rebuilt every frame and by the time the compositor runs it holds only the last frame's additions -- measured at frames 1761-1763 of the same session it read "0 1" and "0 1 5" against a picture the OAM shows twenty-odd sprites for. **The OAM is not the answer either** for the objects the machine is not drawing at all: an object the game culled has no slot, and two of those overlapping in the right margin come out in an arbitrary order (measured at frame 1770, where the far-right pair swaps). The game's **emission** order is the tie-break for two characters standing on the same row.
- **An object the game did not emit must not be sorted as if it were.** A first version of the row sort kept only the objects the game emitted and put the rest last -- and "last" means IN FRONT, so a character the game had not emitted that frame was drawn over the ones it had, and the layering flickered. Every object with parts goes in the sort; the emission order only breaks the ties.
- **THE GREEN-PIXEL COUNT IS A POSITION MEASURE, NOT A LAYERING ONE.** It was read as the latter for a while, and it made the margin's order look right when it was wrong: the green character's torso tile moves off the machine's left edge as the camera pans, so the count falls with the position, not with the layering. The layering is read on the machine's own picture (the same run with `--margin-sprites 0`) and on the frames where both characters are still inside it.
- **The margin's retirement rule measured the SILENCE, not the HIDE.** `hidden && (frame - seen > 16)` conflates "the game has been hiding this" with "the game has not emitted this", and the second says nothing about the first: object 5 was emitted at 609 and not again until 697, and the game hid it only on 695-698, a four-frame blink — so the margin retired a live character for two frames, 85 times over 2000 frames. **The length of the CURRENT hide is the measure** (`sdb_margin_hidden_runs`), and a four-frame blink is never a retirement.

### A windowed capture's file number is one frame out from a headless one

**The capture file number and the trace's `sdbw` frame number are the SAME number on a WINDOWED capture**, measured four ways (research §36): the pillarbox transitions at files 185/190, 218/226, 960/968, and the ball's presence at 1172/1173. The **headless** host is one different — there file N is the trace's `sdbw` N+1, which is the convention AGENTS.md's index note and `anchor_gate.py` (`FILE_OFFSET = -1`) document, and the one every gate that pairs files with records is run against. **So a windowed capture and a headless replay of the same vector disagree by one frame when a tool pairs a picture with a trace line.** The tools that do it take the union of the two candidate windows; do not narrow that to one.

### Three instrumentation bugs that all made a gate silently blind

- **The `sdbw` trace line had no newline before `sdbm`.** The per-sprite entries
  were glued onto the summary line, so `margin_track.py`'s regex matched nothing
  and it reported `no sdbw lines in that log` on exactly the runs where
  `SDB_TRACE_CAPTURES` was turned on to run it. The `n=` closer was moved first.
- **That fix then hit the mirror-image failure.** The same commit also added the
  `oam-band:` line, which ends with its own `\n` — so the closer moved above the
  entries and *below* that block landed on a line of its own. `margin_track.py`
  wants `… n=NN` at the end of the `sdbw` line, so **0 of 701** lines matched and
  gate 3 was inoperable: a healthy run reported "no sdbw lines in that log". The
  closer now prints *before* the `oam-band:` block. Two fixes, each undoing part
  of the other; the order of the two blocks is the whole thing.
- **`margin_track.py`'s `part` check only fires for wholly off-screen objects.**
  An object straddling the band at screen column 5 holding 2 parts instead of 8
  passes clean. That is how the ghost survived an otherwise-green audit.

**Check the gate can run before believing it is green.** Two of these produced a
clean-looking pass over zero examined frames. `python3 tools/widescreen/margin_track.py
LOG --records REC` should print a per-object table; "no sdbw lines in that log"
is a broken instrument, not a clean picture. `SDB_TRACE_JSON` + `json_trace.py`
exists for the same reason — one JSON object per line, parsed with `json.loads`,
which cannot care where a closer was printed.

### Bean Ball: the margin captured the characters and threw them away — RESOLVED

Game mode "bean ball", where the whole map is playable left to right. From a
played capture: everything correct to frame 829, then sprites progressively
occluded one at a time — the upper-right one first, fully covered by 838, two
more at 866, then the left of the screen, one fully covered at 883, the last
non-player sprite at 906. **The order is the player's, so it differs between
playthroughs; no frame number here is a target.**

**It was never the flicker mod.** `SDB_TRACE_JSON`'s `oamn` (live OAM) against
`pub` (the mod's published list) settles the question item 14 was shelved on: on
**all 35 build frames `oamn − pub == 1`, exactly**, and stock emits *fewer*
sprites than the mod config on 33 of 140 frames — never more. The game stops
emitting a character at native column ≈250 (parts 8 → 4 → 1 → 0), which is its
own off-screen cull, and **stock does the same**. The bug is that at 16:9 locked
the canvas shows world `[32,457)` with the block at canvas column 8, so native
column 250 is canvas column 258 with **167 columns of court to its right** —
off the machine's screen, well inside the canvas, which is what the margin is for.

**The margin held every one of them and then discarded them.** Record byte 0 is
the object's **state byte `$43`**, all three draw sites led their identity test
with `if (!cyc_mod_peek(rec)) continue`, and **the game parks an object at `$00`
while still emitting it**. Measured: **216 of 252 capture events saw byte 0 ==
`$00`, 155 of those objects were holding parts**, the margin **held 4570 parts
over 141 frames and drew 719**, and `sdbR` never fired — the identity was stable
and the parts were dropped anyway at presentation. One predicate now
(`sdb_margin_live()`), shared by all three sites; `drawn` 880 → 3775, `peak`
9 → 42, `captured`/`off-edge` identical at 917. Research §34, plan item 14.

**Two lessons, both already paid for elsewhere in this file.** The `SDB_TRACE_JSON`
reporter was a *fourth* copy of that rule and stricter than the draw sites, so it
called six of seven live objects dead and made the margin look switched off when
it was merely blind — the same failure as the missing newline and the misplaced
closer, so **one predicate, called from every copy site, including the reporter**.
And **this bug was invisible to every existing gate because it is inert on the
stadium course**: the four vectors move `drawn` by −16/+44/+96/−105 over 3000
frames. Only a course where the game parks objects at state 0 exposes it.

### Court input timings, measured — and input aimed earlier is silently dropped

Three separate repro attempts on the widescreen margin and the judder failed
because of these, so they are recorded rather than re-measured:

- **412** — the court appears (camera 128 shows up, the display records at `$0618`
  start populating at 421).
- **594** — the input window opens. Direction presses before this are **dropped**,
  not queued: pulsing LEFT from frame 380 leaves the camera at 128 until 594 and
  it only then steps 128, 121, 115, 108, 102, 95, 89. A vector that aims a
  repro at frame 500 appears to do nothing at all.
- **617** — a single left tap starts a run.

`tas/vectors/sdb_bar.input` is the vector built on them. Anything aimed at a
court input must start after 594.

### Sprite judder while the camera pans — RESOLVED, and it is the game's

Visible in the **stock** picture with no mods: a player holds still for several
frames then jumps, and the jump is not the same size as the court's, so he
detaches from the floor and snaps back. The sprite steps and the camera steps
**2 frames apart**, both in 6-7 px increments.

**Measured against the oracle 2026-10-13: MesenCE does exactly the same thing,
so this is the game's own cadence and nothing here is broken.** Metric:
`world_x = OAM X + $C3/$C4` for the player sprite (OAM y=143, tile `$20`) — the
player walks left one step while the camera walks right one step, so same-frame
would cancel. Cycle: camera 601/608/615/622, sprite 603/610/617/624, N = 2 four
times. MesenCE: camera 603/610/617, sprite 605/612, N = 2 twice. Same base (207),
same blip. Full write-up in research.md §27; `python3 tools/tas/judder.py RUN`
re-derives it in one command. plan.md item 12.

**Nothing to fix, and specifically not upstream** — a second independent
emulator reproducing it is the proof. **And never in a mod**: it is in the
machine's own 256-column picture, which the compositor must reproduce faithfully,
and smoothing it would break the 0-pixel gate.

**One correction to the section below.** The mid-frame scroll split ruled out
below was ruled out by sampling `cyc_render_line_scroll_x` at rows 60-239, every
one of which is in the lower band; rows 0, 46 and 47 read **0** while row 160
reads the camera. The split is real, it is at row 48, and the engine reports it per
row — the `sdbc` trace's `band=` field measures it every frame (`band=48-239` on a
match) so no row constant is needed. The staircase itself is also confirmed
independently: 6-7 columns every four frames, never a value in between, unchanged
with PPU overclock at +262.

Two traps that cost the time, both in §27: the TAS harness had **never** been
logging scroll (five `mesen_tas.lua` state columns are `null` — the keys are
namespaced, `ppu.xScroll`, which is what research §16 warns about), and with the
key fixed **`ppu.xScroll` is still not the court's scroll** (it reads 0-7 through
the whole pan). Do not measure this by correlating pictures either — a column-SAD
over the flat court locks onto the wrong feature.

### Model Notes (cycle backend behavior, verified)

- Sprite palette entry-0 bytes (`$3F10/$3F14/$3F18/$3F1C`) read stale power-on bytes in snapshots — hardware mirrors them to the backdrop `$3F00`. Masked in the TAS diff; rendering unaffected. Upstream-noted, not ours to fix.
- Uninitialized CIRAM differs at power-on (`--ram-init` covers CPU RAM only); the game fills nametables within frames. Boot-frame diffs are init modeling, not divergence.
- **The native share over a MATCH is 99.8%** (idle/throw/sweep/pan all 99.8% over 3000 frames; 0.0% interpreted from ROM, 0.1–0.2% from RAM — the game's own routines executing from RAM, which no compiled view covers). It was ~55% before `src/cycle_seeds.txt` grew its coverage list, and the 74% the old baseline records is a ~600-frame window, mostly title and team-select (a 120-frame boot run reads 91%). The counter increments only when the interpreter executes an instruction, so the share counts *code*, not data reads. **It costs no measurable speed**: 3000 frames take 11.5s at 55% native and 11.7s at 99.8% (the PPU's per-scanline work dominates the CPU dispatch). The native share is informational, never a gate.
- **The interpreted path and the native path produce IDENTICAL guest state — measured, not assumed.** Building with the `--miss-log` addresses fed back as seeds (14,087 of them, 99.8% native) and comparing `--frame-log` over 3000 frames on four vectors: **byte-identical, 381,900,012 bytes each** (CPU RAM, OAM, CIRAM, palette, picture), and the total cycle count is identical to the digit. The engine's design says so — the interpreter is the same instruction templates with operands read at run time, and the cycle model is cycle-accurate either way. The same holds with the three mods enabled: identical logs, and both builds report 107,417 hook callbacks and 157 handled.
- **The one real hazard of interpretation is a mod hook in interpreted code: it compiles, binds and never fires** (`hook_site_here()`: `if (!s_hook_cfg || INTERP(e)) return false`). **All twelve of our sites are native** (checked against the miss log), and with the three features enabled both builds report **107,417 callbacks and 157 handled** — identical. The *content-mismatch* count does differ between builds (2109 at 55% native, 1 at 99.8%): a site is entered whenever the PC hits the address in **any** MMC1 bank and `holds()` then rejects on the bytes in the mapped bank. Benign by design, but the number is build-dependent, so never make a gate of it.
- Unseeded runs execute partly on the cycle interpreter (still bit-exact, slower). `--miss-log` seed lines feed future `cycle_seed_file` runs; native share is informational, never a gate. **The shipped tree is seeded**: `src/cycle_seeds.txt` carries the coverage list, so a release build is 99.8% native and the build tree and the shipped binary execute the same code.
- Boot staging order differs from Mesen (backdrop-green vs stripped title at file 0); content converges from file 1. Same-index comparison stands — no offset search.
- **Never publish the generated C.** The translation's source form (`game_cyc*.c`, 8 MB) holds the game's *data* in readable form — the codegen folds constant ROM bytes into immediates, so ~28% of the cartridge's PRG appears in it as literal constants. The release carries the compiled translation only; the source form is gitignored, is not in any artifact, and `release.sh` never copies it out of the build tree. **Publish the verification, not the translation**: the tools, the frame-log comparisons and the MesenCE diffs are ours and let a reader check the translation is faithful without ever seeing a line of it.
- Sprite flickering is **not** emulator sprite-limit removal — the game throttles its own sprites three ways, and "Remove Sprite Limit" cannot help with any of them. (1) The OAM builder has a hard **64-sprite budget** (8-bit `$0617` cursor, `BEQ` bail at `$84B6`) and simply **stops emitting**, so the missing tiles are never computed; characters are 8 sprites each (16×32), so 79% of match frames truncate. (2) `$E32D` builds a display list at `$067C` and refuses to add an object whose state byte `$43` has bits 4-6 equal to `$20`, rotating which object it refuses, so a whole character blinks out 4 frames in 9 while OAM sits at 46-54 of 64. (3) Two emitter shapes no cursor-bump hook can see: the damage-number pair (bank 3, `ADC #$08` step) and the block copier (bank 4, no bump at all) — hooked per-emitter, with prefix carry-over for sprites that sit in OAM. **All fixed** by the opt-in `super-dodge-ball.character-flicker` mod (`src/sdb_host_extras.c` + ten content-keyed `[[mod_function_hook]]` sites in `src/game.toml` + `src/cycle_seeds.txt`). Truncation: body-ink stdev 8.7 → 0.8. Culling: box-ink stdev 55.0 → 16.6, 0 frames still culled. Numbers: 108/108 frames steady. Full write-up in research.md §2 and §2.1.
- Three traps in that work, each of which produces a *different* artefact than the one being fixed: a hook site in interpreted code compiles, binds and never fires (seed it); the `$E35F`-`$E36C` id-high-byte rule is inverted if read at a glance and gives restored objects sort key `$FF`, which shows up as a character drawing *in front* of the one above it; and re-adding a culled object changes the guest's work, so the "presentation only" claim stops being true (OAM differs, sprite slot 0 never does, the picture does not).
- **The mod's own sprite-list boundary is `$0617` going backwards, not `$0617 == $04`.** The game sometimes starts a list at a higher slot when the emitters for slots 1-2 have nothing to draw, and a `$04`-only test misses it: `build` never restarts, runs to `SDB_MAX_SPRITES`, and every frame after paints hundreds of stale sprites — a "copies in a trail" smear that looks like a game bug and is not. Backstop at `SDB_LIST_LIMIT` (256 vs a measured max of 77) publishes and warns. `SDB_TRACE=1` prints `sdb <frame> <peak-list> <build-list> <overflow> <done-list> <reset> <lost>` per frame — reach for it first; **`peak-list == 0 && build-list > 0` is the fingerprint of a frame about to paint a list it captured on an earlier frame**, which is the menu ghost and the half-built-list bug alike; `SDB_TRACE_CAPTURES=<from>-<to>` dumps every capture. Never leave that boundary on one condition.
- Two traps when touching that mod, both of which produce a *different* artifact than the one being fixed: emit order **differs between builds**, so never blend a half-built list with the previous one index-wise (draws both, out of order) — present the last complete list only on the *first* capture frame, and only if it was published on the immediately previous frame (after a gap the published list predates OAM; research.md §2.1), or the picture goes a full build stale one frame in six. And the blit must walk pixels itself mirroring `cyc_render_sprites`; calling `cyc_render_tile` once per scanline stacks eight overlapping 8×8 copies that overwrite their own pixels, which reads as doubled, wrongly-coloured sprites.
- **`sdb_blit` honours OAM attr bit 5, and it used not to.** It carried a comment saying SDB never sets bit 5, "measured over a full match" — **that measurement was wrong**. OAM slot 0 carries attr `$23`, and painting it unconditionally put 3 pixels a frame over the court that the machine leaves showing background through. Effect on this mod: **126 px over 70 sweep frames, all in rows 46-47 / columns 338-339** (frames 703 onward); nothing on the court moves, and the peak-list/overflow/lost gate is unchanged (74 / 0 / 0 over the idle vector). **If you change `sdb_blit`, re-run the sweep comparison** — frames 703+ must differ from the pre-fix binary only in those HUD-corner pixels.
- A restarted list opens with the OAM slots below its cursor copied verbatim (prefix carry-over): persistent sprites like the damage digits live there and the PPU draws them, so omitting them drops sprites the machine shows. Not blending — those slots are outside the new list by construction.
- `$8200` (bank 5) removes an entry from the object list at `$067C` and the SNES port replaces it with `RTS ; disable sprite flickering`. **That was the second flicker.** It is one of three gates on the same culling decision, all now overridden by the mod; research.md §2.1 has the full chain (`$E34A` builder gate → `$828A` record gate → `$8200` crowded-stack gate) and the measurements. The port's other two "flicker" commits (an inverted OAM priority bit, and capping its own OAM translation at 64 sprites with `CPY #$100`) are not ours.

### Current Constraints
- `src/game.toml` carries no discovery tuning (the stock ROM needs none) and no `[[mod_function_hook]]` beyond the ten the character-flicker mod needs: five OAM-emit sites, three object-culling sites, one damage-number site, one block-copy site. Its `cycle_seed_file` (`src/cycle_seeds.txt`) is **not** optional — the culling/number/block sites sit in code static discovery never reaches, and a hook in interpreted code compiles, binds and never fires. **Never add hook content keys as `bytes` unless you intend to commit ROM-derived bytes** — use `length` + `crc32`, which keeps the bytes out of the repo.
- Hook sites declare **no `id`**: they bind to plugins by address. Sharing one `id` across several sites fails `cyc_hooks_validate`.
- No `sram_map` (no-battery MMC1 has no SRAM code)
- **nesrecomp submodule tracks pristine `origin/master`** — the checked-out tree is **dirty by design**: `setup.sh` applies the five active patches (`patches/001`-`patches/005`) after every checkout, so the working tree carries them and is never committed in. The submodule HEAD itself stays at the pinned commit. Any dirt beyond those patches is yours; `setup.sh` re-checkouts the pin on fresh setups
- **The demo system is not a replacement for the TAS tools.** `play_record.sh` captures per-frame screenshots, SDB_TRACE output, and two anchor+probe save states over TCP; the demo system captures only inputs and a single state. The screenshot+trace captures are the ground truth for the margin tools (`margin_track.py`, `anchor_gate.py`, `bounds_gate.py`, `layer_order.py`, etc.), and those tools read `trace.log` directly — they cannot run on a `.sdbdemo` alone. See plan.md item 26.

### Additional Known Issues

- **Frame comparison**: images are informational only (cross-renderer RGB always differs by palette emulation). Same-renderer pairs are strict; cross-renderer pairs are palette-relative. State bytes (`diff_tas.py`) decide.
- **`run_roundtrip.py` is trivial**: It only proves `nesasm` preserves bytes through `.db` directives — NOT that recompilation is correct. See `docs/research.md` §12.

### docs/ Directory

- **`docs/research.md`** — ROM specs, NESRecomp framework, NMI dispatcher/`$0100` map (§13), MesenCE oracle (§16), NMI survey (§17), PPU overclocking (§23), VSync (§24), widescreen (§25), margin sprites (§26), the pan judder (§27), **the Bean Ball margin fix (§34), band-limited audio (§37), and the picture filters (§38)**
- **`docs/plan.md`** — Living project plan and todo list

## NESRecomp Submodule Status

**Tracks pristine `origin/master` (`mstan/nesrecomp`, currently `e8091c8`).** The pin stays fetchable upstream; never commit in the submodule. The checked-out tree is **dirty by design** — `setup.sh` applies the five active patches (`patches/001`-`patches/005`) after checkout, so the working tree carries them and is never committed in. The pin is past the three PRs that used to be patches here (#66 MMC1 overclock, #67 window VSync, #69 ROM read substitution); `patches/README.md` records what upstream changed while taking them and what the five active patches add.

## Codegen Notes

- One labeled C block per ROM instruction, entered per (PRG bank, CPU address); static jumps/branches compile to `goto`s, `cpu.pc` written only when control leaves compiled code
- Frame boundaries are PPU-driven; `--frame-log-at mesen` aligns snapshot records to Mesen's frame end
- The recompiler also supports `[[mod_function_hook]]` (content-keyed subroutine hooks) — used by the character-flicker mod (ten sites); see `docs/plan.md` roadmap for future ones

## Retired: Legacy Runner (2026-10-02)

The function-level runner (`src/extras.c` hooks, `build/`) is deleted. Its game knowledge (NMI dispatcher, tunnel mechanics, input path) lives on in `docs/research.md` §§18–19 and transfers to mod work. `patches/` is the mechanism for a change that still needs upstreaming, and `setup.sh` applies `patches/*.patch` to the submodule after every checkout — see `patches/README.md` — and archived legacy-runner patches stay unapplied in `patches/archived/`. **It carries five active patches** (001/002, the diorama profile flags; 003, the opt-in band-limited audio synthesizer; 004, the game-UI overlay hook for the replay browser; and 005, the launcher's `Language` row); the three this project carried earlier (006 MMC1 overclock, 007 window VSync, 008 ROM read substitution) landed upstream as PRs #66, #67 and #69, and the pin is past them. Never re-add game-specific hooks to work around timing again: time it against Mesen, and if the model is wrong, the fix belongs upstream.

## Verification & Testing

### Iterative Testing Procedure

After any `src/game.toml` change (display name, discovery, seeds, **or a `[[mod_function_hook]]` site**):

1. **Rebuild**: `cmake --build build-cycle -j$(nproc)` (configure re-triggers codegen; each revision gets its own generated dir)
2. **TAS**: `python3 tools/tas/run_tas.py --tas tas/sdb_4976.tas.json --frames 400 --out tas/runs/rXXX` + `diff_tas.py` — liveness 400/400 exit 0, state MATCH (mirrors masked)
3. **FAIL criteria**: nonzero exit, logged frames != requested, any state diff outside the masked mirrors

**Known baseline**: cycle 400 TAS frames → team-select, state byte-exact vs Mesen (RAM/OAM/palette/CIRAM); blargg cpu tier 25/25.

### Verifying the character-flicker mod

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

### Verifying the widescreen mod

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

### Verifying the cheats (research §32)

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

### Verifying the demo system

The demo system is a separate unit from the presentation mods — it records and replays guest state, not pixels. Gates:

1. **Recording captures the RNG anchor.** `--demo-record NAME` takes a save state at frame 0 (post `sdb_power_on`). The state must include a `cyc.background` record (because `sdb_demo_start()` calls `cyc_render_capture_background(true)` before saving), so the load-side validation hook accepts it.
2. **Loading handles both old and new formats.** `sdb_demo_load()` tries loading with background capture disabled first (for demos saved without the record), then retries with it enabled (for demos saved with it). Both paths must succeed.
3. **Replay feeds inputs through both paths.** `sdb_demo_feed()` calls `cyc_session_logical_input()` (for the host's logical input) AND `cyc_set_controller()` (for the hardware `$4016`/`$4017` registers). The game reads the APU's hardware shift registers, not `g_logical_input`. Without the second call, the host's input overrides the replay.
4. **Pause blocks host input.** When paused, `sdb_demo_frame_begin()` calls `sdb_demo_feed(-1)` which processes no new input steps but still calls `cyc_set_controller()` with the held buttons, blocking host input.
5. **Full cycle via TCP.** `demo_start` → `demo_stop` → `demo_load` → `demo_pause` → `demo_resume` → `demo_stop_playback` → `demo_state`. All state transitions verified: idle → recording → idle → playing → paused → playing → idle.
6. **Browser opens and closes.** TCP `demo browse` opens the ImGui overlay; loading a replay closes it (`s_open = false`); the game continues running with `SDB_DEMO_PLAYING`.
7. **Not a replacement for `play_record.sh`.** The demo system captures only inputs and a single state — no screenshots, no trace, no two-state anchor+probe verification. See plan.md item 26.

### Verifying the translation (research §42, §42.2, §42.3)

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
   and `KOUSHI` is `KOSHI` on both screens for the same reason.
6. **Coverage is a separate instrument.** `tools/text/find_untranslated.py JA.bin`
   runs the same gate over a Japanese `--frame-log` and prints every uncovered group
   of cells still holding a kana-range tile, with the frame it was seen on. Story-mode
   rows 2-9 report none; the survivors anywhere else are graphics (boot CIRAM, title
   logo). The Bean Ball menus, the 2-player menus and the stage-card difficulty values
   are uncovered on purpose for now — they are the remaining work, with the five
   recorded vectors that reach them (`tas/vectors/sdb_jp*.input`, plan.md item 27).
   Run it before adding entries, not after: an untranslated run does not look Japanese
   on screen, it looks like garbled Latin, so it is invisible to the eye and to every
   other gate.

### Verifying the camera anchor (`camera = locked`, research §28)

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

### Verifying the margin sprites (part of `widescreen`, not a separate feature)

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

### Reproducing a mod toggle mid-game (the in-game menu over TCP)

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

### Five traps in the margin placement, each producing a *different* artefact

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

### A re-identified slot resurrects the previous occupant's sprites — RESOLVED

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

### Engine-change procedure (submodule bumps)

Game checks can't isolate engine regressions, so engine changes get both gates:

1. **Game gate**: TAS 400 + diff MATCH per above (must stay green).
2. **Engine gate**: `python3 tools/blargg/run_blargg.py --tier cpu` — 25/25 (20 PASS + 5 screen-confirmed) required; any flip blocks. See `tools/blargg/README.md`.

**Never run blargg without being asked.** It takes many minutes and it is *upstream's* gate, not this project's: blargg tests nesrecomp's CPU/PPU model against blargg's test ROMs and says nothing about Super Dodge Ball. Running it "to be safe", or as an automatic step of a submodule bump, is wasted time here — the owner runs it when they want to know the new engine still passes. Same for TAS: see the advisory note above. Ask before running either.

### Round-trip decompilation (ROM → Assembly → ROM)

The current `run_roundtrip.py` uses `nesasm` to convert ROM bytes to `.db` directives and reassemble. This is a trivial byte-preservation check — it proves the assembler works, NOT that the recompilation is correct. See `docs/research.md` section 12 for proper verification approaches.

### Verification approach:

The project uses **co-simulation** against MesenCE as the primary verification method:
- Compare cycle state snapshots (`--frame-log`: RAM, CIRAM, palette indices, OAM) byte-exact against MesenCE bins per video-frame (`diff_tas.py`; mirrors masked)
- Compare screenshots tolerance-based (`tools/compare_frames.py`): exact RGB differs by palette emulation, structural diff is the metric, state bytes decide
- Disassemble with `tools/dis65.py` (venv pip is broken — no capstone/py65)

**C→x86→ROM comparison is unsound** — the recompiled C compiles to x86-64, making assembly-level comparison to original 6502 code meaningless. No recompilation project uses this approach.

### 6502 disassembly (for analysis, not verification):

```bash
python3 tools/dis65.py "roms/Super Dodge Ball (USA).nes" 831C 4 $((16 + 0*16384 + 0x831C - 0x8000))
# args: ROM file, hex CPU addr, instruction count, file offset of addr
```

Official opcodes only, linear sweep (no resync after data). System `python3` (venv lacks PIL needed for frame work).

### Build & run verification:

```bash
# Rebuild cycle backend
cmake --build build-cycle -j$(nproc)

# Headless scripted run with screenshots + memory snapshot
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" --frames 100 \
  --shot-every 1 --screenshot cyc_shots/shot.png --mem-frame 99 --mem-out mem.txt
```

### Frame comparison pipeline:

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

### MesenCE testrunner (Lua API — MesenCE 2.2.1):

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

### MesenCE as Oracle

Frame reference generation uses the **prebuilt MesenCE binary** (`external/mesence/Mesen`) with `--testRunner` mode and a Lua script (`tools/frame_gen/export_frames.lua`). Deeper oracle work (PPU dumps, per-NMI flag logs) uses `tools/frame_gen/oracle_dump.lua` — see `docs/research.md` §16. Headless runs need `xvfb-run` plus a sandbox that owns the Mesen *binary* and its `settings.json` (see the config-location note above; isolating `HOME` alone does not work).

### Known limitations:
- The NESRecomp toolchain is one-way (ROM → C). No built-in way to compile C back to ROM.
- `nesasm` works via Python API only; CLI `nesasm asm` has a `.db` directive bug
- MesenCE testrunner exits with code 255 when `emu.resume()` or `emu.reset()` is called

## RetroPortingToolKit Rules

Reference: https://github.com/RetroPortingToolKit/RetroPortingToolkit.com/tree/main/data/docs

### House Invariants (from 05_agents/02_house-invariants):
1. **No stubs** — Never create stub functions that return default values
2. **Fix the tool, not generated code** — If generated code is wrong, fix the recompiler or game.toml config
3. **Find first divergence** — When a port breaks, find the FIRST frame where it differs from the oracle
4. **Classify the layer** — Is the divergence in codegen, runner, config, or game logic?
5. **Fix the source** — Fix the root cause, not the symptom
6. **Dispatch misses are blocking** — Every `call_by_address` target must be a recompiled function
7. **Never edit generated/ directly** — Always regenerate via NESRecomp
8. **Align on hardware events** — Prefer VBlank, DMA completion, timer overflow over frame numbers
9. **Use always-on traces** — Ring buffers recording before the bug happened
10. **Unknown is allowed** — Guessing is worse than saying "unknown"

### Verification Rituals (from 05_agents/03-verification-rituals):
- Dispatch misses must be zero
- Co-sim must match (RAM state at checkpoints)
- TCP checks must pass
- Frame hashes must match
- A green build is weak evidence
- Use hardware events, not frame numbers

### Failure Modes (from 05_agents/04-failure-modes):
1. **Stubbing** — Creating fake functions instead of fixing the real issue
2. **Wrong fix** — Fixing the symptom, not the cause
3. **Ignoring first divergence** — Not finding the first frame where things break
4. **Overfitting** — Making changes that work for one frame but break others
5. **Config blindness** — Not checking game.toml for missing directives
6. **Generated code editing** — Editing generated/ files directly (they get overwritten)
7. **Submodule staleness** — Not keeping the nesrecomp submodule up to date
8. **Bank switching bugs** — Overriding MMC1 bit-bang with wrong dispatch override
9. **NMI handler issues** — Calling RTI-based functions as C functions
10. **Input not wired** — Not connecting runner input to game controller reads

## Configuration Files & Locations

| Path | Purpose |
|------|---------|
| `CMakeLists.txt` | Game project (root). Wraps the submodule's `runner/cyc/project.cmake`, adds `CXX` + `MODS` + `GAME_ID` + `HOST_EXTRAS`, copies `mods/` beside the executable |
| `src/game.toml` | Recompiler config: display `name`, a `cycle_seed_file`, plus twelve content-keyed `[[mod_function_hook]]` sites (`length`+`crc32`, never `bytes`) |
| `src/sdb_host_extras.c` | Our mods: the character-flicker mod (OAM sprite capture + host-side presentation + object-culling override), the PPU-overclocking mod (section 5; sets `cyc_set_extra_scanlines`) and the widescreen compositor + margin sprites (section 4). Only game-specific C in the tree. Owns the single `cyc_host_extras()`. Also selects the engine's band-limited audio synthesizer in `sdb_power_on` (patch 003; `SDB_AUDIO_SYNTH=legacy` for the old box average). Every stored sprite tile index carries a **CHR epoch** (`sdb_chr_sample`, one 64-sample `cyc_render_chr` fingerprint per frame at frame begin), and all consumers refuse a capture whose epoch is dead — the machine remaps CHR under held indices (research §40) |
| `src/cycle_seeds.txt` | Recompiler discovery roots: six curated ones so a mod hook site exists in recompiled code, plus a coverage list of the 14,087 other addresses that ran interpreted (the build is 99.8% native, and the guest cannot tell) |
| `tas/vectors/sdb_idle.input` | Reproduction vector for the flicker fixes (idle into a match; B blinks at 865-905) |
| `tas/vectors/sdb_throw.input` | Stress vector for the mod (throw from frame 446; exposes runaway bookkeeping + missing emitters) |
| `tas/vectors/sdb_pan.input` | 24-frame LEFT/RIGHT alternation from frame 500; a still camera hides every margin boundary artefact |
| `tas/vectors/sdb_sweep.input` | 72-frame holds alternating, i.e. the full 512-pixel world each way. Every margin artefact found so far needed a character to walk clean across an edge |
| `tas/vectors/sdb_bar.input` | Court input repro (research §27): a left tap at 617 starts a run, then right, then down ×4. Built on the measured 412/594/617 timings — **input aimed before 594 is dropped** |
| `tas/vectors/sdb_beanball.input` | **Recorded**, not written: a played Bean Ball run across the full map. **Now the repro for a FIXED bug, not an open one** — the margin was capturing the characters walking off the end of the pitch and discarding them (research §34, plan item 14). Keep it: it is the only committed vector reaching a course where the game parks objects at state `$00`, and that is the only thing that exposes that class of bug — the four stadium vectors are inert against it. Replay in a window, not headless |
| `tas/vectors/sdb_16x9.input` | **Recorded**, not written: a played 16:9 session with all three mods on. It is the vector the margin's **split character** was found on (research §35, plan item 20) — a player torn in half where the machine draws one half of a character and the margin draws the other. Keep it: the tear needs a character straddling the machine's 256-column edge *while it is moving*, and the hand-written vectors do not put one there. Replay in a window, not headless — a headless replay is a different machine from frame 4 |
| `tas/vectors/sdb_stale.input` | **Recorded**, not written: a played session through a run, a round transition and a broth of parked objects — the repro for research §36's stale-sprite family and its second pass. It carries the measurements the four rules were made from: the idle stand-down cascade at 662-740, the fossil shadow's reappearance, the bottom-corner zombies and the rows-12 misplaced tiles (its header lines hold the numbers). The A/B that gates its fixes is the one-liner in its header (`tools/play_record.sh` with the env line). Replay in a window, not headless — the headless replay is a different machine from frame 4 and its counters read half the margin's (2666 vs 2121 off-edge captures) |
| `tas/vectors/sdb_probe.input` | Diagnostic, not a test vector: LEFT in 4-frame pulses from frame 600, which is how **594** was measured as the frame the court starts accepting input (research §27 timings above). Keep it — it is the reproduction for the timing facts, and the facts cost three failed repros to establish |
| `tas/vectors/sdb_jpdiff.input` | **Recorded**, not written: a played JP session through the stage menu transition and the difficulty line. The repro for the translation's unfinished screens — the `DIFF:` label (to become `DIFFICULTY`, owner's request) and the difficulty values (research §42.4, plan.md item 27) |
| `tas/vectors/sdb_jpstage_normal.input` | **Recorded**, not written: the stage card showing ふつう (NORMAL) — same work as `sdb_jpdiff.input`, different value (research §42.4, plan.md item 27) |
| `tas/vectors/sdb_jpstage_hard.input` | **Recorded**, not written: the stage card showing むずかしい (HARD) — same work as `sdb_jpdiff.input`, different value (research §42.4, plan.md item 27) |
| `tas/vectors/sdb_jp_beanball.input` | **Recorded**, not written: a played Bean Ball run. The repro for the Bean Ball menus, entirely untranslated (research §42.4, plan.md item 27) |
| `tas/vectors/sdb_jp_vs2p.input` | **Recorded**, not written: a played two-player mode session. The repro for the 2P-mode menus, entirely untranslated (research §42.4, plan.md item 27). All five `sdb_jp*` vectors replay in a window, not headless; their headless frame-logs do reproduce the users' menu screens, which is what makes the translation work gateable on them |
| `tools/flicker/` | Analysis scripts behind the research.md §2/§2.1 claims (OAM/record dumps, ref-finder, memdiff) + toolkit README |
| `tools/widescreen/` | Analysis behind research.md §25-26, §30, §34, §35, §39 (`nametable.py` — the court's 512-px looping world and the `$23C0` attribute region; `blank_extent.py` — the per-row/per-column ink measurement the overscan crop is chosen from; `objects.py` — the per-object display records at `$0618`, and how many objects the game culls off-screen; `margin_track.py` — the per-sprite, per-frame audit of the margin sprites, and the gate to reach for when something looks wrong near an edge (corr-explained shifts report as `cshift`, exit 0) — **but its recorded baseline does not reproduce: 20 anomalies on `sdb_sweep` and 12 on `sdb_pan` where this file records one `cshift` and none on pan (plan item 19)**; `band_fault.py` — bar discontinuity across the revealed band, split into reconstruction vs margin-sprite; **`json_trace.py` — reads the `SDB_TRACE_JSON=<from>-<to>` stream, one JSON object per line; `flicker` puts live OAM and the mod's published list side by side in one frame, which is what settled plan item 14 (research §34: `oamn − pub == 1` on every build frame), and `margin` does the same for the margin objects**; **`bounds_gate.py` — asserts nothing is drawn past the court's own bounds `[40,480)` (the camera window, not the drawn extent `[32,480)`) on the presented PNGs; it exits 2 when it examined no frames, because the host's literal `%05d` output prefix makes a naive filename format read zero files and report a clean pass**; **`anchor_gate.py` — the camera anchor's gate (research §28): is the view still, is the court on its own picture, and are the machine's own 256 columns untouched. Needs THREE runs (locked, follow, stock) and `SDB_TRACE_JSON` on, because it is a comparison and not a single file; **run it against the follow capture too and it must FAIL**. Two index traps are documented at the constant: the anchor record with `f = N` belongs to presented file `N-1`, and one run's pixels must never be compared to another's**; **`cycframe.py` — the shared `--frame-log` reader the other four sit on, since four copies of the header parser meant a format change would break three tools silently**; **`native_cols.py` — GATE 2 as an instrument: margin-on against `--margin-sprites 0` on the presented PNGs, breaking the difference into band 0-14 / seam 248-255 / the machine's own run 15-247, because the gate's "0 pixels in the 256 columns" has never been true (13229 / 3338 / **136** on the committed build, research §34). Only the third is a failure, and it is the number to compare across builds. Exits 2 when it compared nothing**. **`band_fault.py`'s `BAR` colour is a placeholder and must be sampled before its output means anything** — a wrong colour reports "continuous" on every frame; **`dupes.py` — duplicated margin parts, in BOTH shapes a duplicate takes: same row closer than 8 columns, and same column 1–7 rows apart. Its first version checked only the first shape and reported 0 failures on a build that visibly doubled a running player (research §30) — the artefact is the mirror image — so always confirm it FAILS on a known-broken build before believing a pass. **Exit 0 pass / 1 fail / 2 measured nothing.** The stacked count is comparative, not absolute, so the threshold is `--max-stacked` (default 500). **But the recorded baselines — 367 locked / 37 follow — DO NOT REPRODUCE: the committed build reports 574 (sweep) and 934 (pan) over a 1168-frame follow-mode window, on this build and the one before it.** Treat a pass or a fail here as meaningless until the baseline is re-established against a stated frame range (plan item 19). Needs `SDB_TRACE_CAPTURES` or it exits 2 having measured nothing**; **`cmp_captures.py` — the PRE/POST instrument: two `--present-out` captures, compared frame by frame, which is what the margin's recorded baselines cannot be (research §39). Exits 1 when they differ, 2 when nothing was compared**; **`margin_delta.py` — what the margin sprites CONTRIBUTED to a frame: the difference between a run with the margin on and the same run with `--margin-sprites 0`, per frame, with the column bands. It is the instrument that sees a frame-to-frame artefact (a doubled character, a body that went missing, a character that vanished for two frames). **Its count is a POSITION measure, not a layering one** — a character walking off the machine's left edge takes its pixels with it**; **`layer_order.py` — the depth rule as a gate: the margin must paint its objects top to bottom by screen row (the court is in perspective, so the character lower down is in front), off the `r=` row the `sdbw` line now carries per object**; **`basis_check.py` — a REPORT, not a gate (research §35): where the margin drew each part against where the game put it, split into the two populations that mean different things. A SHARED object (the machine drew part of the character too — the ones that can tear) is compared against the game's accumulator; a MARGIN-ONLY object (the machine drew none) belongs at the object's live world position and is **not** the accumulator, so it is counted and not judged. A delta of one camera step is not a defect on its own — it is the camera having moved between the emission and the frame; what a defect looks like is a delta that tracks the object's own movement. Exits 2 when it measured nothing**; **`gate_margin.sh` — the exception that RUNS the emulator: a pre/post harness for a margin change, because the margin's recorded baselines do not reproduce (item 19) and a comparison of two builds needs none. One private catalog per run (never `build-cycle/mods`), `SDB_GATE_BIN=…` selects the binary, run once per build with a different tag (`bash tools/widescreen/gate_margin.sh <outdir> <tag>`), the four stadium vectors 1200 frames each, trace + summary under `<outdir>/<tag>/<vector>/`; compare the two directories — the figure to carry across builds is the counters line (`drawn`/`captured`/`off-edge`/`stood down`), not the PNGs. It is the gate research §36's four rules were measured with**; **`margin_parts.py` — the per-frame margin part count (sum of the `o<n>n=<k>` groups on the `sdbw` line), which is the instrument for a RESET: `--zeros` lists each run of empty frames and exits 1, and the mid-game toggle reads 71 parts over 11 objects → 0 for four frames → 28 → 59. The run's exit summary cannot see it because the store refills in a second of play**; **`menu_toggle.py` — drives the in-game menu over the host's TCP port to flip one mod feature at a game frame (`--section-downs`/`--row-downs`, since the menu navigates by key and not by name). Resizes to 1100x700 first (at `WindowScale = 1` the right pane is clipped) and paces keys ~0.12 s (batched ones are dropped); the menu pauses the game, so the toggle lands on the first frame after it closes**) |
| `tools/release/` | The release recipe: `release.sh` (the one command: build all four artifacts, gate, package, verify, publish), `build.sh` (Linux/macOS), `build-mingw.sh` + `mingw-toolchain.cmake` + `fetch_mingw_sdl2.sh` + `gate-mingw.sh` (Windows, cross-compiled from Linux — the only Windows route), `package.py` (stage + archive, and the guard against a ROM or player data in a release), `appimage/` (the `AppRun` template, the AppDir build and the layout test) and `flatpak/` (the manifest). `make_boxart.py` draws the launcher's hero art. `VERSION` at the repo root is the release version. See the Releases section above and `tools/release/README.md` |
| `tools/play_record.sh` | Play the game in a window and record the session as a replayable `--input` vector plus `SDB_TRACE=1` and per-frame screenshots, into `tmp/<name>/`. Pins `WindowScale`/Fullscreen/VSync, or the screenshots make the game run in slow motion. `SDB_UNLIMITED=1` drops `--exit-after` and runs until you close the window; closing it normally still flushes the vector's frame count (it is written from the destructor), but SIGKILL does not. `SDB_TCP=<port>` exposes the debug server so `tools/cheats/ram_tap.py` can sample the live window. `SDB_VECTOR=<file>` replays a recorded vector through the window unattended — the only way to capture without a person, and therefore the only way to gate the anchor. **It also writes a save state** (`state.bin`, `SDB_ANCHOR=<frame>`, default 600) so the run can be REPLAYED rather than merely re-executed: a vector carries the inputs to a run, not the run, and this game is random. The windowed host has no `--save-state`, so `tools/state/state_anchor.py` takes it over TCP. `SDB_ANCHOR_PROBE=<frames>` takes a second state later for `tools/state/state_check.py` to compare against — **defaults to 0, and that is measured**: two 450 KB states cannot be taken closer than ~6 frames apart on a 16.6 ms host loop, so a probe never reaches the frames where the machines still agree, and a check that reported drift on every run would be noise, not a gate. **There is no cheat flag**: for a recorded session *with* a cheat on, drive `nes_game` directly with `--record-input` and `--tcp` (README, "Recording a playthrough"), because the in-game Cheats menu is a mouse widget no script can drive. Never pass `--present-out` at fullscreen scale.
| `tools/state/` | The capture's save-state anchor (`state_anchor.py`, `state_check.py`, README, research §33). Loading the capture's state puts a headless replay **exactly** back on the played machine — CPU, RAM, PPU, picture and the mods' records byte for byte. **How long that holds is NOT a frame count and must never be written down as one: measured guest-clean at +3 on both captures, then 85 bytes of guest drift by +9 on a scripted vector and ZERO on a played session.** The onset is content-dependent. Ruled out, so nobody redoes them: **not an index error** (both states record the same frame in their own header at offset 28, and sliding ±10 frames puts the minimum exactly on it — which is also how `--save-state F-1` was confirmed rather than assumed); **not the APU** (~15–24 bytes differ from the very first frame after the anchor while every other chunk is identical there, a standing offset, and `--wav-out` does not remove it: 1112→1108); **not input timing** (both hosts apply input before `cyc_session_frame_begin`). So it is a second *measurement* of the open windowed/headless divergence from a known-good starting point, not an explanation — **do not guess at it from here**. Two traps: `ping` then `read_ram` is two round trips inside a 16.6 ms frame, so RAM read that way belongs 2–3 frames past its label (measured 3), which made the first version report 160–460 differing bytes at every frame and read as a different machine — a probe *state* is used instead because it says what frame it is; and taking a state costs the window 3–6 frames, so two states cannot be closer than ~6 apart and the verification probe is off by default |
| `cheats/` | `Super Dodge Ball (USA).cht`, the cheat file, copied beside the executable at build time and loaded at power-on. All 13 entries ship **disabled** — a cheat file is a menu, not a decision, and libretro-database ships it the same way. The 13 original entries come from libretro-database and are largely **unverified**: measured, `$058B:FF` and `$0019:8F` land but `$043B:00` and `$007B:80` do nothing measurable, and the four "Infinite Health (Possibility N)" codes freeze a byte that does not look like health (research.md §32). Codes we add go below them under their own heading. `cheats/README.md` has the format table and the provenance |
| `tools/cheats/` | Analysis behind research.md §32. **`ram_tap.py`** samples all 2048 bytes of CPU RAM from a **running window** over the host's TCP port, one CSV row per sample — it exists because `--frame-log` is a *headless* host option and a headless replay of a recorded windowed vector is a different machine from frame 4, so the obvious plan is the one this project has already been burned by. Exits 2 if the capture is empty or truncated, which is distinct from a clean finish. **`gg_selftest.py`** checks the Game Genie decoder against the **published scheme's** worked examples by asking the real binary over TCP, not a Python copy (a copy would pass even if the C had drifted). **`toggle_probe.py`** arms a freeze, checks the byte is held, disarms, and checks the byte came back — the disarm is the half that shipped broken once, and the in-game menu is a mouse-driven widget no script can drive. **`ramcensus.py`** — which bytes look like counters. **`ui_shot.py`** opens and drives the in-game menu over TCP and screenshots what the window presents (`layer=ui`, the only read-back that sees the menu) |
| `tools/overclock/` | PPU-overclocking oracle harness behind research.md §23 (MesenCE sandbox + stock-vs-OC comparison). **Its self-check matters: if cycles/frame stays 29781 for a non-zero `Before NMI`, the setting never applied and the run is worthless** |
| `tools/audio/` | Analysis behind research.md §37: `wav_compare.py` compares two `--wav-out` captures (mono 16-bit, one rate, sample-count delta within the synthesizer's fixed lookahead, correlation at lag 0, optional `--exact`) and prints RMS/peak/clipping plus band shares. Reads `tmp/` captures but does not create them; exits **2** when it measured nothing. `README.md` has the synthetic `cyc_console_audio_test` recipe and the 1800-frame SDB A/B, with the expected numbers |
| `mods/packages/super-dodge-ball.character-flicker/` | Mod package — `manifest.toml` only (data-only by design; implementation is `src/sdb_host_extras.c`). Off by default, toggleable in the launcher's Mods screen; PolyForm NC, same as the project |
| `mods/packages/super-dodge-ball.ppu-overclock/` | Mod package for PPU overclocking (research.md §23). Manifest-only like the above; has an integer `[[option]]` so the launcher exposes the scanline count. Works on mapper 1 because upstream took PR #66 |
| `src/sdb_cheats.c` / `src/sdb_cheats.h` | The cheat engine (research.md §32). Separate from `sdb_host_extras.c` because it is the one unit that **writes guest RAM**. The decoders implement **published specifications**, not GPL source — see `cheats/README.md`; that is deliberate, since this project is PolyForm Noncommercial and the obvious references (RetroArch, libretro-fceumm) are copyleft |
| `src/sdb_text.c` / `src/sdb_text.h` | The runtime Japanese→English translation for the JP cartridge (research.md §42, §42.2). Two halves: the **font** (41 Latin glyphs over the kana run `$D0–$F8` in 12 CHR halves, 7872 bytes, applied through `cyc_mod_apply_cart_data_payload()` so native execution is kept and no ROM bytes enter the tree) and the **strings** (CIRAM substitutions at frame end, plus the game's own CPU RAM copy for the match HUD). The glyphs are **5x7 in rows 0-6 with row 7 blank**, matching the kana metric, because the roster and the HUD stack text on an 8-pixel pitch. The match test is **strict on the Japanese run and from cell 0 on the English**: tile `0xD0` is both the letter `A` and the kana し, so a loose test in either direction writes one run's English over a neighbouring run. Selected by `--language`, `SDB_LANGUAGE` (the launcher's `Language` row, patch 005) or the default Japanese; Japanese mode does nothing at all |
| `text/sdb_text_jp_en.txt` | The generated sidecar — one line per text run, `NT <nt> <row> <col> [@<ram>] = <len>:<crc32> | <English>`. Generated by `tools/text/mk_sidecar.py` (edit `TRANSLATIONS` there, never this file), copied beside the executable at build time with the mods and cheats. The gate is the length and CRC-32 of the Japanese run, not the tiles: the English is only written while those cells hash to what the game wrote, and the tree carries no ROM-derived bytes. `@<ram>` is the game's own copy of the row, which only the match HUD has. **180 of the 269 entries are the match HUD** — every one of a team's six names in each of the three rows, for the player's column and all nine opponent columns — and each takes its gate from the roster cell it copies (the run is identical) with its English written as a prefix of the roster's name, so the roster can only ever show the same name or a longer one (research §42.3). **A build tree without this file applies the font and leaves every string Japanese**, which is the one failure that does not look like a failure — so `CMakeLists.txt` preloads it and the binary says so on stderr when it is missing. **Coverage is not complete** — the Bean Ball and 2-player menus and the stage-card difficulty values are untranslated (research §42.4, plan.md item 27) |
| `tools/text/` | The translation's own tooling. `mk_sidecar.py` generates `text/sdb_text_jp_en.txt` from a JP `--frame-log` (edit `TRANSLATIONS`/`HUD_NAMES` there, never the sidecar); `jp_text.py` decodes the JP build's kana cells to romaji; `jp_render.py` draws a frame's kana rows from the ROM's CHR; **`check_translation.py` is the gate — it simulates `sdb_text_frame_end()` over the Japanese log and requires the English log to be exactly that, byte for byte, in CIRAM and in the `@<ram>` buffers, with cycles/palette/OAM identical.** Run the same input vector twice (`--frame-log`, once plain, once `--language english`) and pass both; exit 0 pass / 1 fail / 2 measured nothing. It maps the sidecar's ASCII through the unit's `0xD0=A` tile table — comparing the ASCII directly reports every translated cell as wrong. **`find_untranslated.py` is the coverage instrument** — it runs the same gate over a Japanese `--frame-log` and prints every uncovered group of cells still holding a kana-range tile, per frame; rows 2-9 of the story-mode flow report none, the only survivors being the boot screen's power-on CIRAM pattern and the title-screen logo, both graphics |
| `src/sdb_diorama.c` / `src/sdb_diorama.h` | The diorama (2.5D) presentation mod (docs/diorama.md). Separate unit like cheats because it is a different kind of consumer: it takes the whole present chain's output (widescreen canvas, flicker sprite layer) and re-presents it as a scene through the engine's voxel renderer. Owns only the game profile (visible gate, v0 flat height, policies); rendering is the submodule's. `enable()` always calls `nes_voxel_screen_configure()` — `init()` applies profile defaults only while `state->configured` is false and that latches across activation passes, so an in-game pitch edit would otherwise never re-apply — **and always forces `set_enabled(0)` first, because `init()`'s tail requests the video margins, and the wide canvas IS those margins: a second `enable()` (the launcher's activation plus the `--diorama` option) collapsed the 426-wide canvas back to 256 and the compositor declined every frame**. The present path sets `g_widescreen_left` from `cyc_render_native_origin()` (the compositor's own declaration) — `cyc_video_native_x0()` is a centred guess and wrong under the court camera — puts the machine's sprite-free background (`cyc_render_background()`) under the sprites in the picture the scene reads (the adapter's sprite mask otherwise substitutes a colour there, and a fully covered cell falls back to the backdrop: a dark block beside every character), hands the flicker mod's presented list to the scene so the objects the GAME culled get cards (the engine draws one card per OAM entry, and a culled object had none — it lay down in the floor and flipped between lying and standing), and supplies the game's own grouping rule through the engine's `sprite_connect` hook (the engine lets an actor's pieces touch by only one pixel, so any animation that offsets a row split the character into separate 8×8 cards), and stands down when the block hangs off the canvas edge (the renderer refuses a source rect that leaves the picture, and the frame would present flat while the trace claimed a scene; the trace now prints `diodx ... overhang`). Its engine sources (`voxel_renderer.c`, `voxel_screen_profile.c`, `cyc_presentation.c`, `keybinds.c`) are compiled by the root `CMakeLists.txt` with `NESRECOMP_CYCLE_PRESENTATION`; headless declines wide canvases and menus by returning the input unchanged |
| `mods/packages/super-dodge-ball.widescreen/` | Mod package for widescreen (research.md §25, §28). Manifest-only; ONE feature, `widescreen` (an `aspect` **choice**: stock/16:9/21:9/32:9/fit, and a `camera` **choice**: follow/locked). Enabling it also enables the clipped-column reveal and the margin sprites — both are drawn by the same compositor and are not separable, see the manifest header. Needs **no patch**: the engine already ships the widths and the compositor API, and `cyc_render_set_native_origin` is what the camera lock uses to say where it put the native block |
| `mods/packages/super-dodge-ball.diorama/` | Mod package for the diorama (2.5D) view (docs/diorama.md). Manifest-only like the others; ONE feature, `diorama`, off by default, with one integer option `pitch` (5–85, default 35). Headless can force it with `--diorama 1` (a value beats the launcher's selection, same asymmetry as the other options). Runs on the stock 256-column canvas AND on widescreen's composed canvas (the adapter samples the native block out of it and paints the scene full-width; wide margins become sky below row 48 while a scene is presented, and the top band is restored full-width in our unit). Stands down on menus/titles; guest untouched (`--frame-log` byte-identical) |
| `src/sdb_display.c` / `src/sdb_display.h` | The picture filters: the CRT/composite presentation and the pixel-art upscaler (EPX, MMPX, or xBR at level 2 or 3), and the **last stage of the present chain** (after the diorama). Separate unit like the cheats and the diorama because it is a third kind of consumer: it takes the picture the rest of the chain produced and changes how it is presented. One present stage for both filters, because a filter that scales the picture changes the window's size (`cyc_sdl.c: apply_settings` sizes the window from the texture) and two filters that each scaled would multiply. The **order** is: the scaler scales, then the CRT filter masks at 1:1 over the result (so the picture's size is the scaler's factor alone) — the CRT filter alone does its own 3x, which is upstream RCRness's look. The vendored filter's replication scale is a parameter for exactly this reason; that modification is declared in its own header and in NOTICE.md. Host options `--crt 1`, `--upscaler epx\|mmpx\|xbr2\|xbr3\|off`, `--upscaler-scale 2\|3\|4`; `SDB_TRACE=1` prints `disp w= h= crt= scaler= factor=` per presented frame and a `display:` summary at exit |
| `src/sdb_crt_filter.c` / `src/sdb_crt_filter.h` | The CRT/composite filter, **VENDORED** from NJH-1001's fork of nesrecomp (`runner/src/crt_filter.c` @ `a546dfe`), where RCRness's CRT presentation lives. That fork is PolyForm Noncommercial — the same licence as this project. Upstream nesrecomp has no CRT filter, and the fork's copy lives in the legacy runner this project retired, so it is ported here. **One modification, declared in the file's header**: the replication scale is a parameter instead of a hard-wired 3x, so the mask can be drawn at 1:1 over a picture the scaler already scaled. The filter is self-contained (no globals, ARGB in and out) and is what makes the picture 3x bigger: the cost is 10.3 ms/frame at the stock picture, 34 ms at 32:9 |
| `src/sdb_epx.c` / `src/sdb_epx.h` | The EPX pixel-art scaler, **ours**, implemented from the published **Scale3x / AdvMAME3x** rule table, **3x only** — the article's 2x table and its "4x is EPX applied twice" are not implemented, because 2x and 4x measured worse on this picture and left two code paths nothing selected. It was asked for as **xBRZ**, and every xBRZ implementation in existence is GPL (SourceForge xBRZ and atheros/xbrzscale are GPL-3.0, libretro's is GPL-2) while this project is PolyForm Noncommercial; Aseprite, the reference home of EPX, is GPL too. So the rules are implemented from the specification, the way `src/sdb_cheats.c` implements the Game Genie scheme instead of copying libretro's. It never invents a colour: every output pixel is one of the source's. Cheap: 0.5 ms/frame at the stock picture, 0.8 ms at 16:9 |
| `src/sdb_mmpx.c` / `src/sdb_mmpx.h` | **MMPX**, a transcription of Morgan McGuire and Mara Gagiu's *"MMPX Style-Preserving Pixel Art Magnification"* (JCGT 10(2), 2021), whose **MIT** C reference implementation is published alongside the paper — the notice is kept verbatim in the file and in NOTICE.md. A transcription, not a vendored copy: the rule table is written out in the paper's ordering and the deviations are listed in the header (**2× only and no factor argument** — the rule set defines one output pixel per quadrant, so a `scale` that disagrees is reported and ignored, the way EPX's 3× is; sampling **clamps at both ends**, which is the paper's border rule and what the reference intended — its own `clamp` helper's upper-bound branch tests `min > max` and is constant false, so its right/bottom ring cells read out of bounds; per-pixel neighbourhood fetch rather than the reference's row carry, the same cells so the same result; the all-neighbours-equal fast path kept). Like EPX and unlike xBR it **never invents a colour**. Verified against the reference: **0 differing pixels** over the picture interior on four real frames and four synthetic pictures (one alpha-varying); and against the rule table, **all twenty rules fire on real match frames** (20/20 at frames 500/700/850, 15/20 at 300). Cost: 1.0 ms/frame at the stock picture, 1.4 ms at 16:9 |
| `src/sdb_xbr.c` / `src/sdb_xbr.h` | **xBR at levels 2 and 3**, a **CPU C transcription** of Hyllian's **MIT** shaders (`xbr-lv2.glsl`, `xbr-lv3.glsl` in `libretro/glsl-shaders`; the notice is kept verbatim in the file and in NOTICE.md). MIT is compatible with PolyForm Noncommercial, which is why this exists where xBRZ (GPL) does not — xBR is the original xBRZ derives from. Not a vendored copy: the deviations are listed in the file's header (fragment-centre sub-pixels, clamped sampling at the edges, three fast paths that are the shaders' own algebra, lv3's undefined `pix1`/`pix2` defined as the centre pixel, the shaders' default parameters, and the factor parameterised out of `1/f` so 2x/3x/4x are one path). It **can** produce shades that were not in the source — that is what makes it smoother than EPX. Cost at 3x: 6.7 ms/frame stock, 11.0 ms at 16:9 (level 2); 9.2 and 13.9 (level 3); 2x/4x in README.md's table |
| `mods/packages/super-dodge-ball.crt/` | Mod package for the CRT/composite presentation. Manifest-only like the others; ONE feature, `crt`, off by default, no options. Headless can force it with `--crt 1` (a value beats the launcher's selection, same asymmetry as the other options). Guest untouched (`--frame-log` byte-identical) |
| `mods/packages/super-dodge-ball.upscaler/` | Mod package for the upscaler. Manifest-only like the others; ONE feature, `upscaler`, off by default, with a `kind` choice (epx/mmpx/xbr2/xbr3, default xbr2) and a `scale` choice (2/3/4, default 3; EPX honours only 3 and MMPX only 2, and both say so when the setting disagrees). Headless can force it with `--upscaler epx\|mmpx\|xbr2\|xbr3` and `--upscaler-scale N`. Guest untouched (`--frame-log` byte-identical) |
| `external/nesrecomp/` | NESRecomp submodule (recompiler + runners) — pinned `origin/master` at `e8091c8`; the working tree carries the five active patches (dirty by design, never committed in) |
| `external/mesence/` | MesenCE emulator source/binary |
| `external/recomp-ui/` | recomp-ui submodule (launcher + in-game menu) — **pinned, never floated**; MIT, own license |
| `patches/` | The mechanism for a change that still needs upstreaming: `*.patch` files applied to the submodule by `setup.sh`, strictly additive, each one headed for a PR. **Five active patches**: `001-voxel-screen-sprite-shadows-toggle` (`suppress_sprite_shadows`) and `002-voxel-screen-keep-sprite-pixels` (`keep_sprite_pixels`), both strict no-ops for any other profile; `003-band-limited-audio` (an opt-in `CYC_AUDIO_SYNTH_BAND_LIMITED` synthesis mode; `CYC_AUDIO_SYNTH_LEGACY` remains the default, so other games are byte-identical — and `apu_native_interval_run()` runs spans of unchangeable mixer level without calling `apu_cycle()`, so `audio_band_advance()` is the half that flushes the synthesizer through them); `004-game-ui-overlay` (two optional `CycHostExtras` callbacks, both NULL by default, that host the demo system's replay browser); and `005-launcher-language` (one `CycSettings.language_index`, a `[Display] Language` key, a two-entry language list on the launcher's game info, and a `setenv("SDB_LANGUAGE", …)` hand-off — recomp-ui draws no Language row for a game that declares none, so a game that does not localize is byte-identical). The three this project carried earlier landed upstream (#66, #67, #69); `README.md` records what upstream changed while taking them. `archived/` holds the retired legacy-runner ones `setup.sh` ignores |
| `tools/dis65.py` | Dependency-free 6502 disassembler for entry verification (ROM + addr + count + file offset) |
| `tools/frame_gen/memwatch.lua` | MesenCE oracle probe: who-writes (with PC) for RAM addrs + optional NMI flag log (`WATCH`, `MAXF`, `START0/1`, `NMI_LOG`) |
| `tools/frame_gen/oracle_dump.lua` | MesenCE `--testrunner` oracle: frame-N PPU dump + per-NMI `$0100/$0106` log (see `docs/research.md` §16) |
| `tools/frame_gen/vram_trace.lua` | MesenCE oracle probe: **where a game's `$2007` writes land, run by run** (`dest`, byte count, first/last byte). This is what established that SDB's nametable writes during a camera pan are **idempotent** — the fact the widescreen margin's correctness rests on (research.md §25) |
| `tools/frame_gen/zp_watch.lua` | MesenCE oracle probe: the CPU **PC and zero-page variables** while the game writes to the PPU — "which routine is drawing this, and what does IT think it is drawing?" (`ZP`, `MODE=run\|row\|all`, `TARGETF`). It is what named the screen builder at PC `$D320` |
| `tools/frame_gen/lua_probe.lua` | MesenCE Lua API **self-test**: dumps the enumerations and tries each memory-callback registration, so the right `memType`/`callbackType` is ANSWERED rather than guessed. Measured on this build: `callbackTypes: exec=2 read=0 write=1`; `emu.memType.ppuDebug` registers and fires, **`emu.memType.nesPpuDebug` fails to register**. Run it before writing another probe |
| `tools/frame_gen/` | Frame export Lua script and wrapper |
| `tools/blargg/` | blargg test-ROM harness on the cycle backend (`run_blargg.py` + `manifest.json`); per-ROM builds in `build-cyc-blargg/` (gitignored), ROMs via `--fetch` into `external/nes-test-roms/` (gitignored) |
| `tools/tas/` | TAS differential harness on the cycle backend (bk2/fm2/`.input` converters, `run_tas.py` + `diff_tas.py`, `mesen_tas.lua`, and **`judder.py` — re-derives research §27's pan-judder attribution in one command**); vectors in `tas/vectors/`, runs in `tas/runs/` (gitignored) — see `tools/tas/README.md`, research §21 |
| `build-cycle/` | Cycle backend build (gitignored; `./setup.sh` builds it, `./build_and_run.sh` runs it) |
| `config/settings.json` | MesenCE runtime configuration (gitignored) |
| `pyproject.toml` | Python project configuration |
| `roms/` | ROM files (gitignored) |
| `venv/` | Python virtual environment |
| `build/` | Build output (gitignored) |
| `config/` | MesenCE settings (gitignored) |

## Keybinds

- Player 1: A=Z, B=X, Select=\, Start=Return, Up=Up, Down=Down, Left=Left, Right=Right
- Gamepad 1: A=a,b; B=x,y; Select=back; Start=start; Up/Down/Left/Right=d-pad

## MesenCE Lua API Quick Reference

### Memory
- `emu.read(addr, memType, debug)` — read bytes
- `emu.write(addr, value, memType)` — write bytes
- `emu.read16(addr, memType, debug)` — read 16-bit
- `emu.write16(addr, value, memType)` — write 16-bit
- `emu.read32(addr, memType, debug)` — read 32-bit
- `emu.write32(addr, value, memType)` — write 32-bit
- `emu.convertAddress(addr, memType)` — convert address
- `emu.getLabelAddress(label)` — get label address
- `emu.getMemorySize(memType)` — get memory size

### CPU
- `emu.getCpuState(cpuType)` — get registers
- `emu.setCpuState(state, cpuType)` — set registers
- `emu.getCpuCycleCount()` — get cycle count
- `emu.getMasterClock()` — get master clock

### Events/Callbacks
- `emu.addEventCallback(func, eventType)` — register event callback
- `emu.removeEventCallback(ref, eventType)` — remove callback
- `emu.addMemoryCallback(func, callbackType, addr1, addr2, cpuType, memType)` — memory watch/breakpoint
- `emu.removeMemoryCallback(ref, callbackType, addr1, addr2, cpuType, memType)` — remove watch

### Video
- `emu.getScreenSize()` — returns `{width, height}`
- `emu.getScreenBuffer()` — returns table of RGB integers
- `emu.setScreenBuffer(buf)` — set screen buffer
- `emu.getPixel(x, y)` — get pixel color
- `emu.takeScreenshot(path)` — save screenshot

### Input
- `emu.setInput(buttons, port, subport)` — set controller input
- `emu.getInput(port, subport)` — get current input
- `emu.isKeyPressed(key)` — check key
- `emu.getPressedKeys()` — get all pressed keys

### State
- `emu.getState()` — full serialized console state
- `emu.setState(state)` — restore state
- `emu.createSavestate(path)` — create save state
- `emu.loadSavestate(path)` — load save state
- `emu.reset()` — **crashes in --testrunner mode (exit 255)**
- `emu.stop(reason)` — stop emulation
- `emu.breakExecution()` — pause execution
- `emu.resume()` — **crashes in --testrunner mode (exit 255)**
- `emu.step(stepType)` — step one instruction

### Debug
- `emu.getCdlData(memType)` — Code/Data Logger coverage
- `emu.getAccessCounters()` — get access counters
- `emu.resetAccessCounters()` — reset counters
- `emu.getRomInfo()` — ROM metadata
- `emu.getScriptDataFolder()` — script folder path

### Event Types
- `emu.eventType.inputPolled` — input poll time (safe for `emu.setInput`)
- `emu.eventType.startFrame` / `emu.eventType.endFrame`
- `emu.eventType.Nmi` / `emu.eventType.Irq` / `emu.eventType.Reset`
- `emu.eventType.StateLoaded` / `emu.eventType.StateSaved`
- `emu.eventType.CodeBreak` / `emu.eventType.HaltStarted` / `emu.eventType.HaltEnded`

### Memory Types (NES)
- `emu.memType.nesInternalRam` — $0000-$07FF
- `emu.memType.nesPrgRom` — PRG ROM
- `emu.memType.nesChrRom` — CHR ROM
- `emu.memType.nesNametableRam` — $2000-$2FFF
- `emu.memType.nesPaletteRam` — $3F00-$3F1F
- `emu.memType.nesSpriteRam` — $0000-$00FF (OAM)
- `emu.memType.nesSecondarySpriteRam` — secondary sprite RAM

### CPU Types
- `emu.cpuType.nes` — NES 6502

### Settings for Headless
- `EnableTestMode: true`
- `Debug.ScriptWindow.AllowIoOsAccess: true`
- `Debug.ScriptWindow.AllowNetworkAccess: true`
- `Debug.ScriptWindow.ScriptTimeout: 60`
- `Nes.RamPowerOnState: 1` (AllZeros)
- `Nes.RandomizeMapperPowerOnState: false`
- `Nes.RandomizeCpuPpuAlignment: false`
- Remove `mesen.lock` from `external/mesence/` before running