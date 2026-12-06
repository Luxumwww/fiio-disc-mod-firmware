#!/sh
for p in $(ps | grep -E 'w_dump.sh|hcitool' | grep -v grep | awk '{print $1}'); do
  kill -9 "$p" 2>/dev/null || :
done
sleep 1
echo "-- try 0x80000 len 0x10"
hcitool -i hci0 cmd 3f 004d 00 00 08 00 10 2>&1 | tail -2
echo "-- try 0x80000 len 0xf0"
hcitool -i hci0 cmd 3f 004d 00 00 08 00 f0 2>&1 | tail -2
echo KILL2_OK
