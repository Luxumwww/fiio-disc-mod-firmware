#!/usr/bin/env python3
"""Manual SDK build for DISC Direct. No Gradle, AndroidX, ADB, or install step."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import zipfile

APP = Path(__file__).resolve().parent
BUILD = APP / "build"
CLASSES = BUILD / "classes"
DEX = BUILD / "dex"
GENERATED = BUILD / "generated"
SDK_VALUE = os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
SDK = Path(SDK_VALUE) if SDK_VALUE else None
BUILD_TOOLS_VERSION = os.environ.get("DISC_BUILD_TOOLS", "36.0.0")
COMPILE_SDK = os.environ.get("DISC_COMPILE_SDK", "36")


def fail(message):
    raise SystemExit("构建失败：" + message)


def tool_directory(env_name, executable):
    configured = os.environ.get(env_name)
    if configured:
        candidate = Path(configured)
        if candidate.is_file():
            return candidate.parent
        if candidate.is_dir():
            executable_name = executable + (".exe" if os.name == "nt" else "")
            if (candidate / "bin" / executable_name).is_file():
                return candidate / "bin"
            if (candidate / executable_name).is_file():
                return candidate
    found = shutil.which(executable)
    return Path(found).parent if found else None


if SDK is None or not SDK.is_dir():
    fail("请设置 ANDROID_HOME 或 ANDROID_SDK_ROOT")
ANDROID_JAR = SDK / "platforms" / ("android-" + COMPILE_SDK) / "android.jar"
BUILD_TOOLS = SDK / "build-tools" / BUILD_TOOLS_VERSION
if not ANDROID_JAR.is_file():
    fail("缺少 " + str(ANDROID_JAR))
if not BUILD_TOOLS.is_dir():
    fail("缺少 " + str(BUILD_TOOLS))

JAVA_BIN = tool_directory("JAVA_HOME", "javac")
if JAVA_BIN is None:
    fail("找不到 JDK/javac")

EXE = ".exe" if os.name == "nt" else ""
BAT = ".bat" if os.name == "nt" else ""
JAVAC = JAVA_BIN / ("javac" + EXE)
KEYTOOL = JAVA_BIN / ("keytool" + EXE)
AAPT2 = BUILD_TOOLS / ("aapt2" + EXE)
D8 = BUILD_TOOLS / ("d8" + BAT)
ZIPALIGN = BUILD_TOOLS / ("zipalign" + EXE)
APKSIGNER = BUILD_TOOLS / ("apksigner" + BAT)
for required in (JAVAC, KEYTOOL, AAPT2, D8, ZIPALIGN, APKSIGNER):
    if not required.is_file():
        fail("缺少构建工具 " + str(required))

ENV = dict(os.environ)
ENV["JAVA_HOME"] = str(JAVA_BIN.parent) if JAVA_BIN.name.lower() == "bin" else str(JAVA_BIN)
ENV["PATH"] = str(JAVA_BIN) + os.pathsep + ENV.get("PATH", "")


def native_path(value):
    """aapt2 on Windows may reject non-ASCII directories; use existing 8.3 names."""
    text = str(value)
    if os.name != "nt":
        return text
    import ctypes
    buffer = ctypes.create_unicode_buffer(32768)
    length = ctypes.windll.kernel32.GetShortPathNameW(text, buffer, len(buffer))
    if length > 0:
        result = buffer.value
        original_suffix = Path(value).suffix
        short_suffix = Path(result).suffix
        if original_suffix and short_suffix:
            # Some aapt2 input checks are extension-case-sensitive; 8.3 names are uppercase.
            result = result[:-len(short_suffix)] + original_suffix.lower()
        return result
    path = Path(value)
    if not path.exists() and path.parent.exists():
        return str(Path(native_path(path.parent)) / path.name)
    return text


def run(arguments):
    printable = " ".join('"' + str(item) + '"' if " " in str(item) else str(item) for item in arguments)
    print("+ " + printable, flush=True)
    tool_name = Path(arguments[0]).name.lower()
    short_paths = tool_name in ("aapt2", "aapt2.exe", "zipalign", "zipalign.exe")
    converted = [native_path(item) if short_paths and isinstance(item, Path) else str(item)
                 for item in arguments]
    subprocess.run(converted, check=True, env=ENV,
                   cwd=native_path(APP) if short_paths else str(APP))


# Every generated artifact stays below this app directory.
for path in (CLASSES, DEX, GENERATED):
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True)
BUILD.mkdir(exist_ok=True)

COMPILED_RES = BUILD / "compiled-res.zip"
UNSIGNED = BUILD / "unsigned.apk"
ALIGNED = BUILD / "aligned.apk"
APK = BUILD / "DISC-direct-0.6.4.apk"
CLASSES_JAR = BUILD / "classes.jar"
for artifact in (COMPILED_RES, UNSIGNED, ALIGNED, APK, CLASSES_JAR):
    if artifact.exists():
        artifact.unlink()

sources = sorted((APP / "src").glob("**/*.java"))
if not sources:
    fail("src 下没有 Java 源文件")

run([AAPT2, "compile", "--dir", APP / "res", "-o", COMPILED_RES])
run([
    AAPT2, "link", "-I", ANDROID_JAR,
    "--manifest", APP / "AndroidManifest.xml",
    "--java", GENERATED,
    "--min-sdk-version", "26", "--target-sdk-version", "36",
    "-o", UNSIGNED, COMPILED_RES,
])

run([
    JAVAC, "-encoding", "UTF-8", "--release", "8",
    "-classpath", ANDROID_JAR, "-d", CLASSES,
    *sources, *sorted(GENERATED.glob("**/*.java")),
])
class_files = sorted(CLASSES.glob("**/*.class"))
with zipfile.ZipFile(CLASSES_JAR, "w", compression=zipfile.ZIP_DEFLATED) as archive:
    for class_file in class_files:
        archive.write(class_file, class_file.relative_to(CLASSES).as_posix())
run([D8, "--lib", ANDROID_JAR, "--min-api", "26", "--output", DEX, CLASSES_JAR])
with zipfile.ZipFile(UNSIGNED, "a", compression=zipfile.ZIP_STORED) as archive:
    archive.write(DEX / "classes.dex", "classes.dex")
run([ZIPALIGN, "-f", "4", UNSIGNED, ALIGNED])

# Reuse the existing development key read-only when available; otherwise keep a local key here.
REFERENCE_KEY = APP.parents[3] / "features" / "mobile-remote" / "android" / "disc-development.jks"
if REFERENCE_KEY.is_file():
    KEYSTORE = REFERENCE_KEY
    ALIAS = "disc"
    PASSWORD = "disc-development"
else:
    KEYSTORE = APP / "signing" / "disc-direct-development.jks"
    ALIAS = "disc-direct"
    PASSWORD = "disc-direct-development"
    if not KEYSTORE.exists():
        KEYSTORE.parent.mkdir(parents=True, exist_ok=True)
        run([
            KEYTOOL, "-genkeypair", "-keystore", KEYSTORE,
            "-storepass", PASSWORD, "-keypass", PASSWORD,
            "-alias", ALIAS, "-dname", "CN=DISC Direct Development",
            "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
        ])

run([
    APKSIGNER, "sign", "--ks", KEYSTORE, "--ks-key-alias", ALIAS,
    "--ks-pass", "pass:" + PASSWORD, "--key-pass", "pass:" + PASSWORD,
    "--out", APK, ALIGNED,
])
run([APKSIGNER, "verify", "--verbose", APK])
run([AAPT2, "dump", "badging", APK])
print("\n构建完成（未执行 ADB/安装）：" + str(APK), flush=True)
