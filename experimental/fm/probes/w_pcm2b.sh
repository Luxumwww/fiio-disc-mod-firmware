#!/sh
O=/tmp/disc-fm-pin25/gpio_observe
S(){ rm -f /tmp/o1; hcitool -i hci0 cmd "$@" >/tmp/o1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.4; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/o1 | tr -d '\r'; fi; }
G(){ $O | grep 'PD last' | sed 's/.*PD last=//'; }

hciconfig hci0 up 2>/dev/null
S 3f 0015 00 00 03 >/dev/null; S 3f 0015 01 00 06 >/dev/null
S 3f 0015 f8 00 2c 00 >/dev/null; S 3f 0015 0a 00 74 a4 >/dev/null; S 3f 0015 09 00 01 >/dev/null
sleep 1
echo "SNR:$(S 3f 0015 df 01 01)"

echo "== Voice_Setting"
echo "  $(S 03 26 00 60)"
echo "== SCO_PCM_INT (routing=PCM,512k,master,master)"
echo "  $(S 3f 001c 00 02 00 01 01)"

echo "== V1 官方样例 16k mono master"
echo "  pcm2: $(S 3f 00ae 00 00 01 0d 00 d0 07 00 01 0f 01 00 00 00 00 00 00 00 00 01 02 03 04 01 00 00)"
echo "  PD:$(G)"

echo "== V2 48k stereo master (Freq=0x177000,period=5,2slots)"
echo "  pcm2: $(S 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"
echo "  PD:$(G)"

echo "== route FM->I2S"
echo "  route: $(S 3f 008b 05 90 17 00 04 20 ff 04 06)"
sleep 1
echo "  PD:$(G)"
echo "  05:$(S 3f 0015 05 01 01)"

echo "== V4 8k stereo slave (sync opts 00)"
echo "  pcm2: $(S 3f 00ae 00 00 01 00 00 e8 03 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 00 00 00)"
echo "  PD:$(G)"

echo "== V5 op_mode=0 (PCM+master) 48k"
echo "  pcm2: $(S 3f 00ae 00 00 00 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"
echo "  PD:$(G)"

echo "== V6 op_mode=2 48k stereo master"
echo "  pcm2: $(S 3f 00ae 00 00 02 0d 00 70 17 00 01 0f 02 00 00 00 00 00 00 00 00 01 02 03 04 05 05 00)"
echo "  PD:$(G)"
echo PCM2B_DONE
