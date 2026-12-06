#!/system/bin/sh
# Pause phone-side infrastructure scans only while this sender is streaming.
sender=$1
run=/data/local/tmp/disc-direct
module=${0%/*}
case "$sender" in ''|*[!0-9]*) exit 2;; esac

exec 8>"$run/scan.lock"
/data/adb/ksu/bin/busybox flock -x 8 8>&8 || exit 1
born=$(awk '{print $22}' "/proc/$sender/stat" 2>/dev/null)
[ -n "$born" ] || exit 0

lease="$run/scan.lease"
boot=$(cat /proc/sys/kernel/random/boot_id) || exit 1
restore_scanning() {
    [ -f "$lease" ] || return 0
    read -r lease_boot < "$lease"
    if [ "$lease_boot" = "$boot" ]; then
        wifi_status=$(cmd wifi status) || return 1
        case "$wifi_status" in
            'Wifi is enabled'*)
                cmd wifi enable-scanning enabled -h || return 1
                printf 'Wi-Fi scanning restored\n';;
            'Wifi is disabled'*) :;;
            *) return 1;;
        esac
    fi
    rm -f "$lease"
}

# Recover a lease left by a dead worker before taking another one.
restore_scanning || exit 1
trap 'restore_scanning' EXIT
trap 'exit 0' HUP INT TERM

last_update=''
last_audio=0
scan_attempted=0
while [ "$(readlink "/proc/$sender/exe" 2>/dev/null)" = "$module/dwp2-phone" ] &&
      [ "$(awk '{print $22}' "/proc/$sender/stat" 2>/dev/null)" = "$born" ]; do
    link=0; bitrate=0; updated=''
    if [ -r "$run/stream.state" ]; then
        while IFS='=' read -r key value; do
            case "$key" in
                link_ready) link=$value;;
                bitrate_kbps) bitrate=$value;;
                updated_us) updated=$value;;
            esac
        done < "$run/stream.state"
    fi
    read -r uptime remainder < /proc/uptime
    now=${uptime%%.*}
    case "$bitrate" in ''|*[!0-9]*) bitrate=0;; esac
    if [ "$link" = 1 ] && [ "$bitrate" -gt 0 ] &&
       [ -n "$last_update" ] && [ "$updated" != "$last_update" ]; then
        last_audio=$now
    fi
    last_update=$updated

    carrier=0
    read -r carrier < /sys/class/net/wlan0/carrier 2>/dev/null || carrier=0
    if [ "$link" != 1 ] || [ "$carrier" != 1 ] ||
       [ "$last_audio" -eq 0 ] || [ $((now-last_audio)) -ge 4 ]; then
        restore_scanning
        scan_attempted=0
    elif [ "$scan_attempted" = 0 ]; then
        scan_attempted=1
        scanner=$(dumpsys -t 3 wifiscanner | awk '
            /^WifiSingleScanStateMachine:/{found=1;next}
            found&&/^curState=/{print;exit}')
        case "$scanner" in
            curState=IdleState|curState=ScanningState)
                # Record the restore obligation before disabling a system service.
                (umask 077; printf '%s\n' "$boot" > "$lease") || exit 1
                if cmd wifi enable-scanning disabled; then
                    printf 'Wi-Fi scanning paused during audio\n'
                else
                    restore_scanning
                fi;;
        esac
    fi
    sleep 1
done
