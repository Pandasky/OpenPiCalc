"""Configure and build only. Uses an exported IDF shell or the existing Windows 5.4.2 installation."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
from urllib.request import urlretrieve
from zipfile import ZipFile

project = Path(__file__).resolve().parent
root = project.parents[1]
build = root / "build/tab5"
if not (root / "build/core-p4/libgiac.a").is_file():
    raise SystemExit("Build the Giac library first: python ports/esp32p4/build_core.py p4")
deps = root / ".deps"
if not (deps / "M5GFX-0.3.1/CMakeLists.txt").is_file():
    deps.mkdir(exist_ok=True)
    archive = deps / "M5GFX-0.3.1.zip"
    if not archive.is_file():
        staging = archive.with_suffix(".download")
        urlretrieve("https://codeload.github.com/m5stack/M5GFX/zip/refs/tags/0.3.1", staging)
        staging.replace(archive)
    with archive.open("rb") as source:
        digest = hashlib.file_digest(source, "sha256").hexdigest()
    if digest != "6c6349970d13921aad044ec8fff6e96be5ebf29fb6fdfb141b087c6c56026807":
        raise SystemExit(f"Incorrect M5GFX source archive: {archive}")
    with ZipFile(archive) as source:
        source.extractall(deps)
patch_cmd = ["git", "apply", "--directory=.deps/M5GFX-0.3.1", "--whitespace=nowarn"]
patch = project / "m5gfx-dpi.patch"
if subprocess.run([*patch_cmd, "--reverse", "--check", patch], cwd=root,
                  stderr=subprocess.DEVNULL).returncode:
    subprocess.run([*patch_cmd, patch], cwd=root, check=True)
env = os.environ.copy()
env.setdefault("IDF_PATH", "C:/esp/v5.4.2/esp-idf")
env.setdefault("IDF_TOOLS_PATH", "C:/Espressif/tools")
tools = Path(env["IDF_TOOLS_PATH"])
if not (tools / "cmake").is_dir():
    tools = tools / "tools"
env.setdefault("IDF_PYTHON_ENV_PATH", str(tools / "python/v5.4.2/venv"))
env.setdefault("ESP_ROM_ELF_DIR", str(tools / "esp-rom-elfs/20241011"))
env["IDF_COMPONENT_MANAGER"] = "0"
python = Path(env["IDF_PYTHON_ENV_PATH"]) / "Scripts/python.exe"
env["PATH"] += os.pathsep + os.pathsep.join(map(str, [
    tools / "riscv32-esp-elf/esp-14.2.0_20241119/riscv32-esp-elf/bin",
    tools / "ninja/1.12.1", tools / "cmake/3.30.2/bin", python.parent]))
cmake = shutil.which("cmake", path=env["PATH"])
if not cmake:
    raise SystemExit("Open the ESP-IDF v5.4.2 terminal; cmake was not found")
# Existing IDF build trees keep the old zero-size exception pool even
# after sdkconfig.defaults changes. Migrate only that generated default.
config = build / "sdkconfig-m2"
if config.is_file():
    data = config.read_bytes()
    key = b"CONFIG_COMPILER_CXX_EXCEPTIONS_EMG_POOL_SIZE="
    if key+b"0" in data.splitlines():
        config.write_bytes(data.replace(key+b"0", key+b"1024"))
subprocess.run([cmake, "-S", project, "-B", build, "-G", "Ninja", "-DIDF_TARGET=esp32p4",
                f"-DPYTHON={python}", f"-DSDKCONFIG={config}"], env=env, check=True)
subprocess.run([cmake, "--build", build, "--parallel", "6"], env=env, check=True)
