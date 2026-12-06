#!/sh
work=/tmp/disc-fm-arc
stock=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
fmver=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.0077.0393.hcd
tty=/dev/ttyS0
loader=/usr/bin/brcm_patchram_plus

kill_loader() {
    for p in $(pidof brcm_patchram_plus 2>/dev/null || :); do kill "$p" 2>/dev/null || :; done
    n=0; while [ -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 30 ]; do usleep 100000; n=$((n+1)); done
}
load_fw() {
    kill_loader
    [ ! -e /sys/class/bluetooth/hci0 ] || { echo "FAIL hci0 present"; return 1; }
    rfkill block 0 || :; usleep 700000; rfkill unblock 0 || :; usleep 700000
    nohup setsid "$loader" -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 \
        --baudrate 3000000 --patchram "$1" "$tty" >"$work/loader.log" 2>&1 </dev/null &
    n=0; while [ ! -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 200 ]; do usleep 100000; n=$((n+1)); done
    [ -e /sys/class/bluetooth/hci0 ] || { echo "FAIL no hci0"; return 1; }
    hciconfig hci0 up >"$work/up.log" 2>&1 || :
    echo "FW_UP $(basename "$1")"
}
fm() { hcitool -i hci0 cmd 3f 0015 "$@" 2>&1; }
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
last() { awk '/Event:/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
uipc() { hcitool -i hci0 cmd 3f 008b "$@" 2>&1; }

load_fw "$fmver" || exit 1
fmq 00 00 03; fmq 01 00 06; fmq f8 00 2c 00; fmq 05 00 7c 00
off=$((106100-64000)); lo=$(printf '%02x' $((off&255))); hi=$(printf '%02x' $((off>>8)))
fmq 0a 00 "$lo" "$hi"; fmq 09 00 01
usleep 500000
echo "RSSI $(fm 0f 01 01 | last)"
echo "SNR  $(fm df 01 01 | last)"

LOG="$work/uipc.log"
rm -f "$LOG"
btmon -i hci0 >"$LOG" 2>&1 &
BP=$!
sleep 1

for i in 1 2 3; do
  for m in 1 2 3 4 5; do
    mark=$(wc -l < "$LOG")
    uipc 05 90 17 00 04 0$i 0$m f3 00 >/dev/null 2>&1
    sleep 1.2
    seg=$(tail -n +$((mark+1)) "$LOG" 2>/dev/null)
    v=$(printf '%s' "$seg" | grep -c 'HCI Event: Vendor' 2>/dev/null || true)
    big=$(printf '%s' "$seg" | grep -c 'HCI Event.* plen [1-9][0-9]' 2>/dev/null || true)
    echo "if=$i mode=$m vendor=$v bigevt=$big"
  done
done

sleep 1
kill $BP 2>/dev/null
sleep 0.5
echo "=== 总事件 ==="
echo "vendor_total=$(grep -c 'HCI Event: Vendor' "$LOG" 2>/dev/null || echo 0)"
echo "rx=$(hciconfig hci0 | grep 'RX bytes')"

echo "=== 恢复原厂 ==="
load_fw "$stock" || exit 1
echo UIPC_EVT_DONE
