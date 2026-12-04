/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test for the MPC plugin's small pieces: the output delay ring, the CV helpers (ramp, message bytes, the
 * /proc byte counter) and the 16ths timing pattern. */
#include <stdio.h>
#include <string.h>

#include <alsa/asoundlib.h>

#include "../cv.h"
#include "../out.h"
#include "../ring.h"
#include "../testpat.h"
#include "../xport.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_ring(void)
{
    static ring_t r;
    ring_reset(&r);
    tp_ev e = { 0, 0, 0, 0x90, 36, 100 };
    /* across the sample counter's wrap */
    uint32_t base = 0xFFFFFF00u;
    for (int i = 0; i < 10; i++) {
        e.note = (unsigned char)(36 + i);
        CHECK(ring_push(&r, &e, base + (uint32_t)(i * 64)), "push %d", i);
    }
    int got = 0;
    const tp_ev *v;
    while ((v = ring_pop_due(&r, base + 128)) != NULL)
        got++;
    CHECK(got == 2, "due before +128: %d", got); /* +0 and +64 */
    while ((v = ring_pop_due(&r, base + 512)) != NULL) {
        CHECK(v->note == 36 + 2 + (got - 2), "order");
        got++;
    }
    CHECK(got == 8 && ring_count(&r) == 2, "due before +512: %d, left %u", got, ring_count(&r));
    while (ring_pop_any(&r))
        got++;
    CHECK(got == 10 && ring_count(&r) == 0, "all: %d", got);
    for (int i = 0; i < RING_SIZE; i++)
        ring_push(&r, &e, 0);
    CHECK(!ring_push(&r, &e, 0), "full ring refuses");
}

static void test_cv(void)
{
    CHECK(cv_ramp(0.0, 4.0, 1.0) == 0, "ramp starts at 0 V");
    CHECK(cv_ramp(2.0, 4.0, 1.0) == 16383, "ramp top at half the time: %u", cv_ramp(2.0, 4.0, 1.0));
    CHECK(cv_ramp(4.0, 4.0, 1.0) == 0, "ramp back to 0 V: %u", cv_ramp(4.0, 4.0, 1.0));
    CHECK(cv_ramp(1.0, 4.0, 0.5) == 4096, "half level, quarter time: %u", cv_ramp(1.0, 4.0, 0.5));
    CHECK(cv_ramp(6.0, 4.0, 0.5) == 8192, "second time round: %u", cv_ramp(6.0, 4.0, 0.5));
    unsigned char m[6];
    cv_msg(0, 16383, m);
    CHECK(!memcmp(m, "\xBF\x00\x7F\xBF\x01\x7F", 6), "slot 0 full scale = BF 00 7F BF 01 7F");
    cv_msg(0, 0x66 << 7 | 0x32, m);
    CHECK(!memcmp(m, "\xBF\x00\x66\xBF\x01\x32", 6), "Open MPC's 80 %% example");
    cv_msg(3, 1, m);
    CHECK(m[1] == 6 && m[4] == 7 && m[2] == 0 && m[5] == 1, "slot 3 on CC 6 / 7");

    /* /proc/asound/cardN/midiD as the kernel writes it */
    const char *proc =
        "MPC LIVE III\n\n"
        "Output 0\n  Tx bytes     : 12\n  Owner PID    : 400\n  Mode         : native\n  Buffer size  : 4096\n  Avail        : 4096\n"
        "Output 1\n  Tx bytes     : 642678\n  Owner PID    : 400\n  Mode         : native\n  Buffer size  : 4096\n  Avail        : 4090\n"
        "Output 2\n  Tx bytes     : 0\n"
        "Input 0\n  Rx bytes     : 5\n"
        "Input 1\n  Rx bytes     : 174912\n";
    unsigned long tx = 0;
    char mode[24];
    CHECK(cv_parse_proc(proc, 1, &tx, mode, sizeof mode) && tx == 642678 && !strcmp(mode, "native"),
          "Output 1: %lu '%s'", tx, mode);
    CHECK(cv_parse_proc(proc, 2, &tx, mode, sizeof mode) && tx == 0 && mode[0] == 0, "Output 2 (not open)");
    CHECK(!cv_parse_proc(proc, 3, &tx, mode, sizeof mode), "no Output 3");
    CHECK(cv_parse_proc(proc, 0, &tx, NULL, 0) && tx == 12, "Output 0");
}

static void test_sixteenths(void)
{
    xp_state xp;
    tp_state tp;
    xp_reset(&xp);
    tp_reset(&tp);
    tp_cfg c;
    memset(&c, 0, sizeof c);
    c.chan[0] = 3; c.chan[1] = 11; c.chan[2] = 2; c.chan[3] = 12;
    c.sixteenths = 1;
    c.only = 3; /* ignored by the timing pattern */
    const double sr = 44100.0, tempo = 120.0, blk = 128 * tempo / (60.0 * sr);
    double ppq = 0.0;
    long ons = 0, offs = 0, other = 0;
    unsigned long dropped = 0;
    while (ppq < 16.0 - 1e-9) {
        xp_time t = { 1, 1, 1, 0, ppq, tempo, 0, 0 };
        xp_span sp[2];
        int flags;
        int nsp = xp_block(&xp, &t, 128, sr, sp, &flags);
        tp_ev ev[64];
        int n = tp_block(&tp, &c, sp, nsp, flags, tempo / (60.0 * sr), 128, ev, 64, &dropped);
        for (int i = 0; i < n; i++) {
            if (ev[i].part != 0 || ev[i].note != 36 || (ev[i].st & 15) != 3) other++;
            if ((ev[i].st & 0xF0) == 0x90) ons++; else offs++;
        }
        ppq += blk;
    }
    CHECK(ons >= 64 && ons <= 65 && offs >= ons - 1 && other == 0 && !dropped, "16ths: %ld notes (%ld offs) in 4 bars, %ld others", ons, offs, other);
}

/* 0.4.3: every channel message as its ALSA event (0.3.0 sent CCs and bends as note-offs) */
static void test_to_seq(void)
{
    struct { unsigned char st, d1, d2; int type, val; } T[] = {
        { 0x93, 36, 100, SND_SEQ_EVENT_NOTEON, 100 },
        { 0x83, 36, 64, SND_SEQ_EVENT_NOTEOFF, 64 },
        { 0xA0, 49, 90, SND_SEQ_EVENT_KEYPRESS, 90 },
        { 0xB3, 84, 77, SND_SEQ_EVENT_CONTROLLER, 77 },
        { 0xCC, 5, 0, SND_SEQ_EVENT_PGMCHANGE, 5 },
        { 0xD2, 33, 0, SND_SEQ_EVENT_CHANPRESS, 33 },
        { 0xE2, 0, 64, SND_SEQ_EVENT_PITCHBEND, 0 },
        { 0xE2, 0, 0, SND_SEQ_EVENT_PITCHBEND, -8192 },
        { 0xE2, 127, 127, SND_SEQ_EVENT_PITCHBEND, 8191 },
        { 0xE2, 1, 64, SND_SEQ_EVENT_PITCHBEND, 1 },
    };
    for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
        tp_ev v = { 0, 0xFF, 0, T[i].st, T[i].d1, T[i].d2 };
        snd_seq_event_t ev;
        snd_seq_ev_clear(&ev);
        CHECK(out_to_seq(&v, &ev) == 1 && ev.type == T[i].type, "message %02x: type %d", T[i].st, ev.type);
        const int ch = T[i].st & 15;
        switch (T[i].type) {
        case SND_SEQ_EVENT_NOTEON: case SND_SEQ_EVENT_NOTEOFF: case SND_SEQ_EVENT_KEYPRESS:
            CHECK(ev.data.note.channel == ch && ev.data.note.note == T[i].d1 && ev.data.note.velocity == T[i].val,
                  "note %02x", T[i].st);
            break;
        case SND_SEQ_EVENT_CONTROLLER:
            CHECK(ev.data.control.channel == ch && ev.data.control.param == T[i].d1 && ev.data.control.value == T[i].val,
                  "controller %02x", T[i].st);
            break;
        default:
            CHECK(ev.data.control.channel == ch && ev.data.control.value == T[i].val, "%02x %d %d: value %d", T[i].st,
                  T[i].d1, T[i].d2, ev.data.control.value);
        }
    }
    tp_ev clock = { 0, 0xFF, 0, 0xF8, 0, 0 };
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    CHECK(out_to_seq(&clock, &ev) == 0, "system bytes not sent");
}

int main(void)
{
    test_to_seq();
    test_ring();
    test_cv();
    test_sixteenths();
    if (fails) {
        printf("mpc unit_test: %d failures\n", fails);
        return 1;
    }
    printf("mpc unit_test: all passed\n");
    return 0;
}
