#!/sh
GO=/tmp/disc-fm-pin25/gpio_observe
wr() { hcitool -i hci0 cmd 3f 00ae 00 "$@" >/dev/null 2>&1 || :; }
fmq() { hcitool -i hci0 cmd 3f 0015 "$@" >/dev/null 2>&1 || :; }
obs() { "$GO" 2>&1 | awk '/PD last/{print}' ; }

echo "=== 基线（PCM2 全 0，I2S 位开）==="
wr 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
fmq 05 00 7c 00
echo "base | $(obs)"

echo "=== b0 x b1 ==="
for b0 in 0 1 2 3; do
  for b1 in 0 1; do
    wr $b0 $b1 00 0D 00 D0 07 00 01 0F 03 00 00 00 00 00
    fmq 05 00 7c 00
    usleep 200000
    echo "b0=$b0 b1=$b1 | $(obs)"
  done
done

echo "=== b0=2 时 b2 变化 ==="
for b2 in 00 01 02 03; do
  wr 02 01 $b2 0D 00 D0 07 00 01 0F 03 00 00 00 00 00
  fmq 05 00 7c 00
  usleep 200000
  echo "b2=$b2 | $(obs)"
done

echo "=== b0=2 b1=1 时 b9 变化 ==="
for b9 in 00 01 02 03; do
  wr 02 01 00 0D 00 D0 07 00 $b9 0F 03 00 00 00 00 00
  fmq 05 00 7c 00
  usleep 200000
  echo "b9=$b9 | $(obs)"
done

echo "=== 恢复 ==="
wr 01 00 00 0D 00 D0 07 00 01 0F 03 00 00 00 00 00
echo "restored | $(obs)"
echo PCM2_SWEEP_DONE
