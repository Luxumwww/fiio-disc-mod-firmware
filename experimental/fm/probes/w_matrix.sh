#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }

hciconfig hci0 up 2>/dev/null
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 02 >/dev/null
S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null; sleep 1
echo "start SNR:$(S 3f 0015 df 01 01)"
echo "清零路由: $(S 3f 008b 05 90 17 80 ff 00 ff ff 00)"
sleep 0.5

run(){
 echo "--- out=$1 codec=$2 i2s=$3 eq=$4"
 echo "   route: $(S 3f 008b 05 90 17 00 04 $1 $2 $3 $4)"
 sleep 0.8
 echo "   05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"
}

run 20 04 04 04
run 20 04 04 06
run 20 ff 04 06
run 20 ff 04 00
run 10 04 04 06
run 08 04 04 06
run 04 04 04 06
run 30 04 04 06
run 20 04 04 01

echo "== 最后路由 0x20 后强行 05=30 / 3C / 34"
S 3f 008b 05 90 17 00 04 20 04 04 06 >/dev/null; sleep 0.5
for v in 30 3c 34 20 24; do
  S 3f 0015 05 00 01 $v >/dev/null
  echo "  w$v -> 05:$(S 3f 0015 05 01 01) 4D:$(S 3f 0015 4d 01 01) PD:$(G)"
done
echo MATRIX_DONE
