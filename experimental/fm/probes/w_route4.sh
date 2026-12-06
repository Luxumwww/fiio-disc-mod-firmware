#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }
ST(){ echo "  05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"; }

hciconfig hci0 up 2>/dev/null
echo "base: $(S 3f 0015 00 01 01)"
echo "== A: 1C routing=3(I2S) 512k master"
echo "  $(S 3f 001c 03 02 00 01 01)"; ST
echo "== B: PCM2 48k master"
echo "  $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"; ST
echo "== C: route codec_sf=04"
echo "  $(S 3f 008b 05 90 17 00 04 20 04 04 06)"; ST
echo "== D: 开FM + 调台 106.1"
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 02 >/dev/null
S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null; sleep 1
echo "  SNR:$(S 3f 0015 df 01 01)"; ST
echo "== E: 05=3C"
S 3f 0015 05 00 01 3c >/dev/null; ST
echo "== F: route out=30 (I2S|DAC) codec 04"
echo "  $(S 3f 008b 05 90 17 00 04 30 04 04 06)"; ST
echo "== G: 再 PCM2 一次 后观察10s"
S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00 >/dev/null
for i in 1 2 3 4 5; do sleep 1; echo "  t$i PD:$(G) 05:$(S 3f 0015 05 01 01)"; done
echo ROUTE4_DONE
