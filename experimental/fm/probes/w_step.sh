#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
fm(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tail -1 | tr -d '\r'; }
w(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1; }
u(){ hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tail -1 | tr -d '\r'; }

w 00 00 03; w 01 00 06; w f8 00 2c 00; w 0a 00 74 a4; w 09 00 01
usleep 400000
echo "SNR:$(fm df 01 01) 05:$(fm 05 01 01)"

echo "== P1: route 20, then 05 in {7c,6c,20,3c,fc,cc}"
u 05 90 17 00 00 00 00 00 00 >/dev/null
u 05 90 17 00 04 20 ff 04 06
echo "   route ok, 05=$(fm 05 01 01)"
for a in 7c 6c 20 3c fc cc; do
  w 05 00 $a 00
  printf '   set05=%s -> read=%s  gpio: %s\n' "$a" "$(fm 05 01 01)" "$($O | grep 'PD last')"
done

echo "== P2: route 30 (I2S|DAC) fresh, then 05"
u 05 90 17 00 00 00 00 00 00 >/dev/null
u 05 90 17 00 04 30 ff 04 06
echo "   route30 -> 05=$(fm 05 01 01)"
for a in 7c fc; do
  w 05 00 $a 00
  printf '   set05=%s -> read=%s  gpio: %s\n' "$a" "$(fm 05 01 01)" "$($O | grep 'PD last')"
done

echo "== P3: 04 then route, 04 variants"
u 05 90 17 00 00 00 00 00 00 >/dev/null
for p in 00 01 02 03; do
  w 04 00 $p 00
  u 05 90 17 00 04 20 ff 04 06
  printf '   paus=%s 05=%s gpio: %s\n' "$p" "$(fm 05 01 01)" "$($O | grep 'PD last')"
done
w 04 00 00 00

echo "== P4: 4d writes after route"
u 05 90 17 00 04 20 ff 04 06
for v in 00 80 a0 c0 e0 ff; do
  w 4d 00 $v 00
  printf '   4d=%s -> %s\n' "$v" "$(fm 4d 01 01)"
done

echo "== P5: 05 slope at fc then route again"
w 05 00 fc 00
u 05 90 17 00 04 20 ff 04 06
echo "   05=$(fm 05 01 01) gpio: $($O | grep 'PD last')"
echo P_DONE
