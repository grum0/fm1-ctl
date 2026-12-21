/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin, test build: the fixed pattern (see testpat.h). */
#include "testpat.h"

void tp_reset(tp_state *s)
{
    s->next_k = 0;
    s->clock = 0.0;
    s->nheld = 0;
}

static long floor_div(long a, long b) { long q = a / b; return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q; }
static long floor_mod(long a, long b) { return a - floor_div(a, b) * b; }

/* First 16th at or after song position x. */
static long first_k(double x)
{
    double y = x * 4.0 - 1e-9;
    long k = (long)y;
    if ((double)k < y)
        k++;
    return k;
}

static int frame_of(double beats_after_block_start, double ppf, int frames)
{
    double f = beats_after_block_start / ppf;
    if (!(f > 0.0))                     /* (0.4.5: and NaN) */
        return 0;
    if (f >= (double)(frames - 1))
        return frames - 1;
    return (int)f;
}

static void drop_held(tp_state *s, int i)
{
    s->held[i] = s->held[--s->nheld];
}

static int put_off(const tp_held *h, int frame, tp_ev *out, int n, int max)
{
    if (n >= max)
        return n;
    out[n].frame = frame;
    out[n].part = h->part;
    out[n].port = h->port;
    out[n].st = (unsigned char)(0x80 | h->chan);
    out[n].note = h->note;
    out[n].vel = 0;
    return n + 1;
}

int tp_all_off(tp_state *s, int frame, tp_ev *out, int max)
{
    int n = 0;
    while (s->nheld > 0 && n < max) {
        n = put_off(&s->held[s->nheld - 1], frame, out, n, max);
        s->nheld--;
    }
    return n;
}

/* Offs due up to clock time `upto` (inclusive when `incl`), earliest first, placed by `base`: the note clock at
 * the block's reported position. */
static int offs_until(tp_state *s, double upto, int incl, double base, double ppf, int frames,
                      tp_ev *out, int n, int max)
{
    for (;;) {
        int best = -1;
        for (int i = 0; i < s->nheld; i++) {
            double o = s->held[i].off;
            if ((incl ? o <= upto : o < upto) && (best < 0 || o < s->held[best].off))
                best = i;
        }
        if (best < 0 || n >= max)
            return n;
        n = put_off(&s->held[best], frame_of(s->held[best].off - base, ppf, frames), out, n, max);
        drop_held(s, best);
    }
}

/* What part `p` plays on 16th k: note, velocity and gate (quarter notes); returns 0 if nothing. */
static int pattern(int p, long k, int sixteenths, int *note, int *vel, double *gate)
{
    long s16 = floor_mod(k, 16), bar = floor_div(k, 16);
    if (sixteenths) {
        if (p != 0)
            return 0;
        *note = 36; *vel = 100; *gate = 0.1;
        return 1;
    }
    switch (p) {
    case 0:
        if (s16 % 4 == 0) { *note = 36; *vel = 100; *gate = 0.2; return 1; }
        if (s16 % 4 == 2) { *note = 43; *vel = 80; *gate = 0.1; return 1; }
        return 0;
    case 1:
        if (s16 % 2 == 0) { *note = s16 % 4 == 0 ? 36 : 48; *vel = 100; *gate = 0.2; return 1; }
        return 0;
    case 2:
        if (s16 == 4 || s16 == 12) { *note = 60; *vel = 100; *gate = 0.25; return 1; }
        return 0;
    default:
        if (s16 == 0) { *note = floor_mod(bar, 2) == 0 ? 60 : 67; *vel = 90; *gate = 3.0; return 1; }
        return 0;
    }
}

int tp_block(tp_state *s, const tp_cfg *c, const xp_span *sp, int nsp, int flags,
             double ppf, int frames, tp_ev *out, int max, unsigned long *dropped)
{
    int n = 0;
    if (flags & XP_CUT)
        n = tp_all_off(s, 0, out, max);

    for (int i = 0; i < nsp; i++) {
        const xp_span *v = &sp[i];
        /* Note clock at the block's reported position, so clock time t maps to (t - base) quarter notes after
         * the block's first frame. */
        const double base = s->clock - v->at;
        long k = first_k(v->a);
        if (!v->anchor && k < s->next_k)
            k = s->next_k;
        for (; (double)k / 4.0 < v->b; k++) {
            const double t = s->clock + ((double)k / 4.0 - v->a);
            n = offs_until(s, t, 1, base, ppf, frames, out, n, max);
            const int f = frame_of(t - base, ppf, frames);
            for (int p = 0; p < TP_PARTS; p++) {
                int note, vel;
                double gate;
                if ((!c->sixteenths && c->only && c->only != p + 1) || !pattern(p, k, c->sixteenths, &note, &vel, &gate))
                    continue;
                const unsigned char port = (unsigned char)(!c->four_ports ? 0 : c->port[p] ? c->port[p] : 1 + p);
                const unsigned char chan = (unsigned char)(c->chan[p] & 15);
                /* The same note still held on that port and channel: end it first. */
                for (int h = 0; h < s->nheld; h++) {
                    if (s->held[h].port == port && s->held[h].chan == chan && s->held[h].note == note) {
                        if (n < max) {
                            n = put_off(&s->held[h], f, out, n, max);
                            drop_held(s, h);
                        }
                        break;
                    }
                }
                if (n >= max || s->nheld >= TP_HELD) {
                    (*dropped)++;
                    continue;
                }
                tp_held *h = &s->held[s->nheld++];
                h->part = (unsigned char)p; h->port = port; h->chan = chan; h->note = (unsigned char)note;
                h->off = t + gate;
                out[n].frame = f; out[n].part = (unsigned char)p; out[n].port = port;
                out[n].st = (unsigned char)(0x90 | chan); out[n].note = (unsigned char)note;
                out[n].vel = (unsigned char)vel;
                n++;
            }
        }
        s->next_k = k;
        s->clock += v->b - v->a;
        n = offs_until(s, s->clock, 0, base, ppf, frames, out, n, max);
    }
    return n;
}
