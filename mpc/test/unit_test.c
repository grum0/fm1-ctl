/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test for the MPC plugin's small pieces: the output delay ring, the CV helpers (ramp, message bytes, the
 * /proc byte counter), the 16ths timing pattern and the stutter log. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

#include <alsa/asoundlib.h>

#include "../cv.h"
#include "../out.h"
#include "../presets.h"
#include "../ring.h"
#include "../stutter.h"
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

/* 0.5.0: the app's preset files */
static int fake_find(const char *name)
{
    static const char *const N[] = { "STYLE", "SEED", "PART0+13", "SWING", "ROOT" };
    for (int i = 0; i < 5; i++)
        if (!strcmp(name, N[i]))
            return 10 + i;
    return -1;
}

static int has(const ps_slot *ps, int id, int32_t v)
{
    for (int k = 0; k < ps->n; k++)
        if (ps->id[k] == id)
            return ps->val[k] == v;
    return 0;
}

static void test_presets(void)
{
    static ps_slot ps;
    /* as the app writes it (org.json, indented), with an accent, unknown names and the rig's extra objects */
    static const char APP[] =
        "{\n  \"name\": \"Mi canci\xc3\xb3n\",\n  \"kind\": \"all\",\n  \"app\": \"0.7.5 (1a2b3c4)\",\n"
        "  \"settings\": {\n    \"STYLE\": 12,\n    \"SEED\": 43210,\n    \"PART0+13\": -5,\n    \"NEWER\": 3,\n"
        "    \"SWING\": 1.5e0,\n    \"ROOT\": 2,\n    \"ROOT\": 9\n  },\n"
        "  \"chan\": {\"tanzbar\": 4, \"mb33\": 12},\n  \"target\": {\"0\": \"tanzbar\", \"1\": [1, {\"x\": \"}\"}]},\n"
        "  \"keys\": \"jv1010\",\n  \"seq\": null\n}\n";
    const size_t len = sizeof APP - 1;
    CHECK(ps_parse(APP, len, fake_find, "file", &ps) == 1, "app slot read");
    CHECK(!strcmp(ps.name, "Mi cancion"), "name '%s'", ps.name);
    CHECK(ps.n == 5 && has(&ps, 10, 12) && has(&ps, 11, 43210) && has(&ps, 12, -5) && has(&ps, 13, 1) && has(&ps, 14, 9),
          "settings: %d", ps.n);
    /* cut anywhere: never read past the end, never taken as a slot */
    int taken = 0;
    for (size_t l = 0; l < len - 2; l++)
        taken += ps_parse(APP, l, fake_find, "file", &ps);
    CHECK(taken == 0, "%d cut copies taken as slots", taken);
    /* escapes, a long name cut to fit, no name */
    static const char ESC[] = "{\"name\":\"A \\\"q\\\" \\u00e9\\u4e2d \\u00d1and\\/0123456789abcdef\",\"settings\":{}}";
    CHECK(ps_parse(ESC, sizeof ESC - 1, fake_find, "file", &ps) == 1 && !strcmp(ps.name, "A \"q\" e? Nand/0123456789"),
          "escaped name '%s'", ps.name);
    static const char NONAME[] = "{\"settings\":{\"STYLE\":3},\"name\":\"   \"}";
    CHECK(ps_parse(NONAME, sizeof NONAME - 1, fake_find, "from file", &ps) == 1 && !strcmp(ps.name, "from file") &&
          has(&ps, 10, 3), "no name: '%s'", ps.name);
    /* not slots */
    static const char *const NOT[] = { "", "[]", "{}", "{\"name\":\"x\"}", "{\"settings\":[]}", "{\"settings\":{\"STYLE\":}}",
                                      "{\"settings\":{\"STYLE\" 3}}", "{\"settings\":{}} x", "\"settings\"", "{\"settings\":{},}" };
    for (unsigned i = 0; i < sizeof NOT / sizeof *NOT; i++)
        CHECK(ps_parse(NOT[i], strlen(NOT[i]), fake_find, "f", &ps) == 0, "not a slot: %s", NOT[i]);
    /* a string or object where a number would be: skipped */
    static const char ODD[] = "{\"settings\":{\"STYLE\":\"7\",\"SEED\":{\"a\":1},\"ROOT\":99999999999,\"SWING\":true}}";
    CHECK(ps_parse(ODD, sizeof ODD - 1, fake_find, "f", &ps) == 1 && ps.n == 1 && has(&ps, 14, INT32_MAX), "odd values %d", ps.n);
    /* random bytes and damaged copies: no crash, nothing past the end (the sanitizers watch) */
    static char buf[sizeof APP];
    uint32_t r = 12345;
    for (int t = 0; t < 20000; t++) {
        memcpy(buf, APP, len);
        for (int k = 0; k < 1 + t % 8; k++) {
            r = r * 1664525u + 1013904223u;
            buf[(r >> 8) % len] = (char)(r >> 3);
        }
        r = r * 1664525u + 1013904223u;
        ps_parse(buf, (r >> 8) % (len + 1), fake_find, "f", &ps);
        CHECK(ps.n >= 0 && ps.n <= UPS_VALS && memchr(ps.name, 0, UPS_NAME), "damaged copy %d", t);
    }
    /* a folder: .json files only, hidden ones (macOS's "._") skipped, sorted by name, the file name for a slot
     * without one */
    char dir[] = "/tmp/gen1_presets_XXXXXX";
    CHECK(mkdtemp(dir) != NULL, "temp folder");
    static const char *const FILES[][2] = {
        { "b slot.JSON", "{\"name\":\"Bravo\",\"settings\":{\"STYLE\":2}}" },
        { "a.json", "{\"settings\":{\"STYLE\":1}}" },
        { "._a.json", "\x00\x05\x16\x07garbage" },
        { "c.txt", "{\"name\":\"Text\",\"settings\":{}}" },
        { "d.json", "{\"name\":\"Broken\",\"settings\":{\"STYLE\":" },
        { "e.json", "{\"name\":\"Bravo\",\"settings\":{\"STYLE\":5}}" },
    };
    char path[256];
    for (unsigned i = 0; i < sizeof FILES / sizeof *FILES; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, FILES[i][0]);
        FILE *f = fopen(path, "w");
        if (f) {
            fputs(FILES[i][1], f);
            fclose(f);
        }
    }
    static ps_slot list[UPS_MAX];
    int n = ps_scan(dir, fake_find, list, UPS_MAX);
    CHECK(n == 3 && !strcmp(list[0].name, "a") && !strcmp(list[1].name, "Bravo") && has(&list[1], 10, 2) &&
          !strcmp(list[2].name, "Bravo 2") && has(&list[2], 10, 5), "scan: %d %s %s %s", n, n > 0 ? list[0].name : "",
          n > 1 ? list[1].name : "", n > 2 ? list[2].name : "");
    CHECK(ps_scan(dir, fake_find, list, 1) == 1 && ps_scan("/no/such/folder", fake_find, list, UPS_MAX) == 0, "scan limits");
    for (unsigned i = 0; i < sizeof FILES / sizeof *FILES; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, FILES[i][0]);
        remove(path);
    }
    rmdir(dir);
}

/* ---- the stutter log (0.10.7): a host made of times, with a sound card's buffer of `slack` us ---- */

typedef struct {
    slog l;
    sl_view v;
    double us, next, rate, slack, ppq_jump;  /* now; when the next block is due; the card's clock against ours */
    unsigned r;
    int own, ons;                            /* what GEN-1 takes for a block, the notes in each */
    int32_t pos;
} fake;

static void fk_block(fake *h, int start, int stop)
{
    h->r = h->r * 1664525u + 1013904223u;
    const double t = h->us > h->next ? h->us : h->next;             /* (never before it is due) */
    h->us = t + (h->r >> 8) % 900;                                  /* (up to 0.9 ms of jitter, as on the Live II) */
    sl_block(&h->l, h->us, 128, 44100.0, start, stop, h->pos, h->ppq_jump);
    h->ppq_jump = 0.0;
    h->us += h->own;
    sl_done(&h->l, h->us, h->ons, 0);
    h->next += 128e6 / 44100.0 * h->rate;
    h->pos++;
    sl_drain(&h->l, &h->v);
}
/* the host is held up for `us`: its buffer covers `slack` of it, and the sound stops for the rest */
static void fk_hold(fake *h, double us)
{
    h->us += us;
    if (h->us - h->next > h->slack)
        h->next = h->us - h->slack;
}
static void fk_play(fake *h, int blocks)
{
    for (int i = 0; i < blocks; i++)
        fk_block(h, 0, 0);
}
static void fk_open(fake *h, double rate, double slack)
{
    memset(h, 0, sizeof *h);
    h->us = h->next = 5e6;
    h->rate = rate;
    h->slack = slack;
    h->r = 7;
    h->own = 300;
    h->ons = 1;
    fk_block(h, 1, 0);
}
static int fk_count(const fake *h, int kind)
{
    int n = 0;
    for (uint32_t i = 0; i < h->v.ev_n && i < SV_EVS; i++)
        n += h->v.ev[i].kind == kind;
    return n;
}

static void test_stutter(void)
{
    static fake h;
    /* 60 s on time, the card's clock up to 200 ppm off, either way: nothing to say */
    for (int k = -1; k <= 1; k++) {
        fk_open(&h, 1.0 + 200e-6 * k, 6000);
        fk_play(&h, 20700);
        fk_block(&h, 0, 1);
        const int32_t *p = h.l.play[0];
        CHECK(sl_verdict(p) == SV_CLEAN && h.v.ev_n == 2 && p[PL_NOTES] == 20701 && !p[PL_LOST_N] && !p[PL_LATE_N] &&
                  p[PL_GAP_US] < 4000 && p[PL_OWN_US] == 300 && p[PL_END] > p[PL_AT] + 60000,
              "on time, clock %+d: verdict %d, %u events, gap %d", k, sl_verdict(p), h.v.ev_n, p[PL_GAP_US]);
    }
    /* held up for 25 ms with 30 ms in the buffer: the blocks catch up: only the notes were late */
    fk_open(&h, 1.0, 30000);
    fk_play(&h, 1000);
    fk_hold(&h, 25000);
    fk_play(&h, 1000);
    {
        const int32_t *p = h.l.play[0];
        CHECK(sl_verdict(p) == SV_LATE && p[PL_LATE_N] == 1 && !p[PL_LOST_N] && p[PL_LATE_US] > 20000 && p[PL_LATE_US] < 27000 &&
                  p[PL_LATE_NOTES] >= 7 && p[PL_LATE_NOTES] <= 14 && fk_count(&h, SL_LATE) == 1 && p[PL_END] == 0,
              "caught up: verdict %d, %d times, %d us, %d notes", sl_verdict(p), p[PL_LATE_N], p[PL_LATE_US], p[PL_LATE_NOTES]);
    }
    /* held up for 25 ms with 6 ms in the buffer: the sound stops for the other 19: the whole MPC. Three times */
    fk_open(&h, 1.0, 6000);
    for (int i = 0; i < 3; i++) {
        fk_play(&h, 700);
        fk_hold(&h, 25000);
    }
    fk_play(&h, 700);
    {
        const int32_t *p = h.l.play[0];
        CHECK(sl_verdict(p) == SV_STALL && p[PL_LOST_N] == 3 && p[PL_LOST_US] > 45000 && p[PL_LOST_US] < 63000 &&
                  p[PL_LOST_MAX] < 22000 && !p[PL_LATE_N] && fk_count(&h, SL_LOST) == 3,
              "the sound stopped: verdict %d, %d times, %d us, late %d", sl_verdict(p), p[PL_LOST_N], p[PL_LOST_US], p[PL_LATE_N]);
        const sl_ev *e = &h.v.ev[1];
        CHECK(e->kind == SL_LOST && e->at >= 5000 + 2030 && e->at <= 5000 + 2070 && e->gap > 24000 && e->gap < 29000 && e->own == 300,
              "its line: kind %d at %u, gap %d, own %d", e->kind, e->at, e->gap, e->own);
    }
    /* the same, but the song's position went on meanwhile: only GEN-1 dropped out */
    fk_open(&h, 1.0, 0);
    fk_play(&h, 700);
    fk_hold(&h, 40000);
    h.ppq_jump = 38000;
    fk_play(&h, 700);
    CHECK(sl_verdict(h.l.play[0]) == SV_SKIP && h.l.play[0][PL_SKIP_N] == 1 && !h.l.play[0][PL_LOST_N], "went on without it: %d",
          sl_verdict(h.l.play[0]));
    /* 3 ms lost: too short for a late spell, found by the second after it, at the time it happened */
    fk_open(&h, 1.0, 0);
    fk_play(&h, 1000);
    fk_hold(&h, 5600);
    fk_play(&h, 1000);
    {
        const int32_t *p = h.l.play[0];
        CHECK(sl_verdict(p) == SV_STALL && p[PL_LOST_N] == 1 && p[PL_LOST_US] > 1500 && p[PL_LOST_US] < 4500 &&
                  p[PL_LOST_AT] > 7890 && p[PL_LOST_AT] < 7930, "a small loss: verdict %d, %d us at %d", sl_verdict(p),
              p[PL_LOST_US], p[PL_LOST_AT]);
    }
    /* GEN-1's own work, longer than a block */
    fk_open(&h, 1.0, 30000);
    fk_play(&h, 500);
    h.own = 9000;
    fk_play(&h, 1);
    h.own = 300;
    fk_play(&h, 500);
    CHECK(h.l.play[0][PL_OWN_US] == 9000 && fk_count(&h, SL_OWN) == 1 && sl_verdict(h.l.play[0]) == SV_LATE &&
              h.v.ev[2].kind == SL_LATE && h.v.ev[2].own == 9000, "its own work: %d us, %d lines", h.l.play[0][PL_OWN_US],
          fk_count(&h, SL_OWN));
    /* stopped while late; then ten more plays: the last eight are kept */
    fk_open(&h, 1.0, 0);
    fk_play(&h, 100);
    fk_hold(&h, 30000);
    fk_play(&h, 5);
    fk_block(&h, 0, 1);
    CHECK(sl_verdict(h.l.play[0]) == SV_STALL && h.l.play[0][PL_END] && !h.l.on, "stopped while late: %d", sl_verdict(h.l.play[0]));
    for (int i = 0; i < 10; i++) {
        fk_block(&h, 1, 0);
        fk_play(&h, 50);
        if (i != 4)                 /* (a start without a stop ends the one before) */
            fk_block(&h, 0, 1);
    }
    CHECK(h.l.no == 11 && h.l.play[10 % SL_PLAYS][PL_NO] == 11 && h.l.play[11 % SL_PLAYS][PL_NO] == 4 &&
              fk_count(&h, SL_START) == 11 && fk_count(&h, SL_STOP) == 11, "plays: %d", h.l.no);
    /* a bounce: faster than real time */
    memset(&h, 0, sizeof h);
    for (int i = 0; i < 2000; i++) {
        sl_block(&h.l, 1e6 + i * 200.0 + (i % 100 == 99 ? 9000 : 0), 128, 44100.0, i == 0, 0, i, 0.0);
        sl_done(&h.l, 1e6 + i * 200.0 + 100.0, 1, 0);
    }
    CHECK(sl_verdict(h.l.play[0]) == SV_FAST, "a bounce: %d", sl_verdict(h.l.play[0]));
    /* odd numbers from a broken host: no crash, no undefined conversion */
    static const double ODD[] = { 0.0, -1.0, 1e300, -1e300, 44100.0, 1e-300 };
    for (int i = 0; i < 36; i++)
        sl_block(&h.l, 2e6 + i, 128, ODD[i % 6], i % 7 == 0, i % 5 == 0, i, ODD[i / 6]);

    /* the changes: a turn is one line; two knobs at once are two; a second's rest starts a new one */
    memset(&h, 0, sizeof h);
    for (int i = 0; i < 40; i++) {
        sl_change(&h.l, 1000u + 20u * (unsigned)i, 400, 26, 0, 40 + i, 41 + i);
        if (i % 2)
            sl_change(&h.l, 1001u + 20u * (unsigned)i, 401, 27, 0, i, i + 2);
        sl_drain(&h.l, &h.v);
    }
    sl_change(&h.l, 4000u, 900, 26, 0, 80, 10);
    sl_drain(&h.l, &h.v);
    CHECK(h.v.run_n == 3 && h.v.run[0].from == 40 && h.v.run[0].to == 80 && h.v.run[0].n == 40 && h.v.run[0].end == 1780 &&
              h.v.run[1].par == 27 && h.v.run[1].n == 20 && h.v.run[2].to == 10 && h.v.run[2].at == 4000,
          "turns: %u, the first %d > %d (%d)", h.v.run_n, h.v.run[0].from, h.v.run[0].to, h.v.run[0].n);
    /* more than the ring holds before the worker looks: the newest are kept, the rest counted */
    for (int i = 0; i < 1000; i++)
        sl_change(&h.l, 9000u + (unsigned)i, 0, 100, 0, i, i + 1);
    sl_drain(&h.l, &h.v);
    CHECK(h.v.chg_lost == 1000 - SL_CHG && h.v.run[3].n == SL_CHG && h.v.run[3].to == 1000, "too many: %u left out", h.v.chg_lost);
    /* what came before the gaps: 26 before both, 27 before one; one refresh; the report being written in one */
    memset(&h, 0, sizeof h);
    sl_change(&h.l, 1000, 0, 27, 0, 0, 1);
    sl_change(&h.l, 1500, 0, 26, 0, 0, 1);
    sl_change(&h.l, 8500, 0, 26, 0, 1, 2);
    h.l.on = 1;
    sl_push(&h.l, SL_LATE, 1900, 0, 20000, 17000, 9, 3, 100);
    sl_push(&h.l, SL_LOST, 9000, 0, 20000, 17000, 0, 3, 100);
    h.v.told[0] = (sv_told){ .at = 8990, .n = 1, .upd = 1 };
    h.v.told_n = 1;
    sl_wrote(&h.v, 8970, 8995);
    sl_drain(&h.l, &h.v);
    sv_near near[4];
    int gaps, refresh, writing;
    const int n = sl_near(&h.v, near, 4, &gaps, &refresh, &writing);
    CHECK(n == 2 && gaps == 2 && refresh == 1 && writing == 1 && near[0].par == 26 && near[0].n == 2 && near[1].par == 27 &&
              near[1].n == 1, "before the gaps: %d parameters, %d gaps, %d refreshes, %d writes", n, gaps, refresh, writing);
}

/* the changes' ring from four threads at once, emptied meanwhile: every change is in a line or counted as left out */
static slog race;
static void *racer(void *arg)
{
    const int par = (int)(intptr_t)arg;
    for (int i = 0; i < 50000; i++)
        sl_change(&race, 5000u, 0, par, par, i, i + 1);
    return NULL;
}
static void test_stutter_threads(void)
{
    static sl_view v;
    pthread_t t[4];
    for (int i = 0; i < 4; i++)
        pthread_create(&t[i], NULL, racer, (void *)(intptr_t)i);
    for (int i = 0; i < 2000; i++)
        sl_drain(&race, &v);
    for (int i = 0; i < 4; i++)
        pthread_join(t[i], NULL);
    sl_drain(&race, &v);
    unsigned n = 0;
    int odd = 0;
    for (uint32_t i = 0; i < v.run_n && i < SV_RUNS; i++) {
        n += (unsigned)v.run[i].n;
        odd += v.run[i].par != v.run[i].aux || v.run[i].par < 0 || v.run[i].par > 3;
    }
    CHECK(v.run_n <= 4 && n + v.chg_lost == 200000u && !odd, "four threads: %u lines, %u + %u changes, %d odd", v.run_n, n,
          v.chg_lost, odd);
}

int main(void)
{
    test_stutter();
    test_stutter_threads();
    test_presets();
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
