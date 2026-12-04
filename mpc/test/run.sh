#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Host tests for the MPC plugin (xport.c, testpat.c, out.c, cv.c, bridge.c with GEN-1's core, plugin.c), every warning on, with the sanitizers.
# Needs the ALSA headers (libasound2-dev). CC=clang sh mpc/test/run.sh for the second compiler.
set -e
cd "$(dirname "$0")"
mkdir -p build
CC=${CC:-cc}
FLAGS="-std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined"
$CC $FLAGS -o build/xport_test xport_test.c ../xport.c ../testpat.c
./build/xport_test
$CC $FLAGS -D_GNU_SOURCE -pthread -o build/unit_test unit_test.c ../testpat.c ../xport.c ../cv.c ../out.c -lasound
./build/unit_test
CORE="-DGEN_STANDALONE -I../../app -I../../android/app/src/main/cpp ../../app/gen.c ../../android/app/src/main/cpp/gen1_engine.c"
$CC $FLAGS $CORE -o build/bridge_test bridge_test.c ../bridge.c ../xport.c ../testpat.c
./build/bridge_test
$CC $FLAGS -D_GNU_SOURCE -pthread $CORE -o build/plugin_test plugin_test.c ../xport.c ../testpat.c ../out.c ../cv.c \
    ../bridge.c -lasound
# alsa-lib keeps its parsed configuration for the life of the process: not a leak of ours
ASAN_OPTIONS=detect_leaks=0 ./build/plugin_test
