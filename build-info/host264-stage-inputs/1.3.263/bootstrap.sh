#!/bin/sh
unset LD_PRELOAD
set -eu
root=/usr/data/disc-runtime
settings=/usr/data/disc-settings
release=$(pwd -P)
test "$release" = "$root/components/disc-bt-meter/releases/1.3.263"
test "$(readlink -f "$root/components/disc-bt-meter/current")" = "$release"
exec 9>/tmp/disc-runtime/ui-bridge-install.lock
flock -x 9
test "$(cat "$root/service/API")" = 6
(cd "$root/service" && sha256sum -c SHA256SUMS >/dev/null)
sha256sum -c SHA256SUMS >/dev/null
test -x dwp2d
sha() { sha256sum "$1" | cut -d ' ' -f 1; }
test "$(sha /usr/bin/mq_ui)" = f9b40d825f96906146c31b56a420ab90e6f685f6e2c4761bf867989e12b04226
test "$(sha /usr/bin/mq_player)" = a5a6740435758bb3f3d008a4306c93a463c6634318957bbf32086bd7b00fabbc
test "$(sha /usr/data/lib/librt.so.1)" = "$(sha bridge/librt-ui-loader.so.1)"
actual=$(sha "$settings/module-ui.so")
expected=$(sha bridge/disc-settings.so)
if [ "$actual" != "$expected" ];then
 test "$actual" = d177c924ad5aa02349b58a7bbdd66efcc03949188844bea177a6f204c0b7a074
 cp bridge/disc-settings.so "$settings/module-ui.so.263-next"
 chmod 644 "$settings/module-ui.so.263-next"
 test "$(sha "$settings/module-ui.so.263-next")" = "$expected"
 mv "$settings/module-ui.so.263-next" "$settings/module-ui.so"
fi
printf '1.10.263\n' > "$settings/VERSION.263-next"
mv "$settings/VERSION.263-next" "$settings/VERSION"
sync
echo UI_BRIDGE_263_READY
