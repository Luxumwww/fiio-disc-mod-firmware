#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
W=/tmp/disc-fm-arc
fm(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tail -1 | tr -d '\r'; }
w(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1; }
u(){ printf '%-28s -> ' "$*"; hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tail -1 | tr -d '\r'; }
g(){ echo "        gpio: $($O | grep 'PD last')"; }

# --- FM on
w 00 00 03; w 01 00 06; w f8 00 2c 00; w 05 00 5c 00
w 0a 00 74 a4; w 09 00 01
usleep 400000
echo "SNR:$(fm df 01 01) 05:$(fm 05 01 01) 4d:$(fm 4d 01 01)"

echo "==== A. stop -> route (fresh)"
u 05 90 17 00 00 00 00 00 00;  g
u 05 90 17 00 04 20 ff 04 06;  g
u 05 90 17 00 04 20 ff 04 06;  g
echo "05:$(fm 05 01 01) 4d:$(fm 4d 01 01)"

echo "==== B. DAC -> stop -> I2S"
u 05 90 17 00 04 10 ff ff 06; g
u 05 90 17 00 00 00 00 00 00; g
u 05 90 17 00 04 20 ff 04 06; g

echo "==== C. AUD_PAUS 0x04"
u 05 90 17 00 00 00 00 00 00
w 04 00 01 00; echo "  paus=$(fm 04 01 01)"
u 05 90 17 00 04 20 ff 04 06; g
w 04 00 00 00; echo "  paus=$(fm 04 01 01)"

echo "==== D. multi-bit out"
for o in 30 24 28 22 21 60; do
  u 05 90 17 00 00 00 00 00 00 >/dev/null
  u 05 90 17 00 04 $o ff 04 06; g
done
u 05 90 17 00 00 00 00 00 00

echo "==== E. SoC PCM slave + route"
amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1 || :
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1 || :
rm -f "$W/seg2.raw"
arecord -q -D hw:0,9 -r 48000 -f S16_LE -c 2 -t raw "$W/seg2.raw" >/dev/null 2>&1 &
rec=$!
sleep 1
u 05 90 17 00 04 20 ff 04 06
sleep 1
echo "  gpio(rec): $($O | grep 'PD last')"
u 05 90 17 00 00 00 00 00 00
sleep 1
kill $rec 2>/dev/null || :
wait $rec 2>/dev/null
sz=$(wc -c <"$W/seg2.raw" 2>/dev/null || echo 0)
echo "  raw size=$sz uniq=$(od -An -tx1 -N8192 "$W/seg2.raw" 2>/dev/null | tr -s ' ' '\n' | sort -u | tr '\n' ',' | cut -c1-60)"

echo "==== F. 0xFC6D role/enable around route"
u 05 90 17 00 00 00 00 00 00 >/dev/null
u 05 90 17 00 04 20 ff 04 06
for p in "00 01 01 04" "01 01 01 04" "00 00 01 04" "00 01 00 04" "00 01 01 05"; do
  printf '  6d %-14s -> ' "$p"
  hcitool -i hci0 cmd 3f 006d $p 2>&1 | tail -1 | tr -d '\r'
  g
done

echo "==== final"
echo "05:$(fm 05 01 01) 4d:$(fm 4d 01 01)"
echo FINAL_DONE
