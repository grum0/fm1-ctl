/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GEN-1 for Android: the built-in sounds' output (app 0.9.0, gen1_audio.c): an AAudio stream that plays the kits of
 * app/snd.c. The output sink (gen1_jni.c) puts a channel's messages in the kits' queue instead of MIDI out while a
 * kit plays that channel. */
#pragma once
#include <pthread.h>
#include <stdint.h>
#include "snd.h"

extern snd_t gen1_snd;

void gen1_audio_init(void);                      /* once, before anything else here */
int gen1_audio_set(int on);                      /* open (1) or close (0) the output: 0, or an AAudio error */
void gen1_audio_poll(void);                      /* the clock thread, outside the engine's lock: a lost stream
                                                  * opened again, or in another mode; the buffer grown after
                                                  * underruns */
/* 0.10.0, the sampler's sounds, from a loader thread (never the audio thread): a WAV file's bytes decoded into a slot
 * (the built-in sounds' tempo from their table, a player's break's from its name or length); the tempo x 10 (0 for a
 * hit), or -1 if it isn't a WAV or there is no memory. A sound it replaces is freed once the audio thread can no
 * longer be reading it (gen1_audio_poll). Clearing a slot the same way. */
int gen1_snd_load(int slot, const uint8_t *wav, size_t len, const char *name);
void gen1_snd_clear(int slot);
void gen1_snd_info(int slot, int32_t out[5]);   /* a slot's frames, rate, tempo x 10, (0.22.0) 1 for a break's bars out
                                                 * of a longer sound, (0.23.0) its other tempo x 10 (0s if empty) */

/* 0.16.0, the WAV export, off the audio thread: replaced sounds kept (not freed) while held; and dst made a silent
 * copy of the sounds (their settings, programs, the mix: snd_copy), by the audio thread between two blocks, or here
 * under `engine` (the lock the queue's writer holds) when no stream runs. 0, or -1 (a stream that doesn't run). */
void gen1_audio_hold(int on);
int gen1_audio_copy(snd_t *dst, pthread_mutex_t *engine);

/* 0.28.0, Screen recording: on, the stream goes through the system's mixer, where Android's screen recorder hears it (a
 * longer path); off, low latency. Any thread; the clock thread opens the stream again (gen1_audio_poll). And how long
 * MIDI out waits to stay with the built-in sounds, ns: their delay while it is on, else 0. */
void gen1_audio_rec(int on);
int64_t gen1_audio_out_lag(void);

/* for the screen: [0] open, [1] sample rate, [2] frames per burst, [3] buffer frames, [4] the delay added (ms),
 * [5] underruns, [6] messages dropped, [7] the last error (0 none); 0.28.0: [8] opened for Screen recording, [9] on MMAP
 * (1), through the mixer (0), or not known (-1) */
#define GEN1_AUDIO_NINFO 10
void gen1_audio_info(int32_t out[GEN1_AUDIO_NINFO]);
