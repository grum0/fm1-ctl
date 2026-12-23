# SPDX-License-Identifier: GPL-3.0-or-later
# The native half of GEN-1 for Android: the generators (app/gen.c, with app/gen_cad.h) and the engine around them;
# from 0.9.0 the built-in sounds (app/snd.c) and their AAudio output (gen1_audio.c); from 0.21.0 the WAV export's
# loudness (app/loud.c), from 0.22.0 a break's tempo from its sound (app/beat.c).
# gen_cad.h is GPL-3.0-only (Cut-A-Dor's drum generator), so the library as a whole is under GPL-3.0-only.
cmake_minimum_required(VERSION 3.22.1)
project(gen1 C)

set(REPO ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..)

add_library(gen1 SHARED
    gen1_jni.c
    gen1_engine.c
    gen1_audio.c
    ${REPO}/app/gen.c
    ${REPO}/app/snd.c
    ${REPO}/app/loud.c
    ${REPO}/app/beat.c)
target_include_directories(gen1 PRIVATE ${REPO}/app)
target_compile_definitions(gen1 PRIVATE GEN_STANDALONE)
target_compile_options(gen1 PRIVATE -Wall -Wextra -O2)

find_library(log-lib log)
target_link_libraries(gen1 amidi aaudio m ${log-lib})
