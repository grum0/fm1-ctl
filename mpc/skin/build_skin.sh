#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# GEN-1 Port Test's touchscreen skin (0.5.9), with host tools (gcc, the ALSA headers, Python 3 with Pillow):
#   sh mpc/skin/build_skin.sh [out dir]      (default: mpc/skin/out)
# Builds the plugin's parameter list (params_dump.c, from plugin.c itself) and the skin from it (make_skin.py):
#   <out>/Plugin Skins/...  and  <out>/version.xml   (mpc/build.sh copies both into the plugin folder)
#   <out>/preview/<page>.png                         (the pages as they should look, for checking off the MPC)
set -eu
cd "$(dirname "$0")"
OUT=$(mkdir -p "${1:-out}" && cd "${1:-out}" && pwd)
mkdir -p build
CORE="-DGEN_STANDALONE -I../../app -I../../android/app/src/main/cpp ../../app/gen.c ../../android/app/src/main/cpp/gen1_engine.c"
# shellcheck disable=SC2086
gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -pthread $CORE -o build/params_dump params_dump.c \
    ../xport.c ../testpat.c ../out.c ../cv.c ../bridge.c ../presets.c -lasound -ldl
./build/params_dump 2>/dev/null > build/params.json
rm -rf "$OUT/Plugin Skins" "$OUT/preview" "$OUT/version.xml"
# version.xml's four numbers: 0.5.9 -> 0.5.9.0
python3 make_skin.py build/params.json "$OUT" "$(cat ../VERSION).0"
