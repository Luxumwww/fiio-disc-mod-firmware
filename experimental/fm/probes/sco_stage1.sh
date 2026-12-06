#!/sh
set -u
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
rd() { hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
sep() { echo "---- $* ----"; sleep 0.4; }

sep "baseline (no SCO)"
echo "4d=$(rd)"

sep "SCO loopback on (0xFC24 01)"
hcitool -i hci0 cmd 3f 0024 01 >/dev/null 2>&1
sleep 0.6
echo "4d=$(rd)"

sep "try write 0x80 while loopback active"
fmq 4d 00 80
sleep 0.8
echo "4d=$(rd)"
echo "4d=$(rd)"

sep "try write 0xC0 while loopback active"
fmq 4d 00 c0
sleep 0.8
echo "4d=$(rd)"

sep "loopback off"
hcitool -i hci0 cmd 3f 0024 00 >/dev/null 2>&1
sleep 0.6
fmq 4d 00 40
echo "4d=$(rd)"
echo "fm still ok: rssi=$(hcitool -i hci0 cmd 3f 0015 0f 01 01 2>&1 | tail -1)"
echo STAGE1_DONE
