"""Compare Giac expression forms on the host and optionally on a running Tab5."""
import argparse
import csv
from pathlib import Path
from statistics import median
import subprocess
import time

HOST = Path(__file__).resolve().parents[1] / "build/core-host/open-picalc.exe"
MODES = ("default", "regroup", "collect", "simplify", "normal")
# No assignments. Keep the syntax error and recovery pair together for each mode.
CASES = (
    "2*x*3", "2*3*x", "2*x*3-6*x", "x+x", "2*x+3*x", "x*x", "x-x",
    "x^2*x^3", "(2*x)*(3*x)", "2*(x+1)*3", "(x+1)^2", "x^2-1",
    "factor(x^2-1)", "factor(x^2-4)", "expand((x+1)^2)", "diff(x*sin(x),x)",
    "2*sin(x)*3", "sin(x)^2+cos(x)^2", "sqrt(x^2)", "sqrt(x)*sqrt(x)",
    "x/x", "x^2/x", "(x-1)^2/(x-1)", "(x^2-1)/(x-1)", "1/x+1/x",
    "3*x/2+x/2", "0.1*x+0.2*x", "1+*2", "1/3+1/6",
)
TIMED = ("2*x*3", "2*x+3*x", "(x+1)^2", "factor(x^2-1)", "diff(x*sin(x),x)")


def request(mode, expr):
    return expr if mode == "default" else f"{mode}({expr})"


def host_results(executable):
    keys = [(mode, expr) for mode in MODES for expr in CASES]
    lines = "".join(request(*k) + "\n" for k in keys)
    proc = subprocess.run([executable], input=lines, capture_output=True, text=True,
                          timeout=30, check=True)
    replies = [s for s in proc.stdout.splitlines() if not s.startswith(":1: syntax error")]
    results = dict(zip(keys, replies, strict=True))
    for (mode, expr), reply in results.items():
        if (reply.startswith("ERROR") and expr != "1+*2") or not reply:
            raise SystemExit(f"Unexpected host reply for {request(mode, expr)}: {reply!r}")
    for mode in MODES:
        for expr, expected in (("1+*2", "ERROR undef"), ("1/3+1/6", "1/2")):
            if results[mode, expr] != expected:
                raise SystemExit(f"{mode} failed the syntax error/recovery check")
    print("expression", *MODES, sep="\t")
    for expr in CASES:
        print(expr, *(results[m, expr] for m in MODES), sep="\t")
    return results


def check_policy(results):
    reference = host_results(HOST.with_name("giac-reference.exe"))
    changes = {
        "2*x*3": "6*x", "2*x*3-6*x": "0", "x+x": "2*x", "2*x+3*x": "5*x",
        "x*x": "x^2", "x^2*x^3": "x^5", "(2*x)*(3*x)": "6*x^2", "2*(x+1)*3": "6*(x+1)",
    }
    for key, actual in results.items():
        mode, expr = key
        expected = changes.get(expr, reference[key]) if mode == "default" else reference[key]
        if actual != expected:
            raise SystemExit(f"{request(mode, expr)}: expected {expected!r}, got {actual!r}")
    print(f"PASS {len(results)} host comparisons, {sum(v != reference[k] for k, v in results.items())} changed")


def on_board(port, results):
    import serial
    from serial_m1 import read_memory, read_reply

    device = serial.Serial(baudrate=115200, timeout=0.25, write_timeout=3)
    device.port = port
    device.dtr = device.rts = False
    rows = {}

    def run(key, measure=False):
        query = request(*key)
        payload = ((":mem " if measure else "") + query + "\n").encode("ascii")
        # Leave the serial task idle between queries, outside the timed interval.
        time.sleep(0.05)
        start = time.perf_counter_ns()
        device.write(payload)
        reply = read_reply(device, query)
        us = (time.perf_counter_ns() - start) // 1000
        if measure:
            return reply, read_memory(device, query)
        if reply != rows[key]["board"]:
            raise SystemExit(f"Board reply changed between runs for {query}: {reply!r}")
        return us

    with device:
        device.reset_input_buffer()
        for key, answer in results.items():
            mode, expr = key
            try:
                reply, mem = run(key, measure=True)
            except SystemExit as exc:
                raise SystemExit(f"{request(*key)}: {exc}") from exc
            rows[key] = dict(mode=mode, expression=expr, host=answer, board=reply, **mem)
        # Time ordinary requests separately, rotating mode order across rounds.
        samples = {(mode, expr): [] for mode in MODES for expr in TIMED}
        for i in range(len(MODES)):
            for expr in TIMED:
                for mode in MODES[i:] + MODES[:i]:
                    samples[mode, expr].append(run((mode, expr)))
        for key, times in samples.items():
            rows[key].update({f"rtt_us_{i}": t for i, t in enumerate(times, 1)})
            rows[key]["median_us"] = median(times)
    return list(rows.values())


def verify(rows, results):
    # Only accept these exact commutative permutations, never reordered text in general.
    alternatives = {
        "regroup(diff(x*sin(x),x))": {"sin(x)+x*cos(x)", "x*cos(x)+sin(x)"},
        "regroup(sin(x)^2+cos(x)^2)": {"sin(x)^2+cos(x)^2", "cos(x)^2+sin(x)^2"},
    }
    observed = {(r["mode"], r["expression"]): r for r in rows}
    if len(rows) != len(results) or observed.keys() != results.keys():
        raise SystemExit("Incomplete, extra or duplicated comparison rows")
    reordered = count = 0
    for key, expected in results.items():
        r = observed[key]
        query = request(*key)
        if r["host"] != expected:
            raise SystemExit(f"Host result changed for {query}")
        if r["board"] != expected:
            if {expected, r["board"]} != alternatives.get(query):
                raise SystemExit(f"Review {query}: host={expected!r}, board={r['board']!r}")
            print("Equivalent term order:", query, r["board"])
            reordered += 1
        if key[1] in TIMED:
            samples = [int(r[f"rtt_us_{i+1}"]) for i in range(len(MODES))]
            if min(samples) <= 0 or median(samples) != int(r["median_us"]):
                raise SystemExit(f"Invalid timing for {query}")
            count += len(samples)
    print(f"PASS {len(rows)-reordered} identical, {reordered} term permutations, {count} time samples")
    print("mode, max internal and PSRAM deltas (B), median RTT (us) for", *TIMED)
    for mode in MODES:
        items = [r for r in rows if r["mode"] == mode]
        peaks = [max(int(r[h+"_before"]) - int(r[h+"_low"]) for r in items)
                 for h in ("internal", "psram")]
        print(mode, *peaks, *(observed[mode, e]["median_us"] for e in TIMED))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--port", help="USB serial port of a running OpenPiCalc Tab5")
    source.add_argument("--check", type=Path, help="Compare a saved TSV against the host, without hardware")
    source.add_argument("--policy-test", action="store_true",
                        help="Check automatic grouping and all explicit forms against raw Giac")
    parser.add_argument("--reference", action="store_true",
                        help="Use raw caseval on the host to replay pre-policy measurements")
    parser.add_argument("--report", type=Path, help="New TSV file for both sets of results")
    args = parser.parse_args()
    if args.policy_test and args.reference:
        parser.error("--policy-test already compares both executables")
    if args.report and (not args.port or args.report.exists()):
        parser.error("--report requires --port and a new file path")
    results = host_results(HOST.with_name("giac-reference.exe") if args.reference else HOST)
    if args.policy_test:
        check_policy(results)
    elif args.port:
        rows = on_board(args.port, results)
        if args.report:
            with args.report.open("x", encoding="utf-8", newline="") as out:
                fields = list(dict.fromkeys(k for row in rows for k in row if k != "board")) + ["board"]
                writer = csv.DictWriter(out, fields, delimiter="\t", lineterminator="\n")
                writer.writeheader()
                writer.writerows(rows)
        verify(rows, results)
    elif args.check:
        with args.check.open(encoding="utf-8", newline="") as src:
            verify(list(csv.DictReader(src, delimiter="\t")), results)


if __name__ == "__main__":
    main()
