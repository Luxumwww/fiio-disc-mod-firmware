from pathlib import Path
import sys,subprocess,json,time
p=Path(__file__).resolve().parent;features=p.parents[1];bt=features/'bluetooth-meter';hw=features/'hardware-accel/runtime-provider';sys.path.insert(0,str(features/'component-runtime'));import manager as m
for directory in (hw,p,bt):subprocess.run([sys.executable,str(directory/'package_module.py')],check=True)
out=p/'reports'/('install-'+time.strftime('%Y%m%d-%H%M%S'));out.mkdir()
before=m.shell('cat /proc/sys/kernel/random/boot_id; pidof mq_ui mq_player; cat /usr/data/disc-settings/VERSION; readlink /usr/data/disc-runtime/components/disc-bt-meter/current; readlink /usr/data/disc-runtime/components/disc-bt-meter/previous; cat /tmp/disc-runtime/xy.state')
(out/'before.txt').write_text(before,encoding='utf-8')
print(m.component('disable','disc-audio-xy'),flush=True);print(m.component('disable','disc-hwaccel'),flush=True)
print(m.install(hw/'packages/disc-hwaccel-1.0.1.disc.zip'),flush=True);print(m.install(p/'packages/disc-audio-xy-1.0.2.disc.zip'),flush=True)
print(m.shell("""set -eu
root=/usr/data/disc-runtime/components/disc-bt-meter
test "$(readlink "$root/current")" = releases/1.3.15
test "$(readlink "$root/previous")" = releases/1.3.14
test ! -e /usr/data/disc-runtime/retired/disc-bt-meter-1.3.13
cd "$root/releases/1.3.13"
sha256sum -c SHA256SUMS >/dev/null
mv "$root/releases/1.3.13" /usr/data/disc-runtime/retired/disc-bt-meter-1.3.13
cd /usr/data/disc-runtime/retired/disc-bt-meter-1.3.13
sha256sum -c SHA256SUMS >/dev/null
echo 'unreferenced 1.3.13 preserved; current/previous unchanged'"""),flush=True)
subprocess.run([sys.executable,str(bt/'install.py')],check=True)
print(m.component('enable','disc-hwaccel'),flush=True);print(m.component('enable','disc-audio-xy'),flush=True);time.sleep(3)
after=m.shell('cat /tmp/disc-runtime/modules.list; cat /tmp/disc-runtime/hwaccel.state; cat /proc/sys/kernel/random/boot_id; pidof mq_ui mq_player; true')
(out/'after.txt').write_text(after,encoding='utf-8');print(after,flush=True)
(out/'record.json').write_text(json.dumps({'same_boot':before.splitlines()[0] in after,'before':before,'after':after,'new_daemon':False,'reason':'fullscreen request and driver-selected framebuffer address support'},ensure_ascii=False,indent=2),encoding='utf-8')
