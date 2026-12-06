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

echo "== 前置：路由 + 05=FC（此前确实不出钟）"
echo "  RT: $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
S 3f 0015 05 00 fc >/dev/null; sleep 1
echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"

echo "== 打 0xFC24 01（此前唯一能出钟的命令）"
echo "  resp: $(S 3f 0024 01)"
sleep 1
echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"
for i in 1 2 3; do sleep 1; echo "  t$i 05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"; done
echo "== 关回环，再看是否回落"
S 3f 0024 00 >/dev/null; sleep 1
echo "  PD:$(G) 05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01)"
echo LOOP_DONE
