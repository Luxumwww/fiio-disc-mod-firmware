#!/sh
set -u
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
raw() { printf '%-28s -> ' "$*"; hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | awk '/Event: 0x0e/{getline; sub(/^ +/,""); print; f=1} END{if(!f) print "NO_REPLY"}'; }
echo "== 单字节写法 =="
raw 4d 00 5b
raw 4d 01 01
raw 4d 00 40
echo "== 双字节写法（低字节在前）=="
raw 4d 00 80 00
raw 4d 00 c0 00
raw 4d 00 00 01
raw 4d 01 02
echo "== 写完 0x80 立即再读两次 =="
raw 4d 00 80
raw 4d 01 01
raw 4d 01 01
echo "== 恢复 0x40 后确认 =="
raw 4d 00 40
raw 4d 01 01
echo "== FM 状态仍在? =="
raw 0f 01 01
raw df 01 01
raw 05 01 02
echo MASK_DONE
