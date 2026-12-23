#!/bin/sh
# Builds and runs the engine's host test with every warning on, as the Android build does, then checks the
# generators' output against the golden fingerprints (render.c; `build/render golden --update` after a change made
# on purpose, said in the commit), then the built-in sounds (snd_test.c).
set -e
cd "$(dirname "$0")"
mkdir -p build
FLAGS="-std=c11 -I../../app -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined"
cc $FLAGS -o build/engine_test engine_test.c
./build/engine_test
cc $FLAGS -o build/render render.c
./build/render golden
if command -v clang > /dev/null 2>&1; then     # (0.19.0: both compilers must make the same patterns; no sanitizers here)
    clang -std=c11 -I../../app -O2 -Wall -Wextra -Werror -o build/render_clang render.c
    ./build/render_clang golden
fi
cc $FLAGS -o build/snd_test snd_test.c -lm      # (0.9.0: the built-in sounds; `build/snd_test wav DIR` writes demos)
./build/snd_test
