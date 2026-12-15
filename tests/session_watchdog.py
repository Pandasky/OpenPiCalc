"""Check the Tab5 serial loop with :ui only. Use the non-panic build."""
import argparse
import re
import time


class TouchCheck:
    """Compare each observed press without printing or storing worksheet contents."""
    drafts = (b"", b"1", b"12", b"12+", b"12+3", b"12+35", b"12+3", b"12+34", b"")

    def __init__(self, full_history=False):
        self.full_history = full_history
        self.start = None
        self.step = 0

    def observe(self, taps, line):
        state = re.search(rb" page=\[123 \+ -\] input=\[(.*?)\] result=\[(.*?)\] history=(\d+) ", line)
        if not state or b" keyboard=touch " not in line:
            raise SystemExit("Use the portrait number keyboard")
        draft, answer, rows = state.groups()
        if self.start is None:
            if draft:
                raise SystemExit("Need an empty draft")
            if self.full_history:
                if int(rows) != 100:
                    raise SystemExit("Expected 100 test records for --full-history")
                print("Enter will evict the oldest test row.", flush=True)
            elif int(rows) >= 100:
                raise SystemExit("Need room for one new entry")
            self.start, self.rows = taps, int(rows)
            print("READY: 1 2 + 3 5 Del 4 Enter (8 taps), then stop touching", flush=True)
        step = taps-self.start
        if step > self.step+1:
            raise SystemExit("Missing intermediate sample; repeat at a slower pace")
        if step < self.step or step >= len(self.drafts):
            raise SystemExit("Unexpected touch count")
        final = step == len(self.drafts)-1
        expected_rows = self.rows + int(final and not self.full_history)
        if (draft != self.drafts[step] or int(rows) != expected_rows or
                (0 < step < len(self.drafts)-1 and answer) or (final and answer != b"46")):
            raise SystemExit(f"Unexpected worksheet state at tap {step}")
        self.step = step

    def verify(self):
        if self.step != len(self.drafts)-1:
            raise SystemExit(f"Incomplete: observed {self.step} of 8 presses")
        print("PASS 8 touch transitions including Del and Enter, answer=46", flush=True)


def read_status(dev, touch=None):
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
    if touch is not None:
        touch.observe(int(taps), line)
    return int(taps), int(frames), caret


def phase(dev, depth, delay, seconds, touch=None):
    start = previous = time.monotonic()
    for _ in range(depth):
        dev.write(b":ui\n")
    pending = depth
    replies = changes = 0
    max_gap = 0.0
    while pending:
        try:
            taps, frames, caret = read_status(dev, touch)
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
        # Allow a long response window without holding the port after the edit.
        complete = touch is not None and touch.step == len(touch.drafts)-1
        if now-start < seconds and not (complete and now-start >= 7):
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
    parser.add_argument("--touch-test", action="store_true",
                        help="Observe a manual 8-tap edit during four-deep status polling")
    parser.add_argument("--full-history", action="store_true",
                        help="Use only with 100 disposable rows: Enter evicts the oldest record")
    parser.add_argument("--seconds", type=int, default=60,
                        help="Phase length, or maximum time for --touch-test (default 60 seconds)")
    args = parser.parse_args()
    if args.full_history and not args.touch_test:
        parser.error("--full-history requires --touch-test")
    if args.seconds < 7:
        parser.error("Use at least 7 seconds to cover the 5-second watchdog")
    dev = serial.Serial(baudrate=115200, timeout=1, write_timeout=2)
    dev.port = args.port
    dev.dtr = dev.rts = False
    with dev:
        dev.reset_input_buffer()
        if args.touch_test:
            check = TouchCheck(full_history=args.full_history)
            phase(dev, 4, 0, args.seconds, check)
            check.verify()
            raise SystemExit(0)
        phase(dev, 1, 0.05, 7)
        phase(dev, 1, 0, args.seconds)
        phase(dev, 4, 0, args.seconds)
        print("PASS no watchdog during status polling")
