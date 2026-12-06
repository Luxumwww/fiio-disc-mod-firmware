#!/sh
echo "=== features ==="
hciconfig hci0 features | head -8
echo "=== setup sync EV3 only (0x0008) ==="
hcitool -i hci0 cmd 01 0028 0b 00 00 00 00 00 00 00 00 00 00 00 60 00 02 08 00 2>&1 | tail -3
sleep 3
hcitool con | tr '\t' ' '
echo "4d=$(hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1)"
echo EV3_DONE
