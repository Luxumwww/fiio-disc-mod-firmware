#!/sh
work=/tmp/disc-fm-arc
pin=/tmp/disc-fm-pin25
stock=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
fmver=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.0077.0393.hcd
tty=/dev/ttyS0
loader=/usr/bin/brcm_patchram_plus
kill_loader() { for p in $(pidof brcm_patchram_plus 2>/dev/null || :); do kill "$p" 2>/dev/null || :; done
    n=0; while [ -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 30 ]; do usleep 100000; n=$((n+1)); done; }
load_fw() { kill_loader
    [ ! -e /sys/class/bluetooth/hci0 ] || { echo "FAIL hci0 present"; return 1; }
    rfkill block 0 || :; usleep 700000; rfkill unblock 0 || :; usleep 700000
    nohup setsid "$loader" -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 \
        --baudrate 3000000 --patchram "$1" "$tty" >"$work/loader.log" 2>&1 </dev/null &
    n=0; while [ ! -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 200 ]; do usleep 100000; n=$((n+1)); done
    [ -e /sys/class/bluetooth/hci0 ] || { echo "FAIL no hci0"; return 1; }
    hciconfig hci0 up >"$work/up.log" 2>&1 || :; }
fm() { hcitool -i hci0 cmd 3f 0015 "$@" 2>&1; }
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
last() { awk '/Event:/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }

load_fw "$fmver" || exit 1
fmq 00 00 03; fmq 01 00 06; fmq 05 00 7c 00; fmq f8 00 2c 00
off=$((106100-64000)); lo=$(printf '%02x' $((off&255))); hi=$(printf '%02x' $((off>>8)))
fmq 0a 00 "$lo" "$hi"; fmq 09 00 01
usleep 500000
echo "rssi=$(fm 0f 01 01 | last) snr=$(fm df 01 01 | last)"

LOG="$work/encap.log"
rm -f "$LOG"
btmon -i hci0 >"$LOG" 2>&1 &
BP=$!
sleep 1

probe() {
    tag=$1; a3=$2; arc=$3
    mark=$(wc -l < "$LOG")
    rx0=$(hciconfig hci0 | awk '/RX bytes/{gsub(/[^0-9]/,"",$3); print $3}')
    if [ -n "$a3" ]; then r1=$(hcitool -i hci0 cmd 3f 00a3 $a3 2>&1 | last); else r1="-"; fi
    if [ -n "$arc" ]; then r2=$(hcitool -i hci0 cmd 3f 008b $arc 2>&1 | last); else r2="-"; fi
    sleep 2
    rx1=$(hciconfig hci0 | awk '/RX bytes/{gsub(/[^0-9]/,"",$3); print $3}')
    ev=$(tail -n +$((mark+1)) "$LOG" | grep -c 'HCI Event: Vendor')
    pd=$("$pin/gpio_observe" 2>&1 | awk '/PD last/{print $0}')
    echo "[$tag] a3=$r1 arc=$r2 vendor=$ev rx_delta=$((rx1-rx0)) | $pd"
}

probe A "01" "05 90 17 00 04 02 04 f3 00"
probe B "00 00" "05 90 17 00 04 02 04 f3 00"
probe C "01 00" "05 90 17 00 04 01 04 f3 00"
probe D "01 01" "05 90 17 00 04 01 02 f3 00"
probe E "" "05 90 17 00 04 02 02 f3 00"

sleep 1
kill $BP 2>/dev/null
echo "total_vendor=$(grep -c 'HCI Event: Vendor' "$LOG" 2>/dev/null || echo 0)"
load_fw "$stock" >/dev/null 2>&1
echo ENCAP_TEST_DONE
