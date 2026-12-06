#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
hciconfig hci0 up 2>/dev/null
echo "PD MASK before: $(devmem 0x10010320 32)  PAT0: $(devmem 0x10010340 32) PAT1: $(devmem 0x10010330 32)"
cur=$(devmem 0x10010320 32); new=$(($cur | 0x20))
devmem 0x10010320 32 $new >/dev/null
echo "PD MASK after : $(devmem 0x10010320 32)"
devmem 0x134d9024 32 4 >/dev/null
HC 3f 001c 00 02 00 00 00; HC 3f 006d 01 00 00 02
amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1
$O pcm-host-clock >/tmp/ol 2>&1 & g=$!
sleep 0.5
echo "guard: $(tr '\n' '|' </tmp/ol)"
arecord -D hw:0,9 -r 48000 -f S16_LE -c 2 -d 1 /tmp/cw.wav >/tmp/ca 2>&1; echo "arec rc=$?"
echo "PD: $($O | grep -m1 'PD last')"
kill -9 $g 2>/dev/null
echo "rest: $(tr '\n' '|' </tmp/ol | tail -c 120)"
ls -l /tmp/cw.wav
echo P8_DONE
