# Super Dodge Ball Recomp

## Attribution

**Super Dodge Ball recompilation and integration work**

- Copyright 2026 Saftle
- Licensed under the PolyForm Noncommercial License 1.0.0, see [LICENSE.md](LICENSE.md)

**"Remove Character Flicker" mod** (`src/sdb_host_extras.c`,
`mods/packages/super-dodge-ball.character-flicker/`)

- Copyright 2026 Saftle
- Licensed under the PolyForm Noncommercial License 1.0.0, the same terms as
  the rest of this project — see [LICENSE.md](LICENSE.md)
- Not separately licensed, and the package under `mods/` cannot be. A `.nesmod`
  archive carries data only and may not contain native code, so the package is
  just a manifest declaring a feature whose implementation is
  `src/sdb_host_extras.c`, statically linked into `nes_game` and selected by a
  stable id. Licensing the manifest differently from the code it points at would
  imply reusable terms the implementation does not carry

**NESRecomp**, which this project is built on

- Copyright 2026 Matthew Stanley and contributors
- <https://github.com/mstan/nesrecomp>
- Licensed under the PolyForm Noncommercial License 1.0.0

`external/nesrecomp` is a separate repository included as a submodule and
carries its own license and third-party attribution. `external/mesence`
(MesenCE oracle, submodule pointer only — binary/data fetched at setup time,
never committed) likewise carries its own license; see that repository.

**recomp-ui**, the launcher and in-game menu for the windowed build

- Copyright 2026 Matthew Stanley and contributors
- <https://github.com/RetroPortingToolKit/recomp-ui>
- Licensed under the MIT License
- Pinned as a submodule at `external/recomp-ui/` (commit `a956157`); its own LICENSE and
  third-party attribution (Dear ImGui, stb_*, tinyfiledialogs — each retaining
  its own license) travel with that checkout

Built from source into `nes_game`. There is no prebuilt recomp-ui binary and
none is redistributed here.

**SDL2** is a system dependency resolved at configure time
(`-DSDL2_DIR` pointing at the system SDL2 CMake config for the cycle build)
and is not shipped here. SDL2 itself is zlib-licensed,
Copyright Sam Lantinga and contributors.

**Archived runner patches** (`patches/archived/*.patch`) targeted the retired
legacy runner and apply to nothing; they are used under the same PolyForm
Noncommercial terms. See `patches/README.md`.

**Band-limited audio (upstream PR #93; carried here as patch 003 until the
2026-12 pin bump)** is original code written for this project
from the Nyquist–Shannon sampling theorem and the standard four-term
Blackman-Harris window. It does not incorporate `blip_buf`, Blargg's code, or
any other audio library, and no third-party audio source is vendored or
redistributed. The technique is commonly called band-limited step synthesis;
the implementation here is independent.

**Game-UI overlay hook (upstream PR #94; carried here as patch 004 until the
2026-12 pin bump)** is original code written for this project.
It adds two optional `CycHostExtras` callbacks with guarded call sites in the
engine's own ImGui pipeline and touches nothing else; the callbacks default to
NULL, so no other game is affected, and no third-party source is copied.

**The launcher's Language row (patch 005)** is original code written for this
project. It carries one settings field, one config key, an extras label
declaration and a `setenv` hand-off;
the row itself is recomp-ui's own (MIT) Language row, which draws only for a
game that declares a language list, so no launcher code is copied here and no
game that does not localize is affected. In this project only the Japanese
build declares the list.

**The runtime Japanese→English translation (`src/sdb_text.c`,
`text/sdb_text_jp_en.txt`, `tools/text/`)** is original work, and it is the only
English text of the Japanese cartridge that exists — there is no English release of
Nekketsu Koukou Dodgeball-bu. The Latin glyphs
in the font are hand-drawn for this project and ship here as bit patterns; the
kana map and the sidecar's entries are derived from the cartridge at build time
and carried as lengths and CRC-32s, never as the cartridge's text; the English
strings are written for this project. No cartridge text, tile bytes or CHR
bytes are committed in any form. The text translation is complete; the only
parts left as the cartridge draws them are the title logo and the game's
baked-in graphics, which are images rather than strings (see `docs/plan.md`
item 27).

**Engine changes this project contributed.** Eight upstream pull requests in
`mstan/nesrecomp` came from this project. All of them live in
`external/nesrecomp` and carry that repository's license and attribution — the
same terms as the rest of the engine.

- **PR #21** — *runner: Add NES-to-runner PPUMASK bit translation layer*
  (`nes_ppumask_to_runner()`, `g_ppumask_translate`). Opt-in: existing titles
  keep the original behaviour unchanged. Still upstream.
- **PR #22** — *runner: Force rendering enabled when `g_ppumask_translate` is
  set*. **Upstream later revised this** (commit `a671d53`, 2026-10-18,
  *"Preserve disabled PPUMASK rendering bits in compatibility mode"*), which
  removed the forced `g_ppumask |= 0x1E`. The translation layer from #21
  remains; the forcing does not.
- **PR #66** — *Allow PPU overclocking on MMC1 carts*
- **PR #67** — *Add a VSync display setting to the windowed cycle host*
- **PR #69** — *cyc: a ROM read override, so a trusted mod can patch what the
  CPU reads* (the primitive Game Genie cheat codes need)
- **PR #92** — *voxel screen: suppress_sprite_shadows and keep_sprite_pixels
  profile flags* (patches 001 + 002 here, deleted at the 2026-12 pin bump)
- **PR #93** — *audio: opt-in band-limited synthesis of the mixer waveform,
  with a saved runtime selector* (patch 003 here; the selector's
  window-creation pass needed patch 007's title-default declaration, still
  carried locally)
- **PR #94** — *ui: optional game overlay hooks on CycHostExtras* (patch 004
  here, deleted at the 2026-12 pin bump)

#21 and #22 touch `runner/src/runtime.c`, the **legacy function-level runner**,
which this project retired in 2026-10 — so neither reaches the cycle backend
this project plays on. The other three were originally carried here as local
submodule patches (006, 007, 008) and are now upstream; `patches/README.md`
records what upstream changed while taking them.

**libretro-database**, the cheat-code collection
<https://github.com/libretro/libretro-database>. Its
`Super Dodge Ball (USA).cht` supplied the thirteen entries in
`cheats/Super Dodge Ball (USA).cht`; ours also carries codes written for this
project, and each entry says which is which. **The upstream project's licence is
CC BY-SA 4.0** — its only licence file, and not GPL — recorded here as a fact
about *that project*. It is not a claim over our file: a cheat code is a short
functional instruction ("hold this address at this value") with no expressive
content of its own, and the file is ours in part. Nothing else from that
repository is used or re-hosted, and no file of theirs is imported into `src/`.

Its own project notes the cheat files are auto-generated and untested, which is
why the entries here are labelled unverified rather than presented as working
codes.

**Cheat formats, decoders, and why no GPL source is in the tree.** The obvious
references for this work are GPL — RetroArch (`cheat_manager.c`, GPL-3.0) and
libretro-fceumm (`src/cheat.c`, GPL-2.0) — and this project is PolyForm
Noncommercial, so a transcribed GPL routine would be a problem for the whole
repository rather than for one file. `src/sdb_cheats.c` therefore implements
published *specifications*, not those implementations:

- the **Game Genie** decoder implements the Code Masters / Galoob **device's code
  encoding**, per the published technical notes at
  <https://tuxnes.sourceforge.net/gamegenie.html> (the alphabet and the three
  formulas are quoted in the source, along with their provenance);
- the **Pro Action Replay / GameShark** decoder implements that code layout's own
  convention of discarding the leading byte;
- the **`.cht` parser** implements the documented RetroArch file layout.

A file format and a code encoding are not copyrightable, and implementing a
published scheme is not a derivative work of whichever project also implements
it. Behaviour is verified rather than assumed: the Game Genie decoder's output is
compared against the technical notes' own worked examples (`GOSSIP` →
`$D1DD`/`$14`, `ZEXPYGLA` → `$94A7`/`$02`/`$03`), and against the raw `AAAA:VV`
spelling for the same address, over a full run.

**CRT/composite presentation filter** (`src/sdb_crt_filter.c`,
`src/sdb_crt_filter.h`, `mods/packages/super-dodge-ball.crt/`)

- Copyright 2026 the RCRness authors (NJH-1001), from their fork of NESRecomp
  — <https://github.com/NJH-1001/RCRness>, file `runner/src/crt_filter.c` at
  their pinned `nesrecomp` commit `a546dfe`
- Licensed under the PolyForm Noncommercial License 1.0.0 — **the same terms as
  the rest of this project**, see [LICENSE.md](LICENSE.md). No relicensing, no
  separate terms, and no new obligation
- **Vendored, and the file says so in its own header**: it is third-party code,
  carried here with its provenance in the source. It was taken from a *fork* of
  NESRecomp rather than from NESRecomp itself, because upstream NESRecomp
  carries no CRT filter at all and the fork's copy lives in the legacy
  function-level runner, which this project retired
- **One modification, declared in the file's own header**: the replication
  scale is a parameter instead of a hard-wired 3x, so the phosphor mask can
  also be drawn at 1:1 over a picture the pixel-art scaler has already scaled.
  Every other part — the composite bleed, the halation, the midtone lift, the
  JVC slot mask, the beam reconstruction and the Gaussian — is upstream's,
  unchanged
- The filter's model is credited to MiSTer's JVC display preset, which the
  RCRness authors describe as the reference for the mask geometry. MiSTer's
  own cores are GPL and **none of MiSTer's code is vendored, linked or
  redistributed here**: what is carried is a filter's implementation, not
  MiSTer's

**EPX pixel-art scaler** (`src/sdb_epx.c`, `src/sdb_epx.h`, the `epx`
algorithm of the `upscaler` feature in
`mods/packages/super-dodge-ball.upscaler/`)

- The algorithm is EPX ("Eric's Pixel Expansion", Eric Johnston, LucasArts,
  circa 1992), in the rule-table form published as *EPX / Scale2x /
  AdvMAME2x* and *Scale3x / AdvMAME3x* in Wikipedia's "Pixel-art scaling
  algorithms" article. AdvMAME2x / Scale2x are Andrea Mazzoleni's, and
  Scale3x / AdvMAME3x are the MAME team's. (That article also gives 4x as EPX
  applied twice; this implementation is 3x only, because 2x and 4x measured
  worse on this picture and the source says so.)
- **This implementation is ours.** The rules are written out in the source
  file, in the form the article publishes them
- **No GPL source is in the tree, and that is deliberate.** The obvious
  references are all copyleft: the SourceForge xBRZ project and
  `atheros/xbrzscale` are GPL-3.0, libretro's and RetroArch's xBRZ is GPL-2,
  and Aseprite — the reference home of EPX — is GPL. This project is
  PolyForm Noncommercial, which cannot be combined with GPL. This scaler was
  asked for as xBRZ first; every xBRZ implementation in existence is GPL, so
  the closest cleanly-licensed equivalents were found instead — EPX for the
  rule tables, MMPX (MIT, below) for style-preserving magnification, and xBR
  itself (MIT, below) for the edge-directed smoothing, which is what xBRZ
  derives from. An algorithm is not copyrightable and a
  published rule table is a specification, so implementing the rules is
  independent work — the same reasoning the Game Genie decoder above rests on
- The scaler never invents a colour: every output pixel is one of the source's

**MMPX pixel-art scaler** (`src/sdb_mmpx.c`, `src/sdb_mmpx.h`, the `mmpx`
algorithm of the `upscaler` feature in
`mods/packages/super-dodge-ball.upscaler/`)

- MMPX is Morgan McGuire and Mara Gagiu's *"MMPX Style-Preserving Pixel Art
  Magnification"*, Journal of Computer Graphics Techniques 10(2), 2021,
  <https://casual-effects.com/research/McGuire2021PixelArt/>. **MIT licensed**
  — the authors publish the complete rule set in the paper and a reference
  implementation in C under MIT, and the copyright and permission notice is
  kept verbatim in `src/sdb_mmpx.c` and travels with it as MIT requires
- **A transcription, not a vendored copy**: the rule table is written out in
  the source file in the paper's own ordering, and the deviations are listed
  in its header — **2× only, with no factor argument** (the rule set defines
  one output pixel per quadrant, so a second application is MMPX over an MMPX
  picture, not a 4× MMPX); sampling past the picture **clamps at both ends**,
  which is what the paper's border rule says and what the authors' reference
  intended — that reference's `clamp` helper has an upper-bound branch that
  tests `min > max` and is therefore constant false, so its right and bottom
  ring cells read past the end of the buffer; and this port fetches each
  pixel's neighbourhood rather than carrying the reference's 3×3 and ring
  cells along the row, which is the same cells and so the same result
- It was verified **against the authors' reference**: 0 differing pixels over
  the picture interior on four real frames and four synthetic pictures,
  including one with varying alpha — the interior because at the edges the two
  cannot agree (the reference reads out of bounds there)
- The rule table is exercised rather than merely compiled: on real match
  frames **all twenty rules fire** (20/20 on frames 500, 700 and 850)
- Like EPX and unlike xBR, it **never invents a colour**: every output pixel
  is one of the source's. That is the difference between the two families, and
  it is why both are offered — they are different looks, not different quality
- **MIT is compatible with this project's PolyForm Noncommercial**, for the
  same reason as xBR below: MIT permits use in a larger, differently-licensed
  work provided the notice travels with it. No relicensing is claimed

**xBR level 2 / level 3** (`src/sdb_xbr.c`, `src/sdb_xbr.h`, the `xbr2` and
`xbr3` algorithms of the `upscaler` feature in
`mods/packages/super-dodge-ball.upscaler/`)

- Copyright (C) 2011-2016 Hyllian — the author of xBR. **MIT licensed**
  (the licence text and notice are in the file's own header, and travel with
  it as MIT requires)
- Ported from Hyllian's shaders `xbr/shaders/xbr-lv2.glsl` and
  `xbr/shaders/xbr-lv3.glsl` in
  [libretro/glsl-shaders](https://github.com/libretro/glsl-shaders), which
  carry the MIT terms. This is a **CPU C transcription**, not a vendored
  copy: the GLSL is fragment-shader code and this is not. The deviations are
  listed in `src/sdb_xbr.c`'s header — fragment-centre sub-pixel positions,
  clamped sampling past the picture's edges, three fast paths that are
  proven identities of the shaders' own algebra, level 3's
  undefined-in-the-shader `pix1`/`pix2` defined as the centre pixel, the
  shaders' own default parameters, and the factor parameterised out of the
  `1/f` term so 2x/3x/4x are one code path
- **MIT is compatible with this project's PolyForm Noncommercial**, which is
  why this port exists where xBRZ does not: MIT permits the code to be used
  in a larger, differently-licensed work provided the copyright notice and
  permission notice travel with it, which they do (here and in every source
  file). No relicensing is claimed
- **This is not xBRZ.** xBRZ is the GPL descendant of xBR; the original xBR
  is MIT and is what is carried. Nothing GPL is in the tree
- It **can** produce colours that were not in the source — that is what
  makes it smoother than EPX, and the reason the two are offered as
  algorithms instead of one "quality" setting

## Game content and rights holders

This repository contains no Super Dodge Ball ROM and no assets extracted from
one. The recompilation configuration describes addresses and layout only.
Super Dodge Ball and all related material belong to their respective rights
holders. You must supply your own legally obtained copy of the ROM.

Super Dodge Ball (熱血高校ドッジボール部, *Nekketsu Kōkō Dodgeball Bu*) was developed
and originally published by Technōs Japan Corp., with CSG Imagesoft publishing the
North American release. Rights later passed to entities including Million and
Arc System Works. *Kunio-kun*, *Renegade* and the related titles are covered by the
same rights.

**This project is not affiliated with, endorsed by, sponsored by, or approved by
Technōs Japan, CSG Imagesoft, Million, Arc System Works, Miracle Kidz, Nintendo,
or any other company holding rights in the game, nor by any of their parents,
subsidiaries, affiliates, successors or assignees.** It is an independent
non-commercial fan project. Trade, brand and product names are used only to
identify the hardware and software recompiled here and to credit the tools it
builds on, and remain the property of their respective owners. *Super Dodge Ball*
is a trademark of its respective owner.

The license in this repository covers the source code here. It grants no rights
to the game itself.

A build of this project produces a statically recompiled — machine-translated —
build of the original 6502 code. That is inherent to static recompilation and is
the distribution model used by other recompilation projects. **The repository
itself carries no prebuilt binary**: the generated C, the built executable and
the build directory are gitignored, and the game's code and assets are not
committed in any form.

## What a release contains, and what it does not

The releases page publishes built binaries. Each one carries:

| | |
|---|---|
| the **recompiled game code** | the cartridge's 6502 instructions, translated to C and compiled — this is what a recompilation *is*, and it is the same model as every other recompilation project |
| the **launcher assets, the mod manifests and the cheat file** | ours, or third-party code under its own licence (see above) |
| **no ROM** | the packaging refuses to write one: a `.nes` in the stage fails the build |
| **no game assets** | no graphics, no music, no text, no palettes |

The point of that last row is what makes the distribution defensible rather
than merely customary: **the release cannot substitute for the cartridge.** The
graphics, the music and the text are read out of the player's own ROM while
the game runs — a release with the ROM's CHR zeroed renders a blank screen.
There is nothing in the artifact that plays Super Dodge Ball without a copy of
the original, and no way to obtain one from us.

**Where the ROM goes, and where it does not.** The release is built on the
maintainer's own machine, from a copy of the cartridge they own. The
cartridge is read from `roms/`, checked against the cartridge's identity,
and **never leaves that machine** — it is not committed, not stored in a
secret store, not sent to a CI runner, not put in a build artifact and not
in any published file. There is no release workflow, and there is no secret
to unlock. A rights holder asking where a copy of the game might be found
in this project's infrastructure has the answer: nowhere.

**The translation's source form is not published.** The build generates the
translated game as C (`game_cyc*.c`, 8 MB) and that file is where the game's
*data* lives in readable form — the codegen folds constant ROM bytes into
immediates, so roughly 28% of the cartridge's PRG appears in it as literal
constants alongside the translated instructions. The release carries the
compiled translation only; the source form stays in the build tree, is
gitignored, and is not published in any artifact.

That is a deliberate line, and the reason is not squeamishness. The
*verification* is ours and is published — the tools, the frame-log comparisons,
the byte-exact diffs against MesenCE — so a reader can check that this is the
same game, translated honestly, without ever seeing a line of the
translation. The translation itself is the game's, and the less of it that
travels, the better. (Other recompilation projects do commit their generated
C; that is their call, not a precedent that makes it risk-free.)

The project is independent, non-commercial and unaffiliated. Trade and brand
names are used nominatively, to identify the hardware and software being
recompiled and to credit the tools this is built on.

## Requests from rights holders

If you hold rights in anything covered here and want it taken down, open an
issue on the repository (or contact the maintainer directly through the
repository's own contacts). Verified requests from a rights holder are
honoured: the release is withdrawn and the affected material removed, without
argument and without asking for anything in return. This project exists
because someone loved a game; nothing about it is worth a fight with the
people who made it.

## AI disclosure

This project was developed with the assistance of AI coding agents, which were
used for the game-specific mods, the analysis and verification tooling, the mod
manifests, and substantial parts of the documentation. The human maintainer
directs the work, reviews the output, decides what ships, and is responsible for
the contents of this repository.

For the full statement, and for what that means for verification here, see the
[AI disclosure in README.md](README.md#ai-disclosure).

The upstream projects this builds on — NESRecomp, recomp-ui, MesenCE and the RPTK
documentation — are not covered by this statement. Each carries its own authorship,
its own licensing and its own account of how it was built, published by its own
authors; the attribution is recorded above.
