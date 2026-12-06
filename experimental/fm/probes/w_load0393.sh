#!/sh
work=/tmp/disc-fm-arc
fw=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.0077.0393.hcd
tty=/dev/ttyS0
loader=/usr/bin/brcm_patchram_plus

pkill -f 'hcitool' 2>/dev/null || :
for p in $(pidof brcm_patchram_plus 2>/dev/null); do kill "$p" 2>/dev/null || :; done
n=0
while [ -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 40 ]; do usleep 100000; n=$((n+1)); done
[ -e /sys/class/bluetooth/hci0 ] && { echo "FAIL still hci0"; exit 1; }
rfkill block 0 || :
usleep 700000
rfkill unblock 0 || :
usleep 700000
nohup setsid "$loader" -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 \
  --baudrate 3000000 --patchram "$fw" "$tty" >"$work/loader.log" 2>&1 </dev/null &
n=0
while [ ! -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 200 ]; do usleep 100000; n=$((n+1)); done
[ -e /sys/class/bluetooth/hci0 ] || { echo "FAIL no hci0"; tail -5 "$work/loader.log"; exit 1; }
hciconfig hci0 up >/dev/null 2>&1 || :
hciconfig hci0 noscan >/dev/null 2>&1 || :
echo "UP $(hciconfig hci0 | grep -o 'UP RUNNING')"
echo "FW 0393 loaded"
