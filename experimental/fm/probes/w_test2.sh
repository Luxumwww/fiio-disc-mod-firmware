#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
P(){ echo "  PD: $($O | grep -m1 'PD last')"; }

if ! hciconfig hci0 >/dev/null 2>&1; then
  echo "== starting patchram 0393 (persistent)"
  killall brcm_patchram_plus 2>/dev/null; sleep 1
  rfkill block bluetooth; sleep 2; rfkill unblock bluetooth; sleep 2
  nohup brcm_patchram_plus --enable_lpm --enable_hci --no2bytes --tosleep 200000 \
    --baudrate 3000000 --patchram /tmp/0393.hcd /dev/ttyS0 >/tmp/pr.log 2>&1 &
  sleep 10
fi
hciconfig hci0 up 2>/dev/null; sleep 2
echo "  hci: $(hciconfig hci0 2>&1 | head -1)"

echo "== base"; P
echo "== PCM2 test=1 opmode=1 I2S master 48k"
HC 3f 00ae 00 01 01 0D 00 70 17 00 01 0F 01 00 00 00 00 00 00 00 00 01 00 00 00 00 00; P
echo "== 0xFC6D master 48k"
HC 3f 006d 01 01 01 02; P
echo "== PCM2 test=1 opmode=0"
HC 3f 00ae 00 01 00 0D 00 70 17 00 01 0F 01 00 00 00 00 00 00 00 00 01 00 00 00 00 00; P
echo "== back to slave+FM"
HC 3f 001c 00 02 00 00 00; HC 3f 006d 01 00 00 02
echo "  $(HC 3f 0015 0a 00 74 a4) $(HC 3f 0015 09 00 01)"; sleep 1
echo "  SNR $(HC 3f 0015 df 01 01) RT $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
HC 3f 0015 05 00 6d >/dev/null; echo "  05 $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)"; P
echo TEST2_DONE
