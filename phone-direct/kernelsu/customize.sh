#!/system/bin/sh
# KernelSU/Magisk module customization. No boot playback or auto-start.
ui_print 'DISC Direct Audio Helper installed'
ui_print 'Open the DISC Direct app to pair and start audio.'
# This module has no /system files or boot-only dependencies; allow hot install.
export MODULE_HOT_INSTALL_REQUEST=true
export MODULE_HOT_RUN_SCRIPT=hotinstall.sh
set_perm "$MODPATH/ctl.sh" 0 0 0755
set_perm "$MODPATH/audio-server" 0 0 0755
set_perm "$MODPATH/dwp2-phone" 0 0 0755
set_perm "$MODPATH/service.sh" 0 0 0755
set_perm "$MODPATH/uninstall.sh" 0 0 0755
set_perm "$MODPATH/pair-watch" 0 0 0755
set_perm "$MODPATH/frida-inject" 0 0 0755
set_perm "$MODPATH/tap-source" 0 0 0755
