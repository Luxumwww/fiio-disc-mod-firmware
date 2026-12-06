#!/sh
btmon -i hci0 >/tmp/disc-fm-arc/btmon2.log 2>&1 &
BP=$!
sleep 1
echo "=== setup sync 17B ==="
hcitool -i hci0 cmd 01 0028 0b 00 00 00 00 00 00 00 00 00 00 00 60 00 01 03 00 2>&1 | tail -3
sleep 3
echo "=== con ==="
hcitool con | tr '\t' ' '
echo "=== 4d ==="
hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1
sleep 1
kill $BP 2>/dev/null
sleep 0.5
echo "=== btmon ==="
grep -iE 'Synchronous|SCO|Status' /tmp/disc-fm-arc/btmon2.log | head -16
echo "=== counters ==="
hciconfig hci0 | grep -E 'RX bytes'
echo SETUP2_DONE
