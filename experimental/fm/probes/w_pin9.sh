#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
hciconfig hci0 up 2>/dev/null
devmem 0x10010320 32 0x005E0023 >/dev/null   # MASK incl. PD05
devmem 0x10010340 32 0xC070001C >/dev/null   # PAT0: PD02/PD04 = func1
devmem 0x134d9024 32 4 >/dev/null            # AIC CCR
echo "MASK=$(devmem 0x10010320 32) PAT0=$(devmem 0x10010340 32) CCR=$(devmem 0x134d9024 32)"
HC 3f 001c 00 02 00 00 00; HC 3f 006d 01 00 00 02
amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1
$O pcm-host-clock >/tmp/ol 2>&1 & g=$!
sleep 0.5
echo "guard: $(tr '\n' '|' </tmp/ol)"
for i in 1 2; do echo "  PD$i: $($O | grep -m1 'PD last')"; sleep 0.5; done
arecord -D hw:0,9 -r 48000 -f S16_LE -c 2 -d 1 /tmp/cw.wav >/tmp/ca 2>&1; echo "arec rc=$? $(tr '\n' '|' </tmp/ca)"
echo "PD3: $($O | grep -m1 'PD last')"
kill -9 $g 2>/dev/null
ls -l /tmp/cw.wav; echo "tail: $(tr '\n' '|' </tmp/ol | tail -c 150)"
echo P9_DONE
