#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
r(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tail -1 | tr -d '\r'; }
u(){ echo "-- $*"; hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tail -1 | tr -d '\r'; }

hcitool -i hci0 cmd 3f 0015 00 00 03 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 01 00 06 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 f8 00 2c 00 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 0a 00 74 a4 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 09 00 01 >/dev/null 2>&1
hcitool -i hci0 cmd 3f 0015 05 00 5c 00 >/dev/null 2>&1
usleep 400000

echo "before 05: $(r 05 01 01)"
echo "before 03: $(r 03 01 01)"
echo "before 4d: $(r 4d 01 01)"
echo "gpio before: $($O | grep 'PD last')"

u 05 90 17 00 04 20 ff 04 06
usleep 300000
echo "after  05: $(r 05 01 01)"
echo "after  03: $(r 03 01 01)"
echo "after  4d: $(r 4d 01 01)"
echo "gpio after: $($O | grep 'PD last')"

echo "== now I2SPCM master"
for p in "00 01 01 04" "00 01 00 04" "01 01 01 04" "00 01 01 00"; do
  echo "-- 6d $p"
  hcitool -i hci0 cmd 3f 006d $p 2>&1 | tail -1 | tr -d '\r'
  echo "   gpio: $($O | grep 'PD last')"
done

echo "== now 05 re-assert"
hcitool -i hci0 cmd 3f 0015 05 00 5c 00 >/dev/null 2>&1
echo "gpio: $($O | grep 'PD last')"
echo "05: $(r 05 01 01)"
echo "03: $(r 03 01 01)"
echo ROUTE3_DONE
