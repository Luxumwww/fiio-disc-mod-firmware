#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
fm(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tail -2 | tr '\n' ' '; }
u(){ echo "-- send $*"; hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tail -2 | tr '\n' ' '; echo; }

# ensure FM on
hcitool -i hci0 cmd 3f 0015 00 00 03 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 01 00 06 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 f8 00 2c 00 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 0a 00 74 a4 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 09 00 01 >/dev/null 2>&1
usleep 400000
echo "SNR $(fm df 01 01)"

for aud in 5c 7c fc fe; do
  echo "===== AUD_CTL0 = $aud"
  hcitool -i hci0 cmd 3f 0015 05 00 $aud 00 >/dev/null 2>&1
  for r in "00 04 20 ff 04 06" "00 04 20 04 04 06" "00 04 10 ff ff 06"; do
    u 05 90 17 $r
    echo "   gpio: $($O | grep 'PD last')"
  done
done

echo "===== after: 05 $(fm 05 01 01)"
echo "===== after: 4d $(fm 4d 01 01)"
echo ROUTE2_DONE
