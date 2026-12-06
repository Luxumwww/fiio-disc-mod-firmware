for c in nc socat python3 python lua perl busybox; do
  p=$(command -v $c 2>/dev/null)
  echo "$c -> ${p:-none}"
done
echo ---
ls -l /run/blue_bsa 2>/dev/null
echo ---
ps aux | grep -i bsa | grep -v grep | head -5
echo ---
id