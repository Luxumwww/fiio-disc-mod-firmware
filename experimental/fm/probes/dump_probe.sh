#!/sh
work=/tmp/disc-fm-arc
stock=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
fmver=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.0077.0393.hcd
tty=/dev/ttyS0
loader=/usr/bin/brcm_patchram_plus

kill_loader() {
    for p in $(pidof brcm_patchram_plus 2>/dev/null || :); do kill "$p" 2>/dev/null || :; done
    n=0
    while [ -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 30 ]; do usleep 100000; n=$((n+1)); done
}
load_fw() {
    kill_loader
    [ ! -e /sys/class/bluetooth/hci0 ] || { echo "FAIL hci0 present"; return 1; }
    rfkill block 0 || :; usleep 700000; rfkill unblock 0 || :; usleep 700000
    nohup setsid "$loader" -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 \
        --baudrate 3000000 --patchram "$1" "$tty" >"$work/loader.log" 2>&1 </dev/null &
    n=0
    while [ ! -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 200 ]; do usleep 100000; n=$((n+1)); done
    [ -e /sys/class/bluetooth/hci0 ] || { echo "FAIL no hci0"; return 1; }
    hciconfig hci0 up >"$work/up.log" 2>&1 || :
    echo "FW_UP $(basename "$1")"
}
fm() { hcitool -i hci0 cmd 3f 0015 "$@" 2>&1; }
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
last() { awk '/Event:/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
tune() { off=$(($1-64000)); lo=$(printf '%02x' $((off&255))); hi=$(printf '%02x' $((off>>8))); fmq 0a 00 "$lo" "$hi"; fmq 09 00 01; }

load_fw "$fmver" || exit 1
fmq 00 00 03; fmq 01 00 06; fmq f8 00 2c 00; fmq 05 00 5c 00; tune 106100
usleep 400000
echo "TUNE  $(fm 0a 01 02 | last)"
echo "RSSI  $(fm 0f 01 01 | last)"
echo "SNR   $(fm df 01 01 | last)"
echo "FLAG  $(fm 12 01 02 | last)"
echo "before_split=$(hciconfig hci0 | grep 'RX bytes')"

echo "=== start btmon ==="
rm -f "$work/dump.log"
btmon -i hci0 >"$work/dump.log" 2>&1 &
BP=$!
sleep 1

echo "--- 0xFC00 subcode 0x0E variants ---"
for p in "0e" "0e 00" "0e 01" "0e 00 00" "0e 01 00" "0e 00 01" "0e 01 01" "0e 00 00 00"; do
    echo "[$p] $(hcitool -i hci0 cmd 3f 0000 $p 2>&1 | last)"
done

echo "--- 0xFCAE PCM2 ---"
echo "[read] $(hcitool -i hci0 cmd 3f 00ae 01 2>&1 | last)"
echo "[w0] $(hcitool -i hci0 cmd 3f 00ae 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 2>&1 | last)"
echo "[w1] $(hcitool -i hci0 cmd 3f 00ae 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 2>&1 | last)"

echo "--- 0xFC1E / 0xFC22 ---"
echo "[1e-0] $(hcitool -i hci0 cmd 3f 001e 00 00 00 00 2>&1 | last)"
echo "[1e-1] $(hcitool -i hci0 cmd 3f 001e 01 00 00 00 2>&1 | last)"
echo "[22] $(hcitool -i hci0 cmd 3f 0022 00 00 00 2>&1 | last)"

echo "--- 0xFC6D I2S enable ---"
for p in "01 00 01 05" "01 01 01 05" "01 02 01 05" "01 00 00 05" "01 01 00 05"; do
    echo "[$p] $(hcitool -i hci0 cmd 3f 006d $p 2>&1 | last)"
done

sleep 4
kill $BP 2>/dev/null
sleep 0.5
echo "after_split=$(hciconfig hci0 | grep 'RX bytes')"
echo "=== btmon: vendor events ==="
grep -c 'HCI Event: Vendor' "$work/dump.log" 2>/dev/null || echo 0
echo "=== btmon: big events (plen>8) ==="
grep -E 'HCI Event: .* plen (1[0-9]|[2-9][0-9])' "$work/dump.log" 2>/dev/null | head -10
echo "=== btmon: subcode 0e/1a lines ==="
grep -iE 'Vendor' "$work/dump.log" 2>/dev/null | head -12
echo DUMPPROBE_DONE
