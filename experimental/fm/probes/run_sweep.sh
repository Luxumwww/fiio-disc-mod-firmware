#!/bin/sh
cd /tmp/disc-fm-pin25
./gpio_observe scope continuous >/tmp/disc-fm-arc/pins.log 2>&1 &
P=$!
sh /tmp/disc-fm-arc/arc_sweep.sh /tmp/disc-fm-arc sweep "$1" "$2"
kill $P 2>/dev/null || :
echo "PINLINES $(wc -l </tmp/disc-fm-arc/pins.log)"
sed -n '1,8p' /tmp/disc-fm-arc/pins.log
echo "--- last ---"
tail -4 /tmp/disc-fm-arc/pins.log
