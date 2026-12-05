/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: transport spans (see xport.h). */
#include "xport.h"

void xp_reset(xp_state *s)
{
    s->playing = 0;
    s->sent_to = 0.0;
}

static double dabs(double x) { return x < 0.0 ? -x : x; }

int xp_block(xp_state *s, const xp_time *t, int frames, double sr, xp_span sp[2], int *flags)
{
    *flags = 0;
    /* (0.4.5: a position, tempo or rate no host could mean, NaN included, counts as not playing) */
    const int sane = t->ppq > -1e9 && t->ppq < 1e9 && t->tempo >= 1.0 && t->tempo <= 1000.0 && sr >= 1000.0 &&
                     sr <= 1e6;
    if (!t->playing || !t->ppq_ok || !t->tempo_ok || !sane || frames <= 0) {
        if (s->playing) {
            *flags = XP_STOP | XP_CUT;
            s->playing = 0;
        }
        return 0;
    }

    const int loop = t->cycle_ok && t->cycle_end > t->cycle_start && t->cycle_start > -1e9 && t->cycle_end < 1e9;
    const double cs = t->cycle_start, ce = t->cycle_end, len = ce - cs;
    const double blk = (double)frames * t->tempo / (60.0 * sr);
    double p = t->ppq;
    /* A position reported a hair past the loop end (the host's jitter) is the loop start plus that much. */
    if (loop && p >= ce && p < ce + 1.0)
        p = cs + (p - ce);

    double start, at, amount;   /* play `amount` quarter notes from `start`, which falls `at` after p */
    int anchor = 0;

    if (!s->playing) {
        /* Start: the first step at or after the playhead (less the jitter allowance) is the first played. */
        s->playing = 1;
        *flags |= XP_START;
        anchor = 1;
        start = p - XP_EPS;
        if (loop && p >= cs && start < cs)
            start = cs;
        at = start - p;
        amount = blk - at;
    } else {
        /* How far the host's position is ahead of what has been played. Inside a loop it is measured around
         * the loop, so a wrap seen a block early or late by either side (the host's jitter, the look-ahead) is
         * a small distance, not a jump. */
        double d = p - s->sent_to;
        if (loop && p >= cs && p < ce && s->sent_to >= cs && s->sent_to <= ce) {
            if (d > 0.5 * len)
                d -= len;
            else if (d < -0.5 * len)
                d += len;
        }
        if (dabs(d) < 1.0) {
            /* Carry on. Covers the jitter, and a tempo change that steps the position back a little: then
             * amount <= 0 and nothing plays until the position catches up. */
            start = s->sent_to;
            at = -d;
            amount = blk + d;
        } else {
            /* A loop wrap the host didn't report, or a locate: cut the notes, re-anchor. Backward with no loop
             * reported: start at the position itself, since the last block's look-ahead may already have
             * played the step there (under the pre-wrap position). */
            *flags |= XP_CUT;
            anchor = 1;
            if (p < s->sent_to && !loop) {
                start = p;
            } else {
                start = p - XP_EPS;
                if (loop && p >= cs && start < cs)
                    start = cs;
            }
            at = start - p;
            amount = blk - at;
        }
    }

    if (amount <= 0.0)
        return 0;

    if (loop && start < ce && start + amount > ce) {
        /* The loop end falls inside: play up to it, then from the loop start for the rest. */
        sp[0].a = start; sp[0].b = ce; sp[0].at = at; sp[0].anchor = anchor;
        sp[1].a = cs; sp[1].b = cs + (start + amount - ce); sp[1].at = at + (ce - start); sp[1].anchor = 1;
        *flags |= XP_WRAP;
        s->sent_to = sp[1].b;
        return 2;
    }

    sp[0].a = start; sp[0].b = start + amount; sp[0].at = at; sp[0].anchor = anchor;
    s->sent_to = sp[0].b;
    return 1;
}
