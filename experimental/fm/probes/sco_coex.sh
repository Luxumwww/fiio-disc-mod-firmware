#!/sh
echo "before: $(hcitool con | tr '\t' ' ')"
echo "=== FM audio off (0x05=0x00) ==="
hcitool -i hci0 cmd 3f 0015 05 00 01 00 2>&1 | tail -2
echo "read05=$(hcitool -i hci0 cmd 3f 0015 05 01 01 2>&1 | tail -1)"
echo "=== add SCO again (FM off) ==="
hcitool -i hci0 cmd 01 0007 0b 00 00 00 2>&1 | tail -2
sleep 3
echo "con: $(hcitool con | tr '\t' ' ')"
echo "4d=$(hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1)"
echo "counters: $(hciconfig hci0 | grep 'RX bytes')"
echo COEX_DONE
