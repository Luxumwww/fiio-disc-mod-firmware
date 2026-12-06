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
usleep 400000
echo "rssi=$(fm 0f 01 01 | last) snr=$(fm df 01 01 | last)"

echo "=== 0x06 写入测试 ==="
sticky=""
for v in 01 02 04 08 10 20 40 80 ff; do
    fmq 06 00 "$v" 00
    r=$(fm 06 01 01 | last)
    echo "w=$v -> $r"
    case "$r" in *" 06 01 00"*) : ;; *" 06 01 $v"*|*" 06 01 0$v"*) [ -z "$sticky" ] && sticky=$v ;; esac
done
echo "sticky=$sticky"

cap() {
    tag=$1
    amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
    amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1
    arecord -q -D hw:0,9 -r 48000 -f S16_LE -c 2 -t raw "$work/cap-$tag.raw" >/dev/null 2>&1 &
    rec=$!
    sleep 1
    i=0
    while [ "$i" -lt 40 ]; do "$pin/gpio_observe" pcm-host-clock >/dev/null 2>&1; i=$((i+1)); done
    kill "$rec" 2>/dev/null
    sleep 0.5
    sz=$(wc -c < "$work/cap-$tag.raw" 2>/dev/null || echo 0)
    u=$(od -An -tu1 "$work/cap-$tag.raw" 2>/dev/null | tr -s ' ' '\n' | grep -v '^$' | sort -u | head -6 | tr '\n' ',')
    echo "CAP $tag size=$sz uniq=$u"
}

echo "=== 抓音频：0x06=00 基线 ==="
fmq 06 00 00 00
cap base
if [ -n "$sticky" ]; then
    echo "=== 抓音频：0x06=$sticky ==="
    fmq 06 00 "$sticky" 00
    cap "s$sticky"
fi

fmq 06 00 00 00
load_fw "$stock" >/dev/null 2>&1
echo AUDCTL1_DONE
