# Diorama Mode (2.5D) — Plan

> A fourth presentation mod, in its own translation unit (`src/sdb_diorama.c`),
> presenting the machine's own picture as a tilted-floor diorama — the
> "2.5D" look, here called **diorama**. It rides the engine's in-tree
> presentation-only voxel renderer. Off by default, like every other
> presentation mod. Status: plan + wiring; the checklist below tracks what is
> measured, and a line is only ticked after its gate ran.

## The decision record

The conversation that opened this work ran "HD-2D-style tilt (weeks) vs voxel
(a second realtime engine, months)", and concluded 2.5D wins. That conclusion
was **right for the wrong reason and then stopped mattering**: the engine pin
already ships the voxel path

- `external/nesrecomp/docs/VOXEL_RENDERER.md` — the engine's own doc, titled
  *Voxel / Diorama Renderer* — the two options we were weighing are, in this
  framework, **one path**;
- `runner/src/voxel_renderer.c` — software 3D compositor: tile prisms, OAM
  as camera-facing cards, orbit camera, contact shadows, HUD preservation,
  sky, widescreen allocation. Presentation-only by construction (it writes
  the presentation framebuffer, never the machine);
- `runner/src/voxel_screen_profile.c` — the screen-grid adapter for exactly
  our case: "side-scrolling games that do not retain a world-tile array".
  We provide pixels + OAM + a small per-game profile (height callback, what
  is visible, camera defaults);
- `runner/cyc/cyc_presentation.c` — the cycle-host adapter
  (`NESRECOMP_CYCLE_PRESENTATION`) that keeps the legacy-presentation
  entry points fed from the cycle machine (`g_ram`, `g_ppu_oam`, CHR,
  palette, widescreen margins). It exists because a real cyc game already
  uses this path.

So the mod's whole job is the **game-specific profile**, not rendering: which
cells are floor, what stands as a card, what stays 2D. Naming is settled too:
**diorama** (or "2.5D") — both generic; never "HD-2D"/"HD2D", which is the
Square Enix trademark (filed 2019, EU/JP).

## Architecture

```
window / --present-out
  └─ SDB_EXTRAS.present = sdb_present()            (sdb_host_extras.c)
       ├─ sdb_present_base()  widescreen canvas + flicker sprite layer
       └─ sdb_diorama_present()                   (sdb_diorama.c, NEW)
            ├─ cyc_presentation_sync()     machine → legacy-presentation globals
            ├─ nes_voxel_screen_update()   camera easing, per present
            └─ nes_voxel_screen_post_render()  scene into OUR copy of the
                                               canvas (voxel_renderer.c)
```

Ownership:

| Piece | Where | Role |
|---|---|---|
| manifest | `mods/packages/super-dodge-ball.diorama/1.0.0/manifest.toml` | data only: feature toggle + `pitch` option |
| the mod | `src/sdb_diorama.c` / `.h` | the game profile (visible/height/policies) + present/event/option plumbing; no rendering of its own |
| renderer | `external/nesrecomp/runner/src/voxel_renderer.c`, `voxel_screen_profile.c` | submodule, pristine — compiled by OUR CMakeLists with `NESRECOMP_CYCLE_PRESENTATION` |
| cycle adapter | `external/nesrecomp/runner/cyc/cyc_presentation.c` | submodule, pristine — machine → scene inputs |
| build | root `CMakeLists.txt` | the three engine sources on `nes_game` + `-lm` + include dir |
| wiring | `src/sdb_host_extras.c` | four insertion points (below) |

Like cheats, diorama is a separate translation unit because it is a different
kind of consumer: cheats writes the guest, the presentation mods read the
picture, and **diorama consumes the whole present chain's output** — it is the
last thing to touch the picture on the way to the window.

## The v0 profile

- **Stock width, and the wide canvas since stage 2.** At stock the scene is
  the whole story. With the widescreen feature's canvas in force
  (426 / 560 / 854), the same calls work unchanged: `cyc_presentation_sync()`
  refreshes `g_render_width` and the native origin each present,
  `nes_voxel_screen_post_render` samples the machine's native 256 columns out
  of the composed canvas (`source_x = g_widescreen_left`) and paints the scene
  across the FULL wide output — the widescreen margins become sky below row 48
  while a scene is presented (the deliberate v0.1 tradeoff: the extra court
  columns the widescreen draws are not sampled yet; that is the stage-3/relief
  question). Rows 0-47 are restored full-width in our unit (see traps). When
  the scene stands down or the feature goes off, the widescreen view reappears
  pixel-identical — verified: widescreen's own counters (263 composed /
  37 pillarboxed) and the guest cycle count are unchanged with the diorama on.
  The one adapter call that also claims presentation state
  (`g_ws_eff_left/right = 0`) is a no-op in the cycle backend: those are 0
  whenever the machine runs, the reveal band is drawn by the game compositor,
  not the engine.
- **Floor layout, flat**: every sampled cell height 0. The height callback
  exists (the renderer needs one) and returns 0.0f — the court as a tilted
  plane, sprites standing as OAM cards on it, and sky free from the renderer.
  **No contact shadows**: the adapter registers one shadow per sprite piece
  (the game's characters are 2×4 pieces across 16×32 px), and the renderer's
  only off-switch is a NULL callback. The profile now says
  `suppress_sprite_shadows = 1` — an additive engine toggle,
  `patches/001-*.patch`, headed for upstream, and a *suppress* so a profile
  that says nothing keeps the shadows it had.
  **And no holes in the floor**: the adapter's sprite mask covers a sprite's
  whole OAM box, and the cell's dominant colour (the substitute for a
  masked pixel) is computed from the *unmasked* pixels — so a cell a sprite
  covers completely falls back to the backdrop, and the floor has a dark
  block where the character stands, in four odd shapes. The profile now puts
  the machine's own sprite-free background (`cyc_render_background()`) under
  the sprites in the picture it hands the scene and asks the adapter to
  keep those pixels (`keep_sprite_pixels = 1`,
  `patches/002-*.patch`), so the court shows through under the characters
  and the standing card is their only copy.
  Wall/arch/crowd relief is stage 3 tuning, measured against tile IDs and
  the adapter's per-cell colour samples.
- **The HUD band rides free**: `preserve_top_rows = 48`. The game itself
  splits scroll at row 48 (rows 0-47 hold scroll 0 — skyline, names, health
  bars), so the far band is the game's own overlay and comes out of the scene
  untouched, drawn as-is above the diorama.
- **`visible` keeps menus native**: all-64-OAM-hidden (the page-clear rule)
  or court scroll outside `[24, 232]` (the camera window `[32,224]` plus slack;
  the game's clamp at `$A6AF` is one-sided). At `0` the present filter returns
  the copy untouched — by construction mod-off-on-this-frame = stock.
- **One integer option**, `pitch` (5–85, default 35): the tilt. Camera stays
  the adapter's eased orbit (right stick / camera keybinds already work in the
  cycle host through this path); yaw/roll/zoom defaults are 0/0/100 and stay
  internal until there is a reason to expose them.

## Steps

- [x] Decision record + naming (this doc)
- [x] Manifest package `super-dodge-ball.diorama` (feature + `pitch`)
- [x] `src/sdb_diorama.[ch]`: profile v0 + present/event/option plumbing,
      headless-safe (headless builds compile it as verbs that do nothing)
- [x] Build wiring: voxel sources on `nes_game`, host extras hooks
- [x] Feature off = stock: `--frame-log` off vs on byte-identical, and
      catalog present + feature off byte-identical to no catalog
- [x] Guest untouched: `--frame-log` diorama-on vs off byte-identical
- [x] Stand-down frames pixel-identical (title/menus return the base picture)
- [x] Wide canvas declined in stage 1: `--widescreen 16:9` + `--diorama`
      equalled `--widescreen` alone on every presented frame of the
      300-frame gate (superseded by the interplay below)
- [x] Feature on: screenshots show the diorama on a match; HUD band intact
      (0 of the differing pixels on any of 800 idle frames sit in rows 0-47)
- [x] Stage 2 — widescreen interplay: the scene runs on the wide canvas,
      native block sampled out of it, full-width output; `g_ws_eff_left/right`
      stays 0 (machine-owned machinery in the cycle backend, see above).
      Gates: scene frames differ from `--widescreen` alone in rows 48+ only;
      rows 0-47 diff = 0 on every compared frame; 294/300 otherwise
      identical (the idle vector holds a short court window around 45-54 —
      run a bigger window or a match vector for more scene frames);
      widescreen counters and guest cycles unchanged with the diorama on
- [x] Stage 3 — relief: end-wall arches raised, crowd as shallow relief,
      damage digits pinned flat; tune via tile IDs + per-cell colour samples,
      never one frame's eyes
- [x] Court camera: the scene samples the native block where the compositor
      put it (not the centred guess), stands down when the block hangs off
      the canvas, and the trace says which it did. The scene's world is the
      machine's 256-column screen, so the court does not fit there — see
      stage 5.
- [x] The played-session artefacts, each measured and fixed: the black
      band sweeping the court (the machine's own PPUMASK clip columns in
      the floor), the flat copy of every character in the floor (the
      flicker mod's restored objects, now given cards), and the character
      lying down instead of standing (the same objects, now put back into
      the presentation's OAM). See the traps.
- [ ] Stage 4 — a played session in a window (the only instrument that finds
      these classes of bug: roster/menus, innings change, bean-ball's parked
      objects) + the sweep/pan vectors behind it
- [ ] Stage 5 — a grid that spans the canvas (53 cells at 16:9), so the
      scene shows the whole world window and the players the machine culled
      (the ones the widescreen margin draws host-side) are in it too. This
      is the "zoom out" the court camera asks for; it is not a zoom knob.
      It means driving `nes_voxel_render` with our own tile grid (per-cell
      `tile_pixels`, unique tile ids) and feeding it the margin's sprites.

## Gates

1. **Mod off is stock** — catalog present, feature off, byte-identical to
   no `--mods-root` (the flicker gate-4 pattern). Also: `--diorama` never
   given, feature never selected.
2. **Guest untouched** — `--frame-log` over 400 `sdb_idle` frames, diorama on
   vs off, byte-identical. This is presentation like widescreen's camera work,
   and it gets the same strict gate.
3. **Stand-down frames are pixel-identical** — every frame `visible` returns
   0 (titles, menus, rosters) must be byte-identical to the diorama-off run.
   This is the "v0 refuses" path made explicit.
4. **Match frames change in the scene only** — they should differ from stock
   *wide beyond the HUD band*: rows 0-47 plus the canvas edge behaviour stay
   what the base present produced.
5. **Measure at `--present-every 1`, one process per mods catalog** — the
   two standing traps. The scene is rendered per present; a stride skips it
   and reads as a missing feature.
6. **Play it** — a scripted idle run will look fine when bookkeeping is
   broken; the meaningful states are team-select, roster screens, innings
   changes and the bean-ball course.

## Traps

- **The present path only runs when something presents.** `--screenshot` and
  `--frame-log` never execute this file. Always pair with `--present-out` when
  testing.
- **`cyc_presentation_sync()` before the scene.** The screen adapter's sprite
  mask and palette come from the legacy globals it refreshes; skipping it
  draws one frame stale or nothing.
- **`s_buf` is OURS.** The scene `framebuffer` must be a buffer we own, never
  the engine's cached canvas — the engine re-reads it as the native source on
  a later frame.
- **`visible`/OAM rules copied from the file that learned them**: OAM here is
  `cyc_render_oam()`, never `$0200`; all-64-hidden means step aside
  (menu-ghost rule); the camera window is `[32,224]` *plus slack*, never the
  ex-cat's preferred one-sided-exact clamp.
- **One `nes_game` per mods catalog.** Diorama is selected through the mod
  runtime; a second process sharing `build-cycle/mods` silently runs stock.
- **`nes_voxel_screen_init` applies profile defaults only while
  `state->configured` is false — and `configured` latches across activation
  passes.** An in-game pitch edit re-runs `enable()` but the adapter then
  skips the re-apply, which is exactly "the pitch change doesn't work
  in-game". Our `enable()` calls `nes_voxel_screen_configure()` explicitly,
  every time (a value change snaps the eased camera, like a widescreen
  option does).
- **`enable()` runs TWICE in a launcher session, and the second `init()` was
  silently cancelling widescreen.** The activation plugin enables the
  feature; the `--diorama` option then enables it again. `init()`'s tail
  (`nes_video_request_margins(output_margin, output_margin)`) is guarded by
  `if (!state->enabled) return;` — so the FIRST call skips it and the second
  one does not. The wide canvas IS those margins (`request_width(w)` is
  margins `(w-256)/2`), so the second call requested margins `(0,0)` and
  collapsed the 426-wide canvas back to 256: the compositor declined every
  frame and the picture presented stock. Our `enable()` now forces
  `nes_voxel_screen_set_enabled(&s_state, 0)` before `init()`, so the tail
  is unreachable whatever the call order.
  **The symptom was invisible in the feature's own trace** — the diorama
  printed its lines and the widescreen printed none, so the pair had to be
  read together.
- **The band is restored full-width by us.** The renderer's
  `preserve_top_rows` fills rows 0-47 across the whole output with one flat
  colour and then memcpy's only the native 256 block back, so at wide it
  would replace the widescreen compositor's whole top band (scoreboard and
  skyline outside the native columns — measured: exactly the 170 margin
  columns × 48 rows changed). `sdb_diorama_present` therefore snapshots the
  input's rows 0-47 before the scene and restores them after; at stock the
  two memcpys are identical writes and change nothing.
- **The "shadows" under the characters were HOLES in the floor, not the
  engine's contact shadows.** The adapter's sprite mask covers a sprite's
  whole OAM box, and the substitute it puts in the floor texture for a
  masked pixel is the cell's dominant colour *among the unmasked pixels* —
  a cell a sprite covers completely has none, so the substitute is the
  backdrop. The floor therefore has a dark block exactly where the
  character is, in the shape of the character's piece boxes (four of them,
  in odd shapes, for one 2×4-piece character), and the standing card does
  not cover it because the card stands up while the hole lies flat. Turning
  the engine's contact shadows off changes **nothing** here: the callback
  was never reaching the picture (measured: the pre-patch and post-patch
  captures are byte-identical on all 1459 frames).
  The fix is ours plus one engine switch: put the machine's sprite-free
  background (`cyc_render_background()`) under the sprites in the picture
  the scene reads, and tell the adapter to keep those pixels
  (`keep_sprite_pixels`).
- **An actor's pieces only group into one card when they touch within a
  single pixel.** The engine's rule is `|index difference| <= 4`, the columns
  within 9, and the rows *touching* (1 px of slack). Super Dodge Ball's
  animation moves rows apart — a downed pose puts the second piece 16 rows
  below the first — and a group that does not connect becomes a group of
  8×8 cards: the character falls apart into separate little cards, which
  read as flat blocks lying on the court. The profile now supplies the
  game's own rule through the engine's `sprite_connect` hook: the pieces
  of one metasprite are emitted consecutively, so pieces whose OAM slots
  are neighbours and whose columns are the same actor's are the same actor
  (the engine's own rule stays the fallback — the callback returns 0 for
  everything it does not claim).
- **The "shadows" sweeping the court were the machine's own PPUMASK clip.**
  The PPU hides the leftmost eight columns, so the machine's picture has
  eight black columns at native 0..7 and the background capture carries the
  same black. The scene's floor is the machine's picture, so those eight
  columns become eight black columns across the floor — and the perspective
  turns eight vertical columns into a long diagonal band that sweeps the
  court as the camera pans, which reads as a shadow growing over the
  players. It was not the engine's contact shadows (turning those off
  changed nothing: the pre-patch and post-patch captures are byte-identical
  on all 1459 frames).
  The fix is in the fill: the clip columns are covered with the capture's
  column 8 instead, because the court's art repeats every eight pixels (the
  fence arches, the lane edges), so column 8 stands in for columns 0..7.
- **An object the GAME culled has no card, so it lies down.**
  The engine's scene draws one standing card per OAM entry, and the game
  hides a culled object by writing Y = $F8 into its slot. The flicker mod
  restores such an object by painting it flat into the picture — and the
  diorama reads that picture as its floor, so the restored character lies
  down in the court instead of standing in it, and flips between the two as
  the game's culling comes and goes (measured: frames 402/403 standing,
  404/405 lying down, same character).
  The fix: the flicker mod's presented list is handed to the diorama
  (`sdb_flicker_presented_list`), and the diorama puts the entries the
  machine does not hold back into the PRESENTATION's OAM copy — never the
  guest's — so the scene draws them standing, and the fill covers their
  flat art so the floor carries no second copy. The pieces have to land
  next to each other: the engine groups an actor's pieces by a four-index
  window, so they go in the tail of the OAM, in list order.
  **The list is bigger than the OAM, and that is the whole signal**: on a
  played session the mod's list holds 64-68 entries against 48-63 live OAM
  entries, and the difference is the objects the game culled. (On a replay
  of an idle session the two are the same size and the restore has nothing
  to do — so a fix that "does nothing" in one session and everything in
  another is the shape of this bug, and the session that matters is the
  one with the culling.)
- **Two objects that touch in the game do not touch in the scene.** A card
  is placed on the floor at the depth of its own bottom row, so the ball at
  a player's hip and the player's feet are at different depths and the
  perspective moves them apart: measured, the ball and the player touch in
  the flat picture (0-1 px) and are 8 px apart in the diorama at the frame
  where the game has them touching. There is no per-sprite depth control
  in the engine's API, so this is a stage-5 item (our own placement).
- **The running pose's leg is the game's own art.** The character's eight
  pieces are one card (the OAM's leg row sits exactly 8 px below the torso
  row, so they touch and the engine groups them), so the card's texture is
  the game's pixels and the seam between the torso and the leg is the
  game's own running pose. It reads more clearly in the diorama because the
  character now stands against the floor's art instead of over its own
  pixels.
- **The scene renders the native block, not the wide world.** The adapter's
  tile grid is hard 32 columns, so the scene source is the machine's 256
  columns and the wide margins become sky while a scene is presented. That
  is the stage-2 tradeoff; widening it means driving `nes_voxel_render`
  directly (per-cell `tile_pixels`, unique tile ids) — read
  `voxel_renderer.c`'s `find_clean_tile_sources` and texture keying before
  attempting it.
- **`cyc_video_native_x0()` is a CENTRED GUESS, and under the court camera
  it is wrong.** `cyc_presentation_sync()` sets `g_widescreen_left` from it,
  and the adapter reads that for the tile grid, the sprite mask and the
  source rect. The court camera puts the native block at `x0 = camera - 32`
  (the compositor's own declaration, `cyc_render_native_origin()`), which
  moves as the game pans — up to 100 columns from the guess at 16:9. The
  scene then samples the reconstructed margin instead of the machine's
  picture: the floor comes from one window and the players are placed in
  another, and the court reads as garbled with the players scattered
  across it. Our present path sets `g_widescreen_left` from
  `cyc_render_native_origin(g_render_width)` instead.
- **The renderer REFUSES a scene whose source rect leaves the canvas, and
  the frame then presents the flat picture while the trace says a scene
  ran.** `validate_scene()` wants `source_x + source_width <= output_width`.
  The court camera at 16:9 hangs the block off the right edge once the
  camera passes 202 (`x0 = camera - 32`, so `x0 + 256 > 426`), and the
  diorama's `diod` trace line printed anyway — 1137 "scenes" that were not
  scenes. Our present path now stands down on those frames and prints
  `diodx ... overhang`. **Clamping the source instead would shift the floor
  texture against the sprite cards**, so the picture would be wrong in a
  quieter way; standing down is the honest answer.
- **The scene's world is the machine's 256-column screen, so the court does
  not fit under the court camera** (the court's own width is 440 columns).
  The scene shows the block, magnified to fill the canvas, and the players
  the machine culled — the ones the widescreen margin draws host-side — are
  absent from it. Measured: the player x-clusters of the scene and of the
  flat picture agree where the player is inside the machine's window and
  differ (or are missing) outside it. "Zoom out" is therefore not a zoom
  knob: it needs a grid that spans the canvas (53 cells at 16:9), which is
  the stage-3 "own grid" work below.
- **`--present-out` appends its own `_%05d` + run counter:** actual files are
  `PREFIX_%05d_NNNNN.png`, with the literal `%05d` in the name. A shell test
  like `ls dir/wd_*46*` silently matches only frames whose number *contains*
  46 (46/146/246 ...). Count with `ls ... | grep -c` or glob `_*.png`, and
  pair files by the trailing counter.

## Open questions

- Pitch default: 35 is a first guess — tune on a played match screenshot.
- Damage digits in OAM: the renderer's `sprite_visible` policy may want to
  keep them as flat cards or drop them from the scene; decide by looking at
  a match, not in code.
- Zoom/sprite-scale options: expose only if a play session asks for it.
- Sampling the widescreen margins as scene court (the wide world tilted)
  is the natural stage-3 follow-up; it needs our own scene (see the trap
  above) and re-opens the anchor/margin questions — read research §28 and
  §35, and expect margin-sprite placement rules to matter inside the scene.
