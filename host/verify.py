"""Build the Windows x64 host probe and run all inputs in one Giac session."""
import csv
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DEPS = ROOT / ".deps"
BUILD = ROOT / "build"


def unpack(package, filename, sha256, dest, executable):
    archive = DEPS / filename
    if not archive.is_file():
        subprocess.run([sys.executable, "-m", "pip", "download", "--no-deps",
                        "--only-binary=:all:", "--platform", "win_amd64",
                        "--python-version", "311", "--implementation", "cp",
                        "--abi", "cp311", "--dest", str(DEPS), package], check=True)
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != sha256:
            raise SystemExit(f"SHA-256 mismatch: {archive}")
    folder = DEPS / dest
    if not (folder / executable).is_file():
        with zipfile.ZipFile(archive) as wheel:
            wheel.extractall(folder)
    return folder / executable


def main():
    BUILD.mkdir(exist_ok=True)
    DEPS.mkdir(exist_ok=True)
    zig = unpack("ziglang==0.14.1", "ziglang-0.14.1-py3-none-win_amd64.whl",
                 "e4f7e089a44d5ce34181853a90cdb8456e63c6640f5d44b844a117055326c375",
                 "zig", "ziglang/zig.exe")
    dll = unpack("giacpy==0.7.5", "giacpy-0.7.5-cp311-cp311-win_amd64.whl",
                 "16bd108e5031f3f75cb0faf8ebda5bb9ee2392180e2c980f72080dd3c7242f70",
                 "giacpy", "giacpy/giacxcas.dll")
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(DEPS / "zig-cache"))
    exe = BUILD / "open-picalc.exe"
    subprocess.run([zig, "dlltool", "-m", "i386:x86-64", "-d", "host/giacxcas.def",
                    "-l", "build/giacxcas.lib"], check=True, cwd=ROOT, env=env)
    subprocess.run([zig, "c++", "-std=c++17", "-O1", "-target", "x86_64-windows-gnu",
                    "-DOPENPICALC_RAW_GIAC", "core/giac_session.cpp", "host/main.cpp", "build/giacxcas.lib",
                    "-o", exe], check=True, cwd=ROOT, env=env)
    env["PATH"] = str(dll.parent) + os.pathsep + env["PATH"]
    with (ROOT / "tests/m1.tsv").open(encoding="utf-8", newline="") as stream:
        cases = list(csv.DictReader(stream, delimiter="\t"))
    inputs = "".join(row["expression"] + "\n" for row in cases)
    run = subprocess.run([exe], input=inputs, stdout=subprocess.PIPE,
                         encoding="utf-8", check=True, env=env)
    answers = run.stdout.splitlines()
    if len(answers) != len(cases):
        raise SystemExit(f"Unexpected output: {answers!r}")
    for case, actual in zip(cases, answers):
        print(f"{case['expression']} -> {actual}")
        if actual != case["expected"]:
            raise SystemExit(f"Expected {case['expected']!r}, got {actual!r}")
    print(f"PASS {len(cases)}/{len(cases)} (Windows x64, one Giac session)")


if __name__ == "__main__":
    main()
