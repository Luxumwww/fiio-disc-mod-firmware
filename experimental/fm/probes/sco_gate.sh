#!/sh
set -u
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
rd() { hcitool -i hci0 cmd 3f 0015 "$1" 01 "$2" 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print}'; }
tune() {
    off=$(($1 - 64000))
    lo=$(printf '%02x' $((off & 255)))
    hi=$(printf '%02x' $((off >> 8)))
    fmq 0a 00 "$lo" "$hi"
    fmq 09 00 01
}
# FM 全开并调台
fmq 00 00 03
fmq fb 00 00 00 00 00
fmq 01 00 06
fmq f8 00 40 00
tune 106100
usleep 400000
echo "BASE freq=$(rd 0a 02) rssi=$(rd 0f 01) snr=$(rd df 01) ctl0=$(rd 05 02) 4d=$(rd 4d 01)"

for ctl0 in 5c 7c 6c 2c 1c 0c; do
    fmq 05 00 "$ctl0" 00
    for v in 40 44 60 80 84 88 90 a0 c0 c4 c8 cc e0 f0 ff; do
        fmq 4d 00 "$v"
        r=$(rd 4d 01)
        echo "ctl0=$ctl0 4d_write=$v 4d_read=$r"
    done
done
echo SCAN_DONE
