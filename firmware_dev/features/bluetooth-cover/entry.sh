#!/bin/sh
unset LD_PRELOAD
set -eu
release=$(cd "${0%/*}" && pwd -P)
native=/usr/project/bluetoothd
plugins=/tmp/disc-bt-cover-plugins
stock=86daa803289dc27b5651ac3a750783780eee34bfa6a7022ca6ba8fa369a07dd0
patched=f08502df40f774c36613c59e7967d6c592ed07466f997d9b041a5a3841446e1b
mkdir -p /tmp/disc-runtime
lock=/tmp/disc-runtime/bt-cover-prepare.lock
n=0
while ! mkdir "$lock" 2>/dev/null;do
 n=$((n+1));[ "$n" -lt 100 ] || exit 5
 usleep 10000
done
trap 'rmdir "$lock" 2>/dev/null || :' EXIT
(cd "$release" && sha256sum -c SHA256SUMS >/dev/null)
sum=$(sha256sum "$native");sum=${sum%% *}
case "$sum" in "$stock"|"$patched") :;; *) echo 'Unsupported Bluetooth program';exit 1;;esac
mkdir -p "$plugins"
ln -snf "$release/disc-cover.so" "$plugins/disc-cover.so"
chmod 755 "$release/bluetoothd-cover"
if [ "$sum" = "$stock" ];then mount --bind "$release/bluetoothd-cover" "$native";fi
printf '%s\n' "$release" > /tmp/disc-runtime/bt-cover-prepared
rmdir "$lock"
trap - EXIT
# PLAYER calls this before either native sink launch path. The general
# component manager starts later and adopts the prepared mount as its owner.
if [ "${1:-}" = --prepare ];then echo 'Bluetooth cover ready before native BlueZ startup';exit 0;fi
fifo=/tmp/disc-runtime/bt-cover-owner.pipe
test -p "$fifo" || mkfifo "$fifo"
cleanup() {
 trap - EXIT TERM INT
 if [ -L "$plugins/disc-cover.so" ] && [ "$(readlink "$plugins/disc-cover.so")" = "$release/disc-cover.so" ];then
  rm -f "$plugins/disc-cover.so"
  umount "$native" 2>/dev/null || :
 fi
 rm -f "$fifo"
}
trap cleanup EXIT
trap 'exit 0' TERM INT
# Blocking owner, no periodic polling and no audio processing.
exec 3<>"$fifo"
while IFS= read -r message <&3;do [ "$message" != stop ] || exit 0;done
