#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TO; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
P(){ echo "   PD $($O | grep -m1 'PD last' | sed 's/PD last=//')"; }
hciconfig hci0 up 2>/dev/null; sleep 1
echo "== SCO loopback on (module master)"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01; sleep 0.5
echo "   05 $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)"; P
echo "== FM on + tune 106.1"
HC 3f 0015 00 00 03 >/dev/null; HC 3f 0015 01 00 06 >/dev/null
HC 3f 0015 f8 00 2c 00 >/dev/null
HC 3f 0015 0a 00 74 a4 >/dev/null; HC 3f 0015 09 00 01 >/dev/null; sleep 1
echo "   SNR $(HC 3f 0015 df 01 01)"
echo "== route FM->I2S"
echo "   $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
echo "== I2S_ON"
HC 3f 0015 05 00 6d
echo "   05 $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)"; P
echo "== try set 4D bit7"
echo "   write C0: $(HC 3f 0015 4d 00 c0)"; sleep 0.3
echo "   4D $(HC 3f 0015 4d 01 01)"; P
echo "== watch x3"
P; sleep 0.5; P; sleep 0.5; P
echo  05 $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)
echo FSCO_DONE
