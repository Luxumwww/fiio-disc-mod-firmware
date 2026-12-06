from pathlib import Path
import sys,subprocess,json,time
p=Path(__file__).resolve().parent;bt=p.parents[1]/'bluetooth-meter';sys.path.insert(0,str(p.parents[1]/'component-runtime'));import manager as m
subprocess.run([sys.executable,str(p/'package_module.py')],check=True);subprocess.run([sys.executable,str(bt/'package_module.py')],check=True)
out=p/'reports'/('install-'+time.strftime('%Y%m%d-%H%M%S'));out.mkdir()
before=m.shell('cat /proc/sys/kernel/random/boot_id; pidof mq_ui mq_player; cat /usr/data/disc-settings/VERSION; readlink /usr/data/disc-runtime/components/disc-bt-meter/current; readlink /usr/data/disc-runtime/components/disc-bt-meter/previous')
(out/'before.txt').write_text(before,encoding='utf-8')
print(m.install(p/'packages/disc-audio-xy-1.0.0.disc.zip'),flush=True);print(m.component('disable','disc-audio-xy'),flush=True)
print(m.shell("""set -eu
root=/usr/data/disc-runtime/components/disc-bt-meter
test "$(readlink "$root/current")" = releases/1.3.13
test "$(readlink "$root/previous")" = releases/1.3.12
test ! -e /usr/data/disc-runtime/retired/disc-bt-meter-1.3.11
cd "$root/releases/1.3.11"
sha256sum -c SHA256SUMS >/dev/null
mv "$root/releases/1.3.11" /usr/data/disc-runtime/retired/disc-bt-meter-1.3.11
cd /usr/data/disc-runtime/retired/disc-bt-meter-1.3.11
sha256sum -c SHA256SUMS >/dev/null
echo 'unreferenced 1.3.11 preserved; current/previous unchanged'"""),flush=True)
subprocess.run([sys.executable,str(bt/'install.py')],check=True)
print(m.component('enable','disc-audio-xy'),flush=True);time.sleep(3)
after=m.shell('cat /tmp/disc-runtime/modules.list; cat /tmp/disc-runtime/integrated-disc-audio-xy; cat /proc/sys/kernel/random/boot_id; pidof mq_ui mq_player; true')
(out/'after.txt').write_text(after,encoding='utf-8');print(after,flush=True)
(out/'record.json').write_text(json.dumps({'same_boot':before.splitlines()[0] in after,'before':before,'after':after,'new_daemon':False},ensure_ascii=False,indent=2),encoding='utf-8')
