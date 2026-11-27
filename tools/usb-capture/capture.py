#!/usr/bin/env python3
"""Capture the USB identity and behaviour of a Nintendo Switch 2 Pro Controller.

Run in WSL with the controller attached through usbipd-win (see docs/CAPTURE.md):

    sudo python3 tools/usb-capture/capture.py                  # descriptors only (read-only)
    sudo python3 tools/usb-capture/capture.py --init           # + firmware info, calibration, reports
    sudo python3 tools/usb-capture/capture.py --init --guided  # + guided button / stick / IMU capture

Output: fixtures/usb/<date-time>/ (descriptors, raw binaries, JSON logs, summary.md).

Safety: only read-only commands and the initialisation sequence SDL/Steam already send are
used (firmware info, flash *reads*, feature select, report select, LEDs, short rumble).
No flash write, no firmware update, no pairing command is ever sent.
Privacy: the controller serial number is redacted unless --keep-serial is given.
"""

from __future__ import annotations

import argparse
import datetime as dt
import glob
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

try:
    import usb.core
    import usb.util
except ImportError:  # pragma: no cover - environment check
    sys.exit("pyusb manquant : sudo apt install python3-usb")

VID, PID = 0x057E, 0x2069
HID_IF, CMD_IF = 0, 1
# {D8DD60DF-4589-4CC7-9CD2-659D9E648A9F} as stored in the BOS platform capability (little-endian GUID).
MS_OS_20_UUID = bytes.fromhex("DF60DDD8" "8945" "C74C" "9CD2659D9E648A9F")

# Canonical button bits (report 0x09, bytes 3..5 with USB framing) - mirrors
# src/protocol/include/pad2link/protocol/report.hpp
BUTTONS = [
    ("B", 0), ("A", 1), ("Y", 2), ("X", 3), ("R", 4), ("ZR", 5), ("+", 6), ("RS (clic stick droit)", 7),
    ("Bas (croix)", 8), ("Droite (croix)", 9), ("Gauche (croix)", 10), ("Haut (croix)", 11),
    ("L", 12), ("ZL", 13), ("-", 14), ("LS (clic stick gauche)", 15),
    ("HOME", 16), ("Capture", 17), ("GR (dos, droite)", 18), ("GL (dos, gauche)", 19), ("C", 20),
]

FLASH_BLOCKS = {
    0x13000: "factory info (serial at +2)",
    0x13040: "factory gyro bias",
    0x13080: "factory left stick (cal at +0x28)",
    0x130C0: "factory right stick (cal at +0x28)",
    0x13100: "factory accel bias",
    0x1FC000: "user motion calibration",
    0x1FC040: "user left stick (magic B2 A1)",
    0x1FC060: "user stick? (research doc)",
    0x1FC080: "user right stick (SDL)",
}

# SDL / Steam USB initialisation sequence (see src/protocol/src/commands.cpp).
INIT_SEQUENCE = [
    ("07/01 unknown", "07 91 00 01 00 00 00 00"),
    ("0C/02 set feature mask 0x27", "0c 91 00 02 00 04 00 00 27 00 00 00"),
    ("11/01 unknown", "11 91 00 01 00 00 00 00"),
    ("0A/08 rumble setup", "0a 91 00 08 00 14 00 00 01 ff ff ff ff ff ff ff ff 35 00 46 00 00 00 00 00 00 00 00"),
    ("0C/04 enable features 0x27", "0c 91 00 04 00 04 00 00 27 00 00 00"),
    ("01/0C unknown", "01 91 00 0c 00 00 00 00"),
    ("01/01 enable rumble", "01 91 00 01 00 00 00 00"),
    ("08/02 grip buttons", "08 91 00 02 00 04 00 00 01 00 00 00"),
]


def hx(data) -> str:
    return bytes(data).hex(" ")


def encode_hd_rumble(high_freq: int, high_amp: int, low_freq: int, low_amp: int) -> bytes:
    """Same encoding as src/protocol/src/rumble.cpp (ported from SDL, zlib)."""
    return bytes([
        high_freq & 0xFF,
        ((high_amp >> 4) & 0xFC) | ((high_freq >> 8) & 0x03),
        ((high_amp >> 12) | (low_freq << 4)) & 0xFF,
        (low_amp & 0xC0) | ((low_freq >> 4) & 0x3F),
        (low_amp >> 8) & 0xFF,
    ])


def cmd_bytes(text: str) -> bytes:
    return bytes.fromhex(text.replace(" ", ""))


class Capture:
    def __init__(self, out_dir: Path, keep_serial: bool):
        self.out = out_dir
        self.keep_serial = keep_serial
        self.summary: list[str] = []
        self.data: dict = {"captured_at": dt.datetime.now().isoformat(timespec="seconds")}
        self.dev = usb.core.find(idVendor=VID, idProduct=PID)
        if self.dev is None:
            sys.exit("Manette 057e:2069 introuvable. Est-elle attachée à WSL (usbipd attach --wsl) ?")
        self.detached: list[int] = []
        self.claimed: list[int] = []
        self.bulk_out = self.bulk_in = self.hid_in = self.hid_out = None
        self.serial_text: str | None = None

    # ---------------------------------------------------------------- files
    def save_bin(self, name: str, data) -> None:
        (self.out / name).write_bytes(bytes(data))

    def note(self, line: str) -> None:
        print(line)
        self.summary.append(line)

    # ---------------------------------------------------------- descriptors
    def get_descriptor(self, dtype: int, index: int, length: int, windex: int = 0, recipient: int = 0x80):
        return self.dev.ctrl_transfer(recipient, 0x06, (dtype << 8) | index, windex, length)

    def capture_descriptors(self) -> None:
        dev_desc = bytes(self.get_descriptor(0x01, 0, 18))
        self.save_bin("device_descriptor.bin", dev_desc)
        bcd_usb = int.from_bytes(dev_desc[2:4], "little")
        bcd_device = int.from_bytes(dev_desc[12:14], "little")
        self.data["device_descriptor"] = hx(dev_desc)
        self.note(f"bcdUSB {bcd_usb:04x}, bcdDevice {bcd_device:04x} (version matérielle/firmware USB)")

        head = bytes(self.get_descriptor(0x02, 0, 9))
        total = int.from_bytes(head[2:4], "little")
        config = bytes(self.get_descriptor(0x02, 0, total))
        self.save_bin("config_descriptor.bin", config)
        self.data["config_descriptor"] = hx(config)
        self.data["interfaces"] = self.parse_config(config)

        self.capture_strings(dev_desc, config)

        if bcd_usb >= 0x0201:
            self.capture_bos()
        self.capture_ms_os_10()
        self.capture_hid_report_descriptor(config)

        if shutil.which("lsusb"):
            out = subprocess.run(["lsusb", "-v", "-d", f"{VID:04x}:{PID:04x}"], capture_output=True, text=True)
            text = out.stdout
            if self.serial_text and not self.keep_serial:
                # Only on the iSerial line: the USB serial string can be as short as "00".
                text = "".join(
                    line.replace(self.serial_text, "<redacted>") if "iSerial" in line else line
                    for line in text.splitlines(keepends=True)
                )
            (self.out / "lsusb-v.txt").write_text(text)

    def parse_config(self, config: bytes) -> list[dict]:
        interfaces: list[dict] = []
        i = 0
        current: dict | None = None
        while i + 2 <= len(config):
            length, dtype = config[i], config[i + 1]
            if length == 0:
                break
            d = config[i : i + length]
            if dtype == 0x04:  # interface
                current = {
                    "number": d[2], "alt": d[3], "class": d[5], "subclass": d[6], "protocol": d[7],
                    "endpoints": [], "class_descriptors": [],
                }
                interfaces.append(current)
            elif dtype == 0x05 and current is not None:  # endpoint
                attr = d[3]
                kind = ["control", "isochronous", "bulk", "interrupt"][attr & 0x3]
                current["endpoints"].append({
                    "address": f"0x{d[2]:02x}", "type": kind,
                    "max_packet": int.from_bytes(d[4:6], "little"), "interval": d[6],
                })
            elif current is not None:
                current["class_descriptors"].append(hx(d))
            i += length

        names = {0x01: "Audio", 0x03: "HID", 0xFF: "Vendor"}
        self.note("Interfaces :")
        for itf in interfaces:
            eps = ", ".join(f"{e['address']} {e['type']} {e['max_packet']}o/{e['interval']}" for e in itf["endpoints"])
            cls = names.get(itf["class"], f"0x{itf['class']:02x}")
            self.note(f"  #{itf['number']} alt {itf['alt']} {cls} sub 0x{itf['subclass']:02x} : {eps or '-'}")
        return interfaces

    def capture_strings(self, dev_desc: bytes, config: bytes) -> None:
        strings: dict[str, str] = {}
        indexes = {"manufacturer": dev_desc[14], "product": dev_desc[15], "serial": dev_desc[16]}
        for name, idx in indexes.items():
            if not idx:
                continue
            try:
                value = usb.util.get_string(self.dev, idx)
            except (usb.core.USBError, ValueError):
                continue
            if name == "serial":
                self.serial_text = value
                if not self.keep_serial:
                    value = "<redacted>"
            strings[name] = value
        self.data["strings"] = strings
        self.note(f"Chaînes USB : {strings}")

    def capture_bos(self) -> None:
        try:
            head = bytes(self.get_descriptor(0x0F, 0, 5))
            total = int.from_bytes(head[2:4], "little")
            bos = bytes(self.get_descriptor(0x0F, 0, total))
        except usb.core.USBError as e:
            self.note(f"BOS : non disponible ({e})")
            return
        self.save_bin("bos_descriptor.bin", bos)
        self.data["bos_descriptor"] = hx(bos)
        i = 5
        while i + 3 <= len(bos):
            length, cap_type = bos[i], bos[i + 2]
            cap = bos[i : i + length]
            if cap_type == 0x05 and cap[4:20] == MS_OS_20_UUID:
                set_len = int.from_bytes(cap[24:26], "little")
                vendor_code = cap[26]
                self.note(f"MS OS 2.0 : présent (vendor code 0x{vendor_code:02x}, {set_len} octets)")
                try:
                    msos = bytes(self.dev.ctrl_transfer(0xC0, vendor_code, 0, 0x07, set_len))
                    self.save_bin("msos20_descriptor_set.bin", msos)
                    self.data["msos20_descriptor_set"] = hx(msos)
                    if b"W\x00I\x00N\x00U\x00S\x00B" in msos or b"WINUSB" in msos:
                        self.note("  -> déclare WINUSB (Windows lie WinUSB automatiquement)")
                except usb.core.USBError as e:
                    self.note(f"  lecture du jeu MS OS 2.0 impossible : {e}")
            if length == 0:
                break
            i += length

    def capture_ms_os_10(self) -> None:
        try:
            desc = bytes(self.get_descriptor(0x03, 0xEE, 0x12))
        except usb.core.USBError:
            self.note("MS OS 1.0 : absent")
            return
        if len(desc) >= 18 and desc[2:16] == "MSFT100".encode("utf-16-le"):
            vendor_code = desc[16]
            self.note(f"MS OS 1.0 : présent (vendor code 0x{vendor_code:02x})")
            try:
                # Read the 16-byte header first: dwLength covers every function section.
                compat = bytes(self.dev.ctrl_transfer(0xC0, vendor_code, 0, 0x04, 0x10))
                total = int.from_bytes(compat[0:4], "little") if len(compat) >= 4 else 0
                if total > len(compat):
                    compat = bytes(self.dev.ctrl_transfer(0xC0, vendor_code, 0, 0x04, total))
                self.save_bin("msos10_compat_id.bin", compat)
                self.data["msos10_compat_id"] = hx(compat)
            except usb.core.USBError as e:
                self.note(f"  compat ID illisible : {e}")

    # ---------------------------------------------------------------- audio
    @staticmethod
    def parse_audio(config: bytes) -> tuple[list[dict], list[dict]]:
        """UAC1 feature units (AudioControl interface) and isochronous endpoints (AudioStreaming
        alternate settings) of the configuration descriptor."""
        units: list[dict] = []
        endpoints: list[dict] = []
        i = 0
        itf = alt = cls = sub = None
        while i + 2 <= len(config):
            length, dtype = config[i], config[i + 1]
            if length == 0:
                break
            d = config[i : i + length]
            if dtype == 0x04:
                itf, alt, cls, sub = d[2], d[3], d[5], d[6]
            elif dtype == 0x24 and cls == 0x01 and sub == 0x01 and len(d) >= 7 and d[2] == 0x06:
                size = d[5]
                count = (length - 7) // size if size else 0
                controls = [int.from_bytes(d[6 + n * size : 6 + (n + 1) * size], "little") for n in range(count)]
                units.append({"interface": itf, "unit": d[3], "source": d[4], "controls": controls})
            elif dtype == 0x05 and cls == 0x01 and (d[3] & 0x03) == 0x01:
                endpoints.append({"interface": itf, "alt": alt, "address": d[2]})
            i += length
        return units, endpoints

    def capture_audio_controls(self) -> None:
        """Read-only USB audio class requests (UAC1): mute and volume of each feature unit
        (GET_CUR, and GET_MIN/MAX/RES for the volume) and the current sampling frequency of the
        streaming endpoints, so that the virtual controller answers the same values."""
        config = (self.out / "config_descriptor.bin").read_bytes()
        units, endpoints = self.parse_audio(config)
        result: dict = {"feature_units": [], "endpoints": []}
        for interface in sorted({u["interface"] for u in units} | {e["interface"] for e in endpoints}):
            self.claim(interface)

        def get(request_type: int, request: int, value: int, index: int, length: int) -> str:
            try:
                return hx(self.dev.ctrl_transfer(request_type, request, value, index, length))
            except usb.core.USBError as e:
                return f"error: {e}"

        names = {0x81: "cur", 0x82: "min", 0x83: "max", 0x84: "res"}
        for u in units:
            index = (u["unit"] << 8) | u["interface"]
            unit = {"unit": u["unit"], "interface": u["interface"], "source": u["source"],
                    "controls": [f"0x{c:02x}" for c in u["controls"]], "channels": []}
            for channel, controls in enumerate(u["controls"]):
                entry: dict = {"channel": channel}
                if controls & 0x01:  # mute
                    entry["mute"] = {"cur": get(0xA1, 0x81, (0x01 << 8) | channel, index, 1)}
                if controls & 0x02:  # volume, signed 1/256 dB
                    entry["volume"] = {names[r]: get(0xA1, r, (0x02 << 8) | channel, index, 2) for r in names}
                if len(entry) > 1:
                    unit["channels"].append(entry)
            result["feature_units"].append(unit)
            self.note(f"Audio : unité {u['unit']} (source {u['source']}) {unit['channels']}")
        for e in endpoints:
            try:
                self.dev.set_interface_altsetting(e["interface"], e["alt"])
                freq = get(0xA2, 0x81, 0x0100, e["address"], 3)  # SAMPLING_FREQ_CONTROL
                self.dev.set_interface_altsetting(e["interface"], 0)
            except usb.core.USBError as err:
                freq = f"error: {err}"
            result["endpoints"].append({"interface": e["interface"], "alt": e["alt"],
                                        "address": f"0x{e['address']:02x}", "sampling_frequency": freq})
            self.note(f"Audio : endpoint 0x{e['address']:02x} (interface {e['interface']} alt {e['alt']}), "
                      f"fréquence {freq}")
        self.data["audio_controls"] = result

    def capture_hid_report_descriptor(self, config: bytes) -> None:
        for node in glob.glob("/sys/bus/hid/devices/*:057E:2069.*/report_descriptor"):
            data = Path(node).read_bytes()
            self.save_bin("hid_report_descriptor.bin", data)
            self.data["hid_report_descriptor"] = hx(data)
            self.note(f"Descripteur de rapport HID : {len(data)} octets (via sysfs) - {self.describe_hid(data)}")
            return
        # Fallback: GET_DESCRIPTOR(Report) on interface 0, length from the HID class descriptor.
        length = 1024
        i = 0
        while i + 2 <= len(config):
            if config[i + 1] == 0x21 and config[i] >= 9:
                length = int.from_bytes(config[i + 7 : i + 9], "little")
                break
            i += max(config[i], 1)
        try:
            self.claim(HID_IF)
            data = bytes(self.get_descriptor(0x22, 0, length, windex=HID_IF, recipient=0x81))
        except usb.core.USBError as e:
            self.note(f"Descripteur de rapport HID illisible : {e}")
            return
        self.save_bin("hid_report_descriptor.bin", data)
        self.data["hid_report_descriptor"] = hx(data)
        self.note(f"Descripteur de rapport HID : {len(data)} octets - {self.describe_hid(data)}")

    @staticmethod
    def describe_hid(desc: bytes) -> str:
        # First Usage Page / Usage tells whether DirectInput will see a gamepad.
        if desc[:2] == b"\x05\x01" and desc[2:4] in (b"\x09\x04", b"\x09\x05"):
            return "Generic Desktop / Joystick-Gamepad (visible par DirectInput)"
        if desc[:1] == b"\x06":
            return "Vendor-defined (DirectInput ne verra pas de boutons)"
        return f"début {desc[:6].hex(' ')}"

    # ---------------------------------------------------------- interfaces
    def claim(self, interface: int) -> None:
        if interface in self.claimed:
            return
        try:
            if self.dev.is_kernel_driver_active(interface):
                self.dev.detach_kernel_driver(interface)
                self.detached.append(interface)
        except (NotImplementedError, usb.core.USBError):
            pass
        usb.util.claim_interface(self.dev, interface)
        self.claimed.append(interface)

    def release_all(self) -> None:
        for interface in self.claimed:
            try:
                usb.util.release_interface(self.dev, interface)
            except usb.core.USBError:
                pass
        for interface in self.detached:
            try:
                self.dev.attach_kernel_driver(interface)
            except usb.core.USBError:
                pass

    def open_endpoints(self) -> None:
        cfg = self.dev.get_active_configuration()
        cmd_if = cfg[(CMD_IF, 0)]
        hid_if = cfg[(HID_IF, 0)]

        def find(itf, direction, ep_type):
            return usb.util.find_descriptor(
                itf,
                custom_match=lambda e: usb.util.endpoint_direction(e.bEndpointAddress) == direction
                and usb.util.endpoint_type(e.bmAttributes) == ep_type,
            )

        self.bulk_out = find(cmd_if, usb.util.ENDPOINT_OUT, usb.util.ENDPOINT_TYPE_BULK)
        self.bulk_in = find(cmd_if, usb.util.ENDPOINT_IN, usb.util.ENDPOINT_TYPE_BULK)
        self.hid_in = find(hid_if, usb.util.ENDPOINT_IN, usb.util.ENDPOINT_TYPE_INTR)
        self.hid_out = find(hid_if, usb.util.ENDPOINT_OUT, usb.util.ENDPOINT_TYPE_INTR)
        if not (self.bulk_out and self.bulk_in and self.hid_in):
            sys.exit("Endpoints bulk/HID introuvables : configuration inattendue (voir config_descriptor.bin)")
        self.claim(CMD_IF)
        self.claim(HID_IF)

    # ------------------------------------------------------------ commands
    def send(self, label: str, command: bytes, log: list, redact_serial: bool = False) -> bytes | None:
        self.bulk_out.write(command, timeout=1000)
        # Read 64-byte chunks until a short packet, like SDL (a response of exactly 64 bytes
        # has no zero-length packet, so a single large read would time out and lose it).
        received = b""
        while True:
            try:
                part = bytes(self.bulk_in.read(64, timeout=300))
            except usb.core.USBTimeoutError:
                break
            received += part
            if len(part) < 64:
                break
        response = received or None
        shown = response
        if response is not None and redact_serial and not self.keep_serial and len(response) >= 0x10 + 18:
            shown = bytearray(response)
            shown[0x10 + 2 : 0x10 + 18] = b"\x00" * 16
            shown = bytes(shown)
        log.append({"label": label, "request": hx(command), "response": hx(shown) if shown is not None else None})
        return response

    def capture_init(self, log: list) -> None:
        info = self.send("10/01 firmware info", cmd_bytes("10 91 00 01 00 00 00 00"), log)
        if info and len(info) >= 15:
            fw = info[8:11]
            ctype = {0: "Joy-Con (L)", 1: "Joy-Con (R)", 2: "Pro Controller", 3: "GameCube"}.get(info[11], hex(info[11]))
            self.data["firmware"] = {"version": "%d.%d.%d" % tuple(fw), "type": ctype,
                                     "bt_patch": "%d.%d.%d" % tuple(info[12:15])}
            ok = tuple(fw) >= (2, 0, 0)
            self.note(f"Firmware manette : {'%d.%d.%d' % tuple(fw)} ({ctype}) -> audio Bluetooth "
                      f"{'POSSIBLE (>= 2.0.0)' if ok else 'IMPOSSIBLE (< 2.0.0)'}")
        else:
            self.note("Firmware manette : pas de réponse à 10/01")

        blocks: dict[str, str] = {}
        for address, label in FLASH_BLOCKS.items():
            request = cmd_bytes("02 91 00 01 00 08 00 00 00 00 00 00") + address.to_bytes(4, "little")
            response = self.send(f"02/01 read 0x{address:06x} {label}", request, log, redact_serial=address == 0x13000)
            if response and len(response) >= 0x50:
                block = bytearray(response[0x10:0x50])
                if address == 0x13000 and not self.keep_serial:
                    block[2:18] = b"\x00" * 16
                blocks[f"0x{address:06x}"] = hx(block)
                self.save_bin(f"flash_{address:06x}.bin", block)
        self.data["flash_blocks"] = blocks

        for label, text in INIT_SEQUENCE:
            self.send(label, cmd_bytes(text), log)
        self.send("03/0A select report 0x09", cmd_bytes("03 91 00 0a 00 04 00 00 09 00 00 00"), log)
        self.send("03/0D start USB HID output", cmd_bytes("03 91 00 0d 00 08 00 00 01 00 ff ff ff ff ff ff"), log)
        self.send("09/07 player LED 1", cmd_bytes("09 91 00 07 00 08 00 00 01 00 00 00 00 00 00 00"), log)

    def read_reports(self, seconds: float) -> list[tuple[float, bytes]]:
        reports = []
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            try:
                data = bytes(self.hid_in.read(64, timeout=50))
            except usb.core.USBTimeoutError:
                continue
            reports.append((time.monotonic(), data))
        return reports

    def select_report(self, report_id: int, log: list) -> None:
        self.send(f"03/0A select report 0x{report_id:02x}",
                  cmd_bytes("03 91 00 0a 00 04 00 00") + bytes([report_id, 0, 0, 0]), log)

    def rumble_pulse(self) -> None:
        if self.hid_out is None:
            return
        report = bytearray(64)
        report[0] = 0x02
        amplitude = 0x4000 * 29000 // 0xFFFF  # quarter strength, SDL safety scaling
        on = encode_hd_rumble(0x187, amplitude, 0x112, amplitude)
        off = encode_hd_rumble(0x187, 0, 0x112, 0)
        for seq in range(9):  # ~100 ms at the SDL 12 ms cadence, then stop
            block = bytes([0x50 | (seq & 0xF)]) + (on if seq < 8 else off)
            report[0x01:0x07] = block
            report[0x11:0x17] = block
            self.hid_out.write(bytes(report), timeout=100)
            time.sleep(0.012)

    # -------------------------------------------------------------- guided
    def guided(self, log: list) -> dict:
        print("\n=== Capture guidée (Entrée pour chaque étape, 'p' + Entrée pour passer) ===")
        input("Pose la manette sans rien toucher, puis Entrée...")
        idle = self.read_reports(0.5)
        if not idle:
            self.note("Aucun rapport HID reçu : capture guidée impossible")
            return {}
        base = int.from_bytes(idle[-1][1][3:6], "little")
        results: dict = {"buttons": {}, "sticks": {}}
        mismatches = []
        for name, expected_bit in BUTTONS:
            if input(f"Maintiens [{name}] enfoncé, puis Entrée... ").strip().lower() == "p":
                continue
            seen = 0
            for _, rep in self.read_reports(0.4):
                if rep and rep[0] == 0x09 and len(rep) >= 6:
                    seen |= int.from_bytes(rep[3:6], "little") ^ base
            bits = [b for b in range(24) if seen & (1 << b)]
            results["buttons"][name] = bits
            status = "OK" if bits == [expected_bit] else f"ATTENDU bit {expected_bit}"
            if bits != [expected_bit]:
                mismatches.append(name)
            print(f"   bits {bits} {status}")
            input("   Relâche, puis Entrée...")
        self.note("Boutons : " + ("tous conformes au mapping" if not mismatches else f"écarts sur {mismatches}"))

        for stick, offset in (("gauche", 6), ("droit", 9)):
            if input(f"Fais des grands cercles avec le stick {stick} pendant 3 s (Entrée pour démarrer)... ").strip() == "p":
                continue
            xs, ys = [], []
            for _, rep in self.read_reports(3.0):
                if rep and rep[0] == 0x09 and len(rep) >= offset + 3:
                    xs.append(rep[offset] | ((rep[offset + 1] & 0x0F) << 8))
                    ys.append((rep[offset + 1] >> 4) | (rep[offset + 2] << 4))
            if xs:
                results["sticks"][stick] = {"x": [min(xs), max(xs)], "y": [min(ys), max(ys)]}
                self.note(f"Stick {stick} : x {min(xs)}..{max(xs)}, y {min(ys)}..{max(ys)}")

        answer = input("Branche un casque sur la manette si tu en as un (sinon 'p'), puis Entrée... ").strip()
        if answer != "p":
            states = {rep[0x0E] for _, rep in self.read_reports(1.0) if rep and rep[0] == 0x09 and len(rep) > 0x0E}
            results["headset_states"] = sorted(states)
            self.note(f"Octet casque observé : {[hex(s) for s in states]}")

        input("Bouge et tourne la manette pendant 3 s (IMU, rapport 0x09 puis 0x05). Entrée pour démarrer...")
        imu09 = self.read_reports(1.5)
        self.select_report(0x05, log)
        imu05 = self.read_reports(1.5)
        self.select_report(0x09, log)
        with open(self.out / "reports_imu.jsonl", "w") as f:
            for t, rep in imu09 + imu05:
                f.write(json.dumps({"t": round(t, 6), "data": hx(rep)}) + "\n")
        self.note(f"IMU : {len(imu09)} rapports 0x09 et {len(imu05)} rapports 0x05 enregistrés")
        return results

    # ---------------------------------------------------------------- main
    def finish(self) -> None:
        self.release_all()
        (self.out / "capture.json").write_text(json.dumps(self.data, indent=2, ensure_ascii=False))
        (self.out / "summary.md").write_text("# Capture USB Switch 2 Pro Controller\n\n" +
                                             "\n".join(f"- {line}" for line in self.summary) + "\n")
        uid, gid = os.environ.get("SUDO_UID"), os.environ.get("SUDO_GID")
        if uid and gid:  # give the files back to the user who ran sudo
            for path in [self.out, *self.out.iterdir()]:
                os.chown(path, int(uid), int(gid))
        print(f"\nCapture enregistrée dans {self.out}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--init", action="store_true", help="initialise la manette et lit firmware/calibration/rapports")
    parser.add_argument("--guided", action="store_true", help="capture guidée boutons/sticks/casque/IMU (implique --init)")
    parser.add_argument("--rumble", action="store_true", help="envoie une courte vibration de test (implique --init)")
    parser.add_argument("--audio", action="store_true", help="lit les réglages audio USB (volume, coupure, fréquence)")
    parser.add_argument("--seconds", type=float, default=3.0, help="durée de capture des rapports au repos")
    parser.add_argument("--keep-serial", action="store_true", help="ne pas masquer le numéro de série")
    parser.add_argument("--out", type=Path, default=None, help="dossier de sortie")
    args = parser.parse_args()
    if os.geteuid() != 0:
        sys.exit("Lance ce script avec sudo (accès USB brut).")

    repo = Path(__file__).resolve().parents[2]
    out = args.out or repo / "fixtures" / "usb" / dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=True)

    cap = Capture(out, args.keep_serial)
    try:
        cap.capture_descriptors()
        if args.audio:
            cap.capture_audio_controls()
        if args.init or args.guided or args.rumble:
            cap.open_endpoints()
            log: list = []
            cap.capture_init(log)
            reports = cap.read_reports(args.seconds)
            with open(out / "reports_idle.jsonl", "w") as f:
                for t, rep in reports:
                    f.write(json.dumps({"t": round(t, 6), "data": hx(rep)}) + "\n")
            if len(reports) > 1:
                rate = (len(reports) - 1) / (reports[-1][0] - reports[0][0])
                ids = sorted({f"0x{r[0]:02x}" for _, r in reports if r})
                cap.note(f"Rapports HID : {len(reports)} reçus, ~{rate:.0f} Hz, IDs {ids}")
            else:
                cap.note("Rapports HID : aucun reçu après l'init")
            if args.rumble:
                input("Test vibration : tiens la manette, puis Entrée...")
                cap.rumble_pulse()
                answer = input("As-tu senti une vibration ? (o/n) ").strip().lower()
                cap.note(f"Vibration (rapport 0x02 USB) : {'OK' if answer == 'o' else 'NON ressentie'}")
            if args.guided:
                cap.data["guided"] = cap.guided(log)
            (out / "init_log.json").write_text(json.dumps(log, indent=2))
    finally:
        cap.finish()


if __name__ == "__main__":
    main()
