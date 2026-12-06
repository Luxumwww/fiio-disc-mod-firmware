#!/bin/sh
unset LD_PRELOAD
set -eu
root=/usr/data/disc-runtime
settings=/usr/data/disc-settings
release=$(pwd -P)
test "$release" = "$root/components/disc-bt-meter/releases/1.3.256"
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
 test "$actual" = 2679ccb9f5f2e226685b902556fbcb760e47075a4fe7fa700ad64cb588a8b1ae
 cp bridge/disc-settings.so "$settings/module-ui.so.256-next"
 chmod 644 "$settings/module-ui.so.256-next"
 test "$(sha "$settings/module-ui.so.256-next")" = "$expected"
 mv "$settings/module-ui.so.256-next" "$settings/module-ui.so"
fi
printf '1.10.256\n' > "$settings/VERSION.256-next"
mv "$settings/VERSION.256-next" "$settings/VERSION"
sync
echo UI_BRIDGE_256_READY
