/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test for the MPC plugin's GEN-1 bridge (bridge.c, 10.4): the engine played through the plugin's transport
 * spans in blocks of every size the MPC allows gives the same messages at the same song times as one render of the
 * whole stretch; Stop leaves no note sounding; a loop back to the top plays the top's first bar again. */
#include <stdio.h>
#include <string.h>

#include "../bridge.h"
#include "gen1_engine.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define SR 44100.0
#define MAXM 20000

typedef struct { long sub; unsigned char st, d1, d2; } msg_t;
static msg_t got[MAXM], ref[MAXM];

static void setup(void)
{
    br_reinit();
    br_set(F_STYLE, 3, 0);
    br_set(F_SEED, 1234, 0);
    br_set(F_TEMPO, 120, 0);
    static const int on[] = { GP_DRUMS, GP_BASS, GP_CHORD, GP_LEAD };
    for (unsigned i = 0; i < sizeof on / sizeof *on; i++)
        br_set(F_PART(on[i], PF_ON), 1, 0);
}

/* Through the plugin's path: blocks of varied sizes from song position 0 for `quarters`, then a stop block. */
static int via_blocks(double quarters, int loop_q, msg_t *m)
{
    static const int sizes[] = { 128, 32, 512, 96, 256, 64, 192 };
    xp_state xp;
    xp_reset(&xp);
    long samples = 0;
    double pos = 0.0, played = 0.0;
    int n = 0, b = 0;
    const double tempo = 120.0, nsq = 60e9 / tempo;
    tp_ev ev[1024];
    unsigned long dropped = 0;
    for (int stop = 0; stop < 2; stop++) {
        for (;;) {
            int fr = sizes[b++ % 7];
            if (!stop && played >= quarters)
                break;
            xp_time t = { !stop, 1, 1, loop_q > 0, pos, tempo, 0.0, (double)loop_q };
            xp_span sp[2];
            int flags;
            int nsp = xp_block(&xp, &t, fr, SR, sp, &flags);
            int64_t block_ns = (int64_t)((double)samples * 1e9 / SR);
            int k = br_block(sp, nsp, flags, tempo, SR, block_ns, 0, ev, 1024, &dropped);
            for (int i = 0; i < k && n < MAXM; i++) {
                double tns = (double)block_ns + ev[i].frame * 1e9 / SR;
                /* song subtick: within a loop, count the time played, not the position */
                m[n].sub = (long)(tns / (nsq / 96.0) + 0.5);
                m[n].st = ev[i].st; m[n].d1 = ev[i].note; m[n].d2 = ev[i].vel;
                n++;
            }
            samples += fr;
            pos += fr * tempo / (60.0 * SR);
            played += fr * tempo / (60.0 * SR);
            if (loop_q > 0 && pos >= loop_q)
                pos -= loop_q;
            if (stop)
                break;
        }
    }
    CHECK(dropped == 0, "dropped %lu", dropped);
    return n;
}

static msg_t *ref_out;
static int ref_n;
static void ref_sink(void *ud, int64_t when, const uint8_t *msg, int len)
{
    (void)ud;
    if (len < 2 || msg[0] >= 0xF0 || ref_n >= MAXM)
        return;
    ref_out[ref_n].sub = (long)((double)when / (60e9 / 120.0 / 96.0) + 0.5);
    ref_out[ref_n].st = msg[0]; ref_out[ref_n].d1 = msg[1]; ref_out[ref_n].d2 = len > 2 ? msg[2] : 0;
    ref_n++;
}

static int sounding_after(const msg_t *m, int n)
{
    static int on[16][128];
    memset(on, 0, sizeof on);
    for (int i = 0; i < n; i++) {
        int ch = m[i].st & 15, kind = m[i].st & 0xF0;
        if (kind == 0x90 && m[i].d2) on[ch][m[i].d1]++;
        else if (kind == 0x80 || (kind == 0x90 && !m[i].d2)) on[ch][m[i].d1] = 0;
    }
    int c = 0;
    for (int ch = 0; ch < 16; ch++)
        for (int k = 0; k < 128; k++)
            c += on[ch][k] > 0;
    return c;
}

int main(void)
{
    br_open();
    /* 1. 8 bars through the plugin's blocks against one render */
    setup();
    int n = via_blocks(32.0, 0, got);
    eng_init(ref_sink, 0);
    eng_set(F_CLOCK, CLK_INT, 0);
    eng_set(F_STYLE, 3, 0); eng_set(F_SEED, 1234, 0); eng_set(F_TEMPO, 120, 0);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, 0); eng_set(F_PART(GP_BASS, PF_ON), 1, 0);
    eng_set(F_PART(GP_CHORD, PF_ON), 1, 0); eng_set(F_PART(GP_LEAD, PF_ON), 1, 0);
    ref_out = ref;
    ref_n = 0;
    const long subs = 32 * 96;
    eng_render(1, 0u, (uint32_t)subs, 0, (int64_t)(60e9 / 120.0 / 96.0 + 0.5));
    int notes = 0, same = 1, cmp = 0;
    for (int i = 0; i < ref_n && i < n; i++) {
        if (ref[i].sub >= subs - 1)
            break;
        cmp++;
        if ((ref[i].st & 0xF0) == 0x90) notes++;
        if (ref[i].sub != got[i].sub || ref[i].st != got[i].st || ref[i].d1 != got[i].d1 || ref[i].d2 != got[i].d2) {
            if (same)
                printf("first difference at %d: ref %ld %02x %d %d, got %ld %02x %d %d\n", i, ref[i].sub, ref[i].st,
                       ref[i].d1, ref[i].d2, got[i].sub, got[i].st, got[i].d1, got[i].d2);
            same = 0;
        }
    }
    CHECK(same && notes > 100, "blocks vs one render: %d messages compared, %d note-ons, same %d", cmp, notes, same);
    CHECK(sounding_after(got, n) == 0, "%d notes left sounding after Stop", sounding_after(got, n));

    /* 2. a 4-bar loop: the first bar after the wrap plays the top's first bar again */
    br_reinit();
    setup();
    int m = via_blocks(16.0 * 2 + 4.0, 16, got);    /* two loops and a bar */
    long wrap = 16 * 96 * 2;                          /* in time played: the start of the third time round */
    int a = 0, z = 0, ok = 1;
    int first[2000][3], nf = 0;
    for (int i = 0; i < m && nf < 2000; i++)
        if (got[i].sub < 96 * 4 && (got[i].st & 0xF0) == 0x90 && got[i].d2) {
            first[nf][0] = (int)got[i].sub; first[nf][1] = got[i].st; first[nf][2] = got[i].d1; nf++;
        }
    for (int i = 0; i < m; i++) {
        if (got[i].sub < wrap || got[i].sub >= wrap + 96 * 4 || (got[i].st & 0xF0) != 0x90 || !got[i].d2)
            continue;
        if (a >= nf || first[a][0] != got[i].sub - wrap || first[a][1] != got[i].st || first[a][2] != got[i].d1)
            ok = 0;
        a++;
    }
    z = nf;
    CHECK(ok && a == z && z > 10, "loop: the bar after the wrap (%d note-ons) against the first bar (%d)", a, z);
    CHECK(sounding_after(got, m) == 0, "loop: %d notes left sounding after Stop", sounding_after(got, m));

    if (fails) {
        printf("mpc bridge_test: %d failures\n", fails);
        return 1;
    }
    printf("mpc bridge_test: all passed (%d messages compared)\n", cmp);
    return 0;
}
