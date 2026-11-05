# Project Plan — Super Dodge Ball NES Recompilation

> **How to read this file.** This file carries only what is open, in progress
> or deferred, plus the current position. Completed items and decision records
> live in [`research.md`](research.md) (measurement rationale, "what was tried
> and rejected") and [`README.md`](README.md) (docs index). Bug
> narratives live in [`research.md`](research.md); gates live in
> [`verification.md`](verification.md); environment pitfalls live in
> [`known-issues.md`](known-issues.md). Item numbers are stable IDs and are
> never reused; `13` was renumbered from a duplicated `22`.

## Where Things Stand

- **Backend**: cycle-accurate (`./build_and_run.sh` → `build-cycle/nes_game`), the
  only play path. **Both cartridges build and run with all mods**: the Japanese
  original (`SDB_ROM=jp`, `src/game.jp.toml`, `build-jp/`; hook sites resolve by
  content CRC32; the same gates as the USA build). The legacy runner is retired.
- **Verification**: TAS 400 frames reach team select with RAM/OAM/palette/CIRAM
  byte-exact vs Mesen (advisory — this game is random); blargg CPU 25/25.
- **Engine**: three patches landed upstream (PRs #66, #67, #69); five strictly
  additive patches remain local (`patches/001`–`005`) — see
  [`patches/README.md`](../patches/README.md).
- **Release**: v1.0 published; both cartridges build and verify on this machine.
- **Mods**: flicker fix, widescreen (margin sprites + reveal), PPU overclocking,
  diorama, CRT/composite, upscaler — all off by default; cheats via the in-game
  menu; the JP build ships a fan English translation, **in progress** (item 27).
- **Frontier**: the margin gates' recorded baselines are not believable
  (item 19); the §20 split-character camera term is the largest open technical
  item; the translation is actively being extended.

## Open Items
0. **Cross-region play and 4-player Bean Ball** — the 4-player code is **found**: `GEUOLZZA`, an 8-char Game Genie that enables the hidden 4-player Bean Ball mode on either cartridge (documented on The Cutting Room Floor and in OpenEmu's FCEU-Core source). It is in `cheats/Nekketsu Koukou Dodgeball-bu (Japan).cht`, ships disabled, and loads on the JP build — the decoder reports "if the byte at `$92BB` reads `$02`, the CPU reads `$04` instead", which is the substitution the code specifies. Cross-region play (a USA build loading the Japanese ROM and vice versa) is still not done: the launcher refuses it by design, and the mod identity is the build's own payload CRC. **Launcher Famicom styling does not exist upstream yet** — recomp-ui's `"FAMICOM"` alias maps to the NES profile (`kSystemProfileNes`), so the JP build shows the NES controller and NES branding in the launcher. Both need upstream contributions in recomp-ui; the submodules are never edited in place. Nothing else is known for the Japanese cartridge — no health, lives or score codes exist in any public database, and the USA file's thirteen RAM addresses are not carried over, because a cheat sheet for a different machine is worse than none.

1. Court BG past team-select — substantially verified on cycle: `tas/vectors/sdb_throw.input` plays matches end-to-end (throws land, digits show, menus render correctly, 8000-frame stress clean). What remains is the full-movie TAS path (TASVideos #4976 actually *wins* rounds — needed for level-switch screens), still open.

2. **Propose 002 S-latch guard upstream** — the legacy 002 S-latch guard is the only one still open (~~006 PPU-overclock MMC1 gate~~ landed upstream as PR #66).

   **Symptom:** interpreter RTS after native JSR lifted S +6..+48/call, clobbered `$0106` to `$90` (polls died), corrupted A into the MMC1 bit-bang (bank-8 `$8003` miss), BRK slides (`$0001`/`$00A2`/`$0600`).

   **Root:** native C calls push no 6502 return address; the `$86C2 JMP $07B4` RAM trampoline runs via interp dispatch whose terminal RTS pops 2 live-caller bytes per trampoline (3/frame).

   **Fix** (`002_interp_ram_dummy`): in `nes_interp_dispatch_bank`'s RAM/SRAM path, pre-push a dummy 6502-stack pair before `interp_run`, strip on exit if untouched — terminal RTS consumes dummies, S restored exactly.

   **Evidence:** post-fix `$0106` clean, balanced S, 0 misses, 0 BRKs (research §19.1). Patches 003 (companion clamp), 004 (game-specific tunnel), 005 (watchdog taste) lapse.

   **Status:** proposed upstream; on acceptance or legacy-drop, delete local copies (already removed from tree).

11. **Flicker follow-ups** (not blocking): the mod draws sprites with no scanline evaluation at all, so it also drops the NES 8-per-scanline rule — real hardware behaviour some may want kept, which would be an `[[option]]` on the same feature rather than a second package. OAM slot 0 carries attr `$23`, bit 5 set, and the blit resolves it against `cyc_frame_bg_opaque()` the way `cyc_render_sprites` does. The multiplexer above is *also* real hardware behaviour: blitting all of OAM over the sprite-free background reproduces the machine's own picture to 4 px over 387 live frames, every one of them the machine dropping a lower-priority slot under a transparent one.

18. **An instant win / skip-stage cheat** (research §32, **OPEN — and read the section before spending time on it**). Four hypotheses were tried and **all four refuted by measurement**: freezing all six P2 energy bytes at 0; one-shotting those same bytes instead; freezing the match clock `$0754` at 0; forcing the stage counters `$007A`/`$018A`. One measurement explains all four at once: with all input stripped from frame 700, `$0754` still expires at **frame 2809, the same frame**, so the match is a fixed ~37-second scripted sequence with no early exit, and a freeze removes the transition any comparison would watch for. The win check is still real — in that same run `$018A`/`$007A` never move, so the game decides at the end whether you advance. RAM poking cannot reach it because `$0754` and `$0532` have **zero occurrences as operands in the ROM**: the game reaches that state through an indirect pointer, so "find the code that touches `$0754`" fails at step one. **What is needed:** resolve the pointer, read the comparison at the code that uses it, and then the engine's ROM read substitution is the right tool (a comparison has an immediate operand, read at run time). A 756-candidate brute-force search was costed at three hours and **deliberately not run**, because no strictly monotonic countdown exists in any of the 2048 bytes and the apparent ones are wrap-around counters.

    **Note before picking this up:** save states already deliver the stated need — jump to any stage instantly, with no cheat, no guest state, and nothing to go stale. This item is only worth doing to have it *as a cheat*, and that is the expensive version of the problem, not the easy one.

19. **The margin gates cannot currently be believed — three of them do not reproduce their own recorded baselines** (research §34, "Four things the gates got wrong"). Found while gating the Bean Ball margin fix (item 14), and **none of it is caused by that fix** — every one of these fails identically on the build before it. They are open because a gate that reports a red nobody can explain trains people to ignore red.

    1. **"The machine's 256 columns must differ by 0 pixels" has never been true.** Measured on the committed build, 400 frames of `sdb_sweep` at 16:9 with the reveal on: band 0-14 **13229 px**, right seam 248-255 **3338 px**, and **136 px inside the machine's own run on six frames of 400**. The first two are the feature working — the revealed band exists to be drawn, and the right seam exists because the machine clips at 255. **A gate that cannot pass cannot have been run.** `tools/widescreen/native_cols.py` is the replacement: it reports the three regions separately and fails only on the third. **The number to compare across builds is 136 — it is 136 both before and after the Bean Ball fix.**

    2. **`dupes.py` fails on the committed build.** 574 stacked pairs on `sdb_sweep` and 934 on `sdb_pan`, against `--max-stacked 500` and a baseline recorded in the verification manual as 37 follow / 367 locked. 0 same-row clusters and 0 drifting on both, so it is not the doubling artefact the tool exists for — but the quoted baseline does not reproduce over a 1168-frame follow-mode window.

    3. **`margin_track.py` does not reproduce either.** 20 anomalies on `sdb_sweep` and 12 on `sdb_pan` where docs/verification.md ("Verifying the margin sprites").

    (2) and (3) are most likely the same root cause: **the baselines were taken over a frame range nothing records**, and the documented command reproduces a different one. **Fix, in order:** state the frame range in the tool's own output and in docs/verification.md; re-run both on the committed build to establish what they actually report; then set `--max-stacked` and the pass criteria from *that*, not from the older numbers. Until then neither tool's verdict means anything, and the Bean Ball fix's "no regression" claim rests on the **pre/post comparison**, which is sound precisely because it does not depend on the baselines.

    A fourth, smaller one: **`--present-out` indexes one frame ahead of the trace**, so a capture file's native block sits at `x0[N-1]` or `x0[N]`. The first version of `native_cols.py` hedged by taking the union of the two windows, which is wider than the block and reported 35 failures that were entirely band and seam. It now takes the union **and** requires the narrow reading to be clean, so being off by one cannot make it pass. Any other tool pairing a capture with a trace line needs the same care.

20. **The margin's split character: one class fixed, a bigger one open** (research §35). A played 16:9 session showed a player **torn in half vertically** for a few frames — the machine draws one half of a character and the margin draws the other, and the two are not eight columns apart. The character is the first one right of player 1, on the far side of the court: it straddles the machine's 256-column edge, so it is **one sprite drawn by two renderers**.

    **The object's own movement — FIXED and shipped.** The margin placed its half from the display record read **live**, while the machine's copy of the same sprite is **frozen** at the emission that produced it: the game rewrites the record every frame and an object's sprites every four. The record therefore ran ahead of the picture, and the two halves came apart the moment the character moved. The fix is one field and one helper — **the anchor is taken at the capture, not at the draw** — and it is measured: the tear is gone at the pixel level, the guest is byte-identical, the machine's own 256 columns are unchanged (0 px inside the run), `dupes.py` and `margin_track.py` report what they reported before, and 99 of 1459 frames of the replay changed. **21:9 is not different**: the old build drifts identically at 21:9, so a session that shows it at 16:9 and not at 21:9 is a different run, not a different aspect.

    **The camera's movement — OPEN, and it is the larger half.** The disagreement between the two copies has a second term: `camera at the emission − scroll now`, which is zero when the camera has not stepped and **one camera step (6-7 columns)** when it has. Over the session's vector the shared-character parts that disagree break down as **33 from the object's movement (now 0) and ~400 from the camera**. This is the frame-552 collapse, and it is the same tear with a different cause.

    **Do the three pieces in this order, and gate each one:**

    1. **The ownership map has to answer the question the picture asks.** `sdb_ws_build_owner` is built from the machine's **fresh** frame, but with the flicker mod on the presented sprite layer inside the native 256 is the mod's **published list, one build old**. "The machine painted here" (fresh) and "the picture shows something here" (one build old) are different questions, and the margin's blit clips against the first while painting into the second. **This is the blocker**: with the accumulator placement a part lands on a column the map calls owned, the blit skips it, and the picture shows background there anyway — **the sprite vanishes**. Measured: a player's head missing at sweep frame 225, 247 px at the right seam and 44 px at the left band. It is **not** the flicker mod alone (a control with the flicker feature off shows the same head missing), so the flicker mod is a party to the mismatch, not the cause. **Unpinned**: the placement was identical in all three builds — same columns, rows and tiles — so the difference is in the *paint*, and it is not explained. **Crack that first**, and the symptom to look for is a sprite *vanishing*, not one in the wrong place.
    2. **The per-object flag**: "the machine drew part of this character", so the accumulator is used for the characters that can tear and the live position for the ones only the margin draws. The build counter was tried as the discriminator and is fragile — the flag has to survive a list boundary without being clobbered by a capture that arrives before the emission that sets it. **A character the machine draws none of must keep the live position**: on the accumulator, object 3 was emitted at frame 544 and not again for 880 frames while the camera walked 108 → 40, and it ended up drawn **68 columns** from where it was.
    3. **The accumulator placement** for the shared objects, which is what removes the camera term.

    The instrument is `tools/widescreen/basis_check.py` — a report, not a gate: it splits the shared objects from the margin-only ones and shows where each was placed, so the camera term can be counted rather than argued about. **Any change to the margin's placement has to be gated with the flicker mod ON as well** (§28's lesson, and the second time it has cost something).

    The vector the session produced is committed as `tas/vectors/sdb_16x9.input`, so the replay side is reproducible. A headless replay is a different machine from frame 4 (§33), so it is a before/after instrument on one machine, not a substitute for the window.

    **PARTLY SHIPPED (2026-10-22, research §36).** Three of the margin's questions are now asked **in the machine's own columns** rather than at the margin's placement, which is the camera term itself: a part standing in the **revealed band** is drawn at the OAM column the game wrote to it (the band's copy is a completion of the machine's copy, so it belongs at the same column), and the **retirement** test asks the ownership map where the machine painted rather than where the margin placed. Measured on a played capture: the ball's left half, which the machine held at OAM X 7 while the margin drew a second copy of it at column 0, is now one ball; and the machine's own 256 columns are untouched (0 px inside the run, pre against post, 400 sweep frames). The gate is `tools/widescreen/gate_margin.sh`, a pre/post harness, because the margin's recorded baselines do not reproduce (item 19). **What the camera term still needs** is the ownership map answering the question the picture asks (piece 1 above) and the per-object flag (piece 2) — the placement of a **margin-only** object is unchanged and still drifts with the camera, which §35 measured at 68 columns.

27. **The fan-made Japanese→English translation — in progress; the mode ships, coverage does not (research §42, §42.4).** The Japanese cartridge has no English release, so the English here is written for this project; the USA build's own text is already English and this does not touch it. The font patch and the sidecar's 269 entries cover the story-mode flow, the rosters and the match HUD; the full 33,500-frame played vector shows no Japanese text surviving outside the title-screen logo and the boot frames. What is left, found by playing the JP build and captured by the owner's own recorded vectors (all committed under `tas/vectors/`):

    | screen | vector | what is untranslated |
    |---|---|---|
    | stage menu transition (DIFF: layout) | `sdb_jpdiff.input` | the `DIFF:` label, to become **DIFFICULTY** per the owner's request, and the value — the existing 10-cell `DIFFICULTY: NORMAL` entry is dead (the 5-cell `DIFF:` entry is applied first and rewrites cols 10-14); EASY exists at col 17 (`4:5b43c52c`), NORMAL `3:84c13c38` and HARD `6:3768e269` need their own col-17 entries |
    | stage cards | `sdb_jpstage_normal.input`, `sdb_jpstage_hard.input` | the difficulty value (ふつう → NORMAL, むずかしい → HARD) — same runs as above, same fix |
    | Bean Ball menus | `sdb_jp_beanball.input` | the header at row 3 (`15:1e094aac`), NEKKETSU KOUKOU at row 7 (`8:98ceafce`), the select header at row 4 (five runs: `4:e4629375` `4:57b6ca3c` `1:18b82d07` `3:ffeeccd3` `4:4f26d78c`), the six names at rows 11/17/23 on both sides (roster CRCs: KUNIO `fe9be1b7`, HIROSHI `26a196e8`, KOSHI `81d7644c`, ICHIROU `25c6212d`, SHINICHI `da4997a8`, MITSUHIRO `c74866c8`) |
    | 2-player (VS) mode menus | `sdb_jp_vs2p.input` | the header at row 3 (`5:f9192e33` + `4:7311475e`), the eight stage names at rows 9-23 on both sides (column heads `9:ea6d6b0a` / `8:98ceafce` at row 7, then the story-mode CRCs `ff2a9c9b b2afb896 ae1ae1d0 ad6b8d3d ca616706 e3c01f29 404f86c6 44c2fa74`), and the right-hand column at rows 14-19 col 18 in the mirror match (the player's own team — the roster's runs there, not the mirror-match col-18 entries, which are dead on this screen) |

    The stadium-course vectors are inert against this work: these are menu populations, only reachable by playing into them, which is why the repro vectors exist and why they are committed. Headless JA frame-logs of these short menu vectors reproduce the users' screens, so the work is gateable with `tools/text/check_translation.py` (correctness) plus `tools/text/find_untranslated.py` (coverage) on the same five logs; the runs were made with `--cheat '043B:00;0403:00;03CB:00'`, which must match for the comparison to mean anything. The unfinished entries are deliberately not in the sidecar yet — writing them needs the run length and CRC-32 taken from the JP frame-log, and the whole point of the gate is that the numbers be measured, not guessed.

## Completed items

Decision rationale for completed items lives in [`research.md`](research.md),
keyed to the original plan item number. Brief status:

- **3** Widescreen — shipped (`super-dodge-ball.widescreen`, opt-in). Rationale:
  research §25.
- **3b** Camera lock — built, default off. Rationale: research §28.
- **4** Sprites in the margins — shipped as part of widescreen. Rationale:
  research §26.
- **5b** Diorama — shipped (`super-dodge-ball.diorama`, opt-in). Details:
  `docs/diorama.md`.
- **6** Patch 006 gates — landed upstream as PR #66.
- **7** PPU overclocking — shipped (`super-dodge-ball.ppu-overclock`, opt-in).
  Rationale: research §23.
- **8** VSync — shipped as launcher Graphics setting. Rationale: research §24.
- **9** Picture filters — shipped (`super-dodge-ball.crt`, `super-dodge-ball.upscaler`,
  both opt-in). Rationale: research §38.
- **10** Docs reconciled to cycle.
- **12** Sprite judder — resolved, it is the game's own cadence. Rationale:
  research §27.
- **13** Stale sprites in the margin — fixed. Rationale: research §36.
- **14** Bean Ball margin fix — fixed. Rationale: research §34.
- **15** Presented sprite layer one build old — fixed. Rationale: research §26.
- **16** Menu ghost — fixed (`sdb_page_clear()`: all 64 OAM slots hidden → present
  nothing). Rationale: research §26.
- **17** Cheat support — shipped (`src/sdb_cheats.c`, all four code kinds).
  Rationale: research §32.
- **21** Release 1.0 — published; both cartridges build and verify on this
  machine. Release reasoning: `tools/release/README.md`.
- **22** Windows cross build — done, mingw-w64 from Linux, no ROM leaves the
  machine. Details: `tools/release/README.md`.
- **23** Band-limited audio — shipped (patch 003, opt-in). Rationale: research §37.
- **24** Margin's clock and depth order — fixed. Rationale: research §39.
- **25** Mod toggle blank — fixed (activation pass runs all reset callbacks).
  Rationale: research §26.

## Deferred

**Item 26 — the TAS tools ↔ demo system bridge.** Future work, not started:
optional `record_trace=1` / `screenshots=1` flags on `demo_start` to embed
trace/PNGs in the `.sdbdemo` archive. The decision record (why the two systems
stay separate) is in [`research.md` §26](research.md) and the direction is in
this file under item 26. No deprecations — the tools serve different jobs, and
the enhancement direction is to optionally embed trace + screenshots in
`.sdbdemo` archives.
