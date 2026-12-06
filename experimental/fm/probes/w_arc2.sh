#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }

hciconfig hci0 up 2>/dev/null
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 06 >/dev/null
S 3f 0015 f8 00 2c 00 >/dev/null; S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null
sleep 1
echo "SNR:$(S 3f 0015 df 01 01)"
echo "4D before:$(S 3f 0015 4d 01 01)  05:$(S 3f 0015 05 01 01)"

for v in "88 f3 02 02" "f3 88 02 02" "88 f3 04 02" "f3 88 04 02" "88 f3 02 01" "88 f3 04 01"; do
  set -- $v
  echo "--- ARC [$v]"
  echo "  resp: $(S 3f 0000 $1 $2 $3 $4)"
  sleep 0.6
  echo "  4D:$(S 3f 0015 4d 01 01)  05:$(S 3f 0015 05 01 01)  PD:$(G)"
done

echo "== ARC FMRX + PCM2 48k stereo master + route"
echo "  arc: $(S 3f 0000 88 f3 02 02)"
echo "  pcm2: $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"
echo "  route: $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
sleep 0.5
echo "  05:$(S 3f 0015 05 01 01)  PD:$(G)"

echo "== ARC 共享模式 + 3 slots"
echo "  arc: $(S 3f 0000 88 f3 04 02)"
echo "  pcm2: $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 03 00 00 00 00 00 00 00 01 02 03 04 05 05 05)"
sleep 0.5
echo "  4D:$(S 3f 0015 4d 01 01)  05:$(S 3f 0015 05 01 01)  PD:$(G)"

echo "== 写 05=FC 看是否起钟"
echo "  w05: $(S 3f 0015 05 00 01 fc)"
echo "  05:$(S 3f 0015 05 01 01)  PD:$(G)"
echo ARC2_DONE
