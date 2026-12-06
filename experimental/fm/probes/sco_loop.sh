#!/sh
r4d() { hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
i=0
while [ "$i" -lt 20 ]; do
    echo "[$i] con: $(hcitool con 2>/dev/null | tr '\t' ' ' | tr '\n' '|') 4d: $(r4d)"
    sleep 0.5
    i=$((i + 1))
done
echo LOOP_DONE
