#!/bin/sh
u() { printf 'P %-32s -> ' "$*"; hcitool -i hci0 cmd 3f 008b "$@" 2>&1 | awk '/Event: 0x0e/{getline; print}' ; }
u 05 90 17 00 de ad be ef 99
u 00 00 00 00 00 00 00 00 00
u 05 90 17 00 ff ff ff ff ff
u 05 90 16 00 04 20 ff 04 06
u 05 90 00 00 04 20 ff 04 06
u 05 90 17 00 04 20 ff 04
u 05 90 17 00 04 20 ff 04 06
echo "--- reg4d ---"
hcitool -i hci0 cmd 3f 0015 4d 01 01 2>&1 | awk '/Event: 0x0e/{getline; print}'
echo "--- reg05 ---"
hcitool -i hci0 cmd 3f 0015 05 01 02 2>&1 | awk '/Event: 0x0e/{getline; print}'
echo "--- route A2 head ---"
hcitool -i hci0 cmd 3f 00a2 2>&1 | awk '/Event: 0x0e/{getline; print}' | cut -c1-40
