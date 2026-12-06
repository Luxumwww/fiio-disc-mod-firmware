#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
u(){ hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | grep -o 'plen [0-9]* .*' | tr -d '\r'; }
fmq(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }

# FM on
fmq 00 00 03
fmq 01 00 06
fmq f8 00 2c 00
fmq 05 00 5c 00
fmq 0a 00 74 a4
fmq 09 00 01
usleep 400000

t(){
  rep=$(u 05 90 17 $1)
  g=$($O | grep 'PD last')
  case "$g" in
    *" 2:"*|*" 5:"*) echo "HIT [$1] -> $rep || $g" ;;
    *) echo "    [$1] -> $rep" ;;
  esac
}

echo "== out=I2S(20)  src=FMRX(00)"
for sf in 02 03 04; do
  for csf in ff 04; do
    for isf in 02 03 04; do
      t "00 $sf 20 $csf $isf 06"
    done
  done
done

echo "== out=DAC(10)"
for sf in 02 03 04; do
  t "00 $sf 10 ff ff 06"
done

echo "== out=BTSCO(04) / FMTX(02)"
t "00 04 04 ff ff 06"
t "00 04 02 ff ff 06"

echo "== eq modes on I2S"
for eq in 00 04 06; do
  t "00 04 20 ff 04 $eq"
done

echo "== stop"
t "00 00 00 00 00 00"
echo "== final gpio"
$O | grep 'PD last'
echo ROUTE_SWEEP_DONE
