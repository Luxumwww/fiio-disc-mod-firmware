#!/sh
h=$(hcitool con 2>/dev/null | awk '/^  ACL/ {for(j=1;j<=NF;j++) if($j=="handle") {print $(j+1); exit}}')
echo "handle=[$h]"
[ -n "$h" ] || { echo NO_ACL; exit 0; }
hs=$(printf '%04x' "$h")
echo "before4d=$(hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1)"
echo "--- add SCO ---"
hcitool -i hci0 cmd 01 0007 "$hs" 60 00 2>&1 | tail -2
sleep 1
hcitool con
echo "after4d=$(hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1)"
echo "--- setup sync ---"
hcitool -i hci0 cmd 01 0028 "$hs" 00 00 00 00 00 00 00 00 00 00 00 00 60 00 01 03 00 2>&1 | tail -2
sleep 1
hcitool con
echo "after_esco4d=$(hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1)"
echo NOW_DONE
