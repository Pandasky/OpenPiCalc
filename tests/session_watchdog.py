"""Exercise the Tab5 serial loop with :ui only. Use the non-panic test build."""
import argparse
import time

import serial


def phase(dev, depth, delay):
    for _ in range(depth):
        dev.write(b":ui\n")
    pending = depth
    start = time.monotonic()
    replies = 0
    alerted = False
    while pending:
        line = dev.readline()
        if not line or time.monotonic()-start > 12:
            raise SystemExit("Missing status reply")
        if b"OpenPiCalc ready" in line:
            raise SystemExit("Device restarted")
        if b"task_wdt" in line:
            if not alerted:
                print(f"Watchdog at {time.monotonic()-start:.2f} s")
            alerted = True
            # Do not store the current worksheet text.
            if b"IDLE0" in line or b"CPU 0:" in line:
                print(line[line.index(b"task_wdt"):].decode(errors="replace").strip())
        if line.startswith(b"M2 "):
            replies += 1
            pending -= 1
            if not alerted and time.monotonic()-start < 7:
                if delay:
                    time.sleep(delay)
                dev.write(b":ui\n")
                pending += 1
    print(f"depth={depth} delay={delay} replies={replies} elapsed={time.monotonic()-start:.2f}s watchdog={alerted}",
          flush=True)
    time.sleep(1)
    return alerted


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    args = parser.parse_args()
    dev = serial.Serial(baudrate=115200, timeout=1, write_timeout=2)
    dev.port = args.port
    dev.dtr = dev.rts = False
    with dev:
        dev.reset_input_buffer()
        if phase(dev, 1, 0.05):
            raise SystemExit("Warning even with spaced reads")
        warning = phase(dev, 1, 0) or phase(dev, 4, 0)
        dev.reset_input_buffer()
        dev.write(b":ui\n")
        if not dev.readline().startswith(b"M2 "):
            raise SystemExit("No final status")
        print("Device still responds")
        if warning:
            raise SystemExit("Watchdog reproduced during continuous reads")
        print("PASS no watchdog during status polling")
