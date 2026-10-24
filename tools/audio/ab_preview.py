#!/usr/bin/env python3
"""Make a listening/seeing A/B of two NESRecomp audio captures.

Given the same recording through two synthesizers, this finds the 4-second
window with the largest residual energy and writes:

  clip-legacy.wav       that window, capture A, at its original level
  clip-band.wav         the same window, capture B
  clip-ab.wav           A, B, A, B in one-second segments (short fades)
  clip-difference.wav   A - B, normalised to -1.9 dBFS so it is audible
  spectrum.png          average spectrum of A and B over the window
  metrics.txt           the numbers printed below

The difference clip is deliberately amplified: it is "what changed", not a
level-matched listening test. Use clip-A / clip-B for timbre.

This is a presentation tool for research §37, not a gate. The gate is
`wav_compare.py` and the engine's own `cyc_console_audio_test`.
"""

import argparse
import os
import sys
import wave

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from wav_compare import read_pcm


def write_pcm(path, rate, x):
    y = np.clip(np.round(x), -32768, 32767).astype("<i2")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(y.tobytes())


def rms(x):
    return float(np.sqrt(np.mean(x * x))) if len(x) else 0.0


def db_ratio(x, y):
    return 20.0 * np.log10((rms(x) + 1e-12) / (rms(y) + 1e-12))


def worst_window(res, win, step):
    best = (0, -1.0)
    for i in range(0, len(res) - win + 1, step):
        e = float(np.sum(res[i:i + win] ** 2))
        if e > best[1]:
            best = (i, e)
    return best[0]


def average_spectrum(x, rate):
    """Welch-style average periodogram, 4096-point Hann, 50% overlap."""
    n = 4096
    if len(x) < n:
        n = 1 << int(np.floor(np.log2(max(len(x), 2))))
    step = n // 2
    window = np.hanning(n)
    acc = np.zeros(n // 2 + 1)
    count = 0
    for i in range(0, len(x) - n + 1, step):
        seg = x[i:i + n]
        seg = (seg - seg.mean()) * window
        acc += np.abs(np.fft.rfft(seg)) ** 2
        count += 1
    if count == 0:
        raise ValueError("clip too short for a spectrum")
    acc /= count
    freq = np.fft.rfftfreq(n, 1.0 / rate)
    return freq, 10.0 * np.log10(acc + 1e-30)


def plot_spectrum(path, freq, a_db, b_db, title):
    width, height = 1100, 620
    left, right, top, bottom = 90, 30, 50, 70
    plot_w = width - left - right
    plot_h = height - top - bottom
    img = Image.new("RGB", (width, height), (250, 250, 248))
    draw = ImageDraw.Draw(img)
    font = ImageFont.load_default()

    fmin, fmax = 20.0, 24000.0
    lo = np.log10(fmin)
    hi = np.log10(fmax)
    peak = max(float(np.max(a_db)), float(np.max(b_db)))
    vmin, vmax = peak - 60.0, peak + 3.0

    def x_of(f):
        return left + (np.log10(max(f, fmin)) - lo) / (hi - lo) * plot_w

    def y_of(v):
        return top + (vmax - v) / (vmax - vmin) * plot_h

    # Shade the band where the difference lives.
    draw.rectangle([x_of(14000), top, x_of(24000), top + plot_h],
                   fill=(238, 242, 250))
    for f in (100, 1000, 10000):
        x = x_of(f)
        draw.line([(x, top), (x, top + plot_h)], fill=(210, 210, 210))
        draw.text((x - 10, top + plot_h + 8), f"{f//1000}k" if f >= 1000 else f"{f}",
                  fill=(70, 70, 70), font=font)
    for v in range(int(vmin // 10 * 10), int(vmax) + 1, 10):
        y = y_of(v)
        draw.line([(left, y), (left + plot_w, y)], fill=(225, 225, 225))
        draw.text((8, y - 5), f"{v} dB", fill=(70, 70, 70), font=font)

    # Sample the log axis into one point per pixel, so the plot stays smooth.
    xs = np.arange(left, left + plot_w + 1)
    fs = 10 ** (lo + (xs - left) / plot_w * (hi - lo))
    for values, colour, label in ((a_db, (30, 90, 190), "legacy box average"),
                                  (b_db, (200, 70, 40), "band-limited")):
        ys = np.interp(fs, freq, values)
        pts = [(int(x), int(y_of(v))) for x, v in zip(xs, ys)]
        draw.line(pts, fill=colour, width=2)
        draw.text((left + 12, top + 8 + (0 if colour[0] < 100 else 22)),
                  label, fill=colour, font=font)

    draw.text((left, 18), title, fill=(30, 30, 30), font=font)
    draw.text((x_of(14000) + 4, top + 4), "14-24 kHz", fill=(80, 90, 140), font=font)
    draw.text((left + plot_w // 2 - 30, height - 24), "frequency (Hz, log)",
              fill=(60, 60, 60), font=font)
    img.save(path)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("a", help="reference capture (legacy)")
    ap.add_argument("b", help="comparison capture (band-limited)")
    ap.add_argument("--out", default="tmp/audio-ab", help="output directory")
    ap.add_argument("--seconds", type=float, default=4.0)
    ap.add_argument("--start", type=float, default=None,
                    help="window start in seconds; default: largest residual")
    args = ap.parse_args(argv)

    try:
        rate_a, a = read_pcm(args.a)
        rate_b, b = read_pcm(args.b)
        if rate_a != rate_b:
            raise ValueError(f"sample rates differ: {rate_a} vs {rate_b}")
        n = min(len(a), len(b))
        a, b = a[:n], b[:n]
        win = max(1024, int(args.seconds * rate_a))
        if win > n:
            raise ValueError("window longer than the shorter capture")
        res = a - b
        start = (int(args.start * rate_a) if args.start is not None
                 else worst_window(res, win, max(1, win // 2)))
        start = min(max(0, start), n - win)
        seg_a = a[start:start + win]
        seg_b = b[start:start + win]
        seg_r = res[start:start + win]
        freq, a_db = average_spectrum(seg_a, rate_a)
        _, b_db = average_spectrum(seg_b, rate_a)
    except (OSError, wave.Error, ValueError) as exc:
        print(f"ab_preview: cannot measure: {exc}", file=sys.stderr)
        return 2

    os.makedirs(args.out, exist_ok=True)
    write_pcm(os.path.join(args.out, "clip-legacy.wav"), rate_a, seg_a)
    write_pcm(os.path.join(args.out, "clip-band.wav"), rate_a, seg_b)

    # One-second A/B/A/B with 5 ms fades so the transitions do not click.
    seg = min(rate_a, win)
    fade = max(1, int(0.005 * rate_a))
    parts = []
    for x in (seg_a[:seg], seg_b[:seg], seg_a[:seg], seg_b[:seg]):
        x = x.copy()
        ramp = np.linspace(0.0, 1.0, fade)
        x[:fade] *= ramp
        x[-fade:] *= ramp[::-1]
        parts.append(x)
    write_pcm(os.path.join(args.out, "clip-ab.wav"), rate_a, np.concatenate(parts))

    peak = float(np.max(np.abs(seg_r)))
    if peak > 0:
        write_pcm(os.path.join(args.out, "clip-difference.wav"), rate_a,
                  seg_r * (0.8 * 32767.0 / peak))

    plot_spectrum(os.path.join(args.out, "spectrum.png"), freq, a_db, b_db,
                  "Super Dodge Ball - same 4 s, two synthesizers")

    block = max(1, rate_a // 10)
    ratios = []
    for i in range(0, n - block + 1, block):
        ratios.append(db_ratio(res[i:i + block], a[i:i + block]))
    ratios = np.array(ratios)
    overall = db_ratio(res, a)
    window_db = db_ratio(seg_r, seg_a)
    lines = [
        f"A: {args.a}",
        f"B: {args.b}",
        f"samples compared: {n} at {rate_a} Hz",
        f"overall residual/signal: {overall:.1f} dB",
        f"100 ms blocks: p10 {np.percentile(ratios,10):.1f} dB, "
        f"median {np.median(ratios):.1f} dB, p90 {np.percentile(ratios,90):.1f} dB",
        f"worst {args.seconds:.0f} s window: start {start/rate_a:.2f} s, "
        f"residual/signal {window_db:.1f} dB",
    ]
    for lo, hi in ((0, 5000), (5000, 14000), (14000, 20000), (20000, 24000)):
        mask = (freq >= lo) & (freq < hi)
        da = 10 * np.log10(np.sum(10 ** (a_db[mask] / 10)) + 1e-30)
        db_ = 10 * np.log10(np.sum(10 ** (b_db[mask] / 10)) + 1e-30)
        lines.append(f"{lo:5d}-{hi:5d} Hz: band - legacy {db_ - da:+.1f} dB")
    lines += [
        "",
        f"wrote {args.out}/clip-legacy.wav, clip-band.wav, clip-ab.wav,",
        "      clip-difference.wav (normalised), spectrum.png, metrics.txt",
    ]
    text = "\n".join(lines) + "\n"
    with open(os.path.join(args.out, "metrics.txt"), "w", encoding="utf-8") as f:
        f.write(text)
    print(text, end="")
    return 0


if __name__ == "__main__":
    sys.exit(main())
