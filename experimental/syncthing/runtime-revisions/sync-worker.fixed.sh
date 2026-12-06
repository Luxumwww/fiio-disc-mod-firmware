#!/bin/sh
unset LD_PRELOAD
umask 077

owner=$1
token=$2
case $owner:$token in *[!0-9:]*|:*|*:) exit 2;; esac
run=/tmp/disc-runtime
persist=/usr/data/disc-runtime/module-data/disc-sync
profile=$persist/profile
card=/tmp/sdcard
storage=$card/.disc-sync
binary=$storage/syncthing-disc2
data=$storage/data
read -r digest < "$(dirname "$0")/sync-binary.sha256" || exit 1
log=$run/sync-mode.log
hold=$run/sync-mode.hold
credentials=$profile/gui-credentials
login=$run/sync-mode.login
status=$run/sync-mode.stats
optional_services="disc-online-music disc-direct-monitor"
held=
hold_acquired=0
configured=0
login_key=
child=
initializing=
bound=
verified=0
published=
log_tick=0
dirty_ratio=
dirty_bg_ratio=
dirty_centisecs=
# 同步期间用不到的常驻服务：NFS 三件（/etc/exports 为空，实际不共享任何目录）+ mDNS 发现
extras="rpcbind rpc.statd rpc.mountd avahi-daemon"
extra_restore="/etc/init.d/S30rpcbind /etc/init.d/S60nfs /etc/init.d/S50avahi-daemon"
extra_hold=0

owns_mode() {
    kill -0 "$owner" 2>/dev/null && [ -f "$run/sync-mode.request" ] &&
        IFS=' ' read -r pid session < "$run/sync-mode.request" &&
        [ "$pid" = "$owner" ] && [ "$session" = "$token" ]
}

publish() {
    state_ip=$2
    [ -n "$state_ip" ] || state_ip=-
    [ "$published" != "$1 $state_ip" ] || return 0
    published="$1 $state_ip"
    printf '%s %s %s\n' "$owner" "$token" "$published" > "$run/sync-mode.state.new" &&
        mv "$run/sync-mode.state.new" "$run/sync-mode.state"
}

stop_syncthing() {
    [ -n "$child" ] || return 0
    kill -TERM "$child" 2>/dev/null || true
    for attempt in 1 2 3 4 5; do
        kill -0 "$child" 2>/dev/null || break
        sleep 1
    done
    kill -KILL "$child" 2>/dev/null || true
    wait "$child" 2>/dev/null || true
    child=
    bound=
    rm -f "$status" "$status.new"
}

# worker 被收掉时可能留下 syncthing 子进程；两个实例（各 15~22MB）足以把 120MB 内存挤到 OOM。
# 拿到单实例锁之后先清掉上一轮的遗留实例。
drop_stale_syncthing() {
    for stale in $(ps | awk '/[s]yncthing-disc2/ { print $1 }'); do
        kill -TERM "$stale" 2>/dev/null
    done
    return 0
}

cleanup() {
    stop_syncthing
    rm -f "$login" "$login.new"
    if [ "$hold_acquired" = 1 ]; then
        rm -f "$hold"
        for n in 1 2 3 4 5 6 7; do
            pending=0
            for id in $held; do
                module_alive "$id" || pending=1
            done
            [ "$pending" = 1 ] || break
            sleep 1
        done
    fi
    resume_extras
    restore_dirty
    if [ -n "$initializing" ]; then
        rm -f "$initializing/config.xml" "$initializing/config.next" \
            "$initializing/gui-credentials" "$initializing/key.pem" "$initializing/cert.pem"
        rmdir "$initializing" 2>/dev/null || true
    fi
}

module_alive() {
    [ -f "$run/module-$1" ] || return 1
    read -r module_pid module_birth < "$run/module-$1"
    [ -r "/proc/$module_pid/stat" ] &&
        [ "$(awk '{print $22}' "/proc/$module_pid/stat" 2>/dev/null)" = "$module_birth" ]
}

hold_services() {
    [ "$hold_acquired" = 0 ] || return 0
    for id in $optional_services; do
        if module_alive "$id"; then held="$held $id"; fi
    done
    birth=$(awk '{print $22}' "/proc/$$/stat") || return 1
    printf '%s %s\n' "$$" "$birth" > "$hold.new" && mv "$hold.new" "$hold" || return 1
    hold_acquired=1
    for n in 1 2 3 4 5 6 7; do
        owns_mode || return 1
        pending=0
        for id in $held; do
            if module_alive "$id"; then pending=1; fi
        done
        [ "$pending" = 1 ] || return 0
        sleep 1
    done
    return 0
}

# 同步模式优先保证 syncthing 跑得动：把用不到的常驻服务停掉。
# 模块类服务（在线音乐、Direct 监视）走上面的 hold_services；这里处理系统常驻，
# 退出时用系统自己的 init 脚本拉回（和开机同一条路径，不自己拼命令行）。
suspend_extras() {
    extra_hold=0
    for name in $extras; do
        pid=$(for d in /proc/[0-9]*; do
            [ "$(cat "$d/comm" 2>/dev/null)" = "$name" ] || continue
            printf '%s\n' "${d#/proc/}"
            break
        done)
        [ -n "$pid" ] || continue
        kill -TERM "$pid" 2>/dev/null && extra_hold=1
    done
    return 0
}

resume_extras() {
    [ "$extra_hold" = 1 ] || return 0
    extra_hold=0
    for script in $extra_restore; do
        [ -x "$script" ] || continue
        # 必须关掉 worker 继承来的句柄（尤其 fd 9 是单实例锁），否则拉起的常驻进程会一直持锁，
        # 之后的 worker 全被 flock 挡住（表现为 state 7）。
        "$script" start >/dev/null 2>&1 3>&- 4>&- 6>&- 9>&-
    done
    return 0
}

mounted_card() {
    awk '$2 == "/tmp/sdcard" && $4 ~ /(^|,)rw(,|$)/ { mounted=1 } END { exit !mounted }' /proc/mounts
}

wifi_address() {
    ipv4=$(ip -4 -o addr show dev wlan0 scope global 2>/dev/null |
        awk '$3 == "inet" { sub(/\/.*/, "", $4); print $4; exit }')
    [ -n "$ipv4" ] &&
        wpa_cli -i wlan0 status 2>/dev/null | grep -qx 'wpa_state=COMPLETED' &&
        printf '%s\n' "$ipv4"
}

# 播放器空闲时也会把 DAC 流（pcmC0D3p）常驻在 RUNNING 并持续喂静默数据，
# 只看 ALSA 状态会把"空闲"误判成"正在播放"，worker 永远停在 stage 4 而不启动 syncthing。
# 因此只认真实播放意图：蓝牙播放上报的 intent/remote_state，或 DSP 通道被激活。
playing() {
    for f in "$run/bt-playback.state" "$run/audio-dsp.state"; do
        [ -r "$f" ] || continue
        while IFS='=' read -r k v; do
            case $k in
                intent) [ "${v:-0}" -ne 0 ] && return 0 ;;
                remote_state) [ "${v:-0}" -gt 0 ] && return 0 ;;
                pure_mask|bt_mask|usbdac_mask|dlna_mask) [ "${v:-0}" -ne 0 ] && return 0 ;;
            esac
        done < "$f"
    done
    return 1
}

available_memory() {
    awk '/^MemAvailable:/ { print $2; exit }' /proc/meminfo
}

# 现场证据：OOM 时 Normal free 只剩 1364 kB（已低于 1380 kB 水位），同时 writeback:17276 kB 卡着下不去，
# 回收全部失败（all_unreclaimable），最后由 syncthing 自己触发 OOM。
# 原因是 dirty_ratio 20% / background 10% 在 120 MB 上允许 ~24 MB 脏页，慢速 SD 卡追不上。
# 运行期间收紧到 6% / 3%（约 7.2 / 3.6 MB），并把回写周期从 5 s 缩到 1 s，退出时还原。
# 注：dirty_bytes 类参数与 ratio 类互斥，写 ratio 会自动清空 bytes，还原也只走 ratio。
limit_dirty() {
    dirty_ratio=$(cat /proc/sys/vm/dirty_ratio 2>/dev/null)
    dirty_bg_ratio=$(cat /proc/sys/vm/dirty_background_ratio 2>/dev/null)
    dirty_centisecs=$(cat /proc/sys/vm/dirty_writeback_centisecs 2>/dev/null)
    echo 6 > /proc/sys/vm/dirty_ratio 2>/dev/null
    echo 3 > /proc/sys/vm/dirty_background_ratio 2>/dev/null
    echo 100 > /proc/sys/vm/dirty_writeback_centisecs 2>/dev/null
    return 0
}

restore_dirty() {
    [ -z "$dirty_ratio" ] || echo "$dirty_ratio" > /proc/sys/vm/dirty_ratio 2>/dev/null
    [ -z "$dirty_bg_ratio" ] || echo "$dirty_bg_ratio" > /proc/sys/vm/dirty_background_ratio 2>/dev/null
    [ -z "$dirty_centisecs" ] || echo "$dirty_centisecs" > /proc/sys/vm/dirty_writeback_centisecs 2>/dev/null
    dirty_ratio=
    dirty_bg_ratio=
    dirty_centisecs=
    return 0
}

initialize_profile() {
    [ ! -d "$profile" ] || return 0
    mkdir -p "$persist" || return 1
    initializing=$(mktemp -d "$persist/.init.XXXXXX") || return 1
    password=$(od -An -N8 -tx1 /dev/urandom | tr -d ' \n')
    [ "$(printf '%s' "$password" | wc -c)" -eq 16 ] || return 1
    printf '%s\n' "$password" |
        DISC_SYNCTHING_CREDENTIAL_FILE="$initializing/gui-credentials" STNODEFAULTFOLDER=1 \
        "$binary" generate --home="$initializing" --no-port-probing \
        --gui-user=disc --gui-password=- >> "$log" 2>&1 || return 1
    sed \
        -e 's|<listenAddress>default</listenAddress>|<listenAddress>tcp://0.0.0.0:22000</listenAddress>|' \
        -e 's|<globalAnnounceEnabled>true|<globalAnnounceEnabled>false|' \
        -e 's|<relaysEnabled>true|<relaysEnabled>false|' \
        -e 's|<natEnabled>true|<natEnabled>false|' \
        -e 's|<crashReportingEnabled>true|<crashReportingEnabled>false|' \
        -e 's|<urAccepted>0|<urAccepted>-1|' \
        -e 's|<autoUpgradeIntervalH>12|<autoUpgradeIntervalH>0|' \
        -e 's|<maxFolderConcurrency>0|<maxFolderConcurrency>1|' \
        -e 's|<folder id="" label="" path=""|<folder id="" label="" path="/tmp/sdcard"|' \
        "$initializing/config.xml" > "$initializing/config.next" || return 1
    mv "$initializing/config.next" "$initializing/config.xml" &&
        mv "$initializing" "$profile" || return 1
    initializing=
}

configure_low_memory() {
    [ "$configured" = 0 ] || return 0
    config=$profile/config.xml
    next=$profile/.config-disc-sync.next
    awk '
        { sub(/<hashers>[0-9]+<\/hashers>/,"<hashers>1</hashers>")
          sub(/<copiers>[0-9]+<\/copiers>/,"<copiers>1</copiers>")
          sub(/<numConnections>[0-9]+<\/numConnections>/,"<numConnections>1</numConnections>")
          sub(/<pullerMaxPendingKiB>[0-9]+<\/pullerMaxPendingKiB>/,
              "<pullerMaxPendingKiB>4096</pullerMaxPendingKiB>")
          sub(/<maxConcurrentIncomingRequestKiB>[0-9]+<\/maxConcurrentIncomingRequestKiB>/,
              "<maxConcurrentIncomingRequestKiB>4096</maxConcurrentIncomingRequestKiB>")
          sub(/<maxConcurrentWrites>[0-9]+<\/maxConcurrentWrites>/,
              "<maxConcurrentWrites>4</maxConcurrentWrites>")
          print
        }' "$config" > "$next" || return 1
    if cmp -s "$next" "$config"; then rm -f "$next"; else mv "$next" "$config" || return 1; fi
    configured=1
}

publish_login() {
    actual=$(sed -n '/<gui /,/<\/gui>/s|.*<password>\([^<]*\)</password>.*|\1|p' "$profile/config.xml")
    if [ -n "$actual" ] && [ -r "$credentials" ]; then
        {
            IFS= read -r hash
            IFS= read -r account
            IFS= read -r password
        } < "$credentials"
        if [ "$actual" = "$hash" ] && [ -n "$account" ] && [ -n "$password" ]; then
            if [ "$login_key" != "$actual/$account" ]; then
                printf '%s\n%s\n' "$account" "$password" > "$login.new" && mv "$login.new" "$login"
                login_key="$actual/$account"
            fi
            return 0
        fi
    fi
    rm -f "$login"
    login_key=
}

report_exit() {
    dead=$child
    wait "$dead" 2>/dev/null
    result=$?
    child=
    rm -f "$status" "$status.new"
    printf 'syncthing exited pid=%s status=%s\n' "$dead" "$result" >> "$log"
    if [ "$result" -eq 137 ] && dmesg | grep -Fq "Killed process $dead (syncthing-disc2)"; then
        publish 10
    else
        publish "$1"
    fi
}

start_syncthing() {
    publish 0
    if [ "$verified" = 0 ]; then
        if ! printf '%s  %s\n' "$digest" "$binary" | sha256sum -c - >/dev/null 2>&1; then
            publish 2
            return 1
        fi
        verified=1
    fi
    [ ! -e "$log" ] || mv "$log" "$log.previous"
    : > "$log"
    initialize_profile && configure_low_memory && owns_mode && mounted_card && mkdir -p "$data" || return 1
    rm -f "$status" "$status.new"
    export DISC_SYNCTHING_CREDENTIAL_FILE="$credentials"
    export DISC_SYNCTHING_STATUS_FILE="$status" DISC_SYNCTHING_SESSION="$owner $token"
    nice -n 10 "$binary" serve --config="$profile" --data="$data" \
        --gui-address="https://$1:8384" --no-browser --no-restart --no-upgrade \
        --log-file=- --log-level=WARN >> "$log" 2>&1 </dev/null 9>&- &
    child=$!
    for attempt in 1 2 3 4 5 6 7 8; do
        owns_mode && mounted_card && ! playing || return 2
        if ! kill -0 "$child" 2>/dev/null; then report_exit 7; return 1; fi
        if curl -kfsS --noproxy '*' --max-time 1 "https://$1:8384/rest/noauth/health" 2>/dev/null |
            grep -qE '"status":[[:space:]]*"OK"'; then
            bound=$1
            return 0
        fi
        sleep 1
    done
    return 1
}

exec 9>"$run/sync-mode.lock"
flock -n 9 || { publish 7; exit 1; }
drop_stale_syncthing
trap cleanup EXIT
trap 'exit 0' INT TERM HUP
export STMONITORED=1 GOMAXPROCS=1 GOMEMLIMIT=24MiB

if ! owns_mode; then exit 0; fi
if ! mounted_card; then publish 1; exit 1; fi
if [ ! -x "$binary" ]; then publish 2; exit 1; fi
if ! wifi_address >/dev/null; then publish 3; exit 1; fi
publish 0
hold_services || exit 1
suspend_extras
limit_dirty

while owns_mode; do
    phase=0
    if ! mounted_card; then
        verified=0
        phase=1
    elif [ ! -x "$binary" ]; then
        verified=0
        phase=2
    elif playing; then
        phase=4
    elif ! address=$(wifi_address); then
        phase=3
    elif [ -z "$child" ] && [ "$(available_memory)" -lt 32768 ]; then
        phase=6
    fi
    if [ "$phase" -ne 0 ]; then
        stop_syncthing
        publish "$phase"
    else
        if [ -n "$child" ] && ! kill -0 "$child" 2>/dev/null; then
            report_exit 8
            exit 1
        fi
        [ "$bound" = "$address" ] || stop_syncthing
        if [ -z "$child" ]; then
            start_syncthing "$address"
            result=$?
            case $result in
                0) ;;
                2) stop_syncthing; continue ;;
                *) case "$published" in '2 -'|'7 -'|'10 -') ;; *) publish 7;; esac; exit 1 ;;
            esac
        fi
        publish 5 "$bound"
        publish_login
    fi
    log_tick=$((log_tick + 1))
    if [ "$log_tick" -ge 60 ]; then
        log_tick=0
        printf '%s free=%s avail=%s dirty=%s writeback=%s\n' "$(date +%H:%M:%S)" \
            "$(awk '/^MemFree:/ { print $2; exit }' /proc/meminfo 2>/dev/null)" \
            "$(awk '/^MemAvailable:/ { print $2; exit }' /proc/meminfo 2>/dev/null)" \
            "$(awk '/^Dirty:/ { print $2; exit }' /proc/meminfo 2>/dev/null)" \
            "$(awk '/^Writeback:/ { print $2; exit }' /proc/meminfo 2>/dev/null)" \
            >> "$run/sync-mode.memlog" 2>/dev/null
    fi
    sleep 1
done
