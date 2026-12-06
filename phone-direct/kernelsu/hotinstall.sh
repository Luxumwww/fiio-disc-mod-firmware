#!/system/bin/sh
# Hot-install preparation only; do not start audio or alter P2P state.
MODDIR=${0%/*}
chmod 755 "$MODDIR/ctl.sh" "$MODDIR/audio-server" "$MODDIR/dwp2-phone" "$MODDIR/pair-watch" "$MODDIR/frida-inject" "$MODDIR/tap-source" "$MODDIR/service.sh" "$MODDIR/uninstall.sh"
mkdir -p /data/local/tmp/disc-direct
exit 0
