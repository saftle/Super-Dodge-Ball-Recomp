# Super Dodge Ball NES Recompilation — Agent Manual

> Keep this file small (≤ ~200 lines). Present tense, one home per fact. Deep
> detail lives behind the links — this page is the router, not the chapters.

NESRecomp recompiles the NES 6502 to C at build time; a cycle-accurate console
model runs it. **Not an emulator.** Two cartridges are first-class targets: the
USA original and **Nekketsu Koukou Dodgeball-bu** (`SDB_ROM=jp ./build_and_run_jp.sh`,
`src/game.jp.toml`, `build-jp/`; hook sites resolve by content CRC32).

- **Recompiler** (`external/nesrecomp/recompiler/`): one labeled C block per ROM
  instruction; control flow compiles to `goto`.
- **Cycle backend** (`external/nesrecomp/runner/cyc/`): 6502/PPU/APU/DMA/MMC1 model
  + host; built into `build-cycle/nes_game`. The only play path.
- **`src/game.toml`** + **`src/cycle_seeds.txt`**: config, hook sites (keyed by
  `length`+`crc32`, never `bytes`), and discovery roots — the build is 99.8%
  native and the guest cannot tell.
- **Mods** (`src/sdb_host_extras.c`): flicker fix, PPU overclocking, widescreen
  (with margin sprites + the PPUMASK reveal), diorama, picture filters.
  Presentation only except the flicker culling half and the timing mods.
- **Other units**: `sdb_cheats.c` (the one that writes guest RAM),
  `sdb_text.c` (JP build's fan English translation, in progress),
  `sdb_demo.c` (replay capture), `sdb_diorama.c`, `sdb_display.c` + scalers.
- **Engine**: submodule pinned to upstream master carrying exactly five additive
  patches (`patches/`; applied by `setup.sh`, never committed in).

## Run it

```bash
./build_and_run.sh                    # windowed (USA). add flags for headless
./build_and_run_jp.sh                 # Japanese cartridge
./build_and_run.sh --frames 400 --input tas/vectors/sdb_throw.input --ram-init zeros --screenshot out.png
```

- Headless needs `--mods-root build-cycle/mods` or mods stay off (that is the A/B);
  the window always reads the catalog beside the executable.
- Presentation work is checked with `--present-out` (+`--present-every 1`); pin
  `WindowScale = 1` (see bugs file). `--screenshot`/`--frame-log` never see mods.
- ROM goes in `roms/` (gitignored). Both builds verify their own cartridge via a
  baked-in payload SHA-256; they cannot run the other.
- Releases: built by hand on the machine that owns the ROM; recipe in
  `tools/release/README.md`. **The ROM never leaves that machine.**

## Ask first, always

1. Never install packages (apt/pip/snap/flatpak) without explicit approval.
2. Never recreate `venv/`; never `pip install`/`apt install` first.
3. **Never commit without asking** — present what changed, then ask.
4. Never remove packages / download .debs / extract them without asking.
5. Never `git checkout HEAD -- <file>` or `git restore` a modified file — back up
   to `/tmp/` first. Never `git stash` or revert user work.
6. Never embed ROM-derived bytes in tracked source (addresses/sizes/hashes are
   facts and fine; tile/CHR/nametable dumps are not).
7. Never modify `generated/` — fix the recompiler or `game.toml`.
8. Never publish or commit the generated C; publish verification, not translation.
9. Never add a hook key as `bytes` — `length` + `crc32` only.
10. Never run blargg or the TAS harness without being asked (minutes; upstream's
    gates, not this project's).

## House rules

- Check `git status` once at session start; work from the known state.
- Don't re-run tests that already passed — same binary, same inputs, same result.
- Don't re-read files you already read; move on.
- Track multi-step work with the session todo list; tick on verification, and
  commit when a todo item is verified — not when it feels done.
- **Never stop to narrate mid-task.** The next tool call is the message; reply
  only when done, blocked, or waiting on a user decision.
- If a test times out, shrink it — don't retry longer on the same approach.
- Never cite a `tmp/` capture as evidence in a tracked file; cite the vector +
  the number, or the tool that derives it.
- Bug fixed? Encode the lesson as a rule in the right doc, delete the narrative.

## Verify a change

- `game.toml` change → `cmake --build build-cycle -j$(nproc)`, then TAS diff
  (advisory — this game is random; red may be RNG, not regression).
- Anything else → **[docs/verification.md](docs/verification.md)**; pick the
  section for your mod/area. State bytes (`diff_tas.py`) decide; pixels don't.
- Translating/localization → check both builds + `tools/text/check_translation.py`.
- Windowsed replays and headless replays are **different machines** — analyse a
  capture where it was made ([docs/known-issues.md](docs/known-issues.md)).
- One `nes_game` per mod catalog; `build-cycle/mods/state.toml` is shared state.
- **Match on surgical gates, not vibes.** A gate that prints nothing measured
  nothing — check it ran before believing it's green.

## Quick references

- **Keybinds:** A=Z, B=X, Select=\, Start=Return, arrows=d-pad (P1); gamepad A=a,b;
  B=x,y; Select=back; Start=start. Escape = launcher/menu; Tab = fast-forward;
  F8/F9 = save/load state; F11/F12 = fullscreen/screenshot.
- **Hook sites (12, content-keyed):** `$A2F7`/`$A330` (cursor bumps), `$96B9`
  (damage numbers), `$A394` (block copier), `$E378` (cull target), plus `$8483`,
  `$8302` (widescreen margins) — all in `src/game.toml`, resolved by CRC32. JP
  addresses move; see `sdb_site_addr()` in `src/sdb_host_extras.c`.
- **Vectors:** `sdb_idle` (flicker), `sdb_throw` (stress), `sdb_sweep` (full
  world), `sdb_pan` (camera pan), `sdb_bar` (court input, start after 594),
  `sdb_beanball` (state `$00` parking), `sdb_16x9` (split character),
  `sdb_stale` (stale sprites), `sdb_jp*` (JP translation). All replay in a
  **window**, never headless.
- **Reproducing a bug:** find the **first divergent frame** vs MesenCE
  (`diff_tas.py`), classify the layer (codegen/runner/config/game logic), fix the
  source not the symptom. A green build is weak evidence — state bytes
  (`diff_tas.py`) decide; pixels don't.

## Where things live

| Doc | For |
|---|---|
| [`README.md`](README.md) | players & contributors; release info, ROM specs |
| [`docs/README.md`](docs/README.md) | docs index — current vs historical |
| [`docs/research.md`](docs/research.md) | the deep record, §1–§42 — every measurement behind a claim |
| [`docs/plan.md`](docs/plan.md) | the open-issues list and current position; decision rationale keyed to item numbers |
| [`docs/verification.md`](docs/verification.md) | the gate manual — per-mod checklists, MesenCE harness, frame comparison |
| [`docs/known-issues.md`](docs/known-issues.md) | environment/process pitfalls, verified engine facts, capture traps |
| [`docs/diorama.md`](docs/diorama.md) | diorama (2.5D) mod plan, profile, gates and traps |
| [`tools/README.md`](tools/README.md) | every tool, one line each |
| [`docs/mesen-lua-api.md`](docs/mesen-lua-api.md) | MesenCE Lua API reference for oracle probes |
| [`tools/release/README.md`](tools/release/README.md) | the release chain |
| [`patches/README.md`](patches/README.md) | engine patches & what landed upstream |

## Environment essentials

- `venv/` (nesasm only; pip broken) for nesasm; system `python3` (Pillow+numpy)
  for analysis; never mix.
- MesenCE binary is prebuilt (`external/mesence/Mesen`); headless oracle runs
  need xvfb-run + the settings.json **beside the executable** (see research §16, §23).
- Repo path contains a space — **quote every path expansion**; arrays for
  program+args.
- Build wipes `build-cycle/mods/state.toml` (features all off) — restore yours.
- ROM files are gitignored; never committed; never in artifacts.
- Captures: `--present-every 1` or counters are meaningless; `--ram-init zeros`
  on every comparison run.
