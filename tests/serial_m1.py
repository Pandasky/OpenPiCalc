"""Run the shared M1 inputs on an already running Tab5. Never enters download mode."""
import argparse
import csv
import json
from pathlib import Path
import time

import serial


def read_reply(device, expr):
    deadline = time.monotonic() + 15
    reply = bytearray()
    while time.monotonic() < deadline:
        reply.extend(device.read_until(b"\n"))
        if not reply.endswith(b"\n"):
            continue
        line = reply.decode("utf-8", errors="replace").strip()
        reply.clear()
        if line and line not in ("OpenPiCalc ready", "PocketCas ready") and not line.startswith(":1: syntax error"):
            return line
    raise SystemExit(f"No complete result for {expr!r} on {device.port}")


def read_memory(device, expr):
    fields = ("internal_before", "internal_low", "internal_after", "psram_before",
              "psram_low", "psram_after", "stack_low_free", "stack_capacity",
              "internal_heap_total", "psram_heap_total")
    reply = read_reply(device, expr).split()
    if len(reply) != len(fields) + 1 or reply[0] != "MEM":
        raise SystemExit(f"Unexpected memory report: {reply!r}")
    return dict(zip(fields, map(int, reply[1:]), strict=True))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="Tab5 USB serial port, e.g. COM5")
    parser.add_argument("--memory-report", type=Path, metavar="FILE",
                        help="Run three consecutive rounds and save device counters in bytes as JSON")
    args = parser.parse_args()
    with Path(__file__).with_name("m1.tsv").open(encoding="utf-8", newline="") as stream:
        cases = list(csv.DictReader(stream, delimiter="\t"))
    device = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
    device.port = args.port
    device.dtr = False
    device.rts = False
    with device:
        device.reset_input_buffer()
        records = []
        rounds = 3 if args.memory_report else 1
        prefix = ":mem " if args.memory_report else ""
        for round_id in range(1, rounds + 1):
            for case in cases:
                expr = case["expression"]
                device.write((prefix + expr + "\n").encode("utf-8"))
                line = read_reply(device, expr)
                print(f"{expr} -> {line}")
                if line != case["expected"]:
                    raise SystemExit(f"Expected {case['expected']!r}, got {line!r}")
                if args.memory_report:
                    records.append(dict(round=round_id, expression=expr, result=line,
                                        **read_memory(device, expr)))
    if args.memory_report:
        args.memory_report.write_text(json.dumps(records, indent=2) + "\n", encoding="utf-8")
    total = rounds * len(cases)
    print(f"PASS {total}/{total} ({args.port}, one device session)")


if __name__ == "__main__":
    main()
