#!/sh
r4d() { hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
aclk() { hcitool con 2>/dev/null | awk '/^  ACL/ {for(j=1;j<=NF;j++) if($j=="handle") {print $(j+1); exit}}'; }
echo "WATCH_START $(date +%H:%M:%S) baseline4d=$(r4d)"
i=0
while [ "$i" -lt 600 ]; do
    h=$(aclk)
    if [ -n "$h" ]; then
        hs=$(printf '%04x' "$h")
        echo "ACL_UP $(date +%H:%M:%S) handle=$h firing SCO"
        hcitool -i hci0 cmd 01 0007 "$hs" 60 00 >/tmp/disc-fm-arc/sco_cl.log 2>&1
        hcitool -i hci0 cmd 01 0028 "$hs" 00 00 00 00 00 00 00 00 00 00 00 00 60 00 01 03 00 >>/tmp/disc-fm-arc/sco_cl.log 2>&1
        sleep 1
        echo "--- con ---"
        hcitool con
        echo "--- sco cmd result ---"
        cat /tmp/disc-fm-arc/sco_cl.log
        echo "after4d=$(r4d)"
        sleep 1
        echo "final4d=$(r4d)"
        exit 0
    fi
    sleep 0.2
    i=$((i + 1))
done
echo "NO_ACL_IN_WINDOW"
