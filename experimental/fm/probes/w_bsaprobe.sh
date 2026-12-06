#!/sh
work=/tmp/disc-fm-arc
cd /tmp/bsa || exit 1
rm -f /tmp/bsa/bsa_snoop.log
setsid /usr/bin/bsa_server -all=0 -d /dev/ttyS0 \
  -p /lib/firmware/bt_bcm/BCM4343A1_001.002.009.0077.0393.hcd \
  -u /run/blue_bsa/ -b /tmp/bsa/bsa_snoop.log >"$work/bsa_out.log" 2>&1 &
sleep 6
echo "--- ps"
ps -ef 2>/dev/null | grep -i bsa | grep -v grep
ps | grep -i bsa | grep -v grep
echo "--- sockets"
netstat -lx 2>/dev/null | head -20
echo "--- socket files"
find /tmp /run / -maxdepth 3 -name 'bt-daemon-socket' 2>/dev/null | head -5
echo "--- out log"
cat "$work/bsa_out.log"
echo "--- snoop"
ls -l /tmp/bsa/bsa_snoop.log
echo "--- tty owner"
ls -l /dev/ttyS0
pkill -f bsa_server 2>/dev/null || :
echo BSA_PROBE_DONE
