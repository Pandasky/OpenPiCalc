"""Check the Tab5 serial loop with :ui only. Use the non-panic build."""
import argparse
import re
import time


def read_status(dev):
    # Never log the contents of a user's worksheet, even on failure.
    line = dev.readline()
    if b"task_wdt:" in line:
        raise SystemExit("Watchdog during status polling")
    if b"OpenPiCalc ready" in line or b"ESP-ROM:" in line:
        raise SystemExit("Device restarted")
    if not line.endswith(b"\n"):
        raise SystemExit("Missing or partial status reply")
    match = re.match(rb"M2 \d+x\d+ touch=attached taps=(\d+) .* frames=(\d+) "
                     rb".* caret=(on|off|hidden) paints=\d+", line)
    if not match:
        raise SystemExit("Unexpected status reply")
    taps, frames, caret = match.groups()
    return int(taps), int(frames), caret


def phase(dev, depth, delay, seconds):
    start = previous = time.monotonic()
    for _ in range(depth):
        dev.write(b":ui\n")
    pending = depth
    replies = changes = 0
    max_gap = 0.0
    while pending:
        try:
            taps, frames, caret = read_status(dev)
        except SystemExit as error:
            elapsed = time.monotonic()-start
            raise SystemExit(f"depth={depth} delay={delay} replies={replies} "
                             f"elapsed={elapsed:.2f}s: {error}") from error
        now = time.monotonic()
        max_gap = max(max_gap, now-previous)
        previous = now
        if not replies:
            first_taps, first_frames, last_caret = taps, frames, caret
        if taps < first_taps or frames < first_frames:
            raise SystemExit("Device counters went backwards")
        if caret != last_caret:
            changes += 1
            last_caret = caret
        replies += 1
        pending -= 1
        if now-start < seconds:
            if delay:
                time.sleep(delay)
            dev.write(b":ui\n")
            pending += 1
    print(f"depth={depth} delay={delay} replies={replies} elapsed={now-start:.2f}s "
          f"max_gap_ms={max_gap*1000:.1f} taps={taps-first_taps} "
          f"frames={frames-first_frames} caret_changes={changes}", flush=True)
    # Allow idle time between phases. Check late diagnostics instead of flushing them.
    time.sleep(1)
    dev.write(b":ui\n")
    read_status(dev)


if __name__ == "__main__":
    import serial

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--seconds", type=int, default=60,
                        help="Duration of each continuous phase (default 60 seconds)")
    args = parser.parse_args()
    if args.seconds < 7:
        parser.error("Use at least 7 seconds to cover the 5-second watchdog")
    dev = serial.Serial(baudrate=115200, timeout=1, write_timeout=2)
    dev.port = args.port
    dev.dtr = dev.rts = False
    with dev:
        dev.reset_input_buffer()
        phase(dev, 1, 0.05, 7)
        phase(dev, 1, 0, args.seconds)
        phase(dev, 4, 0, args.seconds)
        print("PASS no watchdog during status polling")
