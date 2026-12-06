#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
T(){ echo "--- helper=$1"; $O "$1" >/tmp/ol 2>&1 & g=$!; sleep 0.7
  echo "   PD: $($O | grep -m1 'PD last')"
  kill -9 $g 2>/dev/null; echo "   guard: $(tr '\n' '|' </tmp/ol)"; }

hciconfig hci0 up 2>/dev/null
echo "== module as SLAVE, host clock"
HC 3f 001c 00 02 00 00 00; HC 3f 006d 01 00 00 02
T pcm-host-clock
T pcm-clock-check

echo "== module as MASTER, loopback (no host clock)"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01
T pcm-listen
T pcm-clock-check

echo "== FM 106.1 + route + 05=6D, module master"
HC 3f 0015 00 00 03 >/dev/null; HC 3f 0015 01 00 06 >/dev/null
HC 3f 0015 f8 00 2c 00 >/dev/null
HC 3f 0015 0a 00 74 a4 >/dev/null; HC 3f 0015 09 00 01 >/dev/null; sleep 1
echo "   SNR $(HC 3f 0015 df 01 01) RT $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
HC 3f 0015 05 00 6d >/dev/null
T pcm-clock-check
echo PIN_DONE
