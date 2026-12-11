#!/usr/bin/env python3
"""Decode jank's headphone-DAC lines in the Digitone's debug log (core/jank_dacdbg.h, live control 100 DEBUG LOG).

    python <dn2-wishes>/scripts/dn2_debuglog.py --out log.txt     # read the log off the DN2 (on the Mac, after the session)
    python scripts/dacdbg.py log.txt                              # or: ... dn2_debuglog.py | python scripts/dacdbg.py

Every "host" line of format 1 (40 bytes) becomes the DAC's counters; the other lines pass through unchanged. Counters are totals
since the DAC started playing; the last line gives the session's totals even when the ring (340 entries) lost the oldest lines.
At the end: the totals, and every underrun / dry-DMA line with its time."""

from __future__ import annotations

import argparse
import struct
import sys

FORMAT = 1
KINDS = {0: "tick", 1: "UNDER", 2: "DRY"}
LAYOUT = ">BBIIIIIIIIHHh"                              # core/jank_dacdbg.h, big-endian, 40 bytes
FIELDS = ("format", "kind", "ms", "under", "dry", "trim_drop", "trim_ins", "overrun", "usb_good", "usb_bad",
          "gap_01ms", "fill", "ppm")
assert struct.calcsize(LAYOUT) == 40


def decode(body: bytes) -> dict | None:
    if len(body) != 40 or body[0] != FORMAT:
        return None
    return dict(zip(FIELDS, struct.unpack(LAYOUT, body)))


def describe(d: dict) -> str:
    return (f"DAC {KINDS.get(d['kind'], d['kind'])}: under {d['under']} dry {d['dry']} trims -{d['trim_drop']}/+{d['trim_ins']} "
            f"overrun {d['overrun']} usb {d['usb_good']}/{d['usb_bad']} bad, wait max {d['gap_01ms'] / 10:.1f} ms, "
            f"fill {d['fill']}, {d['ppm']} ppm, jank t {d['ms'] / 1000:.3f} s")


def parse(line: str) -> tuple[str, dict | None]:
    """a dn2_debuglog.py line: entry, DN2 time, source, hex body, maybe Wishes' own decoding"""
    parts = line.split()
    if len(parts) < 4 or parts[2] != "host":
        return line, None
    try:
        body = bytes.fromhex(parts[3])
    except ValueError:
        return line, None
    d = decode(body)
    if d is None:
        return line, None
    return f"{parts[0]:>6} {parts[1]:>11} host {describe(d)}", d


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("file", nargs="?", help="dn2_debuglog.py's output (default: stdin)")
    a = p.parse_args()
    text = open(a.file, encoding="utf-8").read() if a.file else sys.stdin.read()
    last, events = None, []
    for line in text.splitlines():
        out, d = parse(line)
        print(out)
        if d:
            last = d
            if d["kind"]:
                events.append(out)
    if last is None:
        print("# no jank DAC lines (format 1) in the log")
        return 1
    print(f"# totals at the last line: underruns {last['under']}, dry DMA {last['dry']}, trims -{last['trim_drop']}/+{last['trim_ins']}, "
          f"overrun frames {last['overrun']}, USB packets {last['usb_good']} good / {last['usb_bad']} bad")
    print(f"# {len(events)} event line(s) in the ring" + (":" if events else ""))
    for e in events:
        print("#   " + e)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
