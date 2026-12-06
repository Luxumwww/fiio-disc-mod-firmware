#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }
R(){ echo "    05:$(S 3f 0015 05 01 01) PD:$(G)"; }

init(){
 hciconfig hci0 up 2>/dev/null
 S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 06 >/dev/null; S 3f 0015 f8 00 2c 00 >/dev/null
 S 3f 0015 05 00 00 >/dev/null
 S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null; sleep 1
}
init
echo "SNR:$(S 3f 0015 df 01 01)"

echo "== A 1C=3(I2S) + 6D(enable1 master) + PCM2 + route + 05=FC"
echo "  1C: $(S 3f 001c 03 02 00 01 01)"
echo "  6D: $(S 3f 006d 01 01 03 05)"
echo "  P2: $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"
echo "  RT: $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
S 3f 0015 05 00 fc >/dev/null; sleep 1
R

echo "== B 6D role=0 slave"
S 3f 006d 01 00 03 05 >/dev/null; sleep 1; R

echo "== C 1C=0(PCM) + 6D master"
S 3f 001c 00 02 00 01 01 >/dev/null
S 3f 006d 01 01 03 05 >/dev/null
S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00 >/dev/null
S 3f 008b 05 90 17 00 04 20 ff 04 06 >/dev/null
S 3f 0015 05 00 fc >/dev/null; sleep 1; R

echo "== D 6D 全部默认(2,3,5) enable1"
S 3f 006d 01 02 03 05 >/dev/null; sleep 1; R

echo "== E 6D 关闭对照"
S 3f 006d 00 02 03 05 >/dev/null; sleep 1; R
echo SIXD_DONE
