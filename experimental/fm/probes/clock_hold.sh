#!/bin/sh
# 连续输出 PCM 时钟，供示波器观察 26/28 脚；两段分别为 48 kHz 与 44.1 kHz。
set -u
work=/tmp/disc-fm-pin25
old_mux=$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')
old_fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')
amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1

phase() {
    rate=$1
    arecord -q -D hw:0,9 -r "$rate" -f S16_LE -c 2 -t raw /dev/null >/dev/null 2>&1 &
    rec=$!
    sleep 1
    grep -E '^state' /proc/asound/card0/pcm9c/sub0/status 2>/dev/null
    echo "CLOCK ${rate} START"
    i=0
    while [ "$i" -lt 22 ]; do
        "$work/gpio_observe" pcm-host-clock >/dev/null 2>&1
        i=$((i + 1))
    done
    echo "CLOCK ${rate} END"
    kill "$rec" 2>/dev/null
    sleep 0.5
}

phase 48000
phase 44100

amixer -c 0 cset name=baic4_fmt "$old_fmt" >/dev/null 2>&1
amixer -c 0 cset name=LO9_MUX "$old_mux" >/dev/null 2>&1
echo CLOCK_DONE
