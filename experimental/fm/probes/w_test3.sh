#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TO; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
P(){ echo "   PD $($O | grep -m1 'PD last' | sed 's/PD last=//')"; }
killall brcm_patchram_plus 2>/dev/null; sleep 1
rfkill block bluetooth; sleep 2; rfkill unblock bluetooth; sleep 2
nohup brcm_patchram_plus --enable_lpm --enable_hci --no2bytes --tosleep 200000 --baudrate 3000000 --patchram /tmp/0393.hcd /dev/ttyS0 >/tmp/pr.log 2>&1 &
sleep 10; hciconfig hci0 up 2>/dev/null; sleep 1
echo "== A: loopback master"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01; sleep 1; P
echo "   05 $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)"
echo "== B: + PCM2 test=1 opmode=1 master 48k"
HC 3f 00ae 00 01 01 0d 00 70 17 00 01 0f 01 00 00 00 00 00 00 00 00 01 00 00 00 00 00; sleep 1; P
echo "== C: loopback off, then FM 106.1 + route"
HC 3f 0024 00; HC 3f 001c 00 02 00 00 00
HC 3f 0015 00 00 03; HC 3f 0015 01 00 06; HC 3f 0015 f8 00 2c 00
HC 3f 0015 0a 00 74 a4; HC 3f 0015 09 00 01; sleep 1
echo "   SNR $(HC 3f 0015 df 01 01)"
echo "   RT  $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
HC 3f 0015 05 00 6d; sleep 1
echo "   after: 05 $(HC 3f 0015 05 01 01) 4D $(HC 3f 0015 4d 01 01)"; P
echo "== D: same but module master 48k"
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 01 02; sleep 1
echo "   after: 4D $(HC 3f 0015 4d 01 01)"; P
echo T3_DONE
