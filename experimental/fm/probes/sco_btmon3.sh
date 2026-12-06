#!/sh
btmon -i hci0 >/tmp/disc-fm-arc/btmon3.log 2>&1 &
BP=$!
sleep 1
echo "=== setup sync esco 0x0380 ==="
hcitool -i hci0 cmd 01 0028 0b 00 00 00 00 00 00 00 00 00 00 00 60 00 02 80 03 2>&1 | tail -3
sleep 4
echo "=== con ==="
hcitool con | tr '\t' ' '
echo "=== 4d ==="
hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1
sleep 1
kill $BP 2>/dev/null
sleep 0.5
echo "=== btmon sync ==="
grep -n -A14 'Setup Synchronous Connection (0x01|0x0028)' /tmp/disc-fm-arc/btmon3.log | tail -18
echo "=== completion ==="
grep -iE 'Synchronous Connection Complete|eSCO|SCO' /tmp/disc-fm-arc/btmon3.log | head -10
echo "=== counters ==="
hciconfig hci0 | grep -E 'RX bytes'
echo ESCO3_DONE
