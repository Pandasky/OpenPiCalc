"""Observe two nine-digit touch sequences on Tab5. The second runs during 32 or 64 serial
calculations that replace Giac's 32-entry history. Use a disposable session.
"""
import argparse
from collections import Counter
import re
from statistics import median
import time

import serial

from tab5_latency import exchange


DIGITS = b"123456789"
REPEATED = b"177234568"
EXPR = "subst(expand((x+1)^256),x,1)"
ANSWER = str(1 << 256).encode()
STATUS = re.compile(
    rb"M2 720x1280 touch=attached taps=(\d+) page=\[123 \+ -\] input=\[([0-9]*)\] "
    rb"result=\[.*?\] history=(\d+) latest=\w+ pages=3 refresh=(\d+) frames=(\d+) "
    rb".* keyboard=touch angle=RAD (delivery=1 )?(sampling=1 )?history_setup=1 timing=1"
)
SAMPLE_FIELDS = ("scans", "downs", "ups", "peak", "overflow", "gap_us", "down")
SAMPLE = re.compile(b"SAMPLE" + b"".join(b" " + name.encode() + rb"=(\d{1,20})" for name in SAMPLE_FIELDS))


def sample_counts(reply, capacity):
    if reply == b"SAMPLE off":
        raise RuntimeError("Sampling expired or stopped before the counters were read")
    match = SAMPLE.fullmatch(reply)
    if not match:
        raise RuntimeError("Invalid sampling reply")
    counts = dict(zip(SAMPLE_FIELDS, map(int, match.groups())))
    edges = counts["downs"] + counts["ups"]
    if (not counts["scans"] or counts["down"] > 1 or
            counts["peak"] > min(edges, capacity) or (edges and not counts["peak"]) or
            edges + counts["overflow"] > counts["scans"] or
            (counts["overflow"] and counts["peak"] != capacity) or
            (counts["scans"] > 1 and not counts["gap_us"])):
        raise RuntimeError("Invalid sampling counters")
    if counts["down"]:
        raise RuntimeError("Finger still down after the quiet interval. Release between taps")
    if not counts["overflow"] and counts["downs"] != counts["ups"]:
        raise RuntimeError("Inconsistent press and release counters")
    counts["captured_9_pairs"] = not counts["overflow"] and counts["downs"] == counts["ups"] == 9
    return counts


def stop_sampling(dev):
    if exchange(dev, ":sample stop")[0] != b"SAMPLE off":
        raise RuntimeError("Could not confirm sampling stopped")


def run(dev, seconds=120, sample=False, require_delivery=False, repeat=False, queries=32):
    if queries not in (32, 64):
        raise ValueError("Use 32 queries for the standard trial or 64 for the extended trial")
    counters = None
    previous = b""
    capacity = None

    def status():
        nonlocal counters, previous, capacity
        reply, _ = exchange(dev, ":ui")
        match = STATUS.fullmatch(reply)
        if not match:
            raise RuntimeError("Need portrait numeric keys, radians and a digit-only test draft")
        taps, draft, history, refresh, frames, delivery, supported = match.groups()
        if require_delivery and not delivery:
            raise RuntimeError("Firmware does not advertise delivery=1")
        if sample and not supported:
            raise RuntimeError("Firmware does not advertise sampling=1")
        limit = 32 if delivery else 16
        if capacity is not None and capacity != limit:
            raise RuntimeError("Delivery capability changed")
        capacity = limit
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
    timing, _ = exchange(dev, ":timing read")
    if timing == b"ERROR sample busy":
        raise RuntimeError("Another sampling session is active")
    if timing != b"TIMING off":
        raise RuntimeError("Another timing measurement is active")
    pause = ("lift your finger, wait at least one second and for the workload to start"
             if sample else "pause one second")
    expected = REPEATED if repeat else DIGITS
    second = "177234568 (tap 7 twice)" if repeat else "123456789 again"
    print(f"READY. Tap 123456789 once, {pause}, then tap {second}. "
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

    if sample:
        report = sampled_workload(dev, status, first, expected, capacity, queries)
    else:
        report = workload(dev, status, first, expected, queries)
    if require_delivery:
        report["delivery_passed"] = (
            report["observed_taps"] == report["entered"] == report["during_load"] == len(expected)
            and report["matched"]
            and (not sample or report["captured_9_pairs"])
        )
    return report


def sampled_workload(dev, status, first, expected, capacity, queries):
    # The first nine presses must have ended before the independent sampler starts.
    control_end = time.monotonic()
    time.sleep(0.3)
    if status() != (first, DIGITS):
        raise RuntimeError("Second sequence started too early. Pause at least one second")
    reply, _ = exchange(dev, ":sample start")
    if reply == b"ERROR sample busy":
        raise RuntimeError("Sampling busy. Release your finger and check for another active session")
    if reply != b"SAMPLE ready":
        raise RuntimeError("Sampling unavailable or start not acknowledged")

    # Only stop a session that this run successfully started.
    try:
        if time.monotonic() - control_end >= 1:
            raise RuntimeError("Sampling started too late. Repeat with the device idle")
        report = workload(dev, status, first, expected, queries)
        report.update(sample_counts(exchange(dev, ":sample read")[0], capacity))
    except BaseException as failure:
        try:
            stop_sampling(dev)
        except (OSError, RuntimeError) as cleanup:
            raise RuntimeError(f"{failure}. Cleanup also failed: {cleanup}") from failure
        raise
    stop_sampling(dev)
    return report


def workload(dev, status, first, expected, queries):
    # A normal serial request works while there is a draft. The firmware's
    # automated timing fixtures require an empty sheet and must not be used here.
    print(f"CONTROL 9/9. Starting serial workload ({queries} queries).", flush=True)
    durations = []
    # Record only the first status poll showing each additional position.
    # These are query numbers, not finger or display timestamps.
    seen_after = []
    for number in range(1, queries + 1):
        reply, rtt_us = exchange(dev, EXPR)
        if reply != ANSWER:
            raise RuntimeError("Unexpected expansion result")
        durations.append(rtt_us)
        _, draft = status()
        added = len(draft) - len(DIGITS) - len(seen_after)
        seen_after.extend([number] * added)
    during_load = len(seen_after)
    time.sleep(0.7)
    taps, draft = status()
    after = draft[len(DIGITS):]
    # Count occurrences, including both intentional presses of the same digit.
    common = sum((Counter(after) & Counter(expected)).values())
    order = b"0123456789" if expected == DIGITS else expected
    ranks = [order.find(digit) for digit in after]
    return dict(observed_taps=taps - first, entered=len(after), matched=after == expected,
                during_load=during_load, missing_digits=len(expected) - common,
                extra_digits=len(after) - common, in_order=-1 not in ranks and ranks == sorted(ranks),
                queries=len(durations), digits_after_32=sum(n <= 32 for n in seen_after),
                draft_seen_after_query=tuple(seen_after),
                median_rtt_us=median(durations), max_rtt_us=max(durations))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--seconds", type=int, default=120, help="Wait for first nine digits")
    parser.add_argument("--queries", type=int, choices=(32, 64), default=32,
                        help="Run 32 calculations or a separate extended trial of 64")
    parser.add_argument("--sample", action="store_true",
                        help="Also count independent touch transitions during the second sequence")
    parser.add_argument("--require-delivery", action="store_true",
                        help="Require delivery=1 and fail unless all nine digits arrive in order during load")
    parser.add_argument("--repeat", action="store_true",
                        help="Use 177234568 for the second sequence, including two consecutive 7 taps")
    args = parser.parse_args()
    if args.seconds <= 0:
        parser.error("Wait time must be positive")
    dev = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
    dev.port = args.port
    dev.dtr = dev.rts = False
    try:
        with dev:
            dev.reset_input_buffer()
            stats = run(dev, args.seconds, args.sample, args.require_delivery, args.repeat, args.queries)
    except (OSError, RuntimeError) as exc:
        raise SystemExit(str(exc)) from None
    if args.sample:
        print("SAMPLER", *(f"{k}={stats.pop(k)}" for k in (*SAMPLE_FIELDS, "captured_9_pairs")))
        print("Nine pairs count only presses and releases. They cannot confirm key values "
              "or rule out a missed press offset by a duplicate. Check the editor results separately.")
    print("OBSERVED", *(f"{k}={v}" for k, v in stats.items()))
    print("Confirm the second sequence was attempted before the load ended. "
          "Counters cannot establish when a finger first touched the glass.")
    if args.require_delivery:
        if not stats["delivery_passed"]:
            raise SystemExit("FAIL delivery checks")
        print("PASS delivery checks")


if __name__ == "__main__":
    main()
