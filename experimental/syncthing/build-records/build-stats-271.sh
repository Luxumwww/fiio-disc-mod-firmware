#!/bin/sh
set -eu
project=$PWD/firmware_dev/features/sync-mode
cross=/tmp/disc-codex-sync-266.dKBiac
test -x "$cross/go/bin/go"
test -d "$cross/syncthing/lib/syncthing"
python3 "$project/build_syncthing.py" "$cross/syncthing"
export PATH="$cross/go/bin:$PATH" GOCACHE="$cross/gocache" GOPROXY=off GOTOOLCHAIN=local
export CGO_ENABLED=1 GOMIPS=softfloat EXTRA_LDFLAGS='-linkmode=external -extldflags=-static'
cd "$cross/syncthing"
gofmt -w lib/syncthing/disc_status.go
go run build.go -goos linux -goarch mipsle -cc "$cross/zig-x86_64-linux-0.15.2/zig cc -target mipsel-linux-musleabi" -no-upgrade -tags 'sqlite_omit_load_extension sqlite_dbstat netgo osusergo' build syncthing
cp syncthing "$project/build/syncthing-disc2"
sha256sum "$project/build/syncthing-disc2"
