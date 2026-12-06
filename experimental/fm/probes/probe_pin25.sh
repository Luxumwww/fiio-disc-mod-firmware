#!/bin/sh
set -eu

work=${1:?expected private RAM log directory}
mode=${2:-probe}
candidate=${3:-}
case "$mode" in probe|scan|full|restore|fixed|analog|rf-quality|digital|bench|capture-pcm|compare-host-pcm|fm-output-route|bsa-fm-pcm|bsa-controller-report|pcm-loopback|pin25|demod|demod2|monitor|hold|mux|mastersweep) ;; *) exit 2 ;; esac
if [ "$(dirname "$work")" != /tmp ] || [ ! -d "$work" ]; then
    exit 2
fi
if [ "$mode" = bench ]; then
    bench_seconds=${3:-90}
    case "$bench_seconds" in
        continuous) ;;
        ''|*[!0-9]*) exit 2 ;;
        *) [ "${#bench_seconds}" -le 3 ] && [ "$bench_seconds" -ge 3 ] &&
               [ "$bench_seconds" -le 120 ] || exit 2 ;;
    esac
fi
stock=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
prefix=/lib/firmware/bt_bcm/BCM4343A1_001.002.009
power=/sys/devices/platform/md_bcmdhd_bt_power/rfkill/rfkill0/state
tty=/dev/ttyS0
loader=/usr/bin/brcm_patchram_plus
child=
monitor=
gpio_table=$work/debugfs/gpio

power_level() {
    awk '/gpio-116 .*bt_reg_on/ { if ($0 ~ /out hi/) print "1"; else if ($0 ~ /out lo/) print "0" }' "$gpio_table"
}

loader_stage() {
    awk '/^received |^Received |reset|[Ll]ine disc|baudrate/ { if (++count < 7) print "  loader:", $0 }' "$1"
    printf '  loader bytes: %s\n' "$(wc -c <"$1")"
}

bounded() (
    seconds=$1
    shift
    "$@" &
    command_pid=$!
    (sleep "$seconds"; kill "$command_pid" 2>/dev/null || :) </dev/null >/dev/null 2>&1 &
    watchdog=$!
    status=0
    wait "$command_pid" || status=$?
    kill "$watchdog" 2>/dev/null || :
    wait "$watchdog" 2>/dev/null || :
    return "$status"
)

load_patch() {
    patch=$1
    if [ -n "$child" ]; then
        case "$(tr '\000' ' ' </proc/"$child"/cmdline 2>/dev/null || :)" in
            *brcm_patchram_plus*' /dev/ttyS0 '*) kill "$child" 2>/dev/null || : ;;
        esac
        wait "$child" 2>/dev/null || :
        child=
    fi
    attempt=0
    while [ -e /sys/class/bluetooth/hci0 ] && [ "$attempt" -lt 20 ]; do
        usleep 100000
        attempt=$((attempt + 1))
    done
    [ ! -e /sys/class/bluetooth/hci0 ] || return 1
    rfkill block 0 || return 1
    usleep 700000
    low=$(power_level)
    rfkill unblock 0 || return 1
    usleep 700000
    high=$(power_level)
    printf '  BT_REG_ON: %s -> %s\n' "${low:-unreadable}" "${high:-unreadable}"
    [ "$low:$high" = '0:1' ] || return 1
    loader_log=$work/${patch##*/}.loader
    nohup setsid "$loader" -d --enable_lpm --enable_hci --no2bytes --tosleep 200000 --baudrate 3000000 \
        --patchram "$patch" "$tty" >"$loader_log" 2>&1 </dev/null &
    child=$!
    attempt=0
    while [ ! -e /sys/class/bluetooth/hci0 ] && [ "$attempt" -lt 200 ]; do
        kill -0 "$child" 2>/dev/null || break
        usleep 100000
        attempt=$((attempt + 1))
    done
    loader_stage "$loader_log"
    [ -e /sys/class/bluetooth/hci0 ] || return 1
    bounded 6 hciconfig hci0 up >"$work/hci-up.log" 2>&1 || return 1
    bounded 2 hciconfig hci0 noscan >/dev/null 2>&1 || :
    version_check=$(bounded 2 hcitool -i hci0 cmd 04 0001 2>&1) || return 1
    printf '%s\n' "$version_check" | awk '/^  01 01 10 00 / { print "BT version:", $0; valid=1 } END { exit !valid }'
}

restore() {
    trap - EXIT HUP INT TERM
    if [ -n "$monitor" ]; then
        kill "$monitor" 2>/dev/null || :
        wait "$monitor" 2>/dev/null || :
    fi
    printf 'Restoring stock %s\n' "${stock##*/}"
    if load_patch "$stock" && bounded 4 hciconfig hci0 down; then
        hciconfig hci0 | grep -E 'UP|DOWN'
        printf 'RESTORED\n'
    else
        printf 'STOCK_HOT_RESTORE_FAILED; rebooting into unmodified stock\n' >&2
        umount "$work/debugfs" || :
        sync
        sleep 2
        reboot
        return
    fi
    umount "$work/debugfs" || :
}

fm_cmd() {
    capture=$(bounded 2 hcitool -i hci0 cmd 3f 0015 "$@" 2>&1) || {
        printf '  FM %s: no reply\n' "$*" >&2
        return 1
    }
    payload=$(printf '%s\n' "$capture" | awk '/^  [[:xdigit:]][[:xdigit:]] 15 FC / { print; exit }')
    if [ "$mode" = probe ] || [ -z "$payload" ]; then
        printf '  FM %s:%s\n' "$*" "${payload:- no matching command-complete}" >&2
    fi
    case "$payload" in
        '  '*\ 15\ FC\ 00\ *) printf '%s\n' "$payload" ;;
        *) return 1 ;;
    esac
}

tune() {
    offset=$(($1 - 64000))
    lo=$(printf '%02x' "$((offset & 255))")
    hi=$(printf '%02x' "$((offset >> 8))")
    fm_cmd 0a 00 "$lo" "$hi" >/dev/null && fm_cmd 09 00 01 >/dev/null
}

scan_band() {
    scan_file=$work/scan.txt
    : >"$scan_file"
    printf 'Scanning FM from 87.5 to 108.0 MHz\n'
    freq=87500
    while [ "$freq" -le 108000 ]; do
        tune "$freq" || return 1
        usleep 110000
        reply=$(fm_cmd 0e 01 02) || return 1
        set -- $reply
        [ "$#" -eq 8 ] || return 1
        carrier=$(printf '%d' "0x$7")
        rssi=$(printf '%d' "0x$8")
        reply=$(fm_cmd 12 01 02) || return 1
        set -- $reply
        [ "$#" -eq 8 ] || return 1
        printf '%s %s %s %s %s\n' "$freq" "$rssi" "$carrier" "$7" "$8" >>"$scan_file"
        freq=$((freq+100))
    done
    best=$(awk '{rssi[NR]=$2; row[NR]=$0} END {for (i=2; i<NR; i++) if (rssi[i]>rssi[i-1] && rssi[i]>=rssi[i+1]) print row[i]}' "$scan_file" |
        sort -k2,2nr | head -8)
    printf 'SCAN_PEAKS kHz RSSI_RAW IF_RAW FLAGS_LOW FLAGS_HIGH\n%s\n' "$best"
    fm_cmd 00 00 03 >/dev/null || return 1
    fm_cmd 14 00 0c >/dev/null || return 1
    printf '%s\n' "$best" | head -5 | while read -r freq rest; do
        [ -n "$freq" ] || continue
        tune "$freq" || return 1
        fm_cmd 02 00 02 >/dev/null || return 1
        usleep 1100000
        printf 'RDS %s kHz\n' "$freq"
        bounded 2 hcitool -i hci0 cmd 3f 0015 80 01 18 | sed -n '/^> HCI Event/,$p' || :
    done
}

scan_full() {
    printf 'requested_khz tuned_khz rssi_raw if_raw flags_low flags_high\n' >"$work/full.txt"
    freq=65000
    while [ "$freq" -le 108000 ]; do
        case "$freq" in
            65000) fm_cmd 01 00 03 >/dev/null || return 1; printf 'Scanning 65.00-75.95 MHz\n' ;;
            76000) printf 'Scanning 76.00-87.45 MHz\n' ;;
            87500) fm_cmd 01 00 02 >/dev/null || return 1; printf 'Scanning 87.50-108.00 MHz\n' ;;
        esac
        tune "$freq" || return 1
        usleep 85000
        reply=$(fm_cmd 0a 01 02) || return 1
        set -- $reply
        [ "$#" -eq 8 ] || return 1
        tuned=$((64000 + 0x$7 + (0x$8 << 8)))
        reply=$(fm_cmd 0e 01 02) || return 1
        set -- $reply
        [ "$#" -eq 8 ] || return 1
        carrier=$((0x$7))
        rssi=$((0x$8))
        reply=$(fm_cmd 12 01 02) || return 1
        set -- $reply
        [ "$#" -eq 8 ] || return 1
        printf '%s %s %s %s %s %s\n' "$freq" "$tuned" "$rssi" "$carrier" "$7" "$8" >>"$work/full.txt"
        if [ "$((freq % 5000))" -eq 0 ]; then printf 'Sampled through %s kHz\n' "$freq"; fi
        freq=$((freq + 50))
    done
    printf 'FULL_SCAN_DONE\n'
}

probe_fixed() {
    # Strongest earlier peak, and a comparison point 300 kHz away. Keep
    # the playback DAC closed; this only enables the radio module output.
    fm_cmd 00 00 03 >/dev/null || return 1
    fm_cmd 01 00 06 >/dev/null || return 1
    fm_cmd 05 00 2c 00 >/dev/null || return 1
    printf 'FM_AUDIO_CTRL %s\n' "$(fm_cmd 05 01 02)"
    printf 'FM_SEARCH_BOUNDARY %s\n' "$(fm_cmd fb 01 04 || :)"
    fm_cmd 14 00 0c >/dev/null || return 1
    for freq in 101700 102000; do
        printf 'FIXED %s kHz\n' "$freq"
        tune "$freq" || return 1
        sleep 1
        printf 'FREQ %s\n' "$(fm_cmd 0a 01 02)"
        fm_cmd 02 00 02 >/dev/null || return 1
        for i in 1 2 3 4 5 6; do
            sleep 1
            printf 'RSSI_IF %s\n' "$(fm_cmd 0e 01 02)"
            printf 'FLAGS %s\n' "$(fm_cmd 12 01 02)"
            bounded 2 hcitool -i hci0 cmd 3f 0015 80 01 18 |
                sed -n '/^> HCI Event/,$p'
        done
    done
    printf 'FIXED_DONE\n'
}

probe_rf_quality() {
    local freq sample frequency snr flags level tuned
    fm_cmd 00 00 03 >/dev/null || return 1
    fm_cmd ab 00 00 >/dev/null || return 1
    fm_cmd 01 00 02 >/dev/null || return 1
    for freq in 102000 101700 102600 105600 106100 93750 96250 101700 102000; do
        tune "$freq" || return 1
        sleep 1
        frequency=$(fm_cmd 0a 01 02) || return 1
        set -- $frequency
        [ "$#" -eq 8 ] || return 1
        tuned=$((64000 + 0x$7 + (0x$8 << 8)))
        [ "$tuned" -eq "$freq" ] || return 1
        for sample in 1 2 3; do
            snr=$(fm_cmd df 01 01) || return 1
            level=$(fm_cmd 0f 01 01) || return 1
            flags=$(fm_cmd 12 01 02) || return 1
            set -- $snr $level $flags
            [ "$#" -eq 22 ] || return 1
            printf 'RF %s kHz SNR_RAW=%d RSSI_RAW=%d FLAGS=%s,%s\n' "$freq" "$((0x${7}))" "$((0x${14}))" "${21}" "${22}"
            usleep 250000
        done
    done
}

probe_analog() (
    # V2.57 DAPM: internal ADC -> BAIC0 capture -> LI2 -> LO5 -> DMA5.
    # No change to any playback control, and LO5 is restored on exit.
    if grep -sq '^state:[[:space:]]*\(RUNNING\|DRAINING\|PREPARED\)' /proc/asound/card0/pcm*/sub0/status; then
        return 1
    fi
    adc_mux=$(amixer -c 0 cget name=LO5_MUX | awk -F= '/: values=/ {print $2}')
    [ "$adc_mux" = 0 ] || return 1
    trap 'amixer -c 0 cset name=LO5_MUX "$adc_mux" >/dev/null || :; fm_cmd 00 00 00 >/dev/null || :' EXIT
    trap 'exit 129' HUP
    trap 'exit 130' INT
    trap 'exit 143' TERM
    amixer -c 0 cset name=LO5_MUX LI2 >/dev/null || return 1
    fm_cmd 01 00 06 >/dev/null || return 1
    tune 101700 || return 1
    sleep 1
    for sample in muted1 unmuted muted2; do
        case "$sample" in
            unmuted) fm_cmd 05 00 1c 00 >/dev/null || return 1 ;;
            *) fm_cmd 05 00 1e 00 >/dev/null || return 1 ;;
        esac
        printf 'ANALOG %s %s\n' "$sample" "$(fm_cmd 05 01 02)"
        bounded 7 arecord -q -D hw:0,5 -r 48000 -c 1 -f S16_LE -d 3 "$work/$sample.wav" || return 1
    done
    printf 'ANALOG_DONE\n'
)

probe_digital() {
    [ -x "$work/gpio_observe" ] || return 1
    fm_cmd 01 00 06 >/dev/null || return 1
    tune 101700 || return 1
    sleep 1
    printf 'FREQ %s\n' "$(fm_cmd 0a 01 02)"
    # A/B/A: hold the station fixed; change only the digital route bit.
    # Observe both the HCI receive counters and the GPIO pads without
    # changing X2000 clock direction or pinmux.
    for sample in off1 on1 off2 on2 off3; do
        case "$sample" in
            on*) route=2c ;;
            *) route=0c ;;
        esac
        fm_cmd 05 00 "$route" 00 >/dev/null || return 1
        readback=$(fm_cmd 05 01 02) || return 1
        case "$readback" in
            *" 05 01 $(printf '%s' "$route" | tr 'a-f' 'A-F') 00 "*) ;;
            *) printf 'FM route readback failed: %s\n' "$readback"; return 1 ;;
        esac
        sleep 1
        printf 'SAMPLE %s %s\n' "$sample" "$readback"
        hciconfig hci0 | grep 'RX bytes'
        for run in 1 2 3; do
            bounded 3 "$work/gpio_observe" || return 1
        done
        sleep 2
        hciconfig hci0 | grep 'RX bytes'
    done
    printf 'DIGITAL_DONE\n'
}

probe_bench() {
    # Only the verified FM route selector is changed. The PCM clock mode
    # stays untouched, so the probe checks what the module actually drives.
    fm_cmd 00 00 03 >/dev/null || return 1
    fm_cmd fb 00 00 00 00 00 >/dev/null || return 1
    fm_cmd 01 00 06 >/dev/null || return 1
    fm_cmd f8 00 40 00 >/dev/null || return 1
    tune 101700 || return 1
    usleep 200000
    reply=$(fm_cmd 0a 01 02) || return 1
    case "$reply" in *' 0A 01 44 93 '*) ;; *) return 1 ;; esac
    fm_cmd 05 00 2c 00 >/dev/null || return 1
    reply=$(fm_cmd 05 01 02) || return 1
    case "$reply" in *' 05 01 2C 00 '*) ;; *) return 1 ;; esac
    if [ "$bench_seconds" = continuous ]; then
        printf 'BENCH_READY 101700 kHz, digital route 0x002c, continuous\n'
        while [ ! -e "$work/stop" ]; do sleep 1; done
    else
        printf 'BENCH_READY 101700 kHz, digital route 0x002c, %s seconds\n' "$bench_seconds"
        remaining=$bench_seconds
        while [ "$remaining" -gt 0 ] && [ ! -e "$work/stop" ]; do
            sleep 1
            remaining=$((remaining - 1))
        done
    fi
    printf 'BENCH_DONE\n'
}

record_pcm() {
    local format=$1 sample=$2 helper=$3 rate=${4:-48000}
    printf 'CAPTURE %s %s\n' "$sample" "$format"
    amixer -c 0 cset name=baic4_fmt "$format" >/dev/null || return 1
    arecord -q -D hw:0,9 -r "$rate" -f S16_LE -c 2 -d 2 "$work/$sample.wav" >"$work/$sample.alsa" 2>&1 &
    recorder=$!
    usleep 300000
    case "$helper" in
        pcm-host-*)
            if [ "$(awk '/^[[:space:]]+mux_pcm[[:space:]]/{print $4}' "$work/debugfs/clk/clk_summary")" != 3072000 ]; then
                printf 'PCM_HOST_CLOCK_RATE_UNEXPECTED\n'
                return 1
            fi
            ;;
    esac
    "$work/gpio_observe" "$helper" &
    guard=$!
    usleep 400000
    "$work/gpio_observe" | sed -n '1p;/^PD /p'
    grep -E '^state|^hw_ptr' /proc/asound/card0/pcm9c/sub0/status
    if ! wait "$guard"; then
        printf 'PCM_GUARD_ABORTED\n'
        return 1
    fi
    guard=
    if [ "$helper" = pcm-listen ]; then kill "$recorder" 2>/dev/null || :; fi
    wait "$recorder" || :
    recorder=
    bytes=$(wc -c <"$work/$sample.wav")
    printf 'PCM_BYTES %s %s\n' "$sample" "$bytes"
    cat "$work/$sample.alsa"
}

prepare_host_pcm() {
    local reply
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 00 00) || return 1
    case "$reply" in *' 1C FC 00 '*) ;; *) return 1 ;; esac
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 006d 01 00 00 02) || return 1
    case "$reply" in *' 6D FC 00 '*) ;; *) return 1 ;; esac
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 001d) || return 1
    printf 'PCM_SHARED_INTERFACE %s\n' "$reply"
    case "$reply" in *' 1D FC 00 00 02 00 00 00 '*) ;; *) return 1 ;; esac
}

probe_pcm_loopback() {
    local reply fill
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 01 01) || return 1
    case "$reply" in *' 1C FC 00 '*) ;; *) return 1 ;; esac
    local i2s=01
    [ "$candidate" != pcm-fill ] || i2s=00
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 006d "$i2s" 01 00 02) || return 1
    case "$reply" in *' 6D FC 00 '*) ;; *) return 1 ;; esac
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 0024 01) || return 1
    printf 'PCM_LOOPBACK %s\n' "$reply"
    case "$reply" in *' 24 FC 00 '*) ;; *) return 1 ;; esac
    if [ "$candidate" = pcm-fill ]; then
        # Change only the three padding bits in each narrowband PCM word.
        for fill in 00 01; do
            reply=$(bounded 2 hcitool -i hci0 cmd 3f 001e 00 00 "$fill" 03 00) || return 1
            printf 'PCM_FILL_%s %s\n' "$fill" "$reply"
            case "$reply" in *' 1E FC 00 '*) ;; *) return 1 ;; esac
            record_pcm DSPA "loopback-fill-$fill" pcm-listen 8000 || return 1
        done
        return
    fi
    record_pcm I2S loopback pcm-listen 8000 || return 1

    if select_module_i2s_pins; then
        record_pcm I2S loopback-default-pins pcm-listen 8000
    fi
}

select_module_i2s_pins() {
    local reply
    # Infineon documents this default I2S pin mapping on some CYW43xx.
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 0061 01 b9 b8 b8 b8) || return 1
    printf 'I2S_PIN_ROUTE %s\n' "$reply"
    case "$reply" in *' 61 FC 00 '*) ;; *) return 1 ;; esac
}

report_bsa_controller() {
    # Broadcom BSA initializes these queries with zero parameter bytes.
    printf 'CONTROLLER_FEATURES\n'
    bounded 2 hcitool -i hci0 cmd 3f 006e || printf 'NO_REPLY\n'
    printf 'AUDIO_ROUTE_INFO\n'
    bounded 2 hcitool -i hci0 cmd 3f 00a2 || printf 'NO_REPLY\n'
}

record_bsa_fm_pcm() {
    local reply route
    prepare_host_pcm || return 1
    fm_cmd 00 00 00 >/dev/null || return 1
    usleep 150000
    fm_cmd 00 00 03 >/dev/null || return 1
    usleep 300000
    printf 'FM_PAGE_BEFORE %s\n' "$(fm_cmd ab 01 01 || :)"
    reply=$(fm_cmd ab 00 00) || return 1
    printf 'FM_RX_PAGE_WRITE %s\n' "$reply"
    reply=$(fm_cmd ab 01 01) || return 1
    printf 'FM_PAGE_AFTER %s\n' "$reply"
    case "$reply" in *' AB 01 00 '*) ;; *) return 1 ;; esac

    # BSA's China region table: 108 MHz upper and 76 MHz lower limits,
    # encoded as little-endian kHz offsets from 64 MHz, upper first.
    fm_cmd 02 00 02 >/dev/null || return 1
    fm_cmd fb 00 e0 ab e0 2e >/dev/null || return 1
    printf 'FM_SEARCH_BOUNDARY %s\n' "$(fm_cmd fb 01 04 || :)"
    fm_cmd 01 00 02 >/dev/null || return 1
    printf 'FM_PCM_SELECTOR %s\n' "$(fm_cmd 4d 01 01 || :)"
    fm_cmd f8 00 32 00 >/dev/null || return 1
    fm_cmd 05 00 5d 00 >/dev/null || return 1
    tune 101700 || return 1
    usleep 200000
    printf 'FM_TUNE %s %s %s\n' "$(fm_cmd 0a 01 02)" "$(fm_cmd 0e 01 02)" "$(fm_cmd 12 01 02)"

    if [ "$candidate" = rockchip-uipc ]; then
        record_bsa_fm_uipc
        return
    fi
    if [ "$candidate" = rockchip-uipc-tone ]; then
        record_bsa_uipc_tone
        return
    fi

    # BSA switches from DAC to I2S. The second recording clears RF mute
    # while leaving the other settings and tuning unchanged.
    for route in 6d 6c; do
        fm_cmd 05 00 "$route" 00 >/dev/null || return 1
        printf 'FM_I2S_ROUTE %s\n' "$(fm_cmd 05 01 02)"
        record_bsa_pcm_route "$route" || return 1
    done
}

set_bsa_fm_uipc_route() {
    local reply
    # UIPC Audio Route Config, FM RX source at 48 kHz, no codec, EQ bypass.
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 008b 05 90 17 00 04 "$1" ff "$2" 06) || return 1
    printf 'FM_UIPC_ROUTE %s\n' "$reply"
    case "$reply" in *' 8B FC 00 05 90 18 00 '*) ;; *) return 1 ;; esac
    usleep 150000
}

station_quality() {
    local snr rssi
    sleep 1
    snr=$(fm_cmd df 01 01) || return 1
    rssi=$(fm_cmd 0f 01 01) || return 1
    printf 'QUALITY %s SNR %s RSSI %s\n' "$1" "$snr" "$rssi"
}

record_station_pcm() {
    fm_cmd 00 00 03 >/dev/null || return 1
    fm_cmd ab 00 00 >/dev/null || return 1
    fm_cmd 01 00 02 >/dev/null || return 1
    tune 106100 || return 1
    station_quality tuned || return 1
    prepare_host_pcm || return 1
    if [ "$candidate" = uipc-pins ]; then
        select_module_i2s_pins || return 1
    fi
    station_quality pcm-configured || return 1
    fm_cmd f8 00 32 00 >/dev/null || return 1
    fm_cmd 05 00 4c 00 >/dev/null || return 1
    station_quality unmuted || return 1
    set_bsa_fm_uipc_route 20 04 || return 1
    station_quality routed || return 1
    record_bsa_pcm_route uipc-106100 || return 1
    station_quality after-capture
}

record_bsa_fm_uipc() {
    local reply
    # Enable the FM block's I2S output as well as the Bluetooth audio route.
    fm_cmd 05 00 6c 00 >/dev/null || return 1
    if set_bsa_fm_uipc_route 20 04; then
        printf 'FM_ROUTE_REGISTER %s\n' "$(fm_cmd 05 01 02)"
        record_bsa_pcm_route uipc-fm-gate || return 1
    fi
    fm_cmd 05 00 4c 00 >/dev/null || return 1

    # The chip has separate PCM hardware. For PCM2 master, enable its sync
    # and 1.536 MHz bit clock and keep the host pins in receive-only mode.
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 00ae 00 00 01 0d 00 70 17 00 01 0f 01 00 00 00 00 00 00 00 00 01 02 03 04 05 00 00) || return 1
    printf 'PCM2_MASTER_SETUP %s\n' "$reply"
    case "$reply" in *' AE FC 00 '*) ;; *) return 1 ;; esac
    set_bsa_fm_uipc_route 20 04 || return 1
    "$work/gpio_observe" | sed -n '/^PD /p'
    record_pcm I2S uipc-pcm2-master pcm-listen || return 1

    # The host sink is a distinct route. Check for HCI data while idle.
    if set_bsa_fm_uipc_route 08 ff; then
        printf 'UIPC_HOST_RX_BEFORE\n'
        hciconfig hci0 | sed -n '/RX bytes/p'
        sleep 2
        printf 'UIPC_HOST_RX_AFTER\n'
        hciconfig hci0 | sed -n '/RX bytes/p'
    fi
}

record_bsa_uipc_tone() {
    local reply
    fm_cmd 05 00 4c 00 >/dev/null || return 1
    set_bsa_fm_uipc_route 20 04 || return 1
    # Mix only the controller's own 1 kHz tone, 400 ms on and 100 ms off.
    reply=$(bounded 2 hcitool -i hci0 cmd 3f 008b 05 90 19 03 04 00 40 00 40 \
        00 01 00 01 e8 03 e8 03 90 01 90 01 64 00 64 00) || return 1
    printf 'UIPC_TONE_MIX %s\n' "$reply"
    case "$reply" in *' 8B FC 00 05 90 1A 00 '*) ;; *) return 1 ;; esac
    record_bsa_pcm_route uipc-tone
}

record_bsa_pcm_route() {
    local route=$1 pins helper reply
    pins=$("$work/gpio_observe" | sed -n '/^PD /p') || return 1
    printf 'FM_CLOCK_BEFORE_CAPTURE %s\n' "$pins"
    case "$pins" in
        *' 2:'*|*' 5:'*) helper=pcm-listen ;;
        *)
            reply=$(bounded 2 hcitool -i hci0 cmd 3f 001d) || return 1
            case "$reply" in *' 1D FC 00 00 02 00 00 00 '*) ;; *) return 1 ;; esac
            helper=pcm-host-clock
            ;;
    esac
    record_pcm I2S "bsa-rx-$route" "$helper"
}

record_fm_output_routes() {
    local setting reply pins helper
    prepare_host_pcm || return 1
    case "$candidate" in
        '') set -- lg-fm-init pcm2-slave ;;
        fm-last) set -- fm-last ;;
        data-pull)
            record_pcm I2S pd04-pull-on pcm-host-clock &&
                record_pcm I2S pd04-pull-off pcm-host-no-data-pull
            return ;;
        *) return 1 ;;
    esac
    for setting do
        case "$setting" in
            lg-fm-init)
                # Spirit2's LG FM audio initialization. Only used with the eLG patch.
                reply=$(bounded 3 hcitool -i hci0 cmd 3f 0000 f3 88 01 02 05) || :
                printf 'LG_FM_INIT %s\n' "$reply"
                case "$reply" in *' 00 FC 00 '*|*' 00 01 00 FC '*) ;; *) continue ;; esac
                ;;
            pcm2-slave)
                # Infineon AN214937 PCM2_Setup, slave I2S at 1.536 MHz.
                reply=$(bounded 3 hcitool -i hci0 cmd 3f 00ae 00 00 01 00 00 70 17 00 01 0f 01 00 00 00 00 00 00 00 00 01 02 03 04 05 00 00) || :
                printf 'PCM2_SETUP %s\n' "$reply"
                case "$reply" in *' AE FC 00 '*) ;; *) continue ;; esac
                ;;
            fm-last)
                # Apply the FM route after the shared SCO setup. Broadcom's
                # host library avoids reconfiguring the shared pins during FM.
                fm_cmd 00 00 00 >/dev/null || return 1
                usleep 150000
                fm_cmd 00 00 03 >/dev/null || return 1
                fm_cmd fb 00 00 00 00 00 >/dev/null || return 1
                fm_cmd 01 00 06 >/dev/null || return 1
                fm_cmd f8 00 40 00 >/dev/null || return 1
                tune 101700 || return 1
                fm_cmd 05 00 2c 00 >/dev/null || return 1
                ;;
        esac
        printf 'FM_ROUTING_STATUS %s %s %s\n' "$(fm_cmd 05 01 02)" "$(fm_cmd 4d 01 01 || :)" "$(fm_cmd fb 01 04 || :)"
        pins=$("$work/gpio_observe" | sed -n '/^PD /p') || return 1
        printf 'FM_CLOCK_BEFORE_CAPTURE %s\n' "$pins"
        case "$pins" in
            *' 2:'*|*' 5:'*) helper=pcm-listen ;;
            *)
                reply=$(bounded 2 hcitool -i hci0 cmd 3f 001d) || return 1
                case "$reply" in *' 1D FC 00 00 02 00 00 00 '*) ;; *) return 1 ;; esac
                helper=pcm-host-clock
                ;;
        esac
        record_pcm I2S "$setting" "$helper" || return 1
    done
}

probe_pcm() (
    [ -x "$work/gpio_observe" ] || return 1
    for pin in 98 100 101; do
        grep -q "^pin $pin .* (MUX UNCLAIMED) (GPIO UNCLAIMED)" "$work/debugfs/pinctrl/10010000.pinctrl/pinmux-pins" || return 1
    done
    if grep -sq '^state:' /proc/asound/card0/pcm*/sub0/status; then return 1; fi
    [ "$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')" = 0 ] || return 1
    fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')
    [ "$fmt" = 2 ] || return 1
    recorder=
    guard=
    trap 'if [ -n "$guard" ]; then kill "$guard" 2>/dev/null || :; wait "$guard" || :; fi;
          if [ -n "$recorder" ]; then kill "$recorder" 2>/dev/null || :; wait "$recorder" || :; fi;
          amixer -c 0 cset name=LO9_MUX 0 >/dev/null || :;
          amixer -c 0 cset name=baic4_fmt "$fmt" >/dev/null || :' EXIT
    trap 'exit 129' HUP
    trap 'exit 130' INT
    trap 'exit 143' TERM
    amixer -c 0 cset name=LO9_MUX LI6 >/dev/null || return 1
    if [ "$mode" = pcm-loopback ]; then
        probe_pcm_loopback
        return
    fi
    if [ "$mode:$candidate" = bsa-fm-pcm:uipc-station ] || [ "$mode:$candidate" = bsa-fm-pcm:uipc-pins ]; then
        record_station_pcm
        return
    fi
    if [ "$mode" = bsa-fm-pcm ]; then
        record_bsa_fm_pcm
        return
    fi
    # Use the FM digital output initialization observed by Spirit2.
    fm_cmd 00 00 03 >/dev/null || return 1
    fm_cmd fb 00 00 00 00 00 >/dev/null || return 1
    fm_cmd 01 00 06 >/dev/null || return 1
    fm_cmd f8 00 40 00 >/dev/null || return 1
    tune 101700 || return 1
    audio_route=6c
    expected_route=6C
    case "$mode" in
        compare-host-pcm|fm-output-route) audio_route=2c; expected_route=2C ;;
    esac
    fm_cmd 05 00 "$audio_route" 00 >/dev/null || return 1
    reply=$(fm_cmd 05 01 02) || return 1
    case "$reply" in *" 05 01 $expected_route 00 "*) ;; *) return 1 ;; esac
    printf 'PCM_ROUTE %s\n' "$reply"
    printf 'PCM_SELECTOR %s\n' "$(fm_cmd 4d 01 01 || :)"
    printf 'FM_SEARCH_BOUNDARY %s\n' "$(fm_cmd fb 01 04 || :)"
    printf 'PCM_GAIN %s\n' "$(fm_cmd f8 01 02 || :)"
    printf 'PCM_TUNE %s %s\n' "$(fm_cmd 0a 01 02)" "$(fm_cmd 0e 01 02)"
    case "$mode" in
        compare-host-pcm)
            prepare_host_pcm && record_pcm I2S "${patch##*/}" pcm-host-clock
            return ;;
        fm-output-route)
            record_fm_output_routes
            return ;;
    esac
    for setting in route-44 shared-interface-master; do
        case "$setting" in
            route-44)
                # 0x44 is the other observed Broadcom PCM selector default.
                fm_cmd 4d 00 44 >/dev/null || return 1
                reply=$(fm_cmd 4d 01 01) || return 1
                printf 'PCM_SELECTOR_AFTER_WRITE %s\n' "$reply"
                case "$reply" in *' 4D 01 44 '*) ;; *) continue ;; esac
                ;;
            shared-interface-master)
                # This vendor command is documented for the shared SCO I2S
                # interface. Its effect on FM has to be established on DISC.
                reply=$(bounded 2 hcitool -i hci0 cmd 3f 006d 01 01 00 01) || return 1
                printf '%s\n' "$reply"
                case "$reply" in *' 6D FC 00'*) ;; *) continue ;; esac
                ;;
        esac
        record_pcm I2S "$setting" pcm-listen || return 1
        if [ "$bytes" -gt 44 ]; then
            printf 'PCM_CAPTURE_DONE\n'
            return 0
        fi
    done
    printf 'PCM_NO_DATA\n'
)

dump_fm_regs() {
    label=$1
    for reg in 00 01 02 04 05 06 07 08 09 0a 0b 0e 0f 10 12 13 14 1e 28 4d f8 fb fd fe; do
        printf '%s REG %s %s\n' "$label" "$reg" "$(fm_cmd "$reg" 01 01 2>/dev/null || echo NO_REPLY)"
    done
}

pin25_bytes() {
    file=$1
    if [ ! -s "$file" ]; then printf '  %s MISSING\n' "$file"; return 0; fi
    bytes=$(wc -c <"$file")
    printf '  %s bytes=%s\n' "$file" "$bytes"
    if [ "$bytes" -gt 44 ]; then
        printf '  head_bytes: %s\n' "$(dd if="$file" bs=1 skip=44 count=4096 2>/dev/null |
            od -An -v -tx1 | tr -s ' ' '\n' | sed '/^$/d' | sort -u | tr '\n' ' ')"
    fi
}

pin25_record() {
    sample=$1 helper=$2
    printf 'CAPTURE %s helper=%s\n' "$sample" "$helper"
    printf '  pins_idle: %s\n' "$("$work/gpio_observe" 2>/dev/null | sed -n '/^PD /p')"
    bounded 8 arecord -q -D hw:0,9 -r 48000 -f S16_LE -c 2 -d 2 "$work/$sample.wav" >"$work/$sample.alsa" 2>&1 &
    recorder=$!
    usleep 300000
    "$work/gpio_observe" "$helper" >"$work/$sample.pins" 2>&1 &
    guard=$!
    usleep 700000
    sed -n '/^PD /p' "$work/$sample.pins" 2>/dev/null
    grep -E '^state|^hw_ptr' /proc/asound/card0/pcm9c/sub0/status 2>/dev/null
    wait "$guard" 2>/dev/null || :
    guard=
    wait "$recorder" 2>/dev/null || :
    recorder=
    pin25_bytes "$work/$sample.wav"
    sed -n '1,4p' "$work/$sample.alsa" 2>/dev/null
}

probe_pin25() {
    local old_mux
    fm_cmd 00 00 00 >/dev/null || :
    usleep 150000
    printf 'STAGE1_ROUTE_REGISTER_WRITES\n'
    for val in 44 04 c4 40; do
        fm_cmd 4d 00 "$val" >/dev/null || :
        printf '  write48_%s read %s\n' "$val" "$(fm_cmd 4d 01 01 || :)"
    done
    printf '  write2byte_0044 read %s\n' "$(fm_cmd 4d 00 44 00 >/dev/null 2>&1 || :; fm_cmd 4d 01 02 || :)"

    fm_cmd 00 00 03 >/dev/null || return 1
    usleep 250000
    fm_cmd fb 00 00 00 00 00 >/dev/null || :
    fm_cmd 01 00 06 >/dev/null || :
    fm_cmd f8 00 40 00 >/dev/null || :
    tune 101700 || return 1
    usleep 200000
    printf 'STAGE2_TUNED %s %s\n' "$(fm_cmd 0a 01 02)" "$(fm_cmd 0e 01 02)"
    printf 'STAGE3_REGS_BEFORE\n'
    dump_fm_regs before
    printf 'STAGE3_REGS_END\n'

    old_mux=$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')
    amixer -c 0 cset name=LO9_MUX LI6 >/dev/null || :
    old_fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')
    amixer -c 0 cset name=baic4_fmt I2S >/dev/null || :

    # Module is clock master on the shared PCM interface; X2000 stays slave.
    fm_cmd 05 00 6c 00 >/dev/null || :
    printf 'STAGE4_CTL0 %s SELECTOR %s CTL1 %s\n' "$(fm_cmd 05 01 02)" "$(fm_cmd 4d 01 01 || :)" "$(fm_cmd 06 01 02 || :)"
    bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 01 01
    bounded 2 hcitool -i hci0 cmd 3f 006d 01 00 00 02
    pin25_record module-master-6c pcm-listen

    fm_cmd 05 00 7c 00 >/dev/null || :
    printf 'STAGE5_CTL0 %s\n' "$(fm_cmd 05 01 02)"
    pin25_record module-master-7c pcm-listen

    # Host is clock master again, both DAC and I2S route bits set.
    bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 00 00
    bounded 2 hcitool -i hci0 cmd 3f 006d 01 00 00 02
    fm_cmd 05 00 7c 00 >/dev/null || :
    pin25_record host-master-7c pcm-host-clock

    fm_cmd 05 00 2c 00 >/dev/null || :
    pin25_record host-master-2c pcm-host-clock

    printf 'STAGE9_REGS_AFTER\n'
    dump_fm_regs after
    printf 'STAGE9_REGS_END\n'
    amixer -c 0 cset name=baic4_fmt "$old_fmt" >/dev/null || :
    amixer -c 0 cset name=LO9_MUX "$old_mux" >/dev/null || :
    printf 'PIN25_DONE\n'
}

fm_u8() {
    r=$(fm_cmd "$1" 01 01 2>/dev/null) || { printf 'NA'; return 0; }
    set -- $r
    [ "$#" -ge 7 ] || { printf 'NA'; return 0; }
    printf '%02X' "$((0x$7))"
}

fm_u16() {
    r=$(fm_cmd "$1" 01 02 2>/dev/null) || { printf 'NA'; return 0; }
    set -- $r
    [ "$#" -ge 8 ] || { printf 'NA'; return 0; }
    printf '%04X' "$((0x$7 + (0x$8 << 8)))"
}

fm_bytes() {
    r=$(fm_cmd "$1" 01 "$2" 2>/dev/null) || { printf 'NA'; return 0; }
    set -- $r
    shift 4
    printf '%s' "$*"
}

probe_demod() {
    local f i
    fm_cmd 00 00 03 >/dev/null || :
    fm_cmd 01 00 06 >/dev/null || :
    fm_cmd f8 00 2c 00 >/dev/null || :
    printf 'DEMOD chk AUD_CTL0=%s PAUSE_CFG=%s REG06=%s\n' "$(fm_u16 05)" "$(fm_u16 04)" "$(fm_u16 06)"
    for f in 101700 106100 105600 102000 100000 93750; do
        tune "$f" || { printf 'DEMOD %s TUNE_FAILED\n' "$f"; continue; }
        usleep 800000
        printf 'DEMOD %s FREQ=%s IF=%s RSSI=%s SNR=%s\n' "$f" "$(fm_u16 0a)" "$(fm_u16 0e)" "$(fm_u8 0f)" "$(fm_u8 df)"
        fm_cmd 02 00 02 >/dev/null || :
        i=0
        while [ "$i" -lt 6 ]; do
            printf '  FLAG %s t%s L=%s H=%s\n' "$f" "$i" "$(fm_u8 12)" "$(fm_u8 13)"
            usleep 400000
            i=$((i + 1))
        done
        printf '  RDS0 %s\n' "$(fm_bytes 80 0c)"
        usleep 600000
        printf '  RDS1 %s\n' "$(fm_bytes 80 0c)"
    done
    printf 'DEMOD_DONE\n'
}

probe_demod2() {
    local f i
    fm_cmd 00 00 03 >/dev/null || :
    fm_cmd ab 00 00 >/dev/null || :
    fm_cmd 01 00 02 >/dev/null || :
    fm_cmd f8 00 40 00 >/dev/null || :
    fm_cmd 05 00 02 00 >/dev/null || :
    printf 'DEMOD2 chk CTL0=%s CTL1=%s PAGE=%s\n' "$(fm_u16 05)" "$(fm_u16 06)" "$(fm_u8 ab)"
    for f in 101700 106100 93750 102000; do
        tune "$f" || { printf 'DEMOD2 %s TUNE_FAILED\n' "$f"; continue; }
        usleep 900000
        i=0
        while [ "$i" -lt 5 ]; do
            printf 'DEMOD2 %s t%s SNR=%s RSSI=%s IF=%s FLG0=%s FLG1=%s\n' "$f" "$i" \
                "$(fm_u8 df)" "$(fm_u8 0f)" "$(fm_u16 0e)" "$(fm_u16 12)" "$(fm_u16 13)"
            usleep 350000
            i=$((i + 1))
        done
    done
    printf 'DEMOD2_DONE\n'
}

probe_monitor() {
    local i t snr rssi f0 f1
    tune 106100 || return 1
    fm_cmd 02 00 02 >/dev/null || :
    fm_cmd f8 00 40 00 >/dev/null || :
    fm_cmd 05 00 02 00 >/dev/null || :
    printf 'MONITOR start freq=106100 samples=200 interval=400ms\n'
    i=0
    while [ "$i" -lt 200 ]; do
        snr=$(fm_u8 df)
        rssi=$(fm_u8 0f)
        f0=$(fm_u16 12)
        f1=$(fm_u16 13)
        t=$((i * 4 / 10))
        printf 'MON %ss SNR=%s RSSI=%s FLG0=%s FLG1=%s\n' "$t" "$snr" "$rssi" "$f0" "$f1"
        usleep 400000
        i=$((i + 1))
    done
    printf 'MONITOR_DONE\n'
}

probe_hold() {
    local i old_mux old_fmt
    fm_cmd 00 00 03 >/dev/null || :
    fm_cmd fb 00 00 00 00 00 >/dev/null || :
    fm_cmd 01 00 06 >/dev/null || :
    fm_cmd f8 00 40 00 >/dev/null || :
    tune 106100 || return 1
    old_mux=$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')
    old_fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')
    amixer -c 0 cset name=LO9_MUX LI6 >/dev/null || :
    amixer -c 0 cset name=baic4_fmt I2S >/dev/null || :
    bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 00 00
    bounded 2 hcitool -i hci0 cmd 3f 006d 01 00 00 02
    arecord -q -D hw:0,9 -r 48000 -f S16_LE -c 2 -d 260 -t raw /dev/null >/dev/null 2>&1 &
    recorder=$!
    usleep 300000
    "$work/gpio_observe" pcm-host-clock >/dev/null 2>&1 || :
    fm_cmd 05 00 7c 00 >/dev/null || :
    printf 'HOLD_READY 106100 kHz CTL0=%s, X2000 PCM master, pin25 watch window\n' "$(fm_u16 05)"
    i=0
    while [ "$i" -lt 38 ]; do
        printf 'HOLD %ss CTL0=%s FLG0=%s SNR=%s RSSI=%s\n' "$((i * 6))" "$(fm_u16 05)" "$(fm_u16 12)" "$(fm_u8 df)" "$(fm_u8 0f)"
        sleep 6
        i=$((i + 1))
    done
    kill "$recorder" 2>/dev/null || :
    recorder=
    amixer -c 0 cset name=baic4_fmt "$old_fmt" >/dev/null || :
    amixer -c 0 cset name=LO9_MUX "$old_mux" >/dev/null || :
    printf 'HOLD_DONE\n'
}

probe_mux() {
    local cfg old_mux old_fmt
    fm_cmd 00 00 03 >/dev/null || :
    fm_cmd fb 00 00 00 00 00 >/dev/null || :
    fm_cmd 01 00 06 >/dev/null || :
    fm_cmd f8 00 40 00 >/dev/null || :
    tune 106100 || return 1
    old_mux=$(amixer -c 0 cget name=LO9_MUX | awk -F= '/: values=/ {print $2}')
    old_fmt=$(amixer -c 0 cget name=baic4_fmt | awk -F= '/: values=/ {print $2}')
    amixer -c 0 cset name=LO9_MUX LI6 >/dev/null || :
    amixer -c 0 cset name=baic4_fmt I2S >/dev/null || :
    fm_cmd 05 00 7c 00 >/dev/null || :
    printf 'MUX start FLG0=%s SNR=%s\n' "$(fm_u16 12)" "$(fm_u8 df)"
    for cfg in "00 02 00 00 00" "00 03 00 00 00" "00 04 00 00 00" "00 01 00 00 00" "00 02 00 00 01"; do
        set -- $cfg
        printf 'MUX cfg=%s\n' "$cfg"
        bounded 2 hcitool -i hci0 cmd 3f 001c "$1" "$2" "$3" "$4" "$5"
        bounded 2 hcitool -i hci0 cmd 3f 006d 01 00 00 02
        pin25_record "mux-$1-$2-$3-$4-$5" pcm-host-clock
    done
    amixer -c 0 cset name=baic4_fmt "$old_fmt" >/dev/null || :
    amixer -c 0 cset name=LO9_MUX "$old_mux" >/dev/null || :
    printf 'MUX_DONE\n'
}

probe_mastersweep() {
    local cfg
    fm_cmd 00 00 03 >/dev/null || :
    fm_cmd fb 00 00 00 00 00 >/dev/null || :
    fm_cmd 01 00 06 >/dev/null || :
    fm_cmd f8 00 40 00 >/dev/null || :
    tune 106100 || return 1
    fm_cmd 05 00 6c 00 >/dev/null || :
    printf 'MST start CTL0=%s SNR=%s\n' "$(fm_u16 05)" "$(fm_u8 df)"
    for cfg in "01 00 00 00" "01 00 00 01" "01 00 00 02" "01 00 00 03" "01 01 00 02" "01 00 01 02"; do
        set -- $cfg
        bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 01 01
        bounded 2 hcitool -i hci0 cmd 3f 006d "$1" "$2" "$3" "$4"
        usleep 300000
        printf 'MST 6d=%s edges: %s\n' "$cfg" "$("$work/gpio_observe" 2>/dev/null | sed -n '/^PD /p')"
    done
    bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 01 01
    bounded 2 hcitool -i hci0 cmd 3f 006d 01 01 00 02
    bounded 2 hcitool -i hci0 cmd 3f 0024 01
    usleep 400000
    printf 'MST loopback edges: %s\n' "$("$work/gpio_observe" 2>/dev/null | sed -n '/^PD /p')"
    bounded 2 hcitool -i hci0 cmd 3f 001c 00 02 00 00 00
    printf 'MST_DONE\n'
}

probe() (
    if [ "$mode" = pcm-loopback ]; then
        probe_pcm
        return
    fi
    if [ "$mode" = bsa-controller-report ]; then
        report_bsa_controller
        return
    fi
    if ! fm_cmd 00 00 01 >/dev/null; then
        printf 'FM_POWER_UNAVAILABLE\n'
        fm_cmd 00 01 01 >/dev/null || :
        fm_cmd 00 00 00 >/dev/null || :
        return 0
    fi
    trap 'fm_cmd 00 00 00 >/dev/null || :' EXIT
    usleep 150000
    fm_cmd 00 00 01 >/dev/null || return 0
    response=$(fm_cmd 00 01 01) || return 0
    case "$response" in
        '  '*\ 15\ FC\ 00\ 00\ 01\ 01\ *) ;;
        *) printf 'FM_POWER_NOT_CONFIRMED\n'; return 0 ;;
    esac
    printf 'FM_POWER_OK\n'
    fm_cmd 05 00 02 00 >/dev/null || return 0
    fm_cmd 10 00 00 00 >/dev/null || return 0
    fm_cmd 01 00 02 >/dev/null || return 0
    case "$mode" in
        scan) scan_band; return ;;
        full) scan_full; return ;;
        fixed) probe_fixed; return ;;
        analog) probe_analog; return ;;
        digital) probe_digital; return ;;
        rf-quality) probe_rf_quality; return ;;
        bench) probe_bench; return ;;
        pin25) probe_pin25; return ;;
        demod) probe_demod; return ;;
        demod2) probe_demod2; return ;;
        monitor) probe_monitor; return ;;
        hold) probe_hold; return ;;
        mux) probe_mux; return ;;
        mastersweep) probe_mastersweep; return ;;
        capture-pcm|compare-host-pcm|fm-output-route|bsa-fm-pcm) probe_pcm; return ;;
    esac
    for freq in 88100 89500 93100 95900 98500 101100 103700 105700 107700; do
        tune "$freq" || return 0
        usleep 180000
        freq_reply=$(fm_cmd 0a 01 02) || return 0
        flags=$(fm_cmd 12 01 02) || return 0
        rssi=$(fm_cmd 0f 01 01) || return 0
        printf 'TUNE %s kHz FREQ:%s FLAGS:%s RSSI:%s\n' "$freq" "$freq_reply" "$flags" "$rssi"
    done
)

[ "$(cat "$power")" = 1 ]
for live in bluetoothd bluetoothd-cover bluealsa; do
    if pidof "$live" >/dev/null; then exit 3; fi
done
if [ "$mode" = restore ]; then
    if [ -e /sys/class/bluetooth/hci0 ] || pidof brcm_patchram_plus >/dev/null; then exit 4; fi
else
    hciconfig hci0 | grep -q DOWN
    [ "$(hcitool con | wc -l)" -eq 1 ]
    set -- $(pidof brcm_patchram_plus)
    [ "$#" -eq 1 ]
    child=$1
    original=$(tr '\000' ' ' </proc/"$child"/cmdline)
    case "$original" in
        *brcm_patchram_plus*" --patchram $stock $tty "*) ;;
        *) exit 4 ;;
    esac
fi

mkdir -p "$work/debugfs"
umount "$work/debugfs" 2>/dev/null || :
mount -t debugfs debugfs "$work/debugfs"
if [ "$(power_level)" != 1 ]; then
    umount "$work/debugfs"
    exit 5
fi

trap 'restore' EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
[ "$mode" != restore ] || exit 0
set -- "$prefix.0077.0393.hcd"
if [ "$mode" = compare-host-pcm ]; then
    case "$candidate" in
        '') set -- "$prefix.0122.0482.hcd" "$prefix.1010.1030.hcd" ;;
        ap6212-0034)
            # Board vendor package: BCM43438A1 26 MHz AP6212A1_CL1.
            vendor_patch=$work/ap6212-a1-0034.hcd
            [ "$(sha256sum "$vendor_patch" | awk '{print $1}')" = d396912aa4efa7e0ea93dc6b63b1088619b59676ab53404d14fe79f5c71a5da0 ] || exit 2
            set -- "$vendor_patch"
            ;;
        *) exit 2 ;;
    esac
elif [ "$mode" = bsa-controller-report ] || [ "$mode:$candidate" = bsa-fm-pcm:rockchip-sdk ] ||
     [ "$mode:$candidate" = bsa-fm-pcm:rockchip-uipc ] || [ "$mode:$candidate" = bsa-fm-pcm:rockchip-uipc-tone ]; then
    # Rockchip SDK mirror: BCM43438A1 26 MHz AP6212A1_CL1 BT4.0 OTP-BD.
    sdk_patch=$work/rockchip-sdk-ap6212a1.hcd
    [ "$(sha256sum "$sdk_patch" | awk '{print $1}')" = a2a70c44882356a459aae0f8fee4896de801050030316cb6dbc6e9df4fc045ed ] || exit 2
    if [ "$mode" = bsa-controller-report ]; then
        set -- "$stock" "$@" "$sdk_patch"
    else
        set -- "$sdk_patch"
    fi
fi
for patch do
    printf '\nTesting %s\n' "${patch##*/}"
    if ! load_patch "$patch"; then
        if [ "$mode" != probe ] && [ "$mode" != scan ]; then
            mv "$work/${patch##*/}.loader" "$work/${patch##*/}.first-loader"
            printf 'Retrying candidate after a complete BT reset\n'
            if ! load_patch "$patch"; then printf 'PATCH_LOAD_FAILED\n'; break; fi
        else
            printf 'PATCH_LOAD_FAILED\n'
            break
        fi
    fi
    if [ "$mode" != full ]; then
        btmon -i hci0 >"$work/${patch##*/}.hci" 2>&1 </dev/null &
        monitor=$!
    fi
    usleep 150000
    probe || printf 'FM_PROBE_FAILED\n'
    if [ -n "$monitor" ]; then
        kill "$monitor" 2>/dev/null || :
        wait "$monitor" 2>/dev/null || :
        monitor=
    fi
    bounded 4 hciconfig hci0 down || break
done

