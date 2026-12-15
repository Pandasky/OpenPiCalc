"""Build and run the editor acceptance cases against the M1 host Giac objects."""
import argparse
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
objects = sorted((root / "build/core-host").glob("*.o"))
if not objects:
    raise SystemExit("Run python ports/esp32p4/build_core.py host first")
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--session-history", action="store_true", help="Compare unbounded and bounded session histories")
history_test = parser.parse_args().session_history
source = "tests/session_history.cpp" if history_test else "tests/m2.cpp"
executable = root / "build" / ("session-history.exe" if history_test else "m2-test.exe")
subprocess.run([root / ".deps/zig/ziglang/zig.exe", "c++", "-target", "x86_64-windows-gnu",
                "-std=c++17", "-fno-strict-aliasing", "-isystem", root / "build/p4-probe/src",
                "-Os", "-g0", "-Wl,--gc-sections", source, "ui/editor.cpp",
                "ui/layout.cpp", "ui/keyboard.cpp", "ui/worksheet.cpp", "core/giac_session.cpp", *objects, "-o", executable],
               cwd=root, env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(root / ".deps/zig-cache")), check=True)
if history_test:
    for mode in ("core", "editor", "release", "bounded"):
        result = subprocess.run([executable, mode], cwd=root, check=True, text=True, stdout=subprocess.PIPE)
        for line in result.stdout.splitlines():
            if line.startswith(mode+",") or (mode == "core" and line.startswith("mode,")):
                print(line)
else:
    subprocess.run([executable], check=True)
