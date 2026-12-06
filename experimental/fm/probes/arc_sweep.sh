#!/sh
set -eu

work=${1:?work dir}
mode=${2:-prep}
from=${3:-1}
to=${4:-200}

stock=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
fmver=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.0077.0393.hcd
tty=/dev/ttyS0
loader=/usr/bin/brcm_patchram_plus

fm() { hcitool -i hci0 cmd 3f 0015 "$@" 2>&1; }
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
uipc() { hcitool -i hci0 cmd 3f 008b "$@" 2>&1; }
flat() { tr '\n' ' ' | tr -s ' '; }

kill_loader() {
    for p in $(pidof brcm_patchram_plus 2>/dev/null || :); do kill "$p" 2>/dev/null || :; done
    n=0
    while [ -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 30 ]; do
        usleep 100000
        n=$((n + 1))
    done
    : 
}

load_fw() {
    kill_loader
    [ ! -e /sys/class/bluetooth/hci0 ] || { echo "FAIL hci0 still present"; return 1; }
    rfkill block 0 || : 
    usleep 700000
    rfkill unblock 0 || : 
    usleep 700000
    nohup setsid "$loader" -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 \
        --baudrate 3000000 --patchram "$1" "$tty" >"$work/loader.log" 2>&1 </dev/null &
    n=0
    while [ ! -e /sys/class/bluetooth/hci0 ] && [ "$n" -lt 200 ]; do
        usleep 100000
        n=$((n + 1))
    done
    [ -e /sys/class/bluetooth/hci0 ] || { echo "FAIL no hci0"; return 1; }
    hciconfig hci0 up >"$work/up.log" 2>&1 || :
    hciconfig hci0 noscan >/dev/null 2>&1 || :
    echo "UP $(hciconfig hci0 | grep -o 'UP RUNNING' || echo '?')"
}

tune() {
    off=$(($1 - 64000))
    lo=$(printf '%02x' $((off & 255)))
    hi=$(printf '%02x' $((off >> 8)))
    fmq 0a 00 "$lo" "$hi"
    fmq 09 00 01
}

fm_on() {
    fmq 00 00 03
    fmq 01 00 06
    fmq f8 00 2c 00
    fmq 05 00 5c 00
    tune 106100
    usleep 400000
    echo "TUNE $(fm 0a 01 02 | flat)"
    echo "RSSI $(fm 0f 01 01 | flat)"
    echo "SNR  $(fm df 01 01 | flat)"
}

route_info() { hcitool -i hci0 cmd 3f 00a2 2>&1 | flat; }

case "$mode" in
prep)
    load_fw "$fmver" || exit 1
    fm_on
    echo "=== A2 baseline ==="
    route_info
    echo "=== A2 again ==="
    route_info
    for p in \
        "05 90 17 00 04 20 ff 04 06" \
        "05 90 17 00 04 88 f3 02 04" \
        "05 90 17 00 04 f3 02 04" \
        "05 90 17 00 04 02 04" \
        "05 90 17 00 04 04 02 f3" \
        "05 90 17 00 04 02 04 00" \
        "05 90 17 00 04 00 02 04" ; do
        echo "--- cand $p"
        echo "    write: $(uipc $p | flat)"
        echo "    A2:    $(route_info)"
    done
    echo "PREP_DONE"
    ;;
sweep)
    hciconfig hci0 2>/dev/null | grep -q 'UP RUNNING' || load_fw "$fmver" || exit 1
    fm_on >/dev/null
    list=$work/cand.txt
    [ -f "$list" ] || { echo "FAIL no $list"; exit 1; }
    total=$(wc -l <"$list")
    echo "SWEEP $from..$to of $total"
    awk -v a="$from" -v b="$to" 'NR>=a && NR<=b' "$list" | while read -r p; do
        [ -n "$p" ] || continue
        echo "$p | $(uipc $p | flat)"
    done >"$work/sweep-$from-$to.txt"
    echo "DONE $(wc -l <"$work/sweep-$from-$to.txt") lines"
    echo "=== unique replies ==="
    sed 's/^[^|]*| /| /' "$work/sweep-$from-$to.txt" | sort | uniq -c | sort -rn | head -12
    echo "=== A2 now ==="
    route_info
    ;;
dump)
    for p in $(awk 'NR>=1' "$work/cand.txt" | head -3); do echo "sample $p"; done
    route_info
    ;;
restore)
    load_fw "$stock" || exit 1
    hciconfig hci0 down 2>/dev/null || :
    hciconfig hci0
    echo RESTORED
    ;;
*) exit 2 ;;
esac
