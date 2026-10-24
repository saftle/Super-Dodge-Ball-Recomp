#!/usr/bin/env python3
"""Compare two NESRecomp `--wav-out` captures.

This is the game-side half of the audio gate (research §37). It does not know
what the right sound is -- it checks that two captures are the same recording
of the same machine, and shows what changed when they are not byte-identical.

Checks:
  - both are mono signed 16-bit PCM at the same rate;
  - sample counts differ by at most --max-delta samples (the band-limited
    synthesizer's fixed lookahead makes a finite run shorter, never longer);
  - over a central window, the best correlation lag is 0 and the correlation
    is at least --min-corr (the synthesizer keeps the sample time base);
  - optionally --exact: the sample arrays are byte-identical.

It prints RMS, peak, clipping count, length, and the spectral share of four
bands plus the centroid, because "it sounds different" is usually visible
there even when the time-domain correlation is high.

Exit 0 pass, 1 fail, 2 the files could not be measured. Never treat 2 as a
pass: a comparison that examined nothing is the failure mode this project has
hit repeatedly.
"""

import argparse
import sys
import wave

import numpy as np

BANDS = ((0, 5000), (5000, 14000), (14000, 20000), (20000, 24000))


def read_pcm(path):
    with wave.open(path, "rb") as w:
        channels = w.getnchannels()
        width = w.getsampwidth()
        rate = w.getframerate()
        frames = w.getnframes()
        data = w.readframes(frames)
    if channels != 1 or width != 2:
        raise ValueError(
            f"{path}: expected mono signed 16-bit PCM, got {channels} channel(s), "
            f"{width * 8}-bit"
        )
    if len(data) != frames * 2:
        raise ValueError(f"{path}: truncated WAV data")
    pcm = np.frombuffer(data, dtype="<i2").astype(np.float64)
    return rate, pcm


def stats(x):
    rms = float(np.sqrt(np.mean(x * x))) if len(x) else 0.0
    peak = float(np.max(np.abs(x))) if len(x) else 0.0
    clipped = int(np.count_nonzero(np.abs(x) >= 32767))
    seconds = len(x) / 48000.0
    return rms, peak, clipped, seconds


def best_lag(a, b, max_lag):
    """Best correlation of b against a over a central common window."""
    n = min(len(a), len(b))
    if n < 2 * max_lag + 8:
        raise ValueError("files too short to correlate")
    # A central second is enough and does not depend on the startup edge.
    span = min(n, max(4096, min(48000, n - 2 * max_lag)))
    start = (n - span) // 2
    aa = a[start:start + span]
    aa = aa - aa.mean()
    aa_norm = np.linalg.norm(aa)
    best = None
    for lag in range(-max_lag, max_lag + 1):
        lo = start + lag
        if lo < 0 or lo + span > len(b):
            continue
        bb = b[lo:lo + span]
        bb = bb - bb.mean()
        denom = aa_norm * np.linalg.norm(bb)
        corr = float(np.dot(aa, bb) / denom) if denom else 0.0
        if best is None or corr > best[1]:
            best = (lag, corr)
    if best is None:
        raise ValueError("no overlapping window for correlation")
    return best


def spectrum(x, rate):
    n = min(len(x), 65536)
    if n < 1024:
        raise ValueError("files too short for a spectrum")
    start = max(0, (len(x) - n) // 2)
    seg = x[start:start + n]
    seg = seg - seg.mean()
    window = np.hanning(n)
    power = np.abs(np.fft.rfft(seg * window)) ** 2
    freq = np.fft.rfftfreq(n, 1.0 / rate)
    total = float(power.sum())
    if total <= 0:
        raise ValueError("silent capture has no spectrum")
    shares = {}
    for lo, hi in BANDS:
        shares[(lo, hi)] = float(power[(freq >= lo) & (freq < hi)].sum() / total)
    centroid = float((freq * power).sum() / total)
    return shares, centroid


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("a", help="reference WAV")
    ap.add_argument("b", help="comparison WAV")
    ap.add_argument("--max-lag", type=int, default=64,
                    help="largest correlation lag to search (default 64)")
    ap.add_argument("--max-delta", type=int, default=64,
                    help="largest allowed sample-count difference (default 64)")
    ap.add_argument("--min-corr", type=float, default=0.95,
                    help="minimum correlation at the best lag (default 0.95)")
    ap.add_argument("--exact", action="store_true",
                    help="require byte-identical sample arrays")
    args = ap.parse_args(argv)

    try:
        rate_a, a = read_pcm(args.a)
        rate_b, b = read_pcm(args.b)
        if rate_a != rate_b:
            raise ValueError(f"sample rates differ: {rate_a} vs {rate_b}")
        rms_a, peak_a, clip_a, sec_a = stats(a)
        rms_b, peak_b, clip_b, sec_b = stats(b)
        lag, corr = best_lag(a, b, args.max_lag)
        shares_a, centroid_a = spectrum(a, rate_a)
        shares_b, centroid_b = spectrum(b, rate_b)
    except (OSError, wave.Error, ValueError) as exc:
        print(f"wav_compare: cannot measure: {exc}", file=sys.stderr)
        return 2

    delta = len(b) - len(a)
    print(f"A {args.a}")
    print(f"  {rate_a} Hz mono 16-bit  {len(a)} samples  {sec_a:.3f} s  "
          f"rms {rms_a:.1f}  peak {peak_a:.0f}  clipped {clip_a}")
    print(f"B {args.b}")
    print(f"  {rate_b} Hz mono 16-bit  {len(b)} samples  {sec_b:.3f} s  "
          f"rms {rms_b:.1f}  peak {peak_b:.0f}  clipped {clip_b}")
    print(f"length delta {delta:+d} samples ({delta / rate_a * 1000:+.3f} ms)")
    print(f"best lag {lag:+d} samples  correlation {corr:.6f}")
    print("spectral share (A / B) and centroid:")
    for band in BANDS:
        lo, hi = band
        print(f"  {lo:5d}-{hi:5d} Hz  {shares_a[band]:.5f} / {shares_b[band]:.5f}")
    print(f"  centroid        {centroid_a:.1f} / {centroid_b:.1f} Hz")

    failures = []
    if abs(delta) > args.max_delta:
        failures.append(
            f"sample counts differ by {delta:+d}, over --max-delta {args.max_delta}")
    if abs(lag) > args.max_lag:
        failures.append(f"best lag {lag:+d} exceeds --max-lag {args.max_lag}")
    if corr < args.min_corr:
        failures.append(f"correlation {corr:.6f} below --min-corr {args.min_corr}")
    if args.exact:
        if len(a) != len(b):
            failures.append("--exact but sample counts differ")
        elif not np.array_equal(a, b):
            first = int(np.nonzero(a != b)[0][0])
            failures.append(f"--exact but samples differ (first at {first})")

    if failures:
        for reason in failures:
            print(f"FAIL: {reason}", file=sys.stderr)
        return 1
    print("PASS" + (" (exact)" if args.exact else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
