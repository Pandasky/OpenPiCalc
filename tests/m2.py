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
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--oom-test", action="store_true", help="Inject allocation failures into real Giac and the editor")
mode.add_argument("--session-history", action="store_true", help="Check production history limits and memory after warm-up")
args = parser.parse_args()
history_test = args.session_history or args.oom_test
source = "tests/session_history.cpp" if history_test else "tests/m2.cpp"
zig = root / ".deps/zig/ziglang/zig.exe"
env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(root / ".deps/zig-cache"))
target = ["-target", "x86_64-windows-gnu"]
flags = []
if args.oom_test:
    # Only this executable replaces realloc within the libbf adaptor.
    objects.remove(root / "build/core-host/bf_runtime.o")
    probe = root / "build/oom-bf.o"
    subprocess.run([zig, "cc", *target, "-Os", "-g0", "-iquote", root / "build/p4-probe/src",
                    "-c", "tests/oom_bf.c", "-o", probe], cwd=root, env=env, check=True)
    objects.append(probe)
    flags.extend(["-DOPENPICALC_OOM_TEST", "-DOPENPICALC_UI_STORAGE"])
    executable = root / "build/oom-test.exe"
else:
    executable = root / "build" / ("session-history.exe" if history_test else "m2-test.exe")
subprocess.run([zig, "c++", *target, *flags,
                "-std=c++17", "-fno-strict-aliasing", "-isystem", root / "build/p4-probe/src",
                "-Os", "-g0", "-Wl,--gc-sections", source, "ui/editor.cpp",
                "ui/layout.cpp", "ui/keyboard.cpp", "ui/input.cpp", "ui/worksheet.cpp", "core/giac_session.cpp", *objects, "-o", executable],
               cwd=root, env=env, check=True)
if args.oom_test:
    subprocess.run([executable, "oom"], cwd=root, check=True, timeout=45)
elif history_test:
    for mode in ("core", "editor"):
        result = subprocess.run([executable, mode], cwd=root, check=True, text=True, stdout=subprocess.PIPE)
        for line in result.stdout.splitlines():
            if line.startswith(mode+",") or (mode == "core" and line.startswith("mode,")):
                print(line)
else:
    subprocess.run([executable], check=True)
