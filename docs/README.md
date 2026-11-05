# `docs/` — developer documentation index

The README is player-facing; everything for working on the port is here. One
fact lives in exactly one file, and every other file holds a pointer, not a
copy.

## Current state — read first

| File | For | Stability |
|---|---|---|
| [`AGENTS.md`](../AGENTS.md) | operating manual for coding agents — rules, commands, gotchas | settled |
| [`plan.md`](plan.md) | open items, in-progress work, current position | changes weekly |
| [`verification.md`](verification.md) | the gate manual — per-mod checklists, harnesses | settled |
| [`known-issues.md`](known-issues.md) | environment pitfalls, verified engine facts, capture traps | settled |
| [`mesen-lua-api.md`](mesen-lua-api.md) | MesenCE Lua API quick reference for oracle probes | settled |
| [`tools/README.md`](../tools/README.md) | index of every measurement tool, one line each | settled |
| [`diorama.md`](diorama.md) | the diorama (2.5D) mod's plan, profile, gates and traps | settled |

## The deep record — cite, don't edit lightly

| File | For | |
|---|---|---|
| [`research.md`](research.md) | every measurement behind a claim, §1–§42; the flicker, widescreen, margin, anchor, clock, translation and audio analyses | cited everywhere — treat as read-only except to add new research |

Everything in `research.md` is historical measurement: it records *what was true when measured*, including failures and open items. Do not rewrite it to match the current tree — add a new section or fix it in `plan.md` instead, and let research say what it said.

## Historical — do not treat as current

- Completed items live in [`research.md`](research.md) (measurement rationale, "what was tried and rejected") keyed to their original plan item number; anything still in `plan.md`'s Open Items is live work.
- The retired legacy runner's game knowledge (NMI dispatcher, tunnel mechanics, input path) survives only in `research.md` §§18–19 and in `patches/archived/`. Do not port that code back.
- Subdirectory READMEs under `tools/` document each harness (`widescreen/`, `state/`, `blargg/`, `audio/`, `cheats/`, `flicker/`, `overclock/`, `release/`, `tas/`); the one-line index is `tools/README.md`.

## How the docs split

This project has ~200 KB of documentation that used to sit in a single `AGENTS.md`. After the overhaul:

- **`AGENTS.md`** (~150 lines): rules, commands, hard constraints, pointers. Loaded every session — this is the only file you should read on entry.
- **`plan.md`**: what is open, what was decided, with item numbers as stable IDs.
- **`verification.md` / `known-issues.md`**: how to check a change, and what trips people up.
- **`research.md`**: the measurement record — §-referenced everywhere.
- **`tools/` + `tools/README.md`**: each harness with its own README.

## Attribution

Everything third-party this port builds on carries its own license and provenance:
[`NOTICE.md`](../NOTICE.md) and [`patches/README.md`](../patches/README.md). This project itself is PolyForm Noncommercial 1.0.0 — [`LICENSE.md`](../LICENSE.md).
