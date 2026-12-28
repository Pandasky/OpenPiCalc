"""Compare the two source-built host programs with exact rational arithmetic."""
from fractions import Fraction
from itertools import product
from pathlib import Path
import subprocess


def cases():
    numerators = (-7, -3, -2, -1, 0, 1, 2, 3, 5, 7)
    divisors = (-12, -9, -6, -5, -3, -2, -1, 1, 2, 7, -2147483648, -18446744073709551617)
    for a, b, c, d in product(numerators, (2, 3, 5, 6, 10), divisors, (1, 3, 8)):
        x = f"({a})/{b}/({c})" if d == 1 else f"({a})/{b}/({c}/{d})"
        value = Fraction(a * d, b * c)
        yield x, str(value)
        yield f"{x}==({value})", "true"
        yield f"1+{x}", str(1 + value)


def check(exe):
    inputs = "".join(expr + "\n" for expr, _ in cases())
    run = subprocess.run([exe], input=inputs, capture_output=True, text=True, timeout=30, check=True)
    errors = count = 0
    for (expr, expected), reply in zip(cases(), run.stdout.splitlines(), strict=True):
        count += 1
        if reply != expected:
            errors += 1
            if errors <= 5:
                print(f"{expr}: expected {expected!r}, got {reply!r}")
    if errors:
        raise SystemExit(f"{exe.name}: {errors} mismatches in {count} checks")
    print(f"PASS {exe.name}: {count} exact quotient, equality and addition checks")


if __name__ == "__main__":
    host = Path(__file__).resolve().parents[1] / "build/core-host"
    for name in ("open-picalc.exe", "giac-reference.exe"):
        check(host / name)
