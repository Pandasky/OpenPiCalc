"""Observe two nine-digit touch sequences on Tab5. The second runs during 32 or 64 serial
calculations that replace Giac's 32-entry history. Use a disposable session.
"""
import argparse
from collections import Counter
from contextlib import contextmanager
import re
from statistics import median
import time

import serial

from tab5_latency import exchange


DIGITS = b"123456789"
REPEATED = b"177234568"
EXPR = "subst(expand((x+1)^256),x,1)"
ANSWER = str(1 << 256).encode()
WORKER = re.compile(rb"WORKER elapsed_us=(\d{1,20}) overlap=(\d{1,2}) stack_free=(\d{1,5}) result=" + ANSWER)
STATUS = re.compile(
    rb"M2 720x1280 touch=attached taps=(\d+) page=\[123 \+ -\] input=\[([0-9]*)\] "
    rb"result=\[.*?\] history=(\d+) latest=\w+ pages=3 refresh=(\d+) frames=(\d+) "
    rb".* keyboard=touch angle=RAD (digit_timing=1 )?(delivery=1 )?(sampling=1 )?history_setup=1 timing=1"
)
SAMPLE_FIELDS = ("scans", "downs", "ups", "peak", "overflow", "gap_us", "down")
SAMPLE = re.compile(b"SAMPLE" + b"".join(b" " + name.encode() + rb"=(\d{1,20})" for name in SAMPLE_FIELDS))
DIGIT_FIELDS = ("wait_us", "edit_us", "layout_us", "frame_us", "total_us")
DIGIT_ROW = re.compile(rb"DIGIT i=(\d{1,2}) path=(direct|queued)" +
                       b"".join(b" " + k.encode() + rb"=(\d{1,20})" for k in DIGIT_FIELDS))


@contextmanager
def digit_session(dev, enabled):
    if not enabled:
        yield
        return
    if exchange(dev, ":digit start")[0] != b"DIGIT ready":
        raise RuntimeError("Digit timing did not start")
    failure = None
    try:
        yield
    except BaseException as exc:
        failure = exc
        raise
    finally:
        try:
            if exchange(dev, ":digit stop")[0] != b"DIGIT off":
                raise RuntimeError("Could not confirm digit timing stopped")
        except (OSError, RuntimeError) as cleanup:
            if failure is not None:
                raise RuntimeError(f"{failure}. Cleanup also failed: {cleanup}") from failure
            raise


def digit_rows(dev, report=None):
    """Without a workload report, read only completed rows from a failed control."""
    reply, _ = exchange(dev, ":digit read")
    match = re.fullmatch(rb"DIGIT count=(\d{1,2}) pending=(\d{1,2}) invalid=0", reply)
    if not match:
        raise RuntimeError("Invalid digit timing report")
    count, pending = map(int, match.groups())
    if pending > count or count > 32:
        raise RuntimeError("Invalid digit timing counts")
    if report is not None:
        if pending or count != len(DIGITS) + report["entered"]:
            raise RuntimeError("Digit timing count does not match the completed draft")
        load_end = len(DIGITS) + report["during_load"]
    rows = []
    for i in range(count - pending):
        reply, _ = exchange(dev, f":digit get {i}")
        row = DIGIT_ROW.fullmatch(reply)
        if not row or int(row[1]) != i:
            raise RuntimeError(f"Invalid digit timing row at index {i}")
        times = list(map(int, row.groups()[2:]))
        if sum(times[:-1]) != times[-1] or times[-1] >= 1200 * 1_000_000:
            raise RuntimeError(f"Inconsistent digit timing total at index {i}")
        # Position identifies the observation window. Only the board knows
        # whether it dispatched a press directly between two calculations.
        phase = "control_failed"
        if report is not None:
            phase = "idle" if i < len(DIGITS) else "load" if i < load_end else "late"
        rows.append(dict(i=i, phase=phase, path=row[2].decode(), **dict(zip(DIGIT_FIELDS, times))))
    return rows


def print_digit_rows(rows):
    groups = {}
    for row in rows:
        print("DIGIT", *(f"{k}={v}" for k, v in row.items()))
        groups.setdefault((row["phase"], row["path"]), []).append(row)
    for (phase, path), group in groups.items():
        stats = []
        for name in DIGIT_FIELDS:
            values = [r[name] for r in group]
            stats.extend((f"median_{name}={median(values)}", f"max_{name}={max(values)}"))
        print("DIGIT_GROUP", f"phase={phase}", f"path={path}", f"n={len(group)}", *stats)


def report_failed_control(dev, taps, entered):
    # Capture before :digit stop clears the buffer. Keep the original failure
    # even if the board has already invalidated or expired the diagnostics.
    print(f"CONTROL_FAILED queries=0 observed_taps={taps} entered={entered}", flush=True)
    try:
        rows = digit_rows(dev)
    except (RuntimeError, OSError):
        print("CONTROL_FAILED timing unavailable", flush=True)
        return
    print_digit_rows(rows)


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


def run(dev, seconds=120, sample=False, require_delivery=False, repeat=False, queries=32, digit_timing=False,
        worker=False):
    if worker and not digit_timing:
        raise ValueError("Worker trial requires digit timing")
    if digit_timing and sample:
        raise ValueError("Digit timing and sampling are mutually exclusive")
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
        taps, draft, history, refresh, frames, timed, delivery, supported = match.groups()
        if digit_timing and not (timed and delivery and supported):
            raise RuntimeError("Firmware does not advertise digit_timing=1 with delivery and sampling")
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
    with digit_session(dev, digit_timing):
        pause = ("lift your finger, wait at least one second and for the workload to start"
                 if sample else "pause one second")
        expected = REPEATED if repeat else DIGITS
        second = "177234568 (tap 7 twice)" if repeat else "123456789 again"
        if digit_timing:
            sequence = "1 7 7 2 3 4 5 6 8" if repeat else "1 through 9 again"
            print(f"READY. Tap 1 through 9, pause two seconds, then tap {sequence}. "
                  "No Enter or corrections.", flush=True)
        else:
            print(f"READY. Tap 123456789 once, {pause}, then tap {second}. "
                  "No Enter or corrections.", flush=True)
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            time.sleep(0.04)
            first, draft = status()
            if not DIGITS.startswith(draft) or first - base != len(draft):
                if digit_timing:
                    report_failed_control(dev, first - base, len(draft))
                raise RuntimeError("Control sequence was not exact; no calculations started")
            if draft == DIGITS:
                break
        else:
            if digit_timing and draft:
                report_failed_control(dev, first - base, len(draft))
            raise RuntimeError("Timed out waiting for control sequence")

        if sample:
            report = sampled_workload(dev, status, first, expected, capacity, queries)
        else:
            report = workload(dev, status, first, expected, queries, worker=worker)
        if digit_timing:
            report["digit_timings"] = digit_rows(dev, report)
    if require_delivery or digit_timing:
        report["delivery_passed"] = (
            report["observed_taps"] == report["entered"] == report["during_load"] == len(expected)
            and report["matched"]
            and (not sample or report["captured_9_pairs"])
            and (not worker or report["worker_overlap"] > 0)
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


def worker_measurement(reply):
    # Only accept the fixed expansion's exact result. Never echo the reply.
    match = WORKER.fullmatch(reply)
    if not match:
        raise RuntimeError("Unexpected worker report or expansion result")
    elapsed, overlap, stack_free = map(int, match.groups())
    if not elapsed or overlap > 32 or not 1 <= stack_free <= 65536:
        raise RuntimeError("Invalid worker measurements")
    return elapsed, overlap, stack_free


def workload(dev, status, first, expected, queries, worker=False):
    # A normal serial request works while there is a draft. The firmware's
    # automated timing fixtures require an empty sheet and must not be used here.
    print(f"CONTROL 9/9. Starting serial workload ({queries} queries).", flush=True)
    durations = []
    worker_times, stack_samples = [], []
    overlaps = {}
    # Record only the first status poll showing each additional position.
    # These are query numbers, not finger or display timestamps.
    seen_after = []
    for number in range(1, queries + 1):
        reply, rtt_us = exchange(dev, ":digit worker" if worker else EXPR)
        if worker:
            elapsed, overlap, stack_free = worker_measurement(reply)
            worker_times.append(elapsed)
            stack_samples.append(stack_free)
        elif reply != ANSWER:
            raise RuntimeError("Unexpected expansion result")
        durations.append(rtt_us)
        _, draft = status()
        added = len(draft) - len(DIGITS) - len(seen_after)
        if worker:
            # A digit sampled and submitted in this calculation must also be
            # newly visible in the draft at this poll. Never count it twice.
            if overlap > added:
                raise RuntimeError("Worker overlap exceeds newly observed digits")
            if overlap:
                overlaps[number] = overlap
        seen_after.extend([number] * added)
    during_load = len(seen_after)
    time.sleep(0.7)
    taps, draft = status()
    after = draft[len(DIGITS):]
    # Count occurrences, including both intentional presses of the same digit.
    common = sum((Counter(after) & Counter(expected)).values())
    order = b"0123456789" if expected == DIGITS else expected
    ranks = [order.find(digit) for digit in after]
    report = dict(observed_taps=taps - first, entered=len(after), matched=after == expected,
                  during_load=during_load, missing_digits=len(expected) - common,
                  extra_digits=len(after) - common, in_order=-1 not in ranks and ranks == sorted(ranks),
                  queries=len(durations), digits_after_32=sum(n <= 32 for n in seen_after),
                  draft_seen_after_query=tuple(seen_after),
                  median_rtt_us=median(durations), max_rtt_us=max(durations))
    if worker:
        report.update(worker_overlap=sum(overlaps.values()), worker_overlap_by_query=overlaps,
                      worker_stack_free_min=min(stack_samples),
                      worker_median_us=median(worker_times))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--seconds", type=int, default=120, help="Wait for first nine digits")
    parser.add_argument("--queries", type=int, choices=(32, 64), default=32,
                        help="Run 32 calculations or a separate extended trial of 64")
    diagnostics = parser.add_mutually_exclusive_group()
    diagnostics.add_argument("--sample", action="store_true",
                             help="Also count independent touch transitions during the second sequence")
    diagnostics.add_argument("--digit-timing", action="store_true",
                             help="Measure each digit through frame submission and require correct delivery")
    parser.add_argument("--worker", action="store_true",
                        help="With --digit-timing, require a digit sampled and submitted during worker evaluation")
    parser.add_argument("--require-delivery", action="store_true",
                        help="Require delivery=1 and fail unless all nine digits arrive in order during load")
    parser.add_argument("--repeat", action="store_true",
                        help="Use 177234568 for the second sequence, including two consecutive 7 taps")
    args = parser.parse_args()
    if args.worker and not args.digit_timing:
        parser.error("--worker requires --digit-timing")
    if args.seconds <= 0:
        parser.error("Wait time must be positive")
    dev = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
    dev.port = args.port
    dev.dtr = dev.rts = False
    try:
        with dev:
            dev.reset_input_buffer()
            stats = run(dev, args.seconds, args.sample, args.require_delivery, args.repeat, args.queries,
                        args.digit_timing, worker=args.worker)
    except (OSError, RuntimeError) as exc:
        raise SystemExit(str(exc)) from None
    if args.digit_timing:
        print_digit_rows(stats.pop("digit_timings"))
    if args.sample:
        print("SAMPLER", *(f"{k}={stats.pop(k)}" for k in (*SAMPLE_FIELDS, "captured_9_pairs")))
        print("Nine pairs count only presses and releases. They cannot confirm key values "
              "or rule out a missed press offset by a duplicate. Check the editor results separately.")
    print("OBSERVED", *(f"{k}={v}" for k, v in stats.items()))
    print("Confirm the second sequence was attempted before the load ended. "
          "Counters cannot establish when a finger first touched the glass.")
    if args.require_delivery or args.digit_timing:
        if args.worker and not stats["worker_overlap"]:
            raise SystemExit("FAIL no digit sampled and submitted during worker evaluation")
        if not stats["delivery_passed"]:
            raise SystemExit("FAIL delivery checks")
        print("PASS delivery checks")


if __name__ == "__main__":
    main()
