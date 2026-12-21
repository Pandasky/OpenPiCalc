"""Offline protocol checks for tab5_short_taps. No serial port is opened."""
from contextlib import redirect_stdout
import io
import unittest
from unittest.mock import MagicMock, patch

import tab5_short_taps as t


DIGITS = "123456789"
ANSWER = str(1 << 256).encode()


def status(draft="", taps=None, history=1, tick=1):
    if taps is None:
        taps = 8 + len(draft)
    return (f"M2 720x1280 touch=attached taps={taps} page=[123 + -] input=[{draft}] "
            f"result=[{'' if draft else '1/2'}] history={history} latest={'compact' if draft else 'large'} "
            f"pages=3 refresh={100 + tick} frames={20 + tick} scroll=0 pan=0 render_us=1200 "
            f"caret=on paints={10 + tick} calc_busy=0 status_panel=closed status_busy_count=0 "
            f"keyboard=touch angle=RAD history_setup=1 timing=1").encode()


READY = [(":ui", status()), (":timing read", b"TIMING off")]
BASELINE = READY + [(":ui", status("12", tick=2)), (":ui", status(DIGITS, tick=3))]


def supported(script):
    return [(cmd, line.replace(b" history_setup=1", b" sampling=1 history_setup=1"))
            for cmd, line in script]


ARM = supported(BASELINE + [(":ui", status(DIGITS, tick=4))])
STARTED = ARM + [(":sample start", b"SAMPLE ready")]
STOP = (":sample stop", b"SAMPLE off")
COUNTS = b"SAMPLE scans=915 downs=9 ups=9 peak=4 overflow=0 gap_us=10500 down=0"


def loaded(entered="1359", late="", extra_taps=0, queries=32):
    script = []
    for i in range(queries):
        script.extend([(t.EXPR, ANSWER), (":ui", status(DIGITS + entered[:i // 3], tick=5 + i))])
    total = 17 + len(entered + late) + extra_taps
    return supported(script + [(":ui", status(DIGITS + entered + late, taps=total, tick=queries+5))])


def delivery(script):
    return [(cmd, line.replace(b" angle=RAD ", b" angle=RAD delivery=1 ")) for cmd, line in script]


def timed(script):
    return [(cmd, line.replace(b" delivery=1 ", b" digit_timing=1 delivery=1 "))
            for cmd, line in delivery(script)]


TIMING_READY = timed(supported(READY))
TIMING_ARMED = TIMING_READY + [(":digit start", b"DIGIT ready")]
TIMING_STARTED = TIMING_ARMED + timed(supported(BASELINE[2:]))
TIMING_STOP = (":digit stop", b"DIGIT off")


def worker_reply(elapsed=190000, overlap=0, free=51000):
    return f"WORKER elapsed_us={elapsed} overlap={overlap} stack_free={free} result=".encode() + ANSWER


def worker_trial(entered=DIGITS, queries=32, overlap=True):
    workload = timed(loaded(entered, queries=queries))
    for i in range(queries):
        # loaded() adds a digit on every third step after step zero.
        submitted = int(overlap and i % 3 == 0 and 0 < i <= 3 * len(entered))
        workload[2 * i] = (":digit worker", worker_reply(190000 + i, submitted, 51000 - i))
    return TIMING_STARTED + workload + measurements(9 + len(entered))


def measurements(count):
    replies = [(":digit read", f"DIGIT count={count} pending=0 invalid=0".encode())]
    for i in range(count):
        path = "queued" if 9 <= i < 13 else "direct"
        line = (f"DIGIT i={i} path={path} wait_us={i} edit_us=5 layout_us=100 "
                f"frame_us=500 total_us={605 + i}")
        replies.append((f":digit get {i}", line.encode()))
    return replies + [TIMING_STOP]


class ShortTapsTest(unittest.TestCase):
    def simulate(self, script, seconds=120, sample=False, start_delay=0, cli=None, **options):
        device = MagicMock() if cli is not None else object()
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
            long_query = command in (t.EXPR, ":digit worker")
            sleep(0.24 if long_query else 0.02)
            return reply, 240000 if long_query else 20000

        self.output = io.StringIO()
        with patch.object(t, "exchange", exchange), patch.object(t.time, "sleep", sleep), \
                patch.object(t.time, "monotonic", lambda: now), redirect_stdout(self.output):
            if cli is None:
                report = t.run(device, seconds=seconds, sample=sample, **options)
            else:
                device.__enter__.return_value = device
                with patch.object(t.serial, "Serial", return_value=device), patch("sys.argv", ["test", "PORT", *cli]):
                    report = t.main()
        self.assertIsNone(next(replies, None), "Did not finish the workload and final status")
        return report

    def rejected(self, script, seconds=120, sample=False, start_delay=0, **options):
        with self.assertRaises(RuntimeError) as caught:
            self.simulate(script, seconds, sample, start_delay, **options)
        self.assertNotIn("PRIVATE", str(caught.exception) + self.output.getvalue())
        if sample or options.get("digit_timing"):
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

    def test_digit_timing_guards_and_ownership(self):
        with self.assertRaises(ValueError):
            self.simulate([], sample=True, digit_timing=True)
        self.assertEqual(self.commands, [])
        for old in (READY[0], ARM[0], delivery(ARM)[0]):
            self.rejected([old], digit_timing=True)
        self.rejected(TIMING_READY + [(":digit start", b"ERROR digit busy")], digit_timing=True)
        self.assertNotIn("READY.", self.output.getvalue())
        self.rejected(TIMING_STARTED + [(t.EXPR, b"PRIVATE"), TIMING_STOP], digit_timing=True)
        # The default run accepts the extra field and sends no digit commands.
        self.simulate(timed(supported(BASELINE) + loaded(DIGITS)), require_delivery=True)

    def test_incomplete_control_then_next_pass_keeps_only_submitted_rows(self):
        partial = DIGITS[:-1]
        presses = timed(supported([(":ui", status(partial)), (":ui", status(partial + "1"))]))
        replies = measurements(8)
        replies[0] = (":digit read", b"DIGIT count=9 pending=1 invalid=0")
        message = self.rejected(TIMING_ARMED + presses + replies, digit_timing=True)
        self.assertIn("no calculations started", message)
        self.assertNotIn(t.EXPR, self.commands)
        out = self.output.getvalue()
        self.assertIn("CONTROL_FAILED queries=0 observed_taps=9 entered=9", out)
        self.assertIn("DIGIT_GROUP phase=control_failed path=direct n=8 ", out)
        self.assertNotIn(partial, out)
        self.assertNotIn("phase=load", out)
        self.assertNotIn("phase=idle", out)

    def test_control_timeout_with_and_without_digits(self):
        for draft in ("", DIGITS[:-1]):
            with self.subTest(draft=draft):
                prefix = TIMING_ARMED + timed(supported([(":ui", status(draft))]))
                replies = measurements(len(draft)) if draft else [TIMING_STOP]
                message = self.rejected(prefix + replies, seconds=0.05, digit_timing=True)
                self.assertIn("Timed out", message)
                self.assertEqual(self.output.getvalue().count("DIGIT i="), len(draft))

    def test_bad_control_diagnostics_preserve_error_and_stop(self):
        prefix = TIMING_ARMED + timed(supported([(":ui", status("2"))]))
        for summary in (b"PRIVATE", b"DIGIT count=1 pending=2 invalid=0",
                        b"DIGIT count=33 pending=0 invalid=0", b"DIGIT count=1 pending=0 invalid=1"):
            message = self.rejected(prefix + [(":digit read", summary), TIMING_STOP], digit_timing=True)
            self.assertIn("no calculations started", message)
            self.assertIn("timing unavailable", self.output.getvalue())

    def test_digit_timing_phases_and_paths(self):
        script = TIMING_STARTED + timed(loaded(DIGITS[:-1], late="9")) + measurements(18)
        report = self.simulate(script, digit_timing=True)
        rows = report["digit_timings"]
        self.assertEqual([r["phase"] for r in rows], ["idle"] * 9 + ["load"] * 8 + ["late"])
        self.assertEqual([r["path"] for r in rows[9:]], ["queued"] * 4 + ["direct"] * 5)
        self.assertEqual(rows[13]["total_us"], 618)
        self.assertFalse(report["delivery_passed"])

    def test_digit_timing_anonymous_cli_with_repeats_and_wrong_order(self):
        options = ["--digit-timing", "--repeat", "--queries", "64", "--seconds", "900"]
        for entered in ("177234568", "172734568", "172"):
            script = TIMING_STARTED + timed(loaded(entered, queries=64)) + measurements(9 + len(entered))
            if entered == "177234568":
                self.simulate(script, cli=options)
                self.assertIn("PASS delivery", self.output.getvalue())
            else:
                with self.assertRaisesRegex(SystemExit, "FAIL delivery"):
                    self.simulate(script, cli=options)
            out = self.output.getvalue()
            self.assertEqual(out.count("DIGIT i="), 9 + len(entered))
            self.assertIn("DIGIT_GROUP phase=idle path=direct n=9 median_wait_us=4 max_wait_us=8", out)
            if len(entered) == 9:
                self.assertIn("DIGIT_GROUP phase=load path=queued n=4 median_wait_us=10.5", out)
                self.assertIn("DIGIT_GROUP phase=load path=direct n=5", out)
            self.assertNotIn(entered, out)
            self.assertNotIn(DIGITS, out)
            self.assertNotIn("input=", out)
            self.assertEqual(self.commands[-1], ":digit stop")

    def test_worker_requires_digit_timing_before_any_access(self):
        with self.assertRaisesRegex(ValueError, "requires digit timing"):
            self.simulate([], worker=True)
        self.assertEqual(self.commands, [])
        with patch("sys.stderr", new=io.StringIO()) as err, self.assertRaises(SystemExit):
            self.simulate([], cli=["--worker"])
        self.assertIn("--worker requires --digit-timing", err.getvalue())
        self.assertEqual(self.commands, [])

    def test_worker_measures_board_time_separately_from_round_trip(self):
        report = self.simulate(worker_trial(), worker=True, digit_timing=True)
        self.assertTrue(report["delivery_passed"])
        self.assertEqual(report["worker_median_us"], 190015.5)
        self.assertEqual(report["worker_overlap"], 9)
        self.assertEqual(report["worker_overlap_by_query"], {i: 1 for i in range(4, 29, 3)})
        self.assertEqual(report["worker_stack_free_min"], 50969)
        self.assertEqual(report["median_rtt_us"], 240000)
        self.assertNotIn(t.EXPR, self.commands)
        self.simulate(worker_trial(queries=64), cli=["--digit-timing", "--worker", "--queries", "64"])
        self.assertEqual(self.commands.count(":digit worker"), 64)
        self.assertEqual(self.commands[-1], ":digit stop")
        output = self.output.getvalue()
        self.assertIn("worker_overlap=9", output)
        self.assertIn("PASS delivery", output)
        self.assertNotIn(DIGITS, output)
        self.assertNotIn(ANSWER.decode(), output)

    def test_worker_requires_both_exact_delivery_and_overlap(self):
        for entered, overlap in [(DIGITS, False), ("213456789", True), ("12345678", True)]:
            report = self.simulate(worker_trial(entered, overlap=overlap), worker=True, digit_timing=True)
            self.assertFalse(report["delivery_passed"])
            self.assertEqual(self.commands[-1], ":digit stop")
        with self.assertRaisesRegex(SystemExit, "no digit sampled"):
            self.simulate(worker_trial(overlap=False), cli=["--worker", "--digit-timing"])
        self.assertNotIn("PASS delivery", self.output.getvalue())
        self.assertEqual(self.commands[-1], ":digit stop")

    def test_worker_rejects_invalid_measurements_and_wrong_answers(self):
        self.assertEqual(t.worker_measurement(worker_reply(1, 32, 65536)), (1, 32, 65536))
        for reply in (worker_reply(elapsed=0), worker_reply(overlap=33), worker_reply(free=0),
                      worker_reply(free=65537), worker_reply()[:-1], worker_reply() + b" PRIVATE",
                      worker_reply(overlap=-1), b"PRIVATE", ANSWER):
            self.rejected(TIMING_STARTED + [(":digit worker", reply), TIMING_STOP],
                          worker=True, digit_timing=True)

    def test_worker_rejects_overlap_without_new_digit(self):
        unchanged = timed(supported([(":ui", status(DIGITS, tick=4))]))
        script = TIMING_STARTED + [(":digit worker", worker_reply(overlap=1))] + unchanged + [TIMING_STOP]
        self.assertIn("overlap exceeds", self.rejected(script, worker=True, digit_timing=True))

    def test_invalid_digit_summaries_stop_before_get(self):
        prefix = TIMING_STARTED + timed(loaded(DIGITS))
        for summary in (b"DIGIT count=17 pending=0 invalid=0", b"DIGIT count=18 pending=1 invalid=0",
                        b"DIGIT count=18 pending=0 invalid=1", b"DIGIT off", b"PRIVATE"):
            self.rejected(prefix + [(":digit read", summary), TIMING_STOP], digit_timing=True)
        prefix = TIMING_STARTED + timed(loaded("1" * 24))
        self.rejected(prefix + [measurements(33)[0], TIMING_STOP], digit_timing=True)

    def test_invalid_digit_rows_and_cleanup(self):
        summary, (_, row) = measurements(18)[:2]
        prefix = TIMING_STARTED + timed(loaded(DIGITS)) + [summary]
        for invalid in (row.replace(b"i=0", b"i=1"), row.replace(b"direct", b"PRIVATE"),
                        row.replace(b"total_us=605", b"total_us=606"), row.replace(b"wait_us=0", b"wait_us=-1"),
                        row.replace(b"wait_us=0", b"wait_us=1200000000").replace(
                            b"total_us=605", b"total_us=1200000605"), row + b" PRIVATE"):
            self.rejected(prefix + [(":digit get 0", invalid), TIMING_STOP], digit_timing=True)
        bad_stop = (":digit stop", b"ERROR digit busy")
        message = self.rejected(prefix + [(":digit get 0", b"PRIVATE"), bad_stop], digit_timing=True)
        self.assertIn("Invalid digit timing row", message)
        self.assertIn("Cleanup also failed", message)

    def test_delivery_requires_capability_before_any_other_command(self):
        for first in (READY[0], ARM[0], (":ui", status().replace(b"[1/2]", b"[delivery=1]"))):
            with self.assertRaisesRegex(RuntimeError, "delivery=1"):
                self.simulate([first], sample=True, require_delivery=True)
            self.assertEqual(self.commands, [":ui"])

    def test_delivery_requires_nine_timely_presses_in_order(self):
        for entered, late, extra in [(DIGITS, "", 0), (DIGITS[:-1], "9", 0), (DIGITS, "", 1),
                                     ("213456789", "", 0), ("123445678", "", 0)]:
            with self.subTest(entered=entered, late=late, extra=extra):
                script = delivery(supported(BASELINE) + loaded(entered, late, extra))
                report = self.simulate(script, require_delivery=True)
                self.assertIs(report["delivery_passed"], entered == DIGITS and not extra)

    def test_repeat_keeps_two_intentional_sevens(self):
        for entered, missing, extra, ordered in [("177234568", 0, 0, True), ("17234568", 1, 0, True),
                                                  ("1777234568", 0, 1, True), ("172734568", 0, 0, False)]:
            with self.subTest(entered=entered):
                script = delivery(supported(BASELINE) + loaded(entered))
                report = self.simulate(script, require_delivery=True, repeat=True)
                self.assertEqual(report["missing_digits"], missing)
                self.assertEqual(report["extra_digits"], extra)
                self.assertIs(report["in_order"], ordered)
                self.assertIs(report["delivery_passed"], entered == "177234568")

    def test_sampled_delivery_checks_input_and_contacts(self):
        for entered, counts, passed in [(DIGITS, COUNTS, True), ("1359", COUNTS, False),
                                        (DIGITS, COUNTS.replace(b"downs=9 ups=9", b"downs=8 ups=8"), False),
                                        (DIGITS, COUNTS.replace(b"peak=4", b"peak=18"), True),
                                        (DIGITS, COUNTS.replace(b"downs=9 ups=9 peak=4 overflow=0",
                                                                b"downs=16 ups=16 peak=32 overflow=2"), False)]:
            script = delivery(STARTED + loaded(entered) + [(":sample read", counts), STOP])
            report = self.simulate(script, sample=True, require_delivery=True)
            self.assertIs(report["delivery_passed"], passed)

    def test_repeat_partial_window_and_extended_window(self):
        # The two sevens appear in consecutive polls. Four more taps arrive
        # only after the standard 32-query window.
        positions = (14, 22, 23, 31, 32, 35, 39, 39, 44)
        for count in (32, 64):
            script = []
            for query in range(1, count + 1):
                n = sum(x <= query for x in positions)
                draft = DIGITS + "177234568"[:n]
                script.extend([(t.EXPR, ANSWER), (":ui", status(draft, tick=query+4))])
            counts = COUNTS.replace(b"downs=9 ups=9", f"downs={n} ups={n}".encode())
            script.extend([(":ui", status(draft, tick=count+5)), (":sample read", counts), STOP])
            report = self.simulate(delivery(STARTED + supported(script)), require_delivery=True,
                                   sample=True, repeat=True, queries=count)
            self.assertEqual(report["queries"], count)
            self.assertEqual(report["digits_after_32"], 5)
            self.assertEqual(report["draft_seen_after_query"], positions[:n])
            self.assertIs(report["delivery_passed"], count == 64)

    def test_invalid_workload_is_rejected_before_io(self):
        with self.assertRaises(ValueError):
            self.simulate([], queries=0)
        self.assertEqual(self.commands, [])

    def test_sampler_limit_matches_firmware(self):
        for peak in (16, 33):
            counts = COUNTS.replace(b"downs=9 ups=9 peak=4 overflow=0",
                                    f"downs=17 ups=17 peak={peak} overflow=2".encode())
            script = delivery(STARTED + loaded() + [(":sample read", counts), STOP])
            self.rejected(script, sample=True)

    def test_cli_delivery_exit_and_anonymous_summary(self):
        options = ["--require-delivery", "--repeat", "--sample"]
        for entered in ("177234568", "875432176"):
            script = delivery(STARTED + loaded(entered) + [(":sample read", COUNTS), STOP])
            if entered == "177234568":
                self.simulate(script, cli=options)
                self.assertIn("PASS delivery", self.output.getvalue())
            else:
                with self.assertRaises(SystemExit) as error:
                    self.simulate(script, cli=options)
                self.assertNotEqual(error.exception.code, 0)
                self.assertNotIn(entered, self.output.getvalue() + str(error.exception))
                self.assertIn("delivery_passed=False", self.output.getvalue())
            self.assertIn("SAMPLER", self.output.getvalue())
            self.assertIn("OBSERVED", self.output.getvalue())
            self.assertEqual(self.commands[-1], ":sample stop")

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
