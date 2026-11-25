#!/usr/bin/env python3
"""Builds a write plan for `pad2link-cli headset-probe`: candidate formats for the headset
OUTPUT over Bluetooth, each one carrying a tone at its own frequency.

    python3 tools/audio/headset_probe_plan.py build/headset-plan.txt          # 20 ms packets
    python3 tools/audio/headset_probe_plan.py --5ms build/headset-plan-5ms.txt  # 5 ms frames
    python3 tools/audio/headset_probe_plan.py --sweep build/headset-plan-sweep.txt

The headset's microphone hears its own earpiece: while the plan plays, `headset-probe` records
the microphone, and tools/audio/headset_probe_analyze.py looks for each variant's frequency.
The tone is Opus like the microphone's stream (48 kHz, mono, CELT fullband, 20 ms, CBR 40 kbps,
TOC 0xF8, 100-byte packets). Plan lines: `V <ms> <index> <frequency> <name>` starts a variant,
`W <ms> <characteristic> <hex>` is one write. Only the two candidate output characteristics are
used: 2b06 (named "headset audio" by ndeadly) and 7fdf (unknown output).

--5ms: the console's command 17/02 announces 48000 Hz, 2 and 240 (5 ms at 48 kHz), and each
2b06 write carries 50 bytes: one complete Opus frame of 5 ms per write (80 kbit/s), mono or
stereo, one write every 5 ms, on 2b06 only (7fdf disconnected the controller).

--sweep: raw PCM on 2b06 (is it a haptic waveform rather than Opus?), then the console's audio
commands with other values (`C <ms> <command> <subcommand> <payload>` lines: 17/02 fifth byte
1-4, 18/03 value), each followed by a 5 ms Opus tone. Only 17 and 18 are accepted by the CLI.
"""

from __future__ import annotations

import ctypes
import ctypes.util
import math
import sys
from pathlib import Path

RATE, FRAME = 48000, 960  # 20 ms
OPUS_APPLICATION_RESTRICTED_LOWDELAY = 2051  # CELT only
OPUS_SET_BITRATE, OPUS_SET_VBR, OPUS_SET_BANDWIDTH, OPUS_SET_COMPLEXITY = 4002, 4006, 4008, 4010
OPUS_BANDWIDTH_FULLBAND = 1105

TONE_MS, GAP_MS = 2500, 500
BASE_HZ, STEP_HZ = 500, 150


def encoder(channels: int = 1, frame: int = FRAME, bitrate: int = 40000):
    lib = ctypes.CDLL(ctypes.util.find_library("opus") or "libopus.so.0")
    lib.opus_encoder_create.restype = ctypes.c_void_p
    lib.opus_encoder_create.argtypes = [ctypes.c_int32, ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_int)]
    lib.opus_encode.restype = ctypes.c_int32
    lib.opus_encode.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int16), ctypes.c_int, ctypes.c_char_p,
                                ctypes.c_int32]
    lib.opus_encoder_ctl.restype = ctypes.c_int
    err = ctypes.c_int(0)
    enc = lib.opus_encoder_create(RATE, channels, OPUS_APPLICATION_RESTRICTED_LOWDELAY, ctypes.byref(err))
    if err.value:
        raise RuntimeError("opus_encoder_create failed")
    for request, value in ((OPUS_SET_BITRATE, bitrate), (OPUS_SET_VBR, 0), (OPUS_SET_BANDWIDTH, OPUS_BANDWIDTH_FULLBAND),
                           (OPUS_SET_COMPLEXITY, 10)):
        if lib.opus_encoder_ctl(ctypes.c_void_p(enc), ctypes.c_int(request), ctypes.c_int(value)) != 0:
            raise RuntimeError(f"opus_encoder_ctl {request} failed")
    return lib, enc


def tone_packets(lib, enc, frequency: float, milliseconds: int) -> list[bytes]:
    packets = []
    pcm = (ctypes.c_int16 * FRAME)()
    out = ctypes.create_string_buffer(400)
    for n in range(milliseconds // 20):
        for i in range(FRAME):
            t = (n * FRAME + i) / RATE
            pcm[i] = int(0.5 * 32767 * math.sin(2 * math.pi * frequency * t))  # -6 dBFS
        size = lib.opus_encode(ctypes.c_void_p(enc), pcm, FRAME, out, len(out))
        if size != 100 or out.raw[0] != 0xF8:
            raise RuntimeError(f"unexpected packet: {size} bytes, TOC 0x{out.raw[0]:02X}")
        packets.append(out.raw[:100])
    return packets


# Layouts: packet (100 bytes) -> list of (delay in ms within the 20 ms slot, payload).
def mirror(first: int, second: int):
    return lambda p: [(0, bytes([0x00, first, 0x32]) + p[:50]), (0, bytes([0x00, second, 0x32]) + p[50:])]


def with_rumble(silent_block: int):
    # Rumble report 0x02 layout (00 + left + right blocks of `silent_block` bytes) then state, length, audio.
    def build(p):
        rumble = bytes(1 + 2 * silent_block)
        return [(0, rumble + bytes([0x0F, 0x32]) + p[:50]), (0, rumble + bytes([0x07, 0x32]) + p[50:])]
    return build


LAYOUTS = [
    ("[00 0F 32]+50, [00 07 32]+50 (mic mirror)", mirror(0x0F, 0x07)),
    ("[00 0D 32]+50, [00 05 32]+50 (headphones state)", mirror(0x0D, 0x05)),
    ("[0F 32]+50, [07 32]+50", lambda p: [(0, bytes([0x0F, 0x32]) + p[:50]), (0, bytes([0x07, 0x32]) + p[50:])]),
    ("[00]+100", lambda p: [(0, b"\x00" + p)]),
    ("raw 100", lambda p: [(0, p)]),
    ("[00 0F 64]+100", lambda p: [(0, bytes([0x00, 0x0F, 0x64]) + p)]),
    ("mic mirror, halves 10 ms apart", lambda p: [(0, bytes([0x00, 0x0F, 0x32]) + p[:50]),
                                                  (10, bytes([0x00, 0x07, 0x32]) + p[50:])]),
    ("silent rumble 00+16+16, then state, length, 50", with_rumble(16)),
]
CHARACTERISTICS = ["2b06", "7fdf"]

FRAME_5MS = 240
STATES_5MS = [("0F/07 alternating", (0x0F, 0x07)), ("07", (0x07,)), ("05", (0x05,)), ("0D/05 alternating", (0x0D, 0x05))]


def frames_5ms(channels: int, frequency: float, milliseconds: int) -> list[bytes]:
    lib, enc = encoder(channels, FRAME_5MS, 80000)
    pcm = (ctypes.c_int16 * (FRAME_5MS * channels))()
    out = ctypes.create_string_buffer(400)
    toc = 0xE8 | (0x04 if channels == 2 else 0)  # config 29: CELT fullband 5 ms
    frames = []
    for n in range(milliseconds // 5):
        for i in range(FRAME_5MS):
            v = int(0.5 * 32767 * math.sin(2 * math.pi * frequency * (n * FRAME_5MS + i) / RATE))
            for c in range(channels):
                pcm[i * channels + c] = v
        size = lib.opus_encode(ctypes.c_void_p(enc), pcm, FRAME_5MS, out, len(out))
        if size != 50 or out.raw[0] != toc:
            raise RuntimeError(f"unexpected 5 ms frame: {size} bytes, TOC 0x{out.raw[0]:02X}")
        frames.append(out.raw[:50])
    return frames


def plan_5ms() -> tuple[list[str], int, int]:
    lines = ["# headset-probe plan (5 ms Opus frames on 2b06): V <ms> <index> <Hz> <name> / W <ms> <char> <hex>"]
    t, index = 1000, 0
    for channels in (2, 1):
        for state_name, states in STATES_5MS:
            frequency = BASE_HZ + STEP_HZ * index
            lines.append(f"V {t} {index} {frequency} 2b06 5 ms {'stereo' if channels == 2 else 'mono'}, "
                         f"[00 state 32]+50, state {state_name}")
            for n, frame in enumerate(frames_5ms(channels, frequency, TONE_MS)):
                state = states[n % len(states)]
                lines.append(f"W {t + 5 * n} 2b06 {(bytes([0x00, state, 0x32]) + frame).hex()}")
            t += TONE_MS + GAP_MS
            index += 1
    return lines, t, index


def pcm_payloads(kind: str, milliseconds: int) -> list[bytes]:
    """50-byte blocks of raw samples, one per 5 ms write."""
    blocks = []
    phase = 0
    for _ in range(milliseconds // 5):
        if kind == "s8":
            data = bytes(int(100 * math.sin(2 * math.pi * (phase + i) / 10)) & 0xFF for i in range(50))
            phase += 50
        elif kind == "u8":
            data = bytes(128 + int(100 * math.sin(2 * math.pi * (phase + i) / 10)) for i in range(50))
            phase += 50
        elif kind == "s16":
            data = b"".join(int(16000 * math.sin(2 * math.pi * (phase + i) / 10)).to_bytes(2, "little", signed=True)
                            for i in range(25))
            phase += 25
        elif kind == "zero":
            data = bytes(50)
        else:  # constant
            data = bytes([0x40] * 50)
        blocks.append(data)
    return blocks


def plan_sweep() -> tuple[list[str], int, int]:
    lines = ["# headset-probe sweep: V <ms> <index> <Hz> <name> / W <ms> <char> <hex> / C <ms> <cmd> <sub> <payload>"]
    t, index = 1000, 0
    for kind, name in (("s8", "PCM 8-bit signed, period 10"), ("u8", "PCM 8-bit unsigned, period 10"),
                       ("s16", "PCM 16-bit LE, period 10 samples"), ("zero", "zeros (control)"),
                       ("const", "constant 0x40")):
        lines.append(f"V {t} {index} 0 2b06 {name}")
        for n, data in enumerate(pcm_payloads(kind, TONE_MS)):
            lines.append(f"W {t + 5 * n} 2b06 {(bytes([0x00, 0x0F, 0x32]) + data).hex()}")
        t += TONE_MS + GAP_MS
        index += 1
    settings = [(f"17/02 48000 Hz, {b}, 240", f"C {{t}} 17 02 80bb0000{b:02x}f000", 1 if b == 1 else 2) for b in (1, 2, 3, 4)]
    settings += [(f"18/03 {v:02X}", f"C {{t}} 18 03 {v:02x}", 2) for v in (0x01, 0x05, 0x0D, 0x0F, 0x00)]
    for name, command, channels in settings:
        frequency = BASE_HZ + STEP_HZ * index
        lines.append(f"V {t} {index} {frequency} 2b06 5 ms Opus tone after {name}")
        lines.append(command.format(t=t))
        for n, frame in enumerate(frames_5ms(channels, frequency, TONE_MS - 100)):
            state = (0x0F, 0x07)[n % 2]
            lines.append(f"W {t + 100 + 5 * n} 2b06 {(bytes([0x00, state, 0x32]) + frame).hex()}")
        t += TONE_MS + GAP_MS
        index += 1
    # Back to the console's values.
    lines.append(f"C {t} 17 02 80bb000002f000")
    lines.append(f"C {t + 50} 18 03 07")
    return lines, t + 200, index


def main() -> int:
    if "--sweep" in sys.argv:
        args = [a for a in sys.argv[1:] if a != "--sweep"]
        lines, t, index = plan_sweep()
        lines.append(f"E {t + 1000}")
        Path(args[0]).write_text("\n".join(lines) + "\n")
        print(f"{index} variants, {t / 1000:.1f} s, sweep -> {args[0]}")
        return 0
    args = [a for a in sys.argv[1:] if a != "--5ms"]
    if len(args) != 1:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    if "--5ms" in sys.argv:
        lines, t, index = plan_5ms()
        lines.append(f"E {t + 1000}")
        Path(args[0]).write_text("\n".join(lines) + "\n")
        print(f"{index} variants, {t / 1000:.1f} s, 5 ms frames -> {args[0]}")
        return 0
    lib, enc = encoder()
    lines = ["# headset-probe plan: V <ms> <index> <Hz> <name> / W <ms> <characteristic> <hex>"]
    t = 1000  # let the microphone settle first
    index = 0
    for characteristic in CHARACTERISTICS:
        for name, layout in LAYOUTS:
            frequency = BASE_HZ + STEP_HZ * index
            lines.append(f"V {t} {index} {frequency} {characteristic} {name}")
            for n, packet in enumerate(tone_packets(lib, enc, frequency, TONE_MS)):
                for delay, payload in layout(packet):
                    lines.append(f"W {t + 20 * n + delay} {characteristic} {payload.hex()}")
            t += TONE_MS + GAP_MS
            index += 1
    lines.append(f"E {t + 1000}")
    Path(args[0]).write_text("\n".join(lines) + "\n")
    print(f"{index} variants, {t / 1000:.1f} s, frequencies {BASE_HZ}-{BASE_HZ + STEP_HZ * (index - 1)} Hz -> {args[0]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
