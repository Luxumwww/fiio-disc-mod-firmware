#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
OBS(){ amixer -c 0 cset name=LO9_MUX LI6 >/dev/null 2>&1
  amixer -c 0 cset name=baic4_fmt I2S >/dev/null 2>&1
  arecord -q -D hw:0,9 -r 48000 -f S16_LE -c 2 -d 2 /tmp/px.wav >/tmp/px.alsa 2>&1 &
  a=$!; sleep 0.3
  $O pcm-listen >/tmp/ol 2>&1 & g=$!; sleep 0.8
  echo "  PD: $($O | grep -m1 'PD last')"
  kill -9 $g 2>/dev/null; kill -9 $a 2>/dev/null
  echo "  guard: $(tr '\n' '|' </tmp/ol)"
  echo "  alsa: $(tr '\n' '|' </tmp/px.alsa)" ; }

hciconfig hci0 up 2>/dev/null
printf '=== S0 baseline\n'; OBS

printf '=== S1 loopback module master\n'
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02; HC 3f 0024 01; OBS

printf '=== S2 FM route I2S 05=6D\n'
HC 3f 0015 00 00 03 >/dev/null; HC 3f 0015 01 00 06 >/dev/null
HC 3f 0015 f8 00 2c 00 >/dev/null
HC 3f 0015 0a 00 74 a4 >/dev/null; HC 3f 0015 09 00 01 >/dev/null; sleep 1
echo "  SNR $(HC 3f 0015 df 01 01)"
echo "  RT  $(HC 3f 008b 05 90 17 00 04 20 ff 04 06)"
HC 3f 0015 05 00 6d >/dev/null; echo "  05  $(HC 3f 0015 05 01 01)"; OBS

printf '=== S3 + mix PCM\n'
HC 3f 008b 05 90 19 02 04 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00; OBS
echo PIN4_DONE
