# tools/audio — band-limited synthesis gate

The engine's legacy audio path averages the mixer level over the ~37.29 CPU
cycles between 48 kHz samples and keeps one. That is a **boxcar decimator**:
it reduces the rate without a low-pass first, so mixer edges above 24 kHz fold
back into the audible band. The band-limited path (patch 003, research §37)
replaces the average with a windowed-sinc step synthesizer while leaving the
channel clocks, nonlinear mixer and console output stage alone.

This directory holds the game-side comparison. The mechanism itself is tested
by the engine's own `cyc_console_audio_test`, which is the authoritative gate.

## Synthetic response test (engine)

```bash
cmake -S external/nesrecomp/runner/cyc -B tmp/audio-tests \
  -DSDL2_DIR=/usr/lib/x86_64-linux-gnu/cmake/SDL2
cmake --build tmp/audio-tests --target cyc_console_audio_test -j$(nproc)
./tmp/audio-tests/cyc_console_audio_test
```

Expected tail:

```
synthesis: 1 kHz legacy 0.8782 band 0.8797; 30 kHz 0.230854 -> 0.000000; 47 kHz 0.018775 -> 0.000000
cyc_console_audio_test: 183 checks passed
```

What it establishes:

- **In-band gain survives.** A 1 kHz sine keeps the same gain through the
  synthesizer and the console stage (within 0.2%).
- **Aliases are rejected.** A 30 kHz mixer sine would fold to 18 kHz; the old
  path leaves 23.1% of it. A 47 kHz sine would fold to 1 kHz; the old path
  leaves 1.88%. The band-limited path leaves both below 1e-6.
- **The machine is untouched.** Thirty frames of
  `cyc_mem_state_hash() ^ cyc_hw_state_hash() * 31` are identical across
  {NES, Famicom} × {legacy, band-limited}.
- **Legacy is the default.** The test starts by checking
  `cyc_audio_synthesis() == CYC_AUDIO_SYNTH_LEGACY` in a fresh process.

## SDB A/B (game audio)

Use the same vector, frame count and `--ram-init` for both sides. One binary
does both; `SDB_AUDIO_SYNTH=legacy` (or `boxcar`) selects the old average.

```bash
mkdir -p tmp/audio-blip
SDB_AUDIO_SYNTH=legacy ./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" \
  --frames 1800 --input tas/vectors/sdb_throw.input --ram-init zeros --no-cheats \
  --wav-out tmp/audio-blip/legacy.wav --hash-out tmp/audio-blip/legacy.hash
./build-cycle/nes_game "roms/Super Dodge Ball (USA).nes" \
  --frames 1800 --input tas/vectors/sdb_throw.input --ram-init zeros --no-cheats \
  --wav-out tmp/audio-blip/band.wav --hash-out tmp/audio-blip/band.hash
cmp tmp/audio-blip/legacy.hash tmp/audio-blip/band.hash
python3 tools/audio/wav_compare.py tmp/audio-blip/legacy.wav tmp/audio-blip/band.wav
```

`--hash-out` does not include audio, so the two hashes must be identical: the
synthesizer changes no guest state. The WAVs must not be identical.

Measured on 1800 frames (48 kHz mono, 2026-10-23):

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

The best correlation is **lag 0**, `0.997821`. The length difference is
**−31 samples**: the synthesizer emits its first sample after a fixed 32-sample
lookahead and a finite run therefore loses `HALF − 1` at the end. The stream's
time base did not move.

**The new mode has more high-frequency energy, and that is expected.** The old
boxcar attenuates near Nyquist on top of the console's first-order 14 kHz
low-pass; the band-limited path reconstructs those frequencies instead of
folding them. The increase is in legitimate content, not aliases — the
synthetic test above is what separates the two. If the result is still
brighter than wanted, the next lever is an optional reconstruction low-pass
*after* the synthesizer, not a return to the box average.

Wall-clock on the same 1800 frames including WAV encoding: **14.54 s** legacy,
**14.73 s** band-limited (+1.3%).

## Seeing and hearing the difference

`ab_preview.py` turns a pair of captures into something you can judge: it
finds the window with the largest residual energy and writes that window's
legacy clip, band-limited clip, an A/B/A/B switch, a normalised
difference clip, and a spectrum plot.

```bash
python3 tools/audio/ab_preview.py tmp/audio-blip/legacy.wav tmp/audio-blip/band.wav \
  --out tmp/audio-blip/noticeable --seconds 4
```

Measured over the whole 1800-frame capture, the two synthesizers differ by
**−26.1 dB** relative to the signal (100 ms blocks: p10 −28.8 dB, median
−26.9 dB, p90 −23.5 dB), and the difference sits above 5 kHz: the band-limited
path holds **+0.8 dB** at 5–14 kHz, **+3.3 dB** at 14–20 kHz and **+4.0 dB** at
20–24 kHz, while 0–5 kHz is unchanged to 0.0 dB. That is a real, audible
difference, not a measurement artefact — and it is a *brightness* difference,
not a tuning one.

`clip-difference.wav` is amplified on purpose: it is "what changed", not a
level-matched listening test. Use `clip-legacy.wav` and `clip-band.wav` for
timbre.

## Byte-identical legacy

The pre-change engine's WAV had SHA-256
`876a00836e90046f326a34c4303eb186ffb687b487b204573c129309992acbb3`. If you
kept that capture, run the explicit-legacy command above and compare its
`sha256sum` to this value: it must match. Without the old capture, the
no-regression proof is the engine test's default-mode check and the fact that
`CYC_AUDIO_SYNTH_LEGACY` runs the original code path, not a reimplementation.

That is the no-regression proof for every other game too: the engine default is
the same code path, unchanged.

## Provenance

The synthesizer is **clean-room** code written for this project from the
Nyquist–Shannon sampling theorem and the standard four-term Blackman-Harris
window. It does **not** use or copy `blip_buf`, Blargg's code, or any other
copyleft audio library. The common name for the technique is band-limited step
synthesis (the "blip buffer" approach); the implementation here is independent.
No third-party files are vendored by this directory or by patch 003.
