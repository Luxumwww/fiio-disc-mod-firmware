#!/bin/sh
set -eu
work=/tmp/disc-fm-sco
cd "$work"
if ! hciconfig hci0 | grep -q DOWN || [ "$(hcitool con | wc -l)" -ne 1 ] ||
   pidof bluetoothd bluealsa >/dev/null || grep -sq '^state:' /proc/asound/card0/pcm*/sub0/status; then
    printf 'DISC Bluetooth or sound is in use\n'
    exit 1
fi

bluez=
alsa=
agent=
record=
gpio=
route=
saved_fmt=
cleanup() {
    for pid in "$gpio" "$record" "$agent" "$alsa" "$bluez"; do
        [ -z "$pid" ] || kill "$pid" 2>/dev/null || :
    done
    for pid in "$gpio" "$record" "$agent" "$alsa" "$bluez"; do
        [ -z "$pid" ] || wait "$pid" 2>/dev/null || :
    done
    if [ -n "$saved_fmt" ]; then
        amixer -c 0 cset name=LO9_MUX 0 >/dev/null || :
        amixer -c 0 cset name=baic4_fmt "$saved_fmt" >/dev/null || :
    fi
    if [ -n "$route" ]; then
        hciconfig hci0 up
        hcitool -i hci0 cmd 3f 001c $route
        hcitool -i hci0 cmd 3f 006d 00 00 00 02
    fi
    hciconfig hci0 down
    echo STOPPED
}
trap cleanup EXIT
trap 'exit 1' INT TERM HUP

hciconfig hci0 up
sleep 1
reply=$(hcitool -i hci0 cmd 3f 001d)
printf '%s\n' "$reply"
route=$(printf '%s\n' "$reply" | awk '$2=="1D" && $3=="FC" && $4=="00" && NF==9 {print $5,$6,$7,$8,$9}')
[ "$(printf %s "$route" | wc -c)" -eq 14 ]
./sco-bluetoothd -n -P sap >bluez.log 2>&1 < /dev/null &
bluez=$!
sleep 1
kill -0 "$bluez"
/tmp/disc-runtime/lhdcv5-original/bluealsa -i hci0 -p hfp-hf >bluealsa.log 2>&1 < /dev/null &
alsa=$!
sleep 1
kill -0 "$alsa"

mkfifo agent.in
exec 3<>agent.in
bluetoothctl <agent.in >agent.log 2>&1 &
agent=$!
printf '%s\n' 'agent NoInputNoOutput' 'default-agent' >&3
sleep 1
printf '%s\n' 'system-alias DISC-PCM-Test' 'pairable on' 'discoverable on' >&3
sleep 1
echo READY

end=$(($(date +%s) + 240))
while [ ! -e stop ] && [ "$(date +%s)" -lt "$end" ]; do
    if [ -e capture ] && [ -z "$saved_fmt" ]; then
        [ "$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')" = 0 ]
        saved_fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')
        hcitool -i hci0 cmd 3f 001c 00 02 00 01 01
        hcitool -i hci0 cmd 3f 006d 01 01 00 02
        hcitool -i hci0 cmd 3f 001d
        amixer -c 0 cset name=LO9_MUX LI6 >/dev/null
        amixer -c 0 cset name=baic4_fmt I2S >/dev/null
        arecord -q -D hw:0,9 -r 8000 -f S16_LE -c 2 -d 8 "$work/sco.wav" >alsa.log 2>&1 &
        record=$!
        usleep 200000
        i=0
        while [ "$i" -lt 5 ] && kill -0 "$record" 2>/dev/null && [ ! -e stop ]; do
            ./gpio_observe pcm-listen &
            gpio=$!
            usleep 400000
            ./gpio_observe | sed -n '1p;/^PD /p'
            hcitool con
            cat /proc/asound/card0/pcm9c/sub0/status
            wait "$gpio" || :
            gpio=
            i=$((i + 1))
        done
        kill "$record" 2>/dev/null || :
        wait "$record" 2>/dev/null || :
        record=
        echo CAPTURE_DONE
    fi
    sleep 1
done
