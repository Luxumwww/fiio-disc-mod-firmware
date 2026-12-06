#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
fm(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tail -1 | tr -d '\r'; }
w(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1; }
u(){ hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tail -1 | tr -d '\r'; }

w 00 00 03; w 01 00 06; w f8 00 2c 00; w 0a 00 74 a4; w 09 00 01
usleep 400000
echo "SNR:$(fm df 01 01)"

echo "== route FM->I2S"
u 05 90 17 00 04 20 ff 04 06

echo "== 0xFC6D enable=1 sweep [E R S C]"
for r in 0 1 2; do
  for s in 0 1 3; do
    for c in 0 1 2 3 4 5; do
      rep=$(hcitool -i hci0 cmd 3f 006d 01 $r $s $c 2>&1 | tail -1 | tr -d '\r')
      g=$($O | grep 'PD last')
      case "$g" in
        *" 2:"*|*" 5:"*) echo "HIT r=$r s=$s c=$c | $rep | $g" ;;
        *) : ;;
      esac
    done
  done
done
echo "sweep done, gpio: $($O | grep 'PD last')"
echo "05:$(fm 05 01 01)"

echo "== 0xFC6D enable=0 (对照)"
hcitool -i hci0 cmd 3f 006d 00 01 03 05 >/dev/null 2>&1
echo "   gpio: $($O | grep 'PD last')"
echo I2S2_DONE
