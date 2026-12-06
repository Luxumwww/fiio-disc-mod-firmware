#!/bin/sh
O=/tmp/disc-fm-pin25/gpio_observe
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 5 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TIMEOUT; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
T(){ echo "--- $1"; $O "$1" >/tmp/ol 2>&1 & g=$!; sleep 0.7
  echo "   PD: $($O | grep -m1 'PD last')"
  kill -9 $g 2>/dev/null; echo "   out: $(tr '\n' '|' </tmp/ol)"; }
hciconfig hci0 up 2>/dev/null
HC 3f 001c 00 02 00 01 01; HC 3f 006d 01 01 00 02
for h in baic4 baic4_test show_baic4 listen_baic4; do T $h; done
echo HELP_DONE
