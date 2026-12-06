#!/sh
work=/tmp/disc-fm-arc
stock=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
tty=/dev/ttyS0
loader=/usr/bin/brcm_patchram_plus
GO=/tmp/disc-fm-pin25/gpio_observe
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
obs() { "$GO" 2>&1 | awk '/PD last/{print}'; }

for fw in BCM4343A1_001.002.009.0122.0482 BCM4343A1_001.002.009.1010.1030; do
    p=/lib/firmware/bt_bcm/$fw.hcd
    [ -f "$p" ] || { echo "$fw MISSING"; continue; }
    echo "===== $fw ====="
    load_fw "$p" || { echo "LOAD_FAIL"; continue; }
    echo "4d_read=$(fm 4d 01 01 | last)"
    echo "05_read=$(fm 05 01 01 | last)"
    fmq 00 00 03; fmq 01 00 06; fmq 05 00 7c 00; fmq f8 00 2c 00
    off=$((106100-64000)); lo=$(printf '%02x' $((off&255))); hi=$(printf '%02x' $((off>>8)))
    fmq 0a 00 "$lo" "$hi"; fmq 09 00 01
    usleep 400000
    echo "rssi=$(fm 0f 01 01 | last) snr=$(fm df 01 01 | last)"
    echo "模组当主机 FC1C: $(hcitool -i hci0 cmd 3f 001c 00 02 00 01 01 2>&1 | last)"
    hcitool -i hci0 cmd 3f 006d 01 01 00 05 >/dev/null 2>&1 || :
    usleep 300000
    echo "PD_FC1C | $(obs)"
    echo "PCM2 master: $(hcitool -i hci0 cmd 3f 00ae 00 02 02 00 0d 00 d0 07 00 01 0f 03 00 00 00 00 00 2>&1 | last)"
    usleep 300000
    echo "PD_PCM2 | $(obs)"
    echo "25脚(host clock 需另测)  4d=$(fm 4d 01 01 | last)"
done

echo "===== 恢复原厂 ====="
load_fw "$stock" >/dev/null 2>&1
hciconfig hci0 | head -3
echo FW_MATRIX_DONE
