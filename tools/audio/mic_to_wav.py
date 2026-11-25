#!/usr/bin/env python3
"""Decode a microphone recording of `pad2link-cli mic --ble` into a WAV file.

    python3 tools/audio/mic_to_wav.py [--no-conceal] build/mic.opusraw [build/mic.wav]

Input: one 2-byte little-endian length, then one Opus packet, repeated (48 kHz, mono, 20 ms).
A zero length marks a packet the controller skipped: 20 ms of Opus packet loss concealment,
or nothing with --no-conceal.
Uses the system libopus through ctypes (Ubuntu: libopus0, usually already installed).
"""

from __future__ import annotations

import ctypes
import ctypes.util
import sys
import wave
from pathlib import Path

RATE, CHANNELS, MAX_FRAME = 48000, 1, 5760  # 120 ms at 48 kHz, the largest Opus frame
PACKET_FRAMES = 960  # 20 ms


def load_opus() -> ctypes.CDLL:
    name = ctypes.util.find_library("opus") or "libopus.so.0"
    lib = ctypes.CDLL(name)
    lib.opus_decoder_create.restype = ctypes.c_void_p
    lib.opus_decoder_create.argtypes = [ctypes.c_int32, ctypes.c_int, ctypes.POINTER(ctypes.c_int)]
    lib.opus_decode.restype = ctypes.c_int
    lib.opus_decode.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32,
                                ctypes.POINTER(ctypes.c_int16), ctypes.c_int, ctypes.c_int]
    lib.opus_decoder_destroy.argtypes = [ctypes.c_void_p]
    lib.opus_strerror.restype = ctypes.c_char_p
    return lib


def main() -> int:
    args = sys.argv[1:]
    conceal = "--no-conceal" not in args
    args = [a for a in args if a != "--no-conceal"]
    if len(args) not in (1, 2):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    source = Path(args[0])
    target = Path(args[1]) if len(args) == 2 else source.with_suffix(".wav")
    data = source.read_bytes()

    opus = load_opus()
    err = ctypes.c_int(0)
    decoder = opus.opus_decoder_create(RATE, CHANNELS, ctypes.byref(err))
    if err.value != 0:
        print(f"opus_decoder_create: {opus.opus_strerror(err.value).decode()}", file=sys.stderr)
        return 1

    pcm = (ctypes.c_int16 * (MAX_FRAME * CHANNELS))()
    frames: list[bytes] = []
    packets = errors = concealed = 0
    offset = 0
    while offset + 2 <= len(data):
        length = int.from_bytes(data[offset:offset + 2], "little")
        packet = data[offset + 2:offset + 2 + length]
        offset += 2 + length
        if len(packet) != length:
            break  # truncated last record
        if length == 0:
            if conceal:
                samples = opus.opus_decode(decoder, None, 0, pcm, PACKET_FRAMES, 0)
                if samples > 0:
                    concealed += 1
                    frames.append(bytes(ctypes.cast(pcm, ctypes.POINTER(ctypes.c_char * (samples * CHANNELS * 2))).contents))
            continue
        packets += 1
        samples = opus.opus_decode(decoder, packet, length, pcm, MAX_FRAME, 0)
        if samples < 0:
            errors += 1
            samples = opus.opus_decode(decoder, None, 0, pcm, PACKET_FRAMES, 0)  # concealment: 20 ms
            if samples < 0:
                continue
        frames.append(bytes(ctypes.cast(pcm, ctypes.POINTER(ctypes.c_char * (samples * CHANNELS * 2))).contents))
    opus.opus_decoder_destroy(decoder)

    audio = b"".join(frames)
    with wave.open(str(target), "wb") as out:
        out.setnchannels(CHANNELS)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(audio)

    peak = max((abs(int.from_bytes(audio[i:i + 2], "little", signed=True)) for i in range(0, len(audio), 2)), default=0)
    seconds = len(audio) / (2 * CHANNELS * RATE)
    print(f"{packets} packet(s), {concealed} concealed, {errors} decode error(s), {seconds:.2f} s, "
          f"peak {peak} / 32767 -> {target}")
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
