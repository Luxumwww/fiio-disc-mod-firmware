#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }

hciconfig hci0 up 2>/dev/null
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 06 >/dev/null
S 3f 0015 f8 00 2c 00 >/dev/null
S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null; sleep 1
echo "SNR:$(S 3f 0015 df 01 01)"

echo "== 0x05 写法定字节序"
for p in "05 00 3c 01" "05 00 3c 00" "05 00 3c" "05 00 01 3c"; do
  set -- $p
  echo "  send[$p] -> $(S 3f 0015 $@)"
  echo "     read -> $(S 3f 0015 05 01 01)"
  S 3f 0015 05 00 00 00 >/dev/null
done

echo "== 置 0x05=FC (I2S_ON|DAC_ON|mutes off)"
S 3f 0015 05 00 fc 00 >/dev/null
echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"

echo "== PCM2 48k 立体声主时钟"
echo "  $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"
echo "  PD:$(G)  05:$(S 3f 0015 05 01 01)"

echo "== 路由 FM->I2S"
echo "  $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
for i in 1 2 3 4 5; do sleep 1; echo "  t$i PD:$(G) 05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01)"; done
echo FIX_DONE
