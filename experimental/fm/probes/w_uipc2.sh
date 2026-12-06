#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
u(){ hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | tr '\n' ' ' | tr -s ' '; }
fmq(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
fmq 05 00 5c 00
test_one(){
  rep=$(u $1)
  g=$($O | grep 'PD last')
  case "$g" in
    *" 2:"*|*" 5:"*) echo "HIT $1 | $rep | $g" ;;
    *) echo "no  $1 | $(echo "$rep" | sed 's/< HCI Command.*HCI Event/HCI Ev/')" ;;
  esac
}

echo "== 1E frames"
for x in 1 2; do
  for y in 0 1 2 3 4 5; do
    test_one "05 90 1e $x $y 00 00"
  done
done
for f in "05 90 1e 00 00 00 00" "05 90 1e ff ff ff ff" "05 90 1e 02 04 f3 00" "05 90 1e 01 04 f3 00"; do
  test_one "$f"
done

echo "== 17 frames (23B)"
for f in \
  "05 90 17 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00" \
  "05 90 17 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ff" \
  "05 90 17 11 22 33 44 55 66 01 00 02 00 00 00 00 00 00 00 00 00 00 00 00" \
  "05 90 17 11 22 33 44 55 66 02 00 01 00 00 00 00 00 00 00 00 00 00 00 00" ; do
  test_one "$f"
done

echo "== 16 frames (22B)"
for f in \
  "05 90 16 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00" \
  "05 90 16 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00" ; do
  test_one "$f"
done

echo "== final gpio"
$O | grep 'PD last'
echo UIPC2_DONE
