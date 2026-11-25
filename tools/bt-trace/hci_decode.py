#!/usr/bin/env python3
"""Decodes the HCI packets of a Windows Bluetooth trace exported by export_hci.ps1.

    python3 -I tools/bt-trace/hci_decode.py hci.tsv [--all]

The trace: `wpr -start BluetoothStack.wprp!BluetoothStack.Verbose -filemode` (profile from
microsoft/busiotools), reproduce, `wpr -stop bt.etl`. Event 402 of Microsoft-Windows-BTH-BTHPORT
carries each HCI packet (BIP_Type 1 command, 2 event, 3 ACL in, 4 ACL out; ACL data truncated
to 11 bytes). Prints connection, connection parameter, encryption and SMP traffic; --all also
prints the other commands and events. Keys (LTK) are never printed.
"""

from __future__ import annotations

import collections
import sys

LE_SUBEVENTS = {
    0x01: "LE Connection Complete", 0x02: "LE Advertising Report", 0x03: "LE Connection Update Complete",
    0x04: "LE Read Remote Features Complete", 0x05: "LE Long Term Key Request",
    0x06: "LE Remote Connection Parameter Request", 0x07: "LE Data Length Change",
    0x0A: "LE Enhanced Connection Complete", 0x0C: "LE PHY Update Complete",
    0x0D: "LE Extended Advertising Report", 0x14: "LE Channel Selection Algorithm",
}
COMMANDS = {
    0x0406: "Disconnect", 0x0C03: "Reset", 0x1405: "Read RSSI", 0x200B: "LE Set Scan Parameters",
    0x200C: "LE Set Scan Enable", 0x200D: "LE Create Connection", 0x2011: "LE Add Device To Accept List",
    0x2012: "LE Remove Device From Accept List", 0x2013: "LE Connection Update", 0x2015: "LE Read Channel Map",
    0x2016: "LE Read Remote Features", 0x2019: "LE Start Encryption", 0x201A: "LE Long Term Key Request Reply",
    0x201B: "LE Long Term Key Request Negative Reply", 0x2020: "LE Remote Connection Parameter Request Reply",
    0x2021: "LE Remote Connection Parameter Request Negative Reply", 0x2022: "LE Set Data Length",
    0x2030: "LE Read PHY", 0x2032: "LE Set PHY", 0x2043: "LE Extended Create Connection",
}
SECRET_COMMANDS = {0x2019, 0x201A}  # carry the LTK
INTERESTING_COMMANDS = {0x0406, 0x200D, 0x2013, 0x2019, 0x201A, 0x201B, 0x2020, 0x2021, 0x2043}
SMP_CODES = {
    0x01: "Pairing Request", 0x02: "Pairing Response", 0x03: "Pairing Confirm", 0x04: "Pairing Random",
    0x05: "Pairing Failed", 0x06: "Encryption Information", 0x07: "Central Identification",
    0x0B: "Security Request", 0x0C: "Pairing Public Key", 0x0D: "Pairing DHKey Check",
}
L2CAP_SIGNALS = {0x01: "Command Reject", 0x12: "Connection Parameter Update Request",
                 0x13: "Connection Parameter Update Response"}


def u16(b: bytes, i: int) -> int:
    return b[i] | b[i + 1] << 8


def interval(units: int) -> str:
    return f"{units * 1.25:.2f}"


def address(b: bytes) -> str:
    return ":".join(f"{x:02X}" for x in reversed(b))


def command(b: bytes, show_all: bool) -> str | None:
    op = u16(b, 0)
    name = COMMANDS.get(op, f"opcode 0x{op:04X}")
    if op not in INTERESTING_COMMANDS and not show_all:
        return None
    p = b[3:]
    detail = ""
    if op in (0x2013, 0x2020) and len(p) >= 10:
        detail = (f" handle 0x{u16(p, 0):04X} interval {interval(u16(p, 2))}-{interval(u16(p, 4))} ms"
                  f" latency {u16(p, 6)} timeout {u16(p, 8) * 10} ms")
    elif op == 0x200D and len(p) >= 25:
        detail = (f" peer {address(p[6:12])} own address type {p[12]}"
                  f" interval {interval(u16(p, 13))}-{interval(u16(p, 15))} ms")
    elif op == 0x2019 and len(p) >= 12:
        detail = f" handle 0x{u16(p, 0):04X} rand {p[2:10][::-1].hex()} ediv 0x{u16(p, 10):04X} ltk <redacted>"
    elif op in (0x201A, 0x201B, 0x2021) and len(p) >= 2:
        detail = f" handle 0x{u16(p, 0):04X}" + (f" reason 0x{p[2]:02X}" if op == 0x2021 and len(p) >= 3 else "")
    elif op == 0x0406 and len(p) >= 3:
        detail = f" handle 0x{u16(p, 0):04X} reason 0x{p[2]:02X}"
    raw = "" if op in SECRET_COMMANDS else f"  [{b.hex()}]"
    return f"CMD  {name}{detail}{raw if show_all else ''}"


def event(b: bytes, show_all: bool, counts: collections.Counter) -> str | None:
    code = b[0]
    if code == 0x3E:
        sub = b[2]
        name = LE_SUBEVENTS.get(sub, f"LE subevent 0x{sub:02X}")
        p = b[3:]
        if sub in (0x02, 0x0D):
            counts[name] += 1
            return None
        detail = ""
        if sub == 0x01 and len(p) >= 18:
            detail = (f" status 0x{p[0]:02X} handle 0x{u16(p, 1):04X} peer {address(p[5:11])}"
                      f" interval {interval(u16(p, 11))} ms")
        elif sub == 0x03 and len(p) >= 9:
            detail = (f" status 0x{p[0]:02X} handle 0x{u16(p, 1):04X} interval {interval(u16(p, 3))} ms"
                      f" latency {u16(p, 5)} timeout {u16(p, 7) * 10} ms")
        elif sub == 0x05 and len(p) >= 12:
            detail = f" handle 0x{u16(p, 0):04X} rand {p[2:10][::-1].hex()} ediv 0x{u16(p, 10):04X}"
        elif sub == 0x06 and len(p) >= 10:
            detail = (f" handle 0x{u16(p, 0):04X} interval {interval(u16(p, 2))}-{interval(u16(p, 4))} ms"
                      f" latency {u16(p, 6)} timeout {u16(p, 8) * 10} ms")
        elif sub == 0x0C and len(p) >= 5:
            detail = f" status 0x{p[0]:02X} handle 0x{u16(p, 1):04X} tx PHY {p[3]} rx PHY {p[4]}"
        return f"EVT  {name}{detail}"
    if code in (0x08, 0x59) and len(b) >= 6:  # Encryption Change v1/v2
        return f"EVT  Encryption Change status 0x{b[2]:02X} handle 0x{u16(b, 3):04X} enabled {b[5]}"
    if code == 0x30 and len(b) >= 5:
        return f"EVT  Encryption Key Refresh Complete status 0x{b[2]:02X} handle 0x{u16(b, 3):04X}"
    if code == 0x05 and len(b) >= 6:
        return f"EVT  Disconnection Complete status 0x{b[2]:02X} handle 0x{u16(b, 3):04X} reason 0x{b[5]:02X}"
    if code == 0x0E and len(b) >= 6:
        op = u16(b, 3)
        if op in INTERESTING_COMMANDS or show_all:
            return f"EVT  Command Complete {COMMANDS.get(op, f'0x{op:04X}')} status 0x{b[5]:02X}"
        return None
    if code == 0x0F and len(b) >= 6:
        op = u16(b, 4)
        if op in INTERESTING_COMMANDS or show_all:
            return f"EVT  Command Status {COMMANDS.get(op, f'0x{op:04X}')} status 0x{b[2]:02X}"
        return None
    if code == 0x13:
        counts["Number of Completed Packets"] += 1
        return None
    return f"EVT  event 0x{code:02X}  [{b.hex()}]" if show_all else None


def acl(b: bytes, outgoing: bool, counts: collections.Counter) -> str | None:
    if len(b) < 8:
        return None
    handle = u16(b, 0) & 0x0FFF
    cid = u16(b, 6)
    direction = "OUT" if outgoing else "IN "
    if cid == 0x0005 and len(b) >= 9:
        return f"{direction}  handle 0x{handle:03X} L2CAP {L2CAP_SIGNALS.get(b[8], f'signal 0x{b[8]:02X}')}"
    if cid == 0x0006 and len(b) >= 9:
        return f"{direction}  handle 0x{handle:03X} SMP {SMP_CODES.get(b[8], f'0x{b[8]:02X}')}"
    counts[f"ACL {'out' if outgoing else 'in'} handle 0x{handle:03X} cid 0x{cid:04X}"] += 1
    return None


def main() -> int:
    args = [a for a in sys.argv[1:] if a != "--all"]
    show_all = "--all" in sys.argv
    if len(args) != 1:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    counts: collections.Counter = collections.Counter()
    for line in open(args[0], encoding="utf-8-sig"):
        fields = line.rstrip("\n").split("\t")
        if len(fields) < 5 or fields[1] != "402" or not fields[4]:
            continue
        time, _, kind, _, data = fields[:5]
        b = bytes.fromhex(data)
        text = (command(b, show_all) if kind == "1" else event(b, show_all, counts) if kind == "2"
                else acl(b, kind == "4", counts) if kind in ("3", "4") else None)
        if text:
            print(f"{time} {text}")
    print("--- counts:", dict(counts))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
