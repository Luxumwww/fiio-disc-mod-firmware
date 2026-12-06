#!/sh
rd() {
    hcitool -i hci0 cmd 3f 00ae 01 2>&1 | awk '/Event/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'
}
wr() { hcitool -i hci0 cmd 3f 00ae 00 "$@" 2>&1 | awk '/Event/{getline; sub(/^ +/,""); print; f=1} END{if(!f)print "NO_REPLY"}'; }

echo "=== base read ==="
rd
echo "=== write base verbatim ==="
wr 01 00 00 0D 00 D0 07 00 01 0F 03 00 00 00 00 00
echo "readback: $(rd)"
echo "=== byte0 variants ==="
for v in 00 02 03; do
    wr $v 00 00 0D 00 D0 07 00 01 0F 03 00 00 00 00 00 >/dev/null
    echo "b0=$v -> $(rd)"
done
echo "=== byte1 ==="
wr 01 01 00 0D 00 D0 07 00 01 0F 03 00 00 00 00 00 >/dev/null
echo "b1=01 -> $(rd)"
wr 01 02 00 0D 00 D0 07 00 01 0F 03 00 00 00 00 00 >/dev/null
echo "b1=02 -> $(rd)"
echo "=== byte2 ==="
wr 01 00 01 0D 00 D0 07 00 01 0F 03 00 00 00 00 00 >/dev/null
echo "b2=01 -> $(rd)"
echo "=== byte3 ==="
wr 01 00 00 0C 00 D0 07 00 01 0F 03 00 00 00 00 00 >/dev/null
echo "b3=0C -> $(rd)"
wr 01 00 00 0B 00 D0 07 00 01 0F 03 00 00 00 00 00 >/dev/null
echo "b3=0B -> $(rd)"
echo "=== byte9 ==="
wr 01 00 00 0D 00 D0 07 00 00 0F 03 00 00 00 00 00 >/dev/null
echo "b9=00 -> $(rd)"
wr 01 00 00 0D 00 D0 07 00 02 0F 03 00 00 00 00 00 >/dev/null
echo "b9=02 -> $(rd)"
echo "=== byte13/14 ==="
wr 01 00 00 0D 00 D0 07 00 01 0F 03 00 01 00 00 00 >/dev/null
echo "b13=01 -> $(rd)"
wr 01 00 00 0D 00 D0 07 00 01 0F 03 00 00 01 00 00 >/dev/null
echo "b14=01 -> $(rd)"
echo "=== restore base ==="
wr 01 00 00 0D 00 D0 07 00 01 0F 03 00 00 00 00 00 >/dev/null
echo "final: $(rd)"
echo PCM2_MAP_DONE
