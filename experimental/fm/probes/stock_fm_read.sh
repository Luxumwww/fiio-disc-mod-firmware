#!/sh
r() { printf 'reg %-10s -> ' "$*"; hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }
echo "=== stock firmware FM read test ==="
r 0a 01 02
r 0f 01 01
r 4d 01 01
r 05 01 02
r df 01 01
r 12 01 02
echo "=== BT link state (host side) ==="
hciconfig hci0 | head -3
