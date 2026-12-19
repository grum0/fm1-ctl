/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GEN-1 for Android: the built-in sounds' output (app 0.9.0, gen1_audio.c): an AAudio stream that plays the kits of
 * app/snd.c. The output sink (gen1_jni.c) puts a channel's messages in the kits' queue instead of MIDI out while a
 * kit plays that channel. */
#pragma once
#include <stdint.h>
#include "snd.h"

extern snd_t gen1_snd;

void gen1_audio_init(void);                      /* once, before anything else here */
int gen1_audio_set(int on);                      /* open (1) or close (0) the output: 0, or an AAudio error */
void gen1_audio_poll(void);                      /* the clock thread, outside the engine's lock: a lost stream
                                                  * opened again, the buffer grown after underruns */
/* for the screen: [0] open, [1] sample rate, [2] frames per burst, [3] buffer frames, [4] the delay added (ms),
 * [5] underruns, [6] messages dropped, [7] the last error (0 none) */
void gen1_audio_info(int32_t out[8]);
