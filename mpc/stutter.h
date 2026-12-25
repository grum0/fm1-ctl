/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: the stutter log (0.10.7, read-me S3). It notes what happened and when, so that a report written
 * after a stutter says which it was: the whole MPC stalled, or only GEN-1's notes came late.
 *
 * How it tells them apart. A block should come every block length. How late one comes is measured against the
 * earliest the blocks have been coming in this play (`base`), so the sound card's buffer and its clock's drift don't
 * count. When a block comes late:
 *  - the next ones come at once until they are back in time: the MPC's buffer covered it and its own tracks went on,
 *    but GEN-1's notes in those blocks left late, since MIDI goes out when the block runs            -> SL_LATE
 *  - they stay late for good: the sound itself stopped for that long, the metronome with it          -> SL_LOST
 *  - they stay late and the song's position has moved on by it: the MPC played on without GEN-1      -> SL_SKIP
 * What GEN-1 can't see is what the MPC does with a note after it was sent.
 *
 * Threads. Everything is preallocated. The audio thread writes the plays' totals and a ring of events; whoever sets a
 * parameter writes a ring of changes (any thread, no lock); the worker empties both into its own lists (sl_view),
 * which the report is written from. A full ring loses lines and says how many. The clock comes from the caller. */
#ifndef GEN1_STUTTER_H
#define GEN1_STUTTER_H

#include <stdint.h>
#include <string.h>

#define SL_RING 64              /* events on their way to the worker (powers of two) */
#define SL_CHG 256              /* parameter changes on their way */
#define SL_PLAYS 8              /* the last plays' totals */
#define SL_SETTLE_US 600000.0   /* late for this long: it isn't catching up */
#define SL_ROOM_US 2000.0       /* late is more than the longest block and this */
#define SL_STEP_US 1500.0       /* a smaller loss, seen as every block of a second being this much later */

enum { SL_START, SL_STOP, SL_LATE, SL_LOST, SL_SKIP, SL_OWN };

/* One play's totals: written by the audio thread, read by the worker (32-bit atomics). Times in ms since the plugin
 * loaded, positions in quarter notes x 100, lengths in microseconds. */
enum {
    PL_NO, PL_AT, PL_END,                       /* which play (1..), its start, its end (0: still playing) */
    PL_NOTES,                                   /* note-ons handed to the MIDI output */
    PL_BLOCK,                                   /* the longest block's length */
    PL_GAP_US, PL_GAP_AT, PL_GAP_POS,           /* the longest time between two blocks */
    PL_LATE_N, PL_LATE_US, PL_LATE_NOTES,       /* late and caught up: how often, the most, the note-ons in it */
    PL_LATE_AT, PL_LATE_POS,
    PL_LOST_N, PL_LOST_US, PL_LOST_MAX,         /* the sound stopped: how often, for how long in all, the most */
    PL_LOST_AT, PL_LOST_POS,
    PL_SKIP_N, PL_SKIP_US,                      /* the song went on without GEN-1: how often, how long in all */
    PL_OWN_US, PL_OWN_AT, PL_OWN_POS,           /* the longest GEN-1 took for a block */
    PL_FAIL,                                    /* messages the MIDI output refused */
    PL_FAST,                                    /* faster than real time (a bounce): nothing to judge */
    PL_COUNT
};

typedef struct {
    uint32_t at;                /* ms since the plugin loaded */
    int32_t pos;                /* quarter notes x 100 */
    int32_t kind;
    int32_t gap;                /* the longest time between two blocks in it, us (SL_START / SL_STOP: the play) */
    int32_t late;               /* how late, or how much was lost, us */
    int32_t ms;                 /* until it had caught up, ms */
    int32_t notes;              /* note-ons sent while late */
    int32_t own;                /* the longest GEN-1 took for a block around it, us */
} sl_ev;

typedef struct {                /* all atomics: any thread writes, the worker reads and checks `seq` */
    uint32_t seq;               /* the change's number + 1 when it is whole, 0 while it is written */
    uint32_t at;
    int32_t pos, par, aux, from, to;
} sl_chg;

typedef struct {
    /* audio thread only */
    int on, first;
    int32_t *p;                 /* this play's totals */
    int32_t no;
    double t0, run, prev;       /* the first block's time, the blocks' length since, the last block's time (us) */
    double base, raised;        /* the earliest the blocks have come; how much of that was added as lost */
    double blk, own_last;       /* the longest block; what GEN-1 took for the last one */
    double win_t, win_min;      /* the running second: when it began, the least late block in it */
    double win_gap[2];          /* the longest time between blocks in it and in the one before, for its loss */
    uint32_t win_at[2];
    int32_t win_pos[2];
    double now;                 /* this block's time */
    uint32_t now_ms, own_ev;    /* (own_ev: when a long block was last noted) */
    int32_t now_pos;
    unsigned long fail0;
    int ep;                     /* a late spell is going on: */
    double ep_t, ep_gap, ep_late, ep_tail, ep_jump, ep_own;
    uint32_t ep_at;
    int32_t ep_pos, ep_notes;
    /* shared */
    int32_t play[SL_PLAYS][PL_COUNT];
    uint32_t head, tail, lost;  /* the events' ring: written by the audio thread, emptied by the worker */
    sl_ev ev[SL_RING];
    uint32_t chg_head;
    sl_chg chg[SL_CHG];
} slog;

static inline void pl_set(int32_t *p, int i, double v)
{
    const int32_t k = !(v > -2e9) ? 0 : v >= 2e9 ? 2000000000 : (int32_t)v;
    __atomic_store_n(&p[i], k, __ATOMIC_RELAXED);
}
static inline int32_t pl_get(const int32_t *p, int i) { return __atomic_load_n(&p[i], __ATOMIC_RELAXED); }
static inline void pl_add(int32_t *p, int i, double v) { pl_set(p, i, (double)pl_get(p, i) + v); }
static inline int32_t sl_us(double v) { return !(v > -2e9) ? 0 : v >= 2e9 ? 2000000000 : (int32_t)v; }

/* ---- audio thread ---- */

static inline void sl_push(slog *l, int kind, uint32_t at, int32_t pos, double gap, double late, double ms, int notes,
                           double own)
{
    const uint32_t h = l->head;
    if (h - __atomic_load_n(&l->tail, __ATOMIC_ACQUIRE) >= SL_RING) {
        __atomic_store_n(&l->lost, l->lost + 1u, __ATOMIC_RELAXED);
        return;
    }
    l->ev[h & (SL_RING - 1)] = (sl_ev){ at, pos, kind, sl_us(gap), sl_us(late), sl_us(ms), notes, sl_us(own) };
    __atomic_store_n(&l->head, h + 1u, __ATOMIC_RELEASE);
}

/* The late spell is over: `loss` us of it stayed (0: caught up). */
static inline void sl_settle(slog *l, double loss)
{
    int32_t *p = l->p;
    l->ep = 0;
    if (!(loss > 0.0)) {
        pl_add(p, PL_LATE_N, 1);
        pl_add(p, PL_LATE_NOTES, l->ep_notes);
        if (l->ep_late > pl_get(p, PL_LATE_US)) {
            pl_set(p, PL_LATE_US, l->ep_late);
            pl_set(p, PL_LATE_AT, l->ep_at);
            pl_set(p, PL_LATE_POS, l->ep_pos);
        }
        sl_push(l, SL_LATE, l->ep_at, l->ep_pos, l->ep_gap, l->ep_late, (l->now - l->ep_t) / 1000.0, l->ep_notes, l->ep_own);
        return;
    }
    l->base += loss;
    if (l->ep_jump > loss * 0.5) {
        pl_add(p, PL_SKIP_N, 1);
        pl_add(p, PL_SKIP_US, loss);
        sl_push(l, SL_SKIP, l->ep_at, l->ep_pos, l->ep_gap, loss, 0, l->ep_notes, l->ep_own);
        return;
    }
    l->raised += loss;
    pl_add(p, PL_LOST_N, 1);
    pl_add(p, PL_LOST_US, loss);
    if (loss > pl_get(p, PL_LOST_MAX)) {
        pl_set(p, PL_LOST_MAX, loss);
        pl_set(p, PL_LOST_AT, l->ep_at);
        pl_set(p, PL_LOST_POS, l->ep_pos);
    }
    sl_push(l, SL_LOST, l->ep_at, l->ep_pos, l->ep_gap, loss, 0, l->ep_notes, l->ep_own);
}

static inline void sl_end(slog *l)
{
    if (!l->on)
        return;
    if (l->ep)                  /* (stopped before it settled: what it was at the last block) */
        sl_settle(l, l->ep_tail);
    pl_set(l->p, PL_END, l->now_ms ? l->now_ms : 1u);
    sl_push(l, SL_STOP, l->now_ms, l->now_pos, l->no, 0, 0, 0, 0);
    l->on = 0;
}

/* A block begins: `us` now (since the plugin loaded), its length, whether the song started or stopped in it, the
 * song's position (quarter notes x 100), and how far that lies past where the last block ended (us; 0 if unknown). */
static inline void sl_block(slog *l, double us, int frames, double sr, int start, int stop, int32_t pos, double jump_us)
{
    const double len = sr > 0.0 ? (double)frames * 1e6 / sr : 0.0;
    l->now_ms = (uint32_t)(us / 1000.0);
    l->now = us;
    if (start) {
        sl_end(l);
        l->now_pos = pos;
        l->on = l->first = 1;
        l->no++;
        l->p = l->play[(uint32_t)(l->no - 1) % SL_PLAYS];
        for (int i = 0; i < PL_COUNT; i++)
            pl_set(l->p, i, 0);
        pl_set(l->p, PL_NO, l->no);
        pl_set(l->p, PL_AT, l->now_ms);
        l->t0 = l->prev = l->win_t = us;
        l->run = l->base = l->raised = l->win_min = l->own_last = 0.0;
        l->blk = len;
        l->win_gap[0] = l->win_gap[1] = 0.0;
        l->own_ev = 0;
        l->ep = 0;
        sl_push(l, SL_START, l->now_ms, pos, l->no, 0, 0, 0, 0);
    }
    if (!l->on)
        return;
    l->now_pos = pos;
    int32_t *p = l->p;
    const double lag = us - (l->t0 + l->run), gap = us - l->prev;
    l->prev = us;
    l->run += len;
    if (len > l->blk)
        l->blk = len;
    pl_set(p, PL_BLOCK, l->blk);
    if (!l->first && !pl_get(p, PL_FAST)) {
        if (gap > pl_get(p, PL_GAP_US)) {
            pl_set(p, PL_GAP_US, gap);
            pl_set(p, PL_GAP_AT, l->now_ms);
            pl_set(p, PL_GAP_POS, pos);
        }
        if (gap > l->win_gap[0]) {
            l->win_gap[0] = gap;
            l->win_at[0] = l->now_ms;
            l->win_pos[0] = pos;
        }
        if (lag < l->base) {
            /* (earlier than any so far; after a loss, and by more than its jitter: so much of it wasn't one) */
            const double back = l->base - lag < l->raised ? l->base - lag : l->raised;
            if (back >= SL_STEP_US) {
                pl_add(p, PL_LOST_US, -back);
                l->raised -= back;
            }
            l->base = lag;
        }
        const double late = lag - l->base, most = l->blk + SL_ROOM_US;
        if (!l->ep && late > most) {
            l->ep = 1;
            l->ep_t = us;
            l->ep_at = l->now_ms;
            l->ep_pos = pos;
            l->ep_gap = l->ep_late = l->ep_jump = 0.0;
            l->ep_tail = late;
            l->ep_notes = 0;
            l->ep_own = l->own_last;
        }
        if (l->ep) {
            if (gap > l->ep_gap) l->ep_gap = gap;
            if (late > l->ep_late) l->ep_late = late;
            if (jump_us > 0.0 && jump_us < 60e6) l->ep_jump += jump_us;
            /* (what is left of it: the least late block since the first 200 ms, when it would have caught up) */
            if (us - l->ep_t < SL_SETTLE_US / 3.0 || late < l->ep_tail) l->ep_tail = late;
            if (late <= most * 0.5)
                sl_settle(l, 0.0);
            else if (us - l->ep_t > SL_SETTLE_US)
                sl_settle(l, l->ep_tail);
            l->win_t = us;                      /* (the running second starts again after it) */
            l->win_min = 1e12;
            l->win_gap[0] = l->win_gap[1] = 0.0;
        } else {
            if (lag < l->win_min)
                l->win_min = lag;
            if (us - l->win_t > 1e6) {
                /* the sound card's clock drifts from this one: the base follows it, a second at a time. A bigger step
                 * is a small loss, somewhere in this second or the one before */
                const double step = l->win_min - l->base;
                const int w = l->win_gap[1] > l->win_gap[0];
                if (step >= SL_STEP_US) {
                    l->ep_at = l->win_at[w];
                    l->ep_pos = l->win_pos[w];
                    l->ep_gap = l->win_gap[w];
                    l->ep_jump = 0.0;
                    l->ep_notes = 0;
                    l->ep_own = 0.0;
                    sl_settle(l, step);
                } else {
                    l->base = l->win_min;
                }
                l->win_gap[1] = l->win_gap[0];
                l->win_at[1] = l->win_at[0];
                l->win_pos[1] = l->win_pos[0];
                l->win_gap[0] = 0.0;
                l->win_t = us;
                l->win_min = 1e12;
            }
        }
        if (lag < -200000.0 && l->run > 1.5 * (us - l->t0)) {
            pl_set(p, PL_FAST, 1);
            l->ep = 0;
        }
    }
    l->first = 0;
    if (stop)
        sl_end(l);
}

/* The block is done: when, the note-ons sent in it, and the output's refused messages so far. */
static inline void sl_done(slog *l, double us, int note_ons, unsigned long refused)
{
    const double own = us - l->now;
    if (!l->on)
        return;
    int32_t *p = l->p;
    if (pl_get(p, PL_NOTES) == 0 && pl_get(p, PL_OWN_US) == 0)
        l->fail0 = refused;
    l->own_last = own;
    pl_add(p, PL_NOTES, note_ons);
    pl_set(p, PL_FAIL, (double)(refused - l->fail0));
    if (own > pl_get(p, PL_OWN_US)) {
        pl_set(p, PL_OWN_US, own);
        pl_set(p, PL_OWN_AT, l->now_ms);
        pl_set(p, PL_OWN_POS, l->now_pos);
    }
    if (l->ep) {
        l->ep_notes += note_ons;
        if (own > l->ep_own) l->ep_own = own;
    }
    if (own > l->blk * 0.5 && !pl_get(p, PL_FAST) && (!l->own_ev || l->now_ms - l->own_ev > 250u)) {
        l->own_ev = l->now_ms ? l->now_ms : 1u;
        sl_push(l, SL_OWN, l->now_ms, l->now_pos, l->blk, 0, 0, note_ons, own);
    }
}

/* ---- any thread ---- */

static inline void sl_change(slog *l, uint32_t at, int32_t pos, int par, int aux, int from, int to)
{
    const uint32_t k = __atomic_fetch_add(&l->chg_head, 1u, __ATOMIC_ACQ_REL);
    sl_chg *c = &l->chg[k & (SL_CHG - 1)];
    __atomic_store_n(&c->seq, 0u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&c->at, at, __ATOMIC_RELAXED);
    __atomic_store_n(&c->pos, pos, __ATOMIC_RELAXED);
    __atomic_store_n(&c->par, par, __ATOMIC_RELAXED);
    __atomic_store_n(&c->aux, aux, __ATOMIC_RELAXED);
    __atomic_store_n(&c->from, from, __ATOMIC_RELAXED);
    __atomic_store_n(&c->to, to, __ATOMIC_RELAXED);
    __atomic_store_n(&c->seq, k + 1u, __ATOMIC_RELEASE);
}

/* ---- worker ---- */

#define SV_EVS 96
#define SV_RUNS 64
#define SV_TOLD 48

typedef struct {                /* a parameter turned: its changes with less than a second between them */
    uint32_t at, end;
    int32_t pos;
    int par, aux, from, to, n;
} sv_run;

typedef struct {                /* what GEN-1 told the MPC: values it moved itself, and "my page changed" */
    uint32_t at;
    int32_t pos;
    int n, par[3], val[3];      /* how many values, the first three */
    int32_t auto_us;            /* how long those calls took */
    int upd;                    /* audioMasterUpdateDisplay: 1 sent, 2 left out (the stutter test build) */
    int32_t upd_us;
} sv_told;

typedef struct {
    sl_ev ev[SV_EVS];           /* the newest of each; [n % size] is the next to be written */
    uint8_t ev_wr[SV_EVS];      /* the report was being written then */
    uint32_t ev_n;
    sv_run run[SV_RUNS];
    uint32_t run_n;
    sv_told told[SV_TOLD];
    uint32_t told_n;
    uint32_t chg_tail, chg_lost;
    uint32_t wr0[2], wr1[2];    /* when the report was last written, and the time before (ms) */
    int32_t wr_ms, wr_n;        /* the longest it took, how often */
} sl_view;

static inline int sl_is_gap(const sl_ev *e) { return e->kind == SL_LATE || e->kind == SL_LOST || e->kind == SL_SKIP; }

/* Both rings into the lists. */
static inline void sl_drain(slog *l, sl_view *v)
{
    uint32_t t = l->tail;
    const uint32_t h = __atomic_load_n(&l->head, __ATOMIC_ACQUIRE);
    for (; t != h; t++) {
        const sl_ev *e = &l->ev[t & (SL_RING - 1)];
        const uint32_t from = e->at - (uint32_t)(e->gap / 1000);
        const uint32_t k = v->ev_n++ % SV_EVS;
        v->ev[k] = *e;
        v->ev_wr[k] = 0;
        for (int w = 0; w < 2 && sl_is_gap(e); w++)
            if (v->wr1[w] && from <= v->wr1[w] && e->at >= v->wr0[w])
                v->ev_wr[k] = 1;
    }
    __atomic_store_n(&l->tail, t, __ATOMIC_RELEASE);

    const uint32_t ch = __atomic_load_n(&l->chg_head, __ATOMIC_ACQUIRE);
    if (ch - v->chg_tail > SL_CHG) {
        v->chg_lost += ch - v->chg_tail - SL_CHG;
        v->chg_tail = ch - SL_CHG;
    }
    for (; v->chg_tail != ch; v->chg_tail++) {
        sl_chg *c = &l->chg[v->chg_tail & (SL_CHG - 1)];
        const uint32_t q = __atomic_load_n(&c->seq, __ATOMIC_ACQUIRE);
        if (q != v->chg_tail + 1u) {
            if (q == 0u || (int32_t)(q - (v->chg_tail + 1u)) < 0)
                break;                          /* (being written: next time) */
            v->chg_lost++;                      /* (written over meanwhile) */
            continue;
        }
        const uint32_t at = __atomic_load_n(&c->at, __ATOMIC_RELAXED);
        const int32_t pos = __atomic_load_n(&c->pos, __ATOMIC_RELAXED), par = __atomic_load_n(&c->par, __ATOMIC_RELAXED),
                      aux = __atomic_load_n(&c->aux, __ATOMIC_RELAXED), from = __atomic_load_n(&c->from, __ATOMIC_RELAXED),
                      to = __atomic_load_n(&c->to, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&c->seq, __ATOMIC_RELAXED) != q) {
            v->chg_lost++;
            continue;
        }
        sv_run *r = NULL;                       /* (two knobs at once: the run may not be the newest one) */
        for (uint32_t i = 1; i <= 8 && i <= v->run_n && !r; i++) {
            sv_run *o = &v->run[(v->run_n - i) % SV_RUNS];
            if (o->par == par && o->aux == aux)
                r = o;
        }
        if (r && at - r->end < 1000u) {
            r->end = at;
            r->to = to;
            r->n++;
        } else {
            v->run[v->run_n++ % SV_RUNS] = (sv_run){ at, at, pos, par, aux, from, to, 1 };
        }
    }
}

static inline void sl_wrote(sl_view *v, uint32_t t0, uint32_t t1)
{
    v->wr0[1] = v->wr0[0];
    v->wr1[1] = v->wr1[0];
    v->wr0[0] = t0;
    v->wr1[0] = t1 ? t1 : 1u;
    v->wr_n++;
    if ((int32_t)(t1 - t0) > v->wr_ms)
        v->wr_ms = (int32_t)(t1 - t0);
}

/* What was going on in the second before each gap still in the list: the parameters that were turned (the most often
 * found first, then the closest to a gap; at most `max`), the page refreshes, the report's writing. Returns how many parameters. */
typedef struct { int par, aux, n; uint32_t last, off; } sv_near;    /* (last: the gap counted last, once each; off: how
                                                                    * long before a gap at the least, ms) */
static inline int sl_near(const sl_view *v, sv_near *out, int max, int *gaps, int *refresh, int *writing)
{
    int n = 0;
    *gaps = *refresh = *writing = 0;
    const uint32_t en = v->ev_n < SV_EVS ? v->ev_n : SV_EVS, rn = v->run_n < SV_RUNS ? v->run_n : SV_RUNS,
                   tn = v->told_n < SV_TOLD ? v->told_n : SV_TOLD;
    for (uint32_t i = 0; i < en; i++) {
        const sl_ev *e = &v->ev[i];
        if (!sl_is_gap(e))
            continue;
        (*gaps)++;
        *writing += v->ev_wr[i];
        int seen = 0;
        for (uint32_t k = 0; k < tn && !seen; k++)
            seen = v->told[k].upd == 1 && v->told[k].at <= e->at && e->at - v->told[k].at <= 1000u;
        *refresh += seen;
        for (uint32_t k = 0; k < rn; k++) {
            const sv_run *r = &v->run[k];
            if (r->at > e->at || (r->end < e->at && e->at - r->end > 1000u))
                continue;
            int j = 0;
            while (j < n && (out[j].par != r->par || out[j].aux != r->aux))
                j++;
            if (j == n && n < max)
                out[n++] = (sv_near){ r->par, r->aux, 0, 0, UINT32_MAX };
            if (j == n)
                continue;
            const uint32_t off = r->end < e->at ? e->at - r->end : 0u;
            if (off < out[j].off)
                out[j].off = off;
            if (out[j].last != i + 1u) {
                out[j].n++;
                out[j].last = i + 1u;
            }
        }
    }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && (out[j].n > out[j - 1].n || (out[j].n == out[j - 1].n && out[j].off < out[j - 1].off)); j--) {
            const sv_near x = out[j];
            out[j] = out[j - 1];
            out[j - 1] = x;
        }
    return n;
}

/* What a play was. */
enum { SV_NONE, SV_FAST, SV_STALL, SV_SKIP, SV_LATE, SV_CLEAN };
static inline int sl_verdict(const int32_t *p)
{
    if (!pl_get(p, PL_NO))
        return SV_NONE;
    if (pl_get(p, PL_FAST))
        return SV_FAST;
    if (pl_get(p, PL_LOST_N) && pl_get(p, PL_LOST_US) >= (int32_t)SL_STEP_US)
        return SV_STALL;
    if (pl_get(p, PL_SKIP_N))
        return SV_SKIP;
    if (pl_get(p, PL_LATE_NOTES))
        return SV_LATE;
    return SV_CLEAN;
}

#endif
