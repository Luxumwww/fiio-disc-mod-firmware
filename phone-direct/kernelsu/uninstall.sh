#!/system/bin/sh
# Stop only this module's audio and pairing helpers.
MODDIR=${0%/*}
if [ -x "$MODDIR/ctl.sh" ]; then
  "$MODDIR/ctl.sh" p2p-stop-approver
  "$MODDIR/ctl.sh" stop
fi
exit 0
