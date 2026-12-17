"""Measure response time on an already running Tab5. Automatic runs need an empty worksheet."""
import argparse
import csv
from pathlib import Path
import re
from statistics import median
import time

import serial


# Indices match timing_cases in ports/tab5/main/response_probe.hpp.
CASES = (
    ("fraction", "1/3+1/6", "1/2"),
    ("factor", "factor(x^2-1)", "(x-1)*(x+1)"),
    ("diff", "diff(x*sin(x),x)", "sin(x)+x*cos(x)"),
    ("digits", "10^150", "1" + "0" * 150),
    *((f"expand{n}", f"subst(expand((x+1)^{n}),x,1)", str(1 << n)) for n in (8, 16, 32, 64)),
)
METRICS = ("action_us", "layout_us", "submit_us", "render_us", "gap_us", "refresh")
REPORT = re.compile(rb"TIMING source=(serial|sim|touch)" +
                    b"".join(b" " + name.encode() + rb"=(\d{1,19})" for name in METRICS) + b" ok=1")


def exchange(device, command, deadline=None):
    """Time through the complete LF-terminated reply. Never echo worksheet contents."""
    data = (command + "\n").encode("ascii")
    limit = time.monotonic() + 15
    if deadline is not None:
        limit = min(limit, deadline)
    reply = bytearray()
    start = time.perf_counter_ns()
    if device.write(data) != len(data):
        raise RuntimeError("Incomplete write")
    while time.monotonic() < limit:
        reply.extend(device.read_until(b"\n"))
        elapsed = (time.perf_counter_ns() - start) // 1000
        if not reply.endswith(b"\n"):
            continue
        if any(token in reply.lower() for token in
               (b"watchdog", b"task_wdt", b"esp-rom:", b"openpicalc ready", b"guru meditation")):
            raise RuntimeError("Device restarted or reported a fault")
        return bytes(reply).rstrip(b"\r\n"), elapsed
    raise RuntimeError("Timed out waiting for a complete reply")


def measure(device, source, index, number):
    label, expression, answer = CASES[index]
    command = {"sim": f":timing run {index}", "serial": ":timing serial", "touch": ":timing arm"}[source]
    if exchange(device, command)[0] != b"TIMING armed":
        raise RuntimeError("Could not arm measurement")
    rtt = ""
    if source == "serial":
        result, rtt = exchange(device, expression)
        if result != answer.encode():
            raise RuntimeError(f"Unexpected serial answer for {label}")
    elif source == "touch":
        label = "manual"
        print("READY. Tap Enter once on the device within 60 seconds.", flush=True)

    interval = {"serial": 0.07, "sim": 0.1, "touch": 0.5}[source]
    deadline = time.monotonic() + (60 if source == "touch" else 15)
    while True:
        time.sleep(interval)
        if time.monotonic() >= deadline:
            raise RuntimeError("Measurement timed out")
        line, _ = exchange(device, ":timing read", deadline)
        if line != b"TIMING pending":
            break
    match = REPORT.fullmatch(line)
    if not match or match[1] != source.encode():
        raise RuntimeError(f"Failed, mixed or invalid measurement for {source}/{label}")
    values = dict(zip(METRICS, map(int, match.groups()[1:])))
    if source == "serial":
        if values["layout_us"] or values["submit_us"] or values["render_us"]:
            raise RuntimeError("Unexpected frame counters for serial evaluation")
    elif values["submit_us"] < values["action_us"] + values["layout_us"]:
        raise RuntimeError("Frame submitted before layout completed")
    return dict(round=number, case=label, source=source, **values, rtt_us=rtt)


def collect(device, rounds, manual):
    status, _ = exchange(device, ":ui")
    if not status.startswith(b"M2 ") or not status.endswith(b" timing=1"):
        raise RuntimeError("Firmware does not advertise timing support")
    if not manual and not (status.startswith(b"M2 720x1280 touch=attached ")
                           and b" keyboard=touch angle=RAD " in status
                           and b" page=[123 + -] " in status
                           and b" input=[] result=[] history=0 " in status):
        raise RuntimeError("Automatic runs need portrait touch mode, numeric keys, radians and an empty worksheet")
    rows = []
    try:
        if manual:
            return [measure(device, "touch", 0, 1)]
        for turn in range(rounds):
            sources = ("sim", "serial") if turn % 2 else ("serial", "sim")
            for offset in range(len(CASES)):
                for source in sources:
                    rows.append(measure(device, source, (offset + turn) % len(CASES), turn + 1))
    finally:
        if exchange(device, ":timing stop")[0] != b"TIMING off":
            raise RuntimeError("Could not confirm that timing stopped")
    return rows


def summarize(rows):
    print("Median/max per metric (microseconds except refresh count)")
    for source, label in sorted({(row["source"], row["case"]) for row in rows}):
        group = [r for r in rows if (r["source"], r["case"]) == (source, label)]
        stats = []
        for key in (*METRICS, "rtt_us"):
            values = [r[key] for r in group if r[key] != ""]
            if values:
                stats.append(f"{key}={median(values)}/{max(values)}")
        print(source, label, f"n={len(group)}", *stats)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", metavar="PORT")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--rounds", type=int, default=5, help="Automatic rounds (default 5)")
    mode.add_argument("--manual", action="store_true", help="Measure one real Enter tap")
    parser.add_argument("--output", type=Path, metavar="CSV", help="Save counters to a new CSV file")
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("--rounds must be positive")
    if args.output and args.output.exists():
        parser.error("Output file already exists")

    device = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
    device.port = args.port
    device.dtr = device.rts = False
    try:
        with device:
            device.reset_input_buffer()
            rows = collect(device, args.rounds, args.manual)
        if args.output:
            with args.output.open("x", newline="", encoding="utf-8") as stream:
                writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
                writer.writeheader()
                writer.writerows(rows)
    except (OSError, ValueError):
        raise SystemExit("Serial or file I/O failed") from None
    except RuntimeError as error:
        raise SystemExit(str(error)) from None
    summarize(rows)
    print(f"PASS {len(rows)} measurements")


if __name__ == "__main__":
    main()
