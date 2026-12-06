#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
P(){ echo "  PD: $($O | grep -m1 'PD last')"; }
hciconfig hci0 up 2>/dev/null
echo "== base (module master 8k clock only)"; P
echo "== PCM2 test=1, opmode=1 I2S master 48k"
HC 3f 00ae 00 01 01 0D 00 70 17 00 01 0F 01 00 00 00 00 00 00 00 00 01 00 00 00 00 00
P
echo "== PCM2 test=1, opmode=0 master 48k"
HC 3f 00ae 00 01 00 0D 00 70 17 00 01 0F 01 00 00 00 00 00 00 00 00 01 00 00 00 00 00
P
echo "== PCM2 test=1, opmode=1 master 512k 16bit (official 0x7D000)"
HC 3f 00ae 00 01 01 0D 00 D0 07 00 01 0F 01 00 00 00 00 00 00 00 00 01 02 03 04 01 00
P
echo "== 0xFC6D enable=1 role=master sample=1 clock=2"
HC 3f 006d 01 01 01 02
P
echo TEST_DONE
