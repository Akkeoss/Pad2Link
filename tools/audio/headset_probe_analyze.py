#!/usr/bin/env python3
"""Looks for each headset-probe variant's tone in the microphone recording.

    python3 tools/audio/headset_probe_analyze.py build/headset-plan.txt build/headset-mic.opusraw

For every variant, during its own time slot: the level of its frequency, how far it stands above
the neighbouring frequencies (a pure tone is a narrow peak; speech or noise is not), and how
far it rises above the same frequency outside the slot. Both must be clear for a detection:
that format reached the earpiece (or the controller's actuators: tell them apart by ear). Stay
silent during the probe. Needs numpy and libopus.
"""

from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from mic_bench import decode, load_opus, read_records  # noqa: E402

RATE = 48000


def level_db(x: np.ndarray, frequency: float) -> float:
    if len(x) < 480:
        return -200.0
    n = np.arange(len(x))
    window = np.hanning(len(x))
    c = np.sum(x * window * np.exp(-2j * np.pi * frequency * n / RATE))
    return 20 * np.log10(abs(c) / (np.sum(window) / 2) / 32768 + 1e-12)


def dominant_tones(x: np.ndarray, count: int = 3) -> list[tuple[float, float]]:
    """The narrowest strong peaks between 150 and 6000 Hz: (frequency, prominence over the
    median of +-200 Hz around it). Only peaks at least 15 dB above their surroundings."""
    window = np.hanning(len(x))
    spectrum = 20 * np.log10(np.abs(np.fft.rfft(x * window)) + 1e-9)
    freqs = np.fft.rfftfreq(len(x), 1 / RATE)
    step = freqs[1] - freqs[0]
    span = int(200 / step)
    found = []
    for i in range(int(150 / step), min(int(6000 / step), len(spectrum) - span)):
        if spectrum[i] == spectrum[max(0, i - 3):i + 4].max():
            prominence = spectrum[i] - np.median(spectrum[i - span:i + span])
            if prominence > 15:
                found.append((freqs[i], prominence))
    found.sort(key=lambda f: -f[1])
    return found[:count]


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    variants = []
    end_ms = 0
    for line in Path(sys.argv[1]).read_text().splitlines():
        if line.startswith("V "):
            _, t, index, hz, rest = line.split(" ", 4)
            variants.append((int(t), int(index), float(hz), rest))
        elif line.startswith("E "):
            end_ms = int(line.split()[1])
    audio = decode(load_opus(None), read_records(Path(sys.argv[2])), conceal=True, complexity=None)
    print(f"microphone: {len(audio) / RATE:.1f} s (plan {end_ms / 1000:.1f} s)")
    starts = [v[0] for v in variants] + [end_ms]
    duration_ms = len(audio) * 1000 // RATE

    def segment(t0: float, t1: float) -> np.ndarray | None:
        if t1 > duration_ms or t1 - t0 < 200:
            return None
        return audio[int(t0 / 1000 * RATE):int(t1 / 1000 * RATE)]

    print(f"{'#':>2} {'Hz':>6} {'level':>7} {'peak':>6} {'rise':>6}  variant")
    for k, (t, index, hz, name) in enumerate(variants):
        inside = segment(t, starts[k + 1] - 500)
        if inside is None:
            print(f"{index:>2} {hz:>6.0f}   (not recorded)  {name}")
            continue
        level = level_db(inside, hz)
        neighbours = [level_db(inside, hz + d) for d in (-90, -70, -50, 50, 70, 90)]
        peak = level - float(np.median(neighbours))
        others = [level_db(seg, hz) for s, *_ in variants if s != t
                  for seg in [segment(s, s + 2000)] if seg is not None]
        rise = level - float(np.median(others)) if others else float("nan")
        found = hz > 0 and peak > 15 and (np.isnan(rise) or rise > 10)
        print(f"{index:>2} {hz:>6.0f} {level:>7.1f} {peak:>6.1f} {rise:>6.1f}  {name}{'  <== TONE' if found else ''}")
        tones = dominant_tones(inside)
        if tones:
            print("              strongest narrow peaks: " + ", ".join(f"{f:.0f} Hz ({p:+.0f} dB)" for f, p in tones))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
