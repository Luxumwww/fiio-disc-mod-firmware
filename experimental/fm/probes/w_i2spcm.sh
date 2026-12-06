#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
fmq(){ hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
fm(){ hcitool -i hci0 cmd 3f 0015 "$@" 2>&1 | tr '\n' ' ' | tr -s ' '; }

echo "== fm on"
fmq 00 00 03
fmq 01 00 06
fmq f8 00 2c 00
fmq 05 00 5c 00
fmq 0a 00 74 a4
fmq 09 00 01
usleep 400000
echo "FREQ $(fm 0a 01 02)"
echo "SNR  $(fm df 01 01)"
echo "AUD05 $(fm 05 01 01)"
echo "ROUTE4D $(fm 4d 01 01)"
echo "== gpio baseline"
$O | grep 'PD last'

echo "== FC6D sweep"
for e in 1 0; do
  for r in 0 1 2 3; do
    for c in 0 1 2 3 4 5; do
      rep=$(hcitool -i hci0 cmd 3f 006d 00 $e $r $c 2>&1 | tr '\n' ' ' | tr -s ' ')
      g=$($O | grep 'PD last')
      case "$g" in
        *" 2:"*|*" 5:"*) echo "HIT e=$e r=$r c=$c | $rep | $g" ;;
        *) echo "e=$e r=$r c=$c | $rep" ;;
      esac
    done
  done
done
echo "== after: 05 $(fm 05 01 01)"
echo "== after: 4d $(fm 4d 01 01)"
echo "== gpio final"
$O | grep 'PD last'
echo I2SPCM_DONE
