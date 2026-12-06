#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }

echo "=== load 0393"
killall brcm_patchram_plus 2>/dev/null; sleep 1
rfkill block bluetooth; sleep 2; rfkill unblock bluetooth; sleep 2
brcm_patchram_plus -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 --baudrate 3000000 --patchram /tmp/0393.hcd /dev/ttyS0 >/tmp/pr.log 2>&1 &
sleep 9; hciconfig hci0 up 2>/dev/null; sleep 2
echo "  hci: $(hciconfig hci0 | sed -n 1p)  tas: $(hciconfig hci0 -t | tail -1)"

echo "=== FM cmd on 0393"
echo "  0x00 $(HC 3f 0015 00 01 01)"
echo "  0x05 $(HC 3f 0015 05 01 01)"

echo "=== S1 loopback module master"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01
$O pcm-listen >/tmp/o2 2>&1 & g=$!; sleep 0.6
echo "  guard: $(tr '\n' '|' </tmp/o2)"
echo "  PD: $($O | grep -m1 'PD last')"
kill -9 $g 2>/dev/null

echo "=== S2 FM 106.1"
HC 3f 0015 00 00 03; HC 3f 0015 01 00 06
HC 3f 0015 f8 00 2c 00
HC 3f 0015 0a 00 74 a4; HC 3f 0015 09 00 01; sleep 1
echo "  SNR $(HC 3f 0015 df 01 01)"
echo "  RT  $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
HC 3f 0015 05 00 6d; echo "  05 $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)"
$O pcm-listen >/tmp/o3 2>&1 & g=$!; sleep 0.6
echo "  guard: $(tr '\n' '|' </tmp/o3)"
for i in 1 2 3; do echo "  PD$i: $($O | grep -m1 'PD last')"; sleep 0.4; done
kill -9 $g 2>/dev/null
echo F0393_DONE
