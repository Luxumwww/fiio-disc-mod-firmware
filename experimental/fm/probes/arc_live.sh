#!/sh
set -eu
work=${1:?work}
n=0
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
tune() {
    off=$(($1 - 64000))
    lo=$(printf '%02x' $((off & 255)))
    hi=$(printf '%02x' $((off >> 8)))
    fmq 0a 00 "$lo" "$hi"
    fmq 09 00 01
}
old_mux=$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')
old_fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')

fmq 00 00 03
fmq fb 00 00 00 00 00
fmq 01 00 06
fmq f8 00 40 00
tune 106100
amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1 || :
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1 || :
hcitool -i hci0 cmd 3f 001c 00 02 00 00 00 >/dev/null 2>&1 || :
hcitool -i hci0 cmd 3f 006d 01 00 00 02 >/dev/null 2>&1 || :
fmq 05 00 7c 00
echo "LIVE_READY CTL0=$(hcitool -i hci0 cmd 3f 0015 05 01 02 2>&1 | tail -1)"

while read -r p; do
    [ -n "$p" ] || continue
    n=$((n + 1))
    hcitool -i hci0 cmd 3f 008b $p >/dev/null 2>&1 || :
    usleep 250000
    edges=$(/tmp/disc-fm-pin25/gpio_observe pcm-host-clock 2>/dev/null | sed -n '/PD02/p;/PD05/p' | tr '\n' ';')
    arecord -q -D hw:0,9 -r 48000 -f S16_LE -c 2 -d 1 -t raw /tmp/disc-fm-arc/seg.raw >/dev/null 2>&1 || :
    u=$(od -An -tx1 -N8192 /tmp/disc-fm-arc/seg.raw | tr -s ' ' '\n' | sort -u | tr '\n' ',' | cut -c1-60)
    b=$(wc -c </tmp/disc-fm-arc/seg.raw 2>/dev/null || echo 0)
    echo "$n [$p] bytes=$b uniq=[$u] pins[$edges]"
    rm -f /tmp/disc-fm-arc/seg.raw
done <"$work/live.txt"

amixer -c 0 cset name=baic4_fmt "$old_fmt" >/dev/null 2>&1 || :
amixer -c 0 cset name=LO9_MUX "$old_mux" >/dev/null 2>&1 || :
echo LIVE_DONE
