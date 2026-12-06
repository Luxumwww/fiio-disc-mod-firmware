#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }
R(){ echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"; }

hciconfig hci0 up 2>/dev/null
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 06 >/dev/null; S 3f 0015 f8 00 2c 00 >/dev/null
S 3f 0015 05 00 00 >/dev/null
S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null; sleep 1
echo "SNR:$(S 3f 0015 df 01 01)"
echo "PCM2: $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"

echo "== 1 先路由 out=20"
echo "  route: $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
R
echo "== 2 补 0x05=FC"
echo "  w: $(S 3f 0015 05 00 fc)"
R
for i in 1 2 3 4; do sleep 1; echo "  t$i"; R; done

echo "== 3 若还是00/不动，改 out=30"
echo "  route: $(S 3f 008b 05 90 17 00 04 30 ff 04 06)"
R
S 3f 0015 05 00 fc >/dev/null; echo "  wfc: $(S 3f 0015 05 01 01)"; R
for i in 1 2 3; do sleep 1; echo "  t$i"; R; done

echo "== 4 out=20 + 只补 bit4(DAC: 0x10->0x30) 与 只补 bit5(0x20->0x20)"
S 3f 008b 05 90 17 00 04 20 ff 04 06 >/dev/null
S 3f 0015 05 00 30 >/dev/null; echo "  05=$(S 3f 0015 05 01 01)"; R
echo ORDER_DONE
