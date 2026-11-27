#!/usr/bin/env python3
"""Builds a write plan for `pad2link-cli headset-probe`: candidate formats for the headset
OUTPUT over Bluetooth, each one carrying a tone at its own frequency.

    python3 tools/audio/headset_probe_plan.py build/headset-plan.txt          # 20 ms packets
    python3 tools/audio/headset_probe_plan.py --5ms build/headset-plan-5ms.txt  # 5 ms frames
    python3 tools/audio/headset_probe_plan.py --sweep build/headset-plan-sweep.txt
    python3 tools/audio/headset_probe_plan.py --codecs build/headset-plan-codecs.txt
    python3 tools/audio/headset_probe_plan.py --7fdf build/headset-plan-7fdf.txt
    python3 tools/audio/headset_probe_plan.py --b380 build/headset-plan-b380.txt
    python3 tools/audio/headset_probe_plan.py --audio-cmds build/headset-plan-cmds.txt
    python3 tools/audio/headset_probe_plan.py --audio-cmd 17 03 [payload] build/session/inbox/z-17-03.plan
    python3 tools/audio/headset_probe_plan.py --lc3 2b06 build/session/inbox/lc3-2b06.plan
    PAD2LINK_LC3=/path/to/liblc3.so python3 tools/audio/headset_probe_plan.py --lc3plus 2b06 OUT.plan
    python3 tools/audio/headset_probe_plan.py --console build/session/inbox/a-console.plan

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

--codecs: Opus frame durations and sizes on 2b06, the length byte set to the frame size:
5 ms stereo frames of 40 to 100 bytes, 10 ms frames, standalone 20 ms packets, constant state.

--7fdf: careful look at 7fdf (it disconnected the controller once): single writes 1.5 s apart,
from one zero byte to a short burst of audio frames. Run with `--watch 7fde`; after a
disconnection, resume with `--from <next variant>`.

--b380: b380 carries its command header at byte 1 (report-scan). Frames are 00 + an all-zero
header (no command) + zeros up to an audio offset A, then [state 32] + 50 audio bytes; several
offsets, each with 5 ms Opus frames and with halves of 20 ms packets.

--audio-cmds: the undocumented subcommands of the audio families 17 and 18, one at a time (the
CLI accepts only commands 17 and 18, after the safety check), each followed by 5 ms Opus frames
on 2b06 and on b380 (audio right after the empty command header). Ends with the console values.

--audio-cmd CMD SUB [PAYLOAD] OUT: the same for one command, as a plan for `session` (starts with
the console audio setup, `A`), so that a command crashing the controller loses only its plan.

--lc3 2b06|b380 OUT: LC3 instead of Opus (an inference from latency measurements says the jack
uses LC3), encoded with liblc3 (Ubuntu liblc3-1): 48 kHz, 10 ms and 7.5 ms frames, mono and
stereo, 50 and 100 bytes, in the [00 state len] + data layout (b380: after its empty command
header). A session plan with the console audio setup.

--lc3plus 2b06|b380 OUT: LC3plus 5 ms frames (240 samples, as 17/02 announces), mono and
stereo (one channel per write with states 0F/07, or both channels in one write), 40 to 60
bytes. Needs a liblc3 built with LC3plus (current google/liblc3; Ubuntu's 1.0.4 has only
7.5 and 10 ms): point PAD2LINK_LC3 to it.

--console OUT: the console's own headset stream, as described by PicoSwitch2, BetterJoy2 and
switch2-pico from decrypted console captures: commands 18/04 01, 18/03 07, 17/02, then 48 kHz
stereo CELT Opus, 96 kbit/s CBR, 240-byte packets (TOC 0xFC), each split into 00 04 78 + 120
bytes and 00 02 78 + 120 bytes on 2b06, 5 ms apart; 8 idle packets first. Four quiet tones:
440 Hz and 1000 Hz on both channels, 660 Hz left only, 880 Hz right only.
"""

from __future__ import annotations

import ctypes
import ctypes.util
import math
import os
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


def opus_frames(channels: int, frame: int, bitrate: int, frequency: float, milliseconds: int,
                gains: tuple[float, ...] = (0.5, 0.5)) -> list[bytes]:
    """CBR CELT fullband frames of `frame` samples; size = bitrate * duration / 8. `gains` is the
    tone amplitude of each channel (fraction of full scale)."""
    lib, enc = encoder(channels, frame, bitrate)
    pcm = (ctypes.c_int16 * (frame * channels))()
    out = ctypes.create_string_buffer(1500)
    duration_ms = frame * 1000 // RATE
    config = {120: 28, 240: 29, 480: 30, 960: 31}[frame]
    toc = (config << 3) | (0x04 if channels == 2 else 0)
    expected = bitrate * frame // RATE // 8
    frames = []
    for n in range(milliseconds // duration_ms):
        for i in range(frame):
            v = 32767 * math.sin(2 * math.pi * frequency * (n * frame + i) / RATE)
            for c in range(channels):
                pcm[i * channels + c] = int(gains[c] * v)
        size = lib.opus_encode(ctypes.c_void_p(enc), pcm, frame, out, len(out))
        if size != expected or out.raw[0] != toc:
            raise RuntimeError(f"unexpected frame: {size} bytes (expected {expected}), TOC 0x{out.raw[0]:02X}")
        frames.append(out.raw[:size])
    return frames


def plan_codecs() -> tuple[list[str], int, int]:
    lines = ["# headset-probe codecs on 2b06: V <ms> <index> <Hz> <name> / W <ms> <char> <hex>"]
    t, index = 1000, 0
    # (name, channels, frame samples, bitrate, states)
    configs = [
        ("5 ms stereo 40 B", 2, 240, 64000, (0x0F, 0x07)),
        ("5 ms stereo 60 B", 2, 240, 96000, (0x0F, 0x07)),
        ("5 ms stereo 80 B", 2, 240, 128000, (0x0F, 0x07)),
        ("5 ms stereo 100 B", 2, 240, 160000, (0x0F, 0x07)),
        ("10 ms stereo 50 B", 2, 480, 40000, (0x0F, 0x07)),
        ("10 ms stereo 100 B", 2, 480, 80000, (0x0F, 0x07)),
        ("10 ms mono 50 B", 1, 480, 40000, (0x0F, 0x07)),
        ("20 ms mono 50 B standalone", 1, 960, 20000, (0x0F, 0x07)),
        ("20 ms stereo 100 B standalone", 2, 960, 40000, (0x0F,)),
        ("5 ms stereo 50 B, state 0F constant", 2, 240, 80000, (0x0F,)),
    ]
    for name, channels, frame, bitrate, states in configs:
        frequency = BASE_HZ + STEP_HZ * index
        lines.append(f"V {t} {index} {frequency} 2b06 {name}")
        step = frame * 1000 // RATE
        for n, data in enumerate(opus_frames(channels, frame, bitrate, frequency, TONE_MS)):
            state = states[n % len(states)]
            lines.append(f"W {t + step * n} 2b06 {(bytes([0x00, state, len(data)]) + data).hex()}")
        t += TONE_MS + GAP_MS
        index += 1
    return lines, t, index


def plan_7fdf() -> tuple[list[str], int, int]:
    lines = ["# headset-probe, careful 7fdf writes: V <ms> <index> 0 <name> / W <ms> 7fdf <hex>"]
    frame = opus_frames(2, 240, 80000, 1000, 5)[0]
    packet = opus_frames(1, 960, 40000, 1000, 20)[0]
    steps = [
        ("1 zero byte", [bytes(1)]),
        ("2 zero bytes", [bytes(2)]),
        ("4 zero bytes", [bytes(4)]),
        ("20 zero bytes", [bytes(20)]),
        ("[00 0F 32] + 50 zeros", [bytes([0x00, 0x0F, 0x32]) + bytes(50)]),
        ("[00 01 32] + 50 zeros", [bytes([0x00, 0x01, 0x32]) + bytes(50)]),
        ("[0F 32] + 50 zeros", [bytes([0x0F, 0x32]) + bytes(50)]),
        ("[00 0F 32] + one 5 ms Opus frame", [bytes([0x00, 0x0F, 0x32]) + frame]),
        ("[00 0F 32] + first half of a 20 ms packet", [bytes([0x00, 0x0F, 0x32]) + packet[:50]]),
        ("10 x [00 0F 32] + 5 ms frames, 5 ms apart", [bytes([0x00, 0x0F, 0x32]) + frame] * 10),
    ]
    t = 1000
    for index, (name, payloads) in enumerate(steps):
        lines.append(f"V {t} {index} 0 7fdf {name}")
        for n, payload in enumerate(payloads):
            lines.append(f"W {t + 5 * n} 7fdf {payload.hex()}")
        t += 1500
    return lines, t, len(steps)


def plan_b380() -> tuple[list[str], int, int]:
    lines = ["# headset-probe on b380: V <ms> <index> <Hz> <name> / W <ms> b380 <hex>"]
    t, index = 1000, 0
    for offset in (0x09, 0x0B, 0x11, 0x29, 0x31, 0x41, 0x49):
        for kind in ("5ms", "20ms"):
            frequency = BASE_HZ + STEP_HZ * index
            lines.append(f"V {t} {index} {frequency} b380 audio at 0x{offset:02X}, "
                         + ("5 ms stereo frames, state 0F" if kind == "5ms" else "20 ms packet halves, states 0F/07"))
            head = bytes(offset)  # 00 report ID + 8-byte zero command header + zeros up to the offset
            if kind == "5ms":
                for n, frame in enumerate(opus_frames(2, 240, 80000, frequency, TONE_MS)):
                    lines.append(f"W {t + 5 * n} b380 {(head + bytes([0x0F, len(frame)]) + frame).hex()}")
            else:
                for n, packet in enumerate(opus_frames(1, 960, 40000, frequency, TONE_MS)):
                    lines.append(f"W {t + 20 * n} b380 {(head + bytes([0x0F, 0x32]) + packet[:50]).hex()}")
                    lines.append(f"W {t + 20 * n + 10} b380 {(head + bytes([0x07, 0x32]) + packet[50:]).hex()}")
            t += TONE_MS + GAP_MS
            index += 1
    return lines, t, index


def plan_audio_commands(commands=None) -> tuple[list[str], int, int]:
    lines = ["# headset-probe, audio commands: V <ms> <index> <Hz> <name> / C <ms> <cmd> <sub> <payload> / W ..."]
    t, index = 1000, 0
    commands = commands or [("17", "01", ""), ("17", "03", ""), ("17", "04", ""), ("18", "02", ""), ("18", "04", ""),
                            ("17", "01", "01"), ("18", "02", "07")]
    for cmd, sub, payload in commands:
        for target in ("2b06", "b380"):
            frequency = BASE_HZ + STEP_HZ * index
            lines.append(f"V {t} {index} {frequency} {target} after {cmd}/{sub} {payload or '(no data)'}")
            if target == "2b06":
                lines.append(f"C {t} {cmd} {sub} {payload}".rstrip())
            head = b"" if target == "2b06" else bytes(9)  # b380: 00 + empty command header
            for n, frame in enumerate(opus_frames(2, 240, 80000, frequency, TONE_MS - 100)):
                body = (bytes([0x00]) if target == "2b06" else b"") + bytes([0x0F, len(frame)]) + frame
                lines.append(f"W {t + 100 + 5 * n} {target} {(head + body).hex()}")
            t += TONE_MS + GAP_MS
            index += 1
    lines.append(f"C {t} 17 02 80bb000002f000")
    lines.append(f"C {t + 50} 18 03 07")
    return lines, t + 200, index


# The console's headset stream (PicoSwitch2, BetterJoy2 and switch2-pico, from decrypted console
# captures): 48 kHz stereo CELT-only Opus, 20 ms, 96 kbit/s CBR = 240-byte packets (TOC 0xFC),
# each one split into two writes on 2b06, 5 ms apart: 00 04 78 + bytes 0..119, then
# 00 02 78 + bytes 120..239. The fixed idle packet is FC FF FE + 237 zero bytes.
CONSOLE_IDLE = bytes([0xFC, 0xFF, 0xFE]) + bytes(237)
CONSOLE_GAIN = 0.15  # about -16 dBFS: audible without being loud in a headset


def console_writes(t: int, packet: bytes) -> list[str]:
    assert len(packet) == 240
    return [f"W {t} 2b06 {(bytes([0x00, 0x04, 0x78]) + packet[:120]).hex()}",
            f"W {t + 5} 2b06 {(bytes([0x00, 0x02, 0x78]) + packet[120:]).hex()}"]


def plan_console() -> tuple[list[str], int, int]:
    lines = ["# headset-probe, console headset format: C <ms> <cmd> <sub> <payload> / V ... / W <ms> 2b06 <hex>"]
    # Console order (switch2-pico): 18/04 01 (audio on), 18/03 07 (Stable mode), 17/02 (48 kHz, 2, 240).
    lines += ["C 1000 18 04 01", "C 1300 18 03 07", "C 1600 17 02 80bb000002f000"]
    t = 2000
    for _ in range(8):  # priming, as the console does
        lines += console_writes(t, CONSOLE_IDLE)
        t += 20
    tones = [(440, (CONSOLE_GAIN, CONSOLE_GAIN), "both channels"), (1000, (CONSOLE_GAIN, CONSOLE_GAIN), "both channels"),
             (660, (CONSOLE_GAIN, 0.0), "left only"), (880, (0.0, CONSOLE_GAIN), "right only")]
    for index, (frequency, gains, name) in enumerate(tones):
        lines.append(f"V {t} {index} {frequency} 2b06 console Opus stereo 240 B, {frequency} Hz {name}")
        for packet in opus_frames(2, 960, 96000, frequency, TONE_MS, gains):
            lines += console_writes(t, packet)
            t += 20
        for _ in range(GAP_MS // 20):  # the stream never stops: idle packets between tones
            lines += console_writes(t, CONSOLE_IDLE)
            t += 20
    return lines, t, len(tones)


def lc3_frames(channels: int, frame_us: int, nbytes: int, frequency: float, milliseconds: int) -> list[bytes]:
    """LC3 frames from liblc3, 48 kHz; stereo frames are the left then the right channel frame."""
    lib = ctypes.CDLL(os.environ.get("PAD2LINK_LC3") or ctypes.util.find_library("lc3") or "liblc3.so.1")
    lib.lc3_encoder_size.restype = ctypes.c_uint
    lib.lc3_encoder_size.argtypes = [ctypes.c_int, ctypes.c_int]
    lib.lc3_setup_encoder.restype = ctypes.c_void_p
    lib.lc3_setup_encoder.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
    lib.lc3_encode.restype = ctypes.c_int
    lib.lc3_encode.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
    samples = RATE * frame_us // 1_000_000
    memories = [ctypes.create_string_buffer(lib.lc3_encoder_size(frame_us, RATE)) for _ in range(channels)]
    encoders = [lib.lc3_setup_encoder(frame_us, RATE, RATE, m) for m in memories]
    if not all(encoders):
        raise RuntimeError("lc3_setup_encoder failed")
    pcm = (ctypes.c_int16 * samples)()
    out = ctypes.create_string_buffer(400)
    frames = []
    for n in range(milliseconds * 1000 // frame_us):
        for i in range(samples):
            pcm[i] = int(0.5 * 32767 * math.sin(2 * math.pi * frequency * (n * samples + i) / RATE))
        frame = b""
        for encoder in encoders:
            if lib.lc3_encode(ctypes.c_void_p(encoder), 0, pcm, 1, nbytes, out) != 0:  # 0 = LC3_PCM_FORMAT_S16
                raise RuntimeError("lc3_encode failed")
            frame += out.raw[:nbytes]
        frames.append(frame)
    return frames


def plan_lc3(target: str) -> tuple[list[str], int, int]:
    lines = [f"# headset-probe, LC3 on {target}: V <ms> <index> <Hz> <name> / W <ms> <char> <hex>", "A"]
    t, index = 1000, 0
    head = bytes([0x00]) if target == "2b06" else bytes(9)  # b380: 00 + empty command header
    # (name, channels, frame us, bytes per channel, states)
    configs = [
        ("10 ms mono 50 B", 1, 10000, 50, (0x0F, 0x07)),
        ("10 ms mono 50 B, state 0F", 1, 10000, 50, (0x0F,)),
        ("10 ms mono 100 B", 1, 10000, 100, (0x0F,)),
        ("10 ms stereo 2x50 B", 2, 10000, 50, (0x0F,)),
        ("10 ms stereo 2x40 B", 2, 10000, 40, (0x0F,)),
        ("7.5 ms mono 50 B", 1, 7500, 50, (0x0F, 0x07)),
        ("7.5 ms stereo 2x50 B", 2, 7500, 50, (0x0F,)),
        ("10 ms mono 60 B", 1, 10000, 60, (0x0F,)),
    ]
    for name, channels, frame_us, nbytes, states in configs:
        frequency = BASE_HZ + STEP_HZ * index
        lines.append(f"V {t} {index} {frequency} {target} LC3 48 kHz {name}")
        for n, frame in enumerate(lc3_frames(channels, frame_us, nbytes, frequency, TONE_MS)):
            state = states[n % len(states)]
            ms = t + (n * frame_us) // 1000
            lines.append(f"W {ms} {target} {(head + bytes([state, len(frame)]) + frame).hex()}")
        t += TONE_MS + GAP_MS
        index += 1
    return lines, t, index


def plan_lc3plus(target: str) -> tuple[list[str], int, int]:
    lines = [f"# headset-probe, LC3plus 5 ms on {target}: V <ms> <index> <Hz> <name> / W <ms> <char> <hex>", "A"]
    t, index = 1000, 0
    head = bytes([0x00]) if target == "2b06" else bytes(9)  # b380: 00 + empty command header

    def add(name: str, writes_per_frame):
        nonlocal t, index
        frequency = BASE_HZ + STEP_HZ * index
        lines.append(f"V {t} {index} {frequency} {target} LC3plus 48 kHz {name}")
        for ms, payload in writes_per_frame(frequency):
            lines.append(f"W {t + ms} {target} {(head + payload).hex()}")
        t += TONE_MS + GAP_MS
        index += 1

    def mono(nbytes, states):
        def build(frequency):
            for n, frame in enumerate(lc3_frames(1, 5000, nbytes, frequency, TONE_MS)):
                yield 5 * n, bytes([states[n % len(states)], len(frame)]) + frame
        return build

    def stereo_split(frequency):
        for n, frame in enumerate(lc3_frames(2, 5000, 50, frequency, TONE_MS)):
            yield 5 * n, bytes([0x0F, 50]) + frame[:50]
            yield 5 * n, bytes([0x07, 50]) + frame[50:]

    def stereo_joint(frequency):
        for n, frame in enumerate(lc3_frames(2, 5000, 50, frequency, TONE_MS)):
            yield 5 * n, bytes([0x0F, len(frame)]) + frame

    add("5 ms mono 50 B, state 0F", mono(50, (0x0F,)))
    add("5 ms mono 50 B, states 0F/07", mono(50, (0x0F, 0x07)))
    add("5 ms stereo, L then R in two writes (0F, 07)", stereo_split)
    add("5 ms stereo, L+R in one write (100 B)", stereo_joint)
    add("5 ms mono 40 B, state 0F", mono(40, (0x0F,)))
    add("5 ms mono 60 B, state 0F", mono(60, (0x0F,)))
    add("5 ms mono 50 B, state 07", mono(50, (0x07,)))
    add("5 ms mono 50 B, state 05", mono(50, (0x05,)))
    return lines, t, index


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
    if "--console" in sys.argv:
        rest = sys.argv[sys.argv.index("--console") + 1:]
        if len(rest) != 1:
            print(__doc__.strip(), file=sys.stderr)
            return 2
        lines, t, index = plan_console()
        lines.append(f"E {t + 1000}")
        Path(rest[0]).parent.mkdir(parents=True, exist_ok=True)
        Path(rest[0]).write_text("\n".join(lines) + "\n")
        print(f"console headset format: {index} tones, {t / 1000:.1f} s -> {rest[0]}")
        return 0
    if "--lc3plus" in sys.argv:
        rest = sys.argv[sys.argv.index("--lc3plus") + 1:]
        if len(rest) != 2 or rest[0] not in ("2b06", "b380"):
            print(__doc__.strip(), file=sys.stderr)
            return 2
        lines, t, index = plan_lc3plus(rest[0])
        lines.append(f"E {t + 1000}")
        Path(rest[1]).parent.mkdir(parents=True, exist_ok=True)
        Path(rest[1]).write_text("\n".join(lines) + "\n")
        print(f"LC3plus on {rest[0]}: {index} variants, {t / 1000:.1f} s -> {rest[1]}")
        return 0
    if "--lc3" in sys.argv:
        rest = sys.argv[sys.argv.index("--lc3") + 1:]
        if len(rest) != 2 or rest[0] not in ("2b06", "b380"):
            print(__doc__.strip(), file=sys.stderr)
            return 2
        lines, t, index = plan_lc3(rest[0])
        lines.append(f"E {t + 1000}")
        Path(rest[1]).parent.mkdir(parents=True, exist_ok=True)
        Path(rest[1]).write_text("\n".join(lines) + "\n")
        print(f"LC3 on {rest[0]}: {index} variants, {t / 1000:.1f} s -> {rest[1]}")
        return 0
    if "--audio-cmd" in sys.argv:
        rest = sys.argv[sys.argv.index("--audio-cmd") + 1:]
        if len(rest) not in (3, 4):
            print(__doc__.strip(), file=sys.stderr)
            return 2
        cmd, sub, payload, out = (rest[0], rest[1], rest[2] if len(rest) == 4 else "", rest[-1])
        lines, t, index = plan_audio_commands([(cmd, sub, payload)])
        lines.insert(1, "A")
        lines.append(f"E {t + 1000}")
        Path(out).parent.mkdir(parents=True, exist_ok=True)
        Path(out).write_text("\n".join(lines) + "\n")
        print(f"{cmd}/{sub} {payload or '(no data)'}: {index} variants, {t / 1000:.1f} s -> {out}")
        return 0
    if "--audio-cmds" in sys.argv:
        args = [a for a in sys.argv[1:] if a != "--audio-cmds"]
        lines, t, index = plan_audio_commands()
        lines.append(f"E {t + 1000}")
        Path(args[0]).write_text("\n".join(lines) + "\n")
        print(f"{index} variants, {t / 1000:.1f} s, audio commands -> {args[0]}")
        return 0
    if "--b380" in sys.argv:
        args = [a for a in sys.argv[1:] if a != "--b380"]
        lines, t, index = plan_b380()
        lines.append(f"E {t + 1000}")
        Path(args[0]).write_text("\n".join(lines) + "\n")
        print(f"{index} variants, {t / 1000:.1f} s, b380 -> {args[0]}")
        return 0
    if "--7fdf" in sys.argv:
        args = [a for a in sys.argv[1:] if a != "--7fdf"]
        lines, t, index = plan_7fdf()
        lines.append(f"E {t + 1000}")
        Path(args[0]).write_text("\n".join(lines) + "\n")
        print(f"{index} steps, {t / 1000:.1f} s, careful 7fdf -> {args[0]}")
        return 0
    if "--codecs" in sys.argv:
        args = [a for a in sys.argv[1:] if a != "--codecs"]
        lines, t, index = plan_codecs()
        lines.append(f"E {t + 1000}")
        Path(args[0]).write_text("\n".join(lines) + "\n")
        print(f"{index} variants, {t / 1000:.1f} s, codecs -> {args[0]}")
        return 0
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
