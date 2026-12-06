#!/sh
HC(){ rm -f /tmp/h1; hcitool -i hci0 cmd "$@" >/tmp/h1 2>&1 & p=$!; n=0
  while [ $n -lt 4 ]; do sleep 0.35; kill -0 $p 2>/dev/null || break; n=$((n+1)); done
  if kill -0 $p 2>/dev/null; then kill -9 $p; echo TO; else tail -1 /tmp/h1 | tr -d '\r'; fi; }
hciconfig hci0 up 2>/dev/null
echo "== 0xFC7D probes"
for a in "" "00" "01" "02" "03" "00 00" "01 00"; do echo "  7d[$a]: $(HC 3f 007d $a)"; done
echo "== 0xFCB7 probes"
for a in "" "00" "01" "02" "00 00" "01 01"; do echo "  b7[$a]: $(HC 3f 00b7 $a)"; done
echo "== 0xFC7C / 0xFC7E / 0xFCB6 / 0xFCB8 neighbours"
for c in 7c 7e b6 b8; do echo "  $c: $(HC 3f 00$c)"; done
echo P7D_DONE
