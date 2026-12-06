#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }
R(){ S 3f 0015 "$@" >/dev/null; }

hciconfig hci0 up 2>/dev/null
echo "== 1 关FM"
R 00 00 01 00
echo "  00:$(S 3f 0015 00 01 01) 05:$(S 3f 0015 05 01 01)"
echo "== 2 PCM2 48k master"
echo "  $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"
echo "== 3 路由 FM->I2S"
echo "  $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
echo "  05:$(S 3f 0015 05 01 01) PD:$(G)"
echo "== 4 开声 05=3C"
echo "  w:$(S 3f 0015 05 00 01 3c)  05:$(S 3f 0015 05 01 01) PD:$(G)"
echo "== 5 开FM 00=03"
echo "  00:$(S 3f 0015 00 00 03)  05:$(S 3f 0015 05 01 01) PD:$(G)"
echo "== 6 stereo auto 01=02"
echo "  01:$(S 3f 0015 01 00 02)"
R 0a 00 74 a4; R 09 00 01
sleep 1
echo "  SNR:$(S 3f 0015 df 01 01) 12:$(S 3f 0015 12 01 02)"
echo "  05:$(S 3f 0015 05 01 01)  4D:$(S 3f 0015 4d 01 01)  PD:$(G)"
echo "== 7 再写 05=3C / FC / 20"
for v in 3c fc 20 38; do
  S 3f 0015 05 00 01 $v >/dev/null
  echo "  w$v -> 05:$(S 3f 0015 05 01 01) PD:$(G)"
done
echo "== 8 05=3C 后重调台"
S 3f 0015 05 00 01 3c >/dev/null; R 09 00 00; sleep 0.3; R 09 00 01; sleep 0.5
echo "  05:$(S 3f 0015 05 01 01) PD:$(G)"
echo SEQ_DONE
