#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ timeout 0.6 hcitool -i hci0 cmd "$@" >/dev/null 2>&1; }
D(){ $O | grep -m1 'PD last' | sed 's/PD last=/ /'; }
hciconfig hci0 up 2>/dev/null
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01; sleep 0.4

echo "== semantics: base b9 b8 b8 b8"
for v in b9b8b8b8 b8b8b8b8 b9b9b8b8 b9b8b9b8 b9b8b8b9; do
  a=$(echo $v | cut -c1-2); b=$(echo $v | cut -c3-4); c=$(echo $v | cut -c5-6); d=$(echo $v | cut -c7-8)
  HC 3f 0061 01 $a $b $c $d
  echo "  $v ->$(D)"
done

echo "== sweep byte2 (0x00-0xff), others b9 b8 _ b8"
for n in $(seq 0 255); do
  h=$(printf "%02x" $n)
  HC 3f 0061 01 b9 b8 $h b8
  r=$(D)
  case "$r" in *" 4:"*) echo "HIT2 $h $r";; esac
done
echo "== sweep byte3 (0x00-0xff), others b9 b8 b8 _"
for n in $(seq 0 255); do
  h=$(printf "%02x" $n)
  HC 3f 0061 01 b9 b8 b8 $h
  r=$(D)
  case "$r" in *" 4:"*) echo "HIT3 $h $r";; esac
done
HC 3f 0061 01 b9 b8 b8 b8
echo SWEEP_DONE
