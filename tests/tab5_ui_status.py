"""Read the running M2 display and touch status without resetting the calculator."""
import argparse
import json
from pathlib import Path
import re
import time

import serial


def continuity_status(line):
    # Only read counters after the final worksheet field. Math can contain
    # brackets and text resembling protocol fields, and must never be printed.
    header = re.match(r"M2 (720x1280|1280x720) touch=attached taps=(\d+) page=\[", line)
    _, marker, suffix = line.rpartition("] history=")
    rows = re.match(r"(\d+) latest=\w+ pages=3 refresh=(\d+) frames=(\d+) ", suffix)
    keyboard = re.search(r" keyboard=(A164|touch) angle=\w+ ", suffix)
    if not (header and marker and rows and keyboard and suffix.endswith(" timing=1")):
        raise SystemExit("Incomplete M2 counters")
    if (header[1] == "720x1280") != (keyboard[1] == "touch"):
        raise SystemExit("Inconsistent keyboard mode")
    boot = re.search(r" boot_tag=([0-9a-f]{8}) uptime_ms=(\d+) reset_reason=(\d+) ", suffix)
    if not boot and " boot_tag=" in suffix:
        raise SystemExit("Incomplete boot counters")
    return (f"keyboard={keyboard[1]} history={rows[1]} taps={header[2]} "
            f"refresh={rows[2]} frames={rows[3]} " +
            (f"boot_tag={boot[1]} uptime_ms={boot[2]} reset_reason={boot[3]}" if boot
             else "boot_tag=unavailable"))


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port")
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--watch", type=int, metavar="SECONDS", default=0,
                    help="Show changes while the user taps the device")
mode.add_argument("--continuity", type=int, metavar="SECONDS",
                  help="Read only :ui and print counters without draft or answer text")
mode.add_argument("--caret-test", action="store_true",
                  help="Observe four idle caret transitions with the insertion point in view")
mode.add_argument("--prepare-history", action="store_true",
                  help="Fill an empty worksheet with 100 local calculations and leave them for manual recall")
mode.add_argument("--oom-test", action="store_true",
                  help="Test four scanner allocation failures on an empty worksheet and retry")
mode.add_argument("--editor-test", action="store_true",
                  help="Run the editing checks built into the connected firmware")
mode.add_argument("--scroll-test", action="store_true",
                  help="Benchmark 48 page submissions on the device with temporary example rows")
mode.add_argument("--memory-report", type=Path, metavar="FILE",
                  help="Run the on-device 100-calculation worksheet test and save byte counts as JSON")
args = parser.parse_args()
if args.watch < 0:
    parser.error("--watch must be nonnegative")
if args.continuity is not None and args.continuity < 1:
    parser.error("--continuity needs a positive duration")
device = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
device.port = args.port
device.dtr = device.rts = False
with device:
    device.reset_input_buffer()
    if args.prepare_history:
        # An older firmware could forward an unknown diagnostic command to Giac.
        device.write(b":ui\n")
        status = device.readline()
        if not status.startswith(b"M2 ") or b"history_setup=1" not in status.split():
            raise SystemExit("No history setup capability detected. No rows requested.")
        if b" input=[] result=[] history=0 " not in status:
            raise SystemExit("Need an empty worksheet. No rows requested.")
        device.write(b":history100\n")
        deadline = time.monotonic()+15
        while time.monotonic() < deadline:
            line = device.readline().strip()
            if not line:
                continue
            if line.startswith(b"ERROR HISTORY "):
                raise SystemExit(line.decode(errors="replace"))
            if line != b"HISTORY READY rows=100 first=3/4 last=100":
                raise SystemExit("Unexpected reply during setup")
            device.write(b":ui\n")
            status = device.readline()
            if not status.startswith(b"M2 ") or b" input=[] result=[100] history=100 " not in status:
                raise SystemExit("Could not confirm live rows")
            print("READY 100 rows. Scroll to the top and recall the first expression (3/4).")
            raise SystemExit(0)
        raise SystemExit("Timed out waiting for setup")
    if args.caret_test:
        samples = []
        deadline = time.monotonic() + 6
        while len(samples) < 5 and time.monotonic() < deadline:
            device.write(b":ui\n")
            line = device.readline().decode(errors="replace").strip()
            if line.startswith("M2 "):
                status = re.search(r"\bframes=(\d+) .*\bcaret=(on|off|hidden) paints=(\d+)\b", line)
                if not status:
                    raise SystemExit("Firmware does not report caret and paint counters")
                frame, phase, paints = status.groups()
                if phase == "hidden":
                    raise SystemExit("Bring the draft caret into view before testing")
                if not samples or phase != samples[-1][1]:
                    samples.append((time.monotonic(), phase, int(frame), int(paints)))
                    print(f"caret={phase} frame={frame} paints={paints}", flush=True)
            time.sleep(0.10)
        if len(samples) != 5:
            raise SystemExit("Did not observe four idle caret transitions")
        for i in range(1, len(samples)):
            now, _, frame, paints = samples[i]
            last, _, previous_frame, previous_paints = samples[i-1]
            if frame != previous_frame + 1:
                raise SystemExit("Extra frame during blink test. Leave the screen untouched")
            if i >= 2 and not 0.25 <= now-last <= 0.80:
                raise SystemExit("Unexpected caret interval")
            if i >= 3 and paints != previous_paints:
                raise SystemExit("Idle blink repainted a prepared worksheet")
        print("PASS 4 idle caret transitions and reuse of both prepared pages")
        raise SystemExit(0)
    if args.memory_report:
        stages = [("empty", 0), ("full", 100), ("scroll", 100), ("edited", 100), ("cleared", 0)]
        samples = []
        counters = {f"{region}_{metric}" for region in ("internal", "psram")
                    for metric in ("free", "largest", "low")}
        device.write(b":m2mem\n")
        deadline = time.monotonic() + 120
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
    if args.editor_test or args.oom_test:
        device.write(b":oomtest\n" if args.oom_test else b":editcheck\n")
        expected = ("OOM error [out of memory]", "OOM retry [1/2]", "OOM PASS") if args.oom_test else (
            "OPERATORS PASS",
            "PRODUCT RECALL PASS",
            "POLYNOMIAL PASS",
            "M2EDIT expand=x^2-1",
            "M2EDIT fraction=4/115",
            "M2EDIT undo=8",
            "DRAFTWRAP result=1",
            "RADICAL RECALL PASS",
            "SELECTION EDGES PASS",
            "HISTORY 100/32 PASS",
            "MODES SIM PASS",
            "APPROX PASS",
            "CATALOG PASS",
            "M2EDIT PASS",
        )
        deadline = time.monotonic() + 15
        for event in expected:
            while time.monotonic() < deadline:
                line = device.readline().decode(errors="replace").strip()
                if not line:
                    continue
                print(line, flush=True)
                if line == event:
                    break
                if line.startswith(("ERROR", "OOM", "task_wdt", "OpenPiCalc ready", "MODES", "OPERATORS", "PRODUCT RECALL", "POLYNOMIAL", "DRAFTWRAP", "RADICAL", "SELECTION", "HISTORY", "APPROX", "CATALOG", "M2EDIT")):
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
                if (values.get("history"),values.get("rows_psram"),values.get("layout_psram")) != ("100","100","1"):
                    raise SystemExit("Expected 100 rows and sampled layout buffers in PSRAM")
                print(f"{48_000_000 / int(values['elapsed_us']):.1f} submitted frames/s")
                raise SystemExit(0)
            if line.startswith("ERROR"):
                raise SystemExit(1)
        raise SystemExit("No scroll benchmark result received")
    started = time.monotonic()
    deadline = started + (args.continuity or args.watch or 12)
    next_poll = 0
    last_status = None
    while time.monotonic() < deadline:
        if time.monotonic() >= next_poll:
            device.write(b":ui\n")
            next_poll = time.monotonic() + 0.5
        line = device.readline().decode(errors="replace").strip()
        if args.continuity:
            if line.startswith("M2 "):
                last_status = continuity_status(line)
                print(f"{time.monotonic()-started:.1f}s {last_status}", flush=True)
            continue
        if line and line != last_status:
            print(line, flush=True)
        if line.startswith("M2 "):
            portrait = line.startswith("M2 720x1280 touch=attached ") and " keyboard=touch angle=" in line
            docked = line.startswith("M2 1280x720 touch=attached ") and " keyboard=A164 angle=" in line
            if not (portrait or docked):
                raise SystemExit("Unexpected screen geometry, touch or keyboard mode")
            last_status = line
            if not args.watch:
                break
    if last_status is None:
        raise SystemExit("No M2 display status received")
