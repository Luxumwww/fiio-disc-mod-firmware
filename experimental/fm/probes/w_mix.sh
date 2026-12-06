#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }

hciconfig hci0 up 2>/dev/null
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 06 >/dev/null; S 3f 0015 f8 00 2c 00 >/dev/null
S 3f 0015 05 00 00 >/dev/null
S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null; sleep 1
echo "SNR:$(S 3f 0015 df 01 01)"
echo "RT: $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
S 3f 0015 05 00 6d >/dev/null
echo "05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01)"

echo "== mix PCM (0x19) src=PCM"
echo "  $(S 3f 008b 05 90 19 02 04 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00)"
echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01)"

echo "== mix I2S (0x19) src=I2S"
echo "  $(S 3f 008b 05 90 19 04 04 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00)"
echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01)"

echo "== sub-route (0x33)"
echo "  $(S 3f 008b 05 90 33 00 00 00 00 00 00)"
echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01)"

echo "== PCM2 op_mode=2 (BT+FM 复用?) 3slots master"
echo "  $(S 3f 00ae 00 00 02 0d 00 70 17 00 01 0f 03 00 00 00 00 00 00 00 01 02 03 04 05 05 05)"
echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"
echo MIX_DONE
