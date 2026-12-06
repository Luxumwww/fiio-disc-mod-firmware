"""Package the Android per-peer Wi-Fi Direct approver and current sender."""
import os
from pathlib import Path
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

here = Path(__file__).resolve().parent
previous = here.parent / "0.6.11/build/DISC-Direct-KernelSU-0.6.11.zip"
source = here / "source/kernelsu"
release = here / "build/DISC-Direct-KernelSU-0.6.12.zip"
release.parent.mkdir(exist_ok=True)

java = Path(os.environ["JAVA_HOME"]) / "bin"
sdk = Path(os.environ["ANDROID_HOME"])
android = sdk / "platforms/android-36/android.jar"
classes = release.parent / "approver-classes"
dex = release.parent / "approver-dex"
classes.mkdir(exist_ok=True)
dex.mkdir(exist_ok=True)
subprocess.run([
    str(java / "javac.exe"), "--release", "8", "-encoding", "UTF-8", "-classpath", str(android),
    "-d", str(classes), str(here / "source/pairing/com/disc/pairing/PairApprover.java"),
], check=True)
code = release.parent / "approver-classes.jar"
with ZipFile(code, "w") as archive:
    for path in classes.rglob("*.class"):
        archive.write(path, path.relative_to(classes).as_posix())
subprocess.run([
    str(sdk / "build-tools/36.0.0/d8.bat"), "--lib", str(android), "--min-api", "31",
    "--output", str(dex), str(code),
], check=True)
approver = release.parent / "pair-approver.jar"
with ZipFile(approver, "w") as archive:
    archive.write(dex / "classes.dex", "classes.dex")

with ZipFile(previous) as original, ZipFile(release, "w") as output:
    for entry in original.infolist():
        data = original.read(entry)
        if entry.filename in {"ctl.sh", "module.prop", "uninstall.sh"}:
            data = (source / entry.filename).read_text(encoding="utf-8").encode("utf-8")
        output.writestr(entry, data)

    entry = ZipInfo("pair-approver.jar")
    entry.create_system = 3
    entry.external_attr = 0o100644 << 16
    entry.compress_type = ZIP_DEFLATED
    output.writestr(entry, approver.read_bytes())

with ZipFile(release) as archive:
    if archive.testzip() is not None:
        raise RuntimeError("Corrupt KernelSU module archive")
print(release)
