"""Build the pinned Giac library for P4 or run the Windows source-build acceptance test."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import os
from pathlib import Path
import subprocess
import sys

import probe

ROOT = probe.ROOT
UNITS = """
alg_ext.cc cocoa.cc csturm.cc cutils.c derive.cc desolve.cc ezgcd.cc first.cc
gauss.cc gausspol.cc gen.cc global.cc graphe.cc graphtheory.cc help.cc identificateur.cc
ifactor.cc index.cc input_lexer.cc input_parser.cc intg.cc intgab.cc isom.cc libbf.c
lin.cc lpsolve.cc maple.cc markup.cc mathml.cc misc.cc modfactor.cc modpoly.cc moyal.cc
optimization.cc pari.cc permu.cc plot.cc plot3d.cc prog.cc quater.cc risch.cc rpn.cc
series.cc signalprocessing.cc solve.cc sparse.cc subst.cc sym2poly.cc symbolic.cc
tex.cc threaded.cc ti89.cc tinymt32.cc unary.cc usual.cc vecteur.cc
""".split()


def verify(exe):
    with (ROOT / "tests/m1.tsv").open(encoding="utf-8", newline="") as stream:
        cases = list(csv.DictReader(stream, delimiter="\t"))
    lines = "".join(c["expression"] + "\n" for c in cases)
    run = subprocess.run([exe], input=lines, stdout=subprocess.PIPE, encoding="utf-8",
                         timeout=60, check=True)
    if run.stdout.splitlines() != [c["expected"] for c in cases]:
        raise SystemExit(f"Unexpected Giac output: {run.stdout!r}")
    for c in cases:
        print(c["expression"], "->", c["expected"])
    print(f"PASS {len(cases)}/{len(cases)} (Windows, source-built Giac + libbf)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=["host", "p4", "both"])
    args = parser.parse_args()
    probe.prepare()
    probe.generate_parser()
    for target in (["host", "p4"] if args.target == "both" else [args.target]):
        build(target)


def build(target):
    out = ROOT / "build" / ("core-" + target)
    out.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    if target == "host":
        sys.path.insert(0, str(ROOT / "host"))
        from verify import unpack
        zig = unpack("ziglang==0.14.1", "ziglang-0.14.1-py3-none-win_amd64.whl",
                     "e4f7e089a44d5ce34181853a90cdb8456e63c6640f5d44b844a117055326c375",
                     "zig", "ziglang/zig.exe")
        cc, cxx = [zig, "cc"], [zig, "c++"]
        arch = ["-target", "x86_64-windows-gnu", "-g0"]
        env["ZIG_GLOBAL_CACHE_DIR"] = str(ROOT / ".deps/zig-cache")
    else:
        tools = probe.compiler_path().parent
        cc, cxx = [tools / "riscv32-esp-elf-gcc.exe"], [tools / "riscv32-esp-elf-g++.exe"]
        arch = ["-march=rv32imafc_zicsr_zifencei_xesppie", "-mabi=ilp32f"]

    def compile_unit(source):
        obj = out / (source.stem + ".o")
        compiler = cc if source.suffix == ".c" else [*cxx, "-std=gnu++17"]
        cmd = [*compiler, *arch, "-Os", "-fno-strict-aliasing", "-ffunction-sections",
               "-fdata-sections", "-DHAVE_CONFIG_H", "-DIN_GIAC", "-DGIAC_GENERIC_CONSTANTS",
               "-iquote", probe.SRC, "-c", source, "-o", obj]
        print(f"{target}: {source.name}", flush=True)
        with (out / (source.stem + ".log")).open("wb") as log:
            code = subprocess.run(cmd, env=env, stdout=log, stderr=subprocess.STDOUT).returncode
        if code:
            raise RuntimeError(f"{source.name}: see {out / (source.stem + '.log')}")
        return obj

    sources = [probe.SRC / name for name in UNITS]
    sources.append(Path(__file__).with_name("bf_runtime.c"))
    with ThreadPoolExecutor(max_workers=min(6, os.cpu_count() or 1)) as pool:
        objects = list(pool.map(compile_unit, sources))
    if target == "p4":
        archive = out / "libgiac.a"
        staging = out / "libgiac.new.a"
        staging.unlink(missing_ok=True)
        subprocess.run([tools / "riscv32-esp-elf-ar.exe", "rcs", staging, *objects], check=True)
        staging.replace(archive)
        print("Built", archive)
    else:
        link_host(cxx, arch, objects, out, env)


def link_host(cxx, arch, objects, out, env):
    # Keep an unmodified caseval reference for the pre-policy measurements.
    for name, flags in (("open-picalc.exe", ["-isystem", probe.SRC]),
                        ("giac-reference.exe", ["-DOPENPICALC_RAW_GIAC"])):
        exe = out / name
        subprocess.run([*cxx, *arch, "-std=c++17", "-Os", "-fno-strict-aliasing", *flags,
                        "-Wl,--gc-sections", ROOT / "host/main.cpp", ROOT / "core/giac_session.cpp",
                        *objects, "-o", exe], env=env, check=True)
        verify(exe)


if __name__ == "__main__":
    main()
