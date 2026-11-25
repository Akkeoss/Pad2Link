#!/usr/bin/env python3
"""Compare ways to fill the packets missing from a Bluetooth microphone recording.

    python3 tools/audio/mic_bench.py build/mic-plc.opusraw build/mic-bench/ [--opus15 /path/libopus.so]

Input: a `pad2link-cli mic --ble` recording (2-byte length + Opus packet; length 0 = packet the
controller skipped). Writes one WAV per method, all with the same automatic gain:
  1-plc.wav       classic Opus packet loss concealment (what mic_to_wav.py does)
  2-deep-plc.wav  libopus >= 1.5 decoder at complexity 10 (deep PLC), when --opus15 is given
  3-wsola.wav     no concealment: the received audio is time-stretched back to real time
                  (WSOLA, pitch unchanged)
  0-raw.wav       received audio only, no gain (reference)
Needs numpy and libopus (system libopus for 1 and 3).
"""

from __future__ import annotations

import argparse
import ctypes
import ctypes.util
import wave
from pathlib import Path

import numpy as np

RATE = 48000
PACKET = 960  # 20 ms
MAX_FRAME = 5760
OPUS_SET_COMPLEXITY_REQUEST = 4010


def load_opus(path: str | None) -> ctypes.CDLL:
    lib = ctypes.CDLL(path or ctypes.util.find_library("opus") or "libopus.so.0")
    lib.opus_decoder_create.restype = ctypes.c_void_p
    lib.opus_decoder_create.argtypes = [ctypes.c_int32, ctypes.c_int, ctypes.POINTER(ctypes.c_int)]
    lib.opus_decode.restype = ctypes.c_int
    lib.opus_decode.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32,
                                ctypes.POINTER(ctypes.c_int16), ctypes.c_int, ctypes.c_int]
    lib.opus_decoder_destroy.argtypes = [ctypes.c_void_p]
    lib.opus_decoder_ctl.restype = ctypes.c_int
    lib.opus_get_version_string.restype = ctypes.c_char_p
    return lib


def read_records(path: Path) -> list[bytes | None]:
    data = path.read_bytes()
    records: list[bytes | None] = []
    offset = 0
    while offset + 2 <= len(data):
        length = int.from_bytes(data[offset:offset + 2], "little")
        packet = data[offset + 2:offset + 2 + length]
        offset += 2 + length
        if len(packet) != length:
            break
        records.append(packet if length else None)
    return records


def decode(lib: ctypes.CDLL, records: list[bytes | None], conceal: bool, complexity: int | None) -> np.ndarray:
    err = ctypes.c_int(0)
    decoder = lib.opus_decoder_create(RATE, 1, ctypes.byref(err))
    if err.value != 0:
        raise RuntimeError("opus_decoder_create failed")
    if complexity is not None:
        if lib.opus_decoder_ctl(ctypes.c_void_p(decoder), ctypes.c_int(OPUS_SET_COMPLEXITY_REQUEST),
                                ctypes.c_int(complexity)) != 0:
            raise RuntimeError("OPUS_SET_COMPLEXITY refused (libopus < 1.5?)")
    pcm = (ctypes.c_int16 * MAX_FRAME)()
    out: list[np.ndarray] = []
    for packet in records:
        if packet is None:
            if not conceal:
                continue
            n = lib.opus_decode(decoder, None, 0, pcm, PACKET, 0)
        else:
            n = lib.opus_decode(decoder, packet, len(packet), pcm, MAX_FRAME, 0)
        if n > 0:
            out.append(np.frombuffer(bytes(pcm)[: n * 2], dtype=np.int16).astype(np.float64))
    lib.opus_decoder_destroy(decoder)
    return np.concatenate(out) if out else np.zeros(0)


def wsola(x: np.ndarray, factor: float, frame: int = 1440, tolerance: int = 480) -> np.ndarray:
    """Stretches x by `factor` (> 1 = longer) keeping the pitch: overlap-add of 30 ms Hann
    frames, each one shifted within +-10 ms to best match the previous frame's continuation."""
    hop_out = frame // 2
    hop_in = hop_out / factor
    window = np.hanning(frame)
    count = int((len(x) - frame - 2 * tolerance) / hop_in)
    if count <= 0:
        return x.copy()
    y = np.zeros(count * hop_out + frame)
    norm = np.zeros_like(y)
    previous_end = None  # natural continuation of the last frame taken
    for k in range(count):
        center = int(k * hop_in) + tolerance
        start = center
        if previous_end is not None:
            target = x[previous_end:previous_end + frame]
            best, best_score = center, -np.inf
            for candidate in range(max(0, center - tolerance), min(len(x) - frame, center + tolerance) + 1, 8):
                segment = x[candidate:candidate + frame]
                score = float(np.dot(segment[:hop_out], target[:hop_out]))
                if score > best_score:
                    best, best_score = candidate, score
            start = best
        y[k * hop_out:k * hop_out + frame] += x[start:start + frame] * window
        norm[k * hop_out:k * hop_out + frame] += window
        previous_end = start + hop_out
    norm[norm < 1e-6] = 1.0
    return y / norm


def auto_gain(x: np.ndarray, target_dbfs: float = -6.0) -> np.ndarray:
    """Scales the 99.9th percentile of |x| to target_dbfs, then a soft limiter (tanh, below
    full scale; almost linear at the target level)."""
    if not len(x):
        return x
    level = np.percentile(np.abs(x), 99.9)
    if level < 1:
        return x
    gain = (32767 * 10 ** (target_dbfs / 20)) / level
    return np.tanh(x * gain / 32767) * 32767 * 0.97


def write_wav(path: Path, x: np.ndarray) -> None:
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(np.clip(np.round(x), -32768, 32767).astype("<i2").tobytes())
    peak = float(np.max(np.abs(x))) if len(x) else 0.0
    print(f"  {path.name:16s} {len(x) / RATE:6.2f} s, peak {peak / 32767:5.2f}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("recording", type=Path)
    parser.add_argument("out_dir", type=Path)
    parser.add_argument("--opus15", help="libopus >= 1.5 built with --enable-deep-plc")
    args = parser.parse_args()

    records = read_records(args.recording)
    received = sum(1 for r in records if r is not None)
    print(f"{len(records)} records, {received} packets, {len(records) - received} missing")
    args.out_dir.mkdir(parents=True, exist_ok=True)

    system = load_opus(None)
    print(f"system {system.opus_get_version_string().decode()}")
    raw = decode(system, records, conceal=False, complexity=None)
    write_wav(args.out_dir / "0-raw.wav", raw)
    plc = decode(system, records, conceal=True, complexity=None)
    write_wav(args.out_dir / "1-plc.wav", auto_gain(plc))
    if args.opus15:
        opus15 = load_opus(args.opus15)
        print(f"deep   {opus15.opus_get_version_string().decode()}")
        deep = decode(opus15, records, conceal=True, complexity=10)
        classic15 = decode(opus15, records, conceal=True, complexity=0)
        n = min(len(deep), len(classic15))
        diff = float(np.sqrt(np.mean((deep[:n] - classic15[:n]) ** 2))) if n else 0.0
        print(f"  deep PLC vs classic PLC (same library): RMS difference {diff:.0f}"
              f"{'  -> deep PLC not used for this stream' if diff < 1 else ''}")
        write_wav(args.out_dir / "2-deep-plc.wav", auto_gain(deep))
    stretched = wsola(raw, len(records) / max(received, 1))
    write_wav(args.out_dir / "3-wsola.wav", auto_gain(stretched))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
