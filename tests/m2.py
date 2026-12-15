"""Build and run the editor acceptance cases against the M1 host Giac objects."""
import os
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
objects = sorted((root / "build/core-host").glob("*.o"))
if not objects:
    raise SystemExit("Run python ports/esp32p4/build_core.py host first")
executable = root / "build/m2-test.exe"
subprocess.run([root / ".deps/zig/ziglang/zig.exe", "c++", "-target", "x86_64-windows-gnu",
                "-std=c++17", "-fno-strict-aliasing", "-isystem", root / "build/p4-probe/src",
                "-Os", "-g0", "-Wl,--gc-sections", "tests/m2.cpp", "ui/editor.cpp",
                "ui/layout.cpp", "ui/keyboard.cpp", "ui/worksheet.cpp", "core/giac_session.cpp", *objects, "-o", executable],
               cwd=root, env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(root / ".deps/zig-cache")), check=True)
subprocess.run([executable], check=True)
