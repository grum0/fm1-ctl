/* SPDX-License-Identifier: GPL-3.0-or-later */
/* LOUD: the WAV export's loudness (app 0.21.0). A meter of integrated loudness after ITU-R BS.1770-4 (K weighting,
 * 400 ms blocks every 100 ms, the -70 LUFS and -10 LU gates), a peak limiter, and the search for the gain into it that
 * brings a finished render to a target.
 *
 * The limiter looks ahead 4 ms, takes both sides down together and lets go over about 80 ms. It works on the peaks
 * between the samples too (four times oversampled), and nothing it puts out passes LOUD_CEIL (-1 dBTP), so a file made
 * louder never clips, there or in a converter after it.
 *
 * Portable C, float. No allocation, no I/O. Offline: for the export's own thread, not the audio thread. */
#pragma once
#include <stdint.h>

#define LOUD_CEIL 0.891f                         /* the limiter's ceiling: -1 dB */
#define LOUD_MAX_LIM 9.0f                        /* loud_find: the most the limiter may take off a peak, dB */
#define LOUD_NONE (-99.0f)                       /* too short or too quiet to have a loudness */

#define LOUD_NBIN 900                            /* the blocks' loudness by the tenth, -70.0 LUFS up */
typedef struct {
    double sh[5], hp[2];                         /* the two weighting filters: b0 b1 b2 a1 a2; a1 a2 (b 1 -2 1) */
    double z[2][4];                              /* their states, a side */
    double sum, hop[4];                          /* this 100 ms' energy, and the last four's */
    double e[LOUD_NBIN];                         /* the blocks' energies by their loudness */
    uint32_t n[LOUD_NBIN];
    uint32_t hopn, at, nhop;                     /* frames a hop, into this one, hops done */
} loud_meter_t;
void loud_init(loud_meter_t *m, int rate);
void loud_add(loud_meter_t *m, const float *lr, int n);   /* n stereo frames, interleaved */
float loud_lufs(const loud_meter_t *m);          /* so far (LOUD_NONE: nothing over the gates) */

#define LOUD_LOOK 768                            /* its look-ahead at most (4 ms at 192 kHz) */
#define LOUD_TAPS 24                             /* the oversampling filter's, a phase */
#define LOUD_RING 1024u                          /* its rings (a power of two, past the look-ahead and the taps) */
typedef struct {
    float gain, rel, env, low;                   /* the gain into it; its release; its gain now, and the lowest so far */
    double box;                                  /* the sum of the last `look` gains */
    float h[3][LOUD_TAPS];                       /* the three points between two samples */
    float in[2][LOUD_RING], g[LOUD_RING];        /* the sound waiting; the last gains */
    float mv[LOUD_RING];                         /* the lowest gain wanted over the look-ahead: a falling queue, */
    uint32_t mt[LOUD_RING], mh, mn;              /* the frame of each, its head and length */
    uint32_t t, look;                            /* frames taken; the look-ahead */
} loud_lim_t;
void loud_lim_init(loud_lim_t *l, int rate, float gain_db);
int loud_lim_delay(const loud_lim_t *l);         /* what comes out is this many frames behind what goes in */
void loud_lim_run(loud_lim_t *l, const float *in, float *out, int n);   /* (in and out may be the same) */

typedef struct { loud_meter_t m; loud_lim_t l; } loud_work_t;
/* The gain (dB) into the limiter that brings n frames to `target` LUFS, or as near as LOUD_MAX_LIM lets it (bare
 * drums can't get to -10 without being squashed flat); *was their loudness, *got the one the gain gives, *lim the most
 * the limiter takes off, dB (each may be NULL). */
float loud_find(loud_work_t *w, const float *lr, uint32_t n, int rate, float target, float *was, float *got, float *lim);
