"""Cross-compile selected Giac sources. Run with Python 3.11+ from any directory."""
import hashlib
import giac_memory
import os
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
NAME = "giac_2.0.0.21+dfsg2.orig.tar.xz"
SHA256 = "2cc4c447034f19fc9b565a63317e80b29ea8205587cdcf15803bc416d19141b5"
BUILD = ROOT / "build" / "p4-probe"
SRC = BUILD / "src"
GENERATOR = "win_flex_bison-2.5.25.zip"
GENERATOR_SHA256 = "8d324b62be33604b2c45ad1dd34ab93d722534448f55a16ca7292de32b6ac135"


def compiler_path():
    found = shutil.which("riscv32-esp-elf-g++")
    if found:
        return Path(found)
    tools = Path(os.environ.get("IDF_TOOLS_PATH", "C:/Espressif/tools"))
    if not (tools / "riscv32-esp-elf").is_dir():
        tools = tools / "tools"
    return tools / "riscv32-esp-elf/esp-14.2.0_20241119/riscv32-esp-elf/bin/riscv32-esp-elf-g++.exe"


def prepare():
    archive = ROOT / ".deps" / NAME
    if not archive.exists():
        archive.parent.mkdir(exist_ok=True)
        subprocess.run(["curl.exe", "-fL", "--retry", "2",
                        "https://deb.debian.org/debian/pool/main/g/giac/" + NAME,
                        "-o", archive], check=True)
    with archive.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != SHA256:
            raise SystemExit(f"SHA-256 mismatch: {archive}")
    SRC.mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive, "r|xz") as tar:
        for member in tar:
            path = PurePosixPath(member.name)
            if member.isfile() and path == PurePosixPath("giac-2.0.0/path.h"):
                (SRC / path.name).write_bytes(tar.extractfile(member).read())
            if member.isfile() and path.parent == PurePosixPath("giac-2.0.0/src"):
                if path.suffix in {".cc", ".c", ".h", ".inc", ".ll", ".yy"} or path.name in {"static_init", "prime.table", "pari.cc.old"}:
                    with (SRC / path.name).open("wb") as out:
                        shutil.copyfileobj(tar.extractfile(member), out)
    shutil.copyfile(Path(__file__).with_name("giac_config.h"), SRC / "config.h")
    # Here slimb_t is a 32-bit long, while bf_get_int32 writes through int*.
    # Keep the return flags and convert the value without aliasing the pointer.
    libbf = SRC / "libbf.c"
    data = libbf.read_bytes()
    old = b"return bf_get_int32(pres, a, flags);"
    if data.count(old) != 1:
        raise SystemExit("Unexpected libbf source")
    libbf.write_bytes(data.replace(old, b"int value;\n    int status = bf_get_int32(&value, a, flags);\n    *pres = value;\n    return status;"))
    # bf_runtime.c supplies an allocator before Giac's global constructors run.
    global_cc = SRC / "global.cc"
    data = global_cc.read_bytes()
    assert data.count(b"void * bf_ctx_ptr=0;") == 1
    data = data.replace(b"void * bf_ctx_ptr=0;", b"/* supplied by bf_runtime.c */")
    # Single-session build, no Giac worker threads or system CPU enumeration.
    for original in (b"int threads=sysconf (_SC_NPROCESSORS_ONLN);",
                     b'int threads=atoi(getenv("NUMBER_OF_PROCESSORS"));'):
        assert data.count(original) == 1
        data = data.replace(original, b"int threads=1;")
    global_cc.write_bytes(data)
    giac_memory.patch_giac(SRC)
    # simplify(1, d) normally returns before sign normalization. Fraction
    # division relies on a positive denominator for exact equality.
    giac_memory.patch(SRC / "gen.cc", [(
        b"    if (is_one(n))\n      return n;\n    if ((n.type==_POLY) && (d.type==_POLY)){",
        b"""    if (is_one(n)){
      if ((n.type==_INT_ || n.type==_ZINT) &&
          (d.type==_INT_ || d.type==_ZINT) && !is_positive(d,context0)){
        // Widen before negating a machine integer.
        d=d.type==_INT_ ? gen(-static_cast<longlong>(d.val)) : -d;
        n=minus_one;
      }
      return n;
    }
    if ((n.type==_POLY) && (d.type==_POLY)){"""
    ), (
        # Preserve the signed 32-bit interpretation of base-prefixed literals.
        # The wide constructor stores INT_MIN as a big integer, safe to negate.
        b"return gen ( int(ll));", b"return gen(static_cast<longlong>(int(ll)));"
    )])
    # Report the original input (owned by the caller throughout yyparse).
    lexer = SRC / "input_lexer.ll"
    data = lexer.read_bytes()
    assert data.count(b"currently_scanned(contextptr)=lexer_string.c_str();") == 1
    lexer.write_bytes(data.replace(b"currently_scanned(contextptr)=lexer_string.c_str();",
                                   b"currently_scanned(contextptr)=s_orig.c_str();"))


def generate_parser():
    archive = ROOT / ".deps" / GENERATOR
    if not archive.is_file():
        url = "https://github.com/lexxmark/winflexbison/releases/download/v2.5.25/"
        subprocess.run(["curl.exe", "-fL", "--retry", "2", url + GENERATOR, "-o", archive], check=True)
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != GENERATOR_SHA256:
            raise SystemExit(f"SHA-256 mismatch: {archive}")
    tools = ROOT / ".deps" / "winflex"
    with zipfile.ZipFile(archive) as package:
        package.extractall(tools)
    # Modern Bison needs the scanner argument in both public signatures.
    grammar = SRC / "input_parser.yy"
    data = grammar.read_bytes()
    param = b"%parse-param {void * scanner}"
    desktop_stack = b"#define YYINITDEPTH 4000\n#define YYMAXDEPTH 20000"
    if data.count(param) != 1 or data.count(desktop_stack) != 1:
        raise SystemExit("Unexpected Giac grammar")
    data = data.replace(param, param + b"\n%lex-param {void * scanner}")
    # Bound the two local parser arrays. Avoid relocating live giac::gen values.
    grammar.write_bytes(data.replace(desktop_stack, b"#define YYINITDEPTH 200\n#define YYMAXDEPTH 200"))
    subprocess.run([tools / "win_bison.exe", "-p", "giac_yy", "--defines=input_parser.h",
                    "-o", "input_parser.cc", "input_parser.yy"], cwd=SRC, check=True)
    subprocess.run([tools / "win_flex.exe", "input_lexer.ll"], cwd=SRC, check=True)
    giac_memory.patch_flex(SRC)


def main():
    compiler = compiler_path()
    tools = compiler.parent
    prepare()
    generate_parser()
    sources = [ROOT / "core/giac_session.cpp", SRC / "libbf.c", SRC / "derive.cc",
               SRC / "sym2poly.cc", SRC / "input_parser.cc", SRC / "input_lexer.cc", SRC / "gen.cc"]
    objects = []
    for source in sources:
        flags = ["-march=rv32imafc_zicsr_zifencei_xesppie", "-mabi=ilp32f", "-Os", "-fmax-errors=3"]
        cc = compiler
        if source.suffix == ".c":
            cc = tools / "riscv32-esp-elf-gcc.exe"
        else:
            flags += ["-std=gnu++17", "-fno-strict-aliasing"]
            if source.name == "giac_session.cpp":
                flags += ["-isystem", SRC]
            if source.parent == SRC:
                flags += ["-DHAVE_CONFIG_H", "-DIN_GIAC", "-DGIAC_GENERIC_CONSTANTS"]
            if source.name == "input_parser.cc":
                flags.append("-fstack-usage")
        print("Compiling", source.name, flush=True)
        obj = BUILD / (source.stem + ".o")
        subprocess.run([cc, *flags, "-c", source, "-o", obj], check=True)
        objects.append(obj)
    merged = BUILD / "giac-probe.o"
    subprocess.run([tools / "riscv32-esp-elf-ld.exe", "-r", *objects, "-o", merged], check=True)
    symbols = subprocess.check_output([tools / "riscv32-esp-elf-nm.exe", "-gC", merged], text=True)
    definitions = {line.split(" T ", 1)[1] for line in symbols.splitlines() if " T " in line}
    for name in ["caseval", "giac::giac_yyparse(void*)", "giac_yylex(giac::gen*, void*)"]:
        if name not in definitions:
            raise SystemExit(f"Missing compiled entry point: {name}")
    (BUILD / "symbols.txt").write_text(symbols, encoding="utf-8")
    stack = (BUILD / "input_parser.su").read_text().splitlines()
    record = next(line for line in stack if "int giac::giac_yyparse(void*)" in line)
    print("GCC parser stack usage:", record)
    print("PASS ESP32-P4 partial link (caseval, parser, lexer defined; no firmware)")


if __name__ == "__main__":
    main()
