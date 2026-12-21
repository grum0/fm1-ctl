/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin, test build (work-order item 10.1): a fixed four-part pattern played from the spans of
 * xport.h, and the notes it holds. Plain C, no allocation, no blocking.
 *
 * The pattern is a function of the song position (the 16th index k = 4 x quarter notes), never of a step count,
 * so a lost or re-covered block costs at most a note, never the phase. Per 4/4 bar:
 *   A  drums  kick 36 on each beat, closed hat 43 on each "and"      8 notes   (Tanzbaer Lite, ch 4)
 *   B  bass   8ths, 36 on the beat and 48 on the "and"               8 notes   (MB-33, ch 12)
 *   C  lead   60 on beats 2 and 4                                    2 notes   (Monologue, ch 3)
 *   D  long   one note held 3 beats from beat 1: 60 in odd bars,     1 note    (JV-1010 part 1, ch 13)
 *             67 in even bars, so a jump or loop is audible
 * Note-offs run on their own clock, which keeps counting across loop wraps, so a note held over the loop end
 * still ends on time. A jump or stop cuts every sounding note.
 * The timing pattern (tp_cfg.sixteenths, item 10.2) is part A's kick on every 16th, nothing else: 16 notes a bar to
 * record back into the MPC and read the offsets from its event list. */
#ifndef GEN1_TESTPAT_H
#define GEN1_TESTPAT_H

#include "xport.h"

#define TP_PARTS 4
#define TP_HELD 16

typedef struct {
    int frame;              /* where in the block (0 .. frames-1) */
    unsigned char part;     /* 0..3 = A..D */
    unsigned char port;     /* 0 = the shared port, 1..4 = the part's own port */
    unsigned char st;       /* 0x90 | channel or 0x80 | channel */
    unsigned char note, vel;
} tp_ev;

typedef struct {
    unsigned char part, port, chan, note;
    double off;             /* on the note clock */
} tp_held;

typedef struct {
    long next_k;            /* first 16th not played yet */
    double clock;           /* note clock: song position played so far, counting on across wraps and jumps */
    int nheld;
    tp_held held[TP_HELD];
} tp_state;

typedef struct {
    int chan[TP_PARTS];     /* 0..15 */
    int four_ports;         /* 0: every part on port 0; else part i on port[i], or 1 + i where that is 0 */
    unsigned char port[TP_PARTS];   /* (0.8.0: Routing Per part sends the test's parts to parts' own ports) */
    int only;               /* 0: all parts; 1..4: that part alone */
    int sixteenths;         /* timing test (10.2): part A plays 36 on every 16th instead, the rest are silent */
} tp_cfg;

void tp_reset(tp_state *s);

/* Note-offs for everything held, at `frame`; returns the count written (at most `max`; whatever doesn't fit
 * stays held for the next call). */
int tp_all_off(tp_state *s, int frame, tp_ev *out, int max);

/* The events of one block, in time order (offs before ons at the same frame). `ppf` = quarter notes per
 * frame. Ons that don't fit in `max` or in the held table are dropped and counted in `*dropped`. */
int tp_block(tp_state *s, const tp_cfg *c, const xp_span *sp, int nsp, int flags,
             double ppf, int frames, tp_ev *out, int max, unsigned long *dropped);

#endif
