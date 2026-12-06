#!/sh
work=/tmp/disc-fm-arc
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
    hciconfig hci0 up >"$work/up.log" 2>&1 || :; echo "FW_UP $(basename "$1")"; }
fm() { hcitool -i hci0 cmd 3f 0015 "$@" 2>&1; }
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
last() { awk '/Event:/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }

load_fw "$fmver" || exit 1
fmq 00 00 03; fmq 01 00 06
echo "=== 0x05 位写回测试（I2S_ON 是 bit5）==="
for v in 5c 6c 7c fc ff; do
    fmq 05 00 "$v" 00
    echo "write $v -> read $(fm 05 01 01 | last)"
done
echo "=== 相关音频寄存器现值 ==="
echo "04 AUD_PAUS  $(fm 04 01 01 | last)"
echo "06 AUD_CTL1  $(fm 06 01 01 | last)"
echo "f8 VOLUME    $(fm f8 01 02 | last)"
echo "f9 BLEND     $(fm f9 01 01 | last)"
echo "13 RDS_FLAG  $(fm 13 01 01 | last)"
echo "=== 复位 0x05=5c ==="
fmq 05 00 5c 00
echo "final $(fm 05 01 01 | last)"
load_fw "$stock" || exit 1
echo BIT5_DONE
