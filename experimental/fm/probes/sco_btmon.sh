#!/sh
btmon -i hci0 >/tmp/disc-fm-arc/btmon.log 2>&1 &
BP=$!
sleep 1
echo "=== issue add SCO ==="
hcitool -i hci0 cmd 01 0007 0b 00 60 00 2>&1 | tail -2
sleep 3
echo "=== issue setup sync ==="
hcitool -i hci0 cmd 01 0028 0b 00 00 00 00 00 00 00 00 00 00 00 00 60 00 01 03 00 2>&1 | tail -2
sleep 3
kill $BP 2>/dev/null
sleep 0.5
echo "=== btmon: synchronous / sco related ==="
grep -iE 'synchronous|SCO|Sync' /tmp/disc-fm-arc/btmon.log | head -20
echo "=== 4d ==="
hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1
echo BTMON_DONE
