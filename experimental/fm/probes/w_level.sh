#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TO; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
LV(){ printf "   PIN=0x%08x PD=%s\n" "$(devmem 0x10010300 32)" "$($O | grep -m1 'PD last' | sed 's/PD last=//')"; }
hciconfig hci0 up 2>/dev/null
echo "== state: FM 106.1 on, route I2S, 05=6D"
HC 3f 0015 00 00 03 >/dev/null; HC 3f 0015 01 00 06 >/dev/null
HC 3f 0015 0a 00 74 a4 >/dev/null; HC 3f 0015 09 00 01 >/dev/null; sleep 1
echo "   SNR $(HC 3f 0015 df 01 01)"
echo "   $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
HC 3f 0015 05 00 6d
echo "   05 $(HC 3f 0015 05 01 01)"
echo "== pull-up+down regs"
echo "   PU=$(devmem 0x10010380 32) PDN=$(devmem 0x10010390 32) MASK=$(devmem 0x10010320 32) PAT0=$(devmem 0x10010340 32)"
echo "== baseline (pull-up on)"; LV
pu=$(devmem 0x10010380 32); pdn=$(devmem 0x10010390 32)
echo "== clear pull-up bit4+2, set pull-down bit4+2"
devmem 0x10010380 32 $(( pu & ~0x14 )) >/dev/null
devmem 0x10010390 32 $(( pdn | 0x14 )) >/dev/null
sleep 0.3
echo "   PU=$(devmem 0x10010380 32) PDN=$(devmem 0x10010390 32)"
LV
echo "== restore"
devmem 0x10010380 32 $pu >/dev/null; devmem 0x10010390 32 $pdn >/dev/null
LV
echo "== 0xFC24 loopback + master, repeat"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01; sleep 0.4
devmem 0x10010380 32 $(( pu & ~0x14 )) >/dev/null
devmem 0x10010390 32 $(( pdn | 0x14 )) >/dev/null
sleep 0.3; LV
devmem 0x10010380 32 $pu >/dev/null; devmem 0x10010390 32 $pdn >/dev/null
echo LEVEL_DONE
