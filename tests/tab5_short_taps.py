"""Observe two 1..9 touch sequences on Tab5. The second runs during 32 serial
calculations that replace Giac's 32-entry history. Use a disposable session.
"""
import argparse
import re
from statistics import median
import time

import serial

from tab5_latency import exchange


DIGITS = b"123456789"
EXPR = "subst(expand((x+1)^256),x,1)"
ANSWER = str(1 << 256).encode()
STATUS = re.compile(
    rb"M2 720x1280 touch=attached taps=(\d+) page=\[123 \+ -\] input=\[([0-9]*)\] "
    rb"result=\[.*?\] history=(\d+) latest=\w+ pages=3 refresh=(\d+) frames=(\d+) "
    rb".* keyboard=touch angle=RAD history_setup=1 timing=1"
)


def run(dev, seconds=120):
    counters = None
    previous = b""

    def status():
        nonlocal counters, previous
        reply, _ = exchange(dev, ":ui")
        match = STATUS.fullmatch(reply)
        if not match:
            raise RuntimeError("Need portrait numeric keys, radians and a digit-only test draft")
        taps, draft, history, refresh, frames = match.groups()
        current = tuple(map(int, (taps, history, refresh, frames)))
        if counters is not None:
            if current[1] != counters[1] or any(a < b for a, b in zip(current, counters)):
                raise RuntimeError("History changed or counters reset")
            if not draft.startswith(previous):
                raise RuntimeError("Draft changed outside the test sequence")
        counters, previous = current, draft
        return int(taps), draft

    base, draft = status()
    if draft:
        raise RuntimeError("Begin with an empty draft")
    if exchange(dev, ":timing read")[0] != b"TIMING off":
        raise RuntimeError("Another timing measurement is active")
    print("READY. Tap 123456789 once, pause one second, then tap 123456789 again. "
          "No Enter or corrections.", flush=True)
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        time.sleep(0.04)
        first, draft = status()
        if not DIGITS.startswith(draft) or first - base != len(draft):
            raise RuntimeError("Control sequence was not exact; no calculations started")
        if draft == DIGITS:
            break
    else:
        raise RuntimeError("Timed out waiting for control sequence")

    # A normal serial request works while there is a draft. The firmware's
    # automated timing fixtures require an empty sheet and must not be used here.
    print("CONTROL 9/9. Starting serial workload.", flush=True)
    durations = []
    for _ in range(32):
        reply, rtt_us = exchange(dev, EXPR)
        if reply != ANSWER:
            raise RuntimeError("Unexpected expansion result")
        durations.append(rtt_us)
        _, draft = status()
    during_load = len(draft) - len(DIGITS)
    time.sleep(0.7)
    taps, draft = status()
    after = draft[len(DIGITS):]
    distinct = len(set(after).intersection(DIGITS))
    return dict(observed_taps=taps - first, entered=len(after), matched=after == DIGITS,
                during_load=during_load, missing_digits=len(DIGITS) - distinct,
                extra_digits=len(after) - distinct, in_order=after == bytes(sorted(after)),
                queries=len(durations),
                median_rtt_us=median(durations), max_rtt_us=max(durations))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--seconds", type=int, default=120, help="Wait for first nine digits")
    args = parser.parse_args()
    if args.seconds <= 0:
        parser.error("Wait time must be positive")
    dev = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
    dev.port = args.port
    dev.dtr = dev.rts = False
    try:
        with dev:
            dev.reset_input_buffer()
            stats = run(dev, args.seconds)
    except (OSError, RuntimeError) as exc:
        raise SystemExit(str(exc)) from None
    print("OBSERVED", *(f"{k}={v}" for k, v in stats.items()))
    print("Confirm the second sequence was attempted before the load ended. "
          "Counters cannot establish when a finger first touched the glass.")


if __name__ == "__main__":
    main()
