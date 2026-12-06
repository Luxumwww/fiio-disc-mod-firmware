#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TO; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
D(){ $O | grep -m1 'PD last' | sed 's/PD last=//'; }
hciconfig hci0 up 2>/dev/null
echo "== loopback master"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01; sleep 0.6
echo "   base PD: $(D)"
echo "== read current i2s pin cfg"
for c in 61 60 62 6e 6f; do echo "   0x$c: $(HC 3f 00$c)"; done
echo "== sweep 0xFC61"
for p in "b9 b8 b8 b8" "b8 b9 b8 b8" "b8 b8 b9 b8" "b8 b8 b8 b9" "b9 b9 b8 b8" "b8 b8 b9 b9"; do
  echo "   [$p] -> $(HC 3f 0061 01 $p) | PD $(D)"; sleep 0.3
done
echo T5_DONE
