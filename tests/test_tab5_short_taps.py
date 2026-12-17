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


def supported(script):
    return [(cmd, line.replace(b" history_setup=1", b" sampling=1 history_setup=1"))
            for cmd, line in script]


ARM = supported(BASELINE + [(":ui", status(DIGITS, tick=4))])
STARTED = ARM + [(":sample start", b"SAMPLE ready")]
STOP = (":sample stop", b"SAMPLE off")
COUNTS = b"SAMPLE scans=915 downs=9 ups=9 peak=4 overflow=0 gap_us=10500 down=0"


def loaded():
    script = []
    for i in range(32):
        script.extend([(t.EXPR, ANSWER), (":ui", status(DIGITS + "1359"[:i // 5], tick=5 + i))])
    return supported(script + [(":ui", status(DIGITS + "1359", tick=37))])


class ShortTapsTest(unittest.TestCase):
    def simulate(self, script, seconds=120, sample=False, start_delay=0):
        device = object()
        replies = iter(script)
        now = 0.0
        self.commands = []
        self.delays = []

        def sleep(delay):
            nonlocal now
            self.delays.append(delay)
            now += delay

        def exchange(dev, command):
            self.assertIs(dev, device)
            self.commands.append(command)
            expected, reply = next(replies)
            if command == ":sample start":
                self.assertIn(0.3, self.delays)
                sleep(start_delay)
            self.assertEqual(command, expected)
            sleep(0.24 if command == t.EXPR else 0.02)
            return reply, 240000 if command == t.EXPR else 20000

        self.output = io.StringIO()
        with patch.object(t, "exchange", exchange), patch.object(t.time, "sleep", sleep), \
                patch.object(t.time, "monotonic", lambda: now), redirect_stdout(self.output):
            report = t.run(device, seconds=seconds, sample=sample)
        self.assertIsNone(next(replies, None), "Did not finish all 32 pairs and final status")
        return report

    def rejected(self, script, seconds=120, sample=False, start_delay=0):
        with self.assertRaises(RuntimeError) as caught:
            self.simulate(script, seconds, sample, start_delay)
        self.assertNotIn("PRIVATE", str(caught.exception) + self.output.getvalue())
        if sample:
            self.assertEqual(self.commands, [cmd for cmd, _ in script])
        return str(caught.exception)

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

    def test_sampling_is_opt_in(self):
        report = self.simulate(supported(BASELINE) + loaded())
        self.assertNotIn("downs", report)
        self.assertEqual(report["entered"], 4)
        for line in (status(), status().replace(b"[1/2]", b"[sampling=1]")):
            self.rejected([(":ui", line)], sample=True)

    def test_sampling_start_guards(self):
        busy = [ARM[0], (":timing read", b"ERROR sample busy")]
        self.assertIn("sampling session", self.rejected(busy, sample=True))
        early = supported(BASELINE + [(":ui", status(DIGITS + "1", tick=4))])
        self.assertIn("too early", self.rejected(early, sample=True))
        for error in (b"ERROR sample busy", b"ERROR sample unavailable", b"ERROR sample unknown command"):
            self.rejected(ARM + [(":sample start", error)], sample=True)
        self.assertIn("too late", self.rejected(STARTED + [STOP], sample=True, start_delay=1))

    def test_sampler_counts_do_not_imply_editor_input(self):
        report = self.simulate(STARTED + loaded() + [(":sample read", COUNTS), STOP], sample=True)
        self.assertEqual([report[k] for k in t.SAMPLE_FIELDS], [915, 9, 9, 4, 0, 10500, 0])
        self.assertIs(report["captured_9_pairs"], True)
        self.assertEqual(report["observed_taps"], 4)
        self.assertEqual(report["entered"], 4)
        self.assertIs(report["matched"], False)

    def test_overflow_or_partial_capture(self):
        for counts in (COUNTS.replace(b"peak=4 overflow=0", b"peak=16 overflow=2"),
                       COUNTS.replace(b"downs=9 ups=9", b"downs=8 ups=8")):
            report = self.simulate(STARTED + loaded() + [(":sample read", counts), STOP], sample=True)
            self.assertIs(report["captured_9_pairs"], False)
            self.assertEqual(report["overflow"], 2 if report["peak"] == 16 else 0)

    def test_sampling_read_failure_still_stops(self):
        for reply in (b"SAMPLE off", b"PRIVATE", COUNTS.replace(b"peak=4", b"peak=17"),
                      COUNTS.replace(b"scans=915", b"scans=12"), COUNTS.replace(b"peak=4", b"peak=0"),
                      COUNTS.replace(b"overflow=0", b"overflow=1"), COUNTS.replace(b"gap_us=10500", b"gap_us=0"),
                      COUNTS.replace(b"down=0", b"down=1"), COUNTS.replace(b"ups=9", b"ups=7")):
            self.rejected(STARTED + loaded() + [(":sample read", reply), STOP], sample=True)

    def test_sampling_cleanup_keeps_original_failure(self):
        load_error = STARTED + [(t.EXPR, b"PRIVATE")]
        self.rejected(load_error + [STOP], sample=True)
        failed_stop = (":sample stop", b"ERROR sample unavailable")
        message = self.rejected(load_error + [failed_stop], sample=True)
        self.assertIn("expansion result", message)
        self.assertIn("sampling stopped", message)
        self.rejected(STARTED + loaded() + [(":sample read", COUNTS), failed_stop], sample=True)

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
