#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
D(){ $O | grep -m1 'PD last' | sed 's/PD last=//'; }
rd(){ devmem $1 32; }
wr(){ devmem $1 32 $2 >/dev/null; }
setfn(){ # bank reg base fixed port D, pin, fn(0-3)
  p=$1; fn=$2; m=$((1<<p)); 
  p1=$(rd 0x10010330); p0=$(rd 0x10010340)
  b1=$(( (fn>>1)&1 )); b0=$(( fn&1 ))
  if [ $b1 -eq 1 ]; then p1=$((p1|m)); else p1=$((p1&~m)); fi
  if [ $b0 -eq 1 ]; then p0=$((p0|m)); else p0=$((p0&~m)); fi
  wr 0x10010330 $p1; wr 0x10010340 $p0
  c=$(rd 0x10010320); wr 0x10010320 $((c & ~m))   # MASK=0 -> function
}
echo "AIC before: CCR=$(rd 0x134d9024) TCFG=$(rd 0x134d9014) TDIV=$(rd 0x134d9018)"
wr 0x134d9024 4
wr 0x134d9018 0x00020001
wr 0x134d9014 0x00020313
echo "AIC after : CCR=$(rd 0x134d9024) TCFG=$(rd 0x134d9014) TDIV=$(rd 0x134d9018)"
for fn in 0 1 2 3; do
  setfn 2 $fn
  setfn 5 $fn
  sleep 0.2
  echo "  PD02 fn=$fn | $(D)"
done
echo "AIC restore"
wr 0x134d9014 0x00020000
wr 0x134d9018 0
echo FN_DONE
