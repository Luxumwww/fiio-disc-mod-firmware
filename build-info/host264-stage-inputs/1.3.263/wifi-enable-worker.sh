#!/bin/sh
# One owned fallback after the native ON command failed to start its backend.
unset LD_PRELOAD
set -eu
owner=${1:-}
case "$owner" in ''|*[!0-9]*) exit 2;;esac
request=/usr/data/disc-settings.wifi-enable
[ "$(pidof mq_ui)" = "$owner" ] && [ -f "$request" ] || exit 0
intent=$(dd if="/proc/$owner/mem" bs=1 skip=9312029 count=1 2>/dev/null | od -An -tu1 | tr -d ' ')
[ "$intent" = 1 ] || exit 0
[ -z "$(pidof wpa_supplicant 2>/dev/null || true)" ] || exit 0
lock=/tmp/disc-runtime/wifi-enable.$owner.lock
mkdir "$lock" 2>/dev/null || exit 0
trap 'rmdir "$lock" 2>/dev/null || true' EXIT
[ "$(pidof mq_ui)" = "$owner" ] && [ -f "$request" ] || exit 0
sh /usr/bin/wifi_up.sh >/tmp/disc-runtime/wifi-enable-worker.log 2>&1
if [ "$(pidof mq_ui)" = "$owner" ];then
 intent=$(dd if="/proc/$owner/mem" bs=1 skip=9312029 count=1 2>/dev/null | od -An -tu1 | tr -d ' ')
 [ "$intent" != 0 ] || sh /usr/bin/wifi_down.sh >>/tmp/disc-runtime/wifi-enable-worker.log 2>&1
fi
