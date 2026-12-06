#!/sh
r4d() { hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
h=$(hcitool con 2>/dev/null | awk '/^  ACL/ {for(i=1;i<=NF;i++) if($i=="handle") {print $(i+1); exit}}')
echo "acl_handle=$h"
[ -n "$h" ] || { echo NO_LINK; exit 0; }
hs=$(printf '%04x' "$h")
echo "hex=$hs  before 4d=$(r4d)"
echo "=== add SCO ==="
hcitool -i hci0 cmd 01 0007 "$hs" 60 00 2>&1 | tail -3
sleep 2
hcitool con
echo "after_add 4d=$(r4d)"
echo "=== setup sync ==="
hcitool -i hci0 cmd 01 0028 "$hs" 00 00 00 00 00 00 00 00 00 00 00 00 60 00 01 03 00 2>&1 | tail -3
sleep 2
hcitool con
echo "after_esco 4d=$(r4d)"
echo STAGE5_DONE
