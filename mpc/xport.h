/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: the host's transport, block by block, as spans of song position to play.
 *
 * Plain C, no allocation, no blocking: called from the audio thread. Follows Open MPC's MIDI timing rules
 * (docs/MIDI_TIMING.md in open-mpc/mpc-vst-plugins): every block plays the stretch of song position it is about
 * to cover, sent at the block's start (a look-ahead of up to one block); a high-water mark ("sent_to") keeps
 * steps from playing twice when the host's position jitters or a tempo change steps it back; a loop end inside
 * the block splits it in two; any other jump re-anchors and cuts the notes that were sounding. */
#ifndef GEN1_XPORT_H
#define GEN1_XPORT_H

/* What the host says at the start of a block (VstTimeInfo, reduced). */
typedef struct {
    int playing;                    /* kVstTransportPlaying */
    int ppq_ok, tempo_ok;           /* kVstPpqPosValid, kVstTempoValid */
    int cycle_ok;                   /* kVstTransportCycleActive and kVstCyclePosValid */
    double ppq;                     /* song position at the block's first frame, in quarter notes */
    double tempo;                   /* BPM */
    double cycle_start, cycle_end;  /* the loop, in quarter notes */
} xp_time;

/* One stretch of song position [a, b) to play now. `at` is where `a` falls, in quarter notes after the block's
 * reported position (negative when the high-water mark is a little behind it). A span with `anchor` set starts
 * somewhere new (Start, a jump or the loop start): whatever counts steps restarts from `a`. */
typedef struct {
    double a, b, at;
    int anchor;
} xp_span;

enum {
    XP_START = 1,   /* the transport started in this block */
    XP_STOP = 2,    /* the transport stopped (no spans) */
    XP_CUT = 4,     /* stop every sounding note before anything else (stop or a jump) */
    XP_WRAP = 8     /* the loop end fell inside this block (two spans) */
};

typedef struct {
    int playing;
    double sent_to;     /* everything before this song position has been played */
} xp_state;

/* How far before the playhead a Start or jump looks, so a step reported a hair late still plays (Open MPC:
 * a little more than the host's jitter of about 0.001 quarter note). */
#define XP_EPS 0.002

void xp_reset(xp_state *s);

/* Fills up to two spans for a block of `frames` at `sr` Hz; returns how many. `*flags` gets XP_*. */
int xp_block(xp_state *s, const xp_time *t, int frames, double sr, xp_span sp[2], int *flags);

#endif
