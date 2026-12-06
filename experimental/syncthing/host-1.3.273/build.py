"""Build the DISC player UI and Syncthing mode in LDAC-WSL."""
from pathlib import Path
import hashlib
import re
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
VERSION = "1.3.273"
UI_VERSION = "1.10.273"
PREVIOUS = HERE.parent / "1.3.272/build/stage"
FEATURES = HERE / "source/firmware_dev/features"
STAGE = HERE / "build/stage"
BASE = "/root/disc-official-component-base-20261004-r1/base/lib"
COMMON = [
    "clang", "--target=mipsel-linux-gnu", "-march=mips32r2", "-mabi=32",
    "-mhard-float", "-mfp64", "-mnan=2008", "-O2", "-Wall", "-Wextra", "-Werror",
    "-Wno-misleading-indentation", "-fno-builtin", "-nostdlib", "-fuse-ld=lld", "-L" + BASE,
]

shutil.copytree(PREVIOUS, STAGE, dirs_exist_ok=True)
shutil.copyfile(FEATURES / "sync-mode/sync-worker.sh", STAGE / "sync-worker.sh")
sync_binary = HERE.parents[2] / "features/sync-mode/build/syncthing-disc2"
with sync_binary.open("rb") as stream:
    binary_digest = hashlib.file_digest(stream, "sha256").hexdigest()
(STAGE / "sync-binary.sha256").write_text(binary_digest + "\n", encoding="ascii", newline="\n")
bootstrap = STAGE / "bootstrap.sh"
script = bootstrap.read_text(encoding="utf-8")
previous_ui = hashlib.sha256((PREVIOUS / "bridge/disc-settings.so").read_bytes()).hexdigest()
script = script.replace("/releases/1.3.272", f"/releases/{VERSION}").replace("1.10.272", UI_VERSION)
script = script.replace(".272-next", ".273-next").replace("UI_BRIDGE_272_READY", "UI_BRIDGE_273_READY")
script, changes = re.subn(r'(test "\$actual" = )[0-9a-f]{64}', rf"\g<1>{previous_ui}", script)
assert changes == 1
bootstrap.write_text(script, encoding="utf-8", newline="\n")
subprocess.run(COMMON + [
    "-fPIC", "-shared", f'-DDISC_DIRECT_RELEASE="{VERSION}"', str(FEATURES / "bluetooth-meter/meter.c"),
    "-Wl,-l:libm.so.6,-l:libc.so.6,--no-undefined,-z,noexecstack", "-o", str(STAGE / "libdisc-bt-meter.so"),
], check=True)
module = (STAGE / "libdisc-bt-meter.so").read_bytes()
fnv = 2166136261
for byte in module:
    fnv = ((fnv ^ byte) * 16777619) & 0xffffffff
settings = FEATURES / "settings-debug"
(settings / "bt_module_guard.h").write_text(f"#define BT_MODULE_SIZE {len(module)}u\n#define BT_MODULE_FNV {fnv}u\n", encoding="ascii")
subprocess.run(COMMON + [
    "-fPIC", "-shared", str(settings / "settings.c"),
    "-Wl,-l:libpthread.so.0,-l:libdl.so.2,-l:libm.so.6,-l:libc.so.6,--no-undefined,-z,noexecstack",
    "-o", str(STAGE / "bridge/disc-settings.so"),
], check=True)
sys.path.insert(0, str(HERE.parents[2] / "features/component-runtime"))
from package import build

artifact = HERE / f"build/DISC-{VERSION}.disc.zip"
build(STAGE, artifact, "disc-bt-meter", VERSION, "entry.sh", "service", bases=(257,), executable_paths=("dwp2d",))
print(artifact)
