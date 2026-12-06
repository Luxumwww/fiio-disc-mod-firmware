#!/sh
for p in $(pidof hcitool 2>/dev/null); do kill -9 "$p" 2>/dev/null || :; done
sleep 1
hciconfig hci0 | head -3
echo KILLED_OK
