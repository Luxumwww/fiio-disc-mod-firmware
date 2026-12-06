"""Build the DISC Direct monitor component in LDAC-WSL."""
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
VERSION = "1.0.1"
STOCK = Path("/root/disc-official-component-base-20261004-r1/base")
HEADERS = Path("/root/disc-accel-research-20261006/toolchain/mips-linux-gnu/libc/usr/include")
sys.path.insert(0, str(HERE.parents[1] / "component-runtime"))
from package import build

stage = HERE / "build/stage"
stage.mkdir(parents=True, exist_ok=True)
binary = stage / "direct-watch"
subprocess.run([
    "clang", "--target=mipsel-linux-gnu", "-march=mips32r2", "-mabi=32",
    "-mhard-float", "-mfp64", "-mnan=2008", "-O2", "-Wall", "-Wextra", "-Werror",
    "-fno-builtin", "-mno-abicalls", "-fno-pic", "-G0", "-no-pie", "-nostdlib",
    "-fuse-ld=lld", "-isystem", HEADERS, "-L" + str(STOCK / "lib"),
    "-L" + str(STOCK / "usr/lib"), HERE / "monitor.c",
    "-Wl,-e,_start,-dynamic-linker,/lib/ld-linux-mipsn8.so.1,"
    "-l:libpcap.so.1.9.1,-l:libc.so.6,-l:libgcc_s.so.1,--no-undefined,-z,noexecstack",
    "-o", binary,
], check=True)
destination = HERE / f"build/DISC-Direct-Monitor-{VERSION}.disc.zip"
build(stage, destination, "disc-direct-monitor", VERSION, binary.name, "service", bases=(257,))
print(destination)
