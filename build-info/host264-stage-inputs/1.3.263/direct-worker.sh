#!/bin/sh
unset LD_PRELOAD
set -u

# The defaults are the device paths.  Overrides keep the offline tests isolated.
ram=${DIRECT_WORKER_RAM:-/tmp/disc-runtime}
peerfile=${DIRECT_WORKER_PEER_FILE:-/usr/data/disc-runtime/module-data/disc-bt-meter/direct-peer}
uptime_file=${DIRECT_WORKER_UPTIME_FILE:-/proc/uptime}
owner=${1:-};token=${2:-}
case "$owner:$token" in *[!0-9:]*|:*|*:) exit 2;;esac
request=$ram/direct-mode.request
state=$ram/direct-mode.state

PAIR_TIMEOUT=25
BACKOFF_CAP=30
DISCOVERY_TIME=10
owned_iface=''
last_command=''
last_extra=''
phase=discovering
pair_snapshot=''
pair_started=0
discovery_started=-1
listen_started=0
backoff_until=0
backoff_delay=2
backoff_reason=backoff
saved_peer=''
peer=''
failed_peer=''
receiver_pid=''
station_paused=0
station_resume=0
station_file=$ram/direct-station-paused
receiver_bin=${DIRECT_WORKER_RECEIVER:-${0%/*}/dwp2d}
receiver_stop(){
 case "$receiver_pid" in ''|*[!0-9]*) return;;esac
 if [ "$(readlink "/proc/$receiver_pid/exe" 2>/dev/null)" = "$receiver_bin" ];then kill "$receiver_pid" 2>/dev/null || :;fi
 receiver_pid=''
}
receiver_start(){
 [ -x "$receiver_bin" ] || return 0
 if [ -n "$receiver_pid" ] && kill -0 "$receiver_pid" 2>/dev/null;then return 0;fi
 "$receiver_bin" 192.168.49.2 0 --native > "$ram/dwp2.log" 2>&1 </dev/null &
 receiver_pid=$!
}

lock=$ram/direct-worker.$owner.$token.lock
if ! mkdir "$lock" 2>/dev/null;then
 old='';[ ! -f "$lock/pid" ] || read -r old < "$lock/pid"
 case "$old" in ''|*[!0-9]*) :;;*) kill -0 "$old" 2>/dev/null && exit 0;;esac
 rm -f "$lock/pid";rmdir "$lock" 2>/dev/null || exit 0;mkdir "$lock" || exit 0
fi
printf '%s\n' "$$" > "$lock/pid"

now_seconds(){
 NOW=0;NOW_IDLE=''
 if [ -r "$uptime_file" ];then
  IFS=' ' read -r NOW NOW_IDLE < "$uptime_file" || :
  NOW=${NOW%%.*}
 fi
 case "$NOW" in ''|*[!0-9]*) NOW=0;;esac
}

publish(){
 now_seconds
 printf 'pid=%s\ntoken=%s\nupdated=%s\nconnected=%s\nstate=%s\n' "$owner" "$token" "$NOW" "$1" "$2" > "$state.$owner.$token"
 mv "$state.$owner.$token" "$state"
}

same_marker(){
 current_pid='';current_token='';op='';command='';extra=''
 [ -f "$request" ] || return 1
 IFS=' ' read -r current_pid current_token op command extra < "$request" || :
 [ "$current_pid:$current_token" = "$owner:$token" ]
}
same_request(){ same_marker && kill -0 "$owner" 2>/dev/null; }

# The P2P group has its own interface. Stop only wlan0's ordinary network
# association/scanning, whose off-channel scans interrupt the audio link.
# Keep the radio and saved networks intact, and hand restoration across a
# replacement worker through the existing owner/token lifetime.
station_pause(){
 [ "$station_paused" = 0 ] || return 0
 station_state=$(wpa_cli -i wlan0 status 2>/dev/null | sed -n 's/^wpa_state=//p')
 case "$station_state" in
  SCANNING|ASSOCIATING|ASSOCIATED|4WAY_HANDSHAKE|GROUP_HANDSHAKE|COMPLETED) station_resume=1;;
 esac
 if [ -f "$station_file" ];then
  read -r station_owner station_token station_saved < "$station_file" || :
  [ "${station_saved:-0}" != 1 ] || station_resume=1
 fi
 case "$station_state" in ''|INTERFACE_DISABLED) return 0;;esac
 station_result=$(wpa_cli -i wlan0 disconnect 2>/dev/null)
 [ "$station_result" = OK ] || return 0
 station_paused=1
 printf '%s %s %s\n' "$owner" "$token" "$station_resume" > "$station_file.$owner.$token"
 mv "$station_file.$owner.$token" "$station_file"
}
station_restore(){
 [ "$station_paused" = 1 ] && same_marker || return 0
 station_owner='';station_token='';station_saved=0
 [ ! -f "$station_file" ] || read -r station_owner station_token station_saved < "$station_file" || :
 [ "$station_owner:$station_token" = "$owner:$token" ] || return 0
 if [ "$station_saved" = 1 ];then
  station_state=$(wpa_cli -i wlan0 status 2>/dev/null | sed -n 's/^wpa_state=//p')
  [ "$station_state" != DISCONNECTED ] || wpa_cli -i wlan0 reconnect >/dev/null 2>&1 || :
 fi
 rm -f "$station_file"
}

list_p2p_ifaces(){
 wpa_cli -i wlan0 interface 2>/dev/null | sed -n '/^p2p-wlan0-[0-9][0-9]*$/p'
}
iface_in_list(){
 case " $1 " in *" $2 "*) return 0;;*) return 1;;esac
}

valid_mac(){
 case "$1" in
  [0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]) return 0;;
  *) return 1;;
 esac
}
load_peer(){
 saved_peer='';peer='';peer_read=''
 [ -f "$peerfile" ] || return 0
 IFS= read -r peer_read < "$peerfile" || :
 if valid_mac "$peer_read";then
  saved_peer=$(printf '%s' "$peer_read" | tr 'A-F' 'a-f')
  peer=$saved_peer
 fi
}

# Called only after the connected checks (including IP) have all succeeded.
commit_connected_peer(){
 [ "$op" = 2 ] || return 0
 valid_mac "$connected_bssid" || return 0
 [ "$connected_bssid" != "$saved_peer" ] || return 0
 peer_tmp=$peerfile.$owner.$token
 if printf '%s\n' "$connected_bssid" > "$peer_tmp" && mv "$peer_tmp" "$peerfile";then
  saved_peer=$connected_bssid
 else
  rm -f "$peer_tmp"
 fi
}

remove_owned(){
 if [ -n "$owned_iface" ];then
  wpa_cli -i wlan0 p2p_group_remove "$owned_iface" >/dev/null 2>&1 || :
  owned_iface=''
 fi
}
clear_pairing(){
 pair_snapshot='';pair_started=0;discovery_started=-1;listen_started=0
}
enter_backoff(){
 now_seconds
 phase=backoff
 backoff_reason=${1:-backoff}
 backoff_until=$((NOW+backoff_delay))
 backoff_delay=$((backoff_delay*2))
 [ "$backoff_delay" -le "$BACKOFF_CAP" ] || backoff_delay=$BACKOFF_CAP
 publish 0 "$backoff_reason"
}

finish(){
 receiver_stop
 # Never touch an interface which this worker did not prove that it owned.
 remove_owned
 station_restore
 if same_marker;then publish 0 stopped;fi
 rm -f "$lock/pid";rmdir "$lock" 2>/dev/null || :
}
trap finish EXIT
trap 'exit 0' INT TERM HUP

ensure_ip(){
 if ip -4 addr show dev "$1" 2>/dev/null | grep -q '192\.168\.49\.2/24';then return 0;fi
 ifconfig "$1" 192.168.49.2 netmask 255.255.255.0 up >/dev/null 2>&1 || return 1
 ip -4 addr show dev "$1" 2>/dev/null | grep -q '192\.168\.49\.2/24'
}

# Set connected_iface, but never infer ownership from this generic scan.
find_connected(){
 connected_iface='';connected_bssid=''
 for check_iface in wlan0 $(list_p2p_ifaces);do
  case "$check_iface" in wlan0|p2p-wlan0-[0-9]*) :;;*) continue;;esac
  check_status=$(wpa_cli -i "$check_iface" status 2>/dev/null)
  printf '%s\n' "$check_status" | grep -q '^wpa_state=COMPLETED$' || continue
  check_ssid=$(printf '%s\n' "$check_status" | sed -n 's/^ssid=//p')
  case "$check_ssid" in DIRECT-DISC-*) :;;*) continue;;esac
  check_bssid=$(printf '%s\n' "$check_status" | sed -n 's/^bssid=//p' | tr 'A-F' 'a-f')
  if [ "$op" = 2 ];then
   # Manual pairing may adopt a new phone, including an incoming group.
   valid_mac "$check_bssid" || continue
  else
   [ -n "$saved_peer" ] && [ "$check_bssid" = "$saved_peer" ] || continue
  fi
  ensure_ip "$check_iface" || continue
  connected_iface=$check_iface;connected_bssid=$check_bssid
  return 0
 done
 return 1
}

# A join owns an interface only when it is the sole new dynamic interface and
# its DIRECT-DISC SSID and target BSSID tie it to this serialized join.
attribute_new_iface(){
 new_count=0;new_iface=''
 for attr_iface in $(list_p2p_ifaces);do
  iface_in_list "$pair_snapshot" "$attr_iface" && continue
  new_count=$((new_count+1));new_iface=$attr_iface
 done
 if [ "$new_count" -gt 1 ];then return 2;fi
 [ "$new_count" -eq 1 ] || return 1
 if [ -n "$owned_iface" ];then
  [ "$owned_iface" = "$new_iface" ] && return 0
  return 1
 fi
 attr_status=$(wpa_cli -i "$new_iface" status 2>/dev/null)
 attr_ssid=$(printf '%s\n' "$attr_status" | sed -n 's/^ssid=//p')
 case "$attr_ssid" in DIRECT-DISC-*) :;;*) return 1;;esac
 attr_bssid=$(printf '%s\n' "$attr_status" | sed -n 's/^bssid=//p' | tr 'A-F' 'a-f')
 valid_mac "$attr_bssid" || return 1
 if [ "$op" != 2 ];then
  [ -n "$saved_peer" ] && [ "$attr_bssid" = "$saved_peer" ] || return 1
 fi
 owned_iface=$new_iface
 return 0
}

while :;do
 # Request/liveness validation is deliberately the first loop operation.
 if ! same_request;then break;fi
 [ "$op" != 0 ] || break
 load_peer

 if [ "$op" = 2 ] && { [ "$last_command" != "$command" ] || [ "$last_extra" != "$extra" ]; };then
  if [ "$phase" = pairing ];then wpa_cli -i wlan0 p2p_cancel >/dev/null 2>&1 || :;fi
  remove_owned
  clear_pairing
  phase=discovering;backoff_until=0;backoff_delay=2;backoff_reason=backoff;failed_peer=''
 fi
 last_command=$command;last_extra=$extra

 # An existing valid connection always wins over discovery or another join.
 find_connected && connected_found=1 || connected_found=0
 if [ "$phase" = pairing ];then
  attribute_new_iface;attr_result=$?
  if [ "$attr_result" = 2 ];then
   # Ownership is ambiguous: forgetting is safe, deleting is not.
   wpa_cli -i wlan0 p2p_cancel >/dev/null 2>&1 || :
   owned_iface=''
   [ "$op" != 2 ] || failed_peer=$peer
   clear_pairing
   enter_backoff error
   sleep 1
   continue
  fi
 fi
 if [ "$connected_found" = 1 ];then
  station_pause
  receiver_start
  commit_connected_peer
  clear_pairing
  failed_peer=''
  phase=connected;backoff_delay=2;backoff_reason=backoff
  publish 1 connected
  sleep 2
  continue
 fi

 # A lost owned connection is removed before any subsequent pairing attempt.
 if [ "$phase" = connected ];then
  receiver_stop
  remove_owned
  clear_pairing
  enter_backoff backoff
  sleep 1
  continue
 fi

 if [ "$phase" = backoff ];then
  now_seconds
  if [ "$NOW" -lt "$backoff_until" ];then
   publish 0 "$backoff_reason"
   sleep 1
   continue
  fi
  phase=discovering;discovery_started=-1;listen_started=0;backoff_reason=backoff
 fi

 if [ "$phase" = pairing ];then
  now_seconds
  if [ $((NOW-pair_started)) -ge "$PAIR_TIMEOUT" ];then
   wpa_cli -i wlan0 p2p_cancel >/dev/null 2>&1 || :
   remove_owned
   [ "$op" != 2 ] || failed_peer=$peer
   clear_pairing
   enter_backoff backoff
  else
   publish 0 pairing
  fi
  # No join/find/listen is permitted while this pairing is outstanding.
  sleep 1
  continue
 fi

 peers=''
 if [ "$op" = 2 ] || [ -n "$saved_peer" ];then peers=$(wpa_cli -i wlan0 p2p_peers 2>/dev/null);fi
 if [ "$op" = 2 ];then
  peer='';fallback_peer=''
  for manual_peer in $peers;do
   valid_mac "$manual_peer" || continue
   manual_peer=$(printf '%s' "$manual_peer" | tr 'A-F' 'a-f')
   [ -n "$fallback_peer" ] || fallback_peer=$manual_peer
   [ "$manual_peer" = "$failed_peer" ] && continue
   [ -n "$peer" ] || peer=$manual_peer
   if [ "$manual_peer" = "$saved_peer" ];then peer=$saved_peer;break;fi
  done
  # Retry the failed target only when no other legitimate peer is available.
  [ -n "$peer" ] || peer=$fallback_peer
  # Reserved for a future explicit selection; current four-column requests
  # take the manual discovery path above and accept the actual new BSSID.
  if valid_mac "$extra";then peer=$(printf '%s' "$extra" | tr 'A-F' 'a-f');fi
 else
  peer=$saved_peer
 fi

 if [ -z "$peer" ];then
  now_seconds
  if [ "$op" != 2 ];then
   if [ "$phase" = waiting_peer ] && [ $((NOW-listen_started)) -lt "$DISCOVERY_TIME" ];then
    publish 0 waiting_peer
    sleep 1
    continue
   fi
   if wpa_cli -i wlan0 p2p_listen "$DISCOVERY_TIME" >/dev/null 2>&1;then
    phase=waiting_peer;listen_started=$NOW
    publish 0 waiting_peer
   else
    clear_pairing;enter_backoff backoff
   fi
   sleep 1
   continue
  fi

  # With no manual target, alternate discovery and listening.  Either path is
  # abandoned as soon as a valid incoming/outgoing DIRECT-DISC connection wins.
  if [ "$phase" = waiting_peer ];then
   if [ $((NOW-listen_started)) -lt "$DISCOVERY_TIME" ];then
    publish 0 waiting_peer
    sleep 1
    continue
   fi
   phase=discovering;discovery_started=-1
  fi
  if [ "$discovery_started" -lt 0 ];then
   if wpa_cli -i wlan0 p2p_find "$DISCOVERY_TIME" >/dev/null 2>&1;then
    discovery_started=$NOW
    publish 0 discovering
   else
    clear_pairing;enter_backoff backoff
   fi
  elif [ $((NOW-discovery_started)) -lt "$DISCOVERY_TIME" ];then
   publish 0 discovering
  else
   if wpa_cli -i wlan0 p2p_listen "$DISCOVERY_TIME" >/dev/null 2>&1;then
    phase=waiting_peer;listen_started=$NOW
    publish 0 waiting_peer
   else
    clear_pairing;enter_backoff backoff
   fi
  fi
  sleep 1
  continue
 fi

 if ! printf '%s\n' "$peers" | grep -Fxq "$peer";then
  phase=discovering
  now_seconds
  if [ "$discovery_started" -lt 0 ] || [ $((NOW-discovery_started)) -ge "$DISCOVERY_TIME" ];then
   if wpa_cli -i wlan0 p2p_find "$DISCOVERY_TIME" >/dev/null 2>&1;then
    discovery_started=$NOW
    publish 0 discovering
   else
    clear_pairing;enter_backoff backoff
   fi
  else
   publish 0 discovering
  fi
  sleep 1
  continue
 fi

 # stop_find, snapshot and join are one ordered transition into pairing.
 if ! wpa_cli -i wlan0 p2p_stop_find >/dev/null 2>&1;then
  clear_pairing;enter_backoff backoff
  sleep 1
  continue
 fi
 pair_snapshot=$(list_p2p_ifaces)
 now_seconds;pair_started=$NOW
 discovery_started=-1;listen_started=0
 if wpa_cli -i wlan0 p2p_connect "$peer" pbc join >/dev/null 2>&1;then
  phase=pairing
  publish 0 pairing
 else
  [ "$op" != 2 ] || failed_peer=$peer
  clear_pairing
  enter_backoff backoff
 fi
 sleep 1
done
