from pathlib import Path
import sys,subprocess,time,json,hashlib
p=Path(__file__).resolve().parent;features=p.parents[1];bt=features/'bluetooth-meter';sys.path.insert(0,str(features/'component-runtime'));import manager as m
# Permit the exact already-archived preceding UI, keeping unknown UI rejection.
prior=Path.cwd()/'DISC-模块/蓝牙左右声道电平条/1.3.16/TF卡安装包/DISC_MODULES/disc-bt-meter/1.3.16/bridge/disc-settings.so'
digest=hashlib.sha256(prior.read_bytes()).hexdigest();f=bt/'module-source/bootstrap.sh';s=f.read_text(encoding='utf-8')
if digest not in s:s=s.replace('|"$expected_menu")','|'+digest+'|"$expected_menu")');f.write_text(s,encoding='utf-8',newline='\n')
for directory in (p,bt):subprocess.run([sys.executable,str(directory/'package_module.py')],check=True)
out=p/'reports'/('install-'+time.strftime('%Y%m%d-%H%M%S'));out.mkdir()
before=m.shell('cat /proc/sys/kernel/random/boot_id; pidof mq_ui mq_player; cat /usr/data/disc-settings/VERSION; cat /tmp/disc-runtime/xy.state; cat /tmp/disc-runtime/hwaccel.state; true');(out/'before.txt').write_text(before,encoding='utf-8')
print(m.component('disable','disc-audio-xy'),flush=True)
# Preserve only unreferenced third releases; current/previous are checked first.
for id,current,previous,old in (('disc-bt-meter','1.3.16','1.3.15','1.3.14'),('disc-audio-xy','1.0.2','1.0.1','1.0.0')):
 print(m.shell(f'''set -eu
root=/usr/data/disc-runtime/components/{id}
test "$(readlink "$root/current")" = releases/{current}
test "$(readlink "$root/previous")" = releases/{previous}
test ! -e /usr/data/disc-runtime/retired/{id}-{old}
cd "$root/releases/{old}"
sha256sum -c SHA256SUMS >/dev/null
mv "$root/releases/{old}" /usr/data/disc-runtime/retired/{id}-{old}
cd /usr/data/disc-runtime/retired/{id}-{old}
sha256sum -c SHA256SUMS >/dev/null
echo '{id} unreferenced {old} preserved' '''),flush=True)
print(m.install(p/'packages/disc-audio-xy-1.0.3.disc.zip'),flush=True)
subprocess.run([sys.executable,str(bt/'install.py')],check=True)
print(m.component('enable','disc-audio-xy'),flush=True);time.sleep(3)
after=m.shell('cat /proc/sys/kernel/random/boot_id; pidof mq_ui mq_player; cat /tmp/disc-runtime/modules.list; cat /tmp/disc-runtime/hwaccel.state; cat /tmp/disc-runtime/xy.state; true');(out/'after.txt').write_text(after,encoding='utf-8');print(after,flush=True)
(out/'record.json').write_text(json.dumps({'same_boot':before.splitlines()[0]==after.splitlines()[0],'before':before,'after':after,'new_daemon':False,'reason':'axis labels near rim; dense grid; linear common stereo scale fits round screen'},ensure_ascii=False,indent=2),encoding='utf-8')
