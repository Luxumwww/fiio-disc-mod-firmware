#!/sh
W=/tmp/disc-fm-arc
D='sh /tmp/disc-fm-arc/w_dump.sh'
fm(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tail -1 | tr -d '\r'; }
w(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1; }
u(){ hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tail -1 | tr -d '\r'; }

w 00 00 03; w 01 00 06; w f8 00 2c 00; w 0a 00 74 a4; w 09 00 01
usleep 300000
echo "SNR:$(fm df 01 01)"

echo "[1] stop route -> dump A"
u 05 90 17 00 00 00 00 00 00
usleep 200000
$D 0x200000 0x210000 "$W/rA.hex"

echo "[2] route 20 -> dump B"
u 05 90 17 00 04 20 ff 04 06
usleep 200000
$D 0x200000 0x210000 "$W/rB.hex"

echo "[3] stop -> dump C"
u 05 90 17 00 00 00 00 00 00
usleep 200000
$D 0x200000 0x210000 "$W/rC.hex"
echo RAM3_DONE
