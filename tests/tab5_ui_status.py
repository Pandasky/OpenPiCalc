"""Read the running M2 display and touch status without resetting the calculator."""
import argparse
import time

import serial

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port")
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--watch", type=int, metavar="SECONDS", default=0,
                    help="Show changes while the user taps the device")
mode.add_argument("--scroll-test", action="store_true",
                  help="Benchmark 48 page submissions on the device with temporary example rows")
args = parser.parse_args()
if args.watch < 0:
    parser.error("--watch must be nonnegative")
device = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
device.port = args.port
device.dtr = device.rts = False
with device:
    device.reset_input_buffer()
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
