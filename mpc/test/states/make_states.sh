#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# 0.6.4: writes the saved states state_test.c loads: for each older plugin version, a project saved untouched
# (seed 0) and one with every parameter moved (seed 1), each from a build of that version's tag. Run by hand when a
# version is added to the list (needs the repository's tags); the output is committed.
# usage: sh mpc/test/states/make_states.sh [version ...]   (0.8.0: the versions given, else all of them)
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
work=$(mktemp -d)
trap 'for d in "$work"/wt-*; do git -C "$repo" worktree remove --force "$d" 2>/dev/null || true; done; rm -rf "$work"' EXIT
for v in ${*:-0.5.2 0.5.3 0.5.4 0.5.5 0.6.8 0.7.2 0.7.3 0.7.13 0.8.1 0.9.0 0.10.0}; do
    wt="$work/wt-$v"
    git -C "$repo" worktree add -q --detach "$wt" "mpc-v$v"
    cp "$here/save_state.c" "$wt/mpc/"
    (cd "$wt/mpc" && cc -std=c11 -O1 -D_GNU_SOURCE -pthread -DGEN_STANDALONE -I../app -I../android/app/src/main/cpp \
        -o save_state save_state.c xport.c testpat.c out.c cv.c bridge.c presets.c ../app/gen.c \
        ../android/app/src/main/cpp/gen1_engine.c -lasound 2>&1 | grep -v "warning" || true)
    for seed in 0 1; do
        (cd "$wt/mpc" && ./save_state $seed "$here/v$v-$seed" 2>/dev/null)
    done
    echo "states: $v"
done
