#!/sh
echo "=== current links ==="
hcitool con
echo
h=$(hcitool con 2>/dev/null | awk '/^  ACL/ && /handle/ {for(i=1;i<=NF;i++) if($i=="handle") {print $(i+1); exit}}')
echo "acl_handle=[$h]"
if [ -n "$h" ]; then
    hs=$(printf '%04x' "$h")
    echo "hex handle=$hs"
    echo "=== setup synchronous connection (voice 0x0060 16bit) ==="
    hcitool -i hci0 cmd 01 0028 "$hs" 00 00 00 00 00 00 00 00 00 60 00 01 00 ff 2>&1 | tail -2
    sleep 1
    echo "=== 4d after sco attempt ==="
    hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | tail -1
    echo "=== links now ==="
    hcitool con
else
    echo "no ACL link"
fi
echo STAGE2_DONE
