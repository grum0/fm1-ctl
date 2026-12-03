#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Builds the MPC plugin for the Live II (32-bit ARM, MPC OS 3.10.1+) and lays out the folder the MPC loads:
#   out/VST2 Plugins/grumo - VST - GEN-1 Port Test/plugin.json
#   out/VST2 Plugins/grumo - VST - GEN-1 Port Test/VST/gen1-porttest-arm32.so
#   out/GEN-1 Port Test - read me.txt
# Run inside an armhf Debian container (CI: arm32v7/gcc:12-bookworm under QEMU, glibc 2.36; MPC OS 3.x has 2.39),
# from the repository root. Also runs the host tests there, so they pass on 32-bit ARM too.
set -eu
cd "$(dirname "$0")"

if ! [ -e /usr/include/alsa/asoundlib.h ]; then
    apt-get update -qq
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends libasound2-dev > /dev/null
fi

VERSION=$(cat VERSION)
NUM=$(echo "$VERSION" | awk -F. '{ print $1 * 10000 + $2 * 100 + $3 }')
NAME="GEN-1 Port Test"
VENDOR="grumo"
DIR="out/VST2 Plugins/$VENDOR - VST - $NAME"
SO="gen1-porttest-arm32.so"
COMMIT=$(printf '%.7s' "${GITHUB_SHA:-local}")

uname -m
gcc --version | head -1

echo "== host tests on this CPU (no sanitizers under emulation)"
mkdir -p build
gcc -std=c11 -O2 -Wall -Wextra -Werror -o build/xport_test test/xport_test.c xport.c testpat.c
./build/xport_test
gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -o build/unit_test test/unit_test.c testpat.c xport.c cv.c -lasound
./build/unit_test
gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -pthread -o build/plugin_test test/plugin_test.c xport.c testpat.c \
    out.c cv.c -lasound
./build/plugin_test

echo "== plugin $VERSION"
rm -rf out
mkdir -p "$DIR/VST"
gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -fPIC -shared -fvisibility=hidden -pthread -Wl,-z,defs \
    -DPT_VERSION="$NUM" -DPT_VERSION_TEXT="\"$VERSION ($COMMIT)\"" \
    -o "$DIR/VST/$SO" plugin.c xport.c testpat.c out.c cv.c -lasound
strip --strip-unneeded "$DIR/VST/$SO"

# What the MPC needs from the library: only VSTPluginMain exported, libasound linked, an old enough glibc.
readelf -h "$DIR/VST/$SO" | grep -E 'Class|Machine'
readelf -d "$DIR/VST/$SO" | grep NEEDED
readelf -d "$DIR/VST/$SO" | grep -q 'libasound.so.2'
exports=$(nm -D --defined-only "$DIR/VST/$SO" | awk '{ print $3 }' | sort | tr '\n' ' ')
echo "exports: $exports"
[ "$exports" = "VSTPluginMain " ]
newest=$(objdump -T "$DIR/VST/$SO" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -t. -k1,1n -k2,2n | tail -1)
echo "newest glibc symbol: $newest (MPC OS 3.x has 2.39)"
awk -v v="$newest" 'BEGIN { split(v, a, "."); exit !(a[1] < 2 || (a[1] == 2 && a[2] <= 36)) }'

cat > "$DIR/plugin.json" <<JSON
{
  "name": "$NAME",
  "manufacturer": "$VENDOR",
  "version": "$VERSION",
  "format": "vst2",
  "kind": "instrument",
  "uid": "G1PT",
  "category": "Sequencer",
  "numInputs": 0,
  "numOutputs": 2,
  "file32": "VST/$SO",
  "description": "GEN-1 test build: a fixed four-part pattern sent to its own MIDI ports, for checking the route to outboard gear.",
  "license": "GPL-3.0-only"
}
JSON
cp porttest-readme.txt "out/$NAME - read me.txt"
ls -lR out
