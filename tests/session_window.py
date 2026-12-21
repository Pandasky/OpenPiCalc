"""Check bindings and history in one Giac session. Use only a disposable device session."""
import argparse
from pathlib import Path
import subprocess
import time

from session_stress import line, status


def cases():
    # Check the test names before assigning either of them.
    yield "opcwinv", "opcwinv"
    yield "opcwinf", "opcwinf"
    yield "opcwinv:=7", "7"
    yield "opcwinf(t):=opcwinv*t+1", "(t)->opcwinv*t+1"
    yield "opcwinf(3)", "22"
    for n in range(101, 133):
        yield f"{n}+1", str(n+1)

    # Both definitions are outside the 32 retained pairs. Failures must not
    # move the window. Each successful query below advances it by one.
    yield "0/0", "ERROR undef"
    yield "ans(-33)", "ERROR GIAC_ERROR: Error: Too few arguments: 33"
    yield "ans()", "133"
    yield "ans(-32)", "103"
    yield "quest(0)", "103+1"
    yield "opcwinv", "7"
    yield "opcwinf(4)", "29"
    yield "16+1", "17"
    yield "0/0", "ERROR undef"
    yield "quest()", "16+1"
    yield "opcwinv:=8", "8"
    yield "opcwinf(4)", "33"
    yield "purge(opcwinf)", "(t)->opcwinv*t+1"
    yield "purge(opcwinv)", "8"
    yield "opcwinf", "opcwinf"
    yield "opcwinv", "opcwinv"
    yield "1/3+1/6", "1/2"


def check(replies):
    count = 0
    for (expr, expected), reply in zip(cases(), replies, strict=True):
        count += 1
        if reply.strip() != expected:
            raise SystemExit(f"#{count} {expr}: expected {expected!r}, got {reply!r}")
    return count


def device_replies(dev):
    for expr, _ in cases():
        dev.write((expr + "\n").encode("ascii"))
        deadline = time.monotonic() + 5
        reply = line(dev, deadline)
        # Function declarations can emit compiler notes on the same USB port.
        while expr.startswith("opcwinf(t):=") and reply.startswith("//"):
            reply = line(dev, deadline)
        yield reply


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test-device", metavar="PORT",
                        help="Replace the test device's Giac history. Does not reset or flash the board.")
    args = parser.parse_args()
    if not args.test_device:
        exe = Path(__file__).resolve().parents[1] / "build/core-host/open-picalc.exe"
        inputs = "".join(expr + "\n" for expr, _ in cases())
        run = subprocess.run([exe], input=inputs, text=True, capture_output=True, check=True, timeout=30)
        count = check(run.stdout.splitlines())
    else:
        import serial
        dev = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
        dev.port = args.test_device
        dev.dtr = dev.rts = False
        with dev:
            dev.reset_input_buffer()
            before = status(dev)
            if " input=[] result=" not in before:
                raise SystemExit("Leave the draft empty for this test")
            count = check(device_replies(dev))
            if status(dev) != before:
                raise SystemExit("Worksheet changed during the test")
    print(f"PASS {args.test_device or 'host'}: {count} replies, 32-pair eviction, ans, quest, bindings and recovery")


if __name__ == "__main__":
    main()
