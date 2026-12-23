#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Host tests for the MPC plugin (xport.c, testpat.c, out.c, cv.c, bridge.c with GEN-1's core, plugin.c), every warning on, with the sanitizers.
# Needs the ALSA headers (libasound2-dev). CC=clang sh mpc/test/run.sh for the second compiler.
set -e
cd "$(dirname "$0")"
mkdir -p build
python3 ../../android/tools/profiles/make_profiles.py --check   # (0.6.6: the one instrument list, generated up to date)
if python3 -c "import PIL" 2>/dev/null; then   # (0.6.0: the touchscreen skin, built and checked against the parameters)
    sh ../skin/build_skin.sh "$PWD/build/skin" > /dev/null
    python3 skin_check.py build/skin
else
    echo "mpc skin_check: skipped (no Pillow)"
fi
CC=${CC:-cc}
FLAGS="-std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined"
$CC $FLAGS -o build/xport_test xport_test.c ../xport.c ../testpat.c
./build/xport_test
$CC $FLAGS -D_GNU_SOURCE -pthread -o build/unit_test unit_test.c ../testpat.c ../xport.c ../cv.c ../out.c ../presets.c -lasound
./build/unit_test
CORE="-DGEN_STANDALONE -I../../app -I../../android/app/src/main/cpp ../../app/gen.c ../../android/app/src/main/cpp/gen1_engine.c"
$CC $FLAGS $CORE -o build/bridge_test bridge_test.c ../bridge.c ../presets.c ../xport.c ../testpat.c
./build/bridge_test
$CC $FLAGS -D_GNU_SOURCE -pthread $CORE -o build/plugin_test plugin_test.c ../xport.c ../testpat.c ../out.c ../cv.c \
    ../bridge.c ../presets.c -lasound
# alsa-lib keeps its parsed configuration for the life of the process: not a leak of ours
ASAN_OPTIONS=detect_leaks=0 ./build/plugin_test
# 0.10.1: the stutter test build too: no display update asked of the host, the moved values reported all the same
$CC $FLAGS -DPT_DISPLAY=0 -D_GNU_SOURCE -pthread $CORE -o build/plugin_test_nd plugin_test.c ../xport.c ../testpat.c \
    ../out.c ../cv.c ../bridge.c ../presets.c -lasound
ASAN_OPTIONS=detect_leaks=0 ./build/plugin_test_nd
# 0.6.4: projects saved by 0.5.2-0.5.5 load the same (states/: written by those versions' builds)
$CC $FLAGS -D_GNU_SOURCE -pthread $CORE -o build/state_test state_test.c ../xport.c ../testpat.c ../out.c ../cv.c \
    ../bridge.c ../presets.c -lasound
ASAN_OPTIONS=detect_leaks=0 ./build/state_test states v0.5.2-0 v0.5.2-1 v0.5.3-0 v0.5.3-1 v0.5.4-0 v0.5.4-1 \
    v0.5.5-0 v0.5.5-1 v0.6.8-0 v0.6.8-1 v0.7.2-0 v0.7.2-1 v0.7.3-0 v0.7.3-1 v0.7.13-0 v0.7.13-1 v0.8.1-0 v0.8.1-1 v0.9.0-0 v0.9.0-1 v0.10.0-0 \
    v0.10.0-1 2>/dev/null
# crash-proofing (0.4.5): a random host, three seeds; also float-to-int conversions out of range (undefined)
$CC $FLAGS -fsanitize=float-cast-overflow,float-divide-by-zero -D_GNU_SOURCE -pthread $CORE -o build/fuzz_test fuzz_test.c \
    ../xport.c ../testpat.c ../out.c ../cv.c ../bridge.c ../presets.c -lasound
for seed in 1 2 3; do
    FUZZ_SEED=$seed FUZZ_STEPS=${FUZZ_STEPS:-20000} ASAN_OPTIONS=detect_leaks=0 ./build/fuzz_test 2>/dev/null
done
