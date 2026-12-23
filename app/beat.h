/* SPDX-License-Identifier: GPL-3.0-or-later */
/* BEAT: the tempo and the first hit of a drum loop, from its sound (app 0.22.0), for the player's breaks whose file
 * names don't say a tempo: so a loop with silence before it, or not cut to whole bars, can be sliced too.
 *
 * How: the sound's rises in three bands (lows for kicks, mids for snares, highs), 200 times a second; the first
 * strong one is taken as the bar's first beat; then every tempo from 65 to 184 BPM is scored by how well the hits sit on
 * its sixteenths and eighths counted from there, whether the snares fall on 2 and 4, how alike its bars are and whether
 * the sound is whole bars long, with a mild leaning to the tempos breaks are played at. A loop that is whole bars long
 * as it is stays uncut, and its length gives the tempo, as before.
 *
 * Portable C, float. No allocation (the caller's memory), no I/O. Not for the audio thread: it goes over the whole
 * sound (some tens of ms for a few bars). */
#pragma once
#include <stdint.h>

#define BEAT_HZ 200                              /* the rises' rate */
#define BEAT_SECS 30                             /* as much of the sound as it looks at, from the first hit */
#define BEAT_N (BEAT_HZ * BEAT_SECS)
typedef struct {
    float e[3][BEAT_N + 4];                      /* each band's rises */
    float t[BEAT_N / 4], w[3][BEAT_N / 4];       /* the hits: when (s, from the first), how strong in each band */
} beat_work_t;
typedef struct {
    int bpm10;                                   /* tempo x 10 */
    int alt10;                                   /* (0.23.0) twice or half that, when it could as well be; else 0 */
    int bars;                                    /* 1, 2, 4 or 8 */
    uint32_t from, frames;                       /* the loop: its first frame, its length (from + frames <= the sound's) */
    float score;                                 /* how sure: above BEAT_SURE it found one */
} beat_t;
#define BEAT_SURE 0.3f                          /* (steady noise gets 0.25, the loops it was fitted to 0.4 to 1.4) */
/* 1: found (out filled in); 0: no tempo in it that it is sure of */
int beat_find(beat_work_t *w, const int16_t *pcm, uint32_t frames, uint32_t rate, beat_t *out);
