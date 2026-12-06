from pathlib import Path
import sys,subprocess
h=Path(__file__).resolve().parent
sys.path.insert(0,str(h.parent/'component-runtime'));import manager as m
subprocess.run([sys.executable,str(h/'package.py')],check=True)
print(m.shell('test "$(readlink /usr/data/disc-runtime/components/disc-bt-cover/current)" = releases/1.0.4 && test "$(readlink /usr/data/disc-runtime/components/disc-bt-cover/previous)" = releases/1.0.3 && mv /usr/data/disc-runtime/components/disc-bt-cover/releases/1.0.2 /usr/data/disc-runtime/archive/disc-bt-cover-102'))
print(m.install(h/'build/DISC-Bluetooth-Cover-1.0.5.disc.zip'))
# Apply through the normal native UI/PLAYER startup, not a stand-alone
# Bluetooth daemon replacement that can strand the player's old audio path.
print(m.shell('p=$(pidof mq_ui); case "$p" in ""|*[!0-9]*) exit 1;; esac; test "$(readlink /proc/$p/exe)" = /usr/bin/mq_ui && kill -TERM "$p"'))
