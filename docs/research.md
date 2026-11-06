# Research Notes — Super Dodge Ball NES Recompilation

> Living notes. RetroPortingToolKit docs reference: https://github.com/RetroPortingToolKit/RetroPortingToolkit.com/tree/main/data/docs

## Summary of Findings

Cycle backend is the only play path; legacy runner retired (§§18–19 keep its game knowledge).
Team-select verified byte-exact vs Mesen from boot (RAM/OAM/palette/CIRAM, 400-frame TAS); blargg
cpu tier 25/25.

**Character flicker: SOLVED, all three causes** (§2, §2.1). None of them is emulator
sprite-limit removal; the game throttles its own sprites three ways, and two more sprite
classes turned up afterwards that no cursor-bump hook could see.

1. OAM is built in place at `$0200` behind a cursor `$0617`, characters are 8 sprites each, and
   the `BEQ` bail at `$84B6` stops emission at 64 slots, so the missing tiles are never
   computed. Truncated on 79% of match frames. Fixed by host-side redraw over a captured
   sprite list.
2. A whole character vanished 4 frames in 9 while OAM sat at 46-54 of 64. The cause is the
   game's own **object culling**: `$E32D` refuses to put an object on the display list at
   `$067C` when its state byte `$43` has bits 4-6 equal to `$20`, and rotates which object it
   refuses. Three gates on that path (`$E34A`, `$828A`, `$8200`), all overridden. Box-ink
   stdev 55.0 → 16.6 with zero frames still culled.

Shipped as the opt-in `super-dodge-ball.character-flicker` mod (off by default pending a full-playthrough test; 10 hook sites,
`src/cycle_seeds.txt` so the hooked code is recompiled — hook sites do not exist on the
interpreter). Fix 1 is presentation only; **fix 2 is not** — it makes the guest emit more
sprites, so its cycle count and NMI phasing shift slightly (§2.1). Two more sprite classes
turned up after that and are hooked the same way: the floating damage numbers and the
team-select position numbers (§2.1).

Frame comparison (MesenCE reference) and the blargg suite are the standing gates.

**Presentation mods: three, all opt-in** — `super-dodge-ball.character-flicker` (§2, §2.1),
`super-dodge-ball.ppu-overclock` (§23) and `super-dodge-ball.widescreen` (§25, §26). The
widescreen package is one feature: it presents the wider canvas, reveals the clipped
left-hand columns and draws the players the game culled off-screen, because the same
compositor does all three. Only the flicker fix changes guest behaviour, and only in
its culling half; overclocking changes console *timing*; **widescreen changes nothing at
all** — it reads the nametable the frame already wrote and re-presents the picture.

**Audio: band-limited synthesis, selected by this game (patch 003, §37).** The legacy
path's per-sample box average decimates without a low-pass, so mixer edges above 24 kHz
fold into the audible band — a 30 kHz component survives as an 18 kHz alias at **23%**
of its amplitude. Super Dodge Ball selects a clean-room band-limited step synthesizer
(65-tap windowed sinc, four-term Blackman-Harris, 256 phases) at power-on. Pitch, channel
clocks, the nonlinear mixer and the console output stage are unchanged; the engine
default stays the legacy path, so every other game's PCM is byte-identical.

**Widescreen: the margins are already in the nametable, and so are the sprites** (§25, §26).
Presenting 16:9 / 21:9 / 32:9 (426 / 560 / 854 columns) needed **no engine patch** — the widths
and the compositor API are already upstream. The court's world is a 512-pixel looping stadium
that is byte-identical across a whole match, so margin pixels are resolved the way the PPU
resolves them rather than remembered the way wideNES does. Reconstruction agrees with the
machine's own background capture to 1-2 px in 61440, and the stock 256-column centre is copied
back so it stays pixel-identical. Overscan is measured, not assumed. And the margins hold
sprites too: the game places every sprite in a **16-bit** screen coordinate and then hides
anything outside `[4, 255]`, so the placement is recovered from the accumulator one instruction
before the cull — **40% of objects are off-screen at any time** (§26).

---

## 2.1. Second Flicker: the game's own object culling (SOLVED)

A second, independent flicker: one character vanished entirely for **4 frames out of every 9**
and came back for 5, forever. Unlike the truncation above, OAM sat at **46-54 of its 64 slots**
the whole time, so this was never a budget. It looked deliberate, and the first attempt --
holding a sighting and redrawing it -- produced *doubling*, which suggested game logic.

It was not game logic. It is the game **culling its own object list**, in three places, and all
three are now overridden.

### What the list is

Objects do not go straight to OAM. `$E32D` (fixed bank) builds a display list each frame:

- the object's **state byte `$43`** decides whether it is added at all,
- its 7-byte **display record** is `$0618 + 7*index` (pointer table at `$E3A2`, mirrored at
  `$80B8`), record byte 0 is a copy of `$43`,
- the list itself is 16-bit ids at **`$067C`**, count **`$067A`**, byte cursor **`$067B`**,
- **`$8040`** (switchable bank) bubble-sorts that list by the id's high byte (`$067D` vs
  `$067F`, swapping four bytes at a time) and then calls **`$821E`** per entry, which reads the
  record, sets up the emitter state and jumps into the sprite-list walk at `$8348`.

So `$4E` (record byte 0) is the same `$43` the builder gated on, and the whole path is keyed
off that one byte.

### The three gates

**1. `$E34A` -- the builder refuses to add the object.**

```
$E34A: LDA $43 / AND #$70 / CMP #$20 / BEQ $E378
$E352..$E377   append: id into $067C/$067D, INC $067A, $067B += 2
$E378:         either way, write the record from $43/$41/$42
```

Bits 4-6 of `$43` equal to `$20` means the object never enters the list, so `$821E` never sees
it. **No hook at the emitter can reach it** -- that is what made the first attempt look like a
dead end, and why the continuation note's "hooks at emission sites are too late" was right for
the wrong reason.

Measured over a 905-frame match: the flag is set on **229 frames, never on two objects at
once**, and the object it names rotates (object 4 early, object 3 from frame ~748). Each
object's own counter decrements one step every 9 frames and bit 5 is simply its low bit. A
cull that always sacrifices someone, never the same someone twice running, is not design.

**2. `$828A` -- the emitter skips a record whose flag bit 5 is set.**

```
$827A: BIT $4E   bit 6 -> extra path      $8281: AND #$10  bit 4 -> $82DD
$828A: AND #$20 / BNE $8293  (RTS: emit nothing)     $8290: JMP $8348  (emit normally)
```

Same byte, so an object put back on the list is still filtered here. This gate alone is
unreachable: with gate 1 closed the object never arrives.

**3. `$8200` -- the crowded-stack cull.** `$8156-$8172` runs once per frame; when `$81A2`
counts four or more list entries within `$20` pixels it calls `$8200`, which shifts the list
down over one entry (the rotating table at `$8173` picks which) and decrements `$067A`. Much
rarer -- 42 calls in 910 frames -- and it was the unconfirmed lead section 2 left behind.

**The SNES port disabled gate 3 outright**: `RTS ; disable sprite flickering`. That comment was
the whole answer, sitting in the one routine nobody had looked at.

### Why nothing about the object changes while it is hidden

Same record, same position, same tiles as the frames either side. The game is hiding something
it drew a frame earlier, not skipping a transitional state -- which is also why temporal
holdover doubled instead of filling in.

### The fix

Five more content-keyed `[[mod_function_hook]]` sites for §2.1's emitters (`src/game.toml`) plus six
`cycle_seed_file` roots (`src/cycle_seeds.txt`):

| site | bank | what the callback does |
|---|---|---|
| `$E378` | 7 | replicate the append `$E352-$E377` skipped: id, high byte per `$E35F-$E36C`, `INC $067A`, `$067B += 2` |
| `$8231` | 5 | clear bit 5 of `$4E`, the zero-page copy the emitter is about to branch on |
| `$8200` | 5 | return 1, which emulates that routine's RTS and leaves the list alone |
| `$96B9` | 3 | capture the floating damage-number pair (below) |
| `$A394` | 4 | capture one block-copied sprite per iteration, slot from X (below) |

All three culling gates are needed. Re-adding the entry without `$8231` still filters at emit time; `$8231`
alone never sees the object.

**The seeds are the whole reason this was possible.** A hook site only exists in recompiled
code (`hook_site_here()`: `if (!s_hook_cfg || INTERP(e)) return false`). `$8040`, `$821E` and
`$E32D` are reached only through a dispatch path static discovery does not walk, so they ran on
the cycle interpreter -- 37% of all cycles in a match. A hook declared at `$8231` compiled,
bound, and never fired: the instruction was emitted as an orphan entry with nothing reaching
it. `4k:14:8040`, `4k:14:821E` and `4k:1E:E32D` (measured with `--miss-log`) fix that;
native share went 62.4% -> 65.1% and the total cycle count did not move.

**Later (2026-10-21):** the same miss-log trick was applied to *everything* else that ran
interpreted, and the file now carries 14,087 more addresses on top of the six. The native
share over a 3000-frame match went from ~55% to **99.8%**, and the guest could not tell:
the `--frame-log` over four vectors is byte-identical between the two builds (381,900,012
bytes each) with the cycle count identical to the digit, and with the three mods enabled
both report the same 107,417 hook callbacks and 157 handled. It costs no measurable
speed. See the summary in §19 and docs/known-issues.md, "Model notes".

**Gotcha, cost one build:** `$E35F-$E36C` is `LDA $49 / BPL +5 / LDA #$00 / STA $067D,X` then
`BEQ +5 / LDA #$FF / STA $067D,X`. So `$49` zero leaves `$48` alone and any other positive
value forces `$FF`. Read it the other way round and the restored entry gets sort key `$FF`,
lands behind everything, and the character above it draws in front -- a layering artefact that
looks like a z-order bug and is really a transcription error in the sort key.

### A third, separate artefact: the runaway capture list (SOLVED)

Long after the two flickers were fixed, playing on produced a much uglier symptom: **hit
anyone with the ball and the screen filled with copies of the court in a trail**, like an old
mouse cursor. It is not the game's, and not the culling fix's doing directly — it is the mod's
own list bookkeeping failing in a state the earlier tests never reached.

The mod assembles each frame's sprites into `build` and detects a new list by "the cursor went
back to slot 1" (`$0617 == $04`). That is the common case, but it is **not the only one**. In some
game states a list begins at a higher slot, because the emitters that would fill slots 1-2 have
nothing to draw. Measured, after throwing all game:

```
frame 940  last capture cur=$F4   list length 61
frame 941  first capture cur=$0C  ... $F0        <-- $04 never appeared
frame 942  ... $F4 $F8 $FC $FC   <-- the cursor pin holds it there
```

With no boundary, `build` never restarted: it grew by ~57 sprites every five frames, hit
`SDB_MAX_SPRITES` (512) and overflowed ~57 more **per frame, forever**, while
`sdb_present()` happily painted every one of them. That is the smear.

**Two fixes, both needed.**

1. **Treat a cursor that has gone backwards as a new list**, alongside `$04`. Nothing inside one
   list moves it backwards: it only steps +4, and once the pin engages the tail reads `$FC,
   $FC, $FC...`. The game's save/restore around `$DBDB` re-reads the same value, which is not a
   decrease. So the test cannot fire mid-list.
2. **A backstop.** Past `SDB_LIST_LIMIT` (256, against a measured maximum of 77) the mod
   publishes what it has and starts again, and says so on stderr. This exists so a future
   detection miss degrades into one odd frame instead of a permanent smear — and it is never
   silent, because a silently wrong picture is the failure mode this mod exists to remove.

`SDB_TRACE=1` prints one line per frame (`frame peak-list overflow published-list saw-$04
backstop-trips`). That is what localised this in a headless run without watching 1600 frames,
and it is the thing to reach for first next time. `SDB_TRACE_CAPTURES=<from>-<to>` dumps every
capture in a range, which is what showed the `$F4 -> $0C` jump.

Reproduction: `tas/vectors/sdb_idle.input` up to frame 445, then hold **B** (throw — A passes,
A+B jumps) on a 12-on/12-off cycle, into the match. The runaway begins around frame 941.
That schedule is now the tracked vector `tas/vectors/sdb_throw.input`.

### Two more sprite classes the capture never saw (SOLVED)

**Damage numbers.** When a player is hit, a digit pair floats above him showing the lost
energy (tiles `$F0`-`$F9`, OAM slots 1-2). Their emitter (`$966D`, bank 3) writes both
sprites in one go, so its cursor bump steps by 8, not 4 (`LDA $0617 / ADC #$08 /
STA $0617` -- the only emitter with that shape, and it has no wrap bail). It was never
hooked, so the numbers were never captured and the mod never drew them: the one thing on
screen that says a hit landed was missing. Hooked at `$96B9` with a two-sprite capture;
a cursor that would wrap is pulled back to `$F4`, whose `ADC #$08` lands on `$FC`, so
only slot 63 is ever overwritten -- the same deal as the single-sprite pin.

Measured (`tas/vectors/sdb_throw.input`, frames 895-1400): guest OAM holds the digits
108 frames on both sides (stock 922-1029, mod 939-1046 -- same length, shifted by ordinary
guest divergence), and the mod presents them all 108 with zero gaps. Duration is
untouchable by construction: the mod copies OAM bytes, and emission and clearing stay
100% guest-side.

**Menu position numbers.** The team-select court diagrams' position digits (tiles
`$05`-`$08`, `$22`) come from a third emitter shape: the block copier at `$A36C`
(bank 4), which streams up to 8 sprites from a static table (`$A3DC`) stepping an X
register loaded from the cursor -- no per-sprite bump at all, just one `STX $0617`
when the loop is done. No bump hook can ever see them. Hooked per copied sprite at
`$A394` (the first instruction after all 4 bytes are written, and only on the copy
path -- iterations the `$A3A1` gate skips jump over it), reading the slot from the CPU
registers and sharing the boundary/prefix/backstop handling. Nothing is pinned: the
loop's own final store commits the cursor, so wrapping behaves exactly as stock.

### Prefix carry-over and done-freshness (the rest of the missing-sprite story)

Hooking the emitters was not enough for sprites that *sit* in OAM. The damage digits
persist in slots 1-2 long after their emitter last ran, and a list that restarts at
`$0C` never re-reads them -- so after the one emission frame, later lists silently
dropped them again. Hence two follow-ups, both in the shared restart path:

1. **Prefix carry-over.** On a restart at cursor `$0C` or above, the slots below it keep
   whatever OAM holds, and the native picture draws them -- so the restarted list opens
   with those slots copied verbatim, in slot order. That is not blending two builds: it
   is reading the machine's own OAM page for slots this list does not cover, which is
   exactly what the PPU draws there.
2. **Done-freshness.** The first-capture frame used to present the published list
   unconditionally -- but after an emission gap that list predates what sits in OAM now
   (measured: digits shown 1 frame, then gone while OAM still held them). Now it falls
   back only to a list published on the immediately previous frame; anything older loses
   to the new build, partial or not, because the new build with its prefix is what the
   machine's OAM page actually holds. Normal two-frame builds behave exactly as before.

### Verified (cycle backend, `--present-out`, same schedule both ways)

Reproduction vector `tas/vectors/sdb_idle.input`, `--ram-init zeros`, frames 700-909
(re-verified on the current binary: prefix, freshness, numbers and block-copy hooks all
landed after the first measurement, and the numbers are unchanged):

| | B's box ink, frames 700-909 |
|---|---|
| stock | 543-741, **stdev 55.0** (B culled on 106 of 210 frames) |
| mod | 677-741, **stdev 16.6**, **0 frames** at stock's culled value |

- **0 frames** where the culled character is still missing; **0 frames** below the ink of any
  frame stock drew him on.
- Inside B's box the mod matches stock exactly where stock drew him (frame 866: 0 differing
  pixels in the box). Whole-frame sameness is NOT claimed: the culling fix shifts guest
  timing by a couple of cycles, so blink-phase elements (menu cursor, roster scroll) sit a
  frame apart between runs -- same game flow, different phase. Regional ink plus eyeballing
  is the gate, not whole-frame equality.
- Damage numbers (`tas/vectors/sdb_throw.input`, frames 895-1400): guest OAM holds them 108
  frames both sides, mod presents all 108 steadily, zero gaps. Duration matches by
  construction (the mod copies OAM bytes; emission and clearing are guest-side).
- Menu position numbers: bottom halves of menu frames 100-400 pixel-identical except
  blink-phase cursor frames; the court-diagram region at frame 150 is 0 differing pixels.
- Cycle count unchanged: 27,097,877 stock vs 27,097,876 mod over 910 frames; mod-off
  (empty catalog) output byte-identical to stock on all 1100 frames.

### What it costs the guest (not nothing, and not "presentation only")

The first fix was presentation only: same cycle count, and only `$02FD`/`$02FF` differ. **This
one is not**, and the claim had to change. Measured mod-on vs mod-off over 910 frames:

- **OAM** differs on 484 frames -- that is the point, and it is the only intended change.
- **Sprite slot 0 never differs on any of 910 frames**, so sprite-0 hit is unaffected.
- **CPU RAM**: the display-list machinery (`$067A`, `$067C`-`$0693`), the OAM page, transient
  zero-page/stack scratch, and a set of per-object timers that settle at a constant offset
  (usually +5 ticks). Object positions and the ball do not differ.
- **CIRAM -- the picture -- is identical on 899 of 910 frames**; the other 11 differ by 1-2
  bytes at `$2070`, a frame-boundary phase effect.

The cause is unavoidable: making the game emit an object it had culled *is* extra guest work,
so the guest runs a couple of cycles ahead and NMI phasing moves. Nothing in gameplay reads
`$2002` (all ten reads are in the fixed bank's vblank code) and nothing reads `$067A`/`$067C`
outside the sprite machinery, so the game cannot observe the difference -- but "cannot observe"
is not "byte-identical", and the docs should say so.

---

## 1. ROM Technical Specifications

- **Format**: iNES 2.0 header (`4E 45 53 1A 08 10 10 08 00 00 00 00 00 00 00 01`)
- **Mapper**: 1 (MMC1 / NES-SLROM PCB, MMC1B2 variant)
- **PRG ROM**: 128 KB (8 × 16KB banks) · **CHR ROM**: 128 KB (16 × 8KB banks)
- **Mirroring**: Horizontal · **Battery**: None · **TV System**: NTSC
- **CRC32 of the payload** (after the 16-byte header): `689971F9` — the identity the mod packages target
- **SHA-1 of the whole file**: `75dad8b461864ddd396c75bdb68378bb2bc47d99` · **CRC32 of the whole file**: `9400BA7F` · **SHA-256 of the whole file**: `36fe18ef11f9dc7ac1dc563f4b4a6af84fb48a04660f2cabe7885dc24983fa3a` (the build log's "ROM SHA256") · **SHA-256 of the payload**: `28ce7c337755f30a99cfbd1ad0bed56c8e43ee18b461b6dfcbbf77b7ddbcd035` (what the launcher checks)
- **CIC chip**: 6113B1 · **File size**: 262,160 bytes

---

## 2. Sprite Flickering Analysis

> **Measured, not inferred.** Everything below is from `--frame-log` OAM/CIRAM dumps of the
> cycle backend plus 6502 disassembly (`tools/dis65.py`). Analysis scripts live in `tools/`
> (scratch, gitignored). The earlier "Method 2 software sprite removal" hypothesis is **wrong**.

### The Symptom

A character renders as head-and-arms only, lower body missing, and **flickers frame to frame**:
the same on-screen character is whole on frames 444/446/448 and truncated to 3 tiles on
450/452/454. Reproduce: drive a TAS past team-select into a match, then `--shot-every 1`.

### Corrected mechanism

The game builds OAM **in place** in the DMA source page and walks an **8-bit byte cursor**:

- OAM DMA source is page `$02` — `$FE34`: `LDA #$02 / STA $4014` → OAM = `$0200-$02FF`.
- The byte cursor is `$0617`, reset to `#$04` (sprite slot 1) each frame. Every emitter writes a
  complete 4-byte sprite at `$0200+cursor`, then does `LDA $0617 / CLC / ADC #$04 / STA $0617`.
- Five cursor-bump sites: **`$A2F7`, `$A330`** (bank 4) and **`$8116`, `$8338`, `$84B6`** (bank 5).
  Each fires once per emitted sprite.
- **Characters are 8 sprites each** (16×32 px = four 2-tile rows). A full match needs ~9
  characters ≈ 72 tiles, more than OAM's 64 slots.

**The truncation:** only **`$84B6`** has a bail — `BEQ $84E5` right after the cursor store — so when
the cursor wraps `$FC → $00` the character emitter **stops emitting**. The other four sites simply
wrap and overwrite slot 0, so they never truncate.

**The game never computes the dropped tiles.** `$0300+` (just past the DMA window) holds no sprite
data at the cut, so the missing tiles do not exist anywhere. That is why emulator "Remove Sprite
Limit" does nothing: the sprites were never emitted, not merely hidden.

**Measured frequency:** over a 466-frame match, **370 frames (79%)** have a truncated character and
**the cut position moves** (X=46, 63, 70, 207, 37, …) as sprites come and go — that movement *is*
the flicker. OAM saturates at 64 on 102 frames.

**Secondary, genuine hardware cause:** the cycle PPU implements the real 8-sprites-per-line limit
(`hw_ppu.c`: `oam2` full + `overflow`), and 8-tile characters push several scanlines over 8, so the
hardware independently drops ~8 sprites/frame. Real, but far less frequent than truncation.

### Fix (two layers)

1. **Remove the budget truncation.** `[[mod_function_hook]]` at the `$84B6` bail, content-keyed on
   its bytes so no game bytes live in the repo. When the cursor is about to wrap, capture the sprite
   just written at `$0200+$FC` into a host-side list and pin `$0617` so the `BEQ` never fires; the
   game then emits every sprite it intends. Capture the other four bump sites too, so the host list
   holds *all* emitted sprites in OAM-slot order (slot 0 = frontmost).
2. **Host-side redraw.** `cyc_render_capture_background(true)` + `cyc_render_background()` for a
   sprite-free background, then draw the captured list (CHR via `cyc_render_chr`, palette via
   `cyc_render_palette`, `cyc_render_tile` for 8×8/8×16, H/V flip, palette select). Presented through
   the `present` callback in `cyc_host_extras.h`, which works at native width 256 — unlike
   `cyc_render_set_compositor`, which is dormant at width ≤ 256.

Native PPU evaluation, sprite-0 hit and IRQ are untouched; only presentation changes. Ship as a
`.nesmod` package + trusted plugin, `default_enabled = false` for now (level-switch ghosts open), surfaced in recomp-ui's Mods screen.
Requires our own `CMakeLists.txt` (declaring `CXX`) calling `nesrecomp_add_cycle_game(... MODS
GAME_ID ... HOST_EXTRAS ...)`; the shared `project/CMakeLists.txt` is inside the submodule.

**The build spans two frames.** The game resets `$0617` to slot 1, then emits a slice per frame
until the whole list is in `$0200`. The host list must therefore span a whole build, and emit
order *differs between builds* - a half-assembled list must never be blended index-wise with the
previous one (that draws both, out of order, which is a different, worse artefact).

Present the last COMPLETE list only while the build is genuinely still in progress, i.e. on the
**first** capture frame. From the second capture frame on the build is whole. Falling back on
*both* capture frames leaves the picture one full build stale on one frame in six - a 6-frame
pose shimmer, since characters animate on that same 6-frame period.

**Blit.** Walk the pixels yourself, mirroring `cyc_render_sprites` (runner/cyc/cyc_render.c) row
for row. Do NOT call `cyc_render_tile` once per scanline: it paints a whole 8x8 tile per call, so
that stacks eight overlapping copies that overwrite each other's pixels - which shows up as
doubled, wrongly-coloured sprites.

**Verified result** (cycle backend, `--present-out`; "ink" = non-background pixels in the
recovered character's box, frames 440-469):

| | body ink | stdev |
|---|---|---|
| stock | 651-670 | **8.7** (flickers) |
| mod on | 651 | **0.0** (steady) |
| mod off | 651-670 | 8.7, byte-identical to stock |

On the frames stock already drew correctly the mod is pixel-identical (3/3). The overrun tail is a
coherent mirrored character (same Y rows, same tiles, X swapped left/right, `attr=$41` = HFLIP +
palette 1) - genuine game output, not overrun garbage. Guest machine unchanged: identical cycle
count and only `$02FD`/`$02FF` differ (sprite slot 63, which the cursor pin overwrites).

**Second artefact (also fixed).** Beyond truncation, on one frame in six the game emits so little
that a whole character is absent from OAM entirely - at f437 stock renders *nothing* where a
character stands. It is present in the other five frames, so it is a build-slicing artefact, not
game logic. Presenting the last complete list on the first capture frame only keeps it drawn. That
region's ink stdev went 8.7 -> 0.8, and the originally-truncated character's 8.7 -> 0.0.

**Related, now resolved in §2.1:** `$8200` (bank 5) removes an entry from the object list at
`$067C` (count `$067A`), and the SNES port replaces it with `RTS ; disable sprite flickering`.
That comment turned out to be the second flicker's whole mechanism - the game culling its own
object list, three gates of it, all now overridden by the mod. The port still leaves `$84B6`
byte-identical and caps its own OAM translation at 64 sprites (`CPY #$100`), i.e. it keeps the
truncation fix; its "flicker" commits were the list-compaction routine and an inverted OAM
priority bit.

### SNES Port

Rumbleminze's SNES port (`rumbleminze/super-super-dodge-ball`) needs no software fix — the SNES has
128 OAM slots and 32 sprites/scanline, so the same game logic runs with far more headroom.

---

## 3. NESRecomp Framework

### Architecture

NESRecomp is a **static 6502 recompiler** — not an emulator. It translates NES ROM machine code to C at build time, compiled to native x64.

**Three main components:**
- **Recompiler** (`recompiler/src/`): Function discovery via BFS from RESET/NMI/IRQ vectors, C code generation. Key files: `code_generator.c`, `function_finder.c`, `game_config.c`, `cpu6502_decoder.c`
- **Runner** (`runner/src/`): NES hardware emulation — PPU, APU, mapper, input, save states. Key files: `runtime.c`, `main_runner.c`, `ppu_renderer.c`, `mapper.c`, `interp.c`, `apu.c`, `controller.c`, `debug_server.c`
- **Game project** (`src/`): `extras.c` (hooks), `game.toml` (config), `generated/` (auto-generated C)

**How function discovery works:**
1. Start from vectors (RESET, NMI, IRQ) in the fixed bank (bank 7, `$C000-$FFFF`)
2. BFS: follow JSR targets, branch targets, JMP targets
3. On JSR: add target as new function
4. On RTS/RTI/BRK/JMP: stop current function
5. Register state propagation tracks A/X/Y constants to detect bank switches
6. Pointer table scanner finds dynamically-dispatched functions (4+ consecutive 16-bit LE values where each target decodes as valid code for 7+ instructions)
7. RTI hijack detection: scans for `STA $01NN,X` writes followed by `LDA #imm` pushes

**How the dispatch table works:**
- `call_by_address(uint16_t addr)` — basic dispatch, returns 1 if recompiled function exists
- `call_by_address_cb(uint16_t addr, int caller_bank)` — with bank fallback
- `nes_dispatch_call(addr, caller_bank)` — depth-counted, for JSR sites
- `call_by_address_tail(addr, caller_bank)` — deferred JMP tails
- On miss: falls through to interpreter (if enabled) or dispatch-miss policy

**Supported game.toml directives (full list):**
- `[game]`: output_prefix, push_all_jsr, disable_ptr_scan, disable_secondary, deduplicate_functions, symbol_file
- `[mapper] bank_switch`: addresses of bank switch routines
- `[[trampoline]]`: bank-switch trampoline config
- `[[inline_dispatch]]`: indexed dispatch via inline address table
- `[[inline_pointer]]`: JSR reads inline bytes into zero page
- `[[nop_jsr]]`: skip JSR entirely
- `[[extra_func]] bank, addr`: force-create a function entry
- `[[extra_label]] bank, addr`: secondary entry point within existing function
- `[[data_region]] bank, start, end`: exclude from pointer scanning
- `[[sram_map]] sram_start, rom_start, bank, size`: SRAM-to-ROM mapping
- `[[replace_func]] addr, bank, scope`: replace function with extras.c
- `[[mod_function_hook]] addr`: mod callback hook
- `[[ram_read_hook]] addr, indexed`: hook for RAM reads
- `[functions] fixed = [...], bankN = [...]`: fixed native functions
- `[force_interp] fixed = [...], bankN = [...]`: force interpreter mode
- `[[stack_bail_func]]`: stack-bail function addresses
- `[[cond_bail_func]]`: conditional bail functions
- `[[merge_func]]`: merge two function bodies
- `[[merge_range]]`: merge all functions in a range
- `[[indirect_continuation]]`: indirect continuation targets
- `[[push_jsr]]`, `[[push_jmp]]`: JSR/JMP needing dummy push

**Runtime frame flow:**
1. `game_run_main()` is called (never returns)
2. CPU executes native code, calling `nes_instruction_boundary()` per instruction
3. `maybe_trigger_vblank()` checks cycle budget and fires NMI
4. `nes_vblank_callback()` runs `game_run_nmi()` then `game_post_nmi()`
5. `ppu_render_frame()` renders PPU to framebuffer
6. `game_post_render()` does post-render compositing
7. SDL presents frame; `g_frame_count++`

**Nested NMI policy:**
- `NESTED_NMI_POKE_SPIN_FLAGS` (default): skips handler, sets $1A/$20 spin-wait bytes
- `NESTED_NMI_RUN_HANDLER`: runs handler nested — used by SMB3

**Controller input:**
- `g_controller1_buttons` / `g_controller2_buttons` hold 8-bit button state
- Button bitmask: bit7=A, bit6=B, bit5=Select, bit4=Start, bit3=Up, bit2=Down, bit1=Left, bit0=Right
- NES controller uses serial shift register: strobe pin starts shift, each clock pulse shifts out one bit
- `$4016` returns `0x40 | (g_controller1_buttons >> 7)` when strobe is set; otherwise shifts out bit 7 first

**Key runtime globals:**
- `g_ram[0x0800]`: 2KB work RAM
- `g_sram[0x2000]`: 8KB battery SRAM
- `g_ppu_oam[0x100]`: 64 sprites × 4 bytes
- `g_ppu_pal[0x20]`: Palette
- `g_ppu_nt[0x1000]`: Nametable RAM
- `g_controller1_buttons` / `g_controller2_buttons`: Controller state
- `g_ppuctrl` / `g_ppumask` / `g_ppustatus`: PPU registers
- `g_code_window_base`: Code window base for bank switching
- `s_vblank_depth`: Current NMI nesting depth
- `s_ops_count`: Per-frame CPU cycle accumulator
- `s_frame_budget`: ~29781 cycles (NTSC dot-accurate)

### Proven MMC1 Support

- **Yoshi's Cookie** (MMC3): 100% playable, zero oracle divergence
- **Zelda 1** (MMC1): Fully playable
- **Metroid** (MMC1): Fully playable
- **Dr. Mario** (MMC1): Fully playable
- **Faxanadu** (MMC1): Fully playable
- **Super Mario Bros** (NROM/0): Fully playable

### Pipeline

```
NES ROM (.nes) + game.toml → recompiler binary → generated/<game>_full*.c + _dispatch.c
→ CMake + SDL2 → native executable
```
Regen command (repo root): `./external/nesrecomp/recompiler/build/NESRecomp "roms/Super Dodge Ball (USA).nes" --game src/game.toml --output-prefix "Super_Dodge_Ball_(USA)"`

### Limitations

- Generated C code is **not human-editable** (auto-generated, overwritten on recompile)
- Audio is basic (APU register writes captured, full mixing is WIP)
- Undocumented 6502 opcodes (DCP, ISC, SLO, RLA, SRE, RRA, SAX, +90 more) emitted as sized NOPs
- `BRK` treated as comment/stop, not real software interrupt
- Cycle accuracy: base cycle counts only; page-cross and branch penalties mostly not modeled
- Mappers 2, 3, 7, 9 not yet supported

### game_dispatch_override Deep Analysis

**Critical finding**: `game_dispatch_override` is ONLY checked in the **interpreter fallback path**, NOT in the native C dispatch chain.

- Native JSR/JMP to `func_FF08`: calls `func_FF08()` directly via dispatch table (`case 0xFF08: func_FF08(); break;`) — `game_dispatch_override` is NOT consulted
- Interpreter fallback for `$FF08`: `nes_interp_dispatch_bank()` calls `game_dispatch_override(addr)` — if returns 1, the real function never runs
- `nes_log_dispatch_miss()` also calls `game_dispatch_override(addr)` — if returns 1, no dispatch miss is recorded

This means `game_dispatch_override(0xFF08)` creates a **split-brain**:
- **Native code sees**: `func_FF08()` runs the MMC1 bit-bang (writes to `$8000-$FFFF`)
- **Interpreter sees**: Controller read sequence (strobes `$4016`, reads 8 bits)
- **Dispatch miss logging**: `$FF08` never appears as a miss (override swallows it)

**Runner's `$4016` handling is correct**: The runner (`runtime.c`) properly implements the NES controller strobe/shift register:
- `$4016` WRITE 0x01: sets `s_ctrl1_strobe = true`
- `$4016` WRITE 0x00 (after strobe): latches `g_controller1_buttons` into `s_ctrl1_shift`
- `$4016` READ: shifts out bits from `s_ctrl1_shift`, returns `0x40 | bit`
- `g_controller1_buttons` defaults to 0 in headless/smoke mode

**Working `game.toml` state**: `bank_switch=[0xFF08]`, minimal `fixed`, dis65-verified `extra_func` (banks 0/1/6), two `[[replace_func]]` (`$FCA0`, `$8393` bank 6), empty `[force_interp]`. Historical note: the override was removed from `extras.c`; the old `force_interp` entries never loaded (TOML didn't parse, §14).

**Historical hang (resolved, see §15)**: with the ppumask toggle, 3 frames then hang. Without it, frames complete.

### NMI Handler and func_NMI() Pattern

All successful NESRecomp games follow a standard pattern for NMI handling:

1. **The code generator auto-generates `func_NMI()`** (`code_generator.c` lines 4920-4978). It:
   - Resets `g_rti_target = 0`
   - Sets `g_code_window_base = 0xE000` (bank 7 for NES)
   - Calls the NMI vector handler (e.g., `func_FF3A`)
   - If `g_rti_target != 0` (RTI hijack), dispatches to the hijacked target via `call_by_address`

2. **The runner sets up the interrupt stack frame** before calling `game_run_nmi()`:
   - Pushes PCH placeholder, PCL placeholder, P (status flags) onto 6502 stack
   - Sets `g_cpu.I = 1` (interrupt disable)

3. **All games call `func_NMI()` from `game_run_nmi()`**:
   ```c
   // Dr. Mario: simplest case
   void game_run_nmi(void) { func_NMI(); }
   // Zelda, Yoshi, etc: wraps with verify/oracle sync
   void game_run_nmi(void) { verify_mode_run_nmi(); }
   ```

4. **RTI is now handled correctly** by both the code generator and interpreter. The codegen emits RTI as:
   ```
   g_rti_target = (PCH << 8) | PCL;  // stored from stack
   ```
   The runner checks `g_rti_target` after `game_run_nmi()` returns:
   - If `0`: normal RTI - restore registers from pre-interrupt snapshot
   - If non-zero: RTI hijack - post-NMI code runs via `call_by_address(g_rti_target)`

5. **No `force_interp` needed**: `force_interp` stays empty — `0xFF08` in it garbles graphics. All NMI paths run natively via `func_NMI()` gated on PPUCTRL bit 7 in `game_run_nmi()`.

**Debunked**: earlier notes claimed coroutine-scheduler code (`coroutine_scheduler_setjmp`, fibers) on the NMI path. No such symbol exists in the tree; `func_NMI()` runs cleanly. Do not re-add workarounds for it.

## 4. Zelda NES Recomp — Detailed Comparison

**Repository**: https://github.com/mstan/LegendOfZeldaNESRecomp
**Status**: Believed 100% playable — overworld, dungeons, bosses, items, caves, inventory all working
**NESRecomp submodule**: commit `27b281e` (pinned)
**Two builds**: stock (CRC `0x3FE272FB`) + HD Remastered (CRC `0xFD9C577F`)

### game.toml Configuration

```toml
[game]
output_prefix = "zelda"
symbol_file = "symbols.sym"

[mapper]
bank_switch = [0xFFAC]    # Proper MMC1 bit-bang routine at $FFAC

[[inline_dispatch]]
addr = 0xE5E2             # ASL A; TAY; PLA×2; LDA ($00),Y ×2; JMP ($0002)

[[sram_map]]
sram_start = 0x6C90
rom_start = 0xA500
bank = 1
size = 0x1370             # Zelda copies bank 1 ROM $A500 -> SRAM $6C90 during init

[functions]
fixed = [...]             # ~80+ entries
bank0 = [0x8300, 0xBFAC, 0xBF98]
bank1 = [0xA69D, 0xB3F9, 0xBFAC, 0xBF98, ...]   # ~100+ extra labels
bank4 = [0xBFAC, 0xBF98, ...]                    # Enemy AI dispatch targets

[[extra_label]]           # ~100+ entries for bank 1
addr = 0xA500, bank = 1
addr = 0xA570, bank = 1
...
```

### extras.c Architecture

- **SRAM persistence**: Uses shared `save_ram` backend
- **TCP debug server** on port 4370 (gated by `debug.ini`)
- **`game_on_init()`**: Debug server init, voxel init, SRAM legacy path migration
- **`game_on_frame()`**: Voxel hotkeys, debug server polling, input override from debug server
- **`game_post_nmi()`**: Debug frame recording
- **`game_run_nmi()`**: Delegates to `verify_mode_run_nmi()`
- **`game_run_main()`**: Supports `RUN_MODE_EMULATED` and `RUN_MODE_VERIFY`
- **`game_dispatch_override()`**: **Only handles SRAM remapping** (`0x6C90`-$7FFF → bank 1 `$A500`+). **Does NOT handle controller polling.**
- **Entity diagnostics**: `game_fill_frame_record()`, `game_handle_debug_cmd()` with `entity_snapshot`, `entity_slot` commands

### Key Differences from Super Dodge Ball

| Aspect | Zelda | Super Dodge Ball |
|--------|-------|-----------------|
| `bank_switch` | `[0xFFAC]` (proper MMC1 routine) | `[0xFF08]` (proper MMC1 routine) |
| `game_dispatch_override` | SRAM remapping only | Narrow `0xFE8A` PPUCTRL-shadow arm only |
| `sram_map` | `0x6C90`-`0x7FFF` from ROM `0xA500` | None (no-battery MMC1) |
| `extra_label` | ~100+ entries for bank 1 | None (add only with proof) |
| `data_region` | In `game.discovery.toml` | None |
| `inline_dispatch` | `0xE5E2` | None (add only with proof) |
| `force_interp` | Not present | Empty (stays empty) |
| Debug server | TCP on port 4370 | None |
| `game_run_nmi()` | Delegates to `verify_mode_run_nmi()` | `func_NMI()` gated on PPUCTRL bit 7 |
| Input | Recompiled code handles natively | Recompiled code handles natively (`$4016` served by runner; title waits for Start) |

### Zelda Issues (from ISSUES.md)

- **Black overworld background** — SRAM functions bank-switched but code generator hardcoded JSR/JMP to bank 1. Fixed by modifying `code_generator.c` to emit `call_by_address()` for SRAM-sourced functions.
- **Cave soft lock** — Entity spawning broken
- **Enemies don't spawn** — Smoke clouds play but enemies never fully spawn
- **Link only has upper body** — 8x16 sprite missing lower body tiles
- **New area renders as all-zeros briefly** — PPU nametable update timing
- **HUD "DCE" garbled** — Tile mapping for counter digits

---

## 5. Super Mario Bros NES Recomp — Detailed Comparison

**Repository**: https://github.com/mstan/SuperMarioBrosNESRecomp
**Status**: Fully playable
**249 commits**, mapper 0 (NROM) — no bank switching

### Key Differences from Super Dodge Ball

| Aspect | SMB | Super Dodge Ball |
|--------|-----|-----------------|
| **Mapper** | NROM (0) — no bank switching | MMC1 (1) — working via `bank_switch=[0xFF08]` |
| **game.toml** | Has `[[mod_function_hook]]`, `[[ram_read_hook]]`, `[[inline_dispatch]]` | Minimal: `fixed` + bank-0 `extra_func` + `replace_func $FCA0` |
| **extras.c complexity** | Moderate (delegates to mods) | Low (family-shape hooks + one replacement) |
| **NMI handling** | Native, no override | Native `func_NMI()` gated on PPUCTRL bit 7 |
| **Input** | Recompiled `ReadJoypads`/`ReadPortBits` handles natively | Recompiled code + runner `$4016` emulation |
| **Bank switching** | None needed | Working (`$FF08` routine, `$A220`-table entries verified) |
| **Debug server** | TCP on port 4370 | None |
| **game_dispatch_override** | Returns 0 (not needed) | Narrow `0xFE8A` arm only |
| **`game_run_nmi()`** | `verify_mode_run_nmi()` | `func_NMI()` gated |

### SMB extras.c Key Features

- **No game-specific initialization** in `game_on_init()` — just watchdog, widescreen, voxel, mod init, debug server
- **`game_run_nmi()`** simply calls `verify_mode_run_nmi()` — the recompiled code handles NMI natively
- **`game_run_main()`** supports `RUN_MODE_EMULATED` and `RUN_MODE_VERIFY`
- **Input handling**: Via `game_smash64_update_input()`, `game_sonic_update_input()`, etc.
- **Audio**: Mod-specific (Sonic uses YM2612 via ymfm)
- **TCP debug server** on port 4370 with full RAM inspection commands
- `game_dispatch_override()` returns 0 (not needed for NROM)
- `game_ram_read_hook()` delegates to `game_smash64_ram_read_hook()`

### SMB Commit History Insights

Key commits showing what made it work:
1. Started with working NESRecomp base, then layered on widescreen, character replacements, voxel, debug server
2. `Merge pull request #6 from vibecodekun/feat/sonic-s3k-accuracy` — Latest merge
3. `Vendor ymfm for YM2612 emulation` — Audio dependency
4. `Pin merged widescreen engine master` — "Build passed; 120/120 stock smoke hashes match"

---

## 6. RetroPortingToolKit Documentation

### Source

Fetched from https://github.com/RetroPortingToolKit/RetroPortingToolkit.com/tree/main/data/docs — 54+ markdown files across 7 sections:
- **01_start**: What is static recompilation, how a port is made, is this emulation, quickstart
- **02_concepts**: Recompiler and runtime, code discovery, HLE vs LLE, code you can't see ahead of time, co-simulation, accuracy and burndowns, timing models, determinism, the game file you supply, glossary, start with original game
- **03_platforms**: NES, SNES, PlayStation, GBA, Genesis, Master System, DS, Virtual Boy, CD-i
- **04_guides**: Build a toolchain, port a game, write a mod, translate a game, add widescreen, debug a divergence, set up co-simulation, release a port
- **05_agents**: Start here, house invariants, verification rituals, failure modes, machine surfaces, contributing as an agent, when you cannot run the game
- **06_reference**: CLI, TCP protocol, TCP port registry, mod manifest, configuration, catalog schema, status vocabulary, errors and exit codes, site tools
- **07_fleet**: Repositories, lineage and credit, licenses, provenance

### House Invariants (from 05_agents/02_house-invariants)

1. **No stubs** — Never create stub functions that return default values
2. **Fix the tool, not generated code** — If generated code is wrong, fix the recompiler or game.toml config
3. **Find first divergence** — When a port breaks, find the FIRST frame where it differs from the oracle
4. **Classify the layer** — Is the divergence in codegen, runner, config, or game logic?
5. **Fix the source** — Fix the root cause, not the symptom
6. **Dispatch misses are blocking** — Every `call_by_address` target must be a recompiled function
7. **Never edit generated/ directly** — Always regenerate via NESRecomp
8. **Align on hardware events** — Prefer VBlank, DMA completion, timer overflow over frame numbers
9. **Use always-on traces** — Ring buffers and history queries recording before the bug happened
10. **Treat dispatch misses as blocking** — Can skip a whole subroutine without crashing
11. **Unknown is allowed** — Guessing is worse than saying "unknown"
12. **Prove the change** — Build output, test output, dispatch-miss status, coverage, oracle comparison

### Failure Modes (from 05_agents/04-failure-modes)

| What you see | What it may mean |
|---|---|
| One behavior never happens | A dispatch miss skipped a subroutine |
| A fix disappears later | The agent edited generated output |
| The fix only works for one game | A framework bug was hidden in game config |
| Tests pass but the game is wrong | The test did not cover the route |
| Native and oracle diverge at different places each run | Route not deterministic, or input timing changed |
| Two implementations agree on a wrong value | They share the same bug |
| A visual bug appears after a timing tweak | Timing tweak changed real game behavior |
| A release archive is too large or suspicious | May include generated junk or forbidden inputs |

### Verification Rituals (from 05_agents/03-verification-rituals)

- Build proves the compiler accepted code, not that the game is correct
- Dispatch misses must be empty or unchanged for a known reason
- Coverage must not regress
- Co-simulation: both sides must stop at same guest-time checkpoints
- TCP input: good for menus and simple button presses, not replacement for skilled gameplay
- Use hardware events (VBlank, DMA, timer overflow) not frame numbers
- A green build is weak evidence — a green test suite is stronger

### Port-a-Game 6-Step Workflow (from 04_guides/02_port-a-game)

1. Identify the exact game (title, region, revision, hashes)
2. Fetch the framework (pin matters — newer framework can change everything)
3. Teach the recompiler about the game (functions, data, banks, indirect calls)
4. Generate the code (check for dispatch misses)
5. Build and run (expect game to ask for game file)
6. Fix the right layer (problem → belongs in: recompiler, runtime, config, discovery, mod)

### What Does Done Mean?

Booting is not done. A useful bring-up checklist:
- Does the file identity check work?
- Does the game reach title screen?
- Does input work?
- Can you reach gameplay?
- Do saving and loading work?
- Does audio behave?
- Do menus and transitions work?
- Are dispatch misses resolved?
- Has the port been compared against a reference?

---

## 7. MesenCE API Research

### MesenCE as Oracle

Frame reference generation uses the **MesenCE binary directly** (`external/mesence/Mesen`) with `--testRunner` mode and a Lua script (`tools/frame_gen/export_frames.lua`). The Lua script registers an `endFrame` callback using `emu.addEventCallback()` and captures frames via `emu.getScreenBuffer()` and `emu.getScreenSize()`.

The co-simulation compares recompiled game screenshots (via `--save-screenshot`) against MesenCE reference frames. See `tools/frame_gen/run_frames.sh` and `tools/frame_gen/export_frames.lua` for the implementation.

### MesenCE Lua API (Full Reference)

**Memory:** `emu.read()`, `emu.write()`, `emu.read16()`, `emu.write16()`, `emu.read32()`, `emu.write32()`, `emu.convertAddress()`, `emu.getLabelAddress()`, `emu.getMemorySize()`

**CPU:** `emu.getCpuState()`, `emu.setCpuState()`, `emu.getCpuCycleCount()`, `emu.getMasterClock()`

**Events/Callbacks:** `emu.addEventCallback()`, `emu.removeEventCallback()`, `emu.addMemoryCallback()`, `emu.removeMemoryCallback()`

**Video:** `emu.getScreenSize()`, `emu.getScreenBuffer()`, `emu.setScreenBuffer()`, `emu.getPixel()`, `emu.takeScreenshot()`

**Input:** `emu.setInput()`, `emu.getInput()`, `emu.isKeyPressed()`, `emu.getPressedKeys()`

**State:** `emu.getState()`, `emu.setState()`, `emu.createSavestate()`, `emu.loadSavestate()`

**Control:** `emu.stop()`, `emu.breakExecution()`, `emu.step()`, `emu.rewind()`
- **`emu.reset()` and `emu.resume()` crash with exit code 255 in --testrunner mode**

**Debug:** `emu.getCdlData()`, `emu.getAccessCounters()`, `emu.resetAccessCounters()`, `emu.getRomInfo()`

**Info:** `emu.getScriptDataFolder()`, `emu.getLogWindowLog()`

### Event Types
- `emu.eventType.inputPolled` — safe point for `emu.setInput()`
- `emu.eventType.startFrame` / `emu.eventType.endFrame`
- `emu.eventType.Nmi` / `emu.eventType.Irq` / `emu.eventType.Reset`
- `emu.eventType.StateLoaded` / `emu.eventType.StateSaved`
- `emu.eventType.CodeBreak` / `emu.eventType.HaltStarted` / `emu.eventType.HaltEnded`

### Memory Types (NES)
- `emu.memType.nesInternalRam`, `nesPrgRom`, `nesChrRom`, `nesNametableRam`, `nesPaletteRam`, `nesSpriteRam`, `nesSecondarySpriteRam`

### CPU Types
- `emu.cpuType.nes` — NES 6502

### Headless Settings
- `EnableTestMode: true`, `Debug.ScriptWindow.AllowIoOsAccess: true`, `Debug.ScriptWindow.AllowNetworkAccess: true`, `Debug.ScriptWindow.ScriptTimeout: 60`
- `Nes.RamPowerOnState: 1` (AllZeros), `Nes.RandomizeMapperPowerOnState: false`, `Nes.RandomizeCpuPpuAlignment: false`
- Remove `mesen.lock` from `external/mesence/` before running

### mesen-for-ai Project (Reference — evaluated, rejected)

**URL**: https://github.com/paulomanrique/mesen-for-ai

MCP server wrapping the Lua API (stdio JSON-RPC + TCP bridge, xvfb, per-session Mesen). Rejected: every read it does is one `emu.read()` line in plain Lua; the raw `--testRunner` + file-writing script (§16, `tools/frame_gen/oracle_dump.lua`) covers all oracle needs with no extra processes.

---

## 8. Existing NES Decompilation Projects (Reference)

| Game | Stars | Approach | Status |
|------|-------|----------|--------|
| SMB (nukep) | — | C/C++ translation | Complete |
| Zelda 1 (aldonunez) | 262 | Full disassembly | Complete |
| Contra (vermiceli) | 226 | Annotated disassembly | Complete |
| Tetris (CelestialAmber) | 106 | Byte-for-byte rebuild | Complete |
| Final Fantasy (Entroper) | 99 | Full disassembly | Complete |
| SMB (mstan/nesrecomp) | 18 | Static recompile | Playable |
| Zelda (mstan/nesrecomp) | 11 | Static recompile | 100% playable |
| Bomberman (emu-russia) | 30 | Decompiled source | Complete |
| Tecmo Super Bowl | — | Exhaustive disassembly | 2024 |

**No *finished* public Super Dodge Ball disassembly exists** — corrected 2026-10-14,
the previous version of this line said no disassembly exists at all and was wrong.
There is a partial one: aj_187's [temporary disassembly
page](https://ajworld.net/sdb/), last updated 2012/12/11 (Release 02), cc65-based,
credited on that page to Rahga and Hyde. It is **not usable as-is**: the author
describes it as needing re-structuring before others could work with it, the CHR
build was unfinished, and **the ROM it reconstructs differs from stock by several
bytes** — all of them re-enabling 3/4-player Bean Ball, plus nametable text. So it
is a lead, not a reference, and nothing here was derived from it. The SNES port by
Rumbleminze remains the closest usable reference (§13 takes its fixed-bank
annotations from there).

---

## 9. Related Resources

- NESdev Wiki: https://www.nesdev.org/wiki/Tools
- RetroReversing (NES): https://www.retroreversing.com/nes
- NESdev Forum: https://forums.nesdev.org/
- Romhacking.net game page: https://www.romhacking.net/games/814
- StrategyWiki: https://strategywiki.org/wiki/Super_Dodge_Ball_(NES)
- SNES Port repo: https://github.com/rumbleminze/super-super-dodge-ball
- Partial NES disassembly (WIP, byte-modified ROM): https://ajworld.net/sdb/
- wideNES (the approach §25 deliberately is not): https://github.com/daniel5151/ANESE, https://prilik.com/blog/post/widenes/
- TASVideos submission #4976 (the co-simulation input, §21): https://tasvideos.org/4976
- blargg test ROMs (the engine gate, §20): https://github.com/christopherpow/nes-test-roms
- NESRecomp docs: `/docs/` directory in repo, Discord: `discord.gg/Ad9BwSzctP`
- RetroPortingToolKit Docs: https://github.com/RetroPortingToolKit/RetroPortingToolkit.com/tree/main/data/docs
- mesen-for-ai: https://github.com/paulomanrique/mesen-for-ai
- Zelda NES Recomp: https://github.com/mstan/LegendOfZeldaNESRecomp
- SMB NES Recomp: https://github.com/mstan/SuperMarioBrosNESRecomp
- NESRecomp: https://github.com/mstan/nesrecomp

---

## 10. NESRecomp Submodule Status

**Tracks `mstan/nesrecomp` `origin/master` (currently `e8091c8`), pinned.** The
checked-out tree is **dirty by design**: `setup.sh` applies the six active
patches after checkout — `001-voxel-screen-sprite-shadows-toggle`,
`002-voxel-screen-keep-sprite-pixels` (both opt-in profile fields for the
diorama), `003-band-limited-audio` (an opt-in synthesis mode, legacy default;
§37), `004-game-ui-overlay` (the demo system's replay browser),
`005-launcher-language` (the launcher's `Language` row for the Japanese build's
English mode; §42) and `006-controller-clock-during-extra-scanlines` (the
controller is clocked during the extra blank scanlines of the PPU overclock;
§43). The three it
used to carry — 006 PPU-overclock MMC1, 007 window VSync, 008
ROM read substitution — all landed upstream (PRs #66, #67, #69; see
`patches/README.md` for what upstream changed while taking them); archived
legacy-runner patches stay unapplied. The retried-legacy 002 S-latch guard is drafted in
plan.md. Our game project is the repo-root `CMakeLists.txt`, which wraps the submodule's
`runner/cyc/project.cmake` and adds `CXX` + `MODS` + `GAME_ID` + `HOST_EXTRAS` — the submodule's own
`runner/cyc/project/CMakeLists.txt` cannot express those, which is why it stays untouched.

Upstream history includes the PPUMASK rendering fix (PR #22) and register-propagation/8x16-sprite
fixes. The cycle backend is upstream's primary path; the legacy function-level runner is "retained",
not primary.

**Five upstream PRs are this project's own work**, all under the `saftle` account:
**#21** (the NES-to-runner PPUMASK bit translation layer, `nes_ppumask_to_runner()`,
opt-in via `g_ppumask_translate`), **#22** (force rendering on when that layer is
enabled — since revised upstream by `a671d53`, *"Preserve disabled PPUMASK
rendering bits in compatibility mode"*, which removed the forcing and left the
translation layer), and the three that used to be local submodule patches:
**#66** MMC1 PPU overclocking, **#67** window VSync, **#69** the ROM read
substitution. #21 and #22 touch `runner/src/runtime.c` — the **legacy
function-level runner**, retired here in 2026-10 — so neither reaches the cycle
backend this project plays on. The full attribution is in `NOTICE.md`.

---

## 11. Current Project Build State

- **nesrecomp submodule**: `mstan/nesrecomp` `e8091c8` (origin/master), pinned; the working tree carries the six active patches (`patches/001`–`006`) and nothing else — see §10, §37
- **Game project**: repo-root `CMakeLists.txt` (adds `CXX`/`MODS`/`GAME_ID`/`HOST_EXTRAS`); builds `build-cycle/nes_game`
- **Generated C code**: `build-cycle/cycle-nes_game/<rev>/generated/game_cyc*.c`, gitignored, one revision dir per ROM/config revision
- **Builds**: `build-cycle/` only (the legacy `build/` and `build-diag/` are gone with the legacy runner)
- **Config**: `src/game.toml` carries the display name plus twelve `[[mod_function_hook]]` sites (ten for the character-flicker mod, two for the widescreen margins) and a `cycle_seed_file`; no `extra_func`, no `force_interp`, no discovery tuning needed for the stock ROM
- **Mods**: `super-dodge-ball.character-flicker`, `super-dodge-ball.ppu-overclock` and `super-dodge-ball.widescreen`, all off by default; the widescreen package is **one feature** (`widescreen`, with an `aspect` choice) that also reveals the clipped left-hand columns and draws the off-screen players. Packages preloaded into `build-cycle/mods/` at build time; window picks them up via the launcher, headless needs `--mods-root build-cycle/mods`. A `state.toml` naming a feature this build does not have (e.g. one written before the overscan fold) **hard-fails the whole catalog** rather than degrading — delete it and let the launcher rewrite it. VSync is a launcher Graphics setting (upstream PR #67), not a mod. Reproduction vector for both flicker fixes: `tas/vectors/sdb_idle.input`
- **Native share**: **99.8%** of cycles run recompiled code, the rest via the interpreter (the game's own routines executing from RAM, which no compiled view covers) — bit-exact either way, informational only, never a gate. `src/cycle_seeds.txt` roots the sprite emitter natively so the mod's hooks can exist there at all, and carries a coverage list of every other address that ran interpreted (14,087, merged from eight vectors' `--miss-log` runs), which takes the share from ~55% to 99.8%. **The guest cannot tell**: the `--frame-log` over 3000 frames on four vectors is byte-identical between the two builds (381,900,012 bytes each: RAM, OAM, CIRAM, palette, picture) and the total cycle count is identical to the digit. It costs no measurable speed (11.5s vs 11.7s per 3000 frames — the PPU's per-scanline work dominates), and it doubles the binary (3.7 MB -> 7.6 MB)
- **Verification**: 400-frame TAS byte-exact vs Mesen from boot (RAM/OAM/palette/CIRAM); blargg cpu tier 25/25
- **Venv**: `nesasm` 0.0.8 only (pip broken); system `python3` has Pillow + numpy
- **MesenCE binary**: `external/mesence/Mesen` (pre-built, fetched by `setup.sh`)
- **Keybinds**: configured in the launcher, persisted to `build-cycle/config.ini` (no `keybinds.ini`)

---

## 12. Verification Approaches & Disassembly Tooling

### Why C→x86→ROM Comparison Is Unsounded

The NESRecomp toolchain produces C source code compiled to native x86-64. Comparing generated x86 assembly against original 6502 machine code is a category error — they are different ISAs with no meaningful mapping. No recompilation project uses this approach. The verification target is C source behavior, not its compiled form.

### The Gold Standard: Co-Simulation

The entire RetroPortingToolkit ecosystem uses **co-simulation** for verification:
- Run the recompiled binary alongside a trusted emulator (MesenCE) as oracle
- Feed both the same game and same input
- Stop both at the same guest-time checkpoint (VBlank, DMA, etc.)
- Compare CPU registers, RAM, VRAM, cycle counts
- "Self-agreement is NOT accuracy" — both sides can be identically wrong
- See `COSIM.md` and `NES_ACCURACY_BURNDOWN.md` in the upstream nesrecomp repo

### Available Disassembly Tools

| Tool | Location | Purpose |
|------|----------|---------|
| **`tools/dis65.py`** | repo | Dependency-free 6502 disassembler (official opcodes, linear sweep). Verified `$82BD`-family, `$A220`, `$FF3A`/`$FF4C`/`$FCA0`. Use this. |
| **nesasm** | venv (`nesasm` 0.0.8) | Assembler only, **no disassembly mode** |
| **capstone/py65** | Listed in `pyproject.toml` but **never installed** (venv pip broken) | Unavailable — do not reference as usable |

**py65** would need an MPU device instance anyway; capstone has no NES memory-map awareness. Neither is worth fixing while `dis65.py` covers entry verification.

### Practical Verification Pipeline

What actually works for this project:
1. **Co-simulation** against MesenCE (primary method)
2. **Dispatch miss monitoring** — 0 misses means all `call_by_address` targets are recompiled
3. **Symbol files** — Use ca65 disassembly or capstone to generate `.sym` files for `game.toml` to verify function boundaries
4. **Frame comparison** — MesenCE reference vs recompiled screenshots (frame 1+ ~99.8% structural match vs Mesen 11; metric is tolerance-based, exact RGB never matches across renderers)
5. **`run_roundtrip.py`** — Trivial byte-preservation check via `.db` directives (not meaningful for correctness)

### The "True" Round-Trip Problem

A true C→6502→ROM round-trip would require decompiling the generated C back to 6502 assembly, then assembling it back to ROM. This is the inverse of the recompiler — a hard research problem nobody solves automatically. Not feasible as a verification tool today.

---

## 13. NMI Dispatcher, RESET Sequence, Title writer (from SNES Port Fixed-Bank Bytes)

Source: `rumbleminze/super-super-dodge-ball` `src/bank7.asm` (verbatim NES fixed-bank bytes with annotations). No public full disassembly or RAM map exists elsewhere.

### NMI dispatcher (`$FF3A`) — 4-way decode of `$0100` (N=bit7, V=bit6)

```
BIT $0100
BPL → NMI-off tail     ($0100 = $00)
BVC → JMP $EF9F        ($0100 = $80, gameplay/menu NMI)
JMP $EFD9              ($0100 = $C0, title NMI)
; at $FF47: BVC $FF4C else JMP $EF80  ($0100 = $40, third path)
; $FF4C tail: PPUCTRL NMI-off, 5×PLA, STA $0100, PLA, RTS
```

- `$EFD9` (title): `JSR $FE34` (OAM DMA) → `JSR $F700` (title staging) → if `$0106` bit0: `JSR $E49C` + `JSR $DB7A/$DF58/$DB4E` → clear `$0106` → RTI
- `$EF9F` (gameplay): set `$0106` bit7 → `JSR $FD5D` → Start check (`$F7 & $F5 & #$10`) → on Start: `JSR $FE8A` + stack reset (`LDX #$01FF; TXS`) + `JMP $F09F`, else sound/scroll work → clear `$0106` → RTI. **Never C-call `$F09F`** — it must be entered via the NMI stack-reset path.
- `$0100=$80` at NMI time runs `$EF9F`, which never calls `$E49C`. Note: the working build shows the title with `$0100=$80/$91` persistent — the strips arrive via main-thread setup (`$F378` chain), not the `$E49C` gate, so `$C0`-or-bust is not the whole story; `$0106` stays `$00` throughout.

### Writers of `$0100`

- RESET: `LDA #$C0 STA $0100`, `LDA #$50 STA $0101`
- `$F378` (title setup): `LDA #$80 STA $0100`, `LDA #$00 STA $0106`
- `$FCA0`: saves `$0100`, writes `$0100=$00` (NMI-off critical section), re-enables NMI
- NMI exit tail: `STA $0100` (lock handoff from stack)

### RESET (`$FF61`, via `$FFE8` stub: `INC $FFF1; NOP×3; JMP $FF61`)

`SEI; LDA #$10 STA $2000/$FF; CLD`; 2× vblank wait; `STX $FD/$FC/$FB`; `STX $4016`; `$F9=$FF`; `$4017=$40`; `$4015=$0F`; `LDA #$1E JSR $FE96` (MMC1 init = PRG mode 3, 4KB CHR); `$0100=$C0, $0101=$50`; soft-reset magic (`$0102==$35 && ($0103==$53||$AC)` → warm via `JSR $FCDF`, else cold clears `$0001–$00F8`); `CLI; JMP $F036`. FDS-BIOS `$0100/$0101/$0102` convention — see https://www.nesdev.org/wiki/FDS_BIOS.

### Title writer (`$E49C`)

PPU addr `$20:($40+X)` with `$5F`-clamp, `X=$0107`, up to `$20` bytes/frame from `$0108,X → $2007`, `STX $0107`; if `$70` V-flag: `$0168→$20A2`, `$0169→$20BD`. Staged by `$F700`, gated by `$0106` bit0. Menu indices `$06B1` (mode) / `$06EA` (difficulty).

## 14. game.toml Never Parsed — All Prior Runs Used Default Config

`addr = 0x82BD, bank = 0` on one line is invalid TOML ("extra chars after value"). The committed `game.toml` had this shape, so every regen fell back to default config: no `bank_switch` modeling, no `fixed`/`bankN` lists, no `force_interp`, no `extra_func`. Correct shape:

```toml
[[extra_func]]
addr = 0x82BD
bank = 0
```

Current working config: `bank_switch = [0xFF08]`, minimal `fixed` (verified entries only), dis65-verified bank-0/1/6 `extra_func` (30/30 resolved), empty `[force_interp]`. Validate every regen with the `[Eval] Coverage` line (must show resolved entries, no "could not load game config").

### Verified bank-0 function entries (hand-disassembled with `tools/dis65.py`)

`$82BD, $82D4, $82DB (tail JMP $81B5), $82E6, $82ED, $831C, $8323, $81B5` + `$B0D1` — small `LDA ($61),Y → STA $07xx,X` writers dispatched from `$A220` (bank 6) with X-index. `$AC89` (bank 6) is zero padding — never add `extra_func` for `ZERO_FILLED` targets. `$31D1`-style sub-`$8000` addresses are PPU mirrors, never codegen targets.

## 15. Hang Cause Verified; Cheat Obsolete With Working Bank Switch

- The `g_ppumask = 0x00` direct write in `game_post_nmi()` (commit `3194d28`) is the 3-frame-hang cause: it bypasses the runner's `|= 0x1E` translation and breaks VBlank timing. Removal → `smoke 15` finishes, exit 0, 0 dispatch misses.
- `force_interp` on `0xFF08` (MMC1 bit-bang) garbles graphics — the bit-bang must run natively. Bisected: empty `force_interp` restores baseline pixels exactly.
- With `game.toml` loading, `bank_switch=[0xFF08]` works, so real game code runs and owns the nametable (`func_FF61` zeroes it per frame). Manual tile writes cannot survive: orange-background frame (21k orange px vs 49k black) proves real code overwrites cheat tiles. Title must come from the real NMI path, not `game_post_nmi`.
- Stripped build (family-shape hooks) hangs in frame 0 at `$FCB3: BNE $FCB3` (fixed bank, after NMI-enable). The only exit is the NMI-off tail (`$FF4C`: NMI-off, `PLA×5`, `STA $0100`, `PLA`, `RTS`), which ends in `RTS` so `g_rti_target==0` and the runner restores registers+stack, rewinding the unwind. Dispatch trace goes silent after 5 events (last: NMI dispatch from `$FCB3`). Candidate submodule-level fix: NMI-tail unwind semantics for RTS-terminated handlers. Debug with `NESRECOMP_DISPATCH_TRACE=8000:FFFF` + `NESRECOMP_DISPATCH_TRACE_FILE` (needs a diagnostic build — prod compiles tracing out).
- `tools/dis65.py`: minimal dependency-free 6502 disassembler (ROM file + hex addr + count + file offset). Use for entry verification; venv has no capstone/pip.
- An NMI-off spin freezes smoke: 40M+ boundary ticks at `$FCB3` with ops sawtoothing (budget consumed, no completions; temporary tick-rate sampler). Separately, entering `func_NMI` with NMI disabled corrupts the main stack (no hardware frame was pushed for the tail to pop) — `game_run_nmi` must gate on PPUCTRL bit 7. NMI-off branch behavior (`nes_cosim_emit_boundary` vs callback) is as-read in `runtime.c`; the exact counting interplay when PPUCTRL flickers mid-frame is unverified.
- Native RTS is a C return: the `$FF4C` tail's g_ram unwind is ignored for control flow, so execution resumes inside the spin. `game_run_nmi` must gate on `g_ppuctrl & 0x80` (ungated NMI-off entry corrupts the main stack — no hardware frame was pushed). Forcing `$0100=$C0` keeps NMI enabled and frames advancing (15, static wrong screen) but strands main in the spin.
- Runner unwind idea archived, not shipped (`patches/archived/001_nmi_tail_unwind.patch` + `archived-patches.md`): pop the skipped RTS return and resume the guest there at frame end. Never fired successfully — the game-side `replace_func` bypassed the tail path first. Evidence kept: NMI survey (§17), SMB3 A/B (byte-identical), pixel-identical title with/without. Revival conditions in the archive README.
- RESOLVED via `[[replace_func]]` for `$FCA0` instead: the `$FCB3` spin is removed game-side (NMI-enable + PPUMASK apply retained). Current form is split — instant pre-menu, faithful NMI-waiting park post-tunnel (`s_menu_phase`) pacing the menu loop (see §19.6). Result: title 99.8% structural match vs Mesen frame 11 from frame 1, `smoke 30` exit 0, 0 dispatch misses.
- Open (updated 2026-10-01): `$8003` bank-8 miss resolved (S-latch fallout); BRK skips benign/transient; `func_DB4E` load-bearing untested; input tunnels past title (see §19).

## 16. MesenCE Oracle: Raw --testrunner + Lua, Not mesen-for-ai

mesen-for-ai (MCP server) adds TCP/xvfb/session machinery for zero extra PPU visibility — every read it does is one `emu.read()` line in plain Lua. Use raw `--testrunner` + file-writing Lua. (Re-evaluated in full for §23: it cannot set emulator config at all, so it is still rejected — but three things in it are worth stealing, and the MesenCE config-location bug it works around is recorded there.)

- Mapped reads (what the game sees, MMC1 applied): `emu.read(addr, emu.memType.nesPpuMemory)` for `$0000–$1FFF` (live CHR), `$2000–$2FFF` (nametables, mirroring applied). Raw ROM: `nesChrRom` (131072 bytes), `nesPrgRom`. RAM: `nesInternalRam`; PPU regs: `nesPaletteRam` (32B), `nesSpriteRam` (256B), `nesNametableRam` (CIRAM 2K pre-mirroring). Prefer `*Debug` memTypes (`nesDebug`, `nesPpuDebug`) — plain reads have side effects (`$2002` clear, `$4016` advance).
- No mapper-state API. Live CHR banks via `emu.convertAddress(ppuAddr, emu.memType.nesChrRom, emu.cpuType.nes)` per frame, or fingerprint the 4K mapped window against CHR-ROM slices.
- Per-NMI flags: `emu.eventType.nmi` callback + `emu.getCpuState(emu.cpuType.nes)` + RAM reads (`$0100/$0106/$0107/$0108/$0168`). Scroll/video-latch keys come from `emu.getState()` (key names vary by build — enumerate, never hardcode).
- Frame counting in `endFrame`; exit with `emu.stop(0)`; output via files (`io.open`) or `emu.takeScreenshot` — testrunner stdout does not carry logs. Never call `emu.reset()`/`emu.resume()` in testrunner (exit 255). `createSavestate` only works inside `exec` callbacks.
- Headless needs `xvfb-run` + isolated HOME with `settings.json` (`AllowIoOsAccess`, `ScriptTimeout: 60`, `RamPowerOnState: 1`, no mapper/CPU-PPU randomization); delete `mesen.lock`.
- Reference oracle script: `tools/frame_gen/oracle_dump.lua` (frame-N PPU dump + per-NMI flag log + Start injection + mapper-key enumeration).
- Who-wrote-it queries: `emu.addMemoryCallback(fn, emu.callbackType.write, start, end, emu.cpuType.nes, memType)` + `pc` from `getCpuState` inside; CDL tables are 0-indexed in a 1-indexed language.

---

## 17. NMI Termination Survey (Patch Blast-Radius Evidence)

Question: which games would behave differently if post-NMI rewind is skipped whenever `S != entry S`? Surveyed via disassembly repos + nesdev wiki.

| Game | Verdict | Detail |
|---|---|---|
| SMB3 | RTI | `IntNMI` pushes PHP/PHA/TXA/PHA/TYA/PHA + temps; all paths converge to PLA/PLP/RTI epilogue. Nested re-entry only DECs `VBlank_Tick`, same RTI. Only TXS is reset. |
| SMB1 | RTI | `NonMaskableInterrupt` ends `rti`. RTS routines are NMI-called subroutines, not top level. |
| Zelda 1 | RTI | `IsrNmi` ends PPUCTRL-restore + `RTI`. |
| Dr. Mario | RTI | NMI falls through into single-`rti` IRQ stub. |
| Metroid | RTI | Ends `LC113: RTI`, `NMIStatus` + `WaitNMIEnd` protocol. |
| Faxanadu | RTI | Pops into `OnHardwareInterrupt: RTI`. RTS-dispatch (`JSR $F859`) exists but only in main code. |
| Yoshi's Cookie | Likely RTI | No public disassembly; zero-divergence report under rewind runner implies balanced. |
| FDS BIOS | RTS (tail only) | `BIT $0100` dispatch; NMI-off path: 3×PLA discard + `PLA/STA $0100`, `PLA, RTS`. Only retail-FDS shape; cart ports (Metroid/Zelda) were rewritten to RTI. |

No surveyed cart leaves the NMI stack unbalanced; every TXS found is in reset/init. No nesrecomp issue covers NMI RTS-vs-RTI. Conclusion: the unwind branch is dormant for all surveyed titles (zero expected blast radius); it activates only for FDS-tail shapes. Caveats: Faxanadu's in-NMI RTS thunks could unbalance S via recompiler artifacts; SMB3 nested re-entry is safe by construction (each level snapshots its own entry S). Gate narrowly + log S-delta histograms before enabling globally.

---

## 18. Input Frontier (Title → Menu Transition)

Status: input flows but the game never reacts; Start press derails. All verified by execution (`--script` HOLD/RELEASE/WAIT_RAM8/DUMP_RAM + `NESRECOMP_TRACE_CTRL4016` + MesenCE oracle + diag-build chains).

> Superseded by §19 (all items below root-caused and fixed); kept as the pre-fix evidence trail.

- **Runner input path is correct**: scripted `HOLD START` shows `btn=10` on `$4016` reads frame 1. `$FDC2` is a textbook strobe/shift reader; runner latch/shift verified bit-for-bit. `g_controller1_buttons` fills from script/TCP/keyboard as designed.
- **Polls stop ~frame 18, deterministically**: `$4016` traffic (strobe writes + reads) ends; `$0100=$90` stable, `$0106` latches `$90` from ~20. EF9F's `BMI` skip then self-sustains (skip path never clears bit7; nothing in menu clears it). Clearing bit7 pre-NMI does not restore polls; clearing all of `$0106` hangs boot (staging bits load-bearing) — both reverted.
- **Hardware idles the same way**: oracle `nmi_log` shows every NMI from frame 14 taking the tail path (`$0100=$00`, `$0106=$80` stuck). Title/menu idle with silent NMI is authentic. Hardware Start must therefore arrive via **main-thread polls**: `JSR $FD5D` sites exist in bank1 `$BA6A` and bank4 menu code (`$8EE9/$9732/$999D/$99BA/$99E8/$9A04/$9ECE/$9F1E`). Our main evidently never reaches them (menu state frozen).
- **Start-during-poll derails**: EF9F Start branch (`JSR $FE8A`, `LDX #$FF; TXS`, `JMP $F09F`) → BRKs at `$0001`/`$0091`/`$0092` (RAM zeros), `$092D`/`$093D` (bank-3 data), `$0600`, `$00A2` (BRK-slide through zero page from ~frame 18) → hang. BRKCTX chain: `FCBF→FA15→8000(b0)→FA00→8003(b0)→80EF→8466/84A8/86A8` sound-cluster recursion, nested `FF3A` frames.
- **MMC1 bank-8 corruption at frames 14/16** (mapper trace): clean `6↔0` toggling until `$FF08` runs with entry A=`$90` — first write hits the bit7 RESET, the 5-bit sequence loses alignment, later commits land on invalid bank 8 (`$8003` miss, sound tick skipped → frozen tone = user's repeating-tone report). No static `LDA #$08`/`LDA $FF` call site exists; 12 PLA-fed `JSR $FF08` sites exist only in bank-7 file bytes (mapping unclear). Corruption precedes the frame-18 derail.
- **C-stack growth ~1 `func_FF3A`/frame** (diag HANG dump: 511 deep at frame 558, interleaved `EF9F/FA00/sound-cluster`): NMI C-frames accumulate without returning. Ticking bomb for long sessions; likely the same control-flow wrongness as the `$F09F` hang.
- **Frozen tone explained**: `$FA00` tick starved (`$8003` skipped on bank-8 miss) + polls stopped. Same root causes as input, not a separate audio bug.
- Interactive run (347 frames, clean window close): same BRKs plus `$00A2`@18. SDL_QUIT handling works; the unkillable case is headless-only deep hangs.

---

## 19. Input Frontier Resolution (Start Works; Menu Boots; 2026-10-01)

> **Historical.** This section (and §18) documents the *legacy function-level runner*, retired
> 2026-10-02. Every fix described below belongs to that runner and is **not** in the cycle build.
> Kept as game-knowledge history — the NMI/tunnel/input findings transfer to mod work, and the
> `patches/` files they mention are **archived**, not active.

Status: Start tunnels to menus reliably (30/30 through 330/330
frames, 0 misses, 0 BRKs): title → city → lineup → MODE MENU → skill
(animated sprite) → team-select (`CHANGE POSITION?` + rosters + courts,
renders perfectly). Menu navigation verified (`$06B1` moves on dpad,
Start/A confirms advance screens). Fixed along the way: the frame-~182
derail (empty-stack `PLA PLA` in bank-6 `$8393` shared tail — see below).
Remaining: court BG stalls as tile-soup past team confirm (sprites/sound/
logic run; strips drain top rows only), and unbounded lap growth
(~5 C-frames/frame, slow-burn).

### 19.1 S-latch root cause: interpreter RTS after native JSR (RUNNER BUG, FIXED)

Polls stopped ~frame 18 with `$0106=$90` and no `nes_write` to `$0106`
after frame 18. Per-instruction S trace (`nes_cpu_instruction_boundary`
TEMP log of every S delta + PC) showed `func_FA00` exiting with S lifted
+6..+48 per call (entry F9 → exit FF/01/29). Narrowed to single +2 steps at
`$812A` (post-`JSR $84A8`) with no intermediate push/pop: the `$86C2
JMP $07B4` RAM trampoline (`STA $40xx; RTS` written by `$8035`) runs via
`call_by_address_tail` → `nes_interp_dispatch` → interpreter, whose RTS
pops 2 bytes as a return address. But the outer `JSR $84A8` was a NATIVE C
call that pushed nothing — so each trampoline RTS pops 2 bytes of live
caller data. 3 trampolines/frame → +6/frame → S wraps into `$0100`,
clobbers `$0106` to `$90`, `EF9F` BMI-skip self-sustains, polls die. All
follow-on symptoms (bank-8 `$8003` miss from corrupted A at `$FF08`,
`BRK $0001`/`$00A2`/`$0600` slides from interp garbage-wandering,
`$90` in `$0100`, C-stack growth) were downstream of the S drift.

Fix (`patches/archived/002_interp_ram_dummy.patch`, dormant with the legacy
runner): in
`nes_interp_dispatch_bank`'s RAM/SRAM path, pre-push a dummy 6502-stack
pair before `interp_run` (standing in for the missing hardware JSR push),
strip it on exit if untouched. Terminal RTS then consumes the dummies and
the stack-lift rule exits with S exactly restored. Post-fix: `$0106`
clean, 0 misses, 0 BRKs. Also verified: `func_FA00` no-op experiment gave
perfectly balanced S (EFAE/EFD0 = F9 every frame), proving the sound
engine was the sole imbalance source.

### 19.2 NMI-tunnel unwind (RUNNER FEATURE + GAME WIRING, ACTIVE)

`EF9F` Start branch (`JSR $FE8A`, `LDX #$FF; TXS`, `JMP $F09F`) relocates
main into `$F09F` from inside NMI. C-calling `$F09F` never returns: the
outer frame callback never completes, frames freeze, no render/count.
Fix (`patches/archived/004_nmi_tunnel_unwind.patch`, dormant with the legacy
runner): opt-in
longjmp unwind — game arms `g_tunnel_site = $EFC1`; a TXS-site marker
(`coroutine_scheduler_setjmp`, which already exists at every
`LDX #$FF; TXS`) reached while armed, at the site, inside NMI
(`depth > 0`) resets vblank depth and longjmps to `game_run_main`'s
landing, which runs `func_F09F()` natively on the main context. NMIs then
interrupt normally (hardware behavior). Generic mechanism (site 0 =
disabled, zero effect otherwise), game-specific arming. Companion
game-side pieces in `src/extras.c`: `NESTED_NMI_RUN_HANDLER` (nested
`$C0`/`$EFD9` must run — the transition lap's `$F1A2` wait is released
only by a real `$EFD9`, runnable solely from nested callbacks while the
tunnel is in flight), nested gate (only `$C0` runs nested — blocks
re-tunnel; `$80`/`$40`/`$00` skip S-safely via runner restore), Start-edge
inhibit until `$F0C3` (`$0100=$C0`, held Start can't re-tunnel mid-init),
one-service-per-frame pacing gate (nested `$C0` skips when the outer
already ran — without it the deferred budget-cap NMI double-clears
`$0106` and menu timers run ~2× ahead of hardware), code-window scoping.

Depth subtlety: inside `game_run_nmi`, depth 2 IS the top-level NMI
(trigger 1 + firing 1); truly-nested is > 2. A `> 1` gate silently skips
every handler (title still renders main-thread-only, polls never run).

### 19.3 Post-tunnel hardware behavior (ORACLE)

With Start@11-12, hardware shows: `$0100` oscillates `$80`/`$00` (never
`$C0` past frame 13!), `$0106=$80` stuck, ~1 NMI/frame (tails), `$F5/$F7`
decay to `$00`, `$06B0=$00` steady, `$78=$00` steady, `$69E` counting
~+1/frame, sp steady `$F6`. I.e. main runs everything, NMI is tails, and
the lineup idles indefinitely awaiting input. Our `$06B0` cycling (0-3)
vs oracle steady, and our `$78=$41` (authentic `F5E8`-init code reached
early via instant-`$FCA0` timing) vs oracle `$00`, are pacing divergences:
instant-`$FCA0` (spin removed) blows through NMI-syncs in one frame where
hardware parks ≥1 frame each. A faithful park version (pushes + boundary
spin till next NMI) was tried and REVERTED (title boot garbles to 23% —
park timing vs boot strip staging; cause unisolated). Spin-less `$FCA0`
stands (title 98.9%).

### 19.4 Discovery loop (all entries dis65-verified before adding)

Menu/init writer family (bank 0, `$A220`-table `LDA ($61),Y` writers +
APU-silence + setters): `$8308, $8312, $8381, $8388, $83AD, $83D3, $83E1,
$83FE, $82C1, $83C0, $8295, $82F6, $801B` (sound-engine alternate entry);
menu input checker `$897D` + sibling `$89A9` bank 1
(`BIT/BVS/BMI` + `LDA $27/CMP #$10` Start test, called from `$8809` at the
lineup→match transition). Excluded with proof: `$B183` bank 0 (data soup),
`$31D1` (ZERO_FILLED PPU mirror), `$8024` bank 0 (mid-entry `$8027`
trampoline setup — symptom of bad-vector dispatch, not an entry).
30/30 resolved, 0 suspicious. `$8388` silences the APU at Start
(`STA $4015`); title music verified perfect interactively. State machine
`$8E00` bank 6 (called from fixed `$C0F3`) added with proof. Benign skips
needing no entries: `$801B` via interp path and `$A3C7`
return-continuation (LOG_RETURN-safe, game completes).

### 19.5 Open: frame-~182 derail, lap growth, menu navigation

- Idle path derailed ~frame 182 (FIXED via `[[replace_func]] $8393` bank 6): single +2 S-lift, then `A=$10` stack garbage → `FF08($10)` → bank thrash → `BRK $C000` + `$8024`/`$8003` misses → hang. Root cause: bank-6 shared tail `$8393` reached with an empty stack ate `$0100/$0101`. Post-fix 240/240 frames clean.
- C-stack lap growth: `F1AA BNE $F13A` compiles to `call_by_address`
  (+1 C-frame/lap, depth 72→84 in ring, 509 at hang). `[[merge_range]]`
  over `F09F`/`F13A` ranges converts laps to gotos (verified in codegen)
  but CANNOT ship: merged entries double-emit across bank-7 codegen parts
  sharing one TU (`_full.c`) and break the build (recompiler limitation,
  documented in `game.toml`). Needs a recompiler-side dedup fix.
- Menu navigation: VERIFIED working — dpad moves `$06B1`, Start/A confirms advance mode → skill → team-select (`CHANGE POSITION?` + rosters + courts, renders perfectly). Confirm is Start-edge driven (`$F5&$10` at `$F445`/`$F63A`); A navigates nothing in `$F49A` (`AND #$2F` excludes it). Cursor/progress tracked via `$06B1` DUMP_RAM, not just pixels.
- User-reported (interactive): sprites glitchy in the two post-title
  menus (since improved — menus render cleanly paced), music perfect
  throughout; gameplay-time freeze reports predate the `$8393`/tunnel fixes
  and need re-testing against current build.

### 19.6 Menu loop + pacing (FCA0 park split, 2026-10-01)

Oracle who-writes trace (Start@10-12, frames 12-60) shows the hardware menu
loop is exactly 4 writes/frame: tail `STA $0100=$80` (interrupted PC low
byte `$80`), `INC $069E` @ `$F424`, `FCA0 STA $0100=$00` + park. Main runs
`$F403`-loop (FCA0-sync, FD5D polls, Start-edge check at `$F445`,
mode tables at `$F494/$F497`); `$06B0`/`$0106`/`$78` untouched, `$69E`
+1/frame, `$70` evolves. The game NEVER runs F09F-dispatch post-tunnel.

Recomp consequences: (a) instant-`$FCA0` lets the menu loop lap ~30×/frame
(`W69E` trace: 29 INCs in frame 10) — timers race, input uncontrollable.
(b) A full faithful park (also at boot) garbles boot strips (23%).
Fix: SPLIT `$FCA0` — instant pre-menu (title stays 98.9%), faithful park
(pushes + NMI-enable + boundary spin till one NMI) post-tunnel
(`s_menu_phase`, set at the tunnel landing). Park order matters: park must
run NMI-enabled (hardware enables before spinning); parking with NMI off
deadlocks till the iteration cap. With parks: title → city → lineup →
MODE MENU (`GAME MODE ... SKILL LEVEL ...`) → skill confirm animates.
Start/A/confirm inputs all process (hashes advance, 0 misses).

Caveat: the tunnel longjmp skips frame/vblank callback-depth decrements
(and tail/dispatch/stack-tracking cleanup). The landing must call
`runtime_prepare_guest_resume` (not just vblank reset) or frames freeze
(post_nmi/render/count skipped as "nested") and NMI never fires in C
spins. Symptom of the stuck depth: `[PARK] depth=0` yet no NMI for 100M
iterations (NMI-off path also implicated: park entry with ppuctrl=$00).

Transition tears: skill-confirm leads through 1-2 garbled frames (partial
redraw) that resolve into the next clean screen; not a stuck state.
`BRK $0001` seen once mid-transition (frame 135, skipped, no fallout).

### 19.7 Court BG stall (current frontier, 2026-10-01)

Past team confirm the BG stalls as tile-soup (uniform cleared nametable +
fragments) while sprites animate, sound ticks, input processes, and frames
advance with 0 misses to 330+ frames. Evidence: PPU-write trace during the
stall shows ONLY scroll (`$2005` via `DB4E`) — zero `$2006`/`$2007`; strips
drain top rows only (`$2060/$2080/$2040` via `E49C`, repeating); uploaders
(`$BA80` reader, `$BACC`, `$BB56`) never fire. Prep (`$B922-$B993`,
`$B9D9` 6-round `$90` cycle) and `$BD6A` waits (incl. 128-frame `$80`) run
repeatedly; `$017A` stream pointer never reaches its post-wait value, so the
long waits never complete (suspect: per-lap re-entry resets them, or the
draw phase is gated behind unmet state). `$0100=$00` (tails, no NMI
services), `$0106=$80` stuck, `$FF=$80` (BG pattern `$0000`).
`$B8C8`-region draw entries have no static callers (fallthrough/computed
only). Next: find the draw sequence's per-lap caller, or the gate that
withholds the content phase.

---

## 20. Engine validation via blargg harness (2026-10-01, `tools/blargg/`)

Recompiling blargg CPU singles against the current tree (patch-neutral
extras, wall-clock `$6000` poller — tests complete with 0 frames and park
in the shell's `forever` loop, so frame-boundary polling alone false-HANGs
everything). Baseline (runner = pristine `origin/master` + `patches/*.patch`): PASS 2 (`01-basics`, `16-special`),
FAIL 14, HANG 4 (`cpu_timing_test6`, `branch_1/2/3`), SKIP 5 (banked).

Durable backend-gap evidence (all reproduced on pristine `origin/master`,
so upstream's, not ours):
- JSR/RTS-template checksums over S and pushed return addresses mismatch:
  native JSR/RTS are C calls pushing nothing (`12-jmp_jsr`, `13-rts`;
  cf. upstream `NES_ACCURACY_BURNDOWN.md` Axis 4/6).
- `11-stack` → `internal_error` code 255: PLA/PLA stack-introspection pops
  live data (same class as the `$8393` tail, §19.5).
- `15-brk` → BRK skip-stub (BRK vectoring unimplemented, upstream-known).
- HANGs: APU-length-counter `$4015` spins (branch family) and periodic-NMI
  waits (`cpu_timing_test6`).
- Lap-growth corroboration: `instr_01` template helpers (`E442`/`E458`/
  `E8CF`) stack 510 deep like Dodge Ball's `F1AA`/`F13A` (§19.5) — same
  `call_by_address` lap class, independent ROM.
Patches exonerated twice over (construction + pristine A/B with identical
verdicts and HANG stall frames); details in `tools/blargg/README.md`.

---

## 21. TAS-integrated differential harness (`tools/tas/`)

Shared-input co-sim: one TAS drives both the MesenCE oracle and the cycle
backend; diffs land on the first divergence. (Early design ran the legacy
runner via `--script` + smoke JSON + WRAM/PPUMEM deltas with stack masking —
retired with the cycle switch; the join-validation and metric lessons below
survived it.)

- **Vectors**: TASVideos #4976 (ShesChardcore & Dasrik 2022, BizHawk 2.8,
  19692 frames, hardest difficulty) in `tas/vectors/sdb_4976.bk2` —
  headerless MD5 matches our ROM (`6e44871b…`), first Start at frame 11
  (matches `oracle_dump.lua` Start@11-12). No USA Dodge Ball `.fm2` exists
  anywhere (only `.fcm` #742 + `.bk2` #4976); `fm2_to_tas.py` covers text +
  binary logs and is validated on an SMB2 `.fm2` sample (1016 frames as
  listed; `RLDUTSBA→0xFF` unit-checked). Manufacturing a USA `.fm2` =
  FCEUX `Tools → Convert FCM` on the #742 `.fcm` (sync not guaranteed).
- **Design (cycle)**: bk2/fm2 → canonical `tas.json` (button mask bits) →
  MesenCE `mesen_tas.lua` (per-frame state.jsonl + NMI log; RAM/CHR/NT/
  pal/OAM/ciram bins + PPM at stride; input in `inputPolled` only) and
  cycle absolute-state schedule (`<frame> NAMES`, `-` = release) +
  `--frame-log-at mesen` binary snapshots (RAM/CIRAM/palette/OAM/picture)
  + `--shot-every` PNGs + `--miss-log` → `diff_tas.py` gates liveness
  (logged frames == N, exit 0) → renderer-independent state (snapshots
  byte-compared, stack included — the cycle CPU is real; sprite entry-0
  mirror bytes masked, §22) → images informational only. Frame 0 is black
  warmup (title from frame 1); no offset search — same-index flags real
  drift (neighbor-validated: same-index 9 diffs vs 20–110 off-by-one).
- **Metric lesson**: `compare_frames.py`'s palette was mostly `[0,0,0]`
  rows, collapsing all dark colors to one index (matched solid-green vs
  solid-black at "100%"). Table now equals the cycle renderer's palette
  (exact for cycle shots, nearest for Mesen). Cross-renderer RGB is still
  palette-relative by construction — state bytes are the cross-side
  signal, pixels are secondary.
- **Boot datum**: oracle shows backdrop-green at file 0, cycle stages
  strips over ~10 more files — systematic staging lag, filed as timing
  gap, not failure.
- **Honesty**: cycle snapshots byte-identical across repeat runs; Mesen
  A/A identical under pinned settings; real modeling gaps (power-on
  palette, uninitialized CIRAM, palette mirrors) get named byte-exact.
- **First finding**: 400-frame TAS run green on liveness but mode-menu
  confirm diverged ~TAS frame 44 on the legacy runner — hardware advances
  to team-select by f≈50–60, legacy idled on the mode/skill menu.
  RESOLVED as legacy timing (transition pacing ~2×), see §22.

---

## 22. Cycle backend (default play path, `build-cycle/`)

Upstream `runner/cyc`, built by our repo-root `CMakeLists.txt` (see §10): `build-cycle/nes_game`
from our ROM + `src/game.toml`, windowed (`./build_and_run.sh`; headless flags imply headless).
The guest machine runs **stock** — the engine's own enhancements (PPU
overclocking, VSync) are inert at stock settings,
and of the three mods only the flicker mod's truncation half is presentation-only
(§2); its culling half is not, and the overclocking mod changes console timing by
design (§23), while widescreen changes nothing at all (§25, §26).
Schedulable
input (`<frame> NAMES` absolute state, same bit map).

- **Mods**: all three are opt-in (off by default). The widescreen package is now a
  single `widescreen` feature — enabling it also reveals the clipped left columns and
  draws the off-screen players, because one compositor does all three (§25). They never appear in
  `--frame-log`/`--screenshot` output (those capture the machine's native frame); only
  `--present-out` and the window show them. The truncation fix (§2) is presentation only — same
  cycle count, `$02FD`/`$02FF` the only differing bytes. The culling fix (§2.1) is **not**: it
  makes the guest emit sprites it had dropped, so OAM differs (sprite slot 0 never does) and a
  few per-object timers settle at a constant offset, while the picture (CIRAM) is identical on
  899 of 910 frames.

- Game, 400 TAS frames: reaches team-select, matching Mesen byte-exact
  (RAM/OAM/palette/CIRAM from boot, mirrors masked) — the §21 f≈44
  divergence was legacy timing (transition pacing ~2×), not game logic.
  (~80% native unseeded; behavior hardware-true regardless.)
- blargg cpu tier 25/25: 20 RAM-text PASS (incl. `12-jmp_jsr` at 99.4%
  native — the JSR/RTS case the legacy runner fails) + 5 screen-confirmed
  PASS (branch_1/2/3, dummy_reads, timing_test6 at ~16 s). Verdicts read
  from shell text near `$0200` (`--mem-frame`/`--mem-out`; NROM has no
  `$6000` WRAM here). Screen-only tests save `shot.png` and report
  UNVERIFIED (non-blocking) instead of a wrong TIMEOUT.
- Palette-mirror note: sprite entry-0 bytes (`$3F10/$3F14/$3F18/$3F1C`)
  read stale in cycle snapshots (upstream model keeps power-on bytes;
  hardware mirrors the backdrop). Masked in the TAS diff; rendering
  unaffected.
- Full-movie finding (2026-10-02, #4976 19692f): byte-exact gate extends
  to frame 450 (RAM/CIRAM/palette/OAM, `$0106/$0107` ignored as volatile
  NMI/main handshake). First non-handshake split during frame 474
  (126 zero-page bytes; PPU still identical): entity-walk `$ACF6`
  (bank 4, `$8000` slot, `prgReg=4`) + shift/multiply `$D9xx` (bank 7)
  run the same code on both sides with different DATA — downstream, not
  causal. Cumulative cycle counts agree within +1..+8 over ~586M, so no
  timing-model drift; root is sub-frame NMI/main phasing or power-on
  hardware state (APU-phase candidate, untested). `$0100` agrees all
  19692 frames on both; tipoff visuals match Mesen/cycle/published video.
  The movie is AI-manipulation-dense (author notes), so it likely needs
  BizHawk-2.8-exact timing past tipoff — full-movie sync is out of scope
  for the gate; the gate stays 400 (450 observed).
- Input-phase ruled out (2026-10-02): ±1-frame shifted schedules run
  headless on cycle vs Mesen show identical `$0100` mode flow for 600
  frames under the same shift (both take the same fast/slow menu paths),
  while either shift breaks vs unshifted at frame 6 (stack byte `$01F6`).
  Both players share input semantics; the 474 split is execution phasing,
  not input handling.
- Windowed == headless — **SUPERSEDED 2026-10-13, do not rely on this.** The original
  2026-10-02 measurement (`--virtual-pad` vs `--input`, pixel-identical at
  frames 1/101/…/501) was five sampled frames at 256×240 with **no mods**, and it does
  not hold further in. A windowed recording replayed headless diverges at **frame 4**
  (scroll 32 vs 256, 496 frames matching on 0-3) and ends on a different game state —
  2666 vs 2121 off-edge captures, 32200 vs 15504 margin sprites drawn, 769 vs 752
  frames composed. Two windowed runs of one schedule *are* byte-identical to each other.
  Cause is **unattributed**; it is not input (the recorded frames are exactly the frames
  the schedule fired on, and the divergence starts four frames before the first press) and
  it is not the pacing/slowness noted under `--present-out`. Consequence for tooling:
  **analyse a windowed capture where it was made** — `trace.log` is the ground truth,
  `margin_track.py` reads it directly, and a headless replay describes a different game.
  The earlier "the window adds no divergence of its own" conclusion does not survive.
- Power-on state feeds the game (2026-10-03): Mesen `RamPowerOnState`
  `Random` vs `AllZeros` splits from cycle-zeros at frame 25 (same 16
  title/menu bytes, deterministic across boots) while frame-0
  RAM/OAM/palette/CIRAM dumps are identical — the game clears RAM on
  boot, so the seed enters via non-cleared state (APU/PPU-latch/mapper
  candidate, unprobed). Seed sensitivity is real but does not explain
  the 474 split (identical seeds there) and cannot recover BizHawk's
  stream.

---

## 23. PPU Overclocking: what the three emulators do, and that it works here
Goal: make the game feel less sluggish. Researched MesenCE, Nestopia UE and FCEUX,
then measured against the oracle. **It works**: `Nes.PpuExtraScanlinesBeforeNmi = 300`
gives the guest **+12.0 extra work-ticks per frame on average**, and the lead *grows*.

### The three implementations are not the same feature

| | mechanism | renders more lines? | NMI scanline moves? |
|---|---|---|---|
| **MesenCE** | `_nmiScanline += Before; _vblankEnd += Before+After` (`Core/NES/NesPpu.cpp:154` `UpdateTimings`) | **no** — always 256×240, `_scanline < 240` gate in `ProcessScanline` | **yes** |
| **FCEUX** | `X6502_Run(postrenderscanlines * 341)` before vblank; `X6502_Run(vblankscanlines * 341)` after NMI (`src/ppu.cpp:1862`, `:1784`). Keys `postrenderscanlines` / `vblankscanlines`, 0–999 | **no** — `normalscanlines` unchanged | **no** |
| **Nestopia UE** | `Cpu::EndFrame()` runs ~327,360 extra `ExecuteOp()` cycles post-blit, then `cycles.count = startCycle` **rewinds** (`NstCpu.cpp:1887`) | no | no |

All three grant the 6502 more cycles per frame. **None shows more picture** — the
picture is always 256×240, so this is a *speed* feature, not a resolution one. The
Nestopia entry is the odd one out: it is a CPU-starvation fix whose cycle counter is
rewound, so it does not change frame timing at all. Its public API comment
(`NstApiVideo.hpp`: *"Adds extra scanlines to fix lag"*) is simply wrong — the libretro
label `"CPU Speed (Overclock)"` is the honest one.

FCEUX ships the only concrete presets (fceumm `libretro_core_options.h:938`):
`2x-Postrender` = 266 post-render lines, `2x-VBlank` = 266 vblank lines. Both ≈ 2×.
Documented use case is **removing game slowdown**, naming Contra Force — not 240p.

### Why this game benefits (the part I initially got wrong)

The premise I started from was that extra scanlines only add *drawing* room and so
could not affect a game paced once per NMI. **That is wrong for this game, and measurably
so.** The main loop is a *NMI-synced spin*: `$FCA0` parks waiting for the next NMI
(§19.3, §19.6). Each NMI the guest gets only 262 scanlines of CPU before it must park
again. Hand it 562 and it completes more of its own work before parking — so it runs
faster. That is exactly FCEUX's documented mechanism, and exactly the game class the
feature was written for.

### Measured (MesenCE 2.2.1, `tools/overclock/`)

Start at 11–12, confirm WORLD CUP at 60, SKILL at 140, CHANGE POSITION at 900 — the
input pattern from `tools/frame_gen/oracle_dump.lua` plus menu walks, which reaches a
real match (verified by screenshot: full court, HUD, players, energy bars).

| | stock | `Before NMI = 300` |
|---|---|---|
| CPU cycles/frame | 29,781 | 63,881 (+34,100) |
| mean extra `$069E` laps/frame | — | **+12.0** |
| cumulative extra ticks over 1200 frames | — | 14,424 |

The lead **grows monotonically by window** — +7.3 (frames 1–200) → +17.5 (1001–1200) —
which is the signature of the guest doing *more work per frame* rather than merely
running out of phase. Reproduce:

```bash
./tools/overclock/run_overclock.sh 0   1200 stock
./tools/overclock/run_overclock.sh 300 1200 oc300
python3 tools/overclock/compare_runs.py tmp/overclock_run_stock/m.csv \
                                     tmp/overclock_run_oc300/m.csv
```

### Our backend already has this mechanism, gated to the wrong mapper

`cyc_set_extra_scanlines()` (`hw_machine.c:580`) does exactly Mesen's thing, and
`PROJECTS.md` describes it as *"blank scanlines before NMI, APU paused"* — blank lines
are never rendered, so it is a pure CPU-time grant. But:

```c
bool cyc_extra_scanlines_supported(void) { return hw_cart.mapper == 4; }
```

Super Dodge Ball is **mapper 1**, so it is rejected. Lifting that gate (via
`HOST_EXTRAS`, not by editing the pristine submodule) is the whole implementation.

### Harness bugs found and fixed — all three produced "no difference" when wrong

These are recorded because each one yields a *plausible false negative*, which is worse
than an error:

1. **MesenCE reads `settings.json` from its own binary directory, not `$HOME`.**
   Overriding `HOME` silently uses the real user config. Proof: `Nes.Region=Pal` moved
   cycles/frame 29781 → 33248 (exactly PAL) *only* once `settings.json` sat beside a
   copied binary. **This was a live bug in `tools/frame_gen/run_frames.sh`**, which had
   copied config to `$CONFIG_DIR` and exported `HOME` — i.e. it never isolated anything.
   Fixed; it now owns the executable and fails loudly if no frames appear.
2. **`xvfb-run` word-splits the program path.** It execs via `sh -c`, so a path
   containing a space (this repo's own path has one) breaks *even when quoted*. Symptom:
   `xvfb-run: .../Mesen: not found` while the file is present and executable. Invoke
   `./Mesen` from inside the sandbox directory.
3. **After that `cd`, relative ROM paths stop resolving.** Needs an absolute path.

Also: `PpuExtraScanlinesBeforeNmi` exists under **both** `Nes` and `Snes` in the shipped
`settings.json`, and the `Snes` copy appears *earlier in the file* — a naive `grep`
reports the SNES value and makes the edit look like it failed. Read it back scoped to
the section with a JSON parser.

**The meta-lesson, and the mistake I actually made:** the first version of this harness
set the value, saw identical output, and I reported "overclocking changes nothing".
It had changed nothing because the setting had never reached the emulator. The control
that caught it was wall-clock time: a setting that quadruples PPU work *must* change how
long a run takes, and 0.606 s vs 0.612 s says it didn't. **Validate that a harness can
detect the effect it is looking for before concluding the effect is absent.** A negative
result from a tool never tested against a known positive is not a negative result.

### Shipping it: upstream PR #66 + the `ppu-overclock` mod

Our backend already implemented Mesen's mechanism, so the work was to make it
reachable. `cyc_extra_scanlines_supported()` returned `mapper == 4` (MMC3 only)
and `--extra-scanlines` refused with *"requires an MMC3 cartridge"* on our
mapper-1 cart.

**Upstream PR #66** widens that to `mapper == 1 || 4` --
one line (it was `patches/006_ppu_overclock_mmc1.patch` here until it landed).
The criterion is principled: the added lines are blank (rendering is
off above scanline 239) and the APU is paused, so they are inert for any mapper
whose IRQ is not PPU-clocked; in this engine only MMC3 counts PPU A12 rises,
while MMC1 triggers its IRQ from writes to `$8000`/`$8001` bit 7. The predicate
is consulted only when `extra_scanlines != 0`, so **at stock timing nothing
changes for any game** -- verified: the 600-frame `sdb_throw` run is byte-identical
(`cycles=17865922 native_cycles=13225160 (74.0%)`) with and without the patch.

A second effect matters: `cyc_state.c` validates a loaded state's
`extra_scanlines` against the same predicate, so **before** the patch a save
written while overclocking would have been *rejected on load* for MMC1. The
patch is what makes the feature save-state-safe.

**The mod** is `super-dodge-ball.ppu-overclock` (manifest-only, like the flicker
one), with an integer `[[option]]` so the launcher exposes the scanline count.
Implementation is section 4 of `src/sdb_host_extras.c`: it only picks a value
for the backend setting. Off by default -- it deliberately changes timing.

One trap worth recording: **`cyc_power_on()` does
`memset(&hw_extra_timing, 0, ...)` and runs AFTER mods activate**, so a value
applied in the activation plugin is wiped before the first frame. The mod keeps
the requested value and re-applies it from `power_on`. Without that the feature
reported itself active while running stock timing -- the same
"looks enabled, changes nothing" failure as the broken oracle harness above.

Measured on our own backend (600-frame / 800-frame `sdb_throw`):

| | stock | +262 scanlines |
|---|---|---|
| cycles/frame | 29,740 | 59,521 (2.0x) |
| frames with a populated display list (`$067A`>0), of 800 | 316 | **565** |
| cycle count, 600 frames | 17,865,922 | unchanged by the patch at stock |

The guest spends far more of its time actually drawing players, on the same
absolute input schedule -- i.e. it progresses further. Note `$069E` advances at
the *same* rate in both (202 vs 200 per 800 frames): in a match it is not a work
counter, so it must not be read as a speed measurement. The clean per-frame work
comparison is the MesenCE one above.

### `mesen-for-ai` (paulomanrique) — evaluated, still rejected

MCP server + Lua bridge for driving Mesen from an agent. Read in full. It is well made
but **cannot set the setting**: the only config in the repo is a hardcoded
`settings.json` heredoc in `scripts/run_headless.sh`, with no CLI flag, env var or Lua
hook to add a key. Its data path is also worse for batch work — `cpu.read_memory`
returns a JSON integer array per read, against our `--frame-log` CYCFRAME-v2 snapshots.
Three things worth stealing: `export DOTNET_ROLL_FORWARD="${DOTNET_ROLL_FORWARD:-Major}"`
(added to `run_frames.sh`), the isolated-`HOME` rationale, and `scripts/check_socket.lua`
as a LuaSocket probe. Zero stars, no CI, last commit 2026-09-02, GPL-3.0.

---

## 24. VSync presentation: pacing fixes the choppiness overclocking cannot

The overclock mod (§23) makes the *guest* run faster, but panning still looked
choppy — steppy in a way that felt like 30 fps. Two sub-agent research tracks
agreed on why, and on what does and does not exist to fix it:

- **Super Dodge Ball is already 60 Hz** (NTSC 60.0988, logic per NMI; TASVideos
  lists it at 60). There is no 30→60 cap to lift. The "low-fps feel" is lag
  frames under load plus the game's own flicker — both already addressed.
- **No NES project ships higher FPS.** The recomp efforts that do 120 Hz+
  (Zelda64Recomp via RT64, Ship of Harkinian's matrix interpolation,
  psxrecomp's frame blending) all interpolate **3D transforms** or crossfade
  whole frames ("blending never invents motion: moving objects ghost").
  Nobody interpolates 2D sprite content: integer-pixel positions, stepped
  animation cels, no single camera under raster splits.
- **The choppiness is presentation-side.** Stock `cyc_sdl.c` presents on an
  `SDL_Delay` + busy-wait timer with no `SDL_RENDERER_PRESENTVSYNC`
  (renderer created `SDL_RENDERER_ACCELERATED` only, `cyc_sdl.c:1240`), so
  every present jitters by milliseconds — and the 60.0988 Hz guest drifts
  against a fixed-60 Hz panel (a repeated frame roughly every ten seconds).
  Mesen ships Integer FPS mode for exactly this drift; RetroArch's BFI help
  documents the 60-content-on-144-panel judder.

**Shipped:** upstream PR #67 makes VSync a launcher Display setting:
`CycSettings` gains `[Display] VSync` (default off, persisted in
`config.ini`), `cyc_ui_launcher.c` sets `gi.has_vsync = 1` — lighting up
recomp-ui's existing Graphics row, the same one PSX uses — and the renderer
is driven at the display's refresh when set. **Upstream rewrote the
implementation** while taking it: the renderer is created *without*
`SDL_RENDERER_PRESENTVSYNC` and the setting is applied at run time with
`SDL_RenderSetVSync()` (SDL 2.0.18+), so fast-forward and uncapped runs can
turn blocking presents off, and the guest's frame deadline is decoupled from
the display (`runner/cyc/cyc_frame_pacing.h`). Ours set the flag at renderer
creation, which could not be undone. Guest clock untouched at
any refresh rate — 60/120/144 Hz all just repeat finished frames as needed.
No save-state footprint. Windowed `--exit-after 60` exit 0 both ways;
`VSync = 1` logs the renderer line under xvfb. (This started as a
`super-dodge-ball.vsync` mod with live runtime toggles; it worked, but the
in-game menu has no vsync row and cannot gain one without editing the pinned
recomp-ui — and a `state.toml` entry for a deleted mod hard-blocks boot
("does not provide this trusted plugin"), so the mod was deleted outright
rather than left dormant.)

Measured scroll granularity (1200-frame `sdb_throw` screenshots, phase
correlation on the playfield band): every background move is **6-7 px in one
frame, purely horizontal** (44 of 52 high-motion pairs; the rest are scene
cuts). No 1-px smooth scrolling exists in this game. A 7-px step at 60 Hz is
~420 px/s during pans — that is the "individual pixels very fast" feel, and
no present timing can subdivide a step the guest never drew.

---

## 25. Widescreen: the margins are already in the nametable

Goal: present 16:9 / 21:9 / 32:9, and reveal the "remove overscan" columns
emulators ship. The reveal was originally a second feature of this package and
was folded into `widescreen` — see "One more trap, in the mod state file" below
for why the separation was not just redundant. **No engine patch is needed** — unlike §23, where the feature
existed but was refused on MMC1. The whole mechanism is already upstream at our
pin (PR #58, `3ef948cd`, an ancestor of `2b4fcdb`):
`common/nes_video_geometry.h` (the widths), `runner/cyc/cyc_video.*` (the
presented-width state machine), `runner/cyc/cyc_render.*` (the compositor and
its helpers). The work is one compositor in `src/sdb_host_extras.c` plus a
manifest.

### What the framework gives, and the one thing that had to change

`CycCompositorFn` is handed a `width x 240` opaque-black canvas, the machine's
own 256x240 picture, and `native_x0`; return nonzero if you painted it, **0** to
have the engine pillarbox the native picture as it does today. Margins are drawn
from `cyc_render_line_scroll_x/y(y)`, `cyc_render_nametable/chr/palette`,
`cyc_render_tile()` and `cyc_render_sprites()`. At width 256 the compositor is
not called at all.

Widths for a 240-row picture, all from the shared geometry rather than numbers
invented here: **426 / 560 / 854** for 16:9 / 21:9 / 32:9, plus `fit`. Note
`--widescreen` also exists on the *function-level* runner and yields 428 there;
on the cycle path it is 426 and the two must not be treated as interchangeable
(`docs/CUSTOM_RENDERER.md:349`).

**The first of two collisions with the compositor.** This one: the character-flicker mod's
`present()` returned a non-NULL 256x240 buffer, and both the window
(`cyc_sdl.c:306`) and `--present-out` (`cyc_host.c:886`) take `present()` over
`cyc_render_present()`. A compositor would have been silently bypassed whenever
flicker was on. `present()` now always asks `cyc_render_present()` first — it is
the only place the compositor runs and the only place the width is decided — and
returns the engine's buffer untouched when there is nothing else to do.

**The second collision was found much later, and only by playing** (§26, "Two mods
on at once"): once both features *were* on, the compositor's native region already
carried the machine's sprites and the mod's captured list was blitted on top of
them, so every sprite was drawn twice, 1-2 px apart because the captured list is a
build old. Fixing it established the invariant that keeps the two apart —
**wide native 256 == flicker-only native 256, byte for byte** — measured over 199
frames of the menu walk with 0 differing frames. Neither collision was reachable
from a single-feature gate; both needed both features on, and the second needed a
human.

### Not wideNES

Reproduce every measurement in this section with `tools/widescreen/` — `nametable.py`
prints the court's nametable and reports whether it changes frame to frame, and
`blank_extent.py` produces the overscan table below from `--frame-log` captures.
See `tools/widescreen/README.md`.

wideNES (prilik, ANESE `wideNES` branch, `src/ui/SDL2/gui_modules/widenes.cc`)
is the standard answer to "NES widescreen" and it is the **opposite** design. It
does not reconstruct anything: it snoops `$2005`/`$2006`, warps each frame's
**background-only** framebuffer by the scroll delta, and accumulates the result
into an unbounded scene-keyed pixel lattice. Consequences, all confirmed in its
source and documented by its own maintainer:

- it can only ever show pixels the guest has **already drawn**;
- it knows nothing about nametables or mirroring (`grep -c nametable` = 0), so a
  looping world unfolds into an infinite straight tube instead of wrapping;
- **it ignores sprites entirely** — the maintainer's 2024 retrospective names
  "cannot handle off-screen sprites" as the reason it never shipped;
- it has **no warm-up and no consistency check** — unknown territory renders
  black and is shown immediately.

None of that machinery is needed here, because **this game's world is entirely
resident in CIRAM before the frame starts**. Measured over a match, the court's
nametable is byte-identical from frame 450 to frame 900 and spans the full
64-tile / 512-pixel space of both nametables:

```
C0 C0 C0 C0 | 4E 4D 4E 4D ... | 04 03 04 03 ... | 2C 2B 2C 2B ... | C0 C0 C0 C0
backdrop     left sideline     crowd             right sideline     backdrop
```

So a margin pixel is *read*, not remembered: scroll → world column → tile →
attribute → pattern byte → palette, exactly as the PPU would. No isolated
guest calls and no world cache; the background margin needs no
`[[mod_function_hook]]` sites and no new seeds. (§26 later adds two sites, but
for the *sprites* in the margin rather than the court under them.)

**The four bugs the seam check caught** (each produced a plausible picture, none
produced an error; found by comparing our reconstruction against the machine's
own background capture):

1. **Attribute table address.** This cart is horizontally mirroring, so `$2800`
   aliases `$2000`: the textbook attribute address reads *tile bytes*. The
   attributes are at page offset `0x3C0` (`$23C0`/`$27C0`). Proof from the dump:
   the byte at `0x3C2` is `0x55`, and `0x55` is palette 1 in all four quadrants
   — exactly the palette the machine painted and we did not.
2. **Attribute granularity.** Not the standard 16x16 metatile: the index that
   matches is `(tile >> 2)`, one byte per **4x4 tiles**, quadrant
   `(tile >> 1) & 1`. Measured against the capture: `(tile>>2)` leaves 2613
   pixels disagreeing of 61440; textbook `(tile>>1)&7` leaves 18420.
3. **PPUMASK bit 1 polarity.** Bit 1 *set* means "show background in the
   leftmost 8 columns", so the clip exists when the bit is **clear**. Backwards
   here painted real court in the eight columns the PPU painted with backdrop.
   wideNES's blog prose states the opposite of wideNES's own code here; the code
   is right.
4. **Compare against the background, not the picture.** A first pass compared
   against `native`, which has sprites composited on top — every player standing
   in the court counted as a reconstruction failure (~9000/frame). The engine
   already exposes the right thing: `cyc_render_background()`, the capture
   taken *before* the sprite priority mux.

After all four: **1–2 differing pixels per frame out of 61440.** The seam check
compares reconstruction against capture and returns 0 (engine pillarboxes) when
more than 2% disagree, so a title screen, a menu or a transition falls back for
free instead of growing garbage margins.

### Verification

- **Mod off = stock**: with the catalog present and every feature off, the
  `--present-out` frame is byte-identical to a run with no `--mods-root` at all.
  **One caveat since the `overscan` fold**: a `state.toml` written *before* it
  still names the removed feature, and the catalog then refuses to run at all —
  "does not provide this trusted plugin", nothing starts. That is a harder
  failure than a soft one, and it is the one way this gate can go from green to
  "nothing runs". Delete `build-cycle/mods/state.toml` and let the launcher
  rewrite it.
- **Stock centre**: the presented native 256 columns are pixel-for-pixel the
  unmodded picture at every aspect ratio (verified by array compare against a
  stock run), because the compositor copies the machine's picture over its own
  reconstruction before returning.
- **Widths**: 426/240 = 1.775, 560/240 = 2.333, 854/240 = 3.558. The width for
  a ratio must use the engine's own rounding (`2*floor(rows*aspect/2 + 0.5)`);
  truncating turns 32:9's 853.3 into 852, i.e. 3.55:1 rather than 3.556:1.
- **Arms from the manifest**: `state.toml` with the `widescreen` feature enabled
  and `aspect = "32:9"` produces 854 columns, seam diff 1 px. Default-off: the
  runtime writes `enabled = false` for both features when nothing is selected.
- Frame 0 pillarboxes on every mode — the background capture is not available
  until after the first frame, so there is nothing to verify against and the
  compositor declines rather than claiming a seam it did not check.

### The reconstruction reads LIVE state, and that is correct here — measured

The compositor reads `cyc_render_nametable()`, `cyc_render_chr()` and
`cyc_render_palette()`, which are **live** registers. At a frame boundary the
live state is the state the **next** frame will be drawn from, because a game
writes its tiles, its palette and its CHR banking in vblank — the gap between
one frame finishing and the next starting, and no host callback sits inside
that gap. A game that rewrote its map in vblank would have the margin
reconstructed from the wrong frame's map.

**Super Dodge Ball does not, and that is a measurement, not an assumption.**
A game that rewrote its map in vblank would have the margin reconstructed from
the wrong frame's map — in another cartridge this problem made the
reconstruction disagree with the machine's own background on **more than half
the picture**, and no combination of the tile, attribute, pattern or page
conventions fixed it: the problem was the frame, not a convention. The fix is
an opt-in snapshot of the frame's own nametables, palette and pattern window,
taken at dot 1 of visible line 0, with accessors that read it
(`cyc_render_capture_frame_state()`, `cyc_render_frame_nametable/chr/palette/
color`). **It is upstreamable as-is and not yet upstream.**

Applied here as an experiment, it is a **no-op for this game**:

| what | frames compared | differing |
|---|---|---|
| margin reconstruction, live vs frame-state, `sdb_sweep` at 16:9 | 1201 | **0** |
| margin reconstruction, live vs frame-state, `sdb_sweep` at 32:9 | 1201 | **0** |
| margin reconstruction, live vs frame-state, `sdb_throw` at 32:9 | 3001 | **0** |
| flicker mod's blit, live vs frame-state CHR, `sdb_sweep` at 16:9 | 1201 | **0** |
| flicker mod's blit, live vs frame-state CHR, `sdb_throw` at 16:9 | 3001 | **0** |

**Why, measured rather than guessed.** A temporary instrument compared the live
registers against the frame's own snapshot on every frame of a 1200-frame
`sdb_sweep`: the **palette never differs** (0 bytes over 1200 frames — SDB's
palette is written on 15 frames, all in the early menus), the **CHR window**
differs on 33 frames, and the **nametable** differs on the same 33 — every one
of them in the first 415 frames, i.e. menus and the transition into the match.
Of those 33, exactly **one** ever reaches the compositor, and on that frame the
seam diff was **0**. During the match itself the nametable writes are
**idempotent**.

That last word is the finding, and it came from `tools/frame_gen/vram_trace.lua`
(this project's first `$2007`-write trace): over
the camera-pan window the game writes **32 bytes at a time to `$2040`, `$2060`
and `$2080` in rotation** — three rows of the nametable's top-left — every
frame, always the same bytes. The game is redrawing a fixed decoration, not
streaming a map, so the live nametable equals the frame's nametable and there
is nothing stale to read.

`tools/frame_gen/zp_watch.lua` then named the
routine: **5697 of 5959 PPU writes in a 300-frame window come from PC `$D320`**
— the game's screen builder — including all three 32-byte blocks. The
full-page copy is `$FD1D` and the attribute table is `$FD3A`.

**So the live reads stay, and the patch is not carried here.** It remains
worth proposing upstream. What the experiment did buy is the *reason* — "the
live reads are correct here" is now a measurement with a mechanism behind it,
not a hope that the game happens not to rewrite its map.

**The safety net is separate and was already here.** The compositor's seam
check compares the reconstruction against `cyc_render_background()` — the
machine's own capture — and a frame whose reconstruction differs by more than
2% of 61440 pixels is **pillarboxed** rather than presented. A stale read
therefore shows up as *the wide view falling back*, never as a wrong margin.
That is why a no-op patch is a no-op rather than a silent improvement.

### Overscan: measured per game, and left side only

Per-game is not a preference here. Over **2112 frames with ink** (both vectors,
1100 frames each; 88 fully blank frames skipped):

| band | frames with any ink | crop |
|---|---|---|
| columns 0–7 | **0 / 2112** | 8 |
| columns 248–255 | 1372+ | 0 (real content) |
| rows 0–15 | 2 / 2112 | — |
| rows 232–239 | 2 / 2112 | — |

The two frames with ink in the top/bottom bands are the **same frame in both
vectors**: frame 420, a full-screen wipe whose top and bottom are deliberately
filled. So the vertical crop is not lossless and is not offered. The left 8
columns are blank in *every* frame, and they are blank because the game clears
PPUMASK bit 1 — the NES's left overscan, hidden by the developer. Every emulator
treats that bit as "the game is hiding artifacts here": wideNES crops 8 when it
reads clear, and the 240p Test Suite's NES safe-area test calls rows 0–7 and
232–239 the "danger zone".

**Reveal, not crop.** Every emulator's overscan subtracts the border. Here that
would splice the world: the left margin ends at world column `sx-1` and the
picture would resume at `sx+8`, an 8-column skip through the court. So the
widescreen compositor instead draws the real background in those columns and
leaves them alone when copying the machine's picture over the centre. The whole canvas
is then one continuous run of world columns with no black gutter. Measured on the
output: the fully-black 8-column strip at the margin boundary (columns 85–92 at
16:9) is present without the feature and **absent** with it.

This costs the "centre is byte-identical to stock" claim for exactly those 8
columns, which the machine renders as backdrop anyway. Everything else is
unchanged. The feature only has an effect together with widescreen, because at
width 256 the engine never calls the compositor.

### Past the edge of the world: black

The world is 512 pixels wide and the canvas at 32:9 is 854, so the margin runs
off the end. Mirroring and wrapping were both implemented and both rejected on
the output: the world's outer band holds the scoreboard and the Statue of Liberty
skyline, so **mirroring renders the text backwards** and **wrapping shows the
same skyline two or three times**. Both invent picture the game never had, and at
32:9 the margin is 299 columns — most of the screen. The margin is filled with
the backdrop, which for this game is black. At 21:9 and 32:9, on camera positions
that put the world's edge inside the view, this leaves a black band at that end.
That is the honest limit: the stadium is 512 pixels wide and a 854-column frame
does not fit inside it.

### The world's own bounds are the game's camera window (`$E6AB`)

This section used to say the margin past the world is filled with backdrop
"which is already the colour of the world's own outermost columns (`C0`)".
**That was wrong, and it is the cause of a visible artefact.**

Tile `$C0` is not a blank tile. Read out of this ROM's CHR it is 70 set bits
across its two planes and renders an arch:

```
$C00  plane0 fa 7d fa ff ff ff ff ff   plane1 87 87 87 00 00 00 00 00
      row 0: 31111232   row 1: 21111323   row 2: 31111232   rows 3-7: 11111111
```

The nametable's outer four tiles at **each** end hold `$C0` for rows 6–28 — the
stadium's end wall — and `$00` above and below it, and `$00` really is blank (0
set bits), which is why only the `C0` band showed. The attribute byte over
those columns is `$C0`, which selects palette 0, whose entries 1–3 are `$31` /
`$12` / `$06` — not the backdrop. So reconstructing the world's outer columns
paints **a row of blue arches on black, at both ends, cut off from the court and
in a different palette from it**. Measured on `sdb_throw` at 32:9, frame 430
(`scr=128`, `x0=299`): left margin arches at canvas 174–201 = world 3–29, right
margin at 654–680 = world 483–509, exactly four tiles each side. Reproduced
headlessly from a played report; it is present with margin sprites on **and**
off, and with the flicker mod on and off — it is the reconstruction, nothing
else.

#### The bound, and where it comes from

**It is the game's camera window, and the game states it in code.** `$C3/$C4`
is the camera — `$823E/$8246: SEC / SBC $C3 / SBC $C4` is how OAM X is made, and
the SDB trace's `cam=` column reads exactly those two bytes. It is clamped at
`$E6AB`, reached from both directions of `$E5D8`:

```
$E5D8: LDA $61 / CMP #$28 / BCC $E5E8        <- moving left
$E5E8: LDA #$28 / STA $61 / LDA #$00 / STA $62       40  = $28
$E5FF: JMP $E6AB
$E644: LDA $61 / CMP #$E4 / BCC $E652        <- moving right
$E64A: LDA #$D8 / STA $61 / ...                       216 = $D8
$E661: JMP $E6AB
$E6AB: LDA #$00 / STA $C2
$E6AF: LDA #$28 / CMP $61 / BCC $E6B9 / STA $61      lower clamp, 40
$E6B9: LDA #$E0 / CMP $61 / BCS $E6C1 / STA $61      upper clamp, 224
$E6C1: LDA $61 / STA $C3 / LDA $62 / STA $C4          -> the camera
```

So the window is `[$28, $E0]` = `[40, 224]`, and the world the machine can
display is the camera plus the viewport:

```
[ 40, 224 + 256 ) = [40, 480)
```

**There is no per-level table.** The bounds are two immediate operands, and both
ends of the evidence agree with the code rather than being fitted to it: on two
completely different courses — the stadium and the London one — the camera stays
inside `[40, 224]`, resting at 40 with an observed maximum of 216 (the target
path caps at `$D8` before `$E6AB`'s 224 can bite). On the stadium the court's
own drawn extent is `[32, 480)`, so the game's window sits 8 columns inside its
own art at one end and flush at the other — which is what a hand-tuned clamp
looks like, and is the cross-check that the disassembly has been read correctly.

#### What this replaced, and why the replacement was necessary

The first version of this fix did **not** read the camera. It measured the
nametable — "how many tiles in from the world's edge repeat that edge column",
capped at 32 px — because the band is level data and a hardcoded 32 would crop
real court on a stage without end walls. That reasoning was sound and the
mechanism was wrong. It gave the right answer on the stadium *by luck*, because
the end wall happens to be a uniform band, and it failed everywhere else: a
level whose edge column varied immediately fell to a floor of one tile and
received **no bound at all**. The London course did exactly that, measured
`0/0`, and kept drawing past its own edge for a whole 4355-frame played
session. The art of an end wall is not a fact about the game's limits; the
camera is.

Two further measurements, both from that played session, are what settled it:

- The London course's left margin at `scr=70` shows world 0–69, and at `scr=0`
  the machine's own native columns 0–7 (world 0–7) are inked **480/480 rows**. It
  looked like the margin was inventing that; it was not — for 204 frames from
  level start the machine displays it too, because `$DBBB` (called once, from
  `$F3A0`) initialises the camera to **0** and the clamp only governs movement
  after that. Those 204 frames are one contiguous run, frames 3675–3878.
- Nothing is drawn past world `[0,512)` anywhere in that session. An earlier
  claim that it was, was an analysis error: the capture is 2× scaled with one
  extra column that carries a constant artefact, and the backdrop is **not
  always black** — the London course's is `(0,62,122)`, so a scan for
  "not black" reports a full backdrop as content on 635 frames.

#### Where it is applied, and what it costs

Applied to **margin columns and margin sprites only**. Inside the native 256 the
machine's own picture is what is shown, and the seam check compares the
reconstruction against the machine's background over exactly those columns;
bounding them would report a reconstruction failure for a camera position that
legitimately shows the end wall and pillarbox a correct frame. Margin sprites get
the same bound, clipped rather than dropped so a character straddling it is
still whole up to it.

The cost is the 204-frame London intro, where the margin is bounded 40 columns
tighter than the native picture beside it. That is the right way round: the
alternative is inventing columns the game chose not to show.

#### Measured

Stadium `sdb_sweep`, 1200 frames, **every counter identical to the pre-fix
baseline**: `1169 composed, 1 pillarboxed, seam diff 0 px`, `1200 captured
(3353 off-edge), 48359 drawn, peak 67, backstop 8`. `margin_track.py`: 701
frames, eleven objects, `no anomalies`. The frame-log A/B is byte-identical with
the capture on and off at an unchanged cycle count.

The gate is `tools/widescreen/bounds_gate.py`, which asserts the property on the
presented frames rather than a counter. Each capture judged at the bounds that
were actually in force for it, and at the new ones:

| capture | build | frames | judged at | result |
|---|---|---|---|---|
| stadium `sdb_sweep` | new | 770 court | `[40,480)` | **0 fail** |
| level 2, second attempt | new | 2617 | `[40,480)` | **0 fail** |
| level 2, first attempt | old | 681 | `[0,512)` | 0 fail |
| level 2, first attempt | old | 681 | `[40,480)` | **275 fail**, top hits 4176–4183 |

The last row is the control: the same capture and the same gate, judged at the
new bounds, and the failures bracket the reported frame 4172. The try2 session is
also the first to reach camera **224** — the clamp's upper bound, which try1 never
hit (max 216) — so the right-hand end of the window is exercised too.

Three instrument bugs had to be fixed for those numbers to mean anything, all in
`bounds_gate.py`, and all found by believing its output:

- **the backdrop is not always black.** `cyc_render_color(0)` is palette entry 0
  and therefore a per-screen value; the London course's is `(0,62,122)`. The gate
  measures it per frame from the margin it judges. Hardcoding black reported 635
  of 4355 frames as overrun when the margin was entirely backdrop.
- **the scroll alignment was assumed, not measured.** The gate took frame n+1's
  scroll for capture n. On frame 5080 that substituted a camera of 40 for one of
  216, moved the margin 176 columns, and reported 20550 px of overrun on a frame
  that is **exactly clean** — 0 px at the right alignment. Both alignments are now
  scanned and the one that fits the capture as a whole wins; one decision per
  capture, printed with the result, not a per-frame guess.
- **`native_x0` is in image pixels and 256 is in canvas columns.** The right margin
  started 128 columns early at scale 2 and swept the machine's own picture into
  the check, reporting 61440 px — exactly `256 × 240`, the viewport's size — on a
  frame whose margins are black on both sides.

Two more, from writing it: the output prefix has three observed forms depending on
how the capture was invoked, so the gate **globs** rather than formats (it had
twice reported a clean pass on a capture it never opened), and `--present-out`
captures the **window**, so a `play_record.sh` session at `WindowScale 2` writes
853×480 PNGs for a 426×240 canvas. It exits **2** on "no frames examined" for the
same reason.

### One more trap, in the mod state file

Hand-writing `state.toml` to test the package: **`[feature.values]` binds to the
`[[feature]]` block declared immediately above it.** When the package carried two
features, a values table written after `overscan` but meant for `widescreen` was
silently dropped — `overscan` had no `aspect` option, so nothing was written back
and `widescreen` fell back to its manifest default (`fit`). Headless, `fit`
resolves to the stock aspect, the width stays 256, and the engine does not call
the compositor at 256 — so the feature appears to do nothing at all, with no
error anywhere. The launcher never hits this because it writes the file; only a
hand-built test file does.

That trap is now **unreachable by construction**: the package has one feature, so
there is nothing for a values table to bind to the wrong block. It is kept
because the rule is about the file format, not about this package.

The fold was decided on the same grounds as the margin sprites (§26), and the
decisive argument is the artefact rather than the tidiness: with the two features
separately switchable, "widescreen on, reveal off" is a legal state, and it is a
wide frame with the game's own black clip back at the margin boundary — the
exact thing widescreen exists to stop. Two toggles for one compositor's output is
one too many. `SDB_OVERSCAN=0` in the environment still forces the clip back,
because the gate 5 measurement needs the band to be measurable in the first place.

A consequence worth recording, because it is a hard failure and not a soft one:
**a `state.toml` written before the fold keeps referencing the removed feature,
and the whole catalog then refuses to run** —

```
[Mods] super-dodge-ball.widescreen/overscan: The executable does not provide this trusted plugin.
mods: Resolve the highlighted mod conflicts before Play.
```

It does not degrade to stock; nothing starts. Delete `build-cycle/mods/state.toml`
and let the launcher rewrite it.

### Not sprites in the margins

Resolved in §26, and **not as a separate feature**: widescreen draws them,
because a margin with no players in it is not a wider game. See §26.

---

## 26. Sprites in the margins: the game's own 16-bit position, culled one instruction before it is used

§25 ended with margins that were background only, and named the reason:
*"OAM X is a byte and camera-relative, so the sprite list alone cannot place
anything outside the viewport; it needs the display records' world-space X,
which is not yet identified."*

The records were the wrong place to look. The answer is that the game **does
have** the placement, computes it in full, and throws it away itself.

### The cull, and why it is reversible

The per-object emitter at `$8348` folds the object's camera-relative X
(`$0A/$0B`) and Y (`$0C/$0D`) into the per-part position (`$04/$05`, `$06/$07`),
and *then* decides whether to draw it:

```
$8483: INC $4D                              <- the 16-bit position is final here
$8488: LDA $04 / CMP #$04 / BCC $849A       X < 4          -> hide
$848E: LDA $06 / CMP #$04 / BCC $849A       Y < 4          -> hide
$8494: LDA $05 / ORA $07 / BEQ $84A1        a high byte set -> hide
$849A: LDA #$F8 / STA $0200,X               hide (Y = $F8)
$849F: BNE $84C1                             ... and do not bump the cursor
$84A1: LDA $04 / SEC / SBC #$04 / STA $0203,X      OAM X = X16 - 4
$84A9: LDA $06 / CLC / ADC #$04 / EOR #$FF / SEC / SBC #$10
      STA $0200,X                                  OAM Y = $EB - Y16
```

Measured on the current binary, both halves: a sprite the game placed at
X16 = 208 lands in OAM at `$CC` (208 − 4) and one at Y16 = 82 at `$99`
(`$EB` − 82). So the placement is a genuine 16-bit screen coordinate and the
**byte truncation at `$84A1` is the only thing that loses the sprite** — after
the tile, the flips, the palette and both halves of the position are all
computed.

That is the whole difference between this and wideNES. wideNES warps a
framebuffer it has already been given, so a sprite that was never drawn is
unreachable in principle (its maintainer names this as the reason it never
shipped). A compositor resolves any canvas column from guest state, so the
only question is whether the guest still knows where the object is. Here it
does, because the cull happens *after* the arithmetic. This is the same
arrangement as `mstan/SuperMarioBrosNESRecomp`'s `docs/WIDESCREEN.md`, which
reads enemy records in world coordinates out of game RAM — the only NES
widescreen that renders margin sprites.

**Two sites, not one.** The single-sprite emitters have the same cull on the
same accumulators and are reached by three jumps:

```
$82B9, $82DD, $8294  ->  $8302:
$8307: LDA $04 / CMP #$04 / BCC $8342       X < 4          -> hide
$830D: LDA $06 / CMP #$04 / BCC $8342       Y < 4          -> hide
$8313: LDA $05 / ORA $07 / D0 29 BNE $8342  a high byte set -> hide
$8342: LDA #$F8 / STA $0200,X / RTS        hide (Y = $F8)
```

One thing differs and the capture has to branch on it: the strip walk stores
its tile and attribute into the OAM slot at `$8419-$8427`, *before* the cull,
while `$8302`'s paths still hold them in `$02/$03` and only store them after it
(`$8326`/`$832B`). Reading `$0200+cursor` unconditionally gets the right bytes
for one emitter and the wrong bytes for the other three.

`$8483` is in the same routine as the existing `$84B6` site, so the `$821E`
seed already compiles it natively and **no new seed was needed** — which is
the first time that file has not grown a line for a new hook.

### How much is off-screen

This is not a rare edge case. `tools/widescreen/objects.py --cull` over 61
match frames:

| | |
|---|---|
| frames with at least one object off-screen | **61 / 61** |
| objects off-screen | **293 / 732 (40.0%)** |
| worst frames | 12 objects, 6 of them off-screen |

Frame 610 for detail — camera 147, six of twelve objects in view, with two at
*negative* screen columns:

```
 idx  state sel   rel16  abs16   screenX  off-screen
   0  $02  18    161    106        14
   2  $02  30     67     64       -80   YES
   8  $02  28    316     48       169
   8  $01  28    445     64       298   YES
   9  $01  18    112     64       -35   YES
```

At 16:9 (426 columns, 85 either side) both negative-column objects are inside
the left margin; at 32:9 (854 columns, 299 either side) the right-hand one is
289 columns past the viewport edge.

### Two bugs the first version had, both from ignoring the cadence

The first working version put sprites at the right *columns* but the wrong
*rows*, and blinked. Both causes are the same thing: this game does not rebuild
its sprite list every frame, and a per-frame assumption was wrong twice.

**1. The Y accumulator is not a screen row.** `$06/$07` is inverted by the game
before it becomes an OAM Y:

```
$84A9: LDA $06 / CLC / ADC #$04 / EOR #$FF / SEC / SBC #$10 / STA $0200,X
```

which is `$EB - Y16`, and the PPU draws from one line below that, so a sprite's
top line is `$EC - Y16`. Passing the raw accumulator through as the row drew
every margin sprite about 36 lines too high — players in the upper corners,
standing on the skyline instead of on the court. Fixed by doing the conversion
at capture time with the game's own arithmetic (`SDB_MARGIN_Y0`), which is why
it cannot drift from the picture: X16 = 208 → OAM `$CC`, Y16 = 82 → OAM `$99`,
first line `$9A` = 154 = 236 − 82.

**2. The emitter runs on about one frame in three, and a build spans two.**
Measured over 200 match frames the cursor bump hooks fire on **66** of them: the
game emits a list over two frames, then leaves OAM alone for three to six more.
Two failures came from ignoring that:

- *Clearing the margin list per frame* emptied it on every quiet frame, so the
  players blinked out once per cycle. `drawn` went from 1300 to 21068 over 700
  frames once the list was held, and the margin's frame-to-frame churn came out
  the same shape as the machine's own — zeros on exactly the frames the native
  centre has zeros.
- *The held list was the wrong list.* The flicker mod publishes a build when the
  **next** one starts, so its published list is one build behind by
  construction. Presenting that on a quiet frame showed 16 sprites where the
  build in progress had 40, blinking the other 24 in and out. The rule is the
  flicker mod's own, which the first version had mis-copied by adding
  `run == 0` to the hold condition: on a **quiet** frame the build in progress
  *is* the last complete one and must be presented; only the **first capture
  frame** of a new build is half-assembled and needs the previous list.

**3. `cur == SDB_FIRST_SLOT` is not a boundary, it is a *transition*.** `$0617`
only advances for sprites the game actually draws, so a run of culled sprites
sits at one cursor value — and the flicker mod's `cur == SDB_FIRST_SLOT` test
fires once per sprite in that run. Measured: one frame published 40 sprites and
then six one-sprite fragments over the top of it, collapsing the held list from
40 to 1. The boundary is the *transition* into slot 1, plus a first capture
after a quiet frame as a backstop. That backstop must be
`s_margin_run == 0 && !s_margin_captured`, not `!s_margin_captured` alone: a
build spans two frames, so the second frame's first capture otherwise looks like
a fresh run and splits the build — which quietly cost 30 of 40 sprites a frame
until it was measured.

Net effect of all three: `drawn` 1300 → 21068 per 700 frames, and a character's
column now marches outward in even steps across builds (−6, −18, −30, −41 …),
which is the continuity property a margin sprite has to have. Watch it with
`SDB_TRACE_CAPTURES=<from>-<to>`, which dumps the list the compositor drew.

### Six more, all found by driving the camera across the world

The three above were found with a still camera. `tas/vectors/sdb_pan.input`
(24-frame LEFT/RIGHT alternation) and then `tas/vectors/sdb_sweep.input` (72-frame
holds, the width of the whole 512-pixel world, alternating) exist because a still
camera hides the entire class below: a boundary artifact only shows once a
character has walked clean across an edge rather than stepped over it once.
`tools/widescreen/margin_track.py` is the instrument — it reads the compositor's
own `sdbw` trace and audits every object on every frame.

**1. The margin must not expire, because most off-screen objects are not emitted.**
`$067C` does not contain them. Over frames 600-700 of the pan vector `$8231`
fires for records 0,1,3,5,6,7,9,10,11 on 14-16 of every 100 frames, for record 2
**four** times and record 8 **once** — and 2 and 8 are precisely the two objects
standing in the margins. Any lifetime measured in emissions blinks those two out
and only those two; a TTL of 48 frames hid it for a while and then the player
vanished at frame 682 and never came back. The record at `$0618` is refreshed by
the game **every frame for every object**, emitted or not (verified: records
0,1,4,10 walk across a run while 2, 8 and 9 stand still, and all are being
written), so liveness is the record, and there is no TTL to tune.

**2. The part's column is an OFFSET, not a column.** `$821E` computes `$0A/$0B`
as (record X − camera) and `$8470` adds it in, so the camera cancels and a part's
world column is `record_X + part_offset`. Storing the resolved screen column meant
it went stale the instant the camera moved.

**3. Four columns, twice.** `$04/$05` is the game's *accumulator*; the screen
column is that minus 4, which `$84A1` subtracts for the guest. Reading the
accumulator as a column pushed every part 4 px right of where the machine puts
it, which is not cosmetic: it moved parts across the boundary test, so a part the
margin owns got dropped as if the machine had drawn it — a **stripe of missing
pixels** through a character — and a part the machine owns got drawn a second
time over the machine's own picture.

**4. The wrong camera, by one step — and the right answer was only *mostly*
right.** There are two candidates for "where is this frame's column zero" and
they are not the same quantity. `cyc_render_line_scroll_x` is what the PPU
latched; `$C3/$C4` is the game's camera variable. On the sweep they agree except
on the frames where the camera is stepping, where `$C3/$C4` differs by one 6-7 px
step — because at composite time it already holds the camera for the frame
*after* the one being presented.

The answer is the scroll, and it is the game's own behaviour rather than a
preference: **the machine glues its sprites to its background.** Measured by
world-aligning the stock picture frame by frame through the fastest pan in the
sweep — consecutive frames match to a mean absolute difference of **0.00**, and a
tracked sprite's `OAM X + scroll` holds constant across a 72-pixel pan. Swapping
the basis wholesale is measurably worse, not a wash: over 1581 whole-object
comparisons on the pan vector, placing with the scroll gets ~75% of the
camera-stepping frames right and placing with `$C3/$C4` gets ~33%.

**What this did not settle, and cost a later bug to find:** "the scroll" is right
as a *default*, and it was written here as though it were the whole answer. It is
not. On roughly a quarter of the stepping frames a whole object sits **exactly one
camera step** from the machine's copy of it — see "The margin and the machine are
on different cameras, and only sometimes" below, which is the seam doubling and
the sliver beside it. The two measurements are not in conflict; the second is the
exception the first generalised over, and at the time nobody tabulated the
exception because the only detector being used (`margin_track.py`) audits the
margin's *internal* consistency and cannot see a margin that agrees with itself
and disagrees with the machine.

**5. The 8 revealed columns lose sprites too, and the filter was inverted.**
PPUMASK bit 1 is clear for this game, so screen columns 0-7 are never painted —
and the game does not cull those sprites, it writes them to OAM and the hardware
declines. With the reveal drawing those columns from the nametable, a sprite
standing in them is lost exactly as surely as one the game culled, and nothing
drew it. The first version of the filter had the sense backwards, so the band
dropped its sprites instead of keeping them: a **head with no body** at the
screen edge, which is what the overscan band looked like.

**6. A visit is not a list, and a part is identified by (offset, row).** `$8231`
fires once per object per *visit*, but one visit does not emit the whole object:
object 9 is visited at frame 624 and emits four parts, at 626 and emits seven, at
632 and emits two, and the character is eight. Resetting the slot per visit
published a **fragment** — frames 631-632 carried the head and no body. The
accumulate-across-visits boundary is `$0617` going backwards, which is the only
boundary this feature can see (it walks 04, 24, 40, 60, 80, 84, 94, C8, E8, 00
and restarts, never backwards in between). And a part must then be keyed on
(offset, row) rather than appended blindly, or the previous emission's tiles sit
in the slot until the next list — up to six frames of an older animation frame
pinned in the band while the machine draws the new one beside it.

**The one that is not in this list, because it was wrong and is now removed:** the
attempt to use `$C3/$C4` for parts completing a clipped sprite and the scroll for
the rest. It reads like a refinement and it is a disaster — a character is sixteen
columns of two eight-wide sprites, so splitting its halves across two bases
collapses the eight pixels between them to one and draws it at a sixteenth of its
width. Measured at frame 1060 of the sweep: object 10's rows 184, 168 and 176 came
out one pixel apart instead of eight, then were correct again at 1063 when the two
bases happened to agree. That was the "shifted a pixel, slightly the wrong size"
report. `margin_track.py`'s `ghost` check exists to catch exactly it.

### Verification

- **Presentation only, and proven rather than asserted.** A `--frame-log` with the
  feature on is **byte-identical** to the same run with it off — CPU RAM, CIRAM,
  palette, OAM and the whole 256×240 picture — on all four vectors, with and
  without the reveal: `sdb_sweep` 1200, `sdb_pan` 1200, `sdb_idle` 1200,
  `sdb_throw` 1500. Both capture callbacks return 0, the site's own instruction
  and the game's own cull still run, and `$0617` is untouched because the culled
  path branches past the cursor bump at `$84B6`.
- **The machine's own columns are untouched, and that is also the no-doubling
  proof.** Over all 1200 sweep frames the presented native columns differ from a
  `--margin-sprites 0` run by **0 pixels on every frame**, at 16:9, 21:9 and 32:9,
  while the canvas as a whole differs by 1.5-1.6 million pixels. The blit is
  clipped to the columns the machine does not own, so a margin sprite cannot land
  on the machine's picture — which is the same statement as "no player is drawn
  twice". This is where the no-doubling claim is proved; the per-sprite audit
  cannot make it (see below).
- **No blink, no ghost, no jump — audited per sprite, per frame.**
  `tools/widescreen/margin_track.py` over frames 500-1200 of the sweep, **eleven
  objects, 701 frames, one `cshift` and nothing else**, at 16:9 and 32:9, with and
  without the reveal, and with the character-flicker feature on. A `cshift` is a
  shift the compositor's own printed correction explains (frame 760, corr+3,
  visually verified whole); it exits 0 but each one wants eyes once, because a
  wrong correction lands there too. Objects 2 and 8 — the two
  the game's display list almost never contains — are drawn on **701/701** frames.
- **Glued to the court.** World-aligning the presented frame by
  `cyc_render_line_scroll_x` and stepping through the fastest pan in the sweep
  (frames 1189-1198, a 7 px scroll step), margin sprites hold their position in
  the world-aligned crop exactly as the machine's own sprites do in the native
  one. The margin background and the margin sprites are on the same basis, and so
  is the machine's.
- **The revealed columns carry sprites.** With the reveal on, the 8 columns the
  PPU hides differ from a `--margin-sprites 0` run on 344 of 1200 frames, mean 74
  pixels, max 627. Before this work the band could only ever show the
  reconstructed background.
- **Continuity.** A player's column marches outward in even steps across builds
  (−6, −18, −30, −41), so where a character appears in the margin is where it
  walked off the edge, not a fresh location. `SDB_TRACE_CAPTURES` prints the list
  the compositor drew, per frame, to check this by eye.
- **Declaring the sites costs nothing.** With the feature off the run is
  byte-identical to the committed baseline — same 18312628 cycles and same
  13466382 native cycles at 615 frames, and 0 callbacks.
- **Mod off = stock**: the catalog present with every feature disabled is
  byte-identical to no `--mods-root` at all, **1200/1200 frames** on both the
  sweep and the pan vector.
- **Stress vector** (`sdb_throw`, 3000 frames, 16:9 with the reveal, flicker on):
  **104769 margin sprites drawn, peak 64, 0 backstop trips**, 0 part-limit
  warnings (re-baselined 2026-10-14; the chain of figures is in "The `drawn`
  re-baseline" at the end of this section). Re-baselined 2026-10-13: the previously recorded 104240 does not
  reproduce on this binary and is **not explained** — see below. `SDB_MARGIN_PARTS`
  is 24, not 8: objects 9 and 11 legitimately emit more than a character's eight,
  and at 8 they were losing sprites on 15 frames per 3000.
- Arms from the manifest (`state.toml`, `widescreen` ticked; margin sprites are
  part of it).

**What the per-sprite audit deliberately does not check.** A margin sprite drawn
on top of the machine's own copy of the same player. Matching tile and row against
OAM reports thousands of false hits — Super Dodge Ball gives every player the same
tiles — and the apparently exact version, matching the OAM *slot* the emitter was
about to use, cannot work at all: `$0617` only advances for sprites the game
actually draws, so a run of culled sprites shares one cursor value and the slot
identifies nothing. The property is proved by the 0-pixel gate above instead, and
`margin_track.py` says so in its own docstring rather than shipping a check that
looks rigorous and cannot fire.

### The content-mismatch count is the content key working

Enabling these sites reports **386 content mismatches** where the existing ten
report 0. That is the mechanism doing its job, not a defect:

`cyc_hooks_due()` (`cyc_hooks.c:89`) tests the *address bit alone*, so a site at
`$8483` is entered whenever the PC is `$8483` in **any** bank — and MMC1 maps a
different 16 KiB bank there at different times. `cyc_hooks_fire()` then calls
`holds()`, which reads the bytes **in the currently mapped bank** and rejects
on a mismatch (`cyc_hooks.c:119-123`). Verified rather than inferred:

- with the hooks **disabled**: 0 mismatches, 0 callbacks, identical cycles;
- with them enabled: 4150 callbacks fire, so the declared CRC *is* bank 5's —
  a wrong key could never fire — and the 386 rejections are other banks;
- and the guest is byte-identical throughout, so nothing was dropped that
  mattered.

`$8302` is the same story (`$8302` in bank 3 is `A9 00 85 D1 …`, in bank 7
`69 02 C6 00 …`). The existing ten sites report 0 only because their addresses
happen not to be reached with a foreign bank mapped.

### The seventh: a ghost in the band (found by playing it, not by the sweep)

The audit above is clean over 701 sweep frames and this bug was still there.
It was found by *playing* the game and recording the run, which is why
`--record-input` exists (see below) — no hand-written vector had ever put a
sprite inside the PPU's own hidden band while the camera was still.

**The symptom.** A two-column stripe of black and grey stands in the revealed
band, a few pixels left of the machine's own picture, with nothing on the other
side of the seam. It shrinks, flickers off for a few frames, and comes back.

**Reproduced from a recorded playthrough.** `tools/play_record.sh bar-artifact`
→ 16:9 with the reveal + the flicker mod, played by hand. Frames 1148/1152/1164 have
it, 1157/1161 do not. Two more instrumented replays of the same recorded vector
(±1 frame and ±2 frames) put it at 1142–1150 and 1148–1154.

The capture itself is scratch (`tmp/`, gitignored) and is not committed — but the
**vector is not needed** to reproduce the bug, only to find it: the identification
below rests on the `sdbw` trace and the `oam-band:` line, which any run that puts
a sprite in the band will print. What the played session bought was the *route*
into the state.

**Attributed by A/B, not by eye.** The same run with `--margin-sprites 0` has a
band that is *completely clean* at every one of those frames. So it is a margin
sprite, not a reconstruction fault.

**Identified from the per-sprite trace.** `SDB_TRACE_CAPTURES` prints one
`sdbw` line per presented frame listing what the compositor painted:

```
f1148: … [o10:6,161,tB0] … [o11:5,137,tC4] [o11:5,145,tC6]
f1156: … [o11 is gone] …
f1164: … [o11:5,137,tC4] [o11:5,145,tC6] …
```

Object 11 contributes **two** parts, both at screen column 5. Every other object
in that frame is a full 8-part character. `margin_track.py` says
`obj 11: column 5..5, parts min 2 max 2` — and, importantly, reports
**`no anomalies`**, because its `part` check only fires for objects *wholly*
outside the viewport and object 11 is on-screen at column 5. That is a real gap
in the gate, not in the feature.

**The cause.** A new trace line answers it directly:

```
oam-band: [17:y160,$B0,$40,x6] [18:y168,$10,$40,x4] [19:y176,$20,$40,x3] [20:y183,$30,$40,x3]
```

The band holds exactly four OAM sprites — slots 17–20, tiles `$B0/$10/$20/$30`,
the same rows and columns as **object 10**. Object 11's tiles `$C4/$C6` are
**nowhere in OAM at any column**. The game never emitted it.

So the overscan capture rule — "take anything the PPU's left clip would hide" —
was admitting a sprite the game had thrown away. It then clipped the blit at
column 8 like every other band sprite, on the assumption that the machine owns
everything past it. Nothing did. Columns 5–7 survived; columns 8–12 were thrown
away; what was left was the sliver. And because object 11's emission comes and
goes, the ghost blinks with it rather than with the camera — `scr == cam == 184`
throughout the window, so this is **not** the camera-step basis problem of bug 4.

**The fix.** `sdb_oam_has()` — a part in the band is drawn only when OAM really
holds a sprite at that column and row, matched with a sprite's width of slack.
Measured, same vector:

```
11  [o10:3,184,t30]        still drawn   (OAM slot 20)
11  [o10:4,169,t10]        still drawn   (slot 19)
11  [o10:6,161,tB0]        still drawn   (slot 18)
 8  [o11:5,137,tC4 GHOST]   rejected     (no OAM entry)
 8  [o11:5,145,tC6 GHOST]   rejected     (no OAM entry)
```

`drawn` 26795 → 26555 over 1180 frames. Object 10 is unaffected, so a sprite the
game *did* emit and the hardware hid is still completed, which is the whole
point of the feature.

### Two mods on at once: every sprite drawn twice

With the flicker mod **and** widescreen both on, sprites visibly double — a
character's two 8-wide halves drawn 2 px apart. Stock, widescreen alone and flicker
alone are all clean, so no single-feature gate could ever have found it; the owner
found it by playing on the game-mode menu.

Which side is wrong, measured against live OAM on the menu walk:

| | offset vs stock | frames off |
|---|---|---|
| widescreen alone | **0 px**, 14/14 | 0/14 |
| flicker alone | +1/+2 px, 12/14 (+11, −7 on build boundaries) | 12/14 |

Widescreen is exact; the mod's captured list is a build old, so its x is stale. Both
were being drawn.

**Cause.** `sdb_present()` blits the whole captured list whenever flicker has
something to say. At `cw == 256` that is right — `s_picture` there is a sprite-free
background and the list *is* the sprite layer. At `cw == 426` it is not: the
compositor's own contract is that the native 256 columns win, so its output is the
machine's finished picture, sprites included.

**Fix, and the invariant.** Present what the flicker-only path presents: replace the
native columns with that same sprite-free redraw, draw the whole list over it, leave
the margins alone.

    wide native 256 == flicker-only native 256, byte for byte

199 frames of the menu walk, **0 differing frames**, build boundaries included. That
is the durable part — the two paths cannot drift apart again, and any future change
to either is caught by diffing them.

Copying all 256 columns instead of working around `[0, SDB_WS_CLIP)` puts the
backdrop back over the reveal and returns the black band; the compositor's own seam
check already has the right expression (`int first = s_ws_reveal ? SDB_WS_CLIP : 0`)
and reusing it is the fix. Band measured on 0/900 frames with the reveal implied,
against 495/900 with it off.

Two dead ends, both of which look obviously right: content-matching the list against
live OAM (`tile+y+x` misses on build boundaries; `tile+y` misses on animation
changes, painting two whole characters), and drawing only entries past the live OAM
count (live OAM is *not* a prefix of the list — prefix carry-over — and it suppressed
the truncation, reported as bodies missing parts). The list must be compared against
OAM as of the *same* build, which is the open item in **plan.md 15**.

At the time of that fix, sweep 1200 / throw 3000 both mods on: `drawn` 33726 /
104519, `off-edge` 3951 / 3237, peak 64, backstop 0, with 3952 sprites still
restored. Both figures have since moved (current: **33885 / 104769**); the
one-build staleness was the last open half of it and is fixed by `sdb_reconcile`
above — plan.md 15.

### The menu ghost: a stale sprite list outliving the screen it belongs to — RESOLVED

**The rule that works is the one the table below already called correct and
rejected: stand the presentation down when the game's OAM page is entirely
hidden.** It was rejected for missing a frame. That frame does not occur, and why
it does not is the finding.

The capture is a played session (level 1 into the between-rounds screen) with
its save state, and the guest says exactly what happens at the transition:

    window   sdb peak   presented list   OAM slots hidden
      867        60           60                 3
      868         0           60                64      <- the clear
      ...
      956         0           60                64
      957        20           20                64      <- the next screen's build
      958        20           20                43      <- and its page

So the page goes from **3 hidden to 64 hidden in one frame** and stays at 64 for
**90 consecutive frames** while `peak` is 0 on every one of them. The mod's list
is frozen at the 60 sprites captured on frame 867 and it repaints them for a
second and a half: the whole level-1 roster standing around a menu whose own text
is half covered by a player's head.

    $0200 at frame 873:  F0 FF 23 FA | F0 9E 41 56 | F0 DF 41 4E | ...

All sixty-four slots say y=$F0 — 240, the first row the PPU will not draw — with
the tile, attribute and X of the sprites being repainted still in place. That is
the game retiring its roster, and a page with nothing visible in it is not "the
game is quiet": it is the machine's own answer to "is anything on screen at all".
If nothing is, the mod has no dropped sprite to recover and can only invent one.

**The gap the old rejection named does not exist here.** It predicted a frame with
"1 live sprite, 8 stale" as the machine starts the new screen. In this capture
there is no such frame: the page is either 3 hidden (play) or 64 hidden (the
menu), never in between, and the next screen arrives already carrying its own
20-entry list. The intermediate state is not observed. It stays theoretically
possible — a screen putting one sprite on an otherwise cleared page would get the
stale list for that frame — and that is the honest limit of this fix: one frame of
ghost instead of ninety.

`cyc_render_oam()`, the page the PPU is reading. **Not `$0200`, and that is a trap
worth its own line**: $0200 is the DMA *source*, so it runs a frame ahead of the
picture being presented. Asking it measured 6 frames of title screen blanked at
the start of every run — throw-vector frames 45-50, where $0200 was all-$F0 while
live OAM held 21 visible sprites and the mod was holding a 20-entry list. The live
page has no such lag: it crosses from 61 visible sprites to 0 between window
frames 867 and 868, the frame the transition starts.

**Also not a per-entry test on the entry's own OAM slot**, which is the obvious
refinement and is wrong. Measured on this capture it fires on **slot 63 alone for
107 frames of ordinary play**, and the picture is a character losing its legs.
Slot 63 is where the mod's own cursor pin parks the game, so the game's tail-hide
of the slot it did not fill lands on entries the mod has every reason to draw.

The same page test gates the **margin** half of the compositor, which had the same
ghost from the other direction. The margin reads liveness from the display record
rather than from OAM, and the game leaves those records standing across the
transition — so object 7 (screen column 309, 8 parts) was repainted in the margin
of a screen with no sprites on it, and it was the only ink the margin contributed
to the whole menu. `s_margin_on` is deliberately not consulted, so the test holds
with the character-flicker feature off.

Gates, all measured on this session and on the four 3000-frame vectors:

| gate | result |
|---|---|
| ghost gone, window frames 867-957 | presented frames differ from the pre-fix build only on 867-868 (64 px, one tile lost on the black wipe) and 870-899 (3117 px, the ghost) |
| the match, window frames 605-866 | **262 of 262 frames bit-identical** to the pre-fix build |
| `hid == 64` while a list is held | 90 consecutive frames here, all of them the menu; on throw / sweep / idle / pan (3000 frames each) **1 entry in total**, at frame 40, where the machine's page is empty |
| max hidden slots after frame 60 | 43 (throw), 21 (idle, pan), 63 (sweep, on 4 frames where the mod held no list) |
| margin parts withheld on a match | **0** on all four vectors |
| mod off is stock | `--frame-log` byte-identical with an all-off catalog and with no `--mods-root` |
| `margin_track.py` | still produces its per-object table |

`sdbq f=<n> ret=<d> hid=<h>` is the per-frame line this is read from, under
`SDB_TRACE=1`. The exit line is `flicker: <withheld> of <seen> presented list
entries withheld`, and `margin sprites:` carries `withheld (page cleared)`.

**One trap in the tooling, because it cost a pass here:** `--load-state` does not
resume `s_frame`, it restarts it at **0**, so `SDB_TRACE_CAPTURES=<from>-<to>` and
`SDB_TRACE_JSON=<from>-<to>` are relative to the *loaded* frame and not to the host
frame number. Asking for 600-900 on a run loaded at frame 605 prints nothing and
`margin_track.py` reports `no sdbw lines in that log` — the instrument-broken
signature, not a clean picture.

### The margin's menu ghost: a stale object outliving its screen — PARTLY FIXED

The page-clear rule above fixed the flicker mod's half of the between-rounds
ghost. The **margin** had the same ghost from the other side and needed a
different signal, because on that screen the page is not clear: the game is
emitting 19 legitimate menu sprites the whole time.

Measured on a played level-1 session into the between-rounds screen (captured with
`tools/play_record.sh`, 1905 frames), where the right margin carried two figures from
frame ~1250 to 1547:

    object      last emission   next      gap    screen columns
        6               1053      1557    504    271..290
        7               1053      1557    504    310..329
        8               1053      1557    504    439..449 (off canvas)
       12               1205      1557    352    322..330

**The whole roster goes quiet and the margin keeps drawing it.** The display
records stay valid throughout — the game rewrites them every frame — so the
identity test passes and the margin repaints objects the game retired, from a
capture 504 frames old.

Their geometry is *not* the mod's fault, and this is worth saying because it looks
like corruption: object 6's part set is a sheared 8-sprite cluster, identical for
479 frames. At frame 1053 the game emitted object 6 itself as 8 sprites at columns
235-254 (`$4D` 0..7), the same shape, and the margin carries what it was given.
The set is clean again at frame 1557, the frame the game re-emits the object.

**The rule: stand an object down once the game has stopped emitting it**
(`SDB_MARGIN_STALE`). The number is measured, because a threshold is only worth
having if the two states are separated:

    largest gap between two emissions of one object, in play
      sdb_sweep / sdb_throw / sdb_idle / sdb_pan, 3000 frames each    140
      the played level-1 session, 1905 frames                            144
    smallest gap that spans a menu in that session                        352

Every in-play maximum is object 8 — the object research 26 already names as
emitted least often and as one of the two standing in the margins — so this is
measured on all four vectors and not on one. **240 sits 71% above the in-play
maximum and 32% below the menu minimum.** Gate: **0 stand-downs over 12000 frames
of the four vectors**, with `drawn` at 124719 / 146443 / 121225 / 126573 — the
pre-rule figures, to the digit.

This is NOT the freshness threshold the table below warns about, which was about
the flicker mod's whole published list and its age in frames. That quantity cycles
every three or four frames and a sweep publishes at ages 4-8, so it had no
separation to find. This one does.

**What it does not fix.** The rule fires 240 frames *after* the last emission and
one object outlives it: object 12 is silent for 131 frames at host frame 1336 and
is only stood down at 1445. So the right margin is plain blue from frame 1296
except for a 5-part fragment between 1296 and 1444 — **149 frames of a ~350-frame
menu**. Lowering the threshold to reach it is not free: the in-play floor is 144,
so 150 leaves 4% of margin. The design that would close it without that risk is a
**per-object** age — stand down when an object has been silent longer than *it*
has ever been silent, since object 12's own in-play maximum is 36 while object 8's
is 144. Not attempted; it needs the same four-vector gate and its own warm-up
rule.

#### The bug the first attempt at that rule exposed

Worth recording, because it is a trap in a field whose name says what it means.
`SdbMarginObj.seen` is documented as "frame the parts were last written" and it was
stamped at the *bottom* of `sdb_margin_capture`, after the not-culled branch
(`if (!lost) return 0`) and the vertical-cull branch had already returned. So it
only ever advanced on a part the game **culled**: an object standing on the pitch,
emitting eight sprites every four frames with all eight on screen, never moved it.

Measured on the sweep vector: object 0 is emitted at frames 382, 386, 390 ... 622
and `seen` still read **382** on frame 623. The liveness gate built on it stood
objects down **26,676 times over 3000 frames of an ordinary match**.

The `sdbp` line prints *before* all of those branches, so the emission-gap
measurement taken from it was right all along — only the field the code kept was
wrong. A rule built on a trace line and a rule built on the field it prints are
not the same rule, and only one of them was measuring the game.

### §26b — A re-identified slot resurrects the previous occupant's sprites — FIXED

Found by playing, in a stage-2 session captured with `tools/play_record.sh`.
Eleven tiles in a strip the game
had not emitted for 595 frames slide out of the left edge from frame 1676, grow
until 1693, and then sit there; pan left and the machine's own picture covers
them, pan back and they return.

**What they are.** Object slot 0's parts at screen rows 152 and 160, tiles
`$CA-$CF` and `$DA-$DE`, columns 72..112 at frame 1693. The trace carries the
whole story in three lines:

    f=96     n=8   identity 00/48    the menu's object
    f=1081   n=19  identity 00/48    eleven more parts arrive, same identity
    f=1676   n=19  identity 02/31    stage 2's object takes the slot

Nothing in the recording ever emits object 0 at rows 152 or 160 — not at `$8483`,
not at `$8302`, zero lines in 2100 frames. The eleven parts were captured at
frame 1081, on the roster screen, for the menu's object.

**Why they were invisible for 595 frames and then appeared.** The draw sites
compare the live display record against the identity recorded at capture and skip
the object when they disagree (`sdb_host_extras.c` 1723, 1847, 3153), and that
comparison was the *only* thing hiding them: from frame 641 the live record read
`02/18` then `02/31` against a recorded `00/48`, so slot 0 drew nothing at all.
At frame 1676 the game emitted the new occupant's eight sprites, and the capture
wrote the **new** identity — so the gate started agreeing, and every part the
**old** occupant had left in `o->parts` became drawable at once.

The strip then slides because it has no position of its own: parts do not move
unless re-emitted, so it sits at the columns it was captured at while the camera
carries it across the canvas, and it becomes visible exactly as it crosses out of
the machine's 256. Hence fine at 1675, out at 1676, fully in the band by 1693,
and there after.

**The fix: discard the parts when the captured identity changes**, before
appending, in `sdb_margin_capture`. Byte 0 is compared with `$70` masked out for
the reason §26 already records — the game flips bits 4-6 of the state byte to
signal its own culling, and an unmasked test reads that as a new object and drops
a character mid-match. Byte 1 whole, exactly as the draw sites compare it.

**Gate.** 3000 frames each of `sdb_sweep`, `sdb_throw` and `sdb_pan`, `--present-every 1`
at 16:9, fix off against fix on, every differing frame inspected:

| vector | frames differing | largest change | what it was |
|---|---|---|---|
| `sdb_sweep` | 498 / 3000 | 117 px (f=226-228) | a pale mis-palette'd copy of a player, offset 1-2 px |
| `sdb_throw` | 391 / 3000 | 136 px (f=2247-2248) | the same, on a different character |
| `sdb_pan` | 382 / 3000 | 117 px (f=226-228) | the same |

Every difference is a removal: `captured` and `off-edge` are identical to the
digit on all three, so the guest is untouched, and `drawn` falls (sweep
124719 → 124506, throw 146443 → 145606, idle 121225 → 121024, pan 126573 →
126249) because those parts are no longer offered for drawing. **Not one frame
got worse.**

The re-identifications all happen early — frames 30, 54, 506, 686 and then
nothing in the remaining 500 — which is what a title→match transition should look
like. `sdbR` prints each one and is gated behind `SDB_TRACE=1` **and**
`SDB_TRACE_CAPTURES`, per the standing trap.

**Not verified on the recording.** A headless replay of `mysession3` is ~600
frames behind it by the time it reaches this point — it is still on stage 1 at
recorded frame 1700 — so the fix cannot be shown on the artefact that found it
without a re-record. The mechanism is proven from the recording's own trace; the
picture evidence is the four-vector gate.

**A caution the numbers make concrete.** The first attempt at this gate reported
"0 of 900 frames differ" and it was **vacuous**: the comparison script looked for
the wrong filenames and matched nothing, so `len(diffs)` was 0 out of an empty
set. The same script, pointed at the right names, reports 498. Check the file
count before believing a zero.

#### The four rules that did not ship, and why

**A fifth shipped, for the MARGIN half, and it is the one the menu needed.** See
"The margin's menu ghost" below.

Found by playing, twice. The GAME MODE menu ends with an 8-sprite character in OAM slots 1-8; the next screen
GAME MODE menu ends with an 8-sprite character in OAM slots 1-8; the next screen
retires it by writing `y=$F0` over the y byte and leaves tile/attr/x intact; the
game then emits nothing for 14 frames. `s_build_count` is deliberately never reset
per frame — the build spans two frames — so the mod repaints those 8 sprites for
14 frames onto a screen with no character on it. It is a jumble, because it is a
character's parts drawn where nothing is.

The retirement value is `y=$F0` and the cursor pin writes `$F0` to the same byte
for the same reason, so `$F0` cannot distinguish "stopped here" from "hid this
one". Three rules were built and measured; **all three trade this one artifact
for a worse one**, which is why none shipped:

| rule | what it fixed | what it broke |
|---|---|---|
| reject the list when any entry disagrees with OAM | the ghost | **87 of 128 disagreements are the attribute byte alone** — the game flipping a sprite's palette mid-build. Suppressed the mod through a whole super-throw capture: a character lost body parts on 8 frames |
| reject when OAM is entirely empty | the ghost | correct, and it is the fix that shipped; the objection was that it "misses the frame the machine has already started the new screen (1 live sprite, 8 stale)". **No such frame exists in that capture** — the page reads 3 hidden or 64 hidden, never in between, and the next screen arrives with its own list |
| reject when the presented list exceeds the machine's live sprite count | the ghost | **structurally impossible**: the mod presents up to 77 sprites and OAM holds 64, so exceeding it is the truncation fix working. Fired on 34 sweep frames |
| `sdb_publish` stamps the frame the list was CAPTURED, not handed over | the ghost | correct in isolation, and it fixes the blob — but it also refuses the stale fallback on ordinary build transitions, where the published list is the right thing to show |

Measured footprint of that last one, against the pre-change build: **132 of 1200
sweep frames (11%) differ, 128 of them drawing LESS sprite ink**, on a regular
every-6-frames cadence. Frame 430 is the clearest single picture: 8 players
before, 4 after. The fallback it suppresses is not a nicety — it is what stops a
half-built list from blanking the pitch, and 64 sprites is simply more correct
than the 32 half of it that remains.

So the two cases are **not separable by age**: the ghost's published list is 14
frames old and the healthy fallback's is 5, and a sweep also publishes at ages
4-8. Nor by *content*, because every player shares tiles. What did separate them
was a third thing neither table had: not how old the list is or what is in it, but
**whether the machine is painting anything at all**.

What did ship is the `build-list` column on the `sdb` trace line, because
`peak-list == 0 && build-list > 0` is the fingerprint of every frame in this
family — the mod is about to paint a list it captured on an earlier frame. It is
read-only and changed no presentation decision (verified: 0 of 1200 sweep frames
differ from the pre-change build).

Also measured here, and worth keeping: **`--present-out` indexes one frame ahead
of the trace's frame counter.** Replay frame *f* is capture frame *f+1*. Both of
the captures above were misread for several passes because of it.

### The seam doubling, measured and fixed by MOVING a stale entry, not dropping it

The band holes above used to sit on top of this. A character straddling the edge
of the 4:3 viewport is drawn by **two** sources at once: the machine paints the
half inside its own picture from current OAM, the margin paints the band half from
the captured list. Those are a build apart, so the halves registered 1-2 px out of
line and the character read as doubled with a jog down it — reported as "the
partial person from stock isn't lined up with the widescreen drawing of the rest of
the body". Every camera step re-registered the halves, which is why it read as
worse the more the view panned.

**Measured for the first time**, which is what made it fixable. `SDB_TRACE_JSON`
now emits the published list (`pl`) alongside live OAM, and `json_trace.py flicker`
matches them on (y, tile, attr) and reports the histogram of `oam.x - published.x`.
Only **unique** matches count, on both sides: every player in a match shares tiles,
so a content match with two candidates says nothing, and this file already records
that tile-and-row matching reports thousands of false hits.

    over the 1200-frame sweep, 54479 unambiguous matches:
      captured (what the list says):  42514 agree, 11965 off-position  (22.0%)
      presented (what gets drawn):     54479 agree,     0 off-position  ( 0.0%)

and the location of the disagreement is the whole diagnosis: **every one of the
11965 sits on a frame that saw no build reset**. Zero mismatches on reset frames,
29.8% on the rest. So it is not "the list is old", it is "the list is old *while*
OAM is mid-next-build" — which is the ordinary state of the machine, not an
exceptional one.

**The fix is to move the entry, not to drop it.** If a list entry is the unique
(y, tile, attr) match of a live OAM sprite, draw it at that sprite's x. The
sprite is still drawn; it is drawn where the machine has that exact sprite, which
is the only position that is not a guess. Ambiguous entries keep their captured x,
so the change can only move a sprite toward the machine, never invent one.

This is the fifth attempt at this artifact and the first one that did not trade.
The four that were rejected all **rejected** the stale entry, and that is the
distinction: a stale entry and an absent one look the same to a player, and
dropping it removes a body. Measured effect on a played capture: **33 of 830
frames change, every one inside canvas columns 93-150** — the seam and nothing
else.

What remains is not this. A straddling character is still drawn by two sources,
now agreeing on position; and the list is still a build old for every entry that
cannot be matched unambiguously, which is most of them once several players share
a tile.

### The revealed band had holes in it: `sdb_oam_has` was the bug it claimed to fix

Reported as *not* truncation — light pixels blinking out of a sprite, head to
toe, as the edge of the 4:3 viewport swept across it, sometimes in the middle of
the wide frame. That is the **revealed band**: screen columns 0-7, which PPUMASK
clips, so the PPU never paints them. The compositor refills them from the
nametable, and a sprite standing in them is drawn only by the margin path.

The margin path carried this guard:

    if (completes && !sdb_oam_has(sx, m->y)) continue;   /* "GHOST" */

— skip a band part when OAM does not hold it. **That is the wrong question.** OAM
not holding the sprite means the machine did not emit it *this frame*, which for
this mod is the truncation it exists to undo; and the PPU could not have painted
those columns anyway, so a skipped part is a hole nothing else fills. What shows
through is the reconstructed band background: at sweep frame 618 a light-blue
block appears *inside the player's head*, and at 611 a dark vertical chunk is
missing from his body.

It flickered because `sdb_oam_has` is a live scan of a list the game rebuilds over
four frames and truncates at 64 sprites, so its answer changes frame to frame.

Removing it costs nothing at the seam: the blit already clips a band part to
`px0 + 8 - left_limit` columns, and `left_limit` is `native_x0 + SDB_WS_CLIP`, so a
part that reaches the draw paints ONLY inside the clipped band and cannot touch a
column the machine owns. The doubling the guard was written for was impossible.

    GHOST skips on a played capture:  14 -> 0
    changed pixels:  34 of 1100 sweep frames, ALL inside canvas columns 85-92

**The 129 "ghost" parts were misclassified by the very predicate that proved
unreliable.** "no OAM entry behind it" was read as "nothing is there"; the correct
reading is "the machine did not emit it this frame". Re-baselined: sweep 1200
`drawn` 33726 -> **33855** (off-edge 3951, peak 64, backstop 0 unchanged); throw
3000 104519 -> **104612** (off-edge 3237, peak 64, backstop 0 unchanged). Two
further steps followed — the band anchor and then the basis correction, current
**33885 / 104769** — and both are set out in "The `drawn` re-baseline" at the end
of this section. Read this pair as what the filter removal did, not as current.

Same lesson as the menu ghost one section down, approached from the opposite
direction: the recurring mistake is **asking live OAM whether the machine holds a
sprite**, because OAM is unreliable in exactly the way this mod exists to fix.

**What this did NOT fix, and it is the next one.** Removing the filter leaves the
seam *doubling*: a character straddling the edge of the 4:3 viewport is drawn by
two sources at once — the machine paints the half inside its own picture from
current OAM, the margin paints the band half from the captured list — and the two
are a build apart, so the halves register 1-2 px out of line and the character
reads as doubled with a jog down it. Reported as "the partial person from stock
isn't lined up with the widescreen drawing of the rest of the body". That is the
one-build staleness (plan.md 15), not a new defect, and the band holes used to sit
on top of it and hide it. Every camera step re-registers the halves, which is why
it reads as worse the more the view pans. Fixing it needs each entry compared
against the OAM snapshot from its **own build**, not live OAM — the same wrong
question as above, answered from a snapshot instead of a scan.

### The margin and the machine are on different cameras, and only sometimes

Reported from a played session as a **ball duplicated at the left seam** — half a
ball to the left of the real one on frames 885, 889, 893, 897, 900, 901 and the
other half missing on 904, all of them frames where the character holding it was
running into the edge and the camera was stepping — and, on the way back, as a
**sliver left behind at the seam** that flickered on and off at 934-935, 946-947
and 950-951 and appeared to travel with the player.

**It reproduces headlessly, and the vector that has it was already committed.**
Nothing about this needed a human to reproduce: `tas/vectors/sdb_pan.input` carries
it at **frames 624 and 625**, where the character straddling the seam is visibly
drawn twice, 7 px apart. It was missed for a long time because the audit in use
checks the margin against *itself* — `margin_track.py` reports `no anomalies` on
both those frames, correctly, because the margin's parts are evenly spaced and
consistently placed. The duplicate is between the margin and the **machine**, and
nothing in that file compares the two.

**The signature, measured.** For every object and frame, ask whether a whole
object sits a constant distance from the machine's copy of itself. Require two
parts to agree on the distance, so a coincidental match with a neighbouring
player — every player shares tiles — cannot produce one. Then tabulate that
distance (`delta = oam_x - margin_x`) against `d = $C3/$C4 - scroll`, counting
only parts the compositor actually paints (a `machine`-skipped part is never
drawn, so its disagreement is invisible by construction):

| | `d = −7` | `d = −6` | `d = 0` | `d = +6` | `d = +7` |
|---|---|---|---|---|---|
| **before** | 0 (143), **+7 (31)** | 0 (140), **+6 (25)** | **0 (790)** | 0 (136), **−6 (56)** | 0 (150), **−7 (57)** |
| **after** | **0 (69)** | **0 (58/60)** | **0 (341/342)** | **0 (50/53)** | **0 (48/51)** |

575 painted whole-object pairs on the pan vector (566 at exactly 0; the 9
stragglers sit 1-5 px out, inside a step). Before the fix the disagreement is 0
or exactly one camera step, and never anything between — which is what identifies
it as the same sprite placed on two cameras rather than as staleness, and it is
also why this was findable at all once the detector was built to ask the right
question. After it, every painted part agrees with the machine's copy.

**The fix**, which is the whole of it:

    sdb_object_delta()  ->  move this object onto the machine's columns

Before drawing an object, if two or more of its parts agree the machine holds
the same sprite a constant distance away, move the whole object there. Three
conditions, and each is load-bearing:

1. **Whole object, never per part.** A character is sixteen columns of two
   eight-wide sprites; moving one half onto the machine's column and leaving the
   other on the record collapses the eight pixels between them to one.
   `margin_track.py` reads that as a `ghost`, and it measured **22** of them on the
   sweep when this was first done per part.
2. **Only objects the machine cannot be painting.** Every part must sit outside
   the machine's columns (screen column < 8 or > 251) *before* the move. This is
   what makes it safe, and it replaced an earlier gate that required the
   disagreement to be exactly the camera step: that gate admitted a crowd
   mismatch at sweep 618 (an 8-part character straddling band and viewport,
   moved -7 onto a neighbour, jogging head against body) and refused the real
   d=0 case below. A part outside the machine's columns can never overlap
   anything the machine paints, so moving it can only fix a join or defer to
   the machine -- never double. It is the opposite polarity to `sdb_oam_has` --
   this *acts* on OAM, that one acted on its absence -- but where that one asked
   tile-and-row and matched strangers, this one matches world columns.
3. **Two parts must agree on it**, which (1) already needs. A coincidental match
   with a neighbouring player cannot hold one offset across an object's parts;
   live OAM being stale for 3-6 frames is exactly what the vote is for -- the
   sweep's 759-761 reads 3 columns out, which is no multiple of anything, and a
   lone part agreeing on it is ignored.

Matched on **world column**, never on tile: `oam_x + scroll + 4` against
`record_x + dx`, both carrying the guest's own `$84A1` OAM bias of 4. Two objects
are never at the same world column, so this names one sprite and cannot name the
wrong one -- which is the failure that killed `sdb_oam_has` and then the
`sdb_band_anchor` that briefly replaced it. The window is a camera step plus one
(`SDB_MATCH_SLOP` 12): the step itself, plus the frame of ball travel separating
a fresh margin capture from a 3-frame-stale OAM. An exact agreement (delta 0) is
a match and votes for 0 rather than abstaining, so a split object resolves
toward leaving it alone.

**What is still not established, and the fix does not depend on it:** *why* the two
sides disagree. The margin's `record_x` is read live and the record is rewritten
every frame, so the margin's world column is current; OAM answers for a build up
to six frames old. The gate does not need the answer, because it only acts where
the machine holds the sprite and the margin sits outside the machine's columns,
and every frame that is not that shape is left exactly as it was.

**Reading it off the trace.** `SDB_TRACE_CAPTURES=<from>-<to>` prints `[corr+N]`
next to an object on the `sdbw` line whenever the correction fires (and
`[corry+N]` for the row correction below), and nothing when it does not. Over the
701-frame sweep audit window that is **56 column corrections** (mostly ±6/±7, tail
+3/+4/+5) plus **3 row corrections**; over the pan window **52**, all columns.
Printing the zeroes as well fills the line with one `[corr+0]` per object per
frame, which reads as a column of data and is none: the same "a green line that
measured nothing" shape this file keeps having to undo.

**Re-baselined:** sweep 1200 `drawn` 33874 -> **33885**, throw 3000 104615 ->
**104769** (`off-edge` 3951 / 3237, peak 64, backstop 0 unchanged in both). The
increase is parts the cull-bit mask below puts back (objects the game flagged
but kept emitting) net of parts the correction moves into the machine's own
columns, where the draw site correctly skips them because the machine paints
them. Per-part outcomes over the sweep are now
**drawn 32341 / machine 6985 / oob 1405**, with no `ghost` outcome -- the
`ghost` classification was removed with the filter that invented it.

Gates, all re-run on this build: margin off vs on byte-identical over 900 frames;
mod off vs stock 0/400; the machine's own 256 columns untouched 0/600;
`margin_track.py` reports **one `cshift` on the sweep** (frame 760, corr+3,
visually verified whole) **and none on the pan vector**; the
doubling invariant unchanged at **479/900** (below). Against `HEAD` over 800 sweep
frames the picture moves on **17 frames, 3932 pixels, none of them confined to the
machine's columns** -- all of them at the band or margin boundary, which is where
the doubling was.

### The identity check knew the object by its culling bits

A whole character blinking out at the margin edge for exactly as long as the
game holds a flag: object 3 draws 8 parts, then nothing for three frames, then 8
again at identical columns -- no placement problem, the slot is simply empty.
The margin keeps `id0/id1` (record bytes 0-1 at capture) and refuses to draw a
slot that no longer matches. Byte 0 is the object's state byte `$43`, and
section 2.1's three culling gates read exactly `($43 & $70) == $20` and `& $20`
-- bits the flicker mod overrides on purpose, so the object keeps being emitted
while the game insists it is hidden. Byte 0 goes `$02` -> `$22`, the test reads
that as "a different object took the slot", and the whole character drops. That
is also why it happens with the flicker mod on and never without it: with the
mod off the object genuinely does vanish.

Measured on a played capture at frames 910-912 (and 925-926), reproduced
headlessly at 919-921 with the identical signature (56 -> 48 -> 56 parts, a drop
of exactly 8). The fix masks `$70` out of the byte-0 comparison and nothing
else: byte 1 (`$41`, which does not move with the culling state) and the
remaining bits still have to match, so a genuinely recycled slot is still
caught -- which is the reason the check exists at all. Purely additive on the
same vector: 89 more parts painted over 1000 frames, **zero** painting less, and
`off-edge` unchanged, so the capture side is untouched.

### The join the basis gate refused

A character straddling the seam with its halves 4 px apart and the camera
**still** (`scr == cam`, so no basis is involved at all): the margin draws the
band half at columns 1-3 while the machine draws the rest at 5-13. The old
basis-shape gate refused it -- 4 is not a camera step -- and the picture showed
a jog down the body. The mechanism is intra-frame, not inter-frame: the game
advances its camera partway through the frame, so sprites emitted before the
advance and captures taken after it disagree by less than a step with neither
side "stale". `corr+4` moves the band half onto the machine's columns and the
character reads whole; verified frame by frame, 716-720.

This is the case that replaced the gate rather than widening it. Widening the
shape to admit a 4 px disagreement also admits the sweep-618 crowd mismatch (a
full character moved -7 onto a neighbour, jogging head against body -- measured,
with pictures, before the widening was reverted). The reach check admits the
real one and refuses that one for a structural reason instead of a numerical
one: f718's object sits wholly outside the machine's columns, 618's straddles
them. What the audit sees of this: nothing -- `margin_track.py` compares the
margin against itself and both frames are internally consistent, which is the
standing blind spot below, now with a `cshift` outcome for the cases the
compositor acted on (exit 0, each one still wanting eyes once).

### Rows leapfrog the same way columns do

A split ball with the columns in full agreement: margin and machine both put the
ball's left half at column 4, but the margin's rows read 138/146 against the
machine's 137/145. One pixel of vertical disagreement between two copies of an
8 px sprite, blinking as the two sides update on different frames -- the row
axis of the same staleness the column correction handles, and nothing corrected
it. The conversion itself is exact (`$EC - Y16`, verified: the frames either
side agree to the pixel), so a 1 px difference is motion between the capture
and the emission, not arithmetic.

The fix votes rows the same way it votes columns -- two parts must agree the
machine's copy sits N rows away, with the vote window itself bounding N to ±2,
so a genuinely different animation cel is never touched -- and paints the
corrected row (`[corry+N]` on the trace, mirrored in the JSON twin).
`corr+9 corry-1` on the reported frame; one ball on every frame either side,
verified 783-787.

The flicker side needed the same widening for the same reason: `sdb_reconcile`
matched list entries to OAM on exact `(y, tile, attr)`, so an entry whose sprite
both moved and was re-emitted -- new row as well as new column -- never matched
and kept its stale x while the margin completed the same sprite at the live
column. Rows now match within ±2 there too: over 23820 presented-list entries,
**771 move from "no candidate at all" to unique matches with zero new
ambiguity**; at ±3 ambiguity starts (9 entries), so ±2 is the last free width.
The list-side ambiguity guard moved with it -- uniqueness is now tested against
the matched OAM slot itself rather than pairwise between entries, because with
a row window two entries a row apart can chase the same slot.

### The doubling invariant does not hold on a match

Measured while verifying the above; it qualifies a claim in this file. "Wide native
256 == flicker-only native 256, byte for byte" was established on a **menu walk**
(199 frames, 0 differing). On a full match it does not hold: **479 of 900 sweep
frames differ, and 289 of 900 on a played vector** — at HEAD, before any of this
session's work, and still **479 of 900** with the basis correction above, which is
neutral on it for the same structural reason: a corrected part moves into columns
the machine owns, and is then skipped rather than drawn.

So it is a property of quiet screens, not a general one, and the §26 measurement
should not be read as "the two paths cannot drift". What the band fix does
establish is narrower and checked: it changes pixels in canvas columns 85-92 and
nowhere else.

### The `drawn` re-baseline: one figure explained, one not

`SDB_TRACE_JSON` makes this decidable rather than a matter of opinion, because
it reports the *outcome of every part* rather than only a total. Over the
1200-frame `sdb_sweep` vector at 16:9 with the reveal on:

| outcome | count |
|---|---|
| drawn | 32341 |
| machine (the machine owns those columns) | 6985 |
| ghost | **gone — the outcome was removed with the filter that invented it** |
| clip | 0 |
| oob | 1405 |

**The sweep figure is fully explained — and the explanation was itself wrong.**
The previously documented `33855` is exactly what `drawn` was *before* the
`sdb_oam_has()` ghost filter existed: the run's own counter reported 33726, and
33726 + 129 = **33855** with no residue. That was read as a stale measurement and
the filter as a fix.

It is the other way round. **33855 was the correct figure and 33726 was the
broken one**, because the filter asks live OAM whether the machine holds a sprite
and acts on the answer. See "The revealed band had holes in it" immediately
below. With the filter removed this run's counter reported 33855 again; the band
anchor moved it to 33816, the basis correction to 33874, and the cull-bit mask
plus the row/reach corrections to the current **33885**. Every
step is in this file, and the two that went the wrong way are the ones worth
keeping.

**The throw figure is still not explained.** The previously documented `104240`
is *below* what this binary produces (104519 at the time, **104769** now) while
that vector's ghost count was only 93, so the ghost filter cannot account for it
in that direction. Every configuration axis available was ruled out:

| axis | result |
|---|---|
| aspect 16:9 / 21:9 / 32:9 | `drawn` identical (33726 at all three, at the time) |
| reveal | 32108 without — and `off-edge` 3665 ≠ the documented 3951 |
| character-flicker mod off | 33538, `off-edge` 3791 ≠ 3951 |
| vector length, `--present-every` | ruled out; `off-edge` pins both vectors to flicker-on + reveal |

`off-edge` reproducing **exactly** on both vectors (3951 and 3237, both still
current) is what makes this tractable at all: the capture side is bit-identical,
so the discrepancy is entirely in the presentation count and is not RNG
divergence. The throw figure is recorded as stale; docs/verification.md gate 5 says not to
expect it back.

Every `drawn` figure here is a `--present-every 1` figure. That flag sets the
*present* interval, so a stride above 1 skips the compositor and the counts drop
meaningfully rather than slightly (at stride 200, 167 instead of 33726). AGENTS.md
has the full note.

**Current, for the next person to re-baseline from:** sweep 1200 `drawn` **33885**,
throw 3000 **104769**, `off-edge` 3951 / 3237, peak 64, backstop 0, seam diff 2 /
0 px, `composed` 1152 / 2952. The step from 33874 / 104615 is the cull-bit mask
putting culled objects' parts back, net of the row/reach corrections moving
parts into the machine's columns (correct skipping, as before). Every
`drawn` figure here is a `--present-every 1` figure.

### Recording a playthrough: `--record-input`, and why it is not optional

`CycHostExtras` has an `input` callback — "final NES controller bytes, after host
mapping and before latching". Both host loops call it immediately before
`cyc_session_frame_begin()` (`cyc_sdl.c:1470`, `cyc_host.c:1602`), so `s_frame`
there *is* the index of the frame about to run, which is exactly what
`input_tick()` matches steps against. `--record-input FILE` therefore writes the
plain `--input` schedule format, not a new one, and `tools/play_record.sh` wraps
it with the trace and the screenshots.

This is not a convenience. Two hand-written vectors had already failed here for
reasons nobody could have guessed by reading the code — the court input window
opens at frame 594 and a margin boundary artifact needs the camera to pan the
whole width before it shows anything — and **neither is expressible as a
schedule someone typed**. The seventh bug above was found by a played session and
had survived the sweep vector, the pan vector, the idle vector and the throw
stress vector.

Two windowed runs of one schedule are byte-identical to each other (same recorded
vector, same trace), which is what makes a played session reproducible.

### Three bugs in the instrumentation, all found by using it

1. **The `sdbw` trace line had no newline before `sdbm`**, so the per-sprite
   entries were glued onto the summary line and `margin_track.py`'s regex matched
   nothing — it reported `no sdbw lines in that log` on exactly the runs where
   you turn the trace on to run it. Fixed by printing the line closer first.
2. **…which then hit the mirror image of the same fault.** The commit that fixed
   (1) also added the `oam-band:` line, and that block ends with its own `\n` — so
   the closer, moved above the entries, ended up *below* that block and printed
   on a line of its own. The regex wants `… n=NN` at the end of the `sdbw` line,
   so **0 of 701** lines matched and the audit was inoperable: a healthy run
   reported "no sdbw lines in that log". Measured 2026-10-13 while running the
   §26 gates, which is the third time this class has cost an audit. The closer
   now prints *before* the `oam-band:` block; the order of the two blocks is the
   entire fix.
3. **`margin_track.py`'s `part` check only fires for wholly off-screen objects.**
   An object straddling the band at column 5, holding 2 parts instead of 8,
   passes clean. That is how the seventh bug survived an audit that was otherwise
   green.

Two of the three produced a **clean-looking pass over zero examined frames**,
which is the failure mode worth naming: an instrument that cannot fire is
indistinguishable from an instrument reporting nothing wrong. Check that a gate
*ran* — `margin_track.py` should print a per-object table — before believing it.

**The structural answer to that class, added afterwards: `SDB_TRACE_JSON`.**
Both of the above are parsing and ordering faults in a hand-formatted trace, not
places where a reader looked in the wrong place — and a missing newline took out
the whole audit on exactly the runs you enabled it for. So the mod now emits one
JSON object per line, two kinds: `f` at frame begin (the flicker counters plus
**every live OAM entry for that frame**) and `m` at composite (each margin part
with the branch the draw site took for it — `drawn` / `machine` / `ghost` /
`clip` / `oob`; a recycled record as `"stale": n` with no parts, because the
draw site skips that object before any placement decision exists). Read with
`tools/widescreen/json_trace.py`. `json.loads` per line cannot care where a
closer was printed.

Its `flicker` command is the instrument **plan item 14** has been waiting on:
live OAM against the mod's published list in the same frame, which is the whole
question that bug turns on. Verified inert — with the variable unset, the human
trace and every presented PNG are byte-identical to a run with it set
(1937 trace lines, 661 frames, 0 differing).

### Open, shelved: Bean Ball loses sprites while running across the full map

Found by the owner playing, not by a vector. Game mode **"bean ball"** lets you
run across the entire map; widescreen's margins and the flicker mod both work in
that mode in general, but **running from one end of the screen to the other**
makes sprites disappear one at a time until a single player sprite is left, cut
in half. `overflow 0`, `backstop 0` — not §2.1's runaway list — and the
background is perfect (`1183 composed, 1 pillarboxed, seam diff 2 px`), so the
compositor is not involved. The mod replaces the machine's sprites with its own
captured list, so a short list is missing sprites.

**Not attributed.** Whether the game emits fewer sprites or the mod drops them is
unknown, and the two need opposite fixes. See **plan.md item 14**, which carries
the owner's frame-by-frame description, the measured per-frame list decay, the
next measurement, and how to get a fresh capture.

### What this does not fix

- **Vertical culling is untouched, deliberately.** A sprite culled for being
  above or below the viewport is not captured: the camera scrolls horizontally
  only, so an off-screen row is off-screen for good and there is no vertical
  margin to put it in.
- **Only the two culled emitters.** The damage-number pair (`$966D`) and the
  block copier (`$A36C`) have no position accumulator and no such cull; they
  are HUD-ish and never strayed off-screen in any measured frame.
- **Past the stadium's end there is nothing.** §25's limit stands, and it is now
  enforced rather than accepted: the world's own bounds are **`[40,480)`**, which is
  the game's camera window (`$C3/$C4` clamped at `$E6AB` to `[40,224]`) plus the
  256-column viewport — not the 512-pixel address space, and not the court's drawn
  extent of `[32, 480)`, which is a different quantity that happens to be 8 columns
  wider at one end. A margin sprite wholly outside the bound is not drawn while one
  straddling it is clipped at it. The earlier note here that "the sprite is drawn
  where the game put it, which may be over black" described the same bound applied to
  nothing; see §25 for the measurement, the two captures that decided it, and the
  gate.
- **The 8-per-scanline limit is still not modelled** in the margin (nor in the
  flicker mod — research §2 open item 11).
- **A margin sprite's part set is the last list's, not this frame's.** The game
  rebuilds a list over two frames and leaves OAM alone for three to six more, and
  the margin follows that cadence by construction — it re-places from the record
  every frame but re-reads tiles only when the object is emitted. That is the same
  staleness the machine has, and it is why the audit's `part` check tolerates a
  partial set while an object is on-screen.

---

## 27. Sprite judder: the game's own cadence (RESOLVED 2026-10-13)

**The judder is the game updating its camera and its sprite OAM two frames
apart. MesenCE reproduces it exactly. Nothing to fix, and specifically not in
this engine's PPU model.** Reproduce in one command with `tools/tas/judder.py`;
the measurement is below and the script is kept so nobody re-chases it.

### The metric, and why it needs no picture correlation

While the camera pans, the player walks left one 6–7 px step and the camera
walks right one 6–7 px step. If the game does both on the *same* frame they
cancel and the player is glued to the court. If they are `N` frames apart the
player detaches from the floor for `N` frames and snaps back — which is exactly
what is seen.

So for the player sprite (OAM y=143, tile `$20`):

```
world_x(frame) = OAM X + $C3/$C4
```

`world_x` sits on a base value and blips by one step for `N` frames. Both
quantities are in artefacts each side *already* writes — the cycle log carries
RAM and OAM, MesenCE dumps `.ram.bin` and `.oam.bin` per frame at
`SHOT_STRIDE` 1 — so this needs no picture analysis and no new emulator probe.

An earlier attempt compared consecutive frames by column-SAD and locked onto
the flat regions of the court, reporting shifts that contradicted the `scr`
trace. **Do not measure this by correlating pictures.**

### Measured

| | camera steps at | sprite steps at | N | world_x base | blips |
|---|---|---|---|---|---|
| cycle backend | 601, 608, 615, 622 | 603, 610, 617, 624 | **2, 2, 2, 2** | 207 | 15 / 34 |
| MesenCE 2.2.1 | 603, 610, 617 | 605, 612 | **2, 2** | 207 | 6 / 20 |

Same N, same base, same blip shape. A second, independent emulator does the
same thing, so the two-frame offset is the game's cadence.

The two sides log on different events (cycle via `--frame-log-at mesen`, MesenCE
via `endFrame`), so absolute frame numbers are offset by a constant — **N is a
difference of frames and compares directly; the frame numbers do not.**

### What it means for this project

Nothing to fix upstream, and nothing to fix in a mod. A presentation mod
cannot reach it: the judder is in the machine's own 256-column picture, which
the compositor's contract is to reproduce faithfully, and smoothing it would
break the 0-pixel gate from §25/§26.

### Three things that had to be untangled first

**The harness was not logging scroll at all.** This section previously claimed
*"`mesen_tas.lua` already logs scroll and OAM per frame in
`mesen_state.jsonl`"*. It does not: five of its state columns have been `null`
since it was written, because the state keys are namespaced (`ppu.xScroll`,
not `ScrollX`) and the script hardcoded the bare names — the exact thing
research §16 warns about. Fixed in `7cfa35a`.

**`ppu.xScroll` is not the court's scroll.** With the key fixed it populates,
and it reads 0–7 through the whole pan while the game's `$C3/$C4` goes
128→134→147→154. So it is some PPU-internal value and is **not** comparable to
`cyc_render_line_scroll_x`. Reading it as the scroll would have produced a
confidently wrong answer. The metric above sidesteps the question by using the
game's own camera variable, which both sides dump in RAM.

**The two sides are not in the same game for the whole run.** Cameras agree at
frame 600 (134 on both) and have diverged by 650 (cycle 75, MesenCE 115). That
is the known RNG divergence (AGENTS.md), and it is why the window above is
597–618 rather than the whole pan. A comparison that ran to the end of the pan
would have been comparing two different games.

### What it looks like

While the camera is moving, a player does not slide smoothly across the court.
He holds still for several frames, then jumps several pixels — and the jump is
not the same size as the court's, so he visibly detaches from the floor he is
standing on and snaps back. It is most obvious with a **still** camera
elsewhere in the frame to compare against, and on a **flat** stretch of court
where the background has little horizontal detail to hide it.

### Reproducing it

`tas/vectors/sdb_bar.input`. Measured timings on this ROM, all of which had to
be found rather than guessed, and each of which silently swallows input aimed
before it:

| frame | what |
|---|---|
| **412** | the court appears — camera 128 shows up, the display records start populating at 421 |
| **594** | the input window opens. Direction presses before this are **dropped**: pulsing LEFT from frame 380 leaves the camera at 128 until 594, when it starts stepping 128, 121, 115, 108, 102, 95, 89 … |
| **617** | a single left tap starts a run |

```bash
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" --frames 700 \
  --input tas/vectors/sdb_bar.input --ram-init zeros \
  --shot-every 1 --screenshot tmp/jud/s_
# frames 614-619, native 256 columns, side by side
```

It needs **no mods at all** — this is the stock picture. That is the first thing
to establish, because the obvious suspects (the flicker mod restoring sprites,
the widescreen compositor re-placing margin sprites) are all absent here.

The original `X + scroll` table that first recorded the symptom is kept in git
history; it used `cyc_render_line_scroll_x(160)` for the scroll, and the
attribution above supersedes it only in its *conclusion*, not its observation —
the 200↔207 alternation is exactly what `world_x` shows.

### What is ruled out

- **A mid-frame scroll split.** `cyc_render_line_scroll_x` at rows 60, 120, 160,
  200 and 239 is **identical on every frame checked** (597-625). So this is not
  the game writing `$2005` part-way down the screen and the screen tearing at
  the write point.
- **A deliberate OAM snapshot in the renderer.** `cyc_render_sprites`
  (`cyc_render.c:126`) reads `ppu.oam` live, so there is no frame-boundary buffer
  that could be a frame stale.
- **Fine scroll.** The scroll never takes a value between its 6-7 px steps at all
  (128 → 134 at frame 598 → 141 at 605 → 147 at 612 → 154 at 619), so the game is
  scrolling coarsely — there is no sub-pixel motion being dropped.

### Related, and *not* the same thing

§2's character flicker is sprites being **dropped**; this is sprites being drawn
at a position two frames behind the floor. Both come from the same underlying
cadence — the game rebuilds a list over two frames and then leaves OAM alone —
but they are different symptoms, different measurements, and a fix for one says
nothing about the other. §2's fix is opt-in because it changes the guest; this
one cannot be changed by a mod at all.
---

## 28. The camera anchor: the court is 440 columns and the panning buys nothing

*2026-10-15. `widescreen`'s `camera = locked` option, `tools/widescreen/anchor_gate.py`.*

### The claim that started it

The margin bound from §25 (`60b94e7`) is not only a stopping rule for the
reconstruction. It is also a statement about the *game*: the camera is clamped to
`[$28, $E0]` = `[40, 224]` and the viewport is 256 wide, so the world the machine
can ever display is `[40, 480)` — **440 columns** — and the game's own viewport
slides 184 columns of it.

That makes "show the whole court and stop panning" answerable from two immediate
operands, with no per-level detection and no measurement of the art. Which is
what §25's first attempt got wrong: the end wall's appearance is not a fact
about the game's limits, but the clamp is.

### Why it is worth doing, stated correctly

The first framing — "show more of the court" — is **false at both wide
aspects**, and it is worth recording because it was the framing that produced the
overscan and margin-sprite work.

The canvas shows world `[camera - pad, camera + 256 + pad)` with
`pad = (width - 256) / 2`:

| canvas | pad | court (440) fits? | with the measured camera range |
|---|---|---|---|
| 426 (16:9) | 85 | no, 14 short | which end is missing depends on where the ball is |
| 560 (21:9) | 152 | yes, for camera ≥ 72 | measured range **102..180** — always |
| 854 (32:9) | 299 | yes, for every camera the clamp allows | always |

Measured on the sweep vector's match (frames 422-760), the camera spans
**102..180**. So at 21:9 and 32:9 the entire court is **already on screen at
every camera position play reaches**, today, with no mod at all.

The panning therefore adds motion and no information, and it competes with the
one thing being tracked. The feature is a *camera policy*, not a wider view: the
canvas becomes a fixed window on the court and the game pans behind it.

### The rule

```
s = (SDB_WS_LO + SDB_WS_HI - width) / 2      /* centre the court's own window */
if (s > court) s = court;                    /* native column 0 on the canvas */
if (s < court - (width - 256)) s = court - (width - 256);
x0_court = court - s;                        /* x0_held = native_x0           */
```

`s` is a function of the **width alone**, recomputed per presented frame, so
`fit` re-evaluates it on a window resize. The two clamps exist only to keep the
machine's own 256 columns on the canvas; the first bites during the level intro,
where `$DBBB` initialises the camera to 0.

Measured anchors, and they are the formula evaluated:

| canvas | `anchor` (world column at canvas column 0) | court at canvas columns |
|---|---|---|
| 560 | **-20** | 60..500 — centred, 60 columns of backdrop each side |
| 854 | **-167** | 207..647 |

### The held band, and why the offset is per row

This game splits its scroll mid-frame. Rows 0-47 hold scroll 0 and carry the
skyline and the scoreboard; rows 48-239 scroll with the camera:

```
sdbc 601 scr=134 cam=134 sxs=0,0,0 band=48-239
```

(`sxs` samples rows 0, 46 and 47; measured on the sweep vector mid-pan.)

So anchoring the whole canvas on the court **slides the HUD 6-7 px every time
the camera steps** — a new artefact, introduced by the thing meant to remove
one. The held rows are not world content: the game pins them in screen space,
which is why `native_x0` has always been the right place for them. Hence two
offsets, and the band is decided per row by measurement
(`cyc_render_line_scroll_x(y) == s_ws_court`), never by hardcoding 48.

**This is about the BACKGROUND and only the background.** It was read as settling
the sprite layer's column too, which it does not, and the cost was the
court-camera step below. Two offsets for the background are right because the
background really is two windows. A sprite is not windowed at all.

No margin sprite has been observed in the held band — 3333 parts over 81
captured frames of a pan, rows 102..217 — so this only decides background rows
and the native block's placement. It is per row anyway so that a row's scroll
and its offset are always read together and cannot disagree, which is the
"basis split" §26 records as a character drawn at a sixteenth of his width.

**CORRECTION (2026-10-19), and it is only about the background.** Two offsets
for the *background* is right and still is. Two offsets for the *sprite layer*
was wrong, and it is what put the 84-column step in the court camera — see "The
sprite layer gets ONE origin" below. The argument above ("anchoring the whole
canvas on the court slides the HUD") is true and still true, and it is a
statement about `native_x0` versus `s_ws_x0_court` for rows 0-47. It says
nothing about which column a *sprite* belongs in, and reading it as if it did is
what produced the jump. A sprite is not windowed: the game subtracts the camera
from its X and stores a screen column, so it belongs to the court's world on
every row.

### `cyc_render_set_native_origin` is what this was for

`cyc_render.h`: *"Called by a compositor that placed the native picture somewhere
other than the native_x0 it was given (a camera anchored at an area's edge)."*
Nothing in the tree used it. The flicker mod's wide path reads it
(`cyc_render_native_origin`) to place its own sprite list, so declaring it is
what keeps the two sprite sources together when the block is not centred.

### What is measured

All on the sweep vector, `--ram-init zeros`, `--present-out --present-every 1`
(the compositor only runs on a presented frame; a stride above 1 skips it and
every count below is meaningless).

| claim | 32:9 | 21:9 |
|---|---|---|
| distinct anchor values over 339 frames | **1** (`-167`) | **1** (`-20`) |
| frames with the court off its own picture | 0 | 0 |
| machine's own 256 columns vs the same stock frame, at each run's own anchor | **339/339 identical** | **339/339 identical** |

And over 1800 frames of `sdb_throw` at 21:9 — team-select, roster, innings,
level transitions: **1752 anchored frames, one anchor value, 0 frames with the
court off canvas, seam diff 0 px, margin backstop 0, peak 63.**

**Follow mode changed nothing of its own**: 701 of 701 presented frames
byte-identical to the pre-change build, and every counter (`composed 652,
pillarboxed 1, diff 1, off-edge 1458, drawn 9372, peak 48`). That is why `locked`
defaults off and why the option exists rather than the behaviour replacing it.
(Follow mode *does* differ from the pre-change build now — see the reveal fix
below, which is a deliberate behaviour change and not the anchor's.)

**The `drawn` and `off-edge` baselines do NOT move with the camera.** Locked and
following read **12507** and **1795** — to the byte, at both aspects, with
`peak 59, backstop 0` — which is the right answer and was not the prediction:
both counters count sprites outside the *machine's* run, and the run is defined
relative to the block, which the anchor moves but does not resize. Every earlier
statement that the anchor would re-baseline these was wrong.

(The 12507/1795 figures include the reveal, which is now on by default — see
below. With `SDB_OVERSCAN=0` they read 9372 and 1458 at 700 frames.)

### Four things this cost, recorded because they are reusable

1. **The anchor record belongs to presented file `f-1`, not `f`.** The presented
   index runs one ahead of the trace's frame counter (AGENTS.md). Pairing them
   the wrong way round reports **26 failures, every one of them a
   camera-stepping frame**, and each looks exactly like a 7-pixel placement bug.
   It is only visible when the scroll *changes*, because on every other frame a
   one-frame offset compares two identical pictures. Scanning the canvas for the
   block's real position settles it: file 596's block is where anchor **597**
   says it is. This one nearly became a "the camera is misregistered by a camera
   step" conclusion.
2. **Do not compare one run's pixels to another's.** The obvious form of claim 2
   — locked canvas == follow canvas translated — is true and was measured
   directly (0 of 76,970 court pixels differ at the predicted shift at frame
   605, ~40% at every other shift), but as a *gate* it is not well posed: it
   needs both runs' presented indices to agree and they do not reliably. The
   form that works asks each run the same question of the *same stock frame*
   using *its own* recorded anchor, which has no alignment assumption at all.
3. **The shift is per band, not per canvas.** Comparing all 240 rows at the
   court's shift reports ~910 differing pixels on a healthy run, every one a
   held-band pixel read four columns off.
4. **A probe window is not a fix for an index ambiguity.** The gate's first
   version probed ±4 and reported placement errors that were not there — the
   kind of error a reader believes. `tools/widescreen/anchor_gate.py` says so at
   the constant.

### A pre-existing asymmetry found on the way, and FIXED

`--widescreen` on the command line never enabled the clipped-column reveal:
`sdb_ws_set_overscan` was called from `sdb_ws_enable` (the mod activation path)
and **not** from the `--widescreen` option handler in `sdb_option`. So a bare
`--widescreen 21:9` presented an 8-column black gutter at the block edge — the
exact artefact widescreen exists to remove, and the reason `overscan` was folded
into this feature at all — while the same feature through the launcher revealed
it. docs/verification.md's documented gate command uses `--widescreen`, so its "no black
gutter" expectation was being measured with the reveal **off**.

Fixed, and the obvious one-line fix was the wrong shape twice:

1. **Stamping the reveal from the `--widescreen` handler** makes the two flags
   order-dependent: `--overscan 0 --widescreen 21:9` would reveal and
   `--widescreen 21:9 --overscan 0` would not. `--overscan` is a bare flag and
   cannot carry a default of its own, so the default has to be *asked for*
   rather than pushed.
2. **Putting the `SDB_OVERSCAN` read in the activation plugin** regresses the
   documented A/B on the CLI path, because the plugin does not run there:
   measured **280 of 701 frames differing** between `SDB_OVERSCAN=0 --widescreen
   21:9` and the same with `--mods-root`. Same class of bug as the one being
   fixed — two paths to one feature answering differently.

So the reveal now has **one** resolver, `sdb_ws_reveal_ask`, consulted by
`sdb_ws_apply`: an explicit `--overscan`, then `SDB_OVERSCAN`, then widescreen's
own default of revealing. Stock width resolves to 0 (no compositor owns those
columns). Five measurements, 700 frames of the sweep at 21:9:

| comparison | frames differing |
|---|---|
| CLI vs the launcher path (**the bug**) | **0 of 701** |
| `SDB_OVERSCAN=0`, CLI vs launcher (the regression) | **0 of 701** |
| reveal default vs `SDB_OVERSCAN=0` (the A/B must still bite) | 280 of 701 |
| `--overscan --widescreen` vs `--widescreen --overscan` | **0 of 701** |
| `SDB_OVERSCAN=0` vs explicit `--overscan` (must differ) | 280 of 701 |

Every one of those is a *comparison*, not a single file, which is the point:
three of the five are 0 and two are non-zero, so the instrument distinguishes
"the paths agree" from "the switch still works". The camera lock was re-gated
after the change, at both aspects, with `--reveal`: still 339/339.

### What is NOT established

- **How it looks in play.** Every measurement here is scripted. AGENTS.md's
  standing rule — a played session is the only way to find the band bugs —
  applies with full force, because a locked camera turns the margin from "where
  the camera happens to be looking" into "where the players are, all the time".
  Every one of §26's eleven margin bugs gets a larger audience.
- **Bean Ball.** Its world is not the 512-px stadium, and the margin is already
  black there. Whether the anchor helps, does nothing, or exposes something new
  is unmeasured. It needs a window (`SDB_CAMERA` / the option), not a headless
  replay — see plan item 14.

### Two bugs PLAY found and a scripted run never could

Both were found by playing it, in one session, and both are the anchor's. They
are recorded here because the first is the more interesting lesson: **the anchor
was never only the compositor's business.**

**1. The health bars and player names slid left and right with the camera.** Not
the whole picture — the court sat still, which is the point — but rows 0-47, the
skyline band, drifted 6-7 px per camera step.

Measured, not inferred: at sweep frame 649, where the court's band sits 48 columns
from the held band's slot, the flicker-mod-on run's rows 0-48 are the
flicker-mod-off run's rows 0-48 shifted **exactly +48**, with the court band
aligning at 0. The compositor places the machine's picture at *two* offsets, and
`sdb_present` — the flicker mod's own presentation path, which runs earlier in
the file and had no idea — stamped all 240 rows at the single
`cyc_render_native_origin` returns. So every sprite redraw dragged the HUD with
it.

It took a played session to find because **every scripted check in this project
runs with the flicker mod off**, and with it off the wide path returns the
compositor's canvas untouched: `redraw` is false and `sdb_present` copies
straight through. 701/701 byte-identical frames, two clean aspect gates, and a
339/339 block comparison — none of them touch the code that was broken. The
combination is the bug, and no single-mod gate can see it.

**2. Every menu rendered 132 columns left of centre.** A title screen or a menu
is not world content: nothing tells the PPU to scroll, so `cyc_render_line_scroll_x`
reads 0, the anchor still engaged, and the block went to canvas column 20 where
the engine had centred it at 152. Measured across frames 12-140 — every one of
them `scroll 0, x0 20, xh 152`.

The court's window does not describe a menu, and the game's own clamp is the
test: `[SDB_WS_CAM_MIN, SDB_WS_CAM_MAX]` is `[40, 224]`, the camera cannot leave
it during play, so "is this a court frame?" is answered for free and costs
nothing where it matters. It also catches the locked intro camera that `$DBBB`
sets to 0 for ~204 frames at the start of a course — which the bound's own comment
had already called "a cosmetic cost for a locked intro camera, and the right way
round" without noticing the picture itself was 132 columns off.

**A third path, caught by reasoning rather than by playing**, and it would have
been worse than either: when the compositor *declines* a frame (no background
capture, or a seam-check failure) the host pillarboxes at the **centred** column,
and the anchor state was still saying `x0_court`. `sdb_present` would have
stamped the flicker redraw a camera step from where the host drew the picture —
on exactly the frame-0 and scene-change frames a player notices. Every `return 0`
in `sdb_ws_composite` now calls `sdb_ws_deanchor()` first.

**What the gate says now.** `anchor_gate.py` reads a per-frame `here` flag from
the anchor JSON and treats the two regimes separately: frames the anchor engaged
on must share one anchor, and frames it declined must have `x0 == xh` — which is
the menu fix, stated as a check. A run that examined menus and reported several
anchor values would not be movement, and the gate no longer reports it as such.
Follow mode has exactly one `(x0, xh)` pair per aspect (`152/152`, `299/299`),
which is the proof that the per-row helper is a no-op there and stock is
untouched.

### The sprite layer gets ONE origin — the 84-column step, RESOLVED

Reported from play, 2026-10-19, on a court-cam capture (`tools/play_record.sh`,
locked, 16:9): a thrown ball **jumped** across the top of the picture as it
crossed row 48, then jumped back. Not torn — whole, and moving 2 px a frame the
rest of the time. Frames 524 → 525 stepped **−76**, and 556 → 557 stepped
**+92**.

**The measurement that identifies it.** The ball's canvas column over 516–566,
against what the game's own cadence says it should be (2 px a frame, 8 every
four, the same cadence §27 attributes to the game and MesenCE reproduces):

```
516..524   216 224 224 224 224 232 232 232 232      +8 every four frames
525        156                                      ← −76, then +8 every four again
529..556   164 172 180 188 196 204 212 212 ...      unbroken
557        304                                      ← +92, then +8 every four again
```

−76 is −84 + 8 and +92 is +84 + 8. **84 is `s_ws_x0_court - s_ws_x0_held`** =
169 − 85 — the gap between the court's anchored column and the centred one that
rows 0–47 use. The ball is crossing the band's edge and being placed from two
different canvas columns.

**Why per row is right for the background and wrong for sprites.** These are
different kinds of thing, and conflating them is the whole bug:

- The **background** really is two windows. This game splits its scroll
  mid-frame: rows 0–47 hold scroll 0 and carry the roster, rows 48–239 hold the
  camera. Each window's columns have to go where that window's content is, so
  the per-row offset is correct.
- The **sprite layer** is one window. The machine has one OAM, one 256-wide
  buffer, one canvas column per sprite. The game subtracts the camera from its X
  and stores a plain screen column (`$823E/$8246: SEC / SBC $C3 / SBC $C4`), so a
  sprite belongs to the court's world *whatever row it lands on*.

Placing that one layer at two canvas columns is the artefact. `sdb_ws_sprite_origin()`
now returns `s_ws_x0_court` for every entry. Unconditional, and therefore safe by
construction rather than by measurement: on a declined frame and in follow mode
`s_ws_x0_court == s_ws_x0_held == native_x0`, which is exactly what
`sdb_ws_row_x0(y)` returned for every row.

**The cost, and the measurement that defused it.** One origin means a sprite above
row 48 sits 84 columns from the roster behind it. The first measurement of that
was alarming: on the sweep vector, a high ball lands on roster ink on **68 of 68**
such frames. But the same measurement on the **stock** 4:3 picture — no mods,
follow mode, same vector — is also **68 of 68**. The ball genuinely flies over the
roster in this game; it is a high throw over the crowd and the game draws it
there itself. What one origin changes is *which* 85 columns of roster it covers,
not whether it covers any. The displacement is **stable, not a slide**: measured
at exactly 85 over 68 consecutive frames, because the game's own X is already
camera-relative and the camera's contribution cancels.

**Three rejected alternatives, all measured** (sweep vector, 16:9, locked,
1000 frames, flicker mod on):

| rule | torn | jumps | what it costs |
|---|---|---|---|
| per entry (original) | 16 / 95 | — | object cut in half, 84 columns apart |
| per object | 0 | 2 / 50 | whole, but steps 84 on the frame the majority band flips |
| **one sprite origin** | **0** | **0** | a high sprite is 85 columns from the roster — which stock does too |
| one origin for the background too | 0 | 0 | the roster **slides**: 16 distinct left edges over 401 frames, 2–4 px steps, and its left edge leaves the canvas |

The last one is the instructive one. `s_ws_x0_court` is `s_ws_court - s`, and
`s_ws_court` *is the camera*, so anchoring the background on the court moves the
roster with the camera — the objection §28's "why the offset is per row" records,
and it is correct. It is only about the background.

A fifth variant was derived and **not** shipped: put the held band at the *world*
origin (`-s`, a constant, so the roster does not slide) and the sprite layer at
the court's. It needs the compositor to clip the native-block copy, which
**segfaults** today — `sdb_ws_anchor_frame`'s clamps exist precisely to keep that
block on the canvas, so a negative origin violates the invariant they maintain.
At 16:9 it would also clip 29 columns off the roster's left edge.

**Gate.** Replayed through a window from the capture's own vector
(`SDB_VECTOR=… tools/play_record.sh`), 702 frames, all three mods, 262 scanlines —
the window because a headless replay of a recorded vector is a different machine
from frame 4 (§ Known Issues):

- ball's canvas column, 516–566: **2 teleports before, 0 after**
- sweep, locked, 1000 frames: **3 court teleports before, 0 after** (`f598 +93`,
  `f630 +77`, `f830 +84` — all three the 84±8 signature; the low-frame hits at
  f15–346 are before the court exists at 412)
- **follow mode byte-identical**, 701 of 701 presented frames at 16:9
- `widescreen:` seam diff **0 px**, 1 pillarbox of 969; `margin sprites:` 41641
  drawn, peak 70, backstop 0
- `bounds_gate.py` (follow mode, the configuration its docstring documents):
  **0 frames carry ink past the bounds**

### The anchor itself moved — the court camera's real bug, RESOLVED

Reported from play, 2026-10-19, on a court-cam capture (`tools/play_record.sh`,
locked, 16:9): **the entire picture jerks left when the ball is thrown left**,
and back when it returns. Frames 622 → 623. It also happens in ball cam, "a
little bit, only slightly" — which is the clue, because ball cam's picture is
*supposed* to move with the camera.

**Measured, and it was two bugs stacked.**

*The anchor, not the camera.* `s_ws_anchor` is the world column canvas column 0
shows, so if it moves the whole picture moves. It is supposed to be a function of
the width and nothing else. It was not — **four distinct values over 681 frames**:

```
f=591  scroll=45   anchor  47 ->  45    -2
f=595  scroll=40   anchor  45 ->  40    -5
f=623  scroll=32   anchor  40 -> -53   -93   <- the visible one
f=655  scroll=40   anchor -53 ->  40   +93
```

One line did it:

```c
int s = (SDB_WS_LO + SDB_WS_HI - width) / 2;
if (s > s_ws_court) s = s_ws_court;      /* <-- inherits the camera */
```

With the left clamp engaged, `s == s_ws_court`, and then
`s_ws_x0_court = s_ws_court - s` is identically **zero** — the block is pinned to
canvas column 0 whatever the camera does, for as long as the camera is left of
centre. The camera moving 40 → 32 slides the world's content 8 columns under a
fixed block. The step is the camera's; the 93 is the clamp letting go.

*The decline.* At f623 the anchor is stood down entirely (`here=0`), because
`scroll=32` fails the "is this a court frame" test `scroll < 40`. Standing down
re-centres the picture, which is a 93-column jump by itself.

**`[40, 224]` is where the camera RESTS, not where it can reach.** The game's own
clamp, `$A6AB`:

```
A6AB: A9 00  LDA #$00  / STA $C2
A6AF: A9 28  LDA #$28  / CMP $61  / BCC $A6B9    ; $61 < 40 -> SKIP the store
A6B5:              STA $61                        ; else $61 = 40
A6B9: A9 E0  LDA #$E0  / CMP $61  / BCS $A6C1    ; $61 >= 224 -> skip
A6BF:              STA $61                        ; else $61 = 224
A6C1: A5 61  LDA $61   / STA $C3
```

It clamps the **target** `$61`, and it is **one-sided**: `BCC` skips the store
when `$61` is already below 40, so `$C3` receives a lower value verbatim. The
camera really does go left of 40 — it holds `$C3 = 32` for 32 frames (f621..f652)
on exactly the throw the player noticed. Measured range over 3457 in-match
samples (this session plus four vectors): **`$C3` spans [32, 216]**, not the
nominal [40, 224].

**The fix, in three parts.**

1. The anchor is computed from the **width and the measured camera range**, never
   from this frame's camera, and clamped **once**:
   `s_lo = CAM_HI_SEEN - (width-256)`, `s_hi = CAM_LO_SEEN`.
2. The court-frame test tolerates `SDB_WS_CAM_SLACK` (8) on the left. The test's
   real job is still to catch title screens, menus and the `$DBBB` intro camera,
   all of which sit at scroll 0 — far outside.
3. **Three consumers are clipped**, because a still anchor cannot always keep all
   256 columns on canvas. At 16:9 the canvas holds 170 columns and the camera
   spans 184, so 14 columns of the block hang off an edge at the far end of a pan
   *whichever anchor is chosen*. The old code avoided that by moving the anchor —
   which is the bug. So the overhang is accepted and clipped: the seam check, the
   `memcpy` that stamps the machine's own picture back, and (by inspection) the
   owner map. The `memcpy` is the one that matters — unclipped, it writes 22
   pixels past the end of the buffer on the last row.

**The interval is EMPTY at 16:9, and that is a fact about the level.** The court's
440 columns do not fit a 426-wide canvas at every camera position. The clamps
resolve it by order (`s_lo` then `s_hi`, so `s_hi` wins), which keeps the block's
LEFT edge on canvas at every camera and lets it hang off the right. The columns
that hang off are margin, already reconstructed from the nametable and bounded by
`sdb_ws_in_bounds`; measured, the presented frame's right edge is continuous
content to the last column, no seam and no black band.

**Gate.** Four vectors × three aspects, locked, flicker mod on:

| | anchor | mid-match moves | x0 range | pillarboxed |
|---|---|---|---|---|
| sweep / pan / idle, 16:9 | one value (32) | **0** | 8..192 | **1** (was 65) |
| throw, 16:9 | one value (32) | **0** | 8..192 | **1** (was 101) |
| sweep / pan, 21:9 | one value (−20) | **0** | 60..244 | 1 |
| sweep / pan, 32:9 | one value (−167) | **0** | 207..391 | 1 |

Seam diff 0 px everywhere (2 px on `sdb_throw`, its normal value). Follow mode
**byte-identical**, 701/701 on both `sdb_sweep` and `sdb_pan`. On the reported
capture the whole-picture shift is **zero on every frame of 400–699**; the
`f622 → f623` case is 0 columns where it was −8.

**Ball cam is not affected, and was never broken.** Over f560..699 the picture
moves on 6 frames, by 5–8 columns each, and every one is the game's own camera
easing `65 → 58 → 52 → 45 → 40 → 32` — the 6–7 px staircase of §27, which ball cam
is *supposed* to follow. The player was right that it happens there too and right
that it is much smaller: in follow mode the picture moves by the camera's step and
nothing else.

**Three traps here, each of which produced a wrong answer first:**

- **Reading the clamp as a bound.** `$A6AF` looks like "the camera is clamped to
  [40,224]" and the note in the source said "during play the camera cannot leave
  it". The `BCC` says otherwise: it never *raises* a low target. Every other
  number in this section came from reading the bytes.
- **Making the clamps symmetric.** The two constraints (block's left edge on,
  block's right edge on) are not symmetric, because the block can only be off one
  end at a time and the seam check reads `out + y*width + row_x0 + x` — a
  negative `row_x0` indexes before the row. Choosing the *nearer* end of an empty
  interval gave `x0 = −22` and **1192 px of seam diff with 33 pillarboxed frames**,
  which is worse than the bug. Clamp order matters and is not a style choice.
- **Using the nominal range instead of the measured one.** `CAM_MAX` is 224 but the
  camera has never been observed past 216, and at 16:9 — where the interval is
  already empty — every column admitted at one end is stolen at the other. The 8
  phantom columns pushed the block 10 columns off canvas on 16 of 1085 sweep
  frames, a hard vertical seam at f=267.

**`bounds_gate.py` still cannot be run under `--camera locked`** and was not: it
derives world columns from the presented scroll, which is exactly what the anchor
changes. It reports ~9400 px on **769 of 769** frames on the pre-fix build too, so
its locked-mode failure is pre-existing and not a regression. Run it in follow
mode, which is where its docstring puts it: 0 frames carry ink past the bounds.

**`margin_track.py` is unchanged by this, verified as a control rather than
assumed.** Its 1252 `gone` and 46 `shift` on `sdb_sweep` at locked 16:9 are
**identical to the digit** before and after — the same pre-existing figures the
anchor gate has always reported. Its `gone` test reads the record's native column
and compares it against where it thinks the block is, so the block moving is
exactly the sort of thing it could get wrong; it did not, because the margin's
own placement moves with the anchor. Worth re-running rather than reasoning
about: the numbers being *equal* is the evidence, not the numbers being zero.

### The 8-column band: it belongs to the block, and it must be bounded like the margin

Found in the same capture, and it is a different defect from the anchor. It took
**four** wrong repairs to fix, and each one is recorded because the way it failed
is the way the next one looked reasonable.

#### What the band is

The machine leaves **its own native columns 0–7** black, because this game clears
PPUMASK bit 1 and the PPU therefore never paints background there. Those eight
columns are *the block's*, and the block sits at canvas `row_x0`, so they land at
canvas `row_x0 .. row_x0+7`. Under `camera = locked` `row_x0` is
`scroll - anchor` — measured 8 at scroll 40, 0 at scroll 32 at 16:9 — **so the
band travels with the camera.**

The reveal is what refills them. Its job is the same at both camera positions:
keep the court's left edge (world 40) at canvas 8.

#### Wrong repair 1 — anchor the band to the canvas

That is what the code already did (`first = s_ws_reveal ? SDB_WS_CLIP : 0`, a
native offset, which is canvas columns only while `row_x0 == 0`). Measured
replay-against-replay on a court-cam capture with the ball thrown left: the art
count in columns 0–7 flipped between 739 and 0 on every camera crossing, and a
sprite standing in those eight columns was swallowed while the band read wrong.

#### Wrong repair 2 — guard it on `rx0`

```c
if (rx0 >= SDB_WS_CLIP) return 0;      /* "the hidden columns are off-canvas" */
```

Correct under a locked camera, wrong under a follow one — where `rx0` is
`native_x0` = 85 at 16:9, i.e. *the block is centred*. The guard cannot tell
"slid clear" from "centred". Measured: **650 of 701** follow frames changed.

#### Wrong repair 3 — turn the reveal off under `camera = locked`

Reading the two "meanings" as a contradiction between the cameras. The flicker
went to **0 transitions** and the ball came back — and it introduced a worse
artefact: with no skip, the machine's PPUMASK backdrop went back into those eight
columns and the band became **a hard 8-column black bar sweeping left and right
as you play**, because it sits at `row_x0` and `row_x0` moves. Reported from
play immediately.

#### Wrong repair 4 — block-anchored, but width decided by `rx0`

`return rx0 < 0 ? SDB_WS_CLIP : rx0;` skips nothing at `rx0 == 0`, so at the
camera's leftmost position the band's own eight columns were stamped with the
machine's backdrop again — **1912 black of 1912** on every frame the camera sat
at 32.

**The band is always `SDB_WS_CLIP` wide.** `rx0` does not change its width; it only
changes how much of it survives when the block hangs off the left:

```c
int skip = rx0 >= 0 ? SDB_WS_CLIP : rx0 + SDB_WS_CLIP;
return skip < 0 ? 0 : skip;
```

#### And the real second half: the band is not "the native 256"

With the skip right, columns 0–7 still flipped once per camera step — 1167 black
at `row_x0 == 0`, 1912 at `row_x0 == 8`. One transition instead of many is still
a transition.

The cause is the bounds test. `sdb_ws_composite` deliberately skips
`sdb_ws_in_bounds()` for anything inside the native 256, because those columns are
the machine's own picture and bounding them would report a reconstruction failure
against the end wall (§25). **The band is ours, not the machine's**, and it was
inheriting that exemption:

- `row_x0 == 8` → columns 0–7 are `off` −8..−1, the **margin** path → bounds
  test → world 32–39 is outside `[40,480)` → black.
- `row_x0 == 0` → columns 0–7 are `off` 0..7, the **block** path → exemption →
  `sdb_ws_pixel(32..39)` → **745 nametable pixels outside the court**.

Same eight world columns, two different answers, decided by where the block
happened to be sitting. The exemption now covers the band explicitly:

```c
if ((off < 0 || off >= 256 || (off >= 0 && off < keep)) && !sdb_ws_in_bounds(wx))
```

#### Result

Canvas columns 0–7 are world 32–39 at **every** camera position, and world 32–39
is outside the court, so they are black — which is also what the PPU painted.
Black count in those eight columns, court-cam 16:9, frames 600–699:

| | distinct values | transitions |
|---|---|---|
| before | 1167 / 1912, flipping per camera step | many |
| after | **1912 only** | **0** |

The court's left edge sits at canvas 8 in every frame of a played step, and the
revealed band now carries the court whenever the camera is inside its range.

**Follow mode is byte-identical**: 701/701 frames on `sdb_sweep`, `sdb_pan` and
`sdb_throw`, zero columns touched, against the committed baseline. Anchor still
one value with zero mid-match moves at all three aspects on two vectors.
`bounds_gate` in its documented domain: 0 frames past the bounds. `margin_track`
on the locked sweep: **1252 gone / 46 shift**, identical to the pre-change figures.
Seam diff 0, one pillarbox.

#### Two instruments that gave wrong answers here, both mine

- **A whole-image diff.** `976 differing pixels` between f617 and f622 reads as
  negligible and is not: 742 of them are in eight columns. Per-column first,
  whole-image last.
- **A windowed capture diffed against a headless replay.** The capture is 239 rows
  and the replay is 240, so every row is off by one and the diff is meaningless —
  docs/known-issues.md says these runs are different machines, and here it showed up as 21958
  differing pixels with columns 0–7 identical. Any A/B on a capture has to be
  replay-against-replay.

#### What this does not fix

- **The ball's missing half.** Independently verified and unrelated: the game's
  own OAM carries only 2 of the ball's 4 tiles from f618 (`$C5`,`$C7`, both at
  the same X, attr `$83`), recovering at f646 and halving again at f654. It
  reproduces with the flicker mod off and widescreen out of the picture entirely,
  and it is not the sprite budget (`$0617` peaks at 176 of 256 with 44 emitters).
- **The HUD still slides** if the background is anchored on the court — that is
  the rejected alternative above, and a different question from this one.
- **Bean Ball** is unmeasured under this mode. Its world is not the 440-wide
  court, and both the anchor's interval and `sdb_ws_in_bounds` are built from
  that width, so both may be wrong for it.

#### Two traps in this measurement, both of which produced a wrong answer first

- **`--camera locked` does not beat `state.toml`.** `build-cycle/mods/state.toml`
  carries `camera = "locked"` under `[feature.values]`, and the launcher applies
  it. A "follow mode" run without editing the catalog ran *locked*, and the gate
  passed for the wrong reason. Derive a catalog per run, as every other gate here
  does.
- **`bounds_gate.py` does not support `--camera locked`.** It derives world
  columns from the presented scroll, which is exactly what the anchor changes. It
  reports ~9400 px of violation on every frame on the pre-change build too — an
  identical failure, so not a regression, but a gate being run outside its domain.

**Camera lock is an option, not a separate package.** The manifest format has no
feature dependency — features are independently enabled (`MOD_PACKAGES.md`). A
separate `camera-lock` feature would be enabled on its own and do nothing at stock
width, which is verbatim the "feature looks like it did nothing" failure this
project already paid for twice (with overscan and margin-sprites). The same
reasoning kept margin sprites inside `widescreen` rather than as their own toggle:
a margin with no players in it is not a wider game (§26).



## 29. The margin seam: a character drawn in part at the handover

Reported from play, 2026-10-16, on the locked-camera 21:9 capture
(a court-cam capture made with `tools/play_record.sh`): a player at the right edge
of the court is whole, then
missing the top of his head, then whole again, with no input pressed. "Parts of
his body start disappearing since that appears to be the border." A second
player, rightmost in green, from frame 836. The margin-left and margin-right
edges both do it, and the shimmer sweeps across characters as the camera moves.

### What it is not

Three plausible readings were measured and discarded before the cause was found,
and each is a shape this project has paid for before.

**It is not the capture losing parts.** The per-object part count *appears* to
decay — object 3 goes 8, then 4, then 2 — and `sdbb`/`sdbv`/`sdbp` exist because
that decay was the first thing to look at. But `$8483` fires **eight times per
list, every list**, `$02` counting 8 to 1 on frames 800, 804, 808, 812, 816 and
820 without exception. The game culls nothing. The decay is the *handover*: the
margin keeps only what the machine cannot paint (`lost = x < 4 || x > 255`), so
each part transfers from margin to machine as the camera pans, and 8 to 4 to 2 is
a character walking into the viewport, working as designed.

**It is not the boundary detection.** `sdbb` shows exactly one bump per sprite
list, every four frames, `cur=04 < prev=F8/FC`. No spurious boundaries.

**It is not the flicker mod.** The same replay with `remove-character-flicker`
disabled gives `obj 3: 780-807:8  808-811:4  812-880:2` — byte-identical. The
cursor pin is not involved.

### The PPU rule, and a correction

The PPU **clips** sprite pixels past column 255. Nothing wraps. The rule is
`visible = max(0, 256 - X)`, and **X=248 is fully visible** — clipping begins at
249. Confirmed in Mesen (`Core/PPU.cpp:736`, `spriteX + i + 1 < 257`), Mesen2,
Nestopia (`NstPpu.cpp:2015`), FCEUX (`ppu.cpp:2271`, `rasterpos >= x &&
rasterpos < x + 8`), Nintendulator (`PPU.cpp:818`, `Clockticks < 256`), and at
circuit level in `emu-russia/breaks`: the sprite FIFO's down-counter has no
carry path.

The "X ≥ 252 is not displayed" folklore traces to one compressed sentence on the
NESdev PPU_OAM page — "*X-scroll values of $F9-FF results in **parts** of the
sprite to be past the right edge of the screen, thus invisible*". Note it starts
at $F9, not $FC, and says "invisible" while describing a partial effect. The
practical disproof is that games deliberately draw a column of black sprites
across the rightmost 8 columns to mask it, which would be pointless if those
columns could not be drawn.

### The seam, precisely

The game's cull (`$8488` X16 < 4, `$8494` high byte set) admits accumulator
4..255, i.e. **OAM X 0..251**. So the machine's own sprites, drawn into a
256-wide buffer, lose their tail: a sprite starting at OAM X 249, 250 or 251
loses 7, 6 or 5 columns. On stock that is the right edge of the screen and
invisible. **On a wide canvas that column sits in the middle of the court.**

Measured at frame 809, from live OAM (object 3, the reported player):

| band | machine's sprite | paints native | margin's part | paints native | gap |
|---|---|---|---|---|---|
| row 144 | tile 8D @ x=246 | 246–253 | sx 254 | 254–261 | none |
| row 152 | tile 86 @ x=250 | 250–**255** | sx 258 | 258–265 | **256, 257** |
| row 160 | tile 8F @ x=249 | 249–**255** | sx 257 | 257–264 | **256** |
| row 168 | tile 30 @ x=251 | 251–**255** | sx 259 | 259–266 | **256, 257, 258** |

The game holds only the character's **left** halves in OAM and culls the right
ones, so the margin supplies the right. The machine's half stops where the buffer
ends; the margin's starts beyond it; one to three columns × eight rows in
between are painted by nobody. That gap walks down the body as the parts hand
over, and it sweeps across the court as the camera pans. **That is the shimmer.**

### Why three correct fixes did nothing

`sdb_present` replaces the native columns with `s_picture` — a sprite-free
background plus the flicker mod's whole captured list — **after**
`cyc_render_present` has already run the compositor and painted the margin into
the same buffer. Everything the compositor drew inside the native 256 is
therefore discarded. That is correct for its contract ("the native 256 win") and
fatal for a margin part that has to reach them.

So the seam could not be fixed in the compositor at all, and three attempts there
were each measured to be **0 differing pixels over 890 frames**:

- `right_band` from `rx0+256` to `rx0+252` — the machine's columns end at sx 251
  and the two differ by the 4-column OAM bias. Arithmetically exact, inert.
- An ownership map built by walking **OAM**. Also inert: `cyc_render_sprites`
  takes a `CycSpritePlaceFn` `place` callback and the flicker mod moves sprites
  onto their published list's positions, so OAM says where a sprite *is*, not
  where it was *painted*.
- The same map rebuilt from the machine's **rendered frame**. Inert for the
  reason above.

The shape is `mstan/SuperMarioBrosNESRecomp`'s — same engine, same width table
(426/560/854) — whose `docs/WIDESCREEN.md` gives the reason: "Managed enemies
are drawn as complete sprites across both old screen edges; their corresponding
native OAM slots are suppressed for presentation. **This avoids joining half a
host sprite to SMB's column-clipped native sprite.**" Here the native slot
cannot be suppressed — gate 2 wants the native block to stay the machine's — so
the host sprite is drawn *over* it instead, and only into columns the machine
left as background.

### The fix

`sdb_ws_build_owner(native)` marks each native pixel the machine actually filled,
by comparing the rendered frame against the background capture. `sdb_ws_margin_pass()`
then draws margin parts that **straddle the right edge** of the native block,
after the stamp.

Scoping it to the right seam is earned. Letting it repaint every part that merely
touched the block cost object 0 its head at frame 817 (ink 149 → 67 over rows
103–133) by painting the margin's copy over the machine's at a column the
reconcile had shifted, and `margin_track` went from 9 anomalies to 10. The left
seam is left entirely alone: columns 0–7 are the revealed band, which the
compositor owns by construction (`completes`).

A genuine pre-existing bug fell out: `sdb_margin_blit`'s behind-background
priority test used `(width - 256) / 2` — the *centred* native origin — which is
only correct when the compositor could not anchor. With the camera locked it must
be `rx0`. Same class as the anchor split, one function further down.

### Measured

890-frame windowed replay of the recorded vector, 21:9, camera locked:

| | before | after |
|---|---|---|
| object 3's head, frames 805–820 | 9 wrong | **2 wrong** |
| frames 809–811, 813–816 | flickering | **clean** |
| left-margin player, f=817 ink | 149 | **149** |
| object 0 region, f=813 | — | **0 differing px** |
| `margin_track` anomalies | 9 | 10 (the extra is trace-only, 0 px) |
| gate 2, native columns | 1242 px / 54 frames | **1242 px / 54 frames** |
| gate 8, mod-off = no catalog | — | **0 frames, 0 px** |

61 frames and 2299 pixels change against the baseline, ~98.6% of them inside the
native block. The guest is untouched: the margin hooks write no RAM and the pass
writes only the presentation canvas.

### What is still open

**Frames 808 and 812**, both `cam != scr`. Two approaches were tried and both
measured *worse* than leaving them:

- **Capture filter asking the draw site's question** — `csx = x + lag - 4`,
  `lost = csx < 0 || csx > 251`. Fixes 808 and 812, and costs a left-margin
  player 82 of 149 ink pixels at frame 817. The loss occurs on lag-zero frames as
  well as lagged ones, so it is the *timing* of the read and not the lag term:
  `cyc_render_line_scroll_x` is read mid-frame while the emitter runs, and the
  value the draw site uses is the one latched for the frame being presented.
- **Widening the capture** by one camera step (the delta takes 0, 4, 6, 7) and
  letting the draw site discard. 12 wrong frames against this build's 2, and it
  breaks 805–807, which are otherwise clean. Capturing more is **not** safe: the
  margin's copy of a part and the machine's sit a column apart after the
  reconcile, so the ownership test reads those columns as unowned and the margin
  paints a ghost.

### The cause of 808 and 812, found, and why the obvious fix is not shippable

Both frames have the same cause, and it is neither of the two above. The JSON
mirror settles it in one dump. At **trace frame 808** object 3 holds only its
four **right** halves (`sx` 261, 265, 264, 266) while the machine holds neither
half — and `sdbb` says why, on the line above:

```
sdbb f=808 boundary: obj 3 drops 8 parts (build 191 -> 192)
```

`$0617` restarting a list **wipes the object's captured parts**, and the game
rebuilds its list over *two* frames. At the boundary the object has been emitted
in the list that ended and not yet in the one starting. The four left halves were
wiped, and they were not re-captured because they sit **inside** the machine's
columns and so do not pass the capture filter — while the machine's own list was
not yet carrying them either. Neither side drew them.

**Leaving the boundary lazy and expiring parts on a TTL fixes it completely.**
Stamping each part with the frame it was last emitted in, not clearing the slot
on a build bump, and dropping parts not re-emitted within eight frames:

| | committed | lazy boundary |
|---|---|---|
| object 3's head, frames 805–820 | 2 wrong | **0 wrong** |
| `backstop` (per-object part limit) | 22 | **0** |
| `margin_track` | 9 | 9 |

The backstop falls because a slot is no longer emptied and refilled at every
boundary. Eight frames is measured, not chosen: the game leaves OAM alone for
three to six frames between builds, so anything older is not coming.

**And it is still not shippable, because of ghosts.** With the boundary lazy, a
part that stops being emitted survives alongside its replacement, and
`find-or-append` keys on an exact `(dx, row)` while the game's part offset moves
with the camera. The same logical part is re-emitted a pixel or two away each
build and **both** are kept — 125+ `ghost`s on object 8 alone, "two parts on row
160 at columns 289 and 290". That is the documented failure of keeping stale
parts, and it is worse than the two frames it buys.

So a part must be identified by its **row, within one pixel**. That is not the
band anchor §26 removed — that matched on *tile*, which every player shares, and
reported thousands of false hits; this matches on the row and reaches one pixel,
which cannot cross to a neighbour's part (parts of one character are eight apart).
Together the two are clean:

| | committed | lazy + row-tolerant |
|---|---|---|
| object 3's head, 805–820 | 2 wrong | **0 wrong** |
| `margin_track` | 9 (9 `shift`) | 10, **no ghosts** |
| `backstop` | 22 | **0** |
| gate 2, native columns | 1242 px / 54 frames | **1242 px / 54 frames** |
| left-margin player, f=817 ink | 149 | **152** |
| f=813 object 0 region | 0 px | **0 px** |

Every widescreen gate passes. **Gate 8 does not**: with the catalog all off the
new build puts **331 pixels on the stock 256 frame across 42 frames**, against a
reference it must equal. That is not a margin artefact and it is not explained:

- guest state is **byte-identical** over the same 890 frames (`--frame-log`,
  `cmp`), so it is not drift;
- `sdb_ws_margin_pass` is **never called** at stock width (instrumented, and the
  engine does not reach the compositor at 256), and its three consumers are the
  pass, `sdb_json_frame` (trace-only) and `sdb_ws_composite` (not called);
- adding the `long f` field alone, with no logic change, measures **0 px**, so it
  is not struct layout.

What is left is the hook path itself, and unexplained is left as unexplained. The
change was reverted rather than shipped: two frames are not worth a gate that
cannot be accounted for.

### A gate-8 trap worth more than the fix

Measuring that failure took five runs, and the first three were measuring the
wrong thing. **`[feature.values]` are applied whether or not the feature is
`enabled`.** A hand-written all-off `state.toml` carrying `aspect = "fit"` and
`camera = "locked"` still runs a **locked-camera, widescreen-configured** game —
`SDB_TRACE` confirms `camera locked` and the `sdbws` probe shows `s_ws_lock=1`,
`s_ws_aspect=4` with every feature `enabled = false`.

That is the same file docs/known-issues.md already warns about from the other side (values
attached to the wrong feature are silently dropped). Both halves are needed: the
wrong attachment drops the value, and a *correct* attachment applies it even
though the feature is off. **An all-off catalog must have `aspect = "stock"` and
`camera = "follow"` to be stock at all.** With that corrected, the committed
build measures 0 px against no-catalog, which is gate 8 properly established;
without it, the comparison is between two equally non-stock runs and passes
vacuously.

One thing found along the way is worth recording even though it did not ship:
`sdb_ws_margin_pass`'s only guard is `s_margin_on`, and the `--margin-sprites`
option **defaults on**, so it is 1 even with every feature off. Its correct gate
is the canvas width (`cw <= 256`) — no margin, no seam. Today that is unreachable
rather than harmless: the pass sits behind an early return in `sdb_present` that
the stock-width path takes first, so it is never called at 256. But the guard is
one refactor away from mattering, and nothing else in the function would stop it.

**Also open and predating this:** `backstop 22` on the reported capture — object 0
hitting the 24-part limit at frame 253, a gate-6 violation. The lazy boundary
above clears it, but that change is not shippable for the gate-8 reason.

### A conflict on the record

`mstan/SuperMarioBrosNESRecomp` measures the opposite of research.md §27 on the
scroll basis: "Reading the already-advanced game camera produced a one-frame
offset at the two joins while scrolling; the captured scroll removes that seam.
Measured: the old camera produced 143 misaligned frames; the captured-scroll
version produced none." §27 here measures captured scroll ≈75% correct on
camera-stepping frames against `$C3/$C4` ≈33%. They measure background alignment
at the join and this project measures sprite-object agreement, so they need not
contradict — but it is live, and the capture-filter attempt above is the one that
would have forced the choice.

**Mod toggles run a full activation pass.** Every toggle in the in-game menu
(`mod_set` → `provider_commit` → `s_host.mods_changed` →
`cyc_session_mods_reapply` → `nes_mod_runtime_activate_plugins`) runs all reset
callbacks, then all committed plugins. Toggling the upscaler therefore re-runs
`sdb_ws_disable`/`sdb_ws_enable`, and anything a reset callback destroys is
destroyed by a feature nobody touched — the margin's captured parts went 71 over
11 objects → 0 for four frames → 28 → 59 while the game was paused. Fixed by
recording the frame the store was switched off at and keeping it when no guest
frame has run since (`s_frame - s_margin_off_frame <= 1`), forgetting it
otherwise. Measured on `tas/vectors/sdb_sweep.input`: pre-fix f550 0 parts,
fixed f550 32 parts; `drawn` 23019 → 23099 (+80), every other counter identical.

## 30. Why the seam fix cannot ship: the follow-camera doubling

§29 ends with frames 808 and 812 open, their cause found, and a fix that works.
This section is why that fix does not ship. **It trades two frames for a player
drawn at twenty-four positions**, and it only showed up when someone played it
with the camera following.

### What it looked like

Reported from play, 2026-10-16, on a follow-camera capture made with
`tools/play_record.sh`:
player 1 running left is doubled. Not a gap this time — the seam artefact is
gone — a ghost silhouette down the player's left side and a hole in the torso.

Frame 958, cropped and differenced against the committed build, candidate on the
right: **808 differing pixels**, the magenta falling along the left edge and legs
of the body and pooling at the waist. The committed build at the same frame is a
single clean player. So it is not an older regression; the seam fix causes it.

### The cause, and it is not placement

Object 11 is player 1 (`id=01/00`). Its captured part count, per frame:

| | f950 | f954 | f956 | f958 | f962 |
|---|---|---|---|---|---|
| committed | 9 | 8 | 8 | 8 | 9 |
| the §29 fix | 17 | 17 | **24** | **24** | **24** |

Twenty-four is `SDB_MARGIN_PARTS`, the per-object cap, and the capture's
`backstop` fires 3 times — so parts are being *refused*, not just mis-placed.

The mechanism is the part identity, which is `(dx, row)`:

```
f=954   row 158: col -59  row 159: col -60      <- 1 px apart, correct
f=956   row 158: col -59  row 158: col -59      <- impossible: same row
        row 156: col -59  row 158: col -59
f=958   row 156: col -67  row 158: col -67      <- identical column AND tile
```

A **running** player's animation moves the ROW between builds. The replacement
therefore cannot match the part it replaces, appends instead, and the old row-part
survives the eight-frame expiry. The object accumulates until it is pinned at the
cap. `dupes.py` names each one: `obj 11 col -67: row 156/158 tiles 01/01` — the
same sprite at two rows.

### Both knobs are column thresholds, and row drift is not a column drift

`SDB_PART_TTL` and `SDB_PART_NEAR` were each tuned until they worked, and each
works only while the object is still:

| | locked capture | follow capture |
|---|---|---|
| stacked parts, committed | 367 | 37 |
| stacked parts, §29 fix | **3114** | **1668** |

The `NEAR = 7` derivation in §29 is **sound and its scope is narrow**: every
same-row pair the game emits is exactly 8 apart (15717 pairs, one histogram
bucket), so a 7-column window reaches every stale copy and cannot reach a
distinct part. That is a true statement about *column* spacing, measured on a
capture whose objects were largely stationary. Nothing in it bounds the ROW axis,
and for a moving player that is the axis that drifts. **A correct measurement
carried one step too far is the failure, not a wrong constant** — the 1-pixel
version and the 7-pixel version both "worked" and both ship the same bug at a
different magnitude.

So there is no threshold that has both. The lazy boundary is the wrong mechanism
for the seam and cannot be rescued by tuning it.

### Four instruments that were wrong, and one that was not

Every one of these passed on a build that was visibly broken, which is the whole
point of listing them.

1. **`margin_track.py`'s `ghost`** fires only for parts *within one pixel* on a
   row. The locked-mode doubling sat 2–7 px away and was called clean.
2. **`dupes.py`, first version**, widened that to 8 but kept the *same-row*
   restriction, so it reported **0 drifting on the build that doubles here** — the
   artefact is the mirror image, same column and different rows. It now checks
   both shapes and fails the broken build on both.
3. **Part-count gates** were green throughout (`backstop 0` on the locked
   capture, peak and drawn all plausible). Only the per-object count against the
   game's own 8 exposed it.
4. **A recorded-vector replay** said candidate and committed were **byte-identical
   in follow mode — 0 frames, 0 pixels** over 1263 frames. The played capture of
   the same configuration differs on **267 frames / 243912 px**. This is the
   windowed/headless divergence of §29's close, and it is worse than that note
   implies: it is not that a replay is *nearly* faithful, it is that it is
   confidently wrong about the exact thing under test. **Analyse a capture where
   it was made, and do not use a replay to decide whether a margin change is
   safe.**
5. The one instrument that did work: **the per-object part count against the
   game's own**. Eight is a character. Twenty-four is a slot that filled up.

### A host detail worth one line

`NESRECOMP_NO_LAUNCHER=1` skips the launcher, which is what applies
`[feature.values]` — so `aspect` and `camera` must be passed as CLI flags. A
`state.toml` saying `camera = "follow"` was silently ignored and the trace
reported `camera locked`, which is a wasted run if you believe the file.

### Two implementations, both measured, neither shippable

The premise above was then tested rather than assumed, and it holds. An
`SDB_PROBE_FRAME` / `SDB_PROBE_ROWS` dump of the ownership map for native
columns 240-255 reads, at the two frames that matter:

```
f=808 row 152 cols 240..255: ................   free everywhere, rows 144-176
f=809 row 152 cols 240..255: ............####  cols 252-255
f=809 row 160 cols 240..255: .........#######  cols 249-255
f=809 row 165 cols 240..255: ..............##  cols 254-255
```

At 808 the machine has painted **nothing**, so nobody is drawing the player. At
809 it owns the character — and every `#` run terminates at column 255, which is
§29's PPU clip rule visible directly in the machine's own output. Ownership flips
on exactly the frame the handover completes, so it is the discriminator the
design needed.

So two full implementations were built and measured. Neither ships, and they
trade places almost exactly:

| | locked: obj 3 head 805–820 | f=817 ink | f=813 | backstop | gate 2 | follow: drifting | follow: stacked |
|---|---|---|---|---|---|---|---|
| committed | 2 bad | 149 | 0 px | 22 | 54 fr / 1242 px | 0 | 37 |
| **v1**, grace = one build | **0 bad** | **152** | 222 px | **0** | 54 fr / 1242 px | **6 FAIL** | 439 |
| **v2**, no grace | 1 bad | 330 | 320 px | 2 | 54 fr / 1242 px | **0** | **46** |

v1 — carry the previous build, retire anything not refreshed that the machine
has not taken over — is the better build on the locked capture on every axis,
and fails the follow one with six drifting clusters. v2 is the same code with the
carry removed, and it is the reverse: follow is spotless, locked picks up 34
`ghost`s and 812 comes back.

Both were reverted. `src/` is at the committed build.

Two rules came out of writing them and are worth keeping whatever happens next:

- **THE CLIP BAND IS NOT AN ANSWER TO "IS THIS OWED".** `sdb_ws_build_owner`
  writes `o[x] = (x < SDB_WS_CLIP || n[x] == b[x]) ? 0xFF : 0`, so columns 0-7
  are marked free *unconditionally* — PPUMASK clips them and the machine can
  never paint them. Testing them therefore says every band part is owed on every
  frame, and a retained band part never retires. Measured with the clip included:
  f=817's left-margin player goes 149 → 244 ink pixels and f=813 picks up 295, all
  of it stale copies the retirement step could not reach. A part is owed only
  where the machine **could** have painted and did not. Correcting this took v1's
  f=817 from 244 back to 152 and is the single reason its numbers are good.
- **RETIREMENT MUST BE DRIVEN BY THE OBJECT'S OWN CAPTURES.** The game's display
  list does not contain most off-screen objects (§26), so retiring on age rather
  than on the object's activity empties precisely the margin sprites this feature
  exists to draw. An object the game has dropped from the list is never captured,
  never reaches the retirement step, and keeps its parts — which is what stops the
  margin blinking.

### What the symmetry means, and why this stopped

v1 and v2 differ in one bit: whether the previous build's parts are carried. They
trade places almost exactly, which is the useful result. It says the remaining
question is not a threshold, a window or a grace period — "this part is still
owed" and "this part is superseded" are simply not separable by **age**, by
**column**, by **row**, or by the **ownership map** as it stands. Every attempt so
far has picked one of those axes and moved the trade rather than removing it.

Something outside the capture has to disambiguate them, and no candidate is
recorded here. The honest position is that frames 808 and 812 remain open, that
four attempts have each fixed one case and broken the other, and that the committed
build is correct on both captures — locked and follow — as measured.

## 31. `$4D`: identify a part by the game's own index, not by its position

§30 ended with a stopping reason — four attempts, each moving the trade rather
than removing it, because "still owed" and "superseded" were not separable by age,
column, row or the ownership map. The discriminator turned out to have been in the
capture callback the whole time, unread.

### What a part's identity should never have been

Every previous version keyed a margin part on its **position**: `(dx, row)`, with
`dx` the offset from the object's record anchor. That is arithmetic we perform, and
it is not an identity:

- the offset **drifts**, because the record anchor and the emitter sample different
  frames — measured, one running player's part offset going from −59 to −67 across
  four frames;
- a running player's animation moves the part's **row** every build, so a
  re-emission never matched the part it was replacing and both survived, until the
  object was pinned at `SDB_MARGIN_PARTS` with `backstop` firing (research §30).

So the same logical part was re-appended beside itself on every build, and no
threshold could tell the two copies apart because they were separated by however
far the object had moved.

### `$4D` is the index, and it is stable

`$8483: INC $4D` walks an object's sprite descriptors, and `$4D` runs 0..7 for a
character, once per list, in order. Measured at frame 808 on object 3:

```
$4D=0 x=250  $4D=1 x=258  $4D=2 x=254  $4D=3 x=262
$4D=4 x=253  $4D=5 x=261  $4D=6 x=255  $4D=7 x=263
```

The game's cull is `X in [4,255]`, so **`$4D` 1, 3, 5 and 7 are the margin's and
0, 2, 4 and 6 are the machine's** — which is exactly the handover this feature
exists to complete, visible in the game's own numbering. And `$4D` is stable across
movement, animation and camera, which is what `(dx, row)` was not.

**Not at the solo emitters.** `$4D` does not index at `$8302`; it holds a constant
across them (measured `$4D=8` across a run of them), so keying on it there puts
every solo sprite of an object in one slot. The strip walk keys on `$4D`; the solo
emitters keep `(dx, row)` and keep the boundary wipe. This is checked before use,
not after.

### Three things that had to change with it

**Take the game's fresh geometry on every emission, including the ones it does not
cull.** The first version of the claiming branch kept only the claim and discarded
the position, so a carried part stayed stale in **both** its column and its row and
every question asked of it was asked in the wrong place. Measured at f=813, a
player drawn as a 131 px sliver. The game hands us the sprite's position on every
emission; we were storing it only for the culled ones, which is precisely when it
does not matter.

**A list boundary is not the same thing as a part having gone.** Boundary now
retires only the parts that have no stable identity, and retirement moved to a
prune that asks a per-pixel question (§31.4).

**`SDB_MARGIN_PARTS` 24 → 40.** Parts are carried rather than wiped, so two lists of
a 16-sprite object have to fit.

### Retirement: the machine must own ALL of a part

A part stops being re-emitted for two reasons — its row changed (superseded), or it
crossed inside the machine's viewport and stopped passing the game's cull (still
owed) — and the rule that separates them is that **the machine owns a part only if
it owns every column of it**. Three columns are never owned, and getting any of
them wrong retires parts that are still owed:

| column | why the machine cannot own it | cost of getting it wrong |
|---|---|---|
| `0..7` | PPUMASK clips them; `sdb_ws_build_owner` marks them free unconditionally | f=817: a left-margin character lost two body rows across two frames — object 1's parts at `c=4` (spanning 4–11) were retired because the machine painted 8–11, taking its band columns 4–7 with it |
| `256+` | the machine's buffer ends at 255 | f=712 and f=716: object 3 lost the parts at `c=257` and `c=256`, which cover exactly 256–265, and a right-margin character lost its pixels on both |
| any in-block column the machine left as background | the ownership map's whole job | — |

Measured on the played captures, after the correction:

| | committed | this build |
|---|---|---|
| right seam, object 3, frames 805–820 | 2 bad | **0 bad** |
| right margin, object 3 at f=712 (played session) | 5 parts | **8 parts** |
| left margin, object 1 at f=816→817 (played session) | 2 parts lost | **0 lost** |
| `peak` / `backstop` | 76 / 22 | **48 / 0** |
| gate 1, guest state | — | byte-identical |
| gate 2, native columns | 54 fr / 1242 px | unchanged |
| `dupes.py`, follow capture | 0 drifting / 12 rigid / 37 stacked | **0 / 0 / 16** |
| `dupes.py`, locked capture | 0 / 12 / 367 | **0 / 0 / 355** |

The A/B is on a **played** capture and the same vector replayed both ways, not on
two played sessions, no fix versus fix, gives **620 → 0 px at f=712**
and **256 → 0 at f=716**. A played capture is the only trustworthy instrument here
(research §30), and re-deriving the fix against it rather than asking for another
session was the right call.

### The left and right are not mirrors

Worth writing down because it cost an afternoon's wrong turn. The right seam needs
a pass because the machine's 256-wide buffer **clips** a sprite at 255 and the
columns it loses are ones it *had*. The left looks like a mirror and is not:
PPUMASK clips screen columns 0–7, so the machine delivers **none** of them, and the
compositor's `completes` path is already their renderer. So there was nothing to
port, and the left-straddle extension written on the assumption that there was
painted columns the machine already owns — a 1-pixel reconcile offset leaving a
pale edge beside the machine's copy. The game's cull boundary is tighter than the
PPU's clip on the left and looser on the right, and that asymmetry is the whole
reason the two sides behave differently.

### Still open, and both are named

**Gate 8 fails at 690 px** and no fix today moved it (committed 0, `$4D` identity
342, all-column retirement 690). The direction is known: the differing pixels are
all at **column 9, rows 101–221, frames 813–820 and 836+**, and the colour goes
`(84,40,0)` sprite-brown → `(120,10,0)` court-red, so this build **erases** a
sprite the committed build draws. That is `sdb_present` stamping `s_picture` without
it — the character-flicker mod's captured list, a different code path from anything
the margin work touched. It is probably not the same root cause as the margin work
and wants its own look.

**The left band half-width.** The margin holds **four** parts per character at
frames 719–720 and **eight** at 721 — the band half of a character is not being
supplied until the frame it stops straddling. It reads as a doubled sprite because
the two halves become separately visible at 721. Same shape as the right bug, one
boundary over, and untouched.

**Also closed from §26:** the menu ghost (plan.md 16) — see "The menu ghost" at
the head of that section. Fixed by standing the presentation down when the game's
OAM page is entirely hidden, in both the flicker list and the margin.

## 32. Cheats: the `.cht` engine, the team's memory layout, and four refuted ways to win a stage

The request was a cheat for "instant win, so I can reach the next stage for
testing". What came out is a working libretro `.cht` engine (its own section
below), a map of the game's team state, and a negative result about the win that
is worth more than a cheat would have been.

### The engine, and why `.cht`

The cycle backend had no cheat support of any kind. `cyc_mod_peek()` reads
*without* intercepting and `hw_code_watch` sees stores only, so a substitution on
a value the CPU reads was inexpressible — which is the whole of what a Game Genie
code is. That needed the engine's ROM read substitution (`patches/008` here, now
upstream PR #69).

`.cht` is RetroArch's format and is the one worth implementing: a file that works
in a NES libretro core works here, so **libretro-database's 13 codes for this ROM
load unchanged**, which makes the database a source of codes rather than just ours.

All four spellings implemented and verified — `AAAA:VV`, `AAAA?CC:VV`, 8-hex
Pro Action Replay, and 6/8-character Game Genie. Measured: the freeze lands
exactly (`$058B = $FF`, `$0019 = $8F` at frame 900, 110 downstream bytes differing
because the guest then computes something different), the conditional fires only
while its compare holds, the PAR form resolves, and the Game Genie code for
`$8048 = $FF` is **byte-identical over 300 frames** to the raw `8048:FF` spelling.

**The folded-read path, and a bug that was ours and not the engine's.** A ROM
read reaches the bus two ways: `hw_bus_read()` for a byte the recompiler left
computed at run time, and `hw_read_rom()` for one it folded to a constant. Over
this ROM's generated code that is **1405 `cpu_read()` against 3327
`cpu_read_rom()`** — 70% of PRG reads are folded — so a substitution hooked on
the bus read alone is blind to most of the ROM *and still looks like it worked*.
Both sites need the hook, and the folded one needs one more thing: the folded
path (`runner/cyc/cpu6502.h`) must use `hw_read_rom()`'s **return value**. It
did not — it called it for its side effect and returned the original folded
constant — so a substitution on a folded read was computed and thrown away.

**The symptom is not "the cheat does nothing".** It is **the same cheat
producing two different games**: a native run and an `--interp-only` run of one
vector disagreed, because the interpreter took the bus path (where the override
applied) and the native run took the folded path (where it did not). Measure it
that way — native against interpreter over the same vector — not by asking
whether the cheat changed anything. Upstream's PR #69 carries the missing hunk;
`--cheat 8048:FF` over `sdb_throw.input` now gives byte-identical output in
both modes.

**Two engine facts worth knowing, both measured rather than assumed.** A freeze
writes its byte *every frame*, so switching it off has to put something back —
merely stopping the writes leaves the last value in RAM forever, and `$06AE` (the
captain-face code) is loaded once and never rewritten, so the face stayed modified
with the row reading `Off`. And the restore point must be captured immediately
before the first write that clobbers it, **not** when the cheat is armed: a `.cht`
entry shipping `enable = true` arms at power-on while the byte still holds whatever
power-on left there, which is not what the game had.

### The team's memory layout

Discovered from a RAM tap of a recorded stage win, and the database's three
"P2 No Energy" addresses turn out to be three members of a six-member family:

- **six members a side, stride `$38`**, P1 based at `$058B`, P2 at `$043B`
  (offset `$150`), and the family **stops cleanly** — `$02EB` and below change
  54–118 times a match and are different data;
- the database's `$058B/$0553/$051B` and `$043B/$0403/$03CB` are members 1–3 of
  those two families. Its stride is `$38`, not the `$88` the arithmetic suggests
  at a glance;
- P1's six bytes each changed **once** in 3651 frames; P2's changed 5–6 times as
  they took hits. Consistent with energy, and consistent with the database's
  claim that `0` means defeated.

### The Japanese cartridge: same layout, same addresses

The callback that came out of this was "the P2 codes work, now give me the same
thing for the Japanese cartridge". They are **the same three addresses**, and
that is now established from the code rather than from the two cartridges
looking similar:

- **The game names them itself.** On the JP ROM the routine at `$AE58` loads
  `$0323`, `$0393`, `$0403`, `$035B`, `$03CB`, `$043B` into the six bar slots
  (`$4D`–`$52`) and hands them to the bar walker at `$AD6B`. That is the
  opposing team's member energies, read out of this cartridge.
- **One array, twelve slots.** Pinning it from the low end gives
  `$0323 + n·$38`, `n = 0…11`, so the "six members a side, P1 at `$058B`, P2 at
  `$043B`" above is the same array counted from the high end; `$058B − $043B`
  is `6·$38`. The energy field is **offset +4** in the struct.
- **The struct is the live value, not a display copy** — which is what makes a
  freeze on it worth anything. The object update copies a member's struct into
  the zero-page shadow at `$0015` (`LDA ($4D),Y` / `STA $0015,Y`, at `$BE60`),
  runs the handler, and writes the shadow back (`LDA $0015,Y` / `STA ($4D),Y`,
  at `$C157`). The reflection is `$0019` in the shadow. Three members are
  refreshed per frame, so each of the six is rewritten about every **six**
  frames — which is why a freeze applied at frame end holds: it wins the six
  frames in between.

Measured on the JP build, `sdb_idle` with `--ram-init zeros`, one address
frozen at a time, bar ink per 8×8 box at frame 500:

| frozen | left bars | right bars |
|---|---|---|
| nothing | 70 / 69 / 63 | 63 / 67 / 56 |
| `$058B` / `$0553` / `$051B` | 0 / 0 / 0 | unchanged |
| `$043B` / `$0403` / `$03CB` | unchanged | 0 / 0 / 0 |

The left trio is a proved one-hit kill on this cartridge (a hit at frame 912 is
fatal with all three held at 0). The right trio is the same field in the same
array on the same update path, so it behaves the same way — and the Japanese
cheat database `cheatcodes.web.fc2.com` lists 敵1人目/2人目/3人目 体力 at exactly
these three, independently. `cheats/Nekketsu Koukou Dodgeball-bu (Japan).cht`
now carries them, all disabled like every other entry.

**What could not be shown, and matters for anyone gating this later: no
scripted vector lands a hit on the opposing team.** Over 15,000 frames of the
USA TAS replayed on the JP build the enemy trio sat at its starting
`24 1C 18` while the player's trio went `28 1C 1C → 1F 13 16`; `sdb_idle`,
`sdb_throw` and five hand-built press/jump/catch variants did the same over
3,000–6,000 frames each, with the player's side taking every hit. The CPU
catches what the AI teammates throw, so the enemy is only ever hit by a human
hand on the pad. A gate for these codes therefore has to be the **bar ink**
above, not a replay.

**Two stage counters, both stepping per stage:** `$007A` and `$018A`, each
`$00 → $01 → $02`. Forcing them is *not* a stage skip — freezing `$007A` at `$02`
leaves the course alone and only swaps the roster the HUD reads (it shows
JAMES/SCOTT/TERRY/HENRY on the *stadium*), which is itself a clean confirmation
that the counter steers team data without steering the stage load.

**The match clock is `$0754`**, counting down one unit per ~49 frames and
reaching zero at frame 2809 of the recorded win.

### The win: four hypotheses, all refuted

| attempt | result |
|---|---|
| freeze all six P2 energy bytes at 0 | bytes hold; the match plays on |
| **one-shot** those same bytes instead | fires; the match plays on |
| freeze `$0754` at 0 | the match plays on |
| force `$007A` / `$018A` to 2 | roster changes, course does not |

**And one that was refuted by measurement rather than by trying:** a brute-force
search of the 756 bytes the game writes during a match. A count over the ROM's
generated code found no strictly monotonic countdown anywhere in the 2048 bytes,
the apparent ones are wrap-around counters (`$FA → $00`), and `$0535` — the only
byte stepping purely by +1 — ticks every 5 frames *straight through* the win
without reacting to it. At 14.6s a trial that is three hours, and the evidence
says it would find nothing. Not run.

### What actually explains the four failures

One measurement reframes all of them. Replaying the recorded vector with **all
input stripped from frame 700**, `$0754` still counts down and hits zero at
**frame 2809 — the same frame**. So the match is a **fixed ~37-second scripted
sequence**, not something you win early: there is no early exit, and a freeze
cannot help because a freeze removes the *transition* a comparison watches for.
That one idea explains all four failures, rather than four unrelated mistakes.

But the win check is real: in the same no-input run `$018A` and `$007A` **never
moved**. The game runs the match to its end regardless and *then* decides whether
you advance. So "instant win" cannot mean "win in five seconds" — it can only mean
**skipping the match**, which means jumping a state machine rather than satisfying
a comparison.

**The structural reason RAM poking cannot reach it:** `$0754` and `$0532` have
**zero occurrences as operands anywhere in the ROM**. The game does not address
that state directly; it reaches it through an indirect pointer, presumably a
struct base in zero page plus a field offset. So "find the instruction that touches
`$0754`" fails at step one. (The exception is `$018A`, referenced once, as
`LDA $018A,X` at `$90B7`.) Getting to the real win check means resolving the
pointer, then reading the comparison at the code that uses it — at which point
the engine's ROM read substitution is the right tool, because a comparison has an
immediate operand and that operand is read at run time.

**Open (plan item 17).** Nothing is cheaper, and the honest summary is that
save states already solve the stated need — jump to any stage, no cheat, no guest
state, nothing to go stale.

### A tool that exists because of a measured trap

`tools/cheats/ram_tap.py` samples RAM from the **running window** over the host's
TCP port, because the obvious plan is the one this project has already been
burned by: `--frame-log` is a **headless** host option, so capturing RAM where it
was made means asking the live window, and a headless replay of a recorded
windowed vector diverges at frame 4 (research §22). The same port carries a
`cheat` command (`op list|on|off|offall`), which exists because the in-game menu is
a mouse-driven widget no script can drive — and the disarm path is the half that
shipped broken once, so without it that half had no automated gate at all.

## 33. A save state in a played capture, and what it does to the frame-4 divergence

### The thing being fixed

`tools/play_record.sh` records what the guest *read*, so a played session can be
replayed. A vector carries the inputs to a run, not the run. §22 measured what
that costs: a headless replay of a recorded windowed vector is a different machine
from **frame 4**, and the project's own verdict on validating features at replays
is the reason this is worth building — a replay comparison "reported 0 differing
pixels over 1263 frames" on a build that visibly doubled a running player
(research §26). A green replay is not weak evidence here; it is evidence of
nothing.

A save state pins the whole machine at one frame — CPU, RAM, PPU, mapper, APU,
the host's frame counter and the mods' records (`cyc_state.c`). The game's RNG is
ordinary guest RAM, so it is pinned with the rest.

### Where the state comes from, and why over TCP

The windowed host is `cyc_sdl.c` and has **no** `--save-state F:FILE`; that flag
is `cyc_host.c`, the headless host. What the window has is a debug server
(`--tcp`) whose `save_state path=...` writes a state anywhere, and it **replies
with the frame it saved at**. That reply is the whole mechanism, and it is not
optional politeness: a `ping` frame and the save that follows it are separated by
a host loop, so the frame you asked for is not the frame you get. Measured at
frame 600: asked 600, the server reported **604**.

`tools/state/state_anchor.py` polls for the frame it wants and asks once. Taking
a state costs the window real frames — 449 508 bytes, 3 frames late on the first,
6 on the second, because the window is still catching up — so **two states cannot
be taken closer than about 6 frames apart** on a 16.6 ms host loop. That number is
why the verification probe defaults to off (§33.4).

### The off-by-one, which is not optional

The window's TCP counter is `cyc_ring_frame`, which counts frames **COMPLETED**,
while headless `--save-state M:FILE` saves the machine after frame M has **RAN**.
Window frame F is therefore headless `--save-state F-1`.

Derived, then **measured rather than assumed**: both state files carry the frame
at `Header.frame`, offset 28, and sliding the replay against a windowed state over
±10 frames puts the minimum exactly on the frame the window reported — 608↔608 and
614↔614. `state_anchor.py` records the conversion as `probe_mem_frame` so it
happens once, in one place, and nothing downstream repeats the rule.

### What it reproduces, and for how long — and the answer is not a number

Two captures, anchored mid-match, compared per chunk (`tools/state/state_check.py`,
which walks the tag/length chunks so a difference can be *named* rather than
counted):

| capture | anchor | guest bytes differing at +3 | at +6 | at +9 |
|---|---|---|---|---|
| `sdb_throw.input`, scripted | 605 | 0 | 55 | **85** |
| a played session | 604 | 0 | — | **0** |

Both anchors hold exactly at the frame they were taken, and both agree at +3. At
+9 the scripted run has drifted by 85 bytes of guest state and **the played
session has not drifted at all** — every guest byte identical nine frames out.

**So the drift onset is content-dependent.** It is not a frame count, and any
number written down as one is wrong. It is also a *second measurement* of the §22
divergence, from a known-good starting point, not an explanation of it.

### Ruled out, so nobody re-does them

- **Not an index error.** Same recorded frame in both headers, minimum at the
  expected offset (§33.3).
- **Not the APU.** The `APU  ` chunk differs by ~15–24 bytes on **every** frame
  after the anchor, including the first, while every other chunk is identical
  there — a standing offset, not a drift. `--wav-out` on the replay does not
  remove it (1112 → 1108 bytes at a 120-frame probe), so it is not the audio mixing
  path either. It does not track the guest drift: identical guest at +3 with the
  APU differing, drifted by +9 with the APU differing no more than at +3.
- **Not input timing.** Both hosts apply input before `cyc_session_frame_begin()`
  (`cyc_sdl.c:1452`, `cyc_host.c:1602`), keyed on the same counter.

**Open, and still do not guess at it.** What remains is §22's windowed/headless
divergence, still unattributed. This is a measurement of it with a known-good
starting point, which is new information and not an answer.

### Why the verification probe is off by default

The clean window is a few frames. Two states cannot be taken closer than ~6. **A
probe can never reach it**, so a check that reported drift on every run would be
noise rather than a gate, and a capture printing a red verdict by default teaches
you to ignore it. `SDB_ANCHOR_PROBE` therefore defaults to 0; the state is the
artifact and the check is for when the drift is the question.

### The trap: a label you cannot trust

The first version took the probe with `read_ram` and labelled it with the `ping`
that preceded it. `ping` then a 2048-byte dump is two round trips inside a 16.6 ms
frame, so the RAM belongs 2–3 frames past its label — measured, consistently 3. The
comparison built on it reported 160–460 differing RAM bytes at **every** frame,
which reads as "the replay is a different machine" and is a mislabelled sample. A
save state is used for the probe instead: it cannot be mislabelled, because it says
what frame it is. Same class as the `--present-out` index trap in docs/known-issues.md.

### What this does not buy

- A state cannot undo a divergence that already happened, so everything **before**
  the anchor is still a different run.
- **Our own mods put nothing in the save state.** `CycHostExtras` has no savestate
  hook and `src/sdb_host_extras.c` registers none, so the flicker mod's published
  sprite list arrives empty and rebuilds over the first frame or two. The guest is
  exact from the anchor; the first *presented* frames after it are not.
- It does not replace capturing in a window. It is what makes a capture's machine
  reachable afterwards, and it is measured to hold at least 9 frames on a played
  session — long enough to gate the anchor, not long enough to substitute for the
  capture.

## 34. Bean Ball: the margin was capturing the characters and then throwing them away

### The thing being fixed

Game mode **"bean ball"**, where the whole map is playable left to right rather
than a half-width court. Everything is correct through frame 829; from 830
onward sprites are progressively occluded — the upper-right one first, fully
covered by 838, two more at 866, then the left of the screen, one fully covered
at 883, the last non-player sprite at 906. The **order is the player's**, so it
differs between playthroughs and no frame number here is a target.

This was plan item 14, shelved with one question left open: *does the game emit
fewer sprites, or does the mod drop them?* Those need opposite fixes.

### The open question, answered

`SDB_TRACE_JSON` (`f` records) carries `oamn`, the count of **live OAM entries the
machine itself holds**, beside `pub`, the flicker mod's published list. Replaying
one capture's save state headlessly and reading that stream answers it directly:

- **On all 35 build frames, `oamn − pub == 1`, exactly.** The mod's list is what
  the machine holds. It is not dropping sprites.
- **`flicker-only` and `flicker + widescreen` differ on 0 of 140 frames.** Widescreen
  is presentation-only, and this says so again from the guest's side.
- **Stock emits *fewer* than the mod config on 33 of 140 frames — 8 sprites on 29
  of them, 2 on the other 4, and never fewer.** That is the flicker mod doing its
  documented job (§2.1's culling override).
- **Both degenerate identically in shape**: live OAM falls 55 → 14.

**So the game emits fewer.** Item 14's second branch, and its stated outcome —
"a recorded finding rather than a fix" — is half of what turned out to be true.

### But that is not the bug, and this is the part worth keeping

The game stops emitting a character at native column ≈250, its parts going
**8 → 4 → 1 → 0** over about eight frames. That is its own off-screen cull doing
what an off-screen cull does, and stock does the same thing.

The reason it is still a bug: at 16:9 locked the canvas shows world `[32,457)`
with the native block starting at canvas column 8. Native column 250 is canvas
column 258. **There are 167 columns of court to its right.** The character is not
off-screen; it is off the *machine's* screen and well inside the *canvas*. Drawing
it is the margin's entire reason to exist, and §26's whole subject.

### The root cause: a "slot is in use" test that was not a fact about this game

All three margin draw sites led their identity check with

```c
if (!cyc_mod_peek(rec)) continue;        /* byte 0 non-zero == the slot is in use */
```

Record byte 0 is the object's **state byte `$43`**. "Non-zero means the slot is
in use" is not true of this game: **the game parks an object at `$00` while still
emitting it** — which is exactly what it does to the characters walking off the
end of the pitch. Measured on one capture's replay window:

- **216 of 252 capture events saw record byte 0 == `$00`.**
- **155 of those objects were holding parts at the time.**
- The margin **held 4570 parts over 141 frames and drew 719** — 16%.
- `sdbR` fired **zero** times, so the identity itself was stable the whole time.
  The parts were captured correctly and then discarded on presentation.

Nothing is lost by dropping the term. Each of the three things it stood in for
has its own measured gate: a slot handed to a *different* object fails the
identity compare and is discarded at capture by `sdbR` before its old parts can
return (§26b); an object the game has stopped emitting is stood down by
`ob->seen` and `SDB_MARGIN_STALE`; a wholesale hidden roster is caught by the
page-clear gate.

**Why it survived every gate**: it was **inert on the stadium course**. `sdb_sweep`,
`throw`, `pan` and `idle` barely move `drawn` when it is removed, so the four
vectors everyone gates with could never see it. Only a course where the game
parks objects at state 0 exposes it.

### The instrument was wrong too, and that is why this took a while

`sdb_json_margin` computed `live` with its own **fourth** copy of the rule, which
carried two extra terms — an unmasked byte-0 compare and the nonzero test. So the
reporter called **six of seven live objects dead** and emitted empty parts arrays
for them while the draw sites went on painting them. Over a 141-frame window it
could account for 194 of the 719 parts actually drawn, all of one object.

Reading that stream first is what makes the margin look switched off when it is
merely blind, which is the same failure the project has already paid for three
times with its own human-readable trace (§26: a missing newline, then a misplaced
line closer). **Four copies of one predicate had already drifted into three
different answers.** There is now one, `sdb_margin_live()`, called by all three
draw sites and the reporter.

### The fix, and what it does to the capture

```c
static int sdb_margin_live(const SdbMarginObj *ob, uint16_t rec)
{
    return ((cyc_mod_peek(rec) & ~SDB_CULL_BITS) == (ob->id0 & ~SDB_CULL_BITS))
        && cyc_mod_peek((uint16_t)(rec + 1)) == ob->id1;
}
```

One capture, 340 frames from its save state:

| | before | after |
|---|---|---|
| `margin sprites: … drawn` | 880 | **3775** |
| `… peak` | 9 | **42** |
| `… captured (off-edge)` | 340 (917) | **340 (917)** — identical |

`captured` and `off-edge` are the guest's own numbers and they do not move, so
this is presentation only. The characters walk continuously off the right edge
instead of dissolving into a head-and-torso stump.

### Reproducing it

```bash
SDB_MODS=remove-character-flicker,widescreen,ppu-overclock \
SDB_ASPECT=16:9 SDB_CAMERA=locked \
tools/play_record.sh beanball 1041
```

then, from the anchor the capture writes into `tmp/beanball/`:

```bash
SDB_TRACE=1 SDB_TRACE_JSON=200-340 ./build-cycle/nes_game \
  "roms/Super Dodge Ball (USA).nes" --load-state tmp/beanball/state.bin \
  --frames 945 --input tmp/beanball/repro.input --ram-init zeros --ppu-overclock 262 \
  --mods-root tmp/beanball/mods --widescreen 16:9 --camera locked
```

`--load-state` continues from the state's own frame counter, so `--frames` is the
**total**, and the mod's own `s_frame` restarts at 0, which is why the JSON range
is `200-340` and not `805-944`. The guest's sprite behaviour replays faithfully —
the `sdb` counters are identical for 335 frames — but the *presented* picture does
not, because the window and headless hosts are still different machines (§22,
§33). The gates below use two hosts comparing each other, which that does not
affect.

### The gates

Four vectors, 3000 frames each, before → after:

| vector | `captured` | `drawn` | `peak` | `backstop` | `stood down` |
|---|---|---|---|---|---|
| `sdb_sweep` | 3000 → 3000 | 124506 → 124490 | 59 → 70 | 0 → 0 | 0 → 0 |
| `sdb_throw` | 3000 → 3000 | 145606 → 145650 | 59 → 87 | 0 → 0 | 0 → 0 |
| `sdb_pan` | 3000 → 3000 | 126249 → 126345 | 59 → 70 | 0 → 0 | 0 → 0 |
| `sdb_idle` | 3000 → 3000 | 121225 → 121120 | 59 → 70 | 0 → 0 | 0 → 0 |

- **Guest untouched** — `--frame-log` with the margin on vs off, `cmp`
  byte-identical, on all four vectors **with and without the reveal** (16 runs).
  Cycles, `native_cycles` and callback counts identical throughout.
- **Machine's own columns** — `tools/widescreen/native_cols.py`, 400 frames of
  `sdb_sweep` at 16:9, pre-fix against post-fix: **band 0-14 13229, seam 248-255
  3338, own run 15-247 136 — all three identical to the digit, and the 136 sit on
  the same six frames.** The change adds nothing inside the machine's run.
- **Per-object audit** — `margin_track.py`: 20 → 21 anomalies (sweep), 12 → 13
  (pan). The delta is obj 0 at frame 22, reported at column `65503` against an
  expected `65494`; both are unsigned wraps of ≈ −33/−42, and the **pre-fix build
  draws the same object the same way at frames 19-21**. The tool only started
  flagging frame 22 because the fix draws that object there.
- **`dupes.py`** — sweep 574, pan 934 stacked pairs, **identical on both builds**,
  with 0 same-row clusters and 0 drifting on both.
- **Mod off = stock** — all-off catalog (with `aspect = "stock"` and
  `camera = "follow"`, or the comparison is between two equally non-stock runs)
  is byte-identical to no `--mods-root` at all, 1200/1200 frames, and the run is
  genuinely stock (`width 256 (stock), 0 composed`).

### Four things the gates got wrong, which is why this section is long

**1. "The machine's 256 columns must differ by 0 pixels" has never been true.**
Measured on the *committed* build at 16:9 with the reveal on: band 0-14 **13229**
px, right seam 248-255 **3338** px, and **136 px inside the machine's own run on
six frames of 400**. The first two are the feature working. The gate as written
cannot pass, so it cannot have been run; `native_cols.py` now reports the three
regions separately and fails only on the third, which is the property anyone
actually meant. **Compare that number across builds — it is 136 on both.**

**2. `dupes.py` fails on the committed build.** 574 stacked pairs on `sdb_sweep`
and 934 on `sdb_pan`, against `--max-stacked 500` and a committed baseline of
37 follow / 367 locked. Identical before and after this change, so it is not a
regression, but the quoted baseline does not reproduce over a 1168-frame
follow-mode window.

**3. `margin_track.py` does not reproduce either.** 20 and 12 anomalies on both
builds where the verification manual records "one `cshift` on the sweep … and none on the pan
vector". Same window question as (2): the baselines were taken over a different
frame range, and nothing records which.

**4. A gate that cannot see its own index will be right by luck.** `--present-out`
writes capture file N for host frame N+1, so a frame's native block sits at
`x0[N-1]` or `x0[N]`. The first version of `native_cols.py` hedged by taking the
union of the two windows, which is several columns wider than the block and
reported 35 failures that were entirely band and seam. Hedging an index this way
makes the tool stricter than the thing it measures, and the strictness lands in
the wrong place. It now takes the union **and** requires the narrow reading to be
clean too, so being off by one cannot make it pass.

### What is still not established

- The **144-frame stand-down floor** (`SDB_MARGIN_STALE = 240`) was measured on
  the stadium course. Bean Ball's characters park at state 0 for long stretches,
  and nothing here says whether any object's *emission* gap there approaches 240.
  It did not fire at all in this window, but that is one window.
- The capture this was found on is a **16:9 locked-camera** session. Follow mode
  and 21:9/32:9 were not played by hand after this change.
- The gate baselines in (2) and (3) need re-establishing against a recorded window
  before any of these numbers is quoted as a pass.

## 35. A character split down the middle: the margin and the machine on different clocks

Found 2026-10-21, on a **played 16:9 session** with all three mods on
(`tools/play_record.sh`, `SDB_ASPECT=16:9`, `SDB_CAMERA=follow`). The symptom
is a player **torn in half vertically** for a few frames: the machine draws one
half of the character and the margin draws the other, and the two are not eight
columns apart, so there is a gap (or an overlap) straight through the body.

The character is the first one to the right of player 1, on the far side of the
court — the one that straddles the machine's 256-column edge.

### The mechanism

The game emits a character as **eight sprites in two columns of four**, and it
hides any sprite whose accumulator is outside `[4,255]`. So a character
straddling the edge is **one sprite drawn by two renderers**: the machine draws
the half that is inside its viewport, and the margin draws the half the game
culled. The two halves have to be eight columns apart.

The margin placed its half at

    record_X + part_offset - scroll - 4

which is the part's **LIVE world position** put through the frame's scroll. The
machine's copy of the same sprite is **frozen** at the emission that produced
it: the game writes an OAM entry and the PPU draws it at that column until the
game rewrites it, and the game rewrites an object's sprites every **four**
frames while it rewrites the display **record** every frame. The record runs
ahead of the picture, and the two halves are on different clocks.

Measured, from the trace of the session (frame numbers are the trace's):

| frame | what the game did | the machine's half | the margin's half |
|---|---|---|---|
| 548 | emitted the character, accumulators `259/251/257/249/257/249/256/248` | OAM X `247/245/245/244` | culled (accumulator > 255) |
| 549 | — | `247/245/245/244` | `255/253/253/252` — **eight apart, whole** |
| 550 | the record's X moved `355 → 359` | `247/245/245/244` | `259/257/257/256` — **four apart, a gap** |
| 552 | the game culled **all eight**; the camera had stepped `102 → 95` and the scroll had not caught up | the f=548 entries, stale | `259/257/257/256` — **one apart, collapsed** |

The record's X moving four columns in one frame is the whole story: the
character was running, the record tracked it, and the margin's half followed the
record while the machine's half stayed where the game had put it.

### The fix

**The anchor is taken at the emission, not at the draw.** Each margin part
remembers the record's X as of the capture that produced it (`SdbMargin.rec_x`),
and the placement is

    record_X_at_capture + part_offset - scroll - 4

so the margin's copy and the machine's copy are on the same clock. The part
stands where the object stood when the game last emitted it, which is where the
machine's copy of it is.

That is one field and one helper (`sdb_margin_col()`), with the four draw sites
going through it.

Verified on the session's own vector, headless, **before vs after, same
machine**:

- the tear at frames 550/551 is gone, at the pixel level (the hair and the body
  are contiguous; before, there is a four-column gap between them);
- the **guest is untouched** — a `--frame-log` with the margin on and off is
  byte-identical;
- the **machine's own 256 columns** are unchanged — `native_cols.py` reports
  **0 px** inside the machine's run, before and after;
- `dupes.py` is unchanged (202 stacked, 0 pairs closer than 8);
- `margin_track.py` reports the **same 10 anomalies**, the same set;
- 99 of 1459 frames differ from the build before.

### 21:9 is not different, and that is worth knowing

The tear is **aspect-independent**, and it was measured rather than assumed. The
old build drifts identically at 21:9 (`29/27/27/26` at frames 550/551) and the
fixed build holds `23/23/22`. The margin's geometry in native columns does not
depend on the aspect: the canvas is wider, the native block is centred in it,
and the columns the two halves land on are the same.

A session that shows it at 16:9 and not at 21:9 is a **different run** — the
game is random, and it takes a character straddling the edge at the right
moment. Nothing about 21:9 hides it.

### What was tried and rejected, and why it matters

**The game's own accumulator** — the machine's exact OAM X — is the obvious
answer and it is *almost* right. It puts the margin's half exactly where the
machine's is, at every frame, and it fixes the f=552 collapse as well as the
f=550 gap. It was implemented, measured, and **rejected**, for two reasons:

1. **A character the machine draws none of must keep the live position.** The
   accumulator is camera-relative and frozen at the emission, so it drifts.
   Measured: object 3 was emitted at frame 544 with the camera at 108 and was not
   emitted again for 880 frames while the camera walked to 40 — on the
   accumulator it was drawn at screen column 278, **68 columns** from where the
   object was. Its live position is 346.
2. **The ownership map does not answer the question the picture asks.** The map
   (`sdb_ws_build_owner`) is built from the machine's **fresh** frame, but the
   presented sprite layer inside the native 256 is the **flicker mod's published
   list, which is one build old** — its wide path replaces the native columns with
   a sprite-free redraw and redraws its own list over them. So "the machine
   painted here" (fresh) and "the picture shows something here" (one build old)
   are different questions, and the margin's blit clips against the first while
   painting into the second. With the accumulator placement a part lands on a
   column the map calls owned, the blit skips it, and the picture shows
   background there anyway because the flicker mod's older list does not have
   that sprite either: **the sprite vanishes.** Measured at sweep frame 225 — 247
   px gone at the right seam and 44 px at the left band, a player's head missing.
   It is **not** the flicker mod: a control with the flicker feature off shows
   the same head missing, so the flicker mod is a party to the mismatch, not the
   cause.

   The placement was identical in all three builds — the same columns, the same
   rows, the same tiles — so the difference is in the **paint**, and it is not
   explained. That is the blocker, and it is the first thing to crack.

**The per-object rule** (the accumulator for a character the machine shares, the
live position for one it does not) is the shape the fix has to take, and it needs
a per-object "the machine drew part of this character" flag. The build counter
was tried as the discriminator and it is fragile: the flag has to survive a list
boundary without being clobbered by a capture that arrives before the emission
that sets it.

### What is still open

**The camera-lag class.** The disagreement between the margin's half and the
machine's half has a second term, and it is the bigger one:

    margin_column − machine_column = (camera at the emission) − (scroll now)

which is zero when the camera has not stepped since the emission and **one camera
step (6-7 columns)** on the frames where it has. The fix above removes the
*object's movement* term; this one is the camera's.

Over the session's own vector, the shared-character parts that disagree with the
machine break down as:

| cause | parts | status |
|---|---|---|
| the object's movement since the emission (±4) | 33 | **fixed** — 0 now |
| the camera's movement since the emission (±6/7) | ~400 | **open** |

So there is a second, larger tear class, and it is the one the f=552 frame
belongs to. It needs the accumulator placement, and with it the per-object rule
and the ownership-map question above.

The instrument for it is `tools/widescreen/basis_check.py`, which splits the
shared objects (the machine drew part of the character too — the ones that can
tear) from the margin-only ones (the machine drew none, and the accumulator is
wrong for them) and reports where each was placed. It is a **report, not a
gate**: a delta of one camera step is not a defect on its own, and what a defect
looks like is a delta that tracks the object's own movement.

**Do the three pieces in this order, and gate each one:**

1. **The ownership map has to answer the question the picture asks.** Build it
   from what is actually presented — the flicker mod's published sprite layer
   when the flicker mod is on, the machine's frame when it is off — so "owned"
   means "there is something there to paint over". Until this is right, any
   placement change is measured against a map that does not describe the
   picture, and the symptom is a sprite vanishing rather than a sprite in the
   wrong place.
2. **The per-object flag**, with a discriminator that survives a list boundary.
3. **The accumulator placement** for the shared objects.

**Any new work on the compositor has to be gated with the flicker mod ON as
well** — that is §28's lesson and this is the second time it has cost something.
The gate that found the head-loss was a pixel comparison, not a trace.

### A note on what a capture is worth

The numbers above come from a **headless replay** of the session's recorded
vector, compared before and after on the **same machine** — which is sound,
because both sides are the same replay. They are not the windowed session: a
headless replay of a recorded vector is a different machine from frame 4
(§33), so the frame numbers in the replay are not the window's frame numbers.
**The tear was found in the windowed session, in the pictures, and reproduced in
the replay.** The vector is committed as `tas/vectors/sdb_16x9.input` so the
replay side is reproducible.

---

## 36. Stale sprites in the margin: the guest says so, and the margin was not listening

*2026-10-22. A played capture (`tools/play_record.sh stale-sprites-allmods`, all
three mods, 4408 frames) reported by the owner: a stale ball at the lower right
from frame 1027, another at the left from 1999, and a half ball at 2758.*

### The capture was not what it said it was

**The windowed host ignores `--mods-root`.** It is a headless-only option
(`cyc_host.c:1169`); the window always initialises the mod catalog from
`exe_path("mods")` — the one **beside the executable**, i.e.
`build-cycle/mods/` — whatever the launcher last wrote there
(`cyc_sdl.c:202-205`). So `tools/play_record.sh` writing a per-run catalog and
pointing `--mods-root` at it changed **nothing**: the capture ran with the
launcher's `state.toml`, which said `aspect = "fit"` and **`camera =
"locked"`**. The script's own output said `camera: follow`.

That is docs/known-issues.md's trap — "a follow gate run without editing the catalog runs LOCKED
and passes for the wrong reason" — and the per-run catalog did not protect
against it. The command line does, because our option handler runs after the
mods activate — so the script now passes `--widescreen`, `--camera` and
`--ppu-overclock` on the command line, and writes `run-args.txt` beside the
capture so a capture says what it ran with.

### The three artefacts, and what each one is

| reported | what the trace says |
|---|---|
| ball at the lower right, 1027 → 1172 | object 12 (**the ball**), captured at 880-932 while the game culled it off the right end of the court (world 457). The game stopped emitting it at **933**; the margin went on drawing it until `SDB_MARGIN_STALE` (240) stood it down at **1173**. |
| ball at the left, 1999 → 2052 | the same object. The game emitted it at **1930** — with its accumulators 71/63/71/63, i.e. **on screen** (the camera was at 40, so the machine drew it at native 59-67) — and stopped. The margin's copy of those four tiles was **claimed** (the game took it over), never retired, and went on being drawn for 124 frames, sliding left across the screen as the camera panned. |
| half ball at 2758, left of player 1 | object 9's slot was recycled to the ball (identity `81/18` → `C1/18`). The machine holds the ball's left half at **OAM X 7** (tiles `$C4`/`$C6`, rows 138/146) and the margin drew its own copy of the same two tiles at **column 0** — seven columns away. The camera had stepped 161 → 168 since the emission: exactly the seven. That is research §35's open **camera-lag class**, and it is **still open** (below). |

### The guest already says which of these is a ghost

The display record's byte 0 is the object's state byte `$43`, and research
§2.1's gate reads exactly `($43 & $70) == $20`: the game declines to put such
an object on its display list, and the flicker mod overrides all three of those
gates precisely so the object keeps being emitted. **So `$43` is the game's own
word for "I am not showing this"**, and there are two kinds of it, nothing
alike:

| | measured over the same 4408 frames |
|---|---|
| **the blink** (§2.1) | objects 3, 4, 5 and 9 carry the bit in runs of **exactly four frames**, 4-in-9, and the game re-emits each of them every four frames throughout |
| **the retirement** | the **ball** carries `($43 & $70) == $20` from frame **880 to 1396** — 517 frames, the only long hidden period in the capture — and the game stops emitting it at 933 |

The margin's identity test masks `$70` out of byte 0 (correctly: the culling
bits flip while the object is still the same object), so the margin never saw
the difference. **The two are separated by the SILENCE, not by the bit**: a
hidden object the game is still emitting is the blink, and a hidden object the
game has stopped emitting is retired. `SDB_MARGIN_HIDDEN_STALE` (16 frames,
four blinks' worth) is that rule.

### How much of this is the ball

Not much. Over the same capture, **205 visible silences** — an object drawn by
the margin during a gap in its own emissions — across all thirteen objects,
the longest 316 frames. The roster goes quiet together at the round
transitions (16-184 frames) and the ball has its own dead periods (76-466).
The ball is the most conspicuous of the family, not a special case.

### The three fixes

1. **A hidden object is stood down 16 frames after the game stops emitting
   it**, instead of 240. The ball's ghost ends at 949 (933 + 16) instead of
   1173. `SDB_MARGIN_HIDDEN_STALE`.
2. **The retirement test is asked where the MACHINE painted.** The ownership
   map is the machine's screen, so "did the machine paint this sprite?" has to
   be asked in the machine's columns — the OAM column the game wrote
   (`SdbMargin.oam_x`, the accumulator minus the `$84A1` bias of 4). Asked at
   the margin's placement it reads "free" for a sprite the machine is
   holding, and the margin keeps a second copy of it: the ball's left half was
   kept alive at column 0 for 124 frames after the game had stopped emitting
   the ball.
3. **THE PRUNE HAS TO RUN WHEN THE GAME CLAIMS A PART.** It only ran when the
   object's BUILD changed, and the build changes in the *culled* path and in
   nobody else — so a part the game took over was never tested against the
   machine's picture at all. That is what kept the ball's four tiles alive for
   124 frames, and it is why fix 2 alone did not remove them. The flag stays
   set while the object still holds a part the machine has taken over, because
   the machine's picture is a build behind the claim: the first answer can be
   "not yet", and the question has to be asked again. That is the f=808 seam,
   and it retires on the frame the machine catches up.

### The gate

- **The guest is untouched.** `--frame-log` over 1200 frames of `sdb_sweep`,
  pre-fix against post-fix: **byte-identical** (152,760,012 bytes each).
- **The four vectors IMPROVE.** `margin_track.py` goes from **12 / 8 / 4 / 1**
  anomalies (every one a `shift`) to **0 / 4 / 0 / 0**, and `dupes.py` from
  0 drifting and 0 rigid to **0 and 0** on all four, with the stacked counts
  identical (374 / 240 / 734 / 734). The `shift` anomalies were the symptom:
  the margin's copy of a sprite the machine was holding moving further in a
  frame than the camera did. The `drawn` counters FALL (50131 → 48469,
  51748 → 51266, 49552 → 48396, 48762 → 48395) because the margin stops
  painting copies the machine already holds; `peak`, `backstop`, `withheld`
  and `stood down` are unchanged.
- **The machine's own 256 columns are untouched.** Pre against post over 400
  sweep frames: 12 frames differ, and **0 pixels** of them inside the machine's
  own run (native 15-247). The differences are 2322 px in the band and 1000 px
  in the margins.
- **On the capture's own state, replayed**, the two stale balls are gone: the
  ball's four tiles inside the first park (host 932-1398) go from **888 part-
  prints to 48**, and inside the second (host 1930-2054) from **384 to 0**.

### What is still open

**The half ball.** The margin's copy of a sprite standing in the **revealed
band** is kept — correctly, because the band's columns are ones the machine
can never paint, so "the machine owns all of it" is never true — and it is
drawn at the margin's placement, which is one camera step from the machine's
copy. Drawing it at the machine's column instead was tried and **reverted**: a
correction that is per PART collapses a character, because its two halves then
sit on two bases — the same collapse research §30 measured, in the same shape
("two parts on row 149 at columns 0 and 1"), and the audits said so (15 / 25 /
5 / 5 new `ghost` anomalies). The correction has to be per OBJECT, and that is
research §35's open work: the camera-lag term has to come out of the
placement, not out of one part. **The same is true of the margin-only objects**,
whose placement still drifts with the camera (§35: 68 columns).

**The guest offers no signal for the rest.** A culled (off-screen) part of an
object the game stopped emitting is the margin being *faithful* — §26's design
is that the display record is the authority and nothing expires — and the only
lever is an expiry threshold. **The measurements say no threshold exists**: on
the vectors, objects 2 and 8 have gaps of 99 and 117 frames, and one of the
roster's transitions is 386, so anything that catches a 124-frame park also
blanks a legitimate margin object. The direction §26 already names is a
**per-object** threshold — an object is stood down when it has been silent
longer than *it* has ever been silent — and the measurement for it is in the
capture: every live object is emitted every four frames in a played session,
while the same objects on the pan vector are emitted once per hundred. Not
attempted: it needs its own warm-up rule and the same four-vector gate.

### The second pass: the stand-down, the solo, the claim and the skyline (2026-10-22)

The follow-up report from the same named four more artefact windows, and they
came from three rules and one placement basis. All four are one pass; the gate
is a pre/post replay comparison of the user's own 3727-frame vector, because
that is the only gate left here that does not rest on a recorded baseline
(item 19).

**1. The per-object stand-down was wrong, and the idle vanish is its frame
print.** The gate stood an object down 240 frames after *its own* last
emission: `sdbx f=662 obj 3 stale 241 frames since its last emission at 421`.
A character the game parks off its display list is exactly what the margin
exists to keep drawing, and every idle character's own 240 elapsed between
661 and 703 — the report's "662-704" vanish, frame for frame. What "no
emission" certifies is that the *game* stopped playing, not that *this
object* died: at the between-rounds screens the court emitters keep firing
through the roster (the §26b case), so `seen` refreshed itself and the old
per-object gate never fired there at all. The non-hidden half of the gate now
asks when **any** object was last captured (`s_margin_last_cap`); the hidden
half is unchanged at 16 frames. On the replay: `stood down` **514 → 8**, and
the 8 are the four-frame hidden episodes (1315-1318, 1699-1702) the old build
also stood.

**2. The in-cull solo emission never touched the store: the fossil shadow.**
`$8302`'s captures were handled only on the CULLED side, so an object whose
solo sprite the game emits *while it is visible* never refreshed, claimed or
dropped anything. Measured: the ball reappears at 2493 and its shadow solo is
emitted in-cull every four frames from 2493 to 2557, while the margin kept the
old flight's unkeyed shadow at the column the old flight had parked it at for
130+ frames past the handover. `$4D` holds a constant at this site, so it
cannot be keyed by index. The rule mirrors the strip's claim, keyed by
proximity: on an in-cull solo capture, claim and refresh the stored **unkeyed**
part within |Δdx| ≤ 16 / |Δrow| ≤ 2 — two solos per object do exist (the
damage-digit pair, 8 apart, so the window must beat 8) — and **drop every other
stored unkeyed part**. It fired twice in the replay (f=1589 obj 11, f=3181
obj 10), and both stores were fossils of exactly this kind: the fresh emission
at row 123 against stored parts at rows 148-156.

**3. An unconfirmed claim dies: `SDB_MARGIN_CLAIM_STALE` (16).** The prune asks
the ownership map every pass for a claimed part and keeps it while the machine
has still not painted its cell. Measured on the replay: objects 2, 4, 5 and 7
held claimed parts (`use=1`, `reason=2` — the map reading free at the claimed
cell) for **430+ consecutive passes**; `seen` did refresh for an actively
claim-refreshed one (227 → 223 across f=196-215) and the map still never
lit. A claim the machine never confirms — the guest's own 64-sprite budget
truncating the emission, or a pose the game retires a frame later — is its
only copy, kept forever, drawn at one spot while the record moves on. Count
consecutive silent passes and drop at 16: one to two passes is a normal claim
(the machine catches up within a present), the f=808 seam handover is well
inside it, and the ghost is gone in 16. The bottom-corner strip the report
shows is this class: at 2125-2131 the pre-fix build drew a parked strip at
rows 200-208 of part the machine was painting nothing of, and the post-fix
build does not.

**4. A sprite is placed from the camera's scroll, not its row's scroll.** The
machine writes OAM X from `$C3/$C4` wherever the sprite sits, and the margin
placed parts with `cyc_render_line_scroll_x(part row)` — right for a court-row
part (rows 48-239 hold the camera), wrong inside the skyline band where rows
0-47 hold scroll 0: the ball's claimed tiles at y16 = 224 sit at rows 12-28
and were drawn at `sx = oam_x + 92` (camera 92, scroll 0) — the
(147,12)/(139,12) pair in the report — instead of beside the machine's copy.
Placement now reads a fixed court row (160) for every sprite part; for parts
below row 48 it is a no-op by construction.

**The gate — the replay A/B, same harness both sides.** The played vector as
`tas/vectors/sdb_stale.input` (3727 frames; its header carries the recording's
own step list and the replay command), replayed in a window with
`tools/play_record.sh`, pre-fix against post-fix, `SDB_TRACE_PARTS=1` on:

- `captured` **3727**, `off-edge` **11938**, `peak` **80**, `backstop` **0** —
  identical to the digit.
- `drawn` 157876 → **158883** (the parked characters rule 1 keeps), `withheld`
  3153 → **2361** (fewer zombies to withhold), `stood down` **514 → 8**.
- **Guest untouched**: `--frame-log` over the full 3727, **byte-identical**
  (474,447,112 bytes each).
- **239 of 3727 presented frames differ, 196,720 px** — 192,163 of them
  outside the machine's own block. The other 4,557 sit on 25 frames, all in
  the claimed-zombie transition windows (2125-2131 rows 151-214, 2138-2141
  rows 125-174, 2305-2325 rows 159-167, 1589-1621 rows 127-155), and each
  measured change is a removal of a part the machine never painted, or the
  parked characters coming back. **Nothing appears at 405-430**: whatever the
  report's court-entrance print (its f=421) was, the replay's court entrance
  does not change a pixel — that one belongs to the diverged machine, not
  this one (§33: the replay is a different machine from ~frame 300).

Known remainders, unchanged in direction: the camera-lag term (§35's open
half, per-object not per-part), and the parked-but-clear-record object the
game truly stopped emitting — rule 1 keeps it drawn by design; what would
retire it is §36's per-object threshold, still not measured.

### A trap in the trace/capture alignment, and it is not the same in both hosts

The capture file number and the trace's `sdbw` frame number are **the same
number** — measured four ways on this capture (the pillarbox transitions at
files 185/190, 218/226, 960/968, and the ball's presence at 1172/1173). The
code agrees: the compositor runs in `cyc_session_frame_end()`
(`cyc_render_frame_done()`), before the present of the same iteration, and the
file is numbered from the counter incremented after the frame ran.

**The HEADLESS host is one different.** There the file number is the loop's
frame counter and the composite's `s_frame` is one ahead, so file N is the
trace's `sdbw` N+1 — which is the convention docs/known-issues.md and `anchor_gate.py`
(`FILE_OFFSET = -1`) document, and the one every gate that pairs files with
records is run against. **A windowed capture is one frame out from a headless
one**, and the tools that pair the two take the union of the candidate windows
precisely because of this.

---

## 37. Audio: the "raw, unfiltered, higher pitched" output was boxcar decimation

The complaint was timbre, not tuning. The engine's pitch was already exact —
channel clocks and the nonlinear mixer are shared with every other path, and
the new mode changes neither. What was wrong was **how the 1.789 MHz mixer
waveform was reduced to 48 kHz**.

### What the legacy path does

`apu_audio_enable()` computes `cycles_per_sample = cpu_rate / sample_rate`
(37.285… at 48 kHz). Every CPU cycle `audio_cycle()` adds the mixer level to
`audio.acc`, increments `audio.count`, and when the phase crosses the sample
period it emits one sample, `acc / count`, and resets both. That is a **boxcar
average followed by decimation**: 37 or 38 mixer values averaged, one kept.

A boxcar is a low-pass with a sinc response and its first null at
`cpu_rate / 37 ≈ 48.1 kHz`, but it is a *gentle* one — about −3.9 dB at 24 kHz
and −6.4 dB at 30 kHz. It does not band-limit before the rate reduction.
Everything the mixer produces between 24 kHz and 96 kHz folds back into the
audible band at full amplitude minus that shallow rolloff, then the console's
first-order 14 kHz low-pass takes a few more dB off. That folded energy is the
grit and the edge: harmonics that should have stayed above hearing arrive as
inharmonic lower tones.

### The measurement that names it

The engine's test can inject a level directly, so the synthesizer can be fed a
sine at any frequency and the output fitted at that frequency:

| mixer sine | legacy output | band-limited output |
|---|---|---|
| 1 kHz (in band) | 0.8782 | 0.8797 (within **0.2%**) |
| 30 kHz (folds to 18 kHz) | **0.230854** | **0.000000** |
| 47 kHz (folds to 1 kHz) | **0.018775** | **0.000000** |

Those gains include the console output stage and are relative to a 0.5 input.
So **23% of a 30 kHz component survived as an 18 kHz alias**, and 1.9% of a
47 kHz component as a 1 kHz alias. The band-limited path puts both below the
test's 1e-6 resolution. That is the audible difference; there is no pitch
shift to look for.

### What other emulators do, and what this is called

The technique is **band-limited step synthesis** — also called a **blip
buffer**, after Blargg's widely used implementation, or band-limited
resampling. Instead of averaging the waveform, each change in the mixer level
is treated as a step and spread over a windowed-sinc kernel centred on the
exact sub-sample instant of the change. The sum of all those steps is the
band-limited waveform, sampled at the output rate. It is the same idea as a
polyphase anti-aliasing resampler, specialised to a piecewise-constant input.

**This implementation is clean-room.** It uses no `blip_buf` or Blargg source.
The kernel is the ideal Nyquist low-pass (a sinc) truncated by a standard
four-term Blackman-Harris window; the window coefficients and the sampling
theorem are public DSP facts, and the code was written for this project. Patch
003 states the provenance.

### The implementation

- **API**: `CycAudioSynthesis` in `cyc_core.h`, selected with
  `cyc_set_audio_synthesis()` before `cyc_audio_enable()`, reported by
  `cyc_audio_synthesis()`. `CYC_AUDIO_SYNTH_LEGACY` is value zero and remains
  the default for every game; `tric_core.cpp` carries the no-audio stubs. The
  request is copied into `audio.synthesis` at enable time, so a setter called
  mid-stream does not tear the running state.
- **Kernel**: `AUDIO_BAND_HALF` 32, so `AUDIO_BAND_TAPS` 65; 256 tabulated
  phases plus linear interpolation; `AUDIO_BAND_RING` 256 deltas. Every phase
  row is normalised to unit DC independently, so a phase change cannot
  accumulate a DC error. The window is evaluated only once, at first enable.
- **Placement**: `audio_band_cycle()` computes the exact output position
  `cycles / cycles_per_sample`, adds `change * kernel` into the delta ring at
  `floor(position) - HALF`, and emits sample `n` only once
  `n + HALF <= position`. That is a fixed **32-output-sample lookahead**
  (0.667 ms at 48 kHz): the array's first sample is still output time 0, but it
  is produced 32 samples later, and a finite run ends **31 samples shorter**
  than the legacy stream over the same frame count. The host's audio queue
  absorbs the latency; no guest timing changes.
- **Shared stage**: the post-mixer level goes through the same
  `audio_emit()` and the same 90/440 Hz high-pass and 14 kHz low-pass (or the
  Famicom 37 Hz stage). The synthesizer replaces only the rate reduction.

### The game-side A/B

1800 frames of `tas/vectors/sdb_throw.input`, `--ram-init zeros`, 48 kHz mono:

| | legacy | band-limited |
|---|---|---|
| samples | 1,437,568 | 1,437,537 |
| RMS | 969.2 | 978.6 |
| peak | 7,045 | 7,080 |
| 0–5 kHz power share | 0.85442 | 0.82110 |
| 5–14 kHz | 0.13394 | 0.15410 |
| 14–20 kHz | 0.00978 | 0.02012 |
| 20–24 kHz | 0.00186 | 0.00468 |
| centroid | 2596 Hz | 2992 Hz |

Best correlation **lag 0**, `0.997821`. The two `--hash-out` files are
identical, so the guest state is untouched. Explicit legacy reproduces the
pre-change WAV **byte for byte** (SHA-256
`876a00836e90046f326a34c4303eb186ffb687b487b204573c129309992acbb3`), which is
the no-regression proof for other games.

**The band-limited file has more high-frequency energy, and that is the
point.** The boxcar was attenuating those frequencies; the new path
reconstructs them instead of folding them. A listener who expected "clean" to
mean "darker" may still find it bright — the NES output stage is only a
first-order 14 kHz low-pass, so 20 kHz content is genuinely there. If that is
unwanted, the correct next step is an **optional reconstruction low-pass after
the synthesizer**, with its own setting and gate. It is not a reason to return
to the box average, which aliases.

Cost over the same 1800 frames including WAV encoding: **14.54 s** legacy,
**14.73 s** band-limited (+1.3%). The kernel is evaluated only when the mixer
level changes, and 65 multiply-adds per change is cheap next to the PPU.

### Gates and tools

- **`cyc_console_audio_test`** — 183 checks. It now covers the in-band gain,
  both alias cases, the default mode, and machine state across all four
  {NES, Famicom} × {legacy, band-limited} combinations. Build and run:
  `tools/audio/README.md`.
- **`tools/audio/wav_compare.py`** — the game-side capture comparison: mono
  16-bit at one rate, sample-count delta within the lookahead, best correlation
  at lag 0, optional `--exact`. It exits **2** when it measured nothing;
  never read that as a pass.
- **`SDB_AUDIO_SYNTH=legacy`** (or `boxcar`) — same-binary A/B for the window
  and headless. Super Dodge Ball selects the band-limited mode at power-on;
  the engine default does not move.

### What this section does not claim

There is **no emulator audio oracle here**. The claim is against the sampling
theorem and the engine's own injected-tone test, not against another
emulator's output chain. A hardware capture or a documented reference chain
would be a separate exercise, and neither is a dependency of the feature. The
new mode is also **SDB-selected**: another game gets legacy unless it calls the
setter.

## 38. Picture filters: a CRT/composite filter and a pixel-art upscaler (2026-10-24)

Two presentation-only features, each its own mod package, applied as the last
stage of the present chain (`src/sdb_display.c`, after the diorama). Both
change the picture's SIZE, so the window's own scale must be 1 (the filter IS
the scale); both are off by default; both leave the guest untouched
(byte-identical `--frame-log` with either on, at an unchanged cycle count).

### 38.1 The CRT/composite filter (`super-dodge-ball.crt`)

The filter is RCRness's, ported from NJH-1001's fork of nesrecomp
(`runner/src/crt_filter.c` at `a546dfe`): a JVC-style phosphor mask over the
picture, mild horizontal composite bleed (red and blue bleed sideways, green
stays sharper), warm halation from bright neighbours, soft rounded pixel
envelopes, and a light Gaussian bloom. Upstream nesrecomp has no CRT filter at
all, and the fork's copy lives in the legacy function-level runner, which this
project retired — so it is vendored into `src/sdb_crt_filter.c` with one
declared modification: the replication scale is a parameter instead of a
hard-wired 3x.

The modification is for composition, not for the look. Upstream's filter is an
upscaler *and* a mask in one pass: it resamples the picture to a presentation
width and draws the JVC slot mask at 3x that. The upscaler (38.2) also
scales, so running both in series would multiply to 9x. Making the scale a
parameter lets the mask be drawn at 1:1 over a picture the scaler already
scaled; the mask geometry is then the same as upstream's either way (the JVC
cell is six output pixels wide, which is two picture pixels at 3x and two
picture pixels at 1x of a 3x picture). The beam reconstruction, which rounds
the pixel edges, is left to whichever filter is doing the scaling.

The filter's model is credited to MiSTer's JVC display preset, which the
RCRness authors describe as the reference for the mask geometry. MiSTer's own
cores are GPL and **none** of MiSTer's code is vendored, linked or
redistributed here: what is carried is a filter's implementation, not
MiSTer's.

Cost: 10.3 ms/frame at the stock picture (768x720 out), 34 ms on a 32:9 canvas
(2562x720 out). The dev tree builds at -O0 and the filter is 6x slower there;
the shipped build compiles the filter at -O3 (a per-file setting in
`CMakeLists.txt`, beside the three scalers) so the dev tree matches the release
build's order of magnitude. The window under Xvfb, 300 frames, no screenshots: 55.4 fps plain,
28.6 with the filter.

### 38.2 The upscaler (`super-dodge-ball.upscaler`)

**One feature, four algorithms, and a factor.** The package ships a single
`upscaler` feature whose `kind` option picks the algorithm — EPX, MMPX, xBR
level 2, xBR level 3 — and whose `scale` option picks the factor. It replaced
`super-dodge-ball.epx`, whose one feature did EPX at 2x/3x/4x. Four packages
would have been four declarations of the same present stage, the same
window-size warning and the same launcher row, and the algorithms differ in
**kind** rather than in quality, which is what an option is for.

**EPX** is ("Eric's Pixel Expansion", Eric Johnston, LucasArts, circa 1992),
in the rule-table form published as *Scale3x / AdvMAME3x* in Wikipedia's
"Pixel-art scaling algorithms" article; the same article publishes *EPX /
Scale2x / AdvMAME2x*, and the 2x table is Andrea Mazzoleni's. The rules are
written out in `src/sdb_epx.c` and never invent a colour: every output pixel
is one of the source's.

It was asked for as **xBRZ** first, and every xBRZ implementation in
existence is GPL (the SourceForge xBRZ project and `atheros/xbrzscale` are
GPL-3.0, libretro's is GPL-2), while this project is PolyForm Noncommercial,
which the two cannot be combined under. Aseprite, the reference home of EPX,
is GPL too. So the rules are implemented here from the published tables, the
way `src/sdb_cheats.c` implements the Game Genie scheme instead of copying
libretro's: an algorithm is not copyrightable and a published rule table is a
specification, so implementing the rules is independent work.

**EPX is 3x only.** The article's 2x table and its "4x is EPX applied twice"
are both published and neither is implemented: 2x leaves the corner rule too
little room to read as anything but a chipped pixel, and 4x (EPX applied to
its own 3x picture) rounds the intermediate pixels so the stair comes back at
the finer scale. 3x — the window's default scale — was the only factor that
read as an improvement on this picture. A `scale` choice that disagrees with
EPX is reported and ignored (`display: EPX is implemented at 3x only; the 2x
scale is ignored for it`), not silently misapplied.

**MMPX** is Morgan McGuire and Mara Gagiu's *"MMPX Style-Preserving Pixel Art
Magnification"* (JCGT 10(2), 2021), under **MIT** — the authors publish both
the complete rule set in the paper and a reference implementation in C, which
makes this the one algorithm here with a reference to check a port against
rather than only a specification. `src/sdb_mmpx.c` is a **transcription** of
that reference: the rule table is written out in the paper's ordering and the
file's header lists the deviations.

It belongs beside EPX rather than beside xBR, and that is the axis the `kind`
option really offers: MMPX never blends, so **every output pixel is one of the
source's** — 0 foreign colours on a match frame — where xBR shades along the
edge it finds. What it adds over EPX is reach. Each source pixel E becomes
four output pixels J K / L M, every one starting as E, and the rules that
then overwrite some of them read a 3x3 core and, when they need it, a ring out
to three pixels. They come in three families: 1:1 slope rules (a diagonal edge
through the pixel), intersection rules (a line meeting a corner), and 2:1 slope
rules (a two-pixel run meeting a one-pixel one). **The 2:1 family is
luma-aware**, which is what lets MMPX follow a line drawn in a colour close to
its background instead of erasing it — the case where a fixed rule table has
the least to go on.

**2x only, and it has no factor to raise.** The paper defines one output pixel
per quadrant; there is no `XBR_SCALE`-style term anywhere in the rule set, so
"4x MMPX" would be MMPX applied to an MMPX picture — a different filter, and
the finer scale undoes the rounding, which is the same reason EPX is 3x only.
`sdb_mmpx_scale()` therefore takes no factor argument at all, and a `scale`
that disagrees is reported and ignored the way EPX's is
(`display: MMPX is a 2x filter with no other factor; the scale setting (3x)
does not apply to it (the xBR algorithms honour it).`).

**Two edits, and both are departures from the reference rather than from the
paper.** (1) Sampling past the picture **clamps at both ends**. The reference's
`clamp` helper tests `min > max` in its upper-bound branch, which is constant
false, so its right and bottom ring cells (`src(x+3,y)` at the last three
columns, `src(x,y+3)` at the last two rows) read past the end of the buffer.
Clamping both ends is the paper's border rule and what the reference intended.
(2) The neighbourhood is fetched **per pixel** instead of being carried along
the row as the reference does; the cells are the same cells, so the result is
identical by construction, and MMPX is cheap enough that the reuse is not worth
the row state. The reference's all-neighbours-equal fast path is kept: it is
the paper's own default, and no rule can fire when E and its eight neighbours
are one colour, because every rule is gated on an inequality with one of them.

**Verified against the reference, and against the rule table.** The port and
the authors' C produce **0 differing pixels** over the picture interior on four
real match frames and four synthetic pictures (24,576 output pixels each,
including one with varying alpha) — the interior because at the edges the two
cannot agree, which is edit (1) above. On the rule table itself, **all twenty
rules fire on real match frames** (20/20 on frames 500, 700 and 850 of the
throw vector; 15/20 on frame 300, where the picture has less to say): a
transcription that is byte-identical on eight pictures could still have a rule
that only the reference's own test image exercises, so the rules were
instrumented and counted.

**xBR** is Hyllian's, under **MIT**, and is what xBRZ derives from. That is
the whole reason it is here: the family asked for is unavailable and the
original it was derived from is not, which is the same trade
`src/sdb_cheats.c` makes on the Game Genie decoder (published scheme, not
libretro's GPL copy). `src/sdb_xbr.c` is a **CPU C transcription** of
`xbr-lv2.glsl` and `xbr-lv3.glsl` from `libretro/glsl-shaders`, with the
copyright and permission notice kept verbatim in the file and recorded in
NOTICE.md.

It is a transcription, not a wrapper: the shaders run per fragment on a GPU,
this runs per source pixel on the CPU. The deviations are listed in the file's
header and each one is a decision, not a drift:

- **Sub-pixel positions are fragment centres**, `((o % f) + 0.5) / f`, which
  is where a fragment shader's varying lands, not the corner of the cell.
- **Sampling past the picture clamps to the nearest pixel**, which is the
  ClampToEdge behaviour libretro gives its samplers. Nothing invents a
  neighbour it cannot see.
- **The factor is a parameter.** The level-2 shader fixes `XBR_SCALE 3.0` and
  uses it in `delta = 1/XBR_SCALE`; level 3's `delta` is a fixed 0.4 and is
  scale-independent. Both are derived as raising `XBR_SCALE` in the shader
  would, so 2x, 3x and 4x are one code path and level 3's constant stays
  constant.
- **Level 3's `pix1`/`pix2` are undefined in GLSL** when no `nc` lane is true
  (the shader leaves them uninitialised). Defined here as the source pixel,
  blend 0 — which is what level 2 produces in that case.
- **The shaders' own defaults**: level 2 `XBR_EQ_THRESHOLD 15`, `CORNER_C`,
  `SMOOTH_TIPS`; level 3 `XBR_EQ_THRESHOLD 10`, `XBR_EQ_THRESHOLD2 2`,
  `XBR_LV2_COEFFICIENT 2`, `corner_type 3`.

**Three fast paths, and each is an identity rather than an approximation.**
A source pixel whose 3x3 neighbourhood is one colour produces that colour f×f
times over — `irlv0` multiplies `notEqual(e, f)` by `notEqual(e, h)` and both
are zero, so every mask and mix weight is zero. The same holds more broadly
when the gating masks (`edr` and `edri` at level 2, `edr` at level 3) come out
zero lane for lane: every mix weight the sub-pixel loop could produce is zero,
so the block is E. Both are checked, not assumed, and both were verified
**bit-identical** against a reference build with the fast paths disabled — six
level/factor combinations on two pictures, 0 differing pixels.

That last optimisation matters more than it looks: it is where two thirds of
the cost went. At 3x on the stock picture, level 2 went 28.0 → 19.7 ms at
`-O3` and then 19.7 → 6.7 ms with the mask-zero path; level 3 went 34.5 →
31.2 → 9.2 ms. The three files are compiled at `-O3` (`CMakeLists.txt`), which
is worth another third over `-O2` and does not reorder floating-point work, so
the pictures are byte-identical (measured).

**Level 2 or level 3?** Both are shipped, and the difference was judged by
running them on the same match frame rather than by reputation. At 3x they are
subtly different: level 3 rounds thin features and corners slightly more, and
reaches further from the source palette to do it — on one match frame EPX
produced 17 distinct colours, level 2 164 and level 3 257 — for 35-40% more
CPU. Neither is visibly wrong and neither has artefacts the other lacks. So
the choice is the player's (it is what `kind` is for) and no automatic "best
quality" is claimed. **Level 2 is the default**: it is the smoother of the two
at 3x on the stock picture for about two thirds of level 3's cost, and it
fits the frame budget there; EPX stays as the option for a picture that never
invents a colour, and level 3 for the player who wants the smoothest picture
and will pay for it.

Cost a frame, measured on this machine at the stock 256x240 and on a 16:9
canvas (426x240), `-O3`:

| | stock | 16:9 |
| --- | --- | --- |
| EPX 3x | 0.5 ms | 0.8 ms |
| MMPX 2x | 1.0 ms | 1.4 ms |
| xBR level 2, 2x / 3x / 4x | 5.2 / 6.7 / 8.9 ms | 8.6 / 11.0 / 14.7 ms |
| xBR level 3, 2x / 3x / 4x | 7.0 / 9.2 / 12.0 ms | 10.6 / 13.9 / 18.6 ms |

A frame is 16.6 ms, so EPX, MMPX and level 2 at 3x fit on the stock picture and
EPX still fits on a widescreen canvas; the larger xBR settings spend the budget
and the pacing loop drops frames. The window under Xvfb, 300 frames, no
screenshots: 55.4 fps plain, 39.5 with EPX on.

MMPX's cost is the rule table's own: a 3x3 core, a ring out to three pixels,
and a luma comparison in the 2:1 family, on every source pixel — about twice
EPX's per-source-pixel work for the extra reach, and still a fifth of level 2's
because it blends and reweights nothing. Its `-O3`/`-O2` gap was not measured
separately; `CMakeLists.txt` sets the same per-file `-O3` on all four filters.

### 38.3 Composition and the window-scale trap

The two features are independent and **compose**: the upscaler scales the
picture and the CRT filter masks the result at 1:1, so the picture's size is
the upscaler's factor alone — 3x for EPX, 2x for MMPX, the chosen factor for
xBR. They are not exclusive. The combination costs 15 ms/frame at the stock
picture with EPX under the mask and 6.4 ms with MMPX — more than the CRT filter
alone (10.3 ms), because the mask is then drawn per output pixel instead of per
three-pixel block — plus the algorithm's own cost from 38.2. The mask's cost
tracks the number of output pixels it visits, so it is EPX's 3x that makes that
combination the expensive one, not the algorithm under it: MMPX hands it a 2x
picture and the mask visits fewer than half the pixels. With xBR the mask is
drawn over a picture whose pixels are blends, which changes which colours it
masks but not how many output pixels it visits.

Both change the picture's SIZE, so the window's own scale must be 1 to match:
the window follows the picture (`cyc_sdl.c: apply_settings` sizes the window
from the texture) and is then multiplied by the window's own scale. Leaving
the window at scale 3 with a filter on makes the window 2304x2160 (5 million
pixels) and the game runs at a third of its frame rate. The game cannot read
the window's scale, so `sdb_display_enable_crt()` and
`sdb_display_enable_scaler()` print the warning once when the feature turns on.

## 39. The margin's clock: the capture is one frame ahead, and the depth order is by screen row

*2026-10-26. A played session (4125 frames, 16:9, follow camera, all three
mods) reported by the owner: a doubled character, a body that went missing, a
character that vanished for two frames, and a layer that flipped. Four
symptoms, two causes.*

### 39.1 The capture is one frame ahead of the picture

**THE GAME BUILDS ITS SPRITE LIST DURING FRAME N AND THE PPU RENDERS IT IN
FRAME N+1.** The capture hook at `$8483` fires inside that build, so what it
reads is frame N+1's sprite list — while the picture being presented at frame
N was rendered from the list built a frame earlier.

The margin painted what it had just captured, into frame N's picture. Its copy
of a sprite and the machine's copy of the same sprite were therefore a frame
apart, and — because the camera moves in 6-7 px steps — a camera step apart in
columns.

**THE DOUBLED CHARACTER (frame 453).** The game re-emitted object 1 with a new
pose at frame 453 and the margin drew it at once; the machine still had the
old pose in OAM (the OAM at composite time 453 holds object 1's left column at
columns 7, 5, 5, 5 — the pose from the previous emission). The margin's copy
of the same column landed at columns 4, 2, 2, 1, so the upper-left and
lower-left characters were drawn twice, three columns apart, in two poses.

**THE MISSING BODY (frames 589, 593, 621).** The prune asks "did the machine
paint this sprite?" at the part's own OAM column — and the part's column was
the *next* frame's (12) while the machine's column was this frame's (5).
Columns 12-19 were painted, by the machine's *other* sprites, so the margin
retired its copy of a part the machine was **not** holding. That part sat at
OAM X 5, inside the eight columns the PPU clips, so the margin was the only
renderer of those columns and the band lost them.

**THE FIX IS TO PAINT THE PREVIOUS FRAME'S LIST.** Every part keeps its
previous frame's values (`SdbMargin`'s `p_*` fields) and the draw sites paint
those (`sdb_margin_prev`). That is the same one-frame delay the
character-flicker mod already uses for its published list ("present the last
complete list only on the first capture frame"), and it makes the margin's
copy of a sprite and the machine's copy of it land on the same columns. A
part the game has only just started emitting has no previous value and is not
painted: the picture has no such sprite in it.

After it, at frame 453 the margin places object 1 at columns 7, 5, 5, 5 on
rows 192, 200, 208, 216 — the machine's OAM holds the same tiles at x 7, 5,
5, 5 on y 191, 199, 207, 215. Same sprite, same place.

This is also the answer to research §35's open "camera-lag term": it was never
a camera problem, it was a frame problem.

### 39.2 The retirement rule measured the silence, not the hide

The margin retired a hidden object after `SDB_MARGIN_HIDDEN_STALE` (16) frames
of **silence** — `hidden && (frame - seen > 16)`, where `seen` is the frame the
game last *emitted* the object. That conflates "the game has been hiding this"
with "the game has not emitted this", and the second says nothing about the
first.

Object 5 was emitted at frame 609 and not again until 697 — 88 frames of
silence — and the game hid it only on frames 695-698, a four-frame blink of
the kind §2.1 measures. The margin read the blink together with the silence
and retired a **live** character on the first frame of the blink, so it
vanished for two frames and came back when the game emitted it again. The same
thing at 887-888, and the same object was retired 85 times over 2000 frames.

**THE LENGTH OF THE CURRENT HIDE IS THE MEASURE** (`sdb_margin_hidden_runs`):
a hide that has been held for more than 16 frames without lifting is the
retirement, and a four-frame blink never is. Over the whole capture every
hidden run is four frames long except one hundred-frame run on the same
object (1655-1754, after which it was emitted again at 1757).

### 39.3 The depth order is by screen row, and it is not the OAM's

The margin painted its objects in **record-slot order**, which is the order the
game keeps its thirteen display records in — nothing to do with depth. Two
characters that overlap and are painted in the wrong order show one of them in
front of the other, and on a court drawn in perspective that is one character's
legs across another's face.

**THE COURT IS DRAWN IN PERSPECTIVE: THE CHARACTER FURTHER UP THE SCREEN IS
THE ONE BEHIND, AND THE ONE FURTHER DOWN IS IN FRONT.** The margin paints into
a canvas where the last one painted is on top, so it paints its objects **top
to bottom** and the lowest one wins.

Measured on the capture, frames 1756-1775: the green character's green pixels
in the band region hold at 105 from 1758 to 1773 and drop only at 1774, when
the character actually leaves the screen. The slot order had them fall from
106 to 56 at frame 1762 — the flip — and stay there.

Three sources of order were tried and two of them are wrong:

- **The game's emission order** (the order the strip walk at `$8483` emits the
  objects in) is the game's own order, but it is sorted by the team's key, not
  by the row, and the two overlapping characters come out the other way round.
  It is kept as the **tie-break** for two characters standing on the same row.
- **The display list at `$067C`** cannot be read for it at all: it is rebuilt
  every frame and by the time the compositor runs it holds only the last
  frame's additions. At frames 1761-1763 it read `0 1` and `0 1 5` against a
  picture the OAM shows twenty-odd sprites for.
- **The OAM** is the same order as the emission for the objects the machine
  actually drew, but an object the game culled has no slot at all, and two of
  those overlapping in the right margin come out in an arbitrary order — which
  is the far-right pair at frame 1770, where it swaps.

**AN OBJECT THE GAME DID NOT EMIT MUST NOT BE SORTED AS IF IT WERE.** A first
version of the row sort kept only the objects the game emitted and put the
rest last — and "last" means *in front*, so a character the game had not
emitted that frame was drawn over the ones it had, and the layering flickered.
Every object with parts goes in the sort; the emission order only breaks the
ties.

### 39.4 Two traps in measuring this

**THE GREEN-PIXEL COUNT IS A POSITION MEASURE, NOT A LAYERING ONE.** It was
read as the latter for a while, and it made the margin's order look right when
it was wrong: the green character's torso tile moves off the machine's left
edge as the camera pans, so the count falls with the position even when
nothing about the layering changed. Read the layering on the machine's own
picture — the same run with `--margin-sprites 0` — and on the frames where
both characters are still inside it.

**A WINDOWED CAPTURE AND A HEADLESS REPLAY OF THE SAME VECTOR ARE NOT THE
SAME MACHINE** (AGENTS.md), so the pre/post comparison has to be two windowed
captures. They are byte-identical to each other, frame for frame, which is
what makes the comparison worth anything.

### 39.5 The gates

The four symptoms are all frame-to-frame artefacts, and the instrument that
sees them is the **frame-to-frame difference of the margin's own contribution**:
the difference between a run with the margin sprites on and the same run with
`--margin-sprites 0`, which is what the margin added to the picture.

| symptom | frames | before | after |
|---|---|---|---|
| doubled character | 452 → 453 | 169 px | **0** |
| body missing | 588 → 589 | 55 px | **0** |
| body missing | 592 → 593 | 42 px | **0** |
| body missing | 620 → 621 | 40 px | **0** |
| character vanishes | 694 → 695 | 384 px | **0** |
| character vanishes | 886 → 887 | 397 px | **0** |

The layering is not a frame-to-frame artefact — it is a steady state that
flips once — and it is read on the green-pixel count across a window
(39.3) or on the machine's own picture.

**`tools/widescreen/margin_delta.py`** reports the margin's contribution per
frame; **`tools/widescreen/cmp_captures.py`** compares two captures frame by
frame, which is the pre/post instrument the margin's recorded baselines cannot
be; **`tools/widescreen/layer_order.py`** checks the paint order against the
rule in 39.3, off the `r=` row the `sdbw` line now carries.

The machine's own 256 columns are still untouched — `native_cols.py` reports 0
pixels inside the run and 0 failures — and the duplicated-part audit still
passes. The margin's capture and off-edge counts are unchanged, so the guest
never saw any of it.

## 40. The win transition: a tile index is only art together with its CHR bank

**The symptom** (a played windowed session at 16:9, all three mods, the game's
win sequence): from frame 1507 the three characters parked off the right edge
paint as scattered meaningless debris, and the ball region garbles for a few
frames. The user asked for the trio to "play the same animations as the
characters on the left (if that is possible) or not be shown at all".

**The root cause was in OUR caches, not the guest.** Both presentation layers
hold a tile INDEX across frames — the margin's parts for parked objects
(the Bean Ball lesson: they survive long past the object) and the flicker
mod's published list (one build behind by construction). An index is only a
tile together with the CHR bank the mapper had when it was captured: the blits
resolve indices against the LIVE CHR through `cyc_render_chr` at draw time.
MMC1 is free to remap CHR, and the win transition does: measured at
present time (the compositor margin pass), the whole-window CHR hash moves
seven times in 2300 frames — **109–156** (title/team-select), **1507** (the
transition: sample `$00C0` `$20`→`$FF`, `$0A50` `$C0`→`$FF`), **1869–74**,
**2222–30**. The roster also changes wholesale at 1508, and objects 6/7/8 are
never emitted again — their parts keep indices from a bank the machine no
longer means.

**One trap that cost the first build: SAMPLE ONCE PER FRAME, AT A FIXED
PHASE.** The first implementation sampled the fingerprint at every capture
and every draw-site read, and measured an epoch a frame — 19 changes over a
600-frame stock sweep, nothing after 51 but the fixes presented as churning.
Mid-frame the mapper is mid-juggle: an emit-site sample and a present-time
sample in the same frame see different states. `sdb_chr_sample()` is now
called exactly once, from `sdb_frame_begin` before the guest runs — the
settled end-of-previous-frame state, which is what "the context the picture
is rendered under" means — and everything else reads the counter. It then
stays silent through **2950 frames of all four stadium vectors** and lands
inside each of the seven measured windows on the played session.

**The mechanism** (`src/sdb_host_extras.c`): `SdbSprite.epoch` /
`SdbMargin.epoch`/`p_epoch`, stamped from the counter at every capture and at
the frame-begin copy (p_epoch pairs with p_tile as epoch pairs with tile).
Consumers refuse an old-epoch capture at every site its tile is consumed —
one predicate per site, and **the JSON reporter gets the same guard**, since
it mirrors the draw site: frame-begin retirement (parts leave the store),
the compositor margin loop, `sdb_ws_margin_pass`, the prune, and the
published-list filter in `sdb_present_base`. The refusal line is traced
(`sdbE f= …`), refused list entries and part retirements are counted by
frames in the trace and only two totals go to the exit summary.

**The flush half is as load-bearing as the filter.** When the epoch moves,
the frame-begin copy retires every part stamped under the dead context, so
the prune, the reconcile vote and the ownership map never again ask questions
of indices that no longer mean anything. A fresh capture re-stamps and the
part comes back within its emitter's build cadence — the re-emitted objects
0/1/2 need one build.

**The all-dropped fallback is not a nicety.** At 1870–71 the guest re-emits
its whole list on the new bank, so every published entry is refused: replacing
the native 256 with an empty sprite layer would have punched every sprite out
of the picture, and returning an all-background picture in stock width would
have blanked the screen at a menu. `sdb_present_base` instead stands the MOD's
layer down (`count = 0, redraw = 0`) and presents the machine's own picture —
the engine buffer in stock width, the compositor's output on a wide canvas,
whose native 256 hold the machine's sprites by contract. Two frames, then the
mod comes back whole.

**What the machine does at the switch is authentic and is left alone.** For a
frame or two its own OAM still holds old-bank indices, so its own picture
garbles transiently at 1507–08 — that is the guest's behaviour, and the
compositor must reproduce it faithfully. The guards below the machine's own
layer decline to ADD a stale copy of it.

### 40.1 The acceptance gates

- **Guest untouched**: `--frame-log` byte-identical pre/post on `sdb_sweep`
  (1200 frames) and `sdb_throw` (3000 frames, the 381,900,012-byte log), at
  an unchanged cycle count to the digit, with the three mods enabled
  (`captured`/`off-edge` also identical on the played windowed replay).
- **Windowed A/B**: two windowed replays of the same schedule with the recipe
  in `tas/vectors/sdb_win.input`'s header — one on the build before the fix
  (checkout its parent revision for a re-run after commit), one after —
  compared frame by frame over the presented PNGs. 1669 of 2300 frames
  byte-identical; every difference is one of — 4 px of the HUD
  corner at 158–161; the parked trio's garbled debris (643 px steady, margin
  columns 302–416) from 1508, gone; the 1870–71 whole-list refuse showing the
  machine's own picture for two frames; 276 px at the margin's far edge after
  the 2225 change. Nothing near the left characters, the seam or the composited
  background moved. Two post-fix replays of the recipe are byte-identical to
  each other over all 2301 PNGs, and reproduce the exit counters to the digit
  — but only at the pinned capture resolution: unpinned (fullscreen scale)
  the pacing loop presents 1225 of the 2256 composed frames and every
  counter halves with them, which is the known `--present-out` trap, not a
  property of the fix.
- **Counters**: `drawn` down 79921 → 57137 — exactly the garbled parts the
  fix stops painting; `peak 72`, `backstop 0` unchanged; the page-clear
  withholding drops 8253 → 3021 for the same reason (those entries now die at
  the epoch filter first: 5337 refused ≈ the 5316 the page-clear gate used to
  withhold).

**What the user gets** matches their second preference: the trio is not shown
at all during the sequence. "The same animations as the left characters" is
not possible — the guest never emits the trio again, so there are no frames
of anything left to draw; drawing anything else would be inventing the
sequence. A frozen last frame (resolve the captured indices against a cached
copy of the old bank's bytes) was considered and is not implemented: it adds
a CHR snapshot cache for a cosmetic-first impression that only changes how
long a dead sprite lingers.

## 41. The Japanese original: same engine, five hook sites moved, byte-identical gates

The Japanese cartridge is not a separate game. It is the same MMC1 board, the
same PRG/CHR split, the same `$0200` OAM layout, the same `$0618` display
records, the same code in 19.96%-different bytes. The interesting thing is
*how* different, because that decides what needed to change in this project.

**19.96% of the payload differs.** Bank 5 — the whole sprite system
(`$8116`/`$8200`/`$8231`/`$8338`/`$8483`/`$84B6`/`$8302`, the ten sites the
character-flicker mod hooks) — is byte-identical apart from 31 bytes of tables
at `$84F5-$853F` and `$8299` (team/skin palettes). Banks 3, 4 and 7 are
shifted by localization data sizes: bank 4 by -$D0, bank 7 by +$6D from
`$E34A` onward, bank 3 by -0x1A from `$9699`. The routines themselves are the
same instructions, verified by disassembly at each pair.

**Five hook sites move; seven do not.** All twelve sites' 10-byte content
keys are identical between the cartridges, so the crc32 values in
`src/game.jp.toml` are the same numbers as `src/game.toml`:

| Site | US → JP | Bank | What it is |
|---|---|---|---|
| `$A2F7`→`$A227` | 4 | OAM cursor bump (character emitter) |
| `$A330`→`$A260` | 4 | OAM cursor bump (second strip emitter) |
| `$96B9`→`$969F` | 3 | floating damage-number bump (ADC #$08) |
| `$A394`→`$A2C4` | 4 | block-copy per-sprite advance |
| `$E378`→`$E3E5` | 7 | display-list cull target ($E34A → $E3B7) |

**The fix is to resolve hooks by content key, not by address.** `src/sdb_host_extras.c:3887`
calls `sdb_site_addr(crc, fallback)`, which scans the program's own declared
`cyc_native_hook_sites[]` for the site with the matching crc32 and returns
its address. The constants stay as the fallback: a build whose `game.toml`
declares no such site is a misconfiguration, and `cyc_hooks_validate` refuses
it loudly rather than binding a plugin to whatever happens to be at that
address. Two plugins share site `$8231` — a site with an `id` would accept
only one — so content-key resolution was chosen over `id`-based binding.

**The camera clamp is identical.** The JP cartridge has the same
`$A6AF`/`$E6AB` instruction sequence: `LDA #$28 / CMP $61 / BCC` for the left
bound, `LDA #$E0` for the right, i.e. `$C3` clamped to `[40, 224]` with the
same one-sided behaviour. Measured `$C3` range over 3457 in-match samples is
`[32, 216]` on both cartridges, so every widescreen constant (`SDB_WS_CAM_MIN`,
`SDB_WS_CAM_MAX`, `[40,480)`) applies unchanged. This was verified by
disassembly — the instruction sequence is byte-identical.

**The mod packages need a `[[target]]` per cartridge.** A build's mod identity
is the payload CRC-32 of the ROM it was compiled from (`CYC_MOD_ROM_CRC32` —
`689971f9` for USA, `62c67984` for JP). The engine's `mod_runtime.cpp` checks
each manifest's `[[target]]` against the running binary's identity, so a JP
build reports every feature as unsupported until the package names both
cartridges. Six packages, each gained one line: `rom_crc32 = "62c67984"`.

**The cheat file is named after the ROM.** `sdb_cheats_load_default()` builds
the default path from `cyc_native_display_name`, so a JP build looks for
`cheats/Nekketsu Koukou Dodgeball-bu (Japan).cht` and gets an empty menu when
there is no such file, instead of arming USA RAM addresses (`$058B:FF`,
`$043B:00`, etc.) into a Japanese game where those addresses mean other
things. The USA name and the shipped file's name are the same string, so
nothing changes for the USA build.

**What the gates say.** Same vectors, same `--ram-init zeros`, same
`--present-every 1` as the USA baselines:

- Gate 1 — `--frame-log` over 1200 frames of `sdb_sweep` is byte-identical
  with the presentation mods on vs off (flicker culling off).
- Gate 2 — `native_cols.py` on JP with flicker **on**: 0 own-run pixels
  (identical to USA). Flicker **off**: JP 21, USA 116 — both broken, the
  documented ownership-map/layer interaction, not a JP regression.
- Gate 3 — `margin_track.py` on JP: 1 `cshift` on 800 frames (USA reads 20+
  on the same window).
- Bounds gate — 0 frames carry ink past `[40,480)` at 16:9 on JP.
- Layer order — 0 of 800 frames out of order on JP.
- Anchor gate — PASS at 32:9 on JP (one anchor value, 0 court-off-picture
  frames, machine's 256 columns identical on 770/770); positive control
  correctly FAILS against the follow capture (12 anchor values).
- `drawn`/`off-edge` byte-identical between `camera = locked` and
  `camera = follow` on JP (52540 / 2112), as the anchor contract requires.

**The launcher verifies the ROM this binary was built from.** Each binary
bakes in `CYC_LAUNCHER_ROM_SHA256` — the payload SHA-256 of its own
cartridge — and the launcher hashes the picked file's payload and compares.
`build-jp/nes_game` + JP ROM = "ROM verified"; the same binary + USA ROM,
or `build-cycle/nes_game` + JP ROM, is `LNG_ROM_WRONG`. A build cannot run
the other cartridge through the launcher, and it should not: the mod identity
is the build's own payload CRC, which is why each package needs a
`[[target]]` per cartridge.

**A Japanese 4-player code exists; a Japanese cheat file did not.** `GEUOLZZA`,
an 8-char Game Genie code, enables the hidden 4-player Bean Ball mode on
either cartridge (documented on The Cutting Room Floor and in OpenEmu's
FCEU-Core source). It is in `cheats/Nekketsu Koukou Dodgeball-bu (Japan).cht`.
No health, lives or score codes exist for the JP cartridge in any public
database; the USA file's thirteen RAM addresses are deliberately not carried
over.


## 42. Runtime translation: the font, the strings, and the HUD's RAM buffer

The English-selection feature (`src/sdb_text.c`) changes the game's text
without a rebuild. There are exactly four places to reach it, and the
roster frames out which one reaches what — the plan varies per population.

**The font and the kana map.** CHR bank 0 is the text bank. Its kana run
runs `C5=あ … F2=ん`, then `F3=っ F4=ゃ F5=ゅ F6=ょ` (the small
kana), `F7` is two small dots, `F8` a small circle, `F9` two white
vertical bars (a bracket), `FA` a white "C"-ish shape, `FB` a "C",
`FC` a colon (two dots), `FD` a white 1, `FE` a white 2, and `FF` is
mostly blank with two grey pixels. `C0–C4` are graphics, not text. This
map is OURS (measured by rendering the cartridge's own bank-0 tiles to an
image and reading the glyphs off); no tile bytes moved into the tree.

**Population sizes, reads-visible only.** A `--frame-log`-read context
over `sdb_sweep` carries per-frame kana text at these counts: round 1,
85; round 2, 21; round 3, 9. Per-team, 12 (all SPRITE — sprite-only).
Dialogue from an OAM scan, 24. Scoreboard, 18. Menus, 91. Round-end,
8 (frame 0 only). Round 3 reads blind by design: its own read drops the
last frames. Round-end is frame 0 only because its entries live outside
every other frame.

**Which path reaches which string.**

1. **`cyc_mod_apply_cart_data_payload()` refuses the strings.** The font
   patch through it is clean (CHR is past the PRG code map). The roster
   strings are not: the bytes that name players — `$11C3A` くしお,
   `$11C3F` ひろし, `$11C44` こびし, `$11C49` こびしゃ, `$11C4E`
   くしお, `$11C53` こびしゃ — sit in **221 code bytes in the
   `$11C00–$11D00` window** and the payload check refuses any byte the
   map folds to code. Rule: read the frame log, not the sidecar
   offset layout, before reaching for the payload.

2. **`cyc_mod_set_prg_read_override()` reaches strings the code map
   folds.** Its hook wraps `hw_bus_read()` and `hw_read_rom()` and covers
   reads the recompiler folds to constants. That is upstream's PR #69
   substitution contract: `hw_bus_read()` covers the runtime-derived
   addresses, `hw_read_rom()` the folded ones, so a string the ROM read
   shows through both sites works on mapper-1 cartridges and on
   owner-verified whole-ROM payloads. The substitution is **bank-safe**
   at the mapped `$8000-$BFFF` window and only that window: it matches
   the mapped offset AND the original byte, so a bank switch cannot
   apply the code to a different bank's same address.

3. **The PPU write hook (`cyc_mod_set_ppu_write_hook`) can only observe.**
   Storage `hw_ppu.c:51-52`, call sites `2030-2031` for `$2006` and
   `2039-2040` for `$2007`, `!hw_isolated`-gated: the value is passed to
   the observer but not returned, so translation here means rewriting
   CIRAM *after* the game's own write — which forces the
   `cyc_mod_ciram_upload` timing problem below. Within the frame this is
   wrong whenever a game site re-writes a text element later; uploading
   at **frame_end** survives only where the game does not repaint. That
   split is exactly what the captures showed (frame 100, the team-select
   screen, carried nothing; frame 300, the match HUD, was visible on
   every sprite row: same glyph work two screens apart).

4. **`cyc_mod_ciram_upload()` is a good primitive but not safe to own.**
   `cyc_mod.c:228` — refuses inside isolated scopes (`s_open`), requires
   `cyc_ppu_ciram()`. The rendering side reads `ppu.ciram` directly, so
   an upload reaches the renderer even before `ppu_state_reloaded()`, but
   every game write lands on top of it.

**The SIGSEGV that ended the PPU-hook route.** `sdb_text_frame_end`
called `cyc_ppu_ciram` — declared in `cyc_core.h`, not in the
`cyc_mod.h`/`cyc_recomp.h` pair the file included. Implicitly declared as
returning `int`, so the 64-bit `uint8_t*` was truncated to 32 bits and
the run crashed at `sdb_text_frame_end+224` reading `0xffffffda`-derived
addresses. gdb: `rbx=0x55e2fbb0` (the truncated low 32 bits of a real
pointer), `rax=0xffffffda`. The fix was one include; after that the run
is stable to exit 0 (401 presented frames over 400), the frame log via
`--frame-log --frame-log-frames 0:1199` writes real CYCFRAME-v2
snapshots (34,625,612 bytes over 400 frames, not 0-byte files), and the
English build runs clean against headless stock-JP.

**Strings are placed by rewriting CIRAM at the positions the Japanese
occupied, and the names do render — the slot claim was wrong.** The
rewrite writes each English name into the same nametable cells the kana
run used (`row*32 + col`), so `MASAHIKO` (8 letters) lands at row 18,
columns 2-9 and is fully visible on screen; the constraint is not "cannot
place", it is that the English extends past the kana run's columns into
whatever the row holds next, which is why the longer names overran (the
`MASAHIKO`/`IKO` overlap at frame 360). A substitution at fixed positions
is what this build does, and it is a layout question — how far the
English runs before it collides with the health bar, the score, or the
next name — not a hard "5 tiles max". ROM hacks have been solving the
same problem for decades with variable-width fonts and re-laid-out
text boxes; this project's approach is the simple fixed-position
substitution, and where the English fits it renders cleanly, where it
does not it overruns. The names sit at PRG offsets `$11C3A`, `$11C3F`,
`$11C44`, `$11C49`, `$11C4E`, `$11C53` (team A) and `$11C58`…`$11C71`
(team B) — **5-byte strides** in the ROM table, which is the kana run
length, not a tile budget.

### 42.1 The match HUD is a RAM buffer copied to the nametable, so a CIRAM write alone loses the race

**The engine composes a frame's picture and only then runs `extras->frame_end`**
(`cyc_session_frame_end()` calls `cyc_render_frame_done()` first). Anything
written to CIRAM there survives until the game's next vblank write, which lands
on top of it before the *next* frame is drawn. Most screens are drawn once from
ROM and never touched again, so the CIRAM write is the whole story for them. The
match HUD is not.

**The game holds the whole HUD row in a CPU RAM buffer and copies it back every
four or five frames.** The buffer sits in the stack page, one 36-byte entry per
team row: a marker at `$010A` (`$FD` = the ball carrier, `$FB` = the captain),
the name at `$010B`, a `$00` terminator, then the health bar (`$F9` × 5, `$FA`
last). The six names are at `$010B` KUNIO, `$0119` RIKI, `$012B` HIRO, `$0139`
TOORU, `$014B` KOSHI, `$0159` AKIRA. The text bytes are written **once** (frame
354 of the played session below) and then only copied; only `$0100/$0103/$0106/
$0107` change per frame, and the markers change when the ball changes hands.

**What that looks like on screen is a flicker between two kinds of wrong.** The
copy puts the Japanese run back, and because the English runs longer than the
Japanese field it also drops the English's last character. Measured on a played
16:9 session (603 frames, `--present-every 1`), counting the frames each name
was pixel-exact English: **KUNIO 188/240, TOORU 188/240, KOSHI 189/240, AKIRA
189/240, RIKI 240/240, HIRO 240/240**. The two that are clean are the two whose
English is no longer than the Japanese run, so they have no tail cell to lose.

**The zero-code proof that the buffer is the cause.** Freezing the name field
with a cheat — `--cheat "010B:DA;010C:E4;010D:DD;010E:D8;010F:DE"` writes
"KUNIO" into the game's own copy every frame — takes KUNIO from 188/240 to
**240/240**. Nothing else changed: same binary, same vector, same mods.

**So the substitution has two halves, and the sidecar says which lines need
both.** A line may carry `@<ram>`:

    NT <nt> <row> <col> [@<ram>] = <len>:<crc32> | <English>

and the frame-end hook then writes the English into the game's own copy as well
as into CIRAM. Each line carries the **length and CRC-32 of the run the game
wrote**, not the tiles: the repository holds the number, not the cartridge's
text, and the CIRAM gate hashes the cells and compares, which is the same
every-cell test with none of the bytes in the tree. The poke is gated twice, and both gates are needed: CIRAM must
still hold the Japanese run (otherwise the game has not redrawn the row and the
buffer already says English), and the buffer must still hold it (otherwise the
row has been re-used and poking would put a stale name on it). `@` is emitted by
`tools/text/mk_sidecar.py` only when the run is found in RAM **exactly once** and
is preceded by a non-glyph byte — the buffer entry is `[marker][run][0]`, so that
is the structural test that separates a text buffer from a coincidental match.
Measured: **the six HUD names are the only runs in the whole cartridge that have
one**. The mode-select, difficulty, stage-card and roster runs appear nowhere in
RAM, which is what "drawn once from ROM" means operationally.

**Gates.** Windowed replay of the played vector: all six names **240/240**;
KOSHI and AKIRA 239/240, the single miss on frame 360 — the match's first frame,
before the game has drawn those rows. Guest untouched: **cycle counts identical
on all 603 frames**, OAM, palette and audio identical, CPU RAM differing at
**exactly 28 bytes** (the six name fields) and CIRAM at exactly the declared
cells, **0 cells outside them**. The CHR font patch's own effect outside the
declared cells is **36 pixels on one frame** (f=355) — so in that capture every
kana on screen is inside a declared run.

**A consequence worth stating, because it is the design's cost:** the font patch
replaces the kana glyphs wherever they are used, so any kana the sidecar does not
cover renders as a Latin letter. The Japanese cartridge has no spare 41-tile
blank run to put a second alphabet in (the largest blank run in its CHR is 19
tiles), so coverage is what makes the picture clean, not the font.

**Blind spots the frame log does not carry.** Round-3 reads blind by
design (the capture drops the last frames past it). Round-end's 8 entries
survive only at frame 0. And the package manager (`nes_mod_runtime_*`)
refuses per-hook installs whenever a **RAM read policy hook** is already
installed — the unrestricted way to hand a per-string get in at
`mod_runtime.cpp:1435` is to lift the shared pointer handling up one level
from the free function's own form, and to coordinate with the cheat
engine's `cyc_cpu_ram_read_policy` (also a policy hook of the same type,
`cpu6502.c:9` with its only call site `cpu6502.h:56` in the true operand
path). The contract `cyc_cpu_ram_read_policy` enforces is what
`cpu_ram_read_value` mirrors: only the instruction's own RAM data
operand may change; instruction fetches, dummy reads, RMW and I/O are
untouched — **an instruction-scope constraint, not a RAM-value one.**
None of `content_test.c`'s stages registers it (its registration path
runs the free function), and the only other user is
`tests/native_interval_probe.c:255`.

### 42.2 The opponent screens: stage cards, the VS line, the rosters, and the opponent HUD

The player's own screens were the first population; the opponent's are four more,
and they are the same mechanism with a different hazard each. Every entry in
`text/sdb_text_jp_en.txt` is still one nametable substitution; what changed is
the **match test** and the **font metric**, and both were wrong in a way that
only these screens could show.

**The seven opponents, and where each name appears.** Stage card row 14, the
team-select VS line row 9, six roster rows (14-19) at column 18, and three
match-HUD rows (2-4) at column 17. The column *moves with the name's length*
on the card and the VS line, because the game centres those: five cells for
ENGLAND, seven for ICELAND. The roster and the HUD are fixed columns.

**A run is matched strictly on the Japanese side, and from its first cell on the
English side.** Both halves of that cost a real bug, and both are the same
coincidence: **tile `0xD0` is both the letter `A` and the kana し**, because the
font patch writes Latin over the kana run rather than into a blank one.

1. **Loose matching on the Japanese run wrote JAMES over the India card.** The
   original test accepted a cell if it matched *either* the Japanese run *or*
   the English, blank tolerated anywhere, one hit enough. `INDIA`'s final `A`
   is tile `0xD0`; the England roster's じえむす starts with し, which is also
   `0xD0`. So the India entry found one hit in the England roster's cells and
   five blanks, decided it still belonged, and wrote its English there —
   measured on the India stage card at frame 3481, which read `··INDIJAM`
   instead of `··INDIA`. The Japanese side is now **strict, every cell
   including blanks**.
2. **Loose matching on the English side wrote "INDI" onto the England roster.**
   The mirror image, same tile: the India entry's tail `A` matched the し that
   starts じえむす, so it wrote from its first cell over the England roster's
   blank column — measured at frame 1844, `r14c12` read `··INDIJAMES·`. A run
   starts where it starts, so **the English must match from cell 0**; blank is
   tolerated only *after* the run has started. The tolerance exists because the
   game rewrites its own padding cells (it clears the blank column before the
   difficulty list every frame, which punched a hole in `NORMAL` and then never
   re-armed once the test demanded the English be intact).

**The Latin glyphs sit in rows 0-6 and leave row 7 blank, because the game's own
font does.** The roster stacks its six names on an **8-pixel pitch** and so does
the match HUD (rows 2, 3, 4), while the menu screens use 16. A glyph that used
row 7 therefore touched the row below it, and six names read as one merged
block: measured on the England roster, "KUNIO" ended in exactly the columns
"HIROSHI" began in and the two joined into a continuous vertical bar. The kana
the font replaces occupy rows 0-6 with row 7 empty, so matching that metric is
what makes the substitution sit in the layout rather than on top of it. The
glyphs are 5 pixels wide (bits 6..2 of the byte) for the same reason.

**The position digits beside the roster names are sprites, and their column is
fixed.** Measured at frame 1847: six digit sprites at `x=88` (column 11) for the
left column and `x=216` (column 27) for the right, **on every row, whatever the
Japanese name's length is** (3-5 kana). So the left name field is columns
2-10 and the right is 18-26 — nine cells each — and the longest name in either
field, `MITSUHIRO`, fills its nine exactly and abuts the digit. That is the
game's own layout, not a choice here.

**The match HUD's field is five cells, and that is a property of the game's
buffer.** `$010B` (and each of the five others) is followed by the health bar,
so the row holds five text cells before it; the roster shows the full name and
the HUD shows the first five letters. The markers at columns 2 and 16 are
outside the poked field and stay as the game drew them.

**The mirror match is the one case the RAM search cannot resolve.** At frame
12840 both teams are the player's own, so `KUNIO` exists twice in RAM and the
generator's "found exactly once" rule declines both. A seventh element on a
`TRANSLATIONS` entry forces the address instead (`$0119/$0139/$0159` are the
right column's buffers), because two hits there are not ambiguous — they are the
answer, and the entry says which column it is.

**Gates, on the 12,860-frame reproduction of a played 16:9 session** (flicker +
widescreen catalog, the session's three cheats, `--ram-init zeros`):

- **CIRAM: 0 cells outside a declared span, over all 12,860 frames.** Every
  differing cell between the Japanese and English runs is one the sidecar
  declares — this is the gate that would catch another collision like the two
  above.
- **Picture: 0 pixels outside a declared 8x8 cell, over 1,900 frames**, compared
  against a run with the font patched and **no** sidecar. The font patch alone is
  therefore the only picture change outside the strings.
- **Guest: cycles identical to the digit** (`382974871`), OAM and palette
  identical on every frame, CPU RAM differing in **29 bytes** — the six five-cell
  name fields, one cell happening to hold the same byte in both.
- **Japanese mode is untouched: 300/300 frames byte-identical** (CIRAM, picture
  and RAM) to the run before this work, and no `text:` line at all.
- **Widescreen presentation** of the same run: 1855 composed, 1 pillarboxed
  (frame 0), seam diff 0 px, `margin sprites: 71777 drawn, peak 73, backstop 0`.

### 42.3 The match HUD is every name of every team, in every row

The HUD shows **three of a team's six players**, picked by the random roster and
in whatever order it picked them, so any name can turn up in any of the three
rows. Translating the three a match happened to show is therefore not a
translation but a sample, and a played 33,500-frame capture is what shows the
cost: England, Iceland, USSR and America each had names that never reached the
HUD once, and the mirror match had none at all. The table is **6 names x 3 rows x
9 teams x 2 columns = 324 entries** — nine identities, the eight opponents and
NEKKETSU again for the mirror, in either HUD column — against the 30 the seven
matches happened to produce.

**The left column is not only the player's team.** In 1P it always is —
NEKKETSU — which is what the first table assumed. In a VS match each player
picks, and they may pick the same team; when they do, both columns carry the
same runs but only NEKKETSU had left-hand entries, so the left team name, the
six roster names and the three HUD names rendered as kana-as-Latin while the
right read English. The VS *team-select* screen had the same gap one screen
earlier: the left team name on row 9 and the left roster at column 2 were
covered for NEKKETSU only, so any other team chosen by player 1 showed kana.
Both columns now iterate the same nine identities, because the HUD run is the
roster's run and a roster cell names the team whichever column displays it.
`mk_sidecar.py --left` adds the VS left column and the missing left HUD lines by
copying the gate from the sidecar's own right-hand line — the same run at a
second cell, which is why it needs no capture and changes no existing CRC — and
`find_untranslated.py` reports 0 uncovered runs in rows 0-29 on the VS
team-select screens.

**The HUD's run is the roster's run, cell for cell.** Measured on the JP capture:
`$010B` holds `e4 d6 df ef` for MITSUHIRO and roster row 19 column 2 holds those
same four tiles; `$0119` holds `d0 f7 c8 e5 d1` for JAMES and roster row 14
column 18 holds those five. The game copies the name out of the same table the
roster screen draws from. Each HUD entry therefore takes its gate from **the
roster cell it names** (the `src` element in `tools/text/mk_sidecar.py`) instead
of repeating a hash, and its run length is measured there.

**That is also what makes the two screens agree, which is the point.** A HUD name
is written as `roster[:n]` — a **prefix**, never an abbreviation — so the roster
can only ever show the same name or a longer one. The rule exists because it had
been broken: the roster said `MICHAEL` and the HUD said `MIKE`. `KOUSHI` in the
roster against `KOSHI` in the HUD was the same disagreement wearing a different
shape, and `KOUSHI` is now `KOSHI` on both screens — six letters do not fit a
five-cell field, and no five-letter prefix of `KOUSHI` is a word.

**The field is five cells, and the two columns' buffers differ.** The left buffer
holds `name 00 f9 f9 f9` (the bar's tiles follow the name); the right one holds
`name 00 00 ...`. Both are left-aligned, at columns 3 and 17, so a five-letter
name ends at column 7 / 21 and the bar begins at 8 / 22. The English is written
over `max(run, english)` cells like every other entry, so a five-letter name over
a four-cell run replaces the run's `00` terminator and **not** the first bar tile
— which is exactly why no HUD name may exceed five characters, and why the
generator refuses one that does.

**The gate is a simulation of the unit, not an inspection of the picture.**
`tools/text/check_translation.py JA.bin EN.bin` takes the same input vector run
twice — once as the Japanese build, once with `--language english` — and
rebuilds the English CIRAM from the Japanese one by applying the sidecar exactly
as `sdb_text_frame_end()` does: for each entry in file order, if the Japanese
cells hash to its `len:crc32`, write its English and zero the rest of the run.
Anything the English log shows that the simulation does not is a failure, and so
is a declared write that did not land. CPU RAM is the same test over the `@<ram>`
buffers; cycles, palette and OAM must be identical. Over the full 33,500-frame
played vector: **0 CIRAM cells off the simulation**, 991,441 cells written
(29.6 a frame), 881,010 RAM bytes — all inside a declared buffer, none deferred
— and identical cycles/palette/OAM. It caught a real mistake on the way in: the
first version compared the sidecar's ASCII against the nametable's tile indices
and reported every translated cell as wrong, which is why the tool maps the
English through the same `0xD0=A` table the unit does.

**Coverage is a separate question, and the played vector answers it.** A cell
that holds kana in *both* logs is a run the unit never touched — and in rows 2-9
(the game's text zone) there are none over 33,500 frames: the only survivors are
the boot screen's power-on CIRAM pattern at frames 0-2 and the title screen's
logo at frames 80-81, both graphics. Rows 10-29 add only row 25 at the same
frames. So no Japanese text survives the capture, which is a stronger statement
than the sidecar's own entries can make.

### 42.4 The Bean Ball and two-player menus, and the difficulty values

The 33,500-frame played vector reaches the story-mode flow, and over that vector
no Japanese text survives (§42.3). Five recorded short vectors from play sessions
reach the screens it never shows, and they do:

- `tas/vectors/sdb_jpdiff.input` — the stage menu transition that shows the
  difficulty line (DIFF: EASY layout at frame 264, and the DIFFICULTY wording at
  frame 501);
- `tas/vectors/sdb_jpstage_normal.input` / `tas/vectors/sdb_jpstage_hard.input` —
  the stage cards with the difficulty value ふつう (NORMAL) and むずかしい (HARD);
- `tas/vectors/sdb_jp_beanball.input` — the Bean Ball menus (the club-activity
  header, the NEKKETSU KOUKOU stage card, the character-select header and the
  six player names on both sides);
- `tas/vectors/sdb_jp_vs2p.input` — the two-player mode menus (the header at
  row 3, the eight stage names on both sides, and the right-hand column of the
  mirror match, which is the player's own team).

All five are recorded vectors from windowed sessions, committed so the screens
stay reproducible. **Headless JA frame-logs of these short menu vectors do
reproduce the users' screens** (unlike the long match vectors, §33's divergence
does not bite here), which is what makes them gateable without a person at the
keyboard.

Measured on the JP build's `--frame-log` of each (the runs use
`--cheat '043B:00;0403:00;03CB:00'`, the same flags the captures were recorded
with — a baseline without them is a different machine from frame 858). The
entries are now written; the numbers and the shapes below are the measurement,
not a plan.

- **The stage-card difficulty line.** The old 10-cell
  `NT 0 26 10 = 10:af7ce8f0 | DIFFICULTY: NORMAL` was dead: the 5-cell
  `NT 0 26 10 = 5:91b2f643 | DIFF:` entry ran first and rewrote cols 10–14, so
  the 10-cell gate could never match again. The label is now `DIFFICULTY`
  (owner's request), **right-aligned to end at col 14**, with the value still
  starting at col 17. The unit only grows a run to the right, so the entry
  starts at **col 5**: the five blank cells before the Japanese label are part
  of the gated run (`10:b41a6928`). That is stricter, not looser — the padding
  must still be blank — and it is the only way to grow leftwards with the
  one-run primitive. The three values are the same runs the frame-70 layout
  uses, so their CRCs are the ones already known: EASY `4:5b43c52c`, NORMAL
  `3:84c13c38`, HARD `6:3768e269`, each added at col 17. Measured:
  `DIFFICULTY  NORMAL`, `DIFFICULTY  HARD`, `DIFFICULTY  EASY`.
- **The Bean Ball menus** (`sdb_jp_beanball`): the header at row 3 is measured
  as **one 21-cell run** from the decorative icon through the trailing
  player-count glyphs (`21:904723e4`). The shorter 15-cell kana group left an
  orphan `PLAY)` on the row; the whole line is written as `CLUB ACTIVITY` and
  the tail clears (the tail is the game's `(1-4P PLAY)`, which the four options
  directly below already say). NEKKETSU KOUKOU at row 7 is the story cards' own run
  (`8:98ceafce`) and stays `NEKKETSU HIGH`. The character-select header at row
  4 is どの選手を操作しますか, measured as **one 20-cell line** (the spaces are
  zero cells) and written as `WHICH PLAYER TO USE?` — five separate entries
  around the particles would either abut or leave ragged gaps. The six names
  at rows 11/17/23 on both sides use the roster's runs and the roster's English
  (KUNIO `fe9be1b7`, HIROSHI `26a196e8`, KOSHI `81d7644c`, ICHIROU `25c6212d`,
  SHINICHI `da4997a8`, MITSUHIRO `c74866c8`).
- **The two-player menus** (`sdb_jp_vs2p`): the row-3 header is one **11-cell
  run** including the word space, written as `VS MATCH` (`11:425960ab`); two
  separate runs would read `VERSUSMATCH`. The stage/team list at rows 9–23 is
  written on both sides with the story-mode CRCs (`ff2a9c9b`, `b2afb896`,
  `ae1ae1d0`, `ad6b8d3d`, `ca616706`, `e3c01f29`, `404f86c6`, `44c2fa74`),
  headed by `NEKKETSU` at row 7 on both sides. The right-hand head can carry
  the game's `3f` selection cursor in the cell before it, so the right-hand
  entries start at **col 19** and leave the cursor alone; the mirror match's
  team head at row 9 starts at col 20 for the same reason. The mirror match's
  right-hand roster at rows 14–19 col 18 holds the player's own runs (KUNIO …
  MITSUHIRO), not the opponent col-18 entries, and is written with the roster's
  English.
- **Coverage is complete over all five vectors.** `tools/text/find_untranslated.py`
  runs the sidecar's gate over a Japanese `--frame-log` and lists every
  uncovered group of cells that still holds a kana-range tile: **0 uncovered
  runs** over `sdb_jpdiff` (271 frames), `sdb_jpstage_normal` and
  `sdb_jpstage_hard` (41 each), `sdb_jp_beanball` (341) and `sdb_jp_vs2p`
  (191). The only kana-range survivors anywhere are the title-screen logo art
  (frames 6–102, rows 9 and 25) and the boot CIRAM pattern, which are graphics,
  not text.
- **Gates.** `tools/text/check_translation.py` on the JA and EN log of each
  screen passes: the English run is the Japanese run with the sidecar applied,
  byte for byte, with cycles/palette/OAM identical and no deferred RAM poke.
  Japanese mode is untouched: a fresh JA run is byte-identical to the run
  before the sidecar change.

The plan item is `docs/plan.md` 27 and is now complete.

## 43. The Bean Ball select screens: an overclocked pad, and a half-built list

Two defects, both in the Bean Ball menus, both on both cartridges. The vectors
are `tas/vectors/sdb_beanball.input` (USA) and `tas/vectors/sdb_jp_beanball.input`
(Japan — the select screen is reached at frame 652). Neither is a game bug;
both are in the recomp's presentation/clocking.

### The overclock advanced the menu by itself

**The symptom.** With the PPU overclock on, the SELECT PLAYERS screen started
the match by itself at frame 185 (USA) and frame 659 (Japan), with no key
held. Stock held the screen indefinitely.

**The mechanism.** `cyc_set_extra_scanlines()` inserts the added blank scanlines
at PPU line 240, between the visible picture and the NMI. `clock_cpu_devices()`
deliberately skips `apu_cycle()` while they are active, so the audio clock
stays frozen. The controller's strobe latch and shift register live inside the
APU struct and were clocked by the same call, so they froze too. A pad poll
landing in the added window — a CPU with four times the frame's cycles reaches
it sooner — read the same bit sixteen times. Measured: sixteen 1s, `$F5`
became `$EF` (bit 7 = A), the transition routine ran (`$06B2=0x80`), and
`$069E` started cycling. Stock never did it because there is no added window.

**The fix** is engine patch 006: `apu_controller_cycle()`, the controller half
of `apu_cycle()` with no APU work, called from `clock_cpu_devices()` when
`hw_extra_timing.active`. `apu_cycle()` is unchanged, and stock timing never
sets `hw_extra_timing.active`, so no stock behaviour can move. A real A press
still lands: USA with A held at 198–220 starts at frame 201 (`$06B2=0x80`,
`$F5=0x80`); Japan's real START at 998 starts at frame 1003; stock does 205 /
1004. JP `$06B2` stays `0x00` through frame 1000 on both paths.

### The roster flickered forever

**The symptom.** With the character-flicker mod on, the six characters on the
select screen blinked on every other frame. With the overclock also on, the
screen skipped menu items (the same frozen-pad bug) and the roster glitched.

**Two presentation rules, both wrong, both measured.**

1. **"Still in progress" was keyed on the capture run, not the boundary.**
   `s_cap_run` resets only on a frame with no captures, and this screen emits
   every frame, so `run == 1` missed the first frame of every build. Builds
   split **40 + 8**, and the 8 were one character (the emitters refresh the
   first 40, then the last 8 arrive); that character vanished on every other
   frame. `sdb_publish()` now records the boundary itself (`s_restarted`), and
   that is what the present tests. The second frame of a build has no boundary
   and presents the new list whole.
2. **A list is not one CHR bank wide.** A build can straddle a bank switch:
   measured there, 32 entries under the old bank, 16 under the new. The
   published-list epoch filter kept only the 16, which drew one row of six
   characters and left the other two rows blank — 1644 pixels against stock at
   frame 186. An epoch dead entry used to stand the layer down only when *all*
   entries were dead; now **any** entry off the live bank stands the layer
   down (partial keep included), and the frame presents the machine's picture.
   The reason is the same one §40 recorded: the PPU painted each scanline with
   the bank live for it, so the machine's own frame has both halves right and
   the stored tiles are not something an already-painted scanline can use. The
   same test covers the fresh list. The epoch and page-clear filters now police
   only the one-build-old published list, never the build being emitted.

**The gate.** All six character boxes (y87/135/183 × x104/x208, 16×32) must
hold ink on every presented frame from 186 (USA) / 658 (JP), and no frame may
carry more than 200 pixels fewer than stock (or than the OC-only run with the
overclock on). USA: 0 offending frames over 186–340 with the roster on screen,
0 over 760; Japan: 0 over 1100; OC+flicker identical to OC-only on camera in
the 650–720 select window.

**Guest state, recorded not gated.** The JP flicker run diverges from stock in
76 bytes from frame 1017 (match object state, after the transition at 1003/1004);
the US run is byte-identical over 760 frames. A pre-switch control run shows
the same 76 frames, so this is not a regression: the culling half makes the
guest emit sprites it dropped, and guest state is not a pass/fail gate for it
(see verification.md). The select screen itself is byte-stable on both builds.
