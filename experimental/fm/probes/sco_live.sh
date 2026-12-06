#!/sh
set -u
work=/tmp/disc-fm-arc
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
raw4d() { hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print}'; }
tune() {
    off=$(($1 - 64000))
    lo=$(printf '%02x' $((off & 255)))
    hi=$(printf '%02x' $((off >> 8)))
    fmq 0a 00 "$lo" "$hi"
    fmq 09 00 01
}
old_mux=$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')
old_fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')
amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1

fmq 00 00 03
fmq fb 00 00 00 00 00
fmq 01 00 06
fmq f8 00 40 00
tune 106100
usleep 300000
echo "READY rssi=$(hcitool -i hci0 cmd 3f 0015 0f 01 01 2>&1 | tail -1) 4d=$(raw4d)"

probe() {
    label=$1
    rm -f "$work/seg.raw"
    arecord -q -D hw:0,9 -r 48000 -f S16_LE -c 2 -t raw "$work/seg.raw" >/dev/null 2>&1 &
    rec=$!
    sleep 0.5
    /tmp/disc-fm-pin25/gpio_observe pcm-host-clock >/dev/null 2>&1
    sleep 0.4
    kill "$rec" 2>/dev/null
    wait "$rec" 2>/dev/null
    b=$(wc -c <"$work/seg.raw" 2>/dev/null || echo 0)
    u=$(od -An -tx1 -N4096 "$work/seg.raw" 2>/dev/null | tr -s ' ' '\n' | sort -u | tr '\n' ',' | cut -c1-40)
    echo "RESULT $label bytes=$b uniq=[${u#,}] 4d_after=$(raw4d)"
    fmq 4d 00 40
}

# A: 先置 bit7，再配 PCM
fmq 05 00 5c 00; fmq 4d 00 80
fmq 1c 00 02 00 00 00; fmq 6d 01 00 00 02
probe "A_4d80_then_pcm"

# B: 先配 PCM，再置 bit7
fmq 05 00 5c 00; fmq 4d 00 40
fmq 1c 00 02 00 00 00; fmq 6d 01 00 00 02
fmq 4d 00 80
probe "B_pcm_then_4d80"

# C: I2S 位 + bit7 + PCM
fmq 05 00 7c 00; fmq 4d 00 80
fmq 1c 00 02 00 00 00; fmq 6d 01 00 00 02
probe "C_7c_4d80_pcm"

# D: 只置 bit7+6
fmq 05 00 5c 00; fmq 4d 00 c0
probe "D_4dc0"

# E: 模组当主机 + bit7
fmq 05 00 5c 00; fmq 4d 00 80
fmq 1c 00 02 00 01 01; fmq 6d 01 00 00 02
probe "E_4d80_module_master"

# F: 基线对照
fmq 05 00 5c 00; fmq 4d 00 40
fmq 1c 00 02 00 00 00; fmq 6d 01 00 00 02
probe "F_baseline"

amixer -c 0 cset name=baic4_fmt "$old_fmt" >/dev/null 2>&1
amixer -c 0 cset name=LO9_MUX "$old_mux" >/dev/null 2>&1
echo SCO_LIVE_DONE
