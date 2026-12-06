#!/sh
work=/tmp/disc-fm-arc
mkdir -p "$work"
for d in 4 5 6 7 8 9; do
    f="$work/mic-$d.raw"
    rm -f "$f"
    arecord -q -D hw:0,$d -r 48000 -c 1 -f S16_LE -t raw "$f" >/dev/null 2>&1 &
    pid=$!
    sleep 2
    kill "$pid" 2>/dev/null
    sleep 0.5
    if [ -s "$f" ]; then
        sz=$(wc -c < "$f")
        mx=$(od -An -td2 -v "$f" 2>/dev/null | tr -s ' ' '\n' | grep -v '^$' | awk '{v=$1<0?-$1:$1; if(v>m)m=v} END{print m+0}')
        nz=$(od -An -td2 -v "$f" 2>/dev/null | tr -s ' ' '\n' | grep -v '^$' | awk '$1!=0{c++} END{print c+0}')
        echo "dev=$d size=$sz peak=$mx nonzero=$nz"
    else
        echo "dev=$d EMPTY"
    fi
done
echo MIC_PROBE2_DONE
