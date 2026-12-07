"""Build and test from the repository root without changing global PATH."""
import argparse
import os
from pathlib import Path
import shutil
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
CORE = "arduino:mbed_giga@4.6.0"
BOARD = "arduino:mbed_giga:giga:target_core=cm7,split=100_0"
ETHERNET = "Ethernet@2.0.2"


def find(name, candidates):
    path = shutil.which(name)
    if path:
        return Path(path)
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise SystemExit(f"Cannot find {name}. See README.md for prerequisites.")


def run(*args, env=None):
    subprocess.run(list(map(str, args)), cwd=ROOT, env=env, check=True)


def native():
    xilinx = Path("C:/Xilinx/2025.1/tps")
    bin_dir = xilinx / "mingw/10.0.0/win64.o/nt/bin"
    cmake = find("cmake", [xilinx / "win64/cmake-3.24.2/bin/cmake.exe"])
    env = dict(os.environ)
    generator = []
    if os.name == "nt" and bin_dir.is_dir():
        env["PATH"] = str(bin_dir) + os.pathsep + env["PATH"]
        generator = ["-G", "Ninja", f"-DCMAKE_C_COMPILER={bin_dir.as_posix()}/gcc.exe",
                     f"-DCMAKE_CXX_COMPILER={bin_dir.as_posix()}/g++.exe"]
    work = BUILD / "native-cmake"
    run(cmake, "-S", ROOT, "-B", work, "-DCMAKE_BUILD_TYPE=Release", *generator, env=env)
    run(cmake, "--build", work, "--config", "Release", "--parallel", "4", env=env)
    ctest = cmake.with_name("ctest" + cmake.suffix)
    run(ctest, "--test-dir", work, "-C", "Release", "--output-on-failure", env=env)
    run(sys.executable, "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py", env=env)


def stage_giga():
    # Arduino's sketch preprocessing must see project headers inside the sketch.
    # Stage copies only; the shared source files remain authoritative.
    stage = BUILD / "sketches" / "giga"
    stage.mkdir(parents=True, exist_ok=True)
    files = ["firmware/giga/giga.ino", "firmware/giga/config.h",
             "firmware/core/scheduler.h", "firmware/spi/compact_spi.h",
             "firmware/network/outbox.h", "common/protocol.h", "common/frame.h"]
    for name in files:
        source = ROOT / name
        text = source.read_text(encoding="utf-8")
        text = re.sub(r'(#include\s+")((?:firmware|common)/[^"\n]+)(")',
                      lambda m: m[1] + Path(m[2]).name + m[3], text)
        (stage / source.name).write_text(text, encoding="utf-8")
    return stage


def arduino(args):
    prog = Path(os.environ.get("ProgramFiles", "C:/Program Files"))
    local = Path(os.environ.get("LOCALAPPDATA", ".")) / "Programs"
    suffix = Path("Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe")
    cli = find("arduino-cli", [prog / suffix, local / suffix])
    if args.command == "setup":
        run(cli, "core", "update-index")
        run(cli, "core", "install", CORE)
        run(cli, "lib", "install", ETHERNET)
        run(cli, "board", "listall", "GIGA")
        return
    flags = []
    libs = []
    if args.command == "emulator":
        sketch = BUILD / "sketches/spi_source"
        sketch.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / "emulator/spi_source/spi_source.ino", sketch / "spi_source.ino")
        shutil.copyfile(ROOT / "common/frame.h", sketch / "frame.h")
    else:
        sketch = stage_giga()
        flags += [f"-DOBC_USB={int(args.profile == 'usb')}", f"-DOBC_BOARDS={args.boards}",
                  f"-DOBC_CHANNELS={args.channels}", f"-DOBC_SPI_HZ={args.hz}",
                  f"-DOBC_PREPARE_US={args.prepare_us}"]
        if args.profile == "ethernet":
            # Explicit library selection avoids the core's different Ethernet PHY API.
            default = Path.home() / ("Documents/Arduino" if os.name == "nt" else "Arduino") / "libraries/Ethernet"
            library = Path(os.environ.get("OBC_ETHERNET_LIB", default))
            properties = library / "library.properties"
            if not properties.is_file() or "version=2.0.2" not in properties.read_text().splitlines():
                raise SystemExit("Set OBC_ETHERNET_LIB to the installed Arduino Ethernet 2.0.2 library.")
            libs = ["--library", library]
    target = args.command if args.command == "emulator" else f"{args.profile}-{args.boards}-{args.channels}"
    run(cli, "compile", "--fqbn", BOARD, "--jobs", "4", "--warnings", "all",
        "--build-path", BUILD / "arduino" / target, *libs, "--build-property",
        "compiler.cpp.extra_flags=" + " ".join(flags), sketch)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("command", choices=["native", "setup", "arduino", "emulator"])
    p.add_argument("--profile", choices=["ethernet", "usb"], default="ethernet")
    p.add_argument("--boards", choices=[1, 2, 4], type=int, default=1)
    p.add_argument("--channels", choices=[1, 2, 3, 4], type=int, default=1)
    p.add_argument("--hz", type=int, default=1000000)
    p.add_argument("--prepare-us", type=int, default=100)
    a = p.parse_args()
    if not 0 < a.hz <= 20000000 or not 0 <= a.prepare_us <= 65535:
        p.error("SPI settings out of range")
    if a.command == "native":
        native()
    else:
        arduino(a)
