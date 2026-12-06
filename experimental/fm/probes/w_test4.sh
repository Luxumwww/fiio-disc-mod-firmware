#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TO; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
P(){ echo "   PD $($O | grep -m1 'PD last' | sed 's/PD last=//')"; }
hciconfig hci0 up 2>/dev/null
echo "== loopback master + I2S_ON"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01; sleep 0.5; P
echo "   write 05=6D"; HC 3f 0015 05 00 6d; sleep 0.5
echo "   05 $(HC 3f 0015 05 01 01)"; P
echo "   write 05=7D (再加 DAC_ON)"; HC 3f 0015 05 00 7d; sleep 0.5; P
echo "   05 $(HC 3f 0015 05 01 01)"
echo "   4D $(HC 3f 0015 4d 01 01)"; P
echo "== try 4D=40/44/60/64"
for v in 40 44 60 64; do HC 3f 0015 4d 00 $v; sleep 0.3; echo "  4D=$v -> $(HC 3f 0015 4d 01 01)"; P; done
echo "== loopback 0xFC24 00 (off) then check"
HC 3f 0024 00; sleep 0.4; P
echo T4_DONE
