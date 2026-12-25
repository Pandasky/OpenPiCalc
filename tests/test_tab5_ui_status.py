"""Run the read-only continuity command with a fake serial port."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import runpy
import unittest
from unittest.mock import patch

SCRIPT = Path(__file__).with_name("tab5_ui_status.py")
TAG = "boot_tag=abcdef12 uptime_ms=123456 reset_reason=1 "


def sample(boot=TAG, keyboard="A164", history=6):
    size = "1280x720" if keyboard == "A164" else "720x1280"
    return (f"M2 {size} touch=attached taps=12 page=[123 + -] input=[private] "
            f"result=[private ] history=3 keyboard=touch angle=DEG ] history={history} "
            f"latest=compact pages=3 refresh=45 frames=17 scroll=0 {boot}render_us=11 "
            f"keyboard={keyboard} angle=RAD history_setup=1 timing=1\n").encode()


class ContinuityTest(unittest.TestCase):
    def observe(self, *lines):
        output = StringIO()
        now = 0

        def receive():
            nonlocal now
            now += 1
            return lines[now-1]

        with patch("serial.Serial") as serial, patch("time.monotonic", lambda: now), \
             patch("sys.argv", [str(SCRIPT), "fake", "--continuity", str(len(lines))]), \
             redirect_stdout(output):
            port = serial.return_value
            port.readline.side_effect = receive
            try:
                runpy.run_path(str(SCRIPT))
            finally:
                self.assertIs(port.dtr, False)
                self.assertIs(port.rts, False)
                self.assertEqual([call.args for call in port.write.call_args_list],
                                 [(b":ui\n",)] * len(lines))
                self.assertNotIn("private", output.getvalue())
        return output.getvalue().splitlines()

    def test_layout_change_and_new_boot(self):
        lines = self.observe(b"private log\n", sample(), sample(keyboard="touch"),
                             sample("boot_tag=1234abcd uptime_ms=10 reset_reason=3 ", history=1))
        self.assertEqual(len(lines), 3)
        self.assertIn("keyboard=A164 history=6 taps=12 refresh=45 frames=17", lines[0])
        self.assertIn("keyboard=touch history=6", lines[1])
        self.assertIn(TAG.strip(), lines[1])
        self.assertIn("history=1", lines[2])
        self.assertIn("boot_tag=1234abcd uptime_ms=10 reset_reason=3", lines[2])

    def test_legacy(self):
        line, = self.observe(sample(""))
        self.assertIn("boot_tag=unavailable", line)
        self.assertNotIn("reset_reason=", line)

    def test_incomplete(self):
        for line in (sample()[:-11], sample("boot_tag=broken "), b"M2 private\n"):
            with self.subTest(line=line), self.assertRaisesRegex(SystemExit, "Incomplete"):
                self.observe(line)


if __name__ == "__main__":
    unittest.main()
