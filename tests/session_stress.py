"""Measure a running Tab5 session without flashing, resetting or editing the worksheet."""
import argparse
import csv
from pathlib import Path
import re
import time

CASES = Path(__file__).with_name("session_cases.tsv")
INTERVAL = 0.05
# Test stop conditions only. They are not firmware limits.
HEAP_FLOOR = 128 * 1024
STACK_FLOOR = 16 * 1024
FIELDS = ("internal_before", "internal_low", "internal_after", "psram_before",
          "psram_low", "psram_after", "stack_low_free", "stack_capacity",
          "internal_heap_total", "psram_heap_total")


def line(dev, deadline):
    buf = bytearray()
    while time.monotonic() < deadline:
        buf.extend(dev.read_until(b"\n"))
        if buf.endswith(b"\n"):
            reply = buf.decode(errors="replace").strip()
            if reply:
                if "task_wdt" in reply or "OpenPiCalc ready" in reply:
                    raise SystemExit("Unexpected watchdog or restart: " + reply)
                return reply
            buf.clear()
    raise SystemExit("Device stopped replying")


def status(dev):
    dev.write(b":ui\n")
    reply = line(dev, time.monotonic()+3)
    if not reply.startswith("M2 "):
        raise SystemExit("Expected OpenPiCalc M2 status")
    counts = re.search(r"\btaps=(\d+).*\bhistory=(\d+)", reply)
    if not counts:
        raise SystemExit("Missing touch or history counters")
    taps, history = counts.groups()
    print(f"taps={taps} history={history}", flush=True)
    return reply.split(" refresh=")[0]


def workload():
    with CASES.open(encoding="utf-8", newline="") as f:
        cases = list(csv.reader(f, delimiter="\t"))
    if len(cases) != 10 or any(len(c) != 2 for c in cases):
        raise SystemExit("Expected complete cycles")
    return cases


def verify(path):
    cases = workload()
    with path.open(encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        if reader.fieldnames != ["n", "expression", "result", *FIELDS]:
            raise SystemExit("Unexpected columns")
        records = list(reader)
    if len(records) != 1000:
        raise SystemExit(f"Incomplete run: {len(records)} rows")
    for n, row in enumerate(records, 1):
        if (int(row["n"]) != n or [row["expression"], row["result"]] != cases[(n-1) % len(cases)]
                or None in row or None in row.values()):
            raise SystemExit(f"Unexpected record #{n}")
        for name in FIELDS:
            row[name] = int(row[name])
        for heap in ("internal", "psram"):
            low, start, end = (row[heap+"_"+suffix] for suffix in ("low", "before", "after"))
            if not 0 <= low <= min(start, end) <= max(start, end) <= row[heap+"_heap_total"]:
                raise SystemExit(f"Invalid {heap} counters at #{n}")
        if not 0 <= row["stack_low_free"] <= row["stack_capacity"]:
            raise SystemExit(f"Invalid stack counter at #{n}")
    for heap in ("internal", "psram"):
        start = records[0][heap+"_before"]
        end = records[-1][heap+"_after"]
        low = min(r[heap+"_low"] for r in records)
        print(f"{heap}: {start} -> {end}, drop={start-end}, minimum={low}")
    print("PASS 1000 records, minimum remaining stack", min(r["stack_low_free"] for r in records))


def run(dev, path):
    cases = workload()
    before = status(dev)
    with path.open("x", encoding="utf-8", newline="") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(("n", "expression", "result", *FIELDS))
        for n in range(1, 1001):
            expr, expected = cases[(n-1) % len(cases)]
            time.sleep(INTERVAL)
            dev.write(f":mem {expr}\n".encode("ascii"))
            end = time.monotonic()+10
            answer = line(dev, end)
            if answer != expected:
                raise SystemExit(f"#{n} {expr}: expected {expected!r}, received {answer!r}")
            mem = line(dev, end).split()
            if len(mem) != len(FIELDS)+1 or mem[0] != "MEM":
                raise SystemExit(f"#{n} unexpected memory reply: {mem}")
            counts = list(map(int, mem[1:]))
            writer.writerow((n, expr, answer, *counts))
            m = dict(zip(FIELDS, counts))
            if m["internal_low"] < HEAP_FLOOR or m["stack_low_free"] < STACK_FLOOR:
                raise SystemExit(f"Stopped at #{n} for headroom: {m}")
            if n in (1, 32, 64) or n % 100 == 0:
                out.flush()
                print(n, "internal", m["internal_after"], "PSRAM", m["psram_after"],
                      "stack", m["stack_low_free"], flush=True)
                if status(dev) != before:
                    raise SystemExit("Worksheet changed during test")
    print("PASS 1000/1000, no worksheet edits")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", nargs="?", help="Omit to verify an existing report offline")
    parser.add_argument("report", type=Path)
    args = parser.parse_args()
    if not args.port:
        verify(args.report)
        raise SystemExit(0)
    import serial
    device = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
    device.port = args.port
    device.dtr = device.rts = False
    with device:
        device.reset_input_buffer()
        run(device, args.report)
    verify(args.report)
