"""Offline protocol checks for tab5_short_taps. No serial port is opened."""
from contextlib import redirect_stdout
import io
import unittest
from unittest.mock import patch

import tab5_short_taps as t


DIGITS = "123456789"
ANSWER = str(1 << 256).encode()


def status(draft="", taps=None, history=1, tick=1):
    if taps is None:
        taps = 8 + len(draft)
    return (f"M2 720x1280 touch=attached taps={taps} page=[123 + -] input=[{draft}] "
            f"result=[{'' if draft else '1/2'}] history={history} latest={'compact' if draft else 'large'} "
            f"pages=3 refresh={100 + tick} frames={20 + tick} scroll=0 pan=0 render_us=1200 "
            f"caret=on paints={10 + tick} keyboard=touch angle=RAD history_setup=1 timing=1").encode()


READY = [(":ui", status()), (":timing read", b"TIMING off")]
BASELINE = READY + [(":ui", status("12", tick=2)), (":ui", status(DIGITS, tick=3))]


class ShortTapsTest(unittest.TestCase):
    def simulate(self, script, seconds=120):
        device = object()
        replies = iter(script)
        now = 0.0

        def sleep(delay):
            nonlocal now
            now += delay

        def exchange(dev, command):
            self.assertIs(dev, device)
            expected, reply = next(replies)
            self.assertEqual(command, expected)
            sleep(0.24 if command == t.EXPR else 0.02)
            return reply, 240000 if command == t.EXPR else 20000

        self.output = io.StringIO()
        with patch.object(t, "exchange", exchange), patch.object(t.time, "sleep", sleep), \
                patch.object(t.time, "monotonic", lambda: now), redirect_stdout(self.output):
            report = t.run(device, seconds=seconds)
        self.assertIsNone(next(replies, None), "Did not finish all 32 pairs and final status")
        return report

    def rejected(self, script, seconds=120):
        with self.assertRaises(RuntimeError) as caught:
            self.simulate(script, seconds)
        self.assertNotIn("PRIVATE", str(caught.exception) + self.output.getvalue())

    def test_second_pass_counts_and_settling(self):
        for entered, taps in [(DIGITS, 9), ("12456789", 8), ("1234456789", 10),
                              ("12345678", 9), ("213456789", 9), ("", 0)]:
            with self.subTest(entered=entered, taps=taps):
                script = BASELINE.copy()
                for i in range(32):
                    # Leave the last digit for the quiet interval.
                    part = entered[:min(i // 2, max(0, len(entered) - 1))]
                    script.extend([(t.EXPR, ANSWER), (":ui", status(DIGITS + part, tick=4 + i))])
                script.append((":ui", status(DIGITS + entered, taps=17 + taps, tick=36)))
                report = self.simulate(script)
                self.assertEqual(report["observed_taps"], taps)
                self.assertEqual(report["entered"], len(entered))
                self.assertIs(report["matched"], entered == DIGITS)
                self.assertEqual(report["during_load"], len(entered[:-1]))
                self.assertEqual(report["missing_digits"], 9 - len(set(entered)))
                self.assertEqual(report["extra_digits"], len(entered) - len(set(entered)))
                self.assertEqual(report["in_order"], list(entered) == sorted(entered))

    def test_start_guards(self):
        for first in (status("PRIVATE"), status().replace(b" timing=1", b""),
                      status().replace(b"keyboard=touch", b"keyboard=A164")):
            with self.subTest(first=first):
                self.rejected([(":ui", first)])
        self.rejected([READY[0], (":timing read", b"TIMING pending")])

    def test_baseline_checks(self):
        for line in (status("132"), status("123", taps=12), status("PRIVATE")):
            with self.subTest(line=line):
                self.rejected(READY + [(":ui", line)])
        self.rejected(READY + [(":ui", status())] * 100, seconds=1)

    def test_invalid_load_samples(self):
        self.rejected(BASELINE + [(t.EXPR, b"wrong PRIVATE answer")])
        for line in (status(DIGITS + "PRIVATE", tick=4), status(DIGITS, history=2, tick=4),
                     status(DIGITS, taps=0, tick=4), b"OpenPiCalc ready", b"task_wdt: PRIVATE"):
            with self.subTest(line=line):
                self.rejected(BASELINE + [(t.EXPR, ANSWER), (":ui", line)])

    def test_counters_reset_between_presses(self):
        self.rejected(BASELINE + [
            (t.EXPR, ANSWER), (":ui", status(DIGITS + "12", tick=4)),
            (t.EXPR, ANSWER), (":ui", status(DIGITS + "123", taps=17, tick=5)),
        ])


if __name__ == "__main__":
    unittest.main()
