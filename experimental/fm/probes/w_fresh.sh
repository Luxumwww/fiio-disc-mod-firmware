#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
echo "=== boot state"
echo "  PD MASK=$(devmem 0x10010320 32) PAT0=$(devmem 0x10010340 32) PAT1=$(devmem 0x10010330 32)"
echo "  AIC   RCTL=$(devmem 0x134d9000 32) RCFG=$(devmem 0x134d9004 32) CCR=$(devmem 0x134d9024 32) TCFG=$(devmem 0x134d9014 32)"
echo "  PDTDI last: $($O | grep -m1 'PD last')"
echo "  patchram: $(ps | grep -c '[p]atchram_plus')  hci: $(hciconfig hci0 | head -1)"
hciconfig hci0 up 2>/dev/null; sleep 1

echo "=== S0 fresh guard (no devmem pokes)"
$O pcm-host-clock >/tmp/ol 2>&1 & g=$!; sleep 0.6
echo "  guard: $(tr '\n' '|' </tmp/ol)"
echo "  PD: $($O | grep -m1 'PD last')"
kill -9 $g 2>/dev/null

echo "=== S1 loopback module master"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01
$O pcm-listen >/tmp/o2 2>&1 & g=$!; sleep 0.6
echo "  guard: $(tr '\n' '|' </tmp/o2)"
echo "  PD: $($O | grep -m1 'PD last')"
kill -9 $g 2>/dev/null

echo "=== S2 FM 106.1 route I2S 05=6D (module master)"
HC 3f 0015 00 00 03 >/dev/null; HC 3f 0015 01 00 06 >/dev/null
HC 3f 0015 f8 00 2c 00 >/dev/null
HC 3f 0015 0a 00 74 a4 >/dev/null; HC 3f 0015 09 00 01 >/dev/null; sleep 1
echo "  SNR $(HC 3f 0015 df 01 01)"
echo "  RT  $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
HC 3f 0015 05 00 6d >/dev/null; echo "  05  $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)"
$O pcm-listen >/tmp/o3 2>&1 & g=$!; sleep 0.6
echo "  guard: $(tr '\n' '|' </tmp/o3)"
echo "  PD: $($O | grep -m1 'PD last')"
kill -9 $g 2>/dev/null
echo FRESH_DONE
