#!/sh
work=/tmp/disc-fm-arc
mkdir -p /run/blue_bsa /tmp/bsa
rm -f "$work/bsa_snoop.log" "$work/bsa_out.log"
pkill -f brcm_patchram_plus 2>/dev/null || :
n=0
while [ -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 40 ]; do usleep 100000; n=$((n+1)); done
usleep 500000
cd /tmp/bsa || exit 1
setsid /usr/bin/bsa_server -all=0 -d /dev/ttyS0 \
  -p /lib/firmware/bt_bcm/BCM4343A1_001.002.009.0077.0393.hcd \
  -u /run/blue_bsa/ -b /tmp/bsa/bsa_snoop.log >"$work/bsa_out.log" 2>&1 &
pid=$!
echo "started pid=$pid"
sleep 12
echo "--- ps"
ps | grep bsa_server | grep -v grep
echo "--- socket dir"
ls -l /tmp/bsa 2>/dev/null
ls -l /run/blue_bsa 2>/dev/null
echo "--- log tail"
tail -12 "$work/bsa_out.log"
echo "--- snoop size"
ls -l /tmp/bsa/bsa_snoop.log 2>/dev/null
kill $pid 2>/dev/null || :
pkill -f bsa_server 2>/dev/null || :
sleep 1
echo BSA_RUN_DONE
