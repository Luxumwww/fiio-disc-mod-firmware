#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
W=/tmp/disc-fm-arc
fm(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tail -1 | tr -d '\r'; }
w(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1; }
u(){ hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tail -1 | tr -d '\r'; }

w 00 00 03; w 01 00 06; w f8 00 2c 00; w 0a 00 74 a4; w 09 00 01
usleep 300000
echo "SNR:$(fm df 01 01)"

amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1

rm -f "$W/s1.raw"
arecord -D hw:0,9 -r 48000 -f S16_LE -c 2 -t raw "$W/s1.raw" >"$W/rec.log" 2>&1 &
rec=$!
sleep 1
echo "A. rec only: $($O | grep 'PD last')"

echo "B. route + bit5 while recording"
u 05 90 17 00 04 20 ff 04 06
w 05 00 20 00
sleep 1
echo "   $($O | grep 'PD last')"
echo "   05=$(fm 05 01 01)"

echo "C. full 0x7C"
w 05 00 7c 00
sleep 1
echo "   $($O | grep 'PD last')"

kill $rec 2>/dev/null
wait $rec 2>/dev/null
echo "rec log: $(cat "$W/rec.log" 2>/dev/null | tail -1)"
echo "raw: $(wc -c <"$W/s1.raw" 2>/dev/null || echo 0)"
echo SLAVE_DONE
