/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test for the MPC plugin's transport spans and test pattern (xport.c, testpat.c), after Open MPC's
 * timing tests (docs/MIDI_TIMING.md, "Test it"): steps in the block they belong to, exact counts through loops
 * with the MPC's measured jitter, no doubles on an unreported wrap or a tempo change, a start mid-bar, notes held
 * across a wrap, nothing left hanging. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../testpat.h"
#include "../xport.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define SR 44100.0
#define MAXEV 128

typedef struct {
    xp_state xp;
    tp_state tp;
    tp_cfg cfg;
    unsigned long dropped;
    long ons[4], offs[4];
    long kicks;
    int on_now[5][16][128];     /* port, channel, note: sounding at the receiver */
    int doubled_on, stray_off, bad_frame, bad_order;
    tp_ev last[MAXEV];
    int nlast;
} Rig;

static void rig_init(Rig *r, int four_ports, int only)
{
    memset(r, 0, sizeof *r);
    xp_reset(&r->xp);
    tp_reset(&r->tp);
    r->cfg.chan[0] = 3; r->cfg.chan[1] = 11; r->cfg.chan[2] = 2; r->cfg.chan[3] = 12;
    r->cfg.four_ports = four_ports;
    r->cfg.only = only;
}

/* One block; returns the span count. */
static int block(Rig *r, int playing, double ppq, double tempo, int frames, int loop, double cs, double ce)
{
    xp_time t = { playing, 1, 1, loop, ppq, tempo, cs, ce };
    xp_span sp[2];
    int flags;
    int nsp = xp_block(&r->xp, &t, frames, SR, sp, &flags);
    tp_ev ev[MAXEV];
    int n = tp_block(&r->tp, &r->cfg, sp, nsp, flags, tempo / (60.0 * SR), frames, ev, MAXEV, &r->dropped);
    int prev = 0;
    for (int i = 0; i < n; i++) {
        tp_ev *v = &ev[i];
        if (v->frame < 0 || v->frame >= frames) r->bad_frame++;
        if (v->frame < prev) r->bad_order++;
        prev = v->frame;
        int ch = v->st & 15;
        int *on = &r->on_now[v->port][ch][v->note];
        if ((v->st & 0xF0) == 0x90) {
            if (*on) r->doubled_on++;
            *on = 1;
            r->ons[v->part]++;
            if (v->part == 0 && v->note == 36) r->kicks++;
        } else {
            if (!*on) r->stray_off++;
            *on = 0;
            r->offs[v->part]++;
        }
    }
    memcpy(r->last, ev, sizeof(tp_ev) * (size_t)n);
    r->nlast = n;
    return nsp;
}

static int sounding(const Rig *r)
{
    int c = 0;
    for (int p = 0; p < 5; p++)
        for (int ch = 0; ch < 16; ch++)
            for (int n = 0; n < 128; n++)
                c += r->on_now[p][ch][n];
    return c;
}

static void clean(const Rig *r, const char *what)
{
    CHECK(!r->doubled_on && !r->stray_off, "%s: doubled %d stray %d", what, r->doubled_on, r->stray_off);
    CHECK(!r->bad_frame && !r->bad_order, "%s: frames %d order %d", what, r->bad_frame, r->bad_order);
    CHECK(!r->dropped, "%s: dropped %lu", what, r->dropped);
}

/* MPC's measured jitter on ppqPos: -0.0009 .. +0.0002 quarter notes (deterministic stand-in). */
static double jitter(unsigned *seed)
{
    *seed = *seed * 1103515245u + 12345u;
    return -0.0009 + 0.0011 * (double)((*seed >> 8) & 0xFFFF) / 65535.0;
}

/* 1. Straight play from 0: counts per bar, every step in the block that covers it, all off at stop. */
static void test_straight(void)
{
    Rig r;
    rig_init(&r, 0, 0);
    const double tempo = 120.0, blk = 128 * tempo / (60.0 * SR);
    double ppq = 0.0;
    const int bars = 64;
    long fired_late = 0;
    while (ppq < bars * 4.0 - 1e-9) {
        block(&r, 1, ppq, tempo, 128, 0, 0, 0);
        /* everything before ppq + blk has been sent, nothing at or after it */
        long due = 0;
        for (long k = 0; (double)k / 4.0 < ppq + blk; k++)
            if (k % 4 == 0) due++;
        if (r.kicks != due) fired_late++;
        ppq += blk;
    }
    CHECK(fired_late == 0, "straight: %ld blocks where the kicks sent differ from the kicks due", fired_late);
    /* ppq stopped at the first block at or past 256: its look-ahead may hold bar 65's first step */
    CHECK(r.ons[0] >= bars * 8 && r.ons[0] <= bars * 8 + 1, "straight: A %ld", r.ons[0]);
    CHECK(r.ons[1] >= bars * 8 && r.ons[1] <= bars * 8 + 1, "straight: B %ld", r.ons[1]);
    CHECK(r.ons[2] == bars * 2, "straight: C %ld", r.ons[2]);
    CHECK(r.ons[3] >= bars && r.ons[3] <= bars + 1, "straight: D %ld", r.ons[3]);
    block(&r, 0, ppq, tempo, 128, 0, 0, 0);
    CHECK(sounding(&r) == 0, "straight: %d notes left after stop", sounding(&r));
    for (int p = 0; p < 4; p++)
        CHECK(r.ons[p] == r.offs[p], "straight: part %d ons %ld offs %ld", p, r.ons[p], r.offs[p]);
    clean(&r, "straight");
}

/* 2. A reported 4-bar loop, a block size that doesn't divide it, the MPC's jitter, 50 loops: exactly 16 kicks per
 * loop, D alternates 60 / 67 by bar, nothing doubled. Also a loop length that is not whole bars (14 beats). */
static void test_loop(double len, const char *what)
{
    Rig r;
    rig_init(&r, 0, 0);
    const double tempo = 126.0, blk = 128 * tempo / (60.0 * SR);
    unsigned seed = 7;
    double pos = 0.0; /* true position */
    int loops = 0;
    long d60 = 0, d67 = 0;
    while (loops < 50) {
        block(&r, 1, pos + (pos > 0.0 ? jitter(&seed) : 0.0), tempo, 128, 1, 0.0, len);
        for (int i = 0; i < r.nlast; i++)
            if (r.last[i].part == 3 && (r.last[i].st & 0xF0) == 0x90) {
                if (r.last[i].note == 60) d60++;
                else d67++;
            }
        pos += blk;
        if (pos >= len) { pos -= len; loops++; }
    }
    long expect = (long)(50 * (len / 1.0)); /* a kick on every beat: len per loop */
    CHECK(r.kicks >= expect && r.kicks <= expect + 1, "%s: kicks %ld, expected %ld", what, r.kicks, expect);
    if (len == 16.0)
        CHECK(d60 >= 100 && d60 <= 101 && d67 == 100, "%s: D 60 x%ld, 67 x%ld", what, d60, d67);
    block(&r, 0, pos, tempo, 128, 1, 0.0, len);
    CHECK(sounding(&r) == 0, "%s: %d left after stop", what, sounding(&r));
    clean(&r, what);
}

/* 3. The host loops without saying so: no step twice, no step lost after the first loop. */
static void test_unreported_wrap(void)
{
    Rig r;
    rig_init(&r, 0, 0);
    const double tempo = 98.0, blk = 128 * tempo / (60.0 * SR), len = 8.0;
    double pos = 0.0;
    int loops = 0;
    while (loops < 30) {
        block(&r, 1, pos, tempo, 128, 0, 0, 0);
        pos += blk;
        if (pos >= len) { pos -= len; loops++; }
    }
    CHECK(r.kicks >= 30 * 8 && r.kicks <= 30 * 8 + 1, "unreported wrap: kicks %ld, expected %d", r.kicks, 30 * 8);
    clean(&r, "unreported wrap");
}

/* 4. Tempo changes: the position steps back a little and lurches ahead; every beat's kick plays exactly once. */
static void test_tempo(void)
{
    Rig r;
    rig_init(&r, 0, 1); /* part A alone */
    double tempo = 120.0, pos = 0.0;
    for (int b = 0; b < 20000 && pos < 900.0; b++) {
        if (b % 37 == 36) pos -= 0.12;
        if (b % 53 == 52) pos += 0.4;
        if (b % 400 == 399) tempo = tempo > 150.0 ? 90.0 : tempo + 17.0;
        block(&r, 1, pos, tempo, 128, 0, 0, 0);
        pos += 128 * tempo / (60.0 * SR);
    }
    long beats = (long)(r.xp.sent_to - 1e-9) + 1; /* beats 0 .. floor(sent_to) */
    CHECK(r.kicks == beats, "tempo: kicks %ld for %ld beats", r.kicks, beats);
    clean(&r, "tempo");
}

/* 5. Start mid-bar at 3.3: the first step played is the 16th at 3.5 (k = 14), an "and" (hat). */
static void test_start_mid(void)
{
    Rig r;
    rig_init(&r, 0, 1);
    block(&r, 1, 3.3, 120.0, 128, 0, 0, 0);
    const double blk = 128 * 120.0 / (60.0 * SR);
    double ppq = 3.3 + blk;
    while (r.nlast == 0 && ppq < 5.0) {
        block(&r, 1, ppq, 120.0, 128, 0, 0, 0);
        ppq += blk;
    }
    CHECK(r.nlast > 0 && r.last[0].note == 43, "start mid-bar: first note %d", r.nlast ? r.last[0].note : -1);
    CHECK(r.kicks == 0, "start mid-bar: kick before 4.0");
    while (r.kicks == 0 && ppq < 5.0) {
        block(&r, 1, ppq, 120.0, 128, 0, 0, 0);
        ppq += blk;
    }
    CHECK(r.kicks == 1 && ppq - blk <= 4.0 + 1e-9 && ppq >= 4.0 - blk, "start mid-bar: kick at 4.0 (block %.4f)", ppq - blk);
    clean(&r, "start mid-bar");
}

/* 6. D's 3-beat note started at 12 in a 14-beat loop ends 3 beats later on the note clock: at song position 1.0
 * after the wrap, not never. */
static void test_hold_across_wrap(void)
{
    Rig r;
    rig_init(&r, 0, 4); /* part D alone */
    const double tempo = 120.0, blk = 128 * tempo / (60.0 * SR), len = 14.0;
    double pos = 11.5, off_at = -1.0;
    int wrapped = 0, on_seen = 0;
    for (int b = 0; b < 2000 && off_at < 0.0; b++) {
        block(&r, 1, pos, tempo, 128, 1, 0.0, len);
        for (int i = 0; i < r.nlast; i++) {
            if ((r.last[i].st & 0xF0) == 0x90) on_seen++;
            else if (on_seen && wrapped) off_at = pos + r.last[i].frame * blk / 128.0;
        }
        pos += blk;
        if (pos >= len) { pos -= len; wrapped = 1; }
    }
    CHECK(off_at > 0.97 && off_at < 1.03, "hold across wrap: off at %.4f, expected 1.0", off_at);
    clean(&r, "hold across wrap");
}

/* 7. Routing: four ports put each part on its own port, on the channels set; a locate cuts held notes. */
static void test_routing(void)
{
    Rig r;
    rig_init(&r, 1, 0);
    const double blk = 128 * 120.0 / (60.0 * SR);
    double ppq = 0.0;
    int bad = 0;
    for (int b = 0; b < 400; b++) {
        block(&r, 1, ppq, 120.0, 128, 0, 0, 0);
        for (int i = 0; i < r.nlast; i++) {
            const tp_ev *v = &r.last[i];
            if (v->port != v->part + 1 || (v->st & 15) != r.cfg.chan[v->part]) bad++;
        }
        ppq += blk;
    }
    CHECK(bad == 0, "routing: %d events on the wrong port or channel", bad);
    /* locate to 40.25 while D is held: everything cut at frame 0 first */
    block(&r, 1, 40.25, 120.0, 128, 0, 0, 0);
    CHECK(r.nlast > 0 && (r.last[0].st & 0xF0) == 0x80 && r.last[0].frame == 0, "routing: locate cuts first");
    block(&r, 0, 40.3, 120.0, 128, 0, 0, 0);
    CHECK(sounding(&r) == 0, "routing: %d left after stop", sounding(&r));
    clean(&r, "routing");
}

/* 8. Block sizes the MPC allows (32..512) and stop / start again: same counts. */
static void test_block_sizes(void)
{
    static const int sizes[] = { 32, 64, 96, 128, 192, 256, 512 };
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        Rig r;
        rig_init(&r, 0, 0);
        const int fr = sizes[i];
        const double blk = fr * 133.0 / (60.0 * SR);
        double ppq = 0.0;
        while (ppq < 32.0 - 1e-9) {
            block(&r, 1, ppq, 133.0, fr, 0, 0, 0);
            ppq += blk;
        }
        block(&r, 0, ppq, 133.0, fr, 0, 0, 0);
        CHECK(r.kicks >= 32 && r.kicks <= 33, "block %d: kicks %ld", fr, r.kicks);
        CHECK(r.ons[2] == 16, "block %d: C %ld", fr, r.ons[2]);
        CHECK(sounding(&r) == 0, "block %d: %d left", fr, sounding(&r));
        /* start again from 0 */
        block(&r, 1, 0.0, 133.0, fr, 0, 0, 0);
        CHECK(r.nlast > 0 && r.last[0].frame == 0, "block %d: restart plays the downbeat", fr);
        clean(&r, "block sizes");
    }
}

int main(void)
{
    test_straight();
    test_loop(16.0, "loop 16");
    test_loop(14.0, "loop 14");
    test_unreported_wrap();
    test_tempo();
    test_start_mid();
    test_hold_across_wrap();
    test_routing();
    test_block_sizes();
    if (fails) {
        printf("mpc xport_test: %d failures\n", fails);
        return 1;
    }
    printf("mpc xport_test: all passed\n");
    return 0;
}
