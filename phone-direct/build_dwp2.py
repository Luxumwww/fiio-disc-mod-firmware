"""构建 DWP2 的播放器端解码器（MIPS）和手机端发送器（Android arm64）。

用法（Windows PowerShell）：
    python firmware_dev/features/direct-wireless/build_dwp2.py

依赖：
  - WSL 发行版 LDAC-WSL 内的 clang（Alpine clang，用 lld 链接 MIPS 目标）
  - D:\\Android\\android-ndk-r27c（arm64 Android 目标）
"""
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
DWP2 = HERE / "dwp2"
OUT = HERE / "build"
OUT.mkdir(exist_ok=True)

WSL_DISTRO = "LDAC-WSL"
NDK_BIN = Path(r"D:\Android\android-ndk-r27c\toolchains\llvm\prebuilt\windows-x86_64\bin")
ANDROID_CC = NDK_BIN / "aarch64-linux-android21-clang.cmd"

MIPS_SYSROOT_INC = "/root/disc-accel-research-20261006/toolchain/mips-linux-gnu/libc/usr/include"
MIPS_BASE_LIB = "/root/disc-official-component-base-20261004-r1/base/lib"

CORE = ["dwp2_protocol.c", "dwp2_stream.c"]


def wsl_path(p: Path) -> str:
    drive = p.drive.rstrip(":").lower()
    rest = str(p)[len(p.drive):].replace("\\", "/")
    return f"/mnt/{drive}{rest}"


def build_dwp2d() -> Path:
    out = OUT / "dwp2d-mips"
    srcs = ["dwp2d.c", *CORE]
    flags = [
        "--target=mipsel-linux-gnu",
        "-march=mips32r2", "-mabi=32", "-mhard-float", "-mfp64", "-mnan=2008",
        "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-misleading-indentation",
        "-fno-builtin", "-mno-abicalls", "-fno-pic", "-G0", "-no-pie", "-nostdlib",
        "-fuse-ld=lld", "-isystem", MIPS_SYSROOT_INC, "-L" + MIPS_BASE_LIB,
    ]
    link = ("-Wl,-e,_start,-dynamic-linker,/lib/ld-linux-mipsn8.so.1,"
            "-l:libc.so.6,-l:libgcc_s.so.1,--no-undefined,-z,noexecstack")
    cmd = " && ".join([
        f"cd '{wsl_path(DWP2)}'",
        "clang " + " ".join(flags + srcs) + f" {link} -o '{wsl_path(out)}'",
        f"chmod +x '{wsl_path(out)}'",
    ])
    subprocess.run(["wsl", "-d", WSL_DISTRO, "--", "sh", "-lc", cmd], check=True)
    return out


def build_phone() -> Path:
    out = OUT / "dwp2-phone-arm64"
    srcs = ["dwp2_phone.c", *CORE]
    cmd = [str(ANDROID_CC), "-O2", "-Wall", "-Wextra", "-Werror",
           "-fno-exceptions", "-fno-rtti", *srcs, "-o", str(out)]
    subprocess.run(cmd, cwd=DWP2, check=True)
    return out


if __name__ == "__main__":
    for path in (build_dwp2d(), build_phone()):
        print(f"{path}  {path.stat().st_size} bytes")
