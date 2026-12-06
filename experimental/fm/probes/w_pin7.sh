#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
hciconfig hci0 up 2>/dev/null
HC 3f 001c 00 02 00 00 00; HC 3f 006d 01 00 00 02
echo "CCR before: $(devmem 0x134d9024 32)"
devmem 0x134d9024 32 4
echo "CCR after : $(devmem 0x134d9024 32)"
amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1
$O pcm-host-clock >/tmp/ol 2>&1 & g=$!
sleep 0.5
echo "guard: $(tr '\n' '|' </tmp/ol)"
arecord -D hw:0,9 -r 48000 -f S16_LE -c 2 -d 1 /tmp/cw.wav >/tmp/ca 2>&1; echo "arec rc=$?"
echo "alsa: $(tr '\n' '|' </tmp/ca)"; ls -l /tmp/cw.wav
echo "PD: $($O | grep -m1 'PD last')"
echo "guard2: $(tr '\n' '|' </tmp/ol)"
kill -9 $g 2>/dev/null
echo "CCR end: $(devmem 0x134d9024 32)"
echo P7_DONE
