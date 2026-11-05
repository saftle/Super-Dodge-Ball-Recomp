# Super Dodge Ball NES Recompilation — Project Plan

> Cycle backend is the default and only play path. Team-select verified byte-exact vs Mesen; blargg 25/25. Flicker fix **shipped** for all causes (opt-in mod until a full playthrough is tested). PPU overclocking **shipped** (opt-in mod; deliberately changes timing). Widescreen **shipped** (opt-in mod, 16:9 / 21:9 / 32:9), and its margins now carry sprites as well as court. Margin sprites found by a *played* session rather than a script — `--record-input` + `tools/play_record.sh` (item 4, research §26) — and the last of them, a duplicated sprite at the seam that flickered while the camera panned, turned out to reproduce **headlessly on `sdb_pan` all along** (research §26). The sprite judder while the camera pans is **resolved and it is the game's** — MesenCE reproduces the same two-frame offset, so nothing here is broken (item 12, research §27). **Cheats shipped** (item 17, research §32): RetroArch `.cht` files with all four code kinds including Game Genie, which needed a new engine primitive (a ROM read substitution, upstream PR #69). The **instant-win cheat is not solved** (item 18) and four attempts at it are refuted by measurement — read that item before spending time on it; save states already deliver what it was wanted for. **No** open question left unattributed: the Bean Ball sprite-list degeneration (item 14) is **fixed** — the game does emit fewer sprites, and the margin was capturing them and discarding them because record byte 0 is the object's state byte, which the game parks at `$00` while still emitting (research §34). **The margin gates are not currently believable** (item 19): three of them do not reproduce their own recorded baselines on the committed build, which is worth knowing before quoting any of their verdicts. **The Japanese build has a runtime English mode** (item 27, research §42): the kana font is patched to Latin and 269 runs are substituted at frame end, default Japanese. Coverage is partial — the Bean Ball menus, the 2-player menus and the stage-card difficulty values are still untranslated. **The margin's clock and depth order are fixed** (item 24, research §39): the margin's capture is one frame ahead of the picture, which is what doubled a character and lost a body row, and its depth order was its record-slot order, which is not depth -- the court is drawn in perspective, so the character lower down the screen is in front. **A split character in the margin is fixed** (item 20, research §35): a player torn in half where the machine draws one half of a character and the margin draws the other, because the margin placed its half from the display record read live while the machine's copy is frozen at the emission — the anchor is now taken at the capture. **The win transition's garbled trio and ball are fixed (research §40)**: both mod sprite layers cached tile indices across frames and the transition remaps CHR under them — indices are stamped with a CHR epoch (one 64-sample fingerprint per frame, at frame begin) and refused wherever their context is dead, the stale parts leaving the margin store in the same pass; when the whole published list dies the mod's layer stands down for the frames the guest re-emits on the new bank. Guest untouched (`--frame-log` byte-identical at an unchanged cycle count on sweep and throw); the parked trio is simply not shown during the sequence, the user's accepted fallback, since the guest never re-emits it and there are no frames to animate. The **camera's** movement since the emission is the other half of the same disagreement and is **open**: it is ~400 parts against the 33 just fixed, and it needs the ownership map to answer the question the picture asks first. Item 15 is **fixed**, and so is the seam offset it left behind. **Audio is band-limited now** (patch 003, research §37): the old per-sample box average aliased mixer edges above 24 kHz into the audible band — a 30 kHz component survived as an 18 kHz alias at **23%** of its amplitude — and SDB selects a clean-room 65-tap windowed-sinc synthesizer at power-on. Pitch, channel clocks, the mixer and the analog output stage are unchanged; legacy stays the engine default, and `SDB_AUDIO_SYNTH=legacy` is the same-binary A/B. Frontier: full-movie TAS vectors (level-switch screens).

## Where Things Stand

- **Backend**: cycle-accurate (`./build_and_run.sh` → `build-cycle/nes_game`, upstream `runner/cyc`). Stock ROM on accurate timing. **Both cartridges build and run with all mods**: the Japanese original (`SDB_ROM=jp`, `src/game.jp.toml`, `build-jp/`) is a first-class target, its hook sites resolved by content key rather than address, and it passes the same gates as the USA build (AGENTS.md, "Japanese version"). Three presentation/timing mods live in `src/sdb_host_extras.c`: the character-flicker mod (truncation half presentation-only; the culling half makes the guest emit sprites it had dropped, so its timing shifts slightly), the PPU-overclocking mod (deliberately changes console timing so the guest runs faster) and the widescreen compositor (presentation only; the guest is never touched). A **fourth**, `super-dodge-ball.cheats`, lives in its own `src/sdb_cheats.c` because it is a different kind of thing: it *writes* guest RAM. It reaches the player through the in-game menu (Escape → Cheats), not the Mods screen — the Mods entry only says the game has cheats. **Audio** is the engine's opt-in band-limited synthesizer (patch 003, research §37), selected by this game at power-on; the legacy box average remains the engine default and `SDB_AUDIO_SYNTH=legacy` selects it in the same binary. VSync is a launcher Graphics setting (upstream PR #67), not a mod. **The JP build also has a runtime English mode** (item 27, research §42): opt-in, off by default, `--language english` or the launcher's LOCALIZATION → Language row (patches/005); the USA build ignores the option. The legacy runner is retired (files removed 2026-10-02; the pre-squash history survives in this repo's `refs/stash` and in `~/Documents/backups/superdodgeball-private-backup.bundle`; game knowledge preserved in research §§18–19). **A mod-toggle reset bug is fixed** (item 25): a toggle of any feature ran a full activation pass and wiped the margin capture store; it now survives a paused re-apply.
- **Verification**: TAS 400 frames reach team-select with RAM/OAM/palette/CIRAM byte-exact vs Mesen from boot (`tools/tas/`); blargg cpu tier 25/25 (20 RAM-text PASS + 5 screen-confirmed).
- **Upstream**: maintainer is moving to cycle-default; legacy goes antiquated. Our migration is done early. **The three engine changes this project used to carry as patches have landed upstream** — MMC1 PPU overclocking (PR #66), window VSync (PR #67) and the ROM read substitution that Game Genie needs (PR #69) — so the submodule pin is past them. `patches/` now carries **five active, strictly additive changes**: `001`/`002` (two opt-in profile fields for the diorama), `003` (the opt-in band-limited audio synthesizer, legacy default), `004` (the game-UI overlay hook the demo system's replay browser uses) and `005` (the launcher's Language row for the JP build's English mode). See `patches/README.md`. The legacy 002 S-latch guard is drafted below.
- **Frontier**: court BG past team-select is unverified on cycle.

## Open Items
0. **Cross-region play and 4-player Bean Ball** — the 4-player code is **found**: `GEUOLZZA`, an 8-char Game Genie that enables the hidden 4-player Bean Ball mode on either cartridge (documented on The Cutting Room Floor and in OpenEmu's FCEU-Core source). It is in `cheats/Nekketsu Koukou Dodgeball-bu (Japan).cht`, ships disabled, and loads on the JP build — the decoder reports "if the byte at `$92BB` reads `$02`, the CPU reads `$04` instead", which is the substitution the code specifies. Cross-region play (a USA build loading the Japanese ROM and vice versa) is still not done: the launcher refuses it by design, and the mod identity is the build's own payload CRC. **Launcher Famicom styling does not exist upstream yet** — recomp-ui's `"FAMICOM"` alias maps to the NES profile (`kSystemProfileNes`), so the JP build shows the NES controller and NES branding in the launcher. Both need upstream contributions in recomp-ui; the submodules are never edited in place. Nothing else is known for the Japanese cartridge — no health, lives or score codes exist in any public database, and the USA file's thirteen RAM addresses are not carried over, because a cheat sheet for a different machine is worse than none.

1. Court BG past team-select — substantially verified on cycle: `tas/vectors/sdb_throw.input` plays matches end-to-end (throws land, digits show, menus render correctly, 8000-frame stress clean). What remains is the full-movie TAS path (TASVideos #4976 actually *wins* rounds — needed for level-switch screens), still open.

2. ~~Propose 002 S-latch guard upstream~~ (draft below), and ~~006 PPU-overclock MMC1 gate~~ — **006 landed upstream (PR #66)**. The legacy 002 S-latch guard is the only one still open.

3. ~~Widescreen~~ — **DONE.** `super-dodge-ball.widescreen`, opt-in, off by default. No engine patch: the cycle backend already ships the widths (`common/nes_video_geometry.h` — 426/560/854) and the compositor API. One compositor in `src/sdb_host_extras.c` fills the margins from the nametable, CHR, palette and the frame's own per-line scroll; the stock 256 columns are copied back over the centre so they stay pixel-identical to the unmodded game, and a per-frame seam check against `cyc_render_background()` pillarboxes anything that fails (so title screens and menus fall back for free). Reconstruction agrees with the machine to 1-2 px of 61440. Enabling it also reveals the 8 blank left-hand columns the game hides with PPUMASK (blank in 2112/2112 measured frames); vertical is not offered because one wipe-transition frame uses those bands. `overscan` was a second feature and was **folded in**: the same compositor draws all three parts, so the combination the toggle permitted — widescreen on, reveal off — is a wide frame with a black band at its edge, which is the artefact widescreen exists to remove. Same call already made for margin sprites (item 4). `SDB_OVERSCAN=0` in the environment still forces the clip back for the gate 5 measurement. Margins past the court's own bounds are backdrop, and **those bounds are `[40,480)` — read out of the game, not fitted to it**. `$C3/$C4` is the camera (`$823E/$8246: SEC / SBC $C3 / SBC $C4`), clamped at `$E6AB` to `[$28, $E0]` = `[40,224]`, so the machine can only ever display `[40, 224+256)`. Two immediate operands, **no per-level table** — the first attempt measured the nametable's end-wall band instead, which was right on the stadium by luck and gave the London course *no* bound at all. That band's tiles are not the backdrop either: `$C0` is 70 set bits in CHR and renders an arch, which is what put a row of blue arches floating on black at both ends. The four bugs the seam check caught, the wideNES comparison, the overscan measurement and the camera-clamp bound are in research.md §25.
3b. **Camera lock** — **built, default off, needs playing** (research §28). `widescreen` gained a `camera` choice: `follow` (stock, and what every other baseline in this file was measured against) and `locked`, which makes the canvas a fixed window on the court instead of one centred on the game's camera. **An option, not a new package**, for the reason `overscan` and `margin-sprites` were folded in: the manifest format has no feature dependency (`MOD_PACKAGES.md` — features are independently enabled), so a separate feature would be enabled on its own and do nothing at stock width, which is verbatim the "feature looks like it did nothing" failure this project already paid for twice. The court is `[40,480)` = 440 columns and the camera is clamped to `[40,224]`, so at 21:9 and 32:9 the whole court is **already on screen at every camera position play reaches** (measured 102..180) — the panning adds motion and no information, and that is the whole argument. `native_x0` became per row because the game splits its scroll mid-frame (rows 0-47 hold scroll 0 and carry the skyline/scoreboard), so anchoring the whole canvas would slide the HUD 6-7 px a step. Gate `tools/widescreen/anchor_gate.py`: **339/339** at both aspects, one anchor value, 0 off-canvas frames, machine's own 256 columns identical on every frame; 1800 frames of `sdb_throw` give one anchor over 1752 composed frames; follow is byte-identical to the pre-change build on 701 frames. **Played once, and playing found two bugs no scripted gate could**: every menu rendered 132 columns left of centre (a menu's scroll is 0, which is outside the game's camera window, so the court bound does not describe it — the test is now `[40,224]`), and the health bars and names slid with the camera (the flicker mod's own `sdb_present` stamped all 240 rows at the court's single x0, while the compositor places the court and held bands at two). Both fixed and measured; the second took an alignment scan to pin down — at sweep frame 649, where the bands are 48 apart, the flicker-on run's rows 0-48 were the flicker-off run's shifted exactly +48, and are now **shift 0, 0 bytes differ**. **Lesson: every scripted gate here runs with the flicker mod off, and with it off the wide path copies the compositor's canvas straight through, so no single-mod gate can see a compositor bug that only shows with a second mod on.** **Open: it has been played once**, and a locked camera promotes the margin path from edge case to main screen, so §26's eleven margin bugs all get a bigger audience. A pre-existing asymmetry turned up on the way and is **fixed**: `--widescreen` on the CLI never enabled the clipped-column reveal, so it presented an 8-column black gutter the launcher path did not — the exact artefact widescreen exists to remove. The reveal now has one resolver (`sdb_ws_reveal_ask`), precedence **explicit `--overscan` → `SDB_OVERSCAN` → on**, stock width off. Both obvious shapes of that fix are wrong and both were measured: stamping the reveal from the `--widescreen` handler makes the two flags order-dependent, and reading `SDB_OVERSCAN` in the activation plugin regresses the A/B on the CLI path because the plugin does not run there (280 of 701 frames). Now **0 of 701** CLI-vs-launcher, 280/701 default-vs-`SDB_OVERSCAN=0`, and the camera lock re-gated after the change at both aspects (339/339).

4. **Sprites in the margins** — **DONE** (was the one part of widescreen not done), and then **audited to destruction**: eleven boundary/placement bugs, ten of them found only by recording and replaying a played session (`--record-input`, research §26). Part of the `widescreen` feature itself, not a separate toggle: a margin with no players in it is not a wider game. The `$0618` records were the wrong place to look: the game places every sprite in a **16-bit** screen coordinate (`$04/$05`, `$06/$07`) and *then* hides anything outside `[4, 255]` by writing Y=$F8, so the tile, flips, palette and both halves of the position are all computed and only the byte truncation at `$84A1` discards it. Two hook sites (`$8483` the strip walk, `$8302` the three single-sprite emitters — same cull, different tile source), read at the game's own decision, plus `$8231` for the object index. **40% of objects are off-screen in every measured frame.** Presentation only, proven: a `--frame-log` with the feature on is byte-identical to it off (RAM/CIRAM/OAM/palette/picture) at an unchanged cycle count on all four vectors, with and without overscan, and the presented machine columns differ from a `--margin-sprites 0` run by **0 pixels** on every frame at 16:9, 21:9 and 32:9. No new `cycle_seed_file` line was needed — `$8483` is in the routine `$821E` already seeds.

   What took the work was not the capture but **placement**. Six artifacts, all
   boundary artifacts, all needing the camera to move: players blinking out (most
   off-screen objects are not on `$067C` at all, so nothing measured in emissions
   survives as a lifetime), a stripe missing through a sprite (the accumulator's
   bias of 4 applied twice), doubled players, a headless body at the edge (the PPU
   hides eight columns the game never culls, and with the reveal drawing them
   the band has to draw them), a fragment instead of a character (one `$8231`
   visit emits four of a character's eight sprites), and an older animation frame
   pinned in the band. The basis is `cyc_render_line_scroll_x` — but *not* only
   that, and getting that wrong cost the eighth bug: on about a quarter of the
   camera-stepping frames a whole object sits **exactly one camera step** from the
   machine's copy of it, which is the seam doubling, and `margin_track.py` cannot
   see it because it audits the margin against itself. Fixed by moving such an
   object onto the machine's columns. The gate went through two shapes: first the
   disagreement had to be exactly the camera step (which admitted a crowd
   mismatch and refused the real d=0 case), now any object sitting wholly outside
   the machine's columns is corrected and anything straddling them is left alone.
   Three more edge bugs followed in the same area — a whole character blinking on
   the culling flag the identity check mistook for a recycled slot, a 4 px join
   with the camera still, and a 1 px row leapfrog — all in research §26. The audit
   is `tools/widescreen/margin_track.py` — **one `cshift` on the sweep (eyes-on,
   exit 0), none on the pan vector** — and the gate that actually found the first
   of these is the whole-object delta table in research §26. Research.md §26.

5b. **Diorama (2.5D tilted-floor view) — DONE** (`super-dodge-ball.diorama`, off by default, opt-in, integer `pitch` 5–85 default 35). A 2.5D tilted-floor view through the engine's own voxel renderer. Presentation only: byte-identical `--frame-log` with it on vs off. Runs at stock width and on widescreen's composed canvas (wide margins become sky below row 48, top band restored full-width in our unit). Three bugs found and fixed during the work:
  - **Second-`init()` margin collapse**: `enable()` ran twice in a launcher session (activation + the `--diorama` option), and the second `init()` requested the video margins for `output_margin` (0,0), collapsing widescreen 426 → 256. Fixed by forcing `set_enabled(0)` first.
  - **Centred-origin sampling bug**: the court camera moves the native block, and the scene sampled the wrong window. Fixed by sampling from `cyc_render_native_origin()`.
  - **The "shadows" sweeping the court**: the machine's PPUMASK clip columns (8 black columns) in the floor, magnified by the perspective into a diagonal band. The "shadows" under the characters were holes in the floor — the adapter's sprite mask substitutes the cell's dominant colour, and a fully masked cell falls back to the backdrop. Fixed by putting the machine's sprite-free background under the sprites.
  - **The objects the game culled**: the engine draws one card per OAM entry, and a culled object had none — it lay down in the floor and flipped between lying and standing. Fixed by handing the flicker mod's presented list to the scene and putting the entries the machine isn't holding back into the presentation's OAM copy, so they stand.
  - **A character's pieces only group into one card when they touch within one pixel**: the engine's rule is that plus the OAM index distance; Super Dodge Ball's animation moves rows apart (a downed pose puts the second piece 16 rows below the first), so those groups broke and the character became a pile of separate 8×8 cards. Fixed by supplying the game's own grouping rule through the engine's `sprite_connect` hook.
  - **Two additive engine patches** (`patches/001`, `patches/002`), both strict no-ops for any other game: `suppress_sprite_shadows` (the contact shadows read as four separate dark blocks under a 2×4-piece character) and `keep_sprite_pixels` (the mask substitution is what put the dark blocks in the floor).
  - **Tooling**: the launcher rewrites `build-cycle/mods/state.toml` on exit, so a capture's feature selection drifts between sessions. `tools/play_record.sh` now writes its catalog where the window reads it, and the trace's `flicker:` line is the check that it took.
  - **Known limits**: the court does not fit under the court camera (the scene's world is the machine's 256-column screen, 440-column court); the ball pulls away from the player (no per-sprite depth control); the background no longer occludes the sprites (flat floor in v0, stage-3 relief). `docs/diorama.md` is the plan, the profile and the gates.

6. ~~**Run the gates on patch 006 before it lands.**~~ — **landed upstream (PR #66); the gates were run on the upstream build instead.** A submodule change is exactly when both are wanted: TAS 400 + `diff_tas.py` (must stay MATCH) and blargg cpu 25/25. Not yet run — AGENTS.md says ask first. The change is strictly additive and the 600-frame stock run is byte-identical with and without it, but that is not the same as the full gates.

7. ~~PPU overclocking~~ — **DONE.** `super-dodge-ball.ppu-overclock`, opt-in, off by default (it changes console timing, so hardware parity must stay the default). Integer `[[option]]` so the launcher exposes the count. Works on mapper 1 because upstream took the change (PR #66). Measured: 2.0x cycles/frame, and the guest populates its display list on 565 of 800 frames vs 316 stock. Research section 23.

8. ~~VSync~~ — **DONE as a launcher setting** (it started as a `super-dodge-ball.vsync` mod and moved: vsync is host-global, and recomp-ui already had the Graphics row waiting behind `has_vsync`). Pre-boot Graphics → VSync toggle, persisted per-player in `config.ini` `[Display]`; upstream PR #67 carries it. Presentation only — guest clock untouched. Windowed `--exit-after 60` exit 0 both ways via the config key, and the launcher path is confirmed (Graphics → VSync → Play prints the vsync line). Research section 24.

9. ~~Resolution honesty~~ — **CHANGED, and the honesty is now measured.** The stock picture is still the machine's: no mod invents pixels that were not drawn. But there are now two *presentation* filters, both opt-in and off by default, and both change the picture's SIZE, so the window's own scale must be 1 (the filter is the scale). `super-dodge-ball.crt` is RCRness's CRT/composite filter, vendored (PolyForm Noncommercial, the same licence as this project; NOTICE.md) with one declared modification — the replication scale is a parameter, so the mask can be drawn at 1:1 over a picture the scaler already scaled. `super-dodge-ball.upscaler` is the pixel-art upscaler, one feature with a `kind` and a `scale`: EPX, implemented here from the published Scale3x/AdvMAME3x rule table and 3x only, MMPX, a transcription of Morgan McGuire and Mara Gagiu's **MIT** C reference and 2x only, plus xBR at level 2 or 3, a CPU port of Hyllian's **MIT** shaders (`src/sdb_xbr.c`) that honours 2x, 3x and 4x. **Not xBRZ**, because every xBRZ implementation in existence is GPL and this project is PolyForm Noncommercial (the Game Genie decoder refused the same trade); xBR is the MIT original xBRZ derives from, which is what made it usable here. Guest untouched: `--frame-log` byte-identical with either on, at an unchanged cycle count. Cost, measured: the CRT filter 10.3 ms/frame at stock (34 ms at 32:9), EPX 0.5 ms (0.8 ms at 16:9), MMPX 1.0 ms (1.4 ms at 16:9), xBR level 2 at 3x 6.7 ms (11.0 ms at 16:9), level 3 at 3x 9.2 ms (13.9 ms at 16:9), and 18.6 ms for level 3 at 4x on 16:9; the window under Xvfb, 300 frames, no screenshots: 55.4 fps plain, 28.6 with the CRT filter, 39.5 with EPX. The filters' cost is why they are off by default. Don't promise HD — promise a bigger picture with a mask on it.

10. Docs reconciled to cycle (README, AGENTS.md, plan, research §§21–25, harness READMEs); research §§18–19 stay as game-knowledge history.

11. **Flicker follow-ups** (not blocking): the mod draws sprites with no scanline evaluation at all, so it also drops the NES 8-per-scanline rule — real hardware behaviour some may want kept, which would be an `[[option]]` on the same feature rather than a second package. ~~The blit also ignores OAM attribute bit 5; this ROM never sets it.~~ **That was wrong and it is fixed**: OAM slot 0 carries attr `$23`, bit 5 set, and the blit was painting it over the court the machine leaves showing background through — 3 px a frame. It now resolves bit 5 against `cyc_frame_bg_opaque()` the way `cyc_render_sprites` does. The multiplexer above is *also* real hardware behaviour: blitting all of OAM over the sprite-free background reproduces the machine's own picture to 4 px over 387 live frames, every one of them the machine dropping a lower-priority slot under a transparent one.

12. ~~**Sprite judder while the camera pans**~~ — **RESOLVED, and it is the game's.** (research §27.) Visible in the **stock** picture, no mods: a player holds still for several frames then jumps, and the jump is not the same size as the court's, so he detaches from the floor and snaps back. The metric is `world_x = OAM X + $C3/$C4` for the player sprite (OAM y=143, tile `$20`): the player walks left one 6-7 px step and the camera walks right one 6-7 px step, so if the game did both on the same frame they would cancel and `world_x` would be constant. Measured, with the oracle run and one command:

    | | camera steps | sprite steps | N | world_x base | blips |
    |---|---|---|---|---|---|
    | cycle backend | 601, 608, 615, 622 | 603, 610, 617, 624 | **2, 2, 2, 2** | 207 | 15/34 |
    | MesenCE 2.2.1 | 603, 610, 617 | 605, 612 | **2, 2** | 207 | 6/20 |

    Same N, same base, same blip. **A second, independent emulator reproduces it exactly, so the two-frame offset is the game's own cadence and nothing here is broken.** Nothing to fix upstream and nothing to fix in a mod; §27 keeps the reasoning, and `tools/tas/judder.py` re-derives it in one command so nobody re-chases it.

    Two traps that cost most of the time, both recorded in §27. The harness had **never** been logging scroll — five of `mesen_tas.lua`'s state columns are `null` because the keys are namespaced (`ppu.xScroll`, not `ScrollX`), which is exactly what research §16 warns about; fixed in `7cfa35a`. And with the key fixed, **`ppu.xScroll` is still not the court's scroll** — it reads 0-7 through the whole pan while `$C3/$C4` goes 128→154, so treating it as the scroll gives a confidently wrong answer. The metric avoids both by using the game's own camera variable, which both sides already dump in RAM. Do not measure this by correlating pictures either: a column-SAD over the flat court locks onto the wrong feature.

    The sides agree at frame 600 (camera 134 on both) and diverge by 650, which is the known RNG divergence — so the usable window is 597-618, not the whole pan.
14. **Bean Ball: the margin was capturing the characters and then throwing them away — FIXED** (research §34). The symptom, the diagnosis and the gate results are all in research §34; this item is the state of play plus what is still open. **This retires the "does the game emit fewer or does the mod drop them" question — the game emits fewer, and the mod is not dropping anything.**

    ### How it presents

    Game mode **"bean ball"**, which lets you run across the **entire map** rather
    than a half-width court. It works in general — the failure is specific to
    **running from one end of the screen to the other**. On the capture it was
    found on, everything is correct through frame 829; from 830 sprites are
    progressively occluded, the upper-right one first, fully covered by 838, two
    more at 866, then the left of the screen, one fully covered at 883, the last
    non-player sprite at 906. Two properties are the owner's and not inferred:
    **the order is random**, so do not expect the same sequence or the same frame
    numbers, and **"progressively"** is the tell — sprites are lost one at a time
    over ~56 frames, not all at once, which rules out a single bad transition.

    ### What it was

    Not the flicker mod, and not the game dropping sprites silently. The game
    stops emitting a character at native column ≈250 (its parts going 8 → 4 → 1 →
    0), which is its own off-screen cull doing what an off-screen cull does — and
    **stock does the same thing**. But at 16:9 locked the canvas shows world
    `[32,457)` with the native block starting at canvas column 8, so native column
    250 is canvas column 258: **there are 167 columns of court to its right.** The
    character is not off-screen, it is off the *machine's* screen and well inside
    the *canvas*, which is the entire reason §26's margin exists.

    The margin was **capturing all of them and then discarding them**. Record byte
    0 is the object's state byte `$43`, all three draw sites led their identity
    check with `if (!cyc_mod_peek(rec)) continue` ("non-zero means the slot is in
    use"), and **the game parks an object at `$00` while still emitting it** — which
    is precisely what it does to characters walking off the end of the pitch.
    Measured: **216 of 252 capture events saw byte 0 == `$00`, 155 of those
    objects were holding parts**, and the margin **held 4570 parts over 141 frames
    and drew 719 (16%)** with `sdbR` never firing, so the identity itself was
    stable the whole time.

    Fix is one predicate, `sdb_margin_live()` (masked byte 0 + byte 1, no nonzero
    term), replacing four copies of the rule that had drifted into three different
    answers — including the JSON reporter, which called six of seven live objects
    dead and made the margin look switched off when it was merely blind. On one
    capture `drawn` 880 → **3775**, `peak` 9 → **42**, with `captured` and
    `off-edge` **identical at 917**, so the guest never moved.

    **Why it survived every existing gate: it was inert on the stadium course.**
    `sdb_sweep`/`throw`/`pan`/`idle` barely move `drawn` when the term is removed
    (124506→124490, 145606→145650, 126249→126345, 121225→121120 over 3000 frames
    each), so the four vectors everyone gates with could never see it. Only a
    course where the game parks objects at state 0 exposes it. **A gate that only
    runs one course is a gate that only knows one course.**

    ### Getting the capture again — do not refer to scratch

    The original capture was **scratch, gitignored, and not a source of truth**. Do
    not cite a capture folder and do not expect one to exist — cite the vector and
    the number instead (AGENTS.md, "Never cite a `tmp/` capture as the source of a
    number"). **Ask the owner to re-record it** — they are the only one who can
    play the route; it is a specific mode plus a specific run:

    ```bash
    SDB_MODS=remove-character-flicker,widescreen,ppu-overclock \
    SDB_ASPECT=16:9 SDB_CAMERA=locked SDB_UNLIMITED=1 \
    tools/play_record.sh beanball
    ```

    `SDB_UNLIMITED=1` so there is no frame cap to land on (they stop when they
    have it — and closing the window still flushes the vector's frame count,
    because that line is written from the destructor; SIGKILL does not),
    `SDB_SHOT_EVERY=1` to present every frame. **`SDB_SHOT_EVERY` is a PRESENT
    interval, not a screenshot interval** — the compositor only runs on a presented
    frame, so any stride above 1 silently skips it and every `drawn`/`composed`
    count drops. **Make the request rather than re-deriving the state**: the
    symptom is *intermittent and order-random*, so a vector built by trial and
    error will not reproduce it, and a headless replay will not reproduce it
    either.

    If a replay is wanted for instrumentation, `tas/vectors/sdb_beanball.input` is
    the owner's recorded 40-step vector from this very session and is committed.
    Two things it needs, both of which have bitten this session already:
    **replay it in a window, never headless**, and give the config
    **`Player1Source = 2`** — player 1 is the keyboard and player 2 the controller,
    so the default sends every press nowhere and the run sits at the title screen,
    which looks exactly like "the feature does nothing". Check `sdbc` for
    `cam≈128` by frame 600 to confirm the run is live.
    (Upstream PR #70 changed the arrangement: a keyboard player 1 now *also*
    reads the first controller no player named. Headless is unaffected, but a
    played session on a machine with a pad attached now feeds that pad to
    player 1 as well.)

    ### Still open

    - **`SDB_MARGIN_STALE = 240`'s floor was measured on the stadium course.**
      Bean Ball's characters park at state 0 for long stretches and nothing says
      whether any object's *emission* gap there approaches 240. It did not fire in
      the measured window, but that is one window.
    - **Not played by hand** after the change in follow mode, or at 21:9 / 32:9.
      The capture that found it was 16:9 locked-camera.
    - **The gate baselines do not reproduce** — see item 19.

15. **The presented sprite layer is one build old, and the seam offset it shared a symptom with — BOTH FIXED.** With the flicker mod on the character used to render 1-2 px from where OAM put it, and 7-11 px on a build boundary: the captured list is published only once a build completes, so an entry the game has since moved was drawn where it *was*.

    Measured for the first time with `json_trace.py flicker`'s new positional column: over the 1200-frame sweep, **42514 of 54479 unambiguous (y, tile, attr) matches agreed exactly and 11965 (22.0%) were off-position** — and every one of those sat on a frame that saw no build reset, i.e. mid-build with OAM already carrying the next list. 640 of 1201 frames carried at least one.

    The fix is to MOVE a matched entry rather than reject it: if a list entry is the unique (y, tile, attr) match of a live OAM sprite, draw it at **that sprite's x**. Ambiguous entries keep their captured x, so this can only move a sprite toward the machine, never invent one. Result: **22.0% -> 0.0% off-position**, all 54479 matches agreeing. 33 frames of a played capture change, all inside canvas columns 93-150 — the seam.

    Rejecting instead is what four earlier attempts did and each cost more than it fixed; moving it is a different decision, because the sprite is still drawn and it is drawn where the machine has that exact sprite.

    **And at the widescreen seam it was fixed too, by a different mechanism — which is why this item closes.** A character straddling the edge of the 4:3 viewport is drawn by TWO sources at once: the machine paints the half inside its own picture, the margin paints the band half. Two separate defects sat on that join. The reconciliation above fixed the flicker side's one-build lag. The **margin's** side was not that at all — on about a quarter of the camera-stepping frames the margin placed a whole object on `$C3/$C4` while the machine was on the latched scroll, so the halves registered a whole camera step apart and the character read as doubled, worse the more the view panned. Reported as a duplicated ball at the left seam and as a sliver left behind at it; measured at research §26, "The margin and the machine are on different cameras". `sdb_object_delta` moves such an object onto the machine's columns, gated on the disagreement being exactly one camera step. The band HOLES that used to sit on top of all this were fixed earlier by removing `sdb_oam_has` (research 26).

    What remains is not this but the list's own age: it is still a build old for every entry that cannot be matched unambiguously, which is most of them once several players share a tile. That is what `json_trace.py`'s positional column measures, and it is why the two sides of the seam needed *different* corrections rather than one. Row matching has since been widened to ±2 for the same reason columns were: an entry whose sprite both moved and was re-emitted has a new row too, and exact-row matching left 771 such entries unmatched (zero new ambiguity; ±3 collides).

    **Item closed.** Both halves of the seam problem are fixed; the second was a basis disagreement rather than this one-build lag, and the two had been reported as one symptom for several passes. What structurally remains is that a straddling character is drawn by two sources at all.

16. ~~**The menu ghost: a stale sprite list outliving its screen**~~ — **DONE** (research §26, "The menu ghost"). Fixed by `sdb_page_clear()`: when all 64 OAM slots are hidden, the machine is painting nothing, so the mod presents nothing. The signal the four failed rules lacked was not *the screen changed* but *is anything on screen at all*. Measured on a played level-1 session into the between-rounds screen (captured with `tools/play_record.sh`): the page goes from 3 hidden to 64 in one frame at window 868 and stays at 64 for **90 frames** while the mod's 60-sprite list is frozen — that is the ghost. Gates: the match (window 605-866) is **262/262 frames bit-identical** to the pre-fix build; `hid == 64` with a list held happens once in 3000 frames on each of throw / sweep / idle / pan, at frame 40 where the machine is empty; margin parts withheld on a match: **0**. Two traps cost a real bug each and are written up: read **`cyc_render_oam()`**, not `$0200` (the DMA source runs a frame ahead and blanked 6 frames of title screen), and do **not** make it a per-entry test on the entry's own slot (fires on slot 63 alone for 107 play frames — the mod's own cursor pin — and takes the legs off a player). The **margin** had the same ghost from the record-liveness side and is gated by the same test.

17. ~~**Cheat support**~~ — **DONE** (research §32). RetroArch/libretro `.cht` files load, with all four code kinds: `AAAA:VV`, `AAAA?CC:VV`, 8-hex Pro Action Replay, and 6/8-character Game Genie. Game Genie needed a new engine primitive (a ROM read substitution, upstream PR #69) because the cycle backend had no way to substitute a value the CPU *reads*. Reached through the in-game menu — `Escape` → `Cheats`, one toggle per entry, applied on the spot — plus `--cheat` / `--cheats` / `--no-cheats` for headless work and a `cheat` TCP command for scripts. A freeze restores the byte it displaced when switched off, and a one-shot kind (`cheatN_once`) exists for event-shaped codes. libretro-database's 13 codes for this ROM load unchanged and **are largely not doing what they claim** — see research §32.

18. **An instant win / skip-stage cheat** (research §32, **OPEN — and read the section before spending time on it**). Four hypotheses were tried and **all four refuted by measurement**: freezing all six P2 energy bytes at 0; one-shotting those same bytes instead; freezing the match clock `$0754` at 0; forcing the stage counters `$007A`/`$018A`. One measurement explains all four at once: with all input stripped from frame 700, `$0754` still expires at **frame 2809, the same frame**, so the match is a fixed ~37-second scripted sequence with no early exit, and a freeze removes the transition any comparison would watch for. The win check is still real — in that same run `$018A`/`$007A` never move, so the game decides at the end whether you advance. RAM poking cannot reach it because `$0754` and `$0532` have **zero occurrences as operands in the ROM**: the game reaches that state through an indirect pointer, so "find the code that touches `$0754`" fails at step one. **What is needed:** resolve the pointer, read the comparison at the code that uses it, and then the engine's ROM read substitution is the right tool (a comparison has an immediate operand, read at run time). A 756-candidate brute-force search was costed at three hours and **deliberately not run**, because no strictly monotonic countdown exists in any of the 2048 bytes and the apparent ones are wrap-around counters.

    **Note before picking this up:** save states already deliver the stated need — jump to any stage instantly, with no cheat, no guest state, and nothing to go stale. This item is only worth doing to have it *as a cheat*, and that is the expensive version of the problem, not the easy one.

19. **The margin gates cannot currently be believed — three of them do not reproduce their own recorded baselines** (research §34, "Four things the gates got wrong"). Found while gating the Bean Ball margin fix (item 14), and **none of it is caused by that fix** — every one of these fails identically on the build before it. They are open because a gate that reports a red nobody can explain trains people to ignore red.

    1. **"The machine's 256 columns must differ by 0 pixels" has never been true.** Measured on the committed build, 400 frames of `sdb_sweep` at 16:9 with the reveal on: band 0-14 **13229 px**, right seam 248-255 **3338 px**, and **136 px inside the machine's own run on six frames of 400**. The first two are the feature working — the revealed band exists to be drawn, and the right seam exists because the machine clips at 255. **A gate that cannot pass cannot have been run.** `tools/widescreen/native_cols.py` is the replacement: it reports the three regions separately and fails only on the third. **The number to compare across builds is 136 — it is 136 both before and after the Bean Ball fix.**

    2. **`dupes.py` fails on the committed build.** 574 stacked pairs on `sdb_sweep` and 934 on `sdb_pan`, against `--max-stacked 500` and a baseline recorded in AGENTS.md as 37 follow / 367 locked. 0 same-row clusters and 0 drifting on both, so it is not the doubling artefact the tool exists for — but the quoted baseline does not reproduce over a 1168-frame follow-mode window.

    3. **`margin_track.py` does not reproduce either.** 20 anomalies on `sdb_sweep` and 12 on `sdb_pan` where AGENTS.md records "one `cshift` on the sweep … and none on the pan vector".

    (2) and (3) are most likely the same root cause: **the baselines were taken over a frame range nothing records**, and the documented command reproduces a different one. **Fix, in order:** state the frame range in the tool's own output and in AGENTS.md; re-run both on the committed build to establish what they actually report; then set `--max-stacked` and the pass criteria from *that*, not from the older numbers. Until then neither tool's verdict means anything, and the Bean Ball fix's "no regression" claim rests on the **pre/post comparison**, which is sound precisely because it does not depend on the baselines.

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

22. **The margin draws what the guest has retired, and the guest says so in a byte nobody read** (research §36). A played capture showed a stale ball at the lower right for 289 frames and a second one at the left for 124, and the trace says why: the game's own **state byte `$43`** had the cull bit (`$43 & $70 == $20`) set for **517 frames** on the ball, while the game stopped emitting it after 53 of them. The same bit in runs of exactly FOUR frames is §2.1's blink, which the flicker mod exists to defeat. The margin's identity test masks `$70` out — correctly, for the *identity* — so it never saw the difference. **The two are separated by the SILENCE, not the bit**, and `SDB_MARGIN_HIDDEN_STALE` (16) is that rule; it ships.
    - **The second half was a fix to a test that never ran.** The retirement test ("has the machine painted this sprite?") was asked at the *margin's* placement, which is one camera step from the machine's copy, so it read "free" for a sprite the machine was holding — and the prune only ran when the object's BUILD changed, which happens in the culled path and **nowhere else**, so a part the game had *claimed* was never tested at all. Both are fixed: the question is asked at the OAM column the game wrote (`SdbMargin.oam_x`), and the prune runs when the game claims a part. **The four vectors improve**: `margin_track.py` 12/8/4/1 anomalies → 0/4/0/0, `dupes.py` 0 drifting → 0, the guest byte-identical, 0 px inside the machine's own run.
    - **The third artefact is open and is §35's camera-lag class**, not a new one: the half ball at 2758 is the margin's copy of a sprite in the **revealed band**, drawn one camera step (7 columns) from the machine's copy. Drawing it at the machine's column was tried and **reverted** — a per-part correction splits the character (its two halves end up one pixel apart, research §30's collapse) and the audits said so (15/25/5/5 new `ghost` anomalies). **Per OBJECT, never per part**, and that is §35's open work: the camera term has to come out of the placement.
    - **What is still open is the guest's silence, not the margin's.** A culled (off-screen) part of an object the game stopped emitting is the margin being *faithful* — §26's design is that the display record is the authority and nothing expires — and **no age threshold separates it**: on the vectors, objects 2 and 8 have gaps of 99 and 117 frames and one roster transition is 386, so anything that catches a 124-frame park also blanks a legitimate margin object. The direction §26 already names is a **per-object** threshold, and the measurement for it is in the capture: every live object is emitted **every four frames** in a played session, while the same objects on the pan vector are emitted once per hundred. Not attempted: it needs its own warm-up rule and the same four-vector gate.
    - And a tooling trap that made the capture lie about itself: **the windowed host ignores `--mods-root`** and reads the launcher's catalog beside the executable, so a capture's camera and aspect are whatever the launcher last saved. `tools/play_record.sh` now passes them on the command line and writes `run-args.txt` beside the capture.
    - **The follow-up windows are also attributed and shipped** (research §36, "The second pass", 2026-10-22): the **idle vanish 662-704** was the per-object 240 stand-down — the gate now stands the non-hidden margin down on **global** silence, not per-object silence (`stood down` 514 → 8, the 8 being the unchanged hidden episodes); the **fossil shadow** was the in-cull `$8302` solo never touching the store — an in-cull solo now claims the stored unkeyed part within ±16 col / ±2 row and drops the rest; the **frozen ghosts** (objects 2/4/5/7 holding claimed parts 430+ unconfirmed passes) were claims the machine never painted — `SDB_MARGIN_CLAIM_STALE` (16) expires them; and the **misplaced high sprites** (the ball's rows-12-tiles pair) were placed from the sprite row's scroll where rows 0-47 hold scroll 0 — sprite parts now place from a fixed court row. Gate: full-replay A/B on `tas/vectors/sdb_stale.input` (the played session committed as the repro) — counters identical but `drawn` +1007 (parked characters kept), `stood down` 8, **`--frame-log` byte-identical over all 3727** (474,447,112 bytes each), 239 frames / 196,720 px differ, 4,557 of them inside the block and all measured as zombie removals. The camera term (§35) and the truly-silenced parked record are still open, same directions as above.

21. **Release 1.0 — the first published build.** `tools/release/` builds and packages what the releases page publishes: a Linux tarball, a Linux AppImage, a Windows ZIP and a Flatpak. **One command does it all** — `tools/release/release.sh` — and it is run **by hand, here**, on the machine that owns the ROM. The release artifact carries **no ROM** (the launcher asks the player for their own copy), but the **build needs one** — the build recompiles the cartridge's code — so the ROM is read from `roms/`, checked against the cartridge's SHA-1, and **never leaves the machine**. (The route where the ROM travels to a CI runner in the secret store was built, measured and deliberately not taken; the note at the end of this item says why.) Three things cost a real bug each, and all three are the same shape:

    - **The engine writes beside its executable** (`config.ini`, the mod catalog's `state.toml`, `rom.cfg`, all resolved from `/proc/self/exe`). A **read-only payload therefore cannot start the game**: it exits 2 with *"mods: cannot write mod state"*. Measured, not inferred. The AppImage and the Flatpak both run the game from a **writable copy**, and `tools/release/appimage/test_appimage_layout.sh` asserts the run left a settings file and a mod state in a writable directory — the assertion the reference Super Mario Bros. layout test omits (it runs the game with `|| true` and never reads the exit code).
    - **`$APPIMAGE` is not ours.** Another AppImage exports it — anything running inside one hands it down — and the first AppRun took it at face value and put the game's writable copy in an unrelated directory. Believe it only when `APPDIR` is where the script lives.
    - **`linuxdeploy` leaves `AppRun` as a symlink to the executable**, so writing it without removing the link replaces the game with the script. The layout test now asserts the executable is an ELF and not a script.

    The build also caught a **C23 portability bug** that the local compiler only warned about: `CycHostExtras.tcp_setup` takes a `void *`, and our callback did not, which GCC 14+ rejects as an error. The same build found a `%ld` on an `int` in the trace line the margin gates parse. Both fixed; the build is warning-free.

    **The hero art is ours** (`docs/assets/boxart.tga`, drawn by `tools/release/make_boxart.py`): the retail cover carries the Nintendo Seal of Quality and the line *"Licensed by Nintendo for Play on The Nintendo Entertainment System"*, and this program is neither licensed nor endorsed by Nintendo. A player who has a scan can drop it at `art/boxart.tga` (gitignored) and the build uses it.

    **The ROM in CI: a single secret cannot hold it — and the route was NOT taken.** `SDB_ROM_B64` as one secret is impossible: the ROM is 262,160 bytes, its base64 is **349,548 bytes, and a GitHub Actions secret is capped at 48 KB** (7.1x over; even xz-compressed and base64'd it is 118,060 bytes, still 2.4x over). It could have gone into the secret store as **eight parts**, reassembled by the CI job and checked against the cartridge's SHA-1 before the build read it. **That route was built and tested, and then deliberately abandoned** — the release is built and published **by hand, on the machine that owns the ROM**, and the ROM never leaves it.

    **Why, since the engineering worked:**

    - **A secret store puts a copy of a copyrighted cartridge on a third party's servers, in a public repository.** A workflow's log is readable by any logged-in GitHub user, and secret redaction is by *exact string match* — a partial print of a part would not be masked. The project's whole posture is that *less of the game travels*: the release carries no ROM, no assets, and not even the generated C. A secret holding the entire cartridge is the one place that principle breaks.
    - **The private-copying exception that makes a backup of a cartridge you own lawful is narrower in the EU and the UK**, and the "copy made on the internet" question is live for cloud backups. A build that never uploads the ROM does not have to rely on that reading. (The US position is much clearer: 17 U.S.C. §109(a) with *Bridgeman* and *Larson* — making a backup of a lawfully owned copy is not infringement.)
    - **The cross build removed the reason to want CI at all.** The Windows artifact now builds on this machine too, so "the release is built where the ROM lives" costs nothing.
    - GitHub's own documented alternative for a >48 KB secret — commit the *encrypted* file, keep the passphrase in a secret — is **worse** for this case: GitHub states plainly that with that method *"GitHub does not redact secrets that are printed in logs"*.

    **What replaced it:** `tools/release/release.sh`, one command that builds all four artifacts (Linux, the Windows cross build, the AppImage, the Flatpak), runs the Windows build's five gates, packages them, verifies that no artifact carries a ROM and that the tree did not change while it built, writes the release notes, and publishes the tag, the release and the assets. The **clean-tree rule belongs to publishing, not to building**: the preflight refuses a dirty tree (unless `--allow-dirty`, which builds anyway for testing) and the publish step refuses one whatever the preflight let through — the build bakes the commit into the binary, so an artifact built from a dirty tree names a commit that is not what you shipped.

    **Nothing ROM-derived is published, and nothing ROM-derived leaves the machine.** The generated C — the **translated game in readable form** (the codegen folds constant ROM bytes into immediates, so ~28% of the cartridge's PRG appears in it as literal constants; measured) — stays in the build tree, is gitignored by policy, and is in no release archive. **Publish the verification, not the translation**: the tools, the frame-log comparisons and the MesenCE diffs are ours, and they let a reader confirm the translation is faithful without ever seeing a line of it.

    **The remaining step is the maintainer's, and it is one command:** `tools/release/release.sh --publish`. It builds, verifies and publishes; the ROM is read from `roms/` and never goes anywhere else.

22. **The Windows build, cross-compiled from Linux — DONE, and the point is that no ROM had to leave the machine.** The alternative to putting the ROM in GitHub is not "find a Windows box": the engine **explicitly supports cross builds** (`runner/cyc/project.cmake`: *"Cross builds require RECOMPILER pointing to a runnable host NESRecomp"*), and the code is portable enough to cross-compile. Measured, in order:

    - **The engine's `_MSC_VER` uses are all guarded feature switches**, not blockers: `__forceinline` vs `static inline`, `_BitScanForward` vs `__builtin_ctz` (GCC has it), and the legacy runner's symbol aliasing is in a branch this project does not build. `runner/cyc/cyc_host_extras_none.c`, `hw_internal.h`, `ppu_hle_kernel.h` and `vendor/emu2413/emu2413.c` all have a working `#else`.
    - **Our own code is portable.** `src/sdb_host_extras.c` uses an MSVC linker-section trick (`__declspec(allocate(".CRT$XCU"))`) to get a static constructor; the `#else` is `__attribute__((constructor))`, which GCC and mingw support, so the mod registration behaves identically.
    - **recomp-ui's Direct2D/DirectWrite use is basic** — `D2D1CreateFactory`, `DWriteCreateFactory`, `IDWriteTextFormat`, `IDWriteTextLayout`, `ID2D1RenderTarget`, `ID2D1SolidColorBrush` — all present in mingw-w64's `d2d1.h`/`dwrite.h` with their import libraries.

    **The pieces, and where each comes from:**

    | piece | source | note |
    |---|---|---|
    | cross compiler | `apt install g++-mingw-w64-x86-64` | 13.2.0 in apt, **win32 thread model**; **needs the maintainer's password** — `sudo` is not passwordless here |
    | SDL2 for mingw | `SDL2-devel-2.30.0-mingw.tar.gz` | the engine's vendored SDL2 is the **MSVC** one (SDL2.lib + SDL2.dll) and is useless for mingw. SHA-256 `d44bd8cd869219f43634a898d7735d0c92d4b2cca129f709dc8b98402b36d5f3`, 15,904,676 bytes — **fetched and checksummed in this session, so the number is measured, not looked up**. It unpacks to `x86_64-w64-mingw32/{bin/SDL2.dll, include/SDL2, lib/cmake/SDL2}` |
    | host recompiler | `cmake -S external/nesrecomp/recompiler -B build-recompiler` | **must be built for Linux**: with a toolchain file the engine's own bootstrap would build a *Windows* recompiler, which is why the engine refuses a cross build without `NESRECOMP_HOST_COMPILER` |
    | CRT | `-static-libgcc -static-libstdc++` | the MSVC static-CRT advice does not apply to mingw; without it the exe needs two DLLs beside it |
    | smoke test | `apt install wine wine64` (9.0 in apt) | lets the Windows exe be **run** on this machine, which neither the CI route nor a Windows box would have done for us. **`wine64` is not optional**: `wine` alone installs only the 32-bit loader, and it answers a 64-bit exe with *"Bad EXE format"* |

    **What was built, and what it measures.** Four files, and the gates all pass:

    | file | what it is |
    |---|---|
    | `tools/release/mingw-toolchain.cmake` | the toolchain: `CMAKE_SYSTEM_NAME Windows`, the mingw compilers, the sysroot as `CMAKE_FIND_ROOT_PATH`, `-static-libgcc -static-libstdc++`, and the find-root modes (`PROGRAM NEVER` — the host's python3 runs the code generator; `LIBRARY`/`INCLUDE ONLY` — nothing of the host's can be linked into a PE) |
    | `tools/release/fetch_mingw_sdl2.sh` | fetches and checksums the mingw SDL2 into `build-release/mingw-tools`, the way `build_appimage.sh` pins linuxdeploy |
    | `tools/release/build-mingw.sh` | builds the **host** recompiler for Linux, then the game with the toolchain file |
    | `tools/release/gate-mingw.sh` | the five gates below |

    **The gates, and their measured results** (mingw GCC 13.2.0, binutils 2.41.90, cmake 3.28.3, Wine 9.0, SDL2 2.30.0-mingw):

    1. **PE32+.** `PE32+ executable (console) x86-64, for MS Windows, 19 sections`. The subsystem is `Windows CUI` — a console application, because the engine's entry point is `main()` and nobody wrote a `WinMain`.
    2. **The imports.** `comdlg32, d2d1, DWrite, KERNEL32, msvcrt, ole32, OPENGL32, SDL2, SHELL32, USER32, WS2_32` — and **no** `libgcc_s_seh-1.dll`, `libgcc_s_dw2-1.dll`, `libstdc++-6.dll` or `libwinpthread-1.dll`. The published ZIP needs `SDL2.dll` beside the exe and nothing else.
    3. **It runs.** Under Wine: exit 0, `mode=native frames=400 cycles=11909820 native_cycles=11891913 (99.8%)`, and **the same cycle count as the Linux build over the same vector**.
    4. **The guest state matches.** `--frame-log` over 3000 frames of `sdb_throw`: **381,900,012 bytes on each side, byte-identical** — the same figure the native/interpreted comparison produced. The cross build executes the same machine.
    5. **The launcher opens.** The launcher is the *first* thing a player sees, and it is a different code path from the headless one — Direct2D, DirectWrite, OpenGL and SDL's window. A headless run touches none of it, so a binary can pass the first four gates and still show a player a black rectangle. The gate runs it on an Xvfb display and looks for the window. It runs from a **copy** of the build tree, because the engine writes `config.ini`, `rom.cfg` and the mod catalog's `state.toml` next to its executable and **that state is the player's**.

    **Four things that each cost a bug, all of them about the host pretending to be the target:**

    - **The engine's vendored MSVC SDL2 wins the `find_package(SDL2 CONFIG)` search on every platform** — its cmake dir is on `CMAKE_PREFIX_PATH` — so `-DSDL2_DIR` at the mingw package is not optional, and the config it finds otherwise points at an MSVC import library. `build-mingw.sh` checks the CMake cache actually took the mingw path and fails the build if it did not, because the alternative is an exe that links and cannot run.
    - **Wine's `wine` wrapper on Debian and Ubuntu prefers the 32-bit loader** and answers a 64-bit PE with *"Bad EXE format"* — which reads like a broken executable and is not. The 64-bit loader is `/usr/lib/wine/wine64` (the `wine64` package), and a prefix created by the 32-bit loader is refused by it (*"is a 32-bit installation"*). The gate names the loader and rebuilds the prefix rather than reporting either as a failure of the binary.
    - **SDL's video driver is named for the target, not the display.** A Windows SDL2 has no `x11` driver; its default is `windows`, which Wine draws on X11 underneath. The launcher gate therefore *unsets* `SDL_VIDEODRIVER` rather than setting it — the headless gates set it to `dummy`, and a launcher told to use `dummy` fails to create a window, and one told to use `x11` says *"x11 not available"*. Both read like a broken build.
    - **Ubuntu's mingw is the `win32` thread model**, so `FindThreads`' `-lpthread` resolves to the Win32 API and no `libwinpthread-1.dll` is imported. A posix-thread mingw would import it, and the ZIP would need one more file.

    **What the cross build buys, and what it costs.** The ROM never leaves the machine, no CI runner is needed for the Windows artifact, no secret exists, and (with Wine) the artifact is *run* before it ships — a runtime check nothing else here can give. The cost is honest: it is a **mingw** binary, so it is not the same artifact SMB and Zelda ship — a different CRT, a different `SDL2.dll` and a different compiler. **There was an MSVC route here once** (`tools/release/build.ps1`) and it is gone: it needed a Windows machine, nothing on this one could run it, and it could not be verified before it shipped. If an MSVC binary is ever wanted, the engine's own `external/nesrecomp/tools/build_cycle_windows.ps1` is the starting point.

    **The fallback, if the cross build ever breaks**, is a Windows machine with MSVC — the release's Windows artifact waits rather than shipping broken. The cross build is the only route, so it is a dependency of that one artifact and of nothing else.

23. **Audio: clean-room band-limited synthesis — IMPLEMENTED (patch 003, research §37).** The legacy path averages the mixer over the ~37.3 CPU cycles between 48 kHz samples and keeps one, without a low-pass. That is why it sounded raw: a 30 kHz mixer component folded to 18 kHz at **23.1%** of its amplitude, and 47 kHz folded to 1 kHz at **1.88%**. The new mode is a 65-tap windowed-sinc step synthesizer (four-term Blackman-Harris, 256 phases, linear interpolation, per-phase unit DC) with a 256-slot delta ring; both alias cases measure **below 1e-6** and the 1 kHz in-band gain is unchanged within **0.2%**. It is selected by `cyc_set_audio_synthesis()` at audio-enable time. `CYC_AUDIO_SYNTH_LEGACY` is still the engine default, so every other game's PCM is byte-identical; Super Dodge Ball selects the new mode in `sdb_power_on`, and `SDB_AUDIO_SYNTH=legacy` (or `boxcar`) is the same-binary A/B. **Guest state is untouched** — 30 frames across {NES, Famicom} × {legacy, band} hash identically, and SDB's 1800-frame `--hash-out` matches between modes. **Gates**: `cyc_console_audio_test` (183 checks) and `tools/audio/wav_compare.py`; the pre-change WAV is reproduced byte-for-byte under explicit legacy. **Cost**: +1.3% over 1800 headless frames. **Not done**: no emulator audio oracle (the claim is against the sampling theorem and the injected-tone test), and no optional reconstruction low-pass — the new mode legitimately restores HF the boxcar was attenuating, so a listener who wants it darker needs that separate filter, not the old path.

24. **The margin's clock and its depth order — FIXED (research §39).** Four symptoms reported from a played session, and they turned out to be two causes.

    - **THE CAPTURE IS ONE FRAME AHEAD OF THE PICTURE.** The game builds its sprite list during frame N and the PPU renders it in frame N+1, so the capture at frame N describes frame N+1's picture. The margin painted what it had just captured into frame N's picture, so its copy of a sprite and the machine's copy of the same sprite were a frame — and a camera step — apart. **That was a doubled character** (the upper-left and lower-left ones, frame 453: the margin drew the new pose while the machine still held the old one, three columns away) **and a missing body** (frames 589, 593 and 621: the prune asked "did the machine paint this sprite?" at the *next* frame's OAM column, found the machine's *other* sprites there, and retired a part the machine was not holding — a part inside the eight columns the PPU clips, where the margin is the only renderer). **Fixed by painting the previous frame's list**, the same one-frame delay the flicker mod already uses for its published list. This is also the answer to §35's open camera-lag term: it was never a camera problem, it was a frame problem.
    - **THE RETIREMENT RULE MEASURED THE SILENCE, NOT THE HIDE.** `hidden && (frame - seen > 16)` read a four-frame blink after 88 frames of silence as a retirement, and a live character vanished for two frames — 85 times over 2000 frames. **Fixed by measuring the length of the current hidden run**: a hide held for more than 16 frames without lifting is the retirement; a four-frame blink never is.
    - **THE DEPTH ORDER WAS THE RECORD-SLOT ORDER, WHICH IS NOT DEPTH.** The court is drawn in perspective, so the character lower down the screen is in front; the margin painted in slot order and one character's legs came across another's face, and the layer flipped when the camera moved. **Fixed by painting top to bottom by screen row**, with the game's emission order as the tie-break. Two sources of order were tried and rejected on measurement: the emission order (the game sorts its list by the team key, not the row) and the display list at `$067C` (rebuilt every frame — it reads "0 1" at composite time against a picture the OAM shows twenty-odd sprites for). The OAM cannot answer it either for the objects the game culled: they have no slot, and two of those overlapping in the right margin swap.

    **Gates.** All four symptoms are frame-to-frame artefacts, and the instrument that sees them is the frame-to-frame difference of the margin's own contribution — the difference between a run with the margin on and the same run with `--margin-sprites 0`. The six reported pairs go 169/55/42/40/384/397 differing pixels to **0/0/0/0/0/0**. The layering is a steady state that flips once, and it is read on the machine's own picture. `native_cols.py` still reports **0 pixels inside the machine's own run** and 0 failures; `dupes.py` passes; the new `layer_order.py` reports 1969 frames checked and **0 out of order**. The guest never saw any of it: the capture and off-edge counts are unchanged.

    **New instruments**, all in `tools/widescreen/`: `cmp_captures.py` (two captures, frame by frame — the pre/post comparison the margin's recorded baselines cannot be), `margin_delta.py` (what the margin contributed to a frame) and `layer_order.py` (the depth rule as a gate).

    **Still true of the gates in general** (item 19): the recorded baselines still do not reproduce, and none of these numbers is a pass/fail against a quoted baseline. They are a before/after of two builds on the same schedule.

25. **A mod toggle blanked the margins for four frames — FIXED.** Every toggle in the in-game menu runs a full activation pass (`mod_set` → `provider_commit` → `s_host.mods_changed` → `cyc_session_mods_reapply` → `nes_mod_runtime_activate_plugins`: all reset callbacks, then all committed plugins), so toggling the upscaler re-ran `sdb_ws_disable` and its `memset(s_margin_obj, …)` wiped every captured margin part — 71 over 11 objects → 0 for four frames → 28 → 59 — while the game was paused (the menu pauses the game, so no guest frame ran between the reset and the re-apply). The flicker mod's published list was untouched by the same pass (`sdbq n=` held at 61), so the blank was the margin store alone. Fixed by recording the frame the store was switched off at and keeping it when no guest frame has run since (`s_frame - s_margin_off_frame <= 1`), forgetting it otherwise. A/B on `tas/vectors/sdb_sweep.input`: pre-fix f550 0 parts, fixed f550 32 parts; `drawn` 23019 → 23099 (+80), every other counter identical to the digit. **Repro**: `tools/widescreen/menu_toggle.py` (drives the menu over the host's TCP port; the menu does not scroll, so only rows in view can be reached — the upscaler row is the one that prints `disp … scaler=`). **Instrument**: `tools/widescreen/margin_parts.py` (per-frame part count; `--zeros` lists each empty run and exits 1). AGENTS.md "Reproducing a mod toggle mid-game (the in-game menu over TCP)".


    - **THE CAPTURE IS ONE FRAME AHEAD OF THE PICTURE.** The game builds its sprite list during frame N and the PPU renders it in frame N+1, so the capture at frame N describes frame N+1's picture. The margin painted what it had just captured into frame N's picture, so its copy of a sprite and the machine's copy of the same sprite were a frame — and a camera step — apart. **That was a doubled character** (the upper-left and lower-left ones, frame 453: the margin drew the new pose while the machine still held the old one, three columns away) **and a missing body** (frames 589, 593 and 621: the prune asked "did the machine paint this sprite?" at the *next* frame's OAM column, found the machine's *other* sprites there, and retired a part the machine was not holding — a part inside the eight columns the PPU clips, where the margin is the only renderer). **Fixed by painting the previous frame's list**, the same one-frame delay the flicker mod already uses for its published list. This is also the answer to §35's open camera-lag term: it was never a camera problem, it was a frame problem.
    - **THE RETIREMENT RULE MEASURED THE SILENCE, NOT THE HIDE.** `hidden && (frame - seen > 16)` read a four-frame blink after 88 frames of silence as a retirement, and a live character vanished for two frames — 85 times over 2000 frames. **Fixed by measuring the length of the current hidden run**: a hide held for more than 16 frames without lifting is the retirement; a four-frame blink never is.
    - **THE DEPTH ORDER WAS THE RECORD-SLOT ORDER, WHICH IS NOT DEPTH.** The court is drawn in perspective, so the character lower down the screen is in front; the margin painted in slot order and one character's legs came across another's face, and the layer flipped when the camera moved. **Fixed by painting top to bottom by screen row**, with the game's emission order as the tie-break. Two sources of order were tried and rejected on measurement: the emission order (the game sorts its list by the team key, not the row) and the display list at `$067C` (rebuilt every frame — it reads "0 1" at composite time against a picture the OAM shows twenty-odd sprites for). The OAM cannot answer it either for the objects the game culled: they have no slot, and two of those overlapping in the right margin swap.

    **Gates.** All four symptoms are frame-to-frame artefacts, and the instrument that sees them is the frame-to-frame difference of the margin's own contribution — the difference between a run with the margin on and the same run with `--margin-sprites 0`. The six reported pairs go 169/55/42/40/384/397 differing pixels to **0/0/0/0/0/0**. The layering is a steady state that flips once, and it is read on the machine's own picture. `native_cols.py` still reports **0 pixels inside the machine's own run** and 0 failures; `dupes.py` passes; the new `layer_order.py` reports 1969 frames checked and **0 out of order**. The guest never saw any of it: the capture and off-edge counts are unchanged.

    **New instruments**, all in `tools/widescreen/`: `cmp_captures.py` (two captures, frame by frame — the pre/post comparison the margin's recorded baselines cannot be), `margin_delta.py` (what the margin contributed to a frame) and `layer_order.py` (the depth rule as a gate).

    **Still true of the gates in general** (item 19): the recorded baselines still do not reproduce, and none of these numbers is a pass/fail against a quoted baseline. They are a before/after of two builds on the same schedule.

27. **The fan-made Japanese→English translation — in progress; the mode ships, coverage does not (research §42, §42.4).** The Japanese cartridge has no English release, so the English here is written for this project; the USA build's own text is already English and this does not touch it. The font patch and the sidecar's 269 entries cover the story-mode flow, the rosters and the match HUD; the full 33,500-frame played vector shows no Japanese text surviving outside the title-screen logo and the boot frames. What is left, found by playing the JP build and captured by the owner's own recorded vectors (all committed under `tas/vectors/`):

    | screen | vector | what is untranslated |
    |---|---|---|
    | stage menu transition (DIFF: layout) | `sdb_jpdiff.input` | the `DIFF:` label, to become **DIFFICULTY** per the owner's request, and the value — the existing 10-cell `DIFFICULTY: NORMAL` entry is dead (the 5-cell `DIFF:` entry is applied first and rewrites cols 10-14); EASY exists at col 17 (`4:5b43c52c`), NORMAL `3:84c13c38` and HARD `6:3768e269` need their own col-17 entries |
    | stage cards | `sdb_jpstage_normal.input`, `sdb_jpstage_hard.input` | the difficulty value (ふつう → NORMAL, むずかしい → HARD) — same runs as above, same fix |
    | Bean Ball menus | `sdb_jp_beanball.input` | the header at row 3 (`15:1e094aac`), NEKKETSU KOUKOU at row 7 (`8:98ceafce`), the select header at row 4 (five runs: `4:e4629375` `4:57b6ca3c` `1:18b82d07` `3:ffeeccd3` `4:4f26d78c`), the six names at rows 11/17/23 on both sides (roster CRCs: KUNIO `fe9be1b7`, HIROSHI `26a196e8`, KOSHI `81d7644c`, ICHIROU `25c6212d`, SHINICHI `da4997a8`, MITSUHIRO `c74866c8`) |
    | 2-player (VS) mode menus | `sdb_jp_vs2p.input` | the header at row 3 (`5:f9192e33` + `4:7311475e`), the eight stage names at rows 9-23 on both sides (column heads `9:ea6d6b0a` / `8:98ceafce` at row 7, then the story-mode CRCs `ff2a9c9b b2afb896 ae1ae1d0 ad6b8d3d ca616706 e3c01f29 404f86c6 44c2fa74`), and the right-hand column at rows 14-19 col 18 in the mirror match (the player's own team — the roster's runs there, not the mirror-match col-18 entries, which are dead on this screen) |

    The stadium-course vectors are inert against this work: these are menu populations, only reachable by playing into them, which is why the repro vectors exist and why they are committed. Headless JA frame-logs of these short menu vectors reproduce the users' screens, so the work is gateable with `tools/text/check_translation.py` (correctness) plus `tools/text/find_untranslated.py` (coverage) on the same five logs; the runs were made with `--cheat '043B:00;0403:00;03CB:00'`, which must match for the comparison to mean anything. The unfinished entries are deliberately not in the sidecar yet — writing them needs the run length and CRC-32 taken from the JP frame-log, and the whole point of the gate is that the numbers be measured, not guessed.

## What Other Successful NESRecomp Projects Do Differently

### Zelda 1 (mstan/LegendOfZeldaNESRecomp) — 100% playable
- Uses `bank_switch = [0xFFAC]` (proper MMC1 bit-bang routine)
- Has `sram_map` for bank-1 code mapped to SRAM
- Has `inline_dispatch` at `0xE5E2`
- Has ~100+ `extra_label` entries for bank 1 discovery
- Has `data_region` declarations in `game.discovery.toml`
- `game_dispatch_override()` only handles SRAM remapping (`0x6C90`-$7FFF), NOT controller polling
- Has TCP debug server, verify mode, entity diagnostics
- Keeps `nesrecomp` submodule at `origin/master` (commit `27b281e`)
- Has `game.discovery.toml` with pointer scan exclusions

### Super Mario Bros (mstan/SuperMarioBrosNESRecomp) — Fully playable
- Uses NROM (mapper 0) — no bank switching complexity
- `game_dispatch_override()` returns 0 (not needed)
- Recompiled code handles `ReadJoypads`/`ReadPortBits` natively
- Has extensive `[[mod_function_hook]]` and `[[ram_read_hook]]` sections
- Has TCP debug server on port 4370
- Has verify mode, entity diagnostics
- Has `game.discovery.toml` and `symbols.sym`
- Generated C code is committed to repo (not gitignored)

### Yoshi's Cookie (mstan/nesrecomp reference) — 100% playable, zero oracle divergence
- MMC3 mapper (more complex than MMC1)
- Uses `[[trampoline]]`, `[[inline_dispatch]]`, `[[data_region]]`
- Has proper `game.toml` with all directives

### RetroPortingToolKit — Key Lessons
- **House Invariants** (05_agents/02_house-invariants): "No stubs, fix the tool not generated code, find first divergence"
- **Co-simulation** (02_concepts/05_co-simulation): Run port beside oracle, compare at guest-time checkpoints
- **Verification Rituals** (05_agents/03-verification-rituals): Dispatch misses must be zero, co-sim must match, TCP checks pass
- **Failure Modes** (05_agents/04-failure-modes): 10 common AI failure shapes — stubbing, wrong fixes, ignoring first divergence
- **When You Cannot Run the Game** (05_agents/07-when-you-cannot-run-the-game): Partial checks without game/BIO/oracle

---

## RetroPortingToolKit Key Rules

### House Invariants (from 05_agents/02_house-invariants)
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

### Verification Rituals (from 05_agents/03-verification-rituals)
- Dispatch misses must be zero
- Co-sim must match (RAM state at checkpoints)
- TCP checks pass
- Frame hashes must match
- A green build is weak evidence
- Use hardware events, not frame numbers

### Failure Modes (from 05_agents/04-failure-modes)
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

### When You Cannot Run the Game (from 05_agents/07-when-you-cannot-run-the-game)
1. Check if the ROM loads (CRC verification)
2. Check if the title screen renders (PPU works)
3. Check if dispatch misses are zero (all functions discovered)
4. Check if input is wired (controller buttons change)
5. Check if RAM state progresses (state machine advances)
6. Check if NMI fires (frame counter increments)
7. Check if audio works (APU register writes)

### Port-a-Game 6-Step Workflow
1. Identify the exact game (title, region, revision, hashes)
2. Fetch the framework (pin matters)
3. Teach the recompiler about the game
4. Generate the code (check for dispatch misses)
5. Build and run
6. Fix the right layer

### What Does Done Mean?
Booting is not done. A useful bring-up checklist: file identity works, title screen reaches, input works, gameplay reachable, saves/loads work, audio behaves, menus work, dispatch misses resolved, compared against reference.

---

### Iterative Testing Procedure

After any `src/game.toml` change (display name, discovery, seeds):

1. **Rebuild**: the cyc project reconfigures on ROM/config change — `cmake --build build-cycle -j$(nproc)` (each revision gets its own generated dir; old ones can be discarded with the build dir).
2. **TAS**: `python3 tools/tas/run_tas.py --tas tas/sdb_4976.tas.json --frames 400 --out tas/runs/rXXX` + `diff_tas.py` — liveness 400/400 exit 0, state MATCH (mirrors masked), images informational.
3. **Engine changes** (submodule bumps): add `python3 tools/blargg/run_blargg.py --tier cpu` — 25/25 (20 PASS + 5 screen-confirmed) required; any flip blocks.

**Known baseline**: cyc 400 TAS frames → team-select, state byte-exact vs Mesen (RAM/OAM/palette/CIRAM, mirrors masked); blargg 25/25.

---

## Backend Decision Record (2026-10-02: cycle default, legacy retired)

The cycle backend runs the stock ROM flawlessly (team-select matching Mesen, 25/25 blargg) with zero game-specific work. The legacy function-level runner is retired: `src/extras.c`, `src/CMakeLists.txt`, `patches/`, `tools/input/`, `tools/blargg/{blargg_extras.c,selftest}`, `tools/tas/{emit_script.py,edgewatch.lua}` removed (pre-squash history: this repo's `refs/stash`, plus `~/Documents/backups/superdodgeball-private-backup.bundle` which holds four further commits). Game knowledge (NMI dispatcher, tunnel mechanics, input path) lives on in research §§18–19 and transfers to mod work. `setup.sh` no longer applies patches or builds legacy; `./build_and_run.sh` targets cycle.

## Upstream Proposal: 002 S-latch guard (to send, then lapse the rest)

- **Symptom**: interpreter RTS after native JSR lifted S +6..+48/call, clobbered `$0106` to `$90` (polls died), corrupted A into the MMC1 bit-bang (bank-8 `$8003` miss), BRK slides (`$0001`/`$00A2`/`$0600`).
- **Root**: native C calls push no 6502 return address; the `$86C2 JMP $07B4` RAM trampoline runs via interp dispatch whose terminal RTS pops 2 live-caller bytes per trampoline (3/frame).
- **Fix** (`002_interp_ram_dummy`): in `nes_interp_dispatch_bank`'s RAM/SRAM path, pre-push a dummy 6502-stack pair before `interp_run`, strip on exit if untouched — terminal RTS consumes dummies, S restored exactly.
- **Evidence**: post-fix `$0106` clean, balanced S, 0 misses, 0 BRKs (research §19.1). Patches 003 (companion clamp), 004 (game-specific tunnel), 005 (watchdog taste) lapse.
- **Status**: [ ] proposed upstream; on acceptance or legacy-drop, delete local copies (already removed from tree).

## Enhancement Roadmap

Principle from SMB (reference implementation): rendering never changes guest edges — game logic runs stock, the host re-draws. All items build on `HOST_EXTRAS`; only the flicker fix needed `[[mod_function_hook]]` sites (content-keyed, no game bytes in repo).

1. ~~**Widescreen**~~ — **SHIPPED** (`super-dodge-ball.widescreen`, off by default, opt-in). Custom compositor, 256 → 426/560/854, stock centre copied back so it stays byte-identical, per-frame seam check pillarboxes anything that fails. **The SMB pattern was not what shipped**: SMB re-runs the game's own area parser in isolation and caches the world, because SMB's world does not fit in its nametables. This game's world *does* — a 512-pixel looping stadium that is byte-identical across a whole match — so the margins are read straight out of the nametable, with no world cache, no isolated guest call and no new hook sites. wideNES is the same story from the other side: it warps remembered pixels, so it can only show what the guest already drew and cannot do sprites at all. Research.md §25.
2. **Flicker fix — SHIPPED** (`super-dodge-ball.character-flicker`, off by default, opt-in). Three measured mechanisms, none of them the emulator sprite limit: (a) hard 64-sprite OAM budget with a `BEQ` bail on `$84B6` (79% of match frames truncate); (b) display-list culling, three gates; (c) two emitter shapes no bump hook sees (damage-number pair step, block copier with no bump). Ten content-keyed `[[mod_function_hook]]` sites + host-side redraw + six seed roots. Truncation: body-ink stdev 8.7 → 0.8. Culling: 55.0 → 16.6, 0 frames culled. Numbers: 108/108 steady. Guest machine: truncation half untouched (same cycle count; `$02FD`/`$02FF` only); culling half shifts NMI phasing slightly by construction. Traps in research.md §2/§2.1 and AGENTS.md.
3. **Resolution** — **two presentation filters, both opt-in and off by default** (`super-dodge-ball.crt`, `super-dodge-ball.upscaler`). The stock picture is still the machine's; what changed is that a player can now ask for a *bigger* picture: the CRT/composite filter draws a phosphor mask, composite bleed, halation and bloom over it (RCRness's filter, vendored — NOTICE.md — with one declared modification, the replication scale, so it can also mask a picture the scaler already scaled), and the upscaler scales it with a pixel-art algorithm: EPX, ours, from the published Scale3x rule table and 3x only, MMPX, a transcription of McGuire and Gagiu's **MIT** reference and 2x only, or xBR at level 2/3, Hyllian's **MIT** shaders ported to C and honouring 2x/3x/4x (**not xBRZ**, which is GPL everywhere and this project is PolyForm Noncommercial). They change the picture's SIZE, so the window's scale must be 1 to match, and they are not free: the CRT filter costs 10.3 ms/frame at stock and 34 ms at 32:9, EPX 0.5, MMPX 1.0, xBR level 2 at 3x 6.7 and level 3 at 3x 9.2 (2x and 4x in README.md's table). Guest untouched (byte-identical `--frame-log`, unchanged cycle count, either or both on). Don't promise HD — promise a bigger picture with a mask on it.
4. ~~**Sprites in the widescreen margins**~~ — **SHIPPED** (part of the `widescreen` feature, not a separate toggle). Not an inference and not a re-derivation: the game places every sprite in a **16-bit** screen coordinate and then culls anything outside `[4, 255]` by writing Y=$F8 into the OAM slot, so the tile, flips, palette and position are all computed and one byte of truncation loses it. Two hook sites capture that at the game's own decision. 40% of objects are off-screen in every measured frame, so this is most of the field of play at 16:9. Presentation only, and the gate is strict: a 700-frame `--frame-log` with it on is byte-identical to it off, and the native 256 differ by 0 pixels at both 16:9 and 32:9. This is the capability wideNES names as the reason it never shipped. Research.md §26.

5. ~~**Demo capture / replay system**~~ — **SHIPPED.** A "Replays" feature that records a play session to a self-contained `.sdbdemo` archive (state + inputs + meta + mods/state.toml) and replays it from the same point with the same inputs. Uses the engine's save-state API (`cyc_state_save_file`/`cyc_state_load_file`) as the RNG anchor — the same technique `tools/play_record.sh` + `tools/state/` use, but built into the game binary with no build environment needed. Three surfaces: the in-game ImGui browser (Escape → Replays → Browse Replays, or the menu's Start/Stop/Pause/Resume/Stop Watching rows), CLI options (`--demo-record`/`--demo-play`/`--demo-list`), and TCP commands (`demo_start`/`demo_stop`/`demo_load`/`demo_pause`/`demo_resume`/`demo_stop_playback`/`demo_browse`/`demo_state`). Two bugs found and fixed during implementation: the game reads controllers via `$4016`/`$4017` hardware registers (`apu.buttons`), not `g_logical_input`, so `sdb_demo_feed()` must call `cyc_set_controller()` in addition to `cyc_session_logical_input()`; and the `cyc.background` savestate hook rejects a state without a background record when capture is enabled, which broke loading demos recorded without it — fixed by trying load with capture disabled first, then enabled. Engine patch `004-game-ui-overlay-hook` adds `ui_is_open`/`ui_render` callbacks to `CycHostExtras` with three guarded call sites in `cyc_ui_imgui.cpp`/`cyc_ui_menu.c`; both default NULL/0, so games that don't use them are byte-identical. **Not a replacement for the TAS tools** — see item 26.

## TAS Tools vs. Demo System (not deprecated — different purposes)

The demo system and the TAS/play-record tools (`tools/play_record.sh`, `tools/state/`, `tools/tas/`) overlap only in the save-state-anchoring technique, and even there the overlap is shallow. None are deprecated:

- **`play_record.sh`** captures **per-frame screenshots** (`--present-out`, PNG every frame) and **SDB_TRACE output** (`trace.log` with `SDB_TRACE_CAPTURES` for `sdbw`/`sdbc`/`sdbv` line-by-line margin analysis), uses a **private mod catalog** copy (not shared `build-cycle/mods/state.toml`), and takes **two anchor+probe save states** over TCP to verify the headless replay matches. The demo system captures none of these — it records only inputs and a single state. The screenshot+trace captures are the ground truth for the margin tools (`margin_track.py`, `anchor_gate.py`, `bounds_gate.py`, `layer_order.py`, etc.), and those tools read `trace.log` directly — they cannot run on a `.sdbdemo` alone.
- **`tools/tas/`** (`run_tas.py`, `diff_tas.py`, `mesen_tas.lua`) is the "Mesen is the oracle" verification pipeline: runs pre-made `.tas` files (bk2/fm2 format) against Mesen and compares. Zero overlap with the demo system.
- **`--record-input`** feeds the same `sdb_rec_write()` pipeline that `--demo-record` reuses; they are not competitors, the demo system just packages the output differently.

**Future enhancement: bridge the two.** The demo system could gain options to embed trace output and screenshots in the archive, which would let an end-user `demo load` and immediately have frame-by-frame analysis data without a separate `play_record.sh` run:
- `demo_start name=... record_trace=1` — embeds `trace.log` in the archive
- `demo_start name=... screenshots=1` — embeds `w_*.png` files (or a thumbnail per frame)
- `demo_load path=...` with `--present-out`/`--frame-log` auto-derived from the archive's `meta.json`

But these are **enhancements**, not replacements. The TAS tools' value is their granularity — screenshots, traces, chunk-by-chunk state comparison — not just replay. They also let you examine a capture frame-by-frame with full trace output, which the demo system's in-game browser does not (it has pause/resume but no trace or screenshot playback).

## Removed Legacy Action Items (retired with the backend — kept as a struck record)

- ~~Mode-menu confirm divergence (legacy transition pacing)~~ — moot on cycle.
- ~~`func_DB4E` load-bearing, `func_D98A` NMI path, `func_FE34`/`FE8A` checks, OAM-fix extension, TCP server in `extras.c`~~ — legacy-code questions; extras.c deleted.
- ~~C-stack lap growth / `merge_range` dedup~~ — legacy codegen shape; cycle blocks don't lap.
- ~~`game.discovery.toml`, `known-issues.md` creation~~ — superseded (seeds replace discovery tuning; this plan is the issues list).
- Kept: TAS full-19k storage policy; `fm2` vectors if any appear; `nestest` entry-point work (all backend-agnostic).

---

### Deferred: TAS tools ↔ demo system bridge (item 26, future session)

`docs/plan.md` is the reference for the shipped feature. The analysis above ("TAS Tools vs. Demo System") is the decision record: no deprecations, the tools serve different jobs, and the enhancement direction is to optionally embed trace + screenshots in `.sdbdemo` archives. This whole section is a placeholder for whoever picks up that enhancement — there is no partial work to recover, just the direction stated in the plan.
