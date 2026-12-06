#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.3; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TO; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
D(){ $O | grep -m1 'PD last' | sed 's/PD last=//'; }
hciconfig hci0 up 2>/dev/null
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 00; sleep 0.3
echo "== FM on, module master, sweep 4D writable bits"
HC 3f 0015 00 00 03 >/dev/null; HC 3f 0015 01 00 06 >/dev/null
HC 3f 0015 0a 00 74 a4 >/dev/null; HC 3f 0015 09 00 01 >/dev/null; sleep 1
echo "   SNR $(HC 3f 0015 df 01 01)"
for v in 01 02 04 08 10 20 40 03 09 11 05 0d 15 19 51 5b 00; do
  HC 3f 0015 4d 00 $v >/dev/null
  r=$(HC 3f 0015 4d 01 01 | awk '{print $NF}')
  HC 3f 0015 05 00 6d >/dev/null
  echo "  4D=$v -> $r | $(D)"
done
echo "== final 05"; HC 3f 0015 05 01 01
echo M4D_DONE
