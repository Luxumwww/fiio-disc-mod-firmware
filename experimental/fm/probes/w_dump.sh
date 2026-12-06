#!/sh
# usage: w_dump.sh <start_hex> <end_hex> <outfile>
s=$(( $1 ))
e=$(( $2 ))
out=$3
chunk=240
chex=f0
: >"$out"
a=$s
while [ $a -lt $e ]; do
  b0=$((a & 255)); b1=$(((a >> 8) & 255)); b2=$(((a >> 16) & 255)); b3=$(((a >> 24) & 255))
  hex=$(hcitool -i hci0 cmd 3f 004d $b0 $b1 $b2 $b3 $chex 2>/dev/null | awk '/HCI Event/{f=1;next} f' | tr -s ' \r\n\t' '\n' | grep -E '^[0-9A-Fa-f]{2}$' | tail -n +5 | tr -d '\n')
  n=$(printf '%s' "$hex" | wc -c)
  if [ "$n" -lt 480 ]; then
    printf 'SHORT %s %s\n' "$a" "$n" >>"$out"
  fi
  printf '%s\n' "$hex" >>"$out"
  a=$((a + chunk))
done
echo DUMP_DONE >>"$out"
