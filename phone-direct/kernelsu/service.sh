#!/system/bin/sh
# Install-time/runtime preparation only. The app explicitly starts audio.
MODDIR=${0%/*}
chmod 755 "$MODDIR/ctl.sh" "$MODDIR/audio-server" "$MODDIR/dwp2-phone" "$MODDIR/pair-watch" "$MODDIR/frida-inject" "$MODDIR/tap-source" 2>/dev/null
mkdir -p /data/local/tmp/disc-direct
exit 0
