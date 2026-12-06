#!/system/bin/sh
# DISC Direct module controller. Only manages this module's own audio process.
MODDIR=${0%/*}
BIN="$MODDIR/dwp2-phone"
RUN=/data/local/tmp/disc-direct
PIDFILE="$RUN/audio.pid"
SESSION="$RUN/session"
mkdir -p "$RUN"

process_has_arg() {
  grep -zFqx -e "$2" "/proc/$1/cmdline" 2>/dev/null
}

# Keep Android's approver registered before a saved player requests a join.
# The helper reads the current saved peer and opt-out before every approval.
pair_approver_running() {
  approver_pid=''
  [ ! -r "$RUN/pair-approver.pid" ] || read -r approver_pid < "$RUN/pair-approver.pid"
  case "$approver_pid" in ''|*[!0-9]*) return 1;;esac
  process_has_arg "$approver_pid" disc-pair-approver
}

ensure_pair_approver() (
  [ -f "$MODDIR/pair-approver.jar" ] || return 1
  [ ! -f "$MODDIR/disable" ] && [ ! -f "$MODDIR/remove" ] || return 1
  preferences=/data/user/0/com.disc.direct/shared_prefs/direct-state.xml
  [ -r "$preferences" ] && grep -q 'name="peer-address"' "$preferences" || return 1
  if grep -q 'name="reconnect-saved-peer" value="false"' "$preferences"; then return 1; fi
  exec 8>"$RUN/pair-approver.lock"
  /data/adb/ksu/bin/busybox flock -x 8 8>&8 || return 1
  if pair_approver_running; then return 0; fi
  CLASSPATH="$MODDIR/pair-approver.jar" nohup app_process / --nice-name=disc-pair-approver \
    com.disc.pairing.PairApprover > "$RUN/pair-approver.log" 2>&1 </dev/null 8>&- &
  printf '%s\n' "$!" > "$RUN/pair-approver.pid"
)

stop_pair_approver() (
  exec 8>"$RUN/pair-approver.lock"
  /data/adb/ksu/bin/busybox flock -x 8 8>&8 || return 1
  if pair_approver_running; then kill "$approver_pid" 2>/dev/null || true; fi
  rm -f "$RUN/pair-approver.pid"
)

lock_audio() {
  exec 9>"$RUN/audio.lock"
  # mksh closes private descriptors on exec unless explicitly redirected.
  /data/adb/ksu/bin/busybox flock -x 9 9>&9
}

read_pid() {
  PID=''
  [ ! -f "$PIDFILE" ] || read -r PID < "$PIDFILE"
  case "$PID" in ''|*[!0-9]*) PID=''; return 1;; esac
  [ -d "/proc/$PID" ] || { PID=''; return 1; }
  exe=$(readlink "/proc/$PID/exe" 2>/dev/null)
  [ "$exe" = "$BIN" ] || { PID=''; return 1; }
  return 0
}

owned_helper_pid() {
  local pid program='' marker='' executable
  [ -f "$RUN/$1.pid" ] && read -r pid < "$RUN/$1.pid" || return 1
  case "$pid" in ''|*[!0-9]*) return 1;;esac
  case "$1" in
    tap-agent) program=frida-inject;;
    tap-source|pair-watch) program=$1;;
    media-bridge) marker=com.disc.media.MediaBridge;;
    capture) marker=com.disc.capture.SystemCapture;;
    *) return 1;;
  esac
  if [ -n "$program" ]; then
    executable=$(readlink "/proc/$pid/exe" 2>/dev/null) || return 1
    case "$executable" in "$MODDIR/$program"|"$MODDIR/$program (deleted)") :;; *) return 1;;esac
  else
    process_has_arg "$pid" "$marker" || return 1
  fi
  printf '%s\n' "$pid"
}

stop_owned_helper() {
  local helper
  if helper=$(owned_helper_pid "$1"); then kill "$helper" 2>/dev/null || true; fi
  rm -f "$RUN/$1.pid"
}
stop_audio() {
  # The sender owns the route. End it before removing its sources.
  if read_pid; then
    kill "$PID" 2>/dev/null
    n=0
    while [ -d "/proc/$PID" ] && [ $n -lt 20 ]; do sleep 0.1; n=$((n+1)); done
    [ ! -d "/proc/$PID" ] || return 1
  fi
  # Accept the old owned server while upgrading an existing installation.
  if [ -f "$PIDFILE" ];then
    read -r legacy < "$PIDFILE"
    case "$legacy" in ''|*[!0-9]*) :;;*)
      [ "$(readlink "/proc/$legacy/exe" 2>/dev/null)" != "$MODDIR/audio-server" ] || kill "$legacy" 2>/dev/null;;esac
  fi
  for helper_name in tap-agent tap-source media-bridge capture; do
    stop_owned_helper "$helper_name"
  done
  rm -f "$PIDFILE"
}

load_session() {
  PHONE=''; DISC=''; WAV=''
  [ -f "$SESSION" ] || return 1
  read -r PHONE DISC WAV < "$SESSION"
  [ -n "$PHONE" ] && [ -n "$DISC" ] && [ -n "$WAV" ]
}

# The sender can exit while Android still holds the audio policy. Wait on the
# actual child (no polling), then release only this session's captured helpers.
# A later session may already have replaced the pid files: never use them here.
supervise_audio() {
  owned_helpers=''
  for name in tap-agent tap-source media-bridge capture; do
    helper=$(owned_helper_pid "$name") || continue
    started=$(awk '{print $22}' "/proc/$helper/stat" 2>/dev/null)
    [ -z "$started" ] || owned_helpers="$owned_helpers $helper:$started"
  done
  (
    # Android can give a background launcher 10 ms timer slack. The sender
    # sleeps between 0.8–2 ms packets, so use ordinary 50 us slack for it.
    if ! printf '50000\n' > /proc/self/timerslack_ns; then
      echo 'could not set DWP2 sender timer slack' >&2
    fi
    export CLASSPATH="$MODDIR/capture.jar"
    exec "$BIN" "$1" --tap --seconds 0 --route-log "$RUN/capture.log"
  ) &
  child=$!
  printf '%s\n' "$child" > "$PIDFILE"
  guard=''
  if [ -f "$MODDIR/scan-guard.sh" ];then
    /system/bin/sh "$MODDIR/scan-guard.sh" "$child" > "$RUN/scan-guard.log" 2>&1 &
    guard=$!
  fi
  wait "$child"; result=$?
  if [ -n "$guard" ];then
    kill "$guard" 2>/dev/null
    wait "$guard" 2>/dev/null
  fi
  for owner in $owned_helpers;do
    helper=${owner%%:*}; started=${owner#*:}
    [ "$started" != "$(awk '{print $22}' "/proc/$helper/stat" 2>/dev/null)" ] || kill "$helper" 2>/dev/null
  done
  return "$result"
}

case "${1:-}" in
  p2p-stop-approver)
    stop_pair_approver
    ;;
  audio-session)
    [ $# -eq 2 ] || exit 2
    supervise_audio "$2"
    ;;
  scan-guard-current)
    [ -f "$MODDIR/scan-guard.sh" ] && read_pid || exit 3
    exec /system/bin/sh "$MODDIR/scan-guard.sh" "$PID"
    ;;
  start|system)
    if [ "$1" = system ]; then set -- "$1" "$2" "$3" --system; fi
    [ $# -eq 4 ] || { echo 'usage: ctl.sh start <phoneIp> <discIp> <wav>'; exit 2; }
    PHONE=$2; DISC=$3; WAV=$4
    case "$PHONE" in *[!0-9.]*|.*|*.) echo 'invalid phoneIp'; exit 2;; esac
    case "$DISC" in *[!0-9.]*|.*|*.) echo 'invalid discIp'; exit 2;; esac
    case "$WAV" in --system) :;; /*) :;; *) echo 'wav must be an absolute path'; exit 2;; esac
    [ "$WAV" = --system ] || [ -f "$WAV" ] || { echo "wav not found: $WAV"; exit 3; }
    [ -x "$BIN" ] || { echo "module binary missing: $BIN"; exit 4; }
    [ -f "$MODDIR/media-bridge.jar" ] || { echo 'media helper missing'; exit 4; }
    lock_audio || exit 7
    if [ "$WAV" = --system ] && read_pid &&
       [ "$(cat "$SESSION" 2>/dev/null)" = "$PHONE $DISC --tap" ] &&
       grep -q '^link_ready=1$' "$RUN/stream.state"; then
      echo "audio=running pid=$PID phone=$PHONE disc=$DISC"
      [ ! -f "$RUN/tap.state" ] || cat "$RUN/tap.state"
      exit 0
    fi
    stop_audio || exit 7
    rm -f "$RUN/tap.state" "$RUN/tap.ready" "$RUN/capture.log"
    if [ "$WAV" = --system ]; then
      [ -f "$MODDIR/capture.jar" ] || { echo 'capture helper missing'; exit 4; }
      tap_ok=0
      if [ -x "$MODDIR/frida-inject" ] && [ -x "$MODDIR/tap-source" ] && [ -f "$MODDIR/tap-agent.js" ] && [ ! -f "$RUN/compat-only" ]; then
        asha=$(sha256sum /system/bin/audioserver | cut -d' ' -f1)
        csha=$(sha256sum /system/lib64/libaudioclient.so | cut -d' ' -f1)
        audio_pid=$(pidof audioserver)
        if [ "$asha" = f63c9ccd8232f719efa3e819ec4c5e35884b2060896aee2bae63dcb5b10d3e84 ] && [ "$csha" = a085d401b6f1d0b9d60d14b1d1faf757d60282a376b197df37b71050f2d7867b ]; then
          case "$audio_pid" in ''|*[!0-9]*) :;; *)
            nohup "$MODDIR/tap-source" > "$RUN/tap-source.log" 2>&1 </dev/null 9>&- &
            printf '%s\n' "$!" > "$RUN/tap-source.pid"
            nohup "$MODDIR/frida-inject" -p "$audio_pid" -s "$MODDIR/tap-agent.js" > "$RUN/tap-agent.log" 2>&1 </dev/null 9>&- &
            printf '%s\n' "$!" > "$RUN/tap-agent.pid"
            n=0;while [ $n -lt 50 ];do
              [ -f "$RUN/tap.ready" ] && { tap_ok=1;break; }
              sleep 0.2;n=$((n+1))
            done;;
          esac
        fi
      fi
      if [ "$tap_ok" = 1 ];then
        WAV=--tap
      else
        stop_owned_helper tap-agent;stop_owned_helper tap-source
        rm -f "$RUN/tap.state" "$RUN/tap.ready"
      fi
    fi
    printf '%s %s %s\n' "$PHONE" "$DISC" "$WAV" > "$SESSION"
    [ "$WAV" = --tap ] || { stop_audio; echo 'native audio tap unavailable'; exit 5; }
    CLASSPATH="$MODDIR/media-bridge.jar" nohup app_process / com.disc.media.MediaBridge "$PHONE" "$DISC" > "$RUN/media-bridge.log" 2>&1 </dev/null 9>&- &
    printf '%s\n' "$!" > "$RUN/media-bridge.pid"
    rm -f "$PIDFILE"
    nohup /system/bin/sh "$MODDIR/ctl.sh" audio-session "$DISC" > "$RUN/audio.log" 2>&1 </dev/null 9>&- &
    sleep 1
    if read_pid; then
      echo "audio=running pid=$PID phone=$PHONE disc=$DISC"
      if [ "$WAV" = --tap ]; then
        echo source=tap
        [ ! -f "$RUN/tap.state" ] || cat "$RUN/tap.state"
      else
        printf 'source=system\nrate=48000\nbits=16\nfloat=0\n'
      fi
    else
      echo 'audio=start_failed'
      [ ! -f "$RUN/audio.log" ] || tail -20 "$RUN/audio.log"
      rm -f "$PIDFILE"
      exit 5
    fi
    ;;
  stop)
    lock_audio || exit 7
    stop_audio || exit 7
    rm -f "$SESSION"
    echo 'audio=stopped'
    ;;
  status)
    if read_pid; then
      echo "audio=running pid=$PID"
      [ ! -f "$SESSION" ] || cat "$SESSION"
      [ ! -f "$RUN/capture.log" ] || tail -n 2 "$RUN/capture.log"
      if load_session && [ "$WAV" = --tap ]; then [ ! -f "$RUN/tap.state" ] || cat "$RUN/tap.state";else printf 'source=system\nrate=48000\nbits=16\nfloat=0\n';fi
    else
      echo 'audio=stopped'
    fi
    ;;
  p2p-pair-watch)
    [ $# -eq 2 ] || exit 2
    case "$2" in
      [0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]) :;;
      *) echo invalid_peer; exit 2;;
    esac
    if ensure_pair_approver; then
      count=0
      while [ "$count" -lt 10 ]; do
        if pair_approver_running && grep -Fxq 'DISC Wi-Fi Direct approver attached' "$RUN/pair-approver.log"; then
          stop_owned_helper pair-watch
          exit 0
        fi
        sleep 0.1; count=$((count+1))
      done
    fi
    [ -x "$MODDIR/pair-watch" ] || { echo pair_helper_missing; exit 3; }
    stop_owned_helper pair-watch
    nohup "$MODDIR/pair-watch" "$2" > "$RUN/pair-watch.log" 2>&1 </dev/null &
    printf '%s\n' "$!" > "$RUN/pair-watch.pid"
    ;;
  p2p-discover)
    cmd wifip2p init
    cmd wifip2p start-peer-discovery
    ;;
  p2p-peers)
    cmd wifip2p list-peers
    ;;
  p2p-connect)
    [ $# -eq 2 ] || { echo 'usage: ctl.sh p2p-connect <mac>'; exit 2; }
    case "$2" in
      [0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]) :;;
      *) echo 'invalid peer MAC'; exit 2;;
    esac
    cmd wifip2p init
    cmd wifip2p stop-peer-discovery
    cmd wifip2p connect "$2" -i 15
    ;;
  p2p-remove-group)
    stop_owned_helper pair-watch
    cmd wifip2p remove-group
    ;;
  p2p-accept)
    cmd wifip2p accept-connection
    ;;
  p2p-listen)
    cmd wifip2p init
    cmd wifip2p start-listening
    ;;
  p2p-cancel)
    stop_owned_helper pair-watch
    cmd wifip2p cancel-connect
    ;;
  p2p-sync)
    ensure_pair_approver || true
    echo '---NETWORK---'
    cmd wifip2p get-network-info
    echo '---CONNECTION---'
    cmd wifip2p get-connection-info
    echo '---PEERS---'
    cmd wifip2p list-peers
    echo '---ADDRESSES---'
    ip -4 -o addr show dev p2p0
    echo '---STREAM---'
    [ ! -f "$RUN/stream.state" ] || cat "$RUN/stream.state"
    echo '---CAPTURE---'
    if load_session && [ "$WAV" = --tap ]; then [ ! -f "$RUN/tap.state" ] || cat "$RUN/tap.state";else printf 'source=system\nrate=48000\nbits=16\nfloat=0\n';fi
    ;;
  discover|renderer)
    load_session || { echo 'no active session'; exit 6; }
    if [ "$1" = discover ]; then
      "$BIN" discover "$PHONE" "$DISC"
    else
      "$BIN" status "$RUN/control" "$PHONE" "$DISC"
    fi
    ;;
  *)
    echo 'usage: ctl.sh start <phoneIp> <discIp> <wav> | stop | status | discover | renderer'
    exit 2
    ;;
esac
