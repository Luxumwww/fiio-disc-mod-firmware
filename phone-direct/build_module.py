from pathlib import Path
import subprocess
import zipfile

HERE = Path(__file__).resolve().parent
MODULE = HERE / 'kernelsu'
OUT = HERE / 'build'
OUT.mkdir(exist_ok=True)
subprocess.run([__import__('sys').executable, str(HERE / 'build_capture.py')], check=True)
subprocess.run([__import__('sys').executable, str(HERE / 'build_media.py')], check=True)
CC = Path(r'D:\Android\android-ndk-r27c\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android28-clang.cmd')
subprocess.run([str(CC), '-O2', '-Wall', '-Wextra', '-Werror', '-pthread', str(MODULE / 'audio_server.c'), '-o', str(OUT / 'audio-server-android')], check=True)
(MODULE / 'audio-server').write_bytes((OUT / 'audio-server-android').read_bytes())
(MODULE / 'dwp2-phone').write_bytes((OUT / 'dwp2-phone-arm64').read_bytes())
for name in ('ctl.sh', 'service.sh', 'uninstall.sh', 'customize.sh', 'hotinstall.sh', 'module.prop'):
    data = (MODULE / name).read_bytes()
    if data.startswith(b'\xef\xbb\xbf') or b'\r' in data:
        raise RuntimeError(f'{name} must be UTF-8 without BOM and LF-only')
subprocess.run([str(CC), '-O2', '-Wall', '-Wextra', '-Werror', '-pthread', str(HERE/'tap/tap-source.c'), '-o', str(MODULE/'tap-source')], check=True)
subprocess.run([str(CC), '-O2', '-Wall', '-Wextra', '-Werror', str(MODULE/'pair_watch.c'), '-o', str(MODULE/'pair-watch')], check=True)
(MODULE/'tap-agent.js').write_bytes((HERE/'tap/tap-agent.js').read_bytes())
if not (MODULE/'frida-inject').is_file():raise RuntimeError('Missing pinned Android arm64 frida-inject runtime')
version = next(line.split('=', 1)[1].strip().removeprefix('v') for line in (MODULE/'module.prop').read_text(encoding='utf-8').splitlines() if line.startswith('version='))
package = OUT / f'DISC-Direct-KernelSU-{version}.zip'
with zipfile.ZipFile(package, 'w', zipfile.ZIP_DEFLATED) as z:
    for path in sorted(MODULE.rglob('*')):
        if path.is_file():
            z.write(path, path.relative_to(MODULE).as_posix())
print(package)
