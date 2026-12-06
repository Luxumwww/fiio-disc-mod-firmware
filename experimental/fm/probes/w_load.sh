#!/sh
fw=${1:?firmware hcd path}
work=/tmp/disc-fm-arc
loader=/usr/bin/brcm_patchram_plus
pkill -f hcitool 2>/dev/null || :
for p in $(pidof brcm_patchram_plus 2>/dev/null); do kill -9 "$p" 2>/dev/null || :; done
n=0
while [ -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 40 ]; do usleep 100000; n=$((n+1)); done
sleep 1
rfkill block 0 || :
usleep 800000
rfkill unblock 0 || :
usleep 800000
nohup setsid "$loader" -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 \
  --baudrate 3000000 --patchram "$fw" /dev/ttyS0 >"$work/loader.log" 2>&1 </dev/null &
n=0
while [ ! -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 200 ]; do usleep 100000; n=$((n+1)); done
if [ -e /sys/class/bluetooth/hci0 ]; then
  hciconfig hci0 up >/dev/null 2>&1 || :
  echo "UP $(hciconfig hci0 | grep -o 'UP RUNNING')"
  echo "OK $fw"
else
  echo "FAIL no hci0"
  tail -6 "$work/loader.log"
fi
