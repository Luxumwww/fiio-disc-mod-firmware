#!/sh
r4d() { hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
echo "before: 4d=$(r4d)"
echo "=== add SCO connection (0x0007, voice 0x0060) ==="
hcitool -i hci0 cmd 01 0007 00 00 60 00 2>&1 | tail -2
sleep 2
hcitool con
echo "after_add: 4d=$(r4d)"
echo "=== setup synchronous (0x0028) ==="
hcitool -i hci0 cmd 01 0028 00 00 00 00 00 00 00 00 00 00 00 00 60 00 01 03 00 2>&1 | tail -2
sleep 2
hcitool con
echo "after_esco: 4d=$(r4d)"
sleep 1
echo "final: 4d=$(r4d)"
echo "fm rssi=$(hcitool -i hci0 cmd 3f 0015 0f 01 01 2>&1 | tail -1)"
echo STAGE4_DONE
