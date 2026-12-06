#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
W(){ S 3f 0015 "$@" >/dev/null; }

hciconfig hci0 up 2>/dev/null
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 06 >/dev/null
S 3f 0015 f8 00 2c 00 >/dev/null; S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null
sleep 1
echo "SNR:$(S 3f 0015 df 01 01)"
echo "route:$(S 3f 008b 05 90 17 00 04 20 ff 04 06)"

for r in 0 1 2; do
 for s in 0 1 3; do
  for c in 0 1 2 3 4 5; do
   rep=$(S 3f 006d 01 $r $s $c)
   g=$($O | grep 'PD last' | sed 's/.*PD last=//')
   echo "r$r s$s c$c | $rep | PD:$g"
  done
 done
done
echo "05:$(S 3f 0015 05 01 01)"
echo I2S3_DONE
