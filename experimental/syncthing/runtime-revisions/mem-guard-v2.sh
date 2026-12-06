    free_kb=$(awk '/^MemFree:/ {print $2; exit}' /proc/meminfo 2>/dev/null)
    case $free_kb in ''|*[!0-9]*) free_kb=999999 ;; esac
    if [ "$free_kb" -lt 24576 ]; then
        tick=$((tick + 1))
        if [ "$tick" -ge 60 ]; then
            tick=0
            sync
            echo 1 > /proc/sys/vm/drop_caches 2>/dev/null
        fi
    else
        tick=0
    fi
    tick2=$((tick2 + 1))
    if [ "$tick2" -ge 60 ]; then
        tick2=0
        printf '%s free=%s avail=%s\n' "$(date +%H:%M:%S)" "$free_kb" \
            "$(awk '/^MemAvailable:/ {print $2; exit}' /proc/meminfo 2>/dev/null)" \
            >> "$run/sync-mode.memlog" 2>/dev/null
        if [ "$(wc -l < "$run/sync-mode.memlog" 2>/dev/null || echo 0)" -gt 200 ]; then
            sed -i '1,100d' "$run/sync-mode.memlog" 2>/dev/null
        fi
    fi
