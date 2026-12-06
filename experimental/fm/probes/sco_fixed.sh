#!/sh
r4d() { hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
echo "=== raw con ==="
hcitool con
h=$(hcitool con 2>/dev/null | tr -d '\t' | awk '/ACL/ && /handle/ {for(j=1;j<=NF;j++) if($j=="handle") {print $(j+1); exit}}')
echo "parsed_handle=[$h]"
[ -n "$h" ] || { echo NO_ACL; exit 0; }
hs=$(printf '%04x' "$h")
echo "before4d=$(r4d)"
echo "=== add SCO (0x0007) ==="
hcitool -i hci0 cmd 01 0007 "$hs" 60 00 2>&1 | tail -2
sleep 1
hcitool con
echo "after_add4d=$(r4d)"
echo "=== setup sync (0x0028) ==="
hcitool -i hci0 cmd 01 0028 "$hs" 00 00 00 00 00 00 00 00 00 00 00 00 60 00 01 03 00 2>&1 | tail -2
sleep 1
hcitool con
echo "after_esco4d=$(r4d)"
sleep 1
echo "final4d=$(r4d)"
echo SCO_FIXED_DONE
