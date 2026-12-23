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
gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -pthread -o build/unit_test test/unit_test.c testpat.c xport.c cv.c out.c presets.c -lasound
./build/unit_test
CORE="-DGEN_STANDALONE -I../app -I../android/app/src/main/cpp ../app/gen.c ../android/app/src/main/cpp/gen1_engine.c"
gcc -std=c11 -O2 -Wall -Wextra -Werror $CORE -o build/bridge_test test/bridge_test.c bridge.c presets.c xport.c testpat.c
./build/bridge_test
gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -pthread $CORE -o build/plugin_test test/plugin_test.c xport.c testpat.c \
    out.c cv.c bridge.c presets.c -lasound
./build/plugin_test
# (0.4.5: the random host once on the ARM CPU too: 32-bit long, its float conversions)
gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -pthread $CORE -o build/fuzz_test test/fuzz_test.c xport.c testpat.c \
    out.c cv.c bridge.c presets.c -lasound
FUZZ_STEPS=6000 ./build/fuzz_test 2>/dev/null

echo "== plugin $VERSION"
rm -rf out
mkdir -p "$DIR/VST"
# library FILE VERSION-TEXT DISPLAY: builds the plugin and checks what the MPC needs from it: only VSTPluginMain exported,
# libasound linked, an old enough glibc
library() {
    gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -fPIC -shared -fvisibility=hidden -pthread -Wl,-z,defs \
        -DPT_VERSION="$NUM" -DPT_VERSION_TEXT="\"$2\"" -DPT_DISPLAY="$3" \
        $CORE -o "$1" plugin.c xport.c testpat.c out.c cv.c bridge.c presets.c -lasound
    strip --strip-unneeded "$1"
    readelf -h "$1" | grep -E 'Class|Machine'
    readelf -d "$1" | grep NEEDED
    readelf -d "$1" | grep -q 'libasound.so.2'
    exports=$(nm -D --defined-only "$1" | awk '{ print $3 }' | sort | tr '\n' ' ')
    echo "exports: $exports"
    [ "$exports" = "VSTPluginMain " ]
    newest=$(objdump -T "$1" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -t. -k1,1n -k2,2n | tail -1)
    echo "newest glibc symbol: $newest (MPC OS 3.x has 2.39)"
    awk -v v="$newest" 'BEGIN { split(v, a, "."); exit !(a[1] < 2 || (a[1] == 2 && a[2] <= 36)) }'
}
library "$DIR/VST/$SO" "$VERSION ($COMMIT)" 1
# 0.10.1: the same plugin without audioMasterUpdateDisplay, for the stutter test (read-me S3): the file to put in the
# other's place
mkdir -p "out/Stutter test build"
library "out/Stutter test build/$SO" "$VERSION, stutter test build ($COMMIT)" 0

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
  "description": "GEN-1 test build: GEN-1 (or a fixed test pattern) sent to its own MIDI ports, for outboard gear through MPC tracks.",
  "license": "GPL-3.0-only"
}
JSON
cp porttest-readme.txt "out/$NAME - read me.txt"
# 0.5.9: the touchscreen skin, when skin/build_skin.sh has made it (CI does, on the host, before this)
if [ -d "skin/out/Plugin Skins" ]; then
    cp -r "skin/out/Plugin Skins" "$DIR/"
    cp skin/out/version.xml "$DIR/"
else
    echo "no skin (run skin/build_skin.sh first): the MPC shows its default page"
fi
# 0.5.0: where the app's exported preset slots go (read when the plugin loads)
mkdir -p "$DIR/GEN-1 presets"
printf '%s\n' "Put preset slots exported from the GEN-1 app (Rig > Preset slots > Export) in this folder." \
    "They appear in the plugin's preset list, after the built-in ones, next time the plugin loads." \
    > "$DIR/GEN-1 presets/put app presets here.txt"
ls -lR out
