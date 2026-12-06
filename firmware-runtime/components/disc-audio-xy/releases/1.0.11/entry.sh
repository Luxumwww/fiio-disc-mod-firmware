#!/bin/sh
unset LD_PRELOAD
set -eu
sha256sum -c SHA256SUMS >/dev/null
echo "XY 1.0.11 restored for compatible UI host"
