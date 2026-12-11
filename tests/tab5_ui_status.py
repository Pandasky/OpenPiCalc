"""Read the running M2 display and touch status without resetting the calculator."""
import argparse
import json
from pathlib import Path
import time

import serial

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port")
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--watch", type=int, metavar="SECONDS", default=0,
                    help="Show changes while the user taps the device")
mode.add_argument("--editor-test", action="store_true",
                  help="Check catalog expansion, history touch targets and Undo on the device")
mode.add_argument("--scroll-test", action="store_true",
                  help="Benchmark 48 page submissions on the device with temporary example rows")
mode.add_argument("--memory-report", type=Path, metavar="FILE",
                  help="Run the on-device 32-calculation worksheet test and save byte counts as JSON")
args = parser.parse_args()
if args.watch < 0:
    parser.error("--watch must be nonnegative")
device = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
device.port = args.port
device.dtr = device.rts = False
with device:
    device.reset_input_buffer()
    if args.memory_report:
        stages = [("empty", 0), ("full", 32), ("scroll", 32), ("edited", 32), ("cleared", 0)]
        samples = []
        counters = {f"{region}_{metric}" for region in ("internal", "psram")
                    for metric in ("free", "largest", "low")}
        device.write(b":m2mem\n")
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:
            line = device.readline().decode(errors="replace").strip()
            if not line:
                continue
            print(line, flush=True)
            if line.startswith("ERROR"):
                raise SystemExit(1)
            if line == "M2MEM PASS":
                if len(samples) != len(stages):
                    raise SystemExit("Incomplete M2 memory report")
                args.memory_report.write_text(json.dumps(dict(units="bytes", samples=samples),
                                                         indent=2) + "\n", encoding="utf-8")
                print(f"PASS {len(samples)} memory stages ({args.port})")
                raise SystemExit(0)
            if line.startswith("M2MEM "):
                fields = dict(token.split("=", 1) for token in line.split()[1:])
                stage = fields.pop("stage")
                history = int(fields.pop("history"))
                if len(samples) >= len(stages) or (stage, history) != stages[len(samples)] or fields.keys() != counters:
                    raise SystemExit(f"Unexpected memory sample: {line}")
                values = {k: int(v) for k, v in fields.items()}
                for region in ("internal", "psram"):
                    free = values[f"{region}_free"]
                    if not (0 < values[f"{region}_largest"] <= free and 0 <= values[f"{region}_low"] <= free):
                        raise SystemExit(f"Inconsistent heap counters: {line}")
                samples.append(dict(stage=stage, history=history, **values))
        raise SystemExit("Timed out waiting for M2 memory report")
    if args.editor_test:
        device.write(b":editcheck\n")
        expected = ("M2EDIT expand=x^2-1", "M2EDIT fraction=4/115", "M2EDIT PASS")
        deadline = time.monotonic() + 15
        for event in expected:
            while time.monotonic() < deadline:
                line = device.readline().decode(errors="replace").strip()
                if not line:
                    continue
                print(line, flush=True)
                if line == event:
                    break
                if line.startswith(("ERROR", "M2EDIT")):
                    raise SystemExit(f"Expected {event!r}, got {line!r}")
            else:
                raise SystemExit(f"Timed out waiting for {event}")
        raise SystemExit(0)
    if args.scroll_test:
        device.write(b":scrolltest\n")
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            line = device.readline().decode(errors="replace").strip()
            if line:
                print(line, flush=True)
            if line.startswith("SCROLL frames=48 "):
                values = dict(field.split("=") for field in line.split()[1:])
                print(f"{48_000_000 / int(values['elapsed_us']):.1f} submitted frames/s")
                raise SystemExit(0)
            if line.startswith("ERROR"):
                raise SystemExit(1)
        raise SystemExit("No scroll benchmark result received")
    deadline = time.monotonic() + (args.watch or 12)
    next_poll = 0
    last_status = None
    while time.monotonic() < deadline:
        if time.monotonic() >= next_poll:
            device.write(b":ui\n")
            next_poll = time.monotonic() + 0.5
        line = device.readline().decode(errors="replace").strip()
        if line and line != last_status:
            print(line, flush=True)
        if line.startswith("M2 "):
            if not line.startswith("M2 1280x720 touch=attached "):
                raise SystemExit(1)
            last_status = line
            if not args.watch:
                break
    if last_status is None:
        raise SystemExit("No M2 display status received")
