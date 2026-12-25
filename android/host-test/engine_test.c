/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The Android engine on a computer: a virtual clock, a sink that keeps every message with the time it was given.
 * Checks the clock (internal and followed), the transport, the channels, the arpeggiator and sequencer, the
 * settings, and that parts made apart fit each other.   cc -DGEN_STANDALONE ... engine_test.c   (run.sh) */
#define GEN_STANDALONE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/gen.c"
#include "../app/src/main/cpp/gen1_engine.c"

typedef struct { int64_t t, at; uint8_t m[3]; int n; } msg_t;
static msg_t *log_;
static int nlog, caplog;
static int64_t vnow;                             /* the virtual time of the call being made */
static int fails;

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void sink(void *ud, int64_t when, const uint8_t *m, int n)
{
    (void)ud;
    if (nlog == caplog) {
        caplog = caplog ? caplog * 2 : 4096;
        log_ = realloc(log_, (size_t)caplog * sizeof *log_);
    }
    log_[nlog].t = when;
    log_[nlog].at = vnow;
    log_[nlog].n = n;
    memcpy(log_[nlog].m, m, (size_t)n);
    nlog++;
}
static void fresh(void)
{
    nlog = 0;
    vnow = 1000 * MS;
    eng_init(sink, 0);
}
/* the internal clock's thread: a call every 4 ms (and a late one now and then) */
static void run_internal(int64_t ms)
{
    int64_t end = vnow + ms * MS;
    int k = 0;
    while (vnow < end) {
        eng_pump(vnow);
        vnow += (++k % 50 == 0 ? 17 : 4) * MS;   /* a thread that wakes up late sometimes, within the lookahead */
    }
}
/* the MPC: a clock at bpm, with jitter, for ms */
static uint32_t jr = 12345;
static int64_t jit(int64_t span) { jr = jr * 1664525u + 1013904223u; return (int64_t)(jr >> 8) % (2 * span + 1) - span; }
static void run_external(int64_t ms, int bpm, int64_t jitter)
{
    int64_t tick = 2500000000LL / bpm, end = vnow + ms * MS, t = vnow;
    int64_t base = vnow;
    int n = 0;
    while (t < end) {
        vnow = base + n * tick + jit(jitter);
        eng_pump(vnow);
        eng_midi_clock(0xF8, vnow);
        n++;
        t = base + n * tick;
    }
    vnow = t;
}
static int count(uint8_t st, int ch)
{
    int i, c = 0;
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == st && (ch < 0 || (log_[i].m[0] & 15) == ch))
            c++;
    return c;
}
static int count_rt(uint8_t b)
{
    int i, c = 0;
    for (i = 0; i < nlog; i++)
        c += log_[i].n == 1 && log_[i].m[0] == b;
    return c;
}
static void check_order(const char *what)
{
    int i;
    for (i = 1; i < nlog; i++)
        if (log_[i].t < log_[i - 1].t) {
            CHECK(0, "%s: message %d goes before the one before it (%lld < %lld)", what, i, (long long)log_[i].t, (long long)log_[i - 1].t);
            return;
        }
}
static void check_no_stuck(const char *what)
{
    static int held[16][128];
    int i, ch, n;
    memset(held, 0, sizeof held);
    for (i = 0; i < nlog; i++) {
        int k = log_[i].m[0] & 0xF0;
        if (log_[i].n != 3)
            continue;
        ch = log_[i].m[0] & 15;
        n = log_[i].m[1];
        if (k == 0x90 && log_[i].m[2])
            held[ch][n]++;
        else if (k == 0x80 || k == 0x90)
            held[ch][n]--;
    }
    for (ch = 0; ch < 16; ch++)
        for (n = 0; n < 128; n++)
            if (held[ch][n] != 0) {
                CHECK(0, "%s: note %d on channel %d left %s", what, n, ch + 1, held[ch][n] > 0 ? "on" : "off twice");
                return;
            }
}

/* ---------------------------------------------------------------------------- */
static void test_ranges(void)
{
    int id, lo, hi, v;
    fresh();
    for (id = 0; id < F_COUNT; id++) {
        eng_range(id, &lo, &hi);
        CHECK(lo <= hi, "range of %d is %d..%d", id, lo, hi);
        eng_set(id, lo - 1000, vnow);
        v = eng_get(id);
        CHECK(v >= lo && v <= hi, "id %d below its range gives %d (%d..%d)", id, v, lo, hi);
        eng_set(id, hi + 1000, vnow);
        v = eng_get(id);
        CHECK(v >= lo && v <= hi, "id %d above its range gives %d (%d..%d)", id, v, lo, hi);
        eng_set(id, hi, vnow);
        eng_set(id, lo, vnow);
        CHECK(eng_get(id) == lo, "id %d: set %d, got %d", id, lo, eng_get(id));
        CHECK(gen_valid(&E.g), "the generators' settings are invalid after setting id %d to %d", id, lo);
    }
    fresh();
    CHECK(gen_valid(&E.g), "defaults invalid");
    CHECK(eng_get(F_PART(GP_DRUMS, PF_DEV)) == DV_TANZBAR, "drums default device");
    CHECK(eng_get(F_LANE0 + L_KICK) == 36 && eng_get(F_LANE0 + L_SNARE) == 37, "lane note defaults");
    CHECK(eng_get(F_LANE0 + L_SIM1) == 0 && eng_get(F_LANE0 + L_SIM2) == 1, "the Simmons lanes: MPC CV pads A01, A02 = notes 0, 1");
    CHECK(eng_get(F_TRK(0, TF_STEPS)) == 16 && eng_get(F_TRK(0, TF_MUTE)) == 1, "track defaults");
    printf("settings: %d ids ok\n", F_COUNT);
}

static void setup_rig(void)
{
    /* the drums on channel 4 (the Tanzbar), chords 6, arp 5, bass 1, lead 3, kick 8, marble 7: all on */
    static const int CH[GEN_NPARTS] = {3, 5, 4, 0, 2, 7, 6};
    int p;
    for (p = 0; p < GEN_NPARTS; p++) {
        eng_set(F_PART(p, PF_ON), 1, vnow);
        eng_set(F_PART(p, PF_CHAN), CH[p], vnow);
    }
}

static void test_internal(void)
{
    int i, nclk = 0, p;
    int64_t first = 0, last = 0, worst = 0, sum = 0;
    static const int CH[GEN_NPARTS] = {3, 5, 4, 0, 2, 7, 6};
    int used[16] = {0};
    fresh();
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_TEMPO, 120, vnow);
    setup_rig();
    run_internal(300);                           /* stopped: the clock runs, nothing else */
    CHECK(count_rt(0xF8) > 10, "the clock should run while stopped (%d)", count_rt(0xF8));
    CHECK(count(0x90, -1) == 0, "nothing plays while stopped");
    nlog = 0;
    eng_play(1, vnow);
    run_internal(8000);                          /* four bars at 120 */
    eng_play(0, vnow);
    run_internal(100);
    check_order("internal");
    check_no_stuck("internal");
    CHECK(count_rt(0xFA) == 1 && count_rt(0xFC) == 1, "one start (%d) and one stop (%d)", count_rt(0xFA), count_rt(0xFC));
    for (i = 0; i < nlog; i++) {
        if (log_[i].n == 1 && log_[i].m[0] == 0xFA) {
            CHECK(i + 1 < nlog && log_[i + 1].n == 1 && log_[i + 1].m[0] == 0xF8, "a clock tick follows the start");
            CHECK(log_[i].t < log_[i + 1].t || log_[i].t == log_[i + 1].t, "start before its tick");
        }
        if (log_[i].n == 1 && log_[i].m[0] == 0xF8) {
            if (first && last) {
                int64_t d = log_[i].t - last;
                int64_t err = d > 20833333LL ? d - 20833333LL : 20833333LL - d;
                if (err > worst)
                    worst = err;
                sum += d;
            }
            if (!first)
                first = log_[i].t;
            last = log_[i].t;
            nclk++;
        }
        /* a message is never made late: it is given to the sink before its time (the lookahead) */
        if (log_[i].t < log_[i].at - 1 * MS)
            CHECK(0, "message %d is %lld us late", i, (long long)((log_[i].at - log_[i].t) / 1000));
    }
    CHECK(nclk > 8000 / 21 - 5, "clock ticks: %d", nclk);
    CHECK(worst < 2, "clock spacing off by %lld ns", (long long)worst);
    printf("internal: %d ticks, spacing off by at most %lld ns, mean %lld ns\n", nclk, (long long)worst, (long long)(sum / (nclk - 1)));
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3)
            used[log_[i].m[0] & 15] = 1;
    for (p = 0; p < GEN_NPARTS; p++)
        CHECK(used[CH[p]], "part %s sent nothing on channel %d", gen_part_name(p), CH[p] + 1);
    for (i = 0; i < 16; i++) {
        int mine = 0;
        for (p = 0; p < GEN_NPARTS; p++)
            mine |= CH[p] == i;
        CHECK(mine || !used[i], "something went out on channel %d, which no part has", i + 1);
    }
    {   /* the Tanzbar's channel carries its notes */
        int kick = 0;
        for (i = 0; i < nlog; i++)
            kick += log_[i].n == 3 && log_[i].m[0] == 0x93 && log_[i].m[1] == 36 && log_[i].m[2];
        CHECK(kick > 4, "the drums' kick (note 36, channel 4) played %d times", kick);
    }
}

static void test_clockless(void)
{
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);             /* kept, not sent */
    setup_rig();
    eng_play(1, vnow);
    run_internal(2000);
    CHECK(count_rt(0xF8) == 0 && count_rt(0xFA) == 0, "Internal (quiet) sends no realtime messages");
    CHECK(count(0x90, -1) > 20, "but the parts play (%d)", count(0x90, -1));
}

static void test_external(void)
{
    int i, bars_seen = 0;
    fresh();
    eng_set(F_CLOCK, CLK_EXT, vnow);
    setup_rig();
    run_external(2000, 100, 0);                  /* a clock but no start: nothing plays */
    CHECK(count(0x90, -1) == 0 && nlog == 0, "no start, no notes (%d messages)", nlog);
    eng_midi_clock(0xFA, vnow);                  /* the MPC's start */
    run_external(8000, 100, 1500000);            /* 100 BPM, 1.5 ms of jitter */
    {
        int32_t st[8];
        eng_status(st, vnow);
        CHECK(st[7] == 1, "the clock is seen");
        CHECK(st[6] > 980 && st[6] < 1020, "tempo read from the clock: %d", st[6]);
        bars_seen = st[1];
    }
    eng_midi_clock(0xFC, vnow);
    check_order("external");
    check_no_stuck("external");
    CHECK(count(0x90, -1) > 100, "notes with a followed clock (%d)", count(0x90, -1));
    CHECK(count_rt(0xF8) == 0, "following, no clock goes out");
    /* the subticks of one tick are spread: a drum hit lands between ticks too */
    {
        int off_grid = 0;
        for (i = 0; i < nlog; i++)
            if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].t > log_[i].at)
                off_grid++;
        CHECK(off_grid > 0, "some notes are scheduled ahead of the tick that made them");
    }
    printf("external: %d messages, bar %d of the phrase at the end\n", nlog, bars_seen);
    /* a play press while following starts the parts at once, on the clock's next tick */
    fresh();
    eng_set(F_CLOCK, CLK_EXT, vnow);
    setup_rig();
    eng_play(1, vnow);
    run_external(1500, 120, 0);
    CHECK(count(0x90, -1) > 5, "Play while following: notes (%d)", count(0x90, -1));
    eng_play(0, vnow);
    check_no_stuck("external play");
}

static int collect(int ch, uint8_t *buf, int cap, int64_t *tbuf, int64_t t0)
{
    int i, n = 0;
    for (i = 0; i < nlog && n < cap; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 15) == ch) {
            buf[n] = (uint8_t)(log_[i].m[0] & 0xF0);
            buf[n + 0] = log_[i].m[0];
            tbuf[n++] = log_[i].t - t0;
        }
    return n;
}
static void test_parts_fit(void)
{
    /* Parts recorded on separate passes must fit: the bass alone is the bass of the full band, event for event. */
    static uint8_t a[20000], b[20000];
    static int64_t ta[20000], tb[20000];
    int na, nb, i;
    int64_t t0;
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_SEED, 4242, vnow);
    setup_rig();
    eng_play(1, vnow);
    t0 = vnow;
    run_internal(8000);
    eng_play(0, vnow);
    na = collect(0, a, 20000, ta, t0);
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_SEED, 4242, vnow);
    setup_rig();
    for (i = 0; i < GEN_NPARTS; i++)
        if (i != GP_BASS)
            eng_set(F_PART(i, PF_ON), 0, vnow);
    eng_play(1, vnow);
    t0 = vnow;
    run_internal(8000);
    eng_play(0, vnow);
    nb = collect(0, b, 20000, tb, t0);
    CHECK(na > 30 && na == nb, "bass alone %d events, with the band %d", nb, na);
    for (i = 0; i < na && i < nb; i++)
        if (a[i] != b[i] || ta[i] / 1000 != tb[i] / 1000) {
            CHECK(0, "bass event %d differs apart and together", i);
            break;
        }
    printf("parts fit: bass %d events, the same alone and in the band\n", na);
}

static void test_channels_follow(void)
{
    int i;
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_CHAN), 0, vnow);
    eng_play(1, vnow);
    run_internal(1800);
    eng_set(F_PART(GP_BASS, PF_CHAN), 9, vnow);  /* the bass moves to another instrument mid-bar */
    run_internal(2500);
    eng_play(0, vnow);
    check_no_stuck("channel change");
    CHECK(count(0x90, 0) > 0 && count(0x90, 9) > 0, "bass on both channels (%d, %d)", count(0x90, 0), count(0x90, 9));
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && (log_[i].m[0] & 15) != 0 && (log_[i].m[0] & 15) != 9)
            CHECK(0, "a note on channel %d", (log_[i].m[0] & 15) + 1);
    /* the Simmons lanes on their own channel */
    fresh();
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 3, vnow);
    eng_set(F_DSET, DS_SIM, vnow);
    eng_set(F_SIM_CHAN, 10, vnow);
    eng_set(F_STYLE, GS_808, vnow);
    eng_play(1, vnow);
    run_internal(16000);
    eng_play(0, vnow);
    CHECK(count(0x90, 9) > 0 && count(0x90, 3) == 0, "Simmons lanes on channel 10 (%d), none on the drums' (%d)", count(0x90, 9), count(0x90, 3));
}

static void test_arp_seq(void)
{
    int i, on = 0, notes[8], nn = 0;
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_KEYS_CHAN, 4, vnow);
    eng_set(F_ARP_ON, 1, vnow);
    eng_set(F_ARP_RATE, RATE_16, vnow);
    eng_arp_press(60);
    eng_arp_press(64);
    eng_arp_press(67);
    run_internal(1000);
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x94 && log_[i].m[2]) {
            if (nn < 8)
                notes[nn++] = log_[i].m[1];
            on++;
        }
    CHECK(on >= 7 && on <= 9, "arp at 1/16, 120 BPM: %d notes in a second", on);
    CHECK(nn >= 4 && notes[0] == 60 && notes[1] == 64 && notes[2] == 67 && notes[3] == 60, "arp order up: %d %d %d %d", notes[0], notes[1], notes[2], notes[3]);
    eng_arp_release(60);
    eng_arp_release(64);
    eng_arp_release(67);
    {
        int before = count(0x90, 4);
        run_internal(500);
        CHECK(count(0x90, 4) - before <= 1, "nothing arpeggiated after the keys are up (%d more)", count(0x90, 4) - before);
    }
    eng_set(F_ARP_ON, 0, vnow);
    check_no_stuck("arp");
    /* the sequencer: track 1 (4 hits in 16) unmuted, a note every 500 ms */
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_TRK(0, TF_MUTE), 0, vnow);
    eng_play(1, vnow);
    run_internal(4000);
    eng_play(0, vnow);
    CHECK(count(0x90, 9) >= 7 && count(0x90, 9) <= 9, "sequencer track 1: %d kicks in two bars", count(0x90, 9));
    check_no_stuck("sequencer");
}

static void test_bass_range(void)
{
    /* No style, bass mode or octave setting may put a bass note outside its device's range, or above G5 on any device. */
    int style, mode, oct, dev, i, top = 0, n = 0;
    static const int DEVS[3] = {DV_GENERIC, DV_MB33, DV_HADES};
    static const int HI[3] = {79, 72, 79};
    for (style = 0; style < GEN_NSTYLES; style++)
        for (mode = 0; mode < NBM; mode++)
            for (oct = -2; oct <= 2; oct += 2)
                for (dev = 0; dev < 3; dev++) {
                    fresh();
                    eng_set(F_CLOCK, CLK_INT, vnow);
                    eng_set(F_STYLE, style, vnow);
                    eng_set(F_SEED, 100 + style * 31 + mode, vnow);
                    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
                    eng_set(F_PART(GP_BASS, PF_CHAN), 9, vnow);
                    eng_set(F_PART(GP_BASS, PF_DEV), DEVS[dev], vnow);
                    eng_set(F_PART(GP_BASS, PF_MODE), mode, vnow);
                    eng_set(F_PART(GP_BASS, PF_OCT), oct, vnow);
                    eng_play(1, vnow);
                    run_internal(6000);
                    eng_play(0, vnow);
                    for (i = 0; i < nlog; i++)
                        if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2]) {
                            n++;
                            if (log_[i].m[1] > top)
                                top = log_[i].m[1];
                            if (log_[i].m[1] > HI[dev]) {
                                CHECK(0, "bass note %d (style %d, mode %d, octave %d, device %d)", log_[i].m[1], style,
                                      mode, oct, DEVS[dev]);
                                return;
                            }
                        }
                }
    printf("bass range: %d notes, the highest %d\n", n, top);
}
static int count_note(int ch, int note)
{
    int i, c = 0;
    for (i = 0; i < nlog; i++)
        c += log_[i].n == 3 && log_[i].m[0] == (0x90 | ch) && log_[i].m[1] == note && log_[i].m[2];
    return c;
}
/* a little over four bars at 120 BPM of the drums (channel 4) and the bass (channel 1), fills off */
static void run_band(int style, int seed, int id, int v, int id2, int v2)
{
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_SEED, seed, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 3, vnow);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_CHAN), 0, vnow);
    if (id >= 0)
        eng_set(id, v, vnow);
    if (id2 >= 0)
        eng_set(id2, v2, vnow);
    eng_play(1, vnow);
    run_internal(8100);
    eng_play(0, vnow);
}
static void test_new_controls(void)
{
    /* The settings added at the end keep the old ones' numbers, so settings saved by the first app still load. */
    int k, hats, a, b, m;
    CHECK(F_TRK0 == 101 && F_X0 == 121 && GS_ACIDDREAM == 23, "saved setting and style numbers moved");
    /* Hat density: quarters, eighths, sixteenths of closed hat (note 43), whatever the style has */
    for (k = 1; k <= 3; k++) {
        int want = 4 << (k - 1);
        run_band(GS_PFUNK, 5, F_HAT_DENS, k, -1, 0);
        hats = count_note(3, 43);
        CHECK(hats >= want * 4 && hats <= want * 4 + want / 2 + 1, "hat density %d: %d hats in four bars", k, hats);
        run_band(GS_NEP_MIN, 5, F_HAT_DENS, k, -1, 0);       /* (a style with no hat lane) */
        hats = count_note(3, 43);
        CHECK(hats >= want * 4 && hats <= want * 4 + want / 2 + 1, "hat density %d, no hat lane: %d hats", k, hats);
        run_band(GS_BOOMBAP, 5, F_HAT_DENS, k, -1, 0);       /* (Cut-A-Dor's drums) */
        hats = count_note(3, 43);
        CHECK(hats >= want * 4 && hats <= want * 4 + want / 2 + 1, "hat density %d, Boom Bap: %d hats", k, hats);
    }
    /* Bass and kick: locked, the bass plays where the kick does and nowhere else */
    run_band(GS_PFUNK, 9, F_COUPLE, 3, -1, 0);
    a = count_note(3, 36);
    b = count(0x90, 0);
    CHECK(a > 6 && a == b, "locked: %d kicks, %d bass notes", a, b);
    run_band(GS_PFUNK, 9, F_COUPLE, 2, -1, 0);
    CHECK(count(0x90, 0) >= a, "following: at least a bass note a kick (%d, %d kicks)", count(0x90, 0), a);
    run_band(GS_NEP_MIN, 9, -1, 0, -1, 0);                   /* (this style locks by itself) */
    CHECK(count_note(3, 36) == count(0x90, 0), "Neptunes Minimal: %d kicks, %d bass notes", count_note(3, 36), count(0x90, 0));
    /* Flam: more snare notes; Ratchets: more hats and snares */
    run_band(GS_PFUNK, 9, -1, 0, -1, 0);
    a = count_note(3, 37);
    b = count_note(3, 43);
    run_band(GS_PFUNK, 9, F_FLAM, 127, -1, 0);
    CHECK(count_note(3, 37) >= a + 6, "flam: %d snare notes, %d without", count_note(3, 37), a);
    check_no_stuck("flam");
    run_band(GS_PFUNK, 9, F_RATCHET, 127, -1, 0);
    CHECK(count_note(3, 43) > b + 8 && count_note(3, 37) > a, "ratchets: hats %d (%d), snares %d (%d)", count_note(3, 43), b,
          count_note(3, 37), a);
    check_no_stuck("ratchets");
    /* Hat swing off: no closed hat is late any more (the hat lane has no lateness in this style) */
    run_band(GS_PFUNK, 9, F_SWING, 20, F_HAT_STRAIGHT, 100);
    CHECK(count_note(3, 43) == b, "straight hats: %d hats, %d before", count_note(3, 43), b);
    /* Cut-A-Dor's six: a kick on every bar's one, a backbeat, nothing left on, and the same twice */
    for (m = 0; m < CAD_NSTYLES; m++)
        for (k = 0; k < 6; k++) {
            run_band(GS_DILLA, 40 + k * 17, F_PART(GP_DRUMS, PF_MODE), DM_CAD0 + m, F_MUTATE, k);
            a = count_note(3, 36);
            b = count_note(3, 37);
            hats = nlog;
            CHECK(a >= 5 && b >= (m == CAD_HALFTIME ? 4 : 8), "%s, seed %d: %d kicks, %d snares", CAD_NAME[m], 40 + k * 17, a, b);
            check_no_stuck(CAD_NAME[m]);
            check_order(CAD_NAME[m]);
            run_band(GS_DILLA, 40 + k * 17, F_PART(GP_DRUMS, PF_MODE), DM_CAD0 + m, F_MUTATE, k);
            CHECK(nlog == hats && count_note(3, 36) == a, "%s is not the same twice", CAD_NAME[m]);
        }
    /* Fills every bar, and the chords' voicings, leave nothing on */
    for (k = 2; k <= 6; k++) {
        run_band(GS_NERD, 3, F_FILL_EVERY, k, F_SPACE, 80);
        check_no_stuck("fill every");
    }
    for (k = 0; k <= 3; k++)
        for (m = 0; m < GEN_NSTYLES; m++) {
            run_band(m, 3, F_VOICE, k, F_PART(GP_CHORD, PF_ON), 1);
            check_no_stuck("voicing");
        }
    for (m = 0; m < GEN_NSTYLES; m++) {                      /* every style has a family and a tempo range */
        int lo, hi;
        gen_style_bpm(m, &lo, &hi);
        CHECK(gen_style_cat(m) < GEN_NCATS && lo >= 40 && hi > lo && hi <= 240, "%s: family %d, %d to %d BPM", gen_style_name(m),
              gen_style_cat(m), lo, hi);
        /* (round 41: a short name for small screens, 1 to 12 characters, no two alike) */
        const size_t sl = strlen(gen_style_short(m));
        CHECK(sl >= 1 && sl <= 12, "%s: short name '%s'", gen_style_name(m), gen_style_short(m));
        for (k = 0; k < m; k++)
            CHECK(strcmp(gen_style_short(m), gen_style_short(k)) != 0, "short name '%s' twice", gen_style_short(m));
    }
    printf("new controls: hat density, coupling, flam, ratchets, Cut-A-Dor modes, fills, voicings ok\n");
}

/* 0.2.1: the notes that used to stay on (review findings 1 to 3) */
static void quiet(int64_t ms)                    /* the engine's thread running, no clock coming in */
{
    int64_t end = vnow + ms * MS;
    while (vnow < end) {
        eng_pump(vnow);
        vnow += 4 * MS;
    }
}
static void test_stuck_notes(void)
{
    /* 1. following the MPC, the clock stops with no Stop (cable out): every note ends within about 300 ms */
    fresh();
    eng_set(F_CLOCK, CLK_EXT, vnow);
    setup_rig();
    eng_midi_clock(0xFA, vnow);
    run_external(3000, 100, 0);
    quiet(400);
    check_no_stuck("followed clock gone, no Stop");
    {
        int before = nlog;
        quiet(1000);
        CHECK(nlog == before, "nothing more once the notes are ended (%d messages)", nlog - before);
        run_external(2000, 100, 0);              /* the clock comes back: the band goes on */
        CHECK(count(0x90, -1) > 0 && nlog > before, "the band plays on when the clock comes back");
        eng_midi_clock(0xFC, vnow);
        check_no_stuck("clock back, then Stop");
    }
    /* 2. the clock mode changed while playing: the transport stops and nothing is left on */
    fresh();
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    setup_rig();
    eng_play(1, vnow);
    run_internal(2500);
    eng_set(F_CLOCK, CLK_EXT, vnow);
    quiet(500);
    check_no_stuck("Send clock -> Follow MPC while playing");
    CHECK(count_rt(0xFC) == 1, "a Stop goes out when leaving Send clock (%d)", count_rt(0xFC));
    {
        int32_t st[8];
        eng_status(st, vnow);
        CHECK(st[0] == 0, "the transport is stopped after the clock mode changes");
    }
    fresh();
    eng_set(F_CLOCK, CLK_INT, vnow);
    setup_rig();
    eng_play(1, vnow);
    run_internal(2500);
    eng_set(F_CLOCK, CLK_EXT, vnow);
    check_no_stuck("Internal -> Follow MPC while playing");
    /* 3. following, the MPC's Stop ends the arp's note at once, with no clock after it */
    fresh();
    eng_set(F_CLOCK, CLK_EXT, vnow);
    eng_set(F_KEYS_CHAN, 4, vnow);
    eng_set(F_ARP_ON, 1, vnow);
    eng_set(F_ARP_RATE, RATE_4, vnow);           /* quarter notes, held half a beat */
    eng_arp_press(60);
    eng_arp_press(64);
    eng_midi_clock(0xFA, vnow);
    run_external(1100, 120, 0);                  /* the last quarter has just started: its note is on */
    {
        int i, on = 0;
        for (i = 0; i < nlog; i++)
            if (log_[i].n == 3 && log_[i].m[0] == 0x94)
                on += log_[i].m[2] ? 1 : 0;
        CHECK(on >= 3, "arp notes while following (%d)", on);
    }
    eng_midi_clock(0xFC, vnow);
    check_no_stuck("arp, the MPC's Stop");
}

/* Round 1 (0.2.2): review findings 7, 8, 10, 13, 14 */
static void test_review_fixes(void)
{
    int i, j, k, bad, n, d0, d1;
    int64_t tick, t0;
    /* 7: following, two ticks in one USB packet (the same time) keep the tick length; app at 60, MPC at 180 */
    fresh();
    eng_set(F_TEMPO, 60, vnow);
    eng_set(F_CLOCK, CLK_EXT, vnow);
    tick = 2500000000LL / 180;
    for (i = 0; i < 48; i++) {
        vnow += tick;
        eng_pump(vnow);
        eng_midi_clock(0xF8, vnow);
        if (i % 8 == 7)                          /* now and then a tick at once after the last */
            eng_midi_clock(0xF8, vnow);
        if (i > 8 && i % 8 == 7)
            CHECK(E.ext_per > tick * 8 / 10 && E.ext_per < tick * 12 / 10, "finding 7: tick length %lld ns after two ticks at once (MPC %lld)",
                  (long long)E.ext_per, (long long)tick);
    }
    /* 8: following, everything a tick makes (its own notes too) is stamped the fixed delay or more after it arrived */
    fresh();
    eng_set(F_CLOCK, CLK_EXT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
    eng_midi_clock(0xFA, vnow);
    nlog = 0;
    run_external(4000, 100, 300000);
    for (i = 0, bad = 0, n = 0; i < nlog; i++)
        if (log_[i].n == 3 && ((log_[i].m[0] & 0xF0) == 0x90 || (log_[i].m[0] & 0xF0) == 0x80)) {
            n++;
            bad += log_[i].t < log_[i].at + EXT_OUT_DELAY_NS;
        }
    CHECK(n > 20 && bad == 0, "finding 8: %d of %d notes stamped less than the fixed delay after their tick", bad, n);
    /* 10: after a stall of 250 ms the clock's ticks and the generators' subticks are still in step */
    fresh();
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_play(1, vnow);
    run_internal(1500);
    d0 = (int)((E.sub_n - (uint32_t)g.pos) & 3u);
    vnow += 250 * MS;                            /* the thread held up */
    run_internal(1500);
    d1 = (int)((E.sub_n - (uint32_t)g.pos) & 3u);
    CHECK(d0 == d1, "finding 10: after a stall the clock's tick phase moved from %d to %d against the generators", d0, d1);
    eng_play(0, vnow);
    check_no_stuck("stall");
    /* 13: Cut-A-Dor, Space 70 and hats in 16ths: no closed hat in the half bars Space clears (bars 5-8 of 8) */
    for (k = 0; k < CAD_NSTYLES; k++) {
        fresh();
        eng_set(F_CLOCK, CLK_INT, vnow);
        eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
        eng_set(F_PART(GP_DRUMS, PF_CHAN), 3, vnow);
        eng_set(F_PART(GP_DRUMS, PF_MODE), DM_CAD0 + k, vnow);
        eng_set(F_FILL_EVERY, 1, vnow);
        eng_set(F_SPACE, 70, vnow);
        eng_set(F_HAT_DENS, 3, vnow);
        eng_play(1, vnow);
        run_internal(16100);
        eng_play(0, vnow);
        t0 = -1;
        for (i = 0; i < nlog && t0 < 0; i++)
            if (log_[i].n == 3 && log_[i].m[0] == 0x93 && log_[i].m[1] == 36 && log_[i].m[2])
                t0 = log_[i].t;              /* the first kick: bar 1, beat 1 */
        for (i = 0, bad = 0; i < nlog; i++)
            if (log_[i].n == 3 && log_[i].m[0] == 0x93 && log_[i].m[1] == 43 && log_[i].m[2] && t0 >= 0) {
                int64_t sx = (log_[i].t - t0) * 2 / (125 * MS);   /* in 32nds at 120 BPM */
                int bar = (int)(sx / 32), half = (int)(sx % 32);
                bad += bar % 8 >= 4 && half >= 17 && half <= 29;   /* (31: the next bar's first hat, a little early) */
            }
        CHECK(t0 >= 0 && bad == 0, "finding 13: %s, %d closed hats in the gaps Space leaves", CAD_NAME[k], bad);
    }
    /* 14: bass locked to the kick in Grids and Turing: every bass note has a kick with it */
    for (k = 0; k < 2; k++)
        for (j = 0; j < 4; j++) {
            run_band(j * 7, 11 + j, F_PART(GP_DRUMS, PF_MODE), k ? DM_TURING : DM_GRIDS, F_COUPLE, 3);
            for (i = 0, bad = 0, n = 0; i < nlog; i++)
                if (log_[i].n == 3 && log_[i].m[0] == 0x90 && log_[i].m[2]) {
                    int q, hit = 0;
                    n++;
                    for (q = 0; q < nlog && !hit; q++)
                        hit = log_[q].n == 3 && log_[q].m[0] == 0x93 && log_[q].m[1] == 36 && log_[q].m[2] &&
                              llabs(log_[q].t - log_[i].t) < 40 * MS;
                    bad += !hit;
                }
            CHECK(n > 0 && bad == 0, "finding 14: %s, %s: %d of %d bass notes have no kick under them", k ? "Turing" : "Grids",
                  gen_style_name(j * 7), bad, n);
        }
    printf("review fixes 7, 8, 10, 13, 14: ok\n");
}

static void test_panic(void)
{
    fresh();
    eng_panic(vnow);
    /* (0.3.2: no Reset All Controllers on the Tanzbär's channel, where the drums are by default) */
    CHECK(count(0xB0, -1) == 47 && count(0xE0, -1) == 16, "panic: CC 123, 120 on 16 channels, 121 on 15, bend on 16 (%d, %d)",
          count(0xB0, -1), count(0xE0, -1));
}

/* 0.3.0: Chopped and screwed's last bar replays its first half; the 42 styles' metadata is complete */
static void test_styles_030(void)
{
    int i, a = 0, b = 0, bad = 0;
    int64_t t0, bar;
    static int64_t ta[64], tb[64];
    static uint8_t na[64], nb[64];
    for (i = 0; i < GEN_NSTYLES; i++) {
        int lo, hi;
        gen_style_bpm(i, &lo, &hi);
        CHECK(lo >= 50 && hi > lo && gen_style_ref(i)[0] && gen_style_name(i)[0], "style %d metadata incomplete", i);
    }
    CHECK(!gen_style_tanz(GS_WUTANG) && gen_style_tanz(GS_MEMPHIS) && !gen_style_tanz(GS_BIGBEAT),
          "Tanzbar flags");
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, GS_CHOPPED, vnow);
    eng_set(F_PHRASE, 0, vnow);                  /* a one-bar phrase: every bar is its last */
    eng_set(F_FEEL, 0, vnow);
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_play(1, vnow);
    run_internal(6000);
    eng_play(0, vnow);
    bar = 2000 * MS;                             /* 4/4 at 120 */
    for (i = 0, t0 = -1; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2]) {
            if (t0 < 0)
                t0 = log_[i].t + bar;            /* the second bar on */
            if (log_[i].t < t0 - 5 * MS)         /* (hits on the beat may be pushed a little early) */
                continue;
            if (log_[i].t < t0 + bar / 2 - 5 * MS && a < 64)
                ta[a] = log_[i].t - t0, na[a++] = log_[i].m[1];
            else if (log_[i].t < t0 + bar - 5 * MS && b < 64)
                tb[b] = log_[i].t - t0 - bar / 2, nb[b++] = log_[i].m[1];
        }
    if (getenv("CHOPDBG")) for (i = 0; i < 64 && (i < a || i < b); i++)
        printf("%2d  %3d %8lld   %3d %8lld\n", i, i < a ? na[i] : 0, i < a ? (long long)ta[i] / 1000 : 0, i < b ? nb[i] : 0, i < b ? (long long)tb[i] / 1000 : 0);
    for (i = 0; i < a && i < b; i++)
        bad += na[i] != nb[i] || ta[i] - tb[i] > MS || tb[i] - ta[i] > MS;
    CHECK(a > 2 && a == b && !bad, "chop: first half %d notes, second %d, %d differ", a, b, bad);
}

/* 0.3.1: Song Position Pointer and Continue when following, the output delay trim, the fuller panic */
static int64_t spp_tick;
static void spp_ticks(int n)
{
    while (n-- > 0) {
        vnow += spp_tick;
        eng_pump(vnow);
        eng_midi_clock(0xF8, vnow);
    }
}
static int spp_take(int64_t mark, uint8_t *nv, int64_t *tt, int cap)   /* drum note-ons after mark */
{
    int i, k = 0;
    for (i = 0; i < nlog && k < cap; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && log_[i].at > mark) {
            nv[k * 2] = log_[i].m[1];
            nv[k * 2 + 1] = log_[i].m[2];
            tt[k++] = log_[i].t - mark;
        }
    return k;
}
static void spp_setup(void)
{
    fresh();
    eng_set(F_TEMPO, 100, vnow);
    eng_set(F_CLOCK, CLK_EXT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
}
static void test_qol_031(void)
{
    static const int POS[] = {0, 5, 16, 37, 70, 131};
    static uint8_t ra[512], rb[512];
    static int64_t ta[256], tb[256];
    int i, j, na, nb, bad, n;
    int64_t mark;
    spp_tick = 2500000000LL / 100;
    for (j = 0; j < (int)(sizeof POS / sizeof POS[0]); j++) {
        int p = POS[j];
        spp_setup();                             /* the reference: played from the top to the position */
        eng_midi_clock(0xFA, vnow);
        spp_ticks(p * 6);
        mark = vnow;
        spp_ticks(96);
        na = spp_take(mark, ra, ta, 256);
        spp_setup();                             /* Start, a while, Stop, SPP, Continue */
        eng_midi_clock(0xFA, vnow);
        spp_ticks(40);
        eng_midi_clock(0xFC, vnow);
        check_no_stuck("spp stop");
        eng_midi_spp(p, vnow);
        eng_midi_clock(0xFB, vnow);
        CHECK(gen_bar() == (int)((unsigned)p / 16u % (unsigned)gen_phrase_bars()) && gen_step() == p % 16,
              "spp %d: at bar %d step %d", p, gen_bar(), gen_step());
        mark = vnow;
        spp_ticks(96);
        nb = spp_take(mark, rb, tb, 256);
        for (i = 0, bad = 0; i < na && i < nb; i++)
            bad += ra[i * 2] != rb[i * 2] || ra[i * 2 + 1] != rb[i * 2 + 1] || ta[i] != tb[i];
        CHECK(na > 4 && na == nb && !bad, "spp %d: from the top %d notes, after Continue %d, %d differ", p, na, nb, bad);
        eng_midi_clock(0xFC, vnow);
        check_no_stuck("spp end");
    }
    /* Continue with no SPP goes on where Stop left it */
    spp_setup();
    eng_midi_clock(0xFA, vnow);
    spp_ticks(6 * 20);
    eng_midi_clock(0xFC, vnow);
    eng_midi_clock(0xFB, vnow);
    CHECK(gen_bar() == 1 % gen_phrase_bars() && gen_step() == 4, "continue: at bar %d step %d", gen_bar(), gen_step());
    eng_midi_clock(0xFC, vnow);
    /* Start after an SPP starts from the top */
    eng_midi_spp(70, vnow);
    eng_midi_clock(0xFA, vnow);
    CHECK(gen_bar() == 0 && gen_step() == 0, "start after spp: at bar %d step %d", gen_bar(), gen_step());
    eng_midi_clock(0xFC, vnow);
    /* the output delay trim moves everything a tick makes */
    for (j = 0; j < 2; j++) {
        int d = j ? 17 : 0;
        spp_setup();
        eng_set(F_OUT_DELAY, d, vnow);
        eng_midi_clock(0xFA, vnow);
        nlog = 0;
        spp_ticks(48);
        for (i = 0, bad = 0, n = 0; i < nlog; i++)
            if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90) {
                n++;
                bad += log_[i].t < log_[i].at + d * MS;
            }
        CHECK(n > 4 && !bad, "delay %d ms: %d of %d notes early", d, bad, n);
        eng_midi_clock(0xFC, vnow);
    }
    CHECK(eng_get(F_OUT_DELAY) == 17, "delay setting kept");
    eng_set(F_OUT_DELAY, 99, vnow);
    CHECK(eng_get(F_OUT_DELAY) == 40, "delay clamped to 40 ms");
    /* panic: CC 123, 120, 121 and bend centred on every channel */
    nlog = 0;
    eng_panic(vnow);
    for (i = 0, n = 0; i < nlog; i++)
        n += log_[i].n == 3 && (((log_[i].m[0] & 0xF0) == 0xB0 && (log_[i].m[1] == 123 || log_[i].m[1] == 120 || log_[i].m[1] == 121)) ||
                                ((log_[i].m[0] & 0xF0) == 0xE0 && log_[i].m[1] == 0 && log_[i].m[2] == 64));
    CHECK(n == 63, "panic: %d of 63 reset messages (no CC 121 to the Tanzbar)", n);
    printf("0.3.1: song position (6 positions), continue, start, output delay, panic ok\n");
}

/* 0.3.2: the melodic cowbell: a tune CC 30-100 ms before every cowbell hit, from the table, nothing when off */
static void test_bell_032(void)
{
    static const uint8_t TAB[12] = {42, 49, 57, 67, 81, 255, 4, 9, 15, 21, 28, 35};   /* the Tanzbär's, from C */
    int i, j, k, n, bad, ccs, on;
    for (on = 0; on < 2; on++) {
        fresh();
        eng_set(F_TEMPO, 120, vnow);
        eng_set(F_STYLE, GS_MEMPHIS, vnow);
        eng_set(F_CLOCK, CLK_INT_OUT, vnow);
        eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
        eng_bell_table(84, TAB);
        eng_set(F_BELL, on, vnow);
        eng_play(1, vnow);
        run_internal(8000);
        eng_play(0, vnow);
        for (i = 0, n = 0, bad = 0, ccs = 0; i < nlog; i++) {
            if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0xB0 && log_[i].m[1] == 84) {
                ccs++;
                for (k = 0; k < 12 && TAB[k] != log_[i].m[2]; k++)
                    ;
                bad += k == 12 || TAB[k] > 127;
            }
            if (on && log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && log_[i].m[1] == 45 &&
                log_[i].t > log_[0].t + 2000 * MS) {
                int64_t best = -1;
                for (j = 0; j < nlog; j++)
                    if (log_[j].n == 3 && (log_[j].m[0] & 0xF0) == 0xB0 && log_[j].m[1] == 84 && log_[j].t <= log_[i].t &&
                        (log_[j].m[0] & 15) == (log_[i].m[0] & 15) && log_[j].t > best)
                        best = log_[j].t;
                n++;
                bad += best < 0 || log_[i].t - best < 30 * MS || log_[i].t - best > 100 * MS;
            }
        }
        if (on)
            CHECK(n > 8 && ccs >= n && !bad, "bell: %d cowbell hits, %d tune CCs, %d wrong", n, ccs, bad);
        else
            CHECK(ccs == 0, "bell off: %d tune CCs", ccs);
    }
    printf("0.3.2: melodic cowbell ok\n");
}

/* 0.3.3: batch [D]'s written bell lines */
static void test_bell_lines_033(void)
{
    static const uint8_t TAB[12] = {42, 49, 57, 67, 81, 255, 4, 9, 15, 21, 28, 35};
    static const int ST[4] = {GS_BELLFUNK, GS_MIAMIBELL, GS_DETBELL, GS_AFROBELL};
    static const int FUNK[2][6] = {{1, 1, 3, 1, 4, 3}, {1, 1, 3, 5, 4, 7}};
    static const int FSTEP[6] = {0, 3, 6, 8, 11, 13};
    int i, j, k, r, bad, n, li;
    fresh();
    eng_set(F_STYLE, GS_BELLFUNK, vnow);
    li = bell_line_of(GS_BELLFUNK);
    for (bad = 0, i = 0; i < 2; i++)                     /* as written */
        for (j = 0; j < 6; j++)
            bad += bell_deg(li, (uint32_t)i, FSTEP[j]) != FUNK[i][j];
    CHECK(li >= 0 && !bad, "bell funk: %d degrees not as written", bad);
    eng_set(F_STYLE, GS_AFROBELL, vnow);
    li = bell_line_of(GS_AFROBELL);
    CHECK(bell_deg(li, 2, 14) == 5 && bell_deg(li, 3, 14) == 7 && bell_deg(li, 3, 12) == 1 && bell_deg(li, 3, 0) == 1,
          "afro-funk: fifth, b7 every 4th bar, root on strong hits");
    for (k = 0; k < 4; k++) {                            /* Mutate: at most one note a bar, never the first */
        int moved = 0, firsts = 0, many = 0;
        eng_set(F_STYLE, ST[k], vnow);
        li = bell_line_of(ST[k]);
        for (r = 0; r < 96; r++) {
            int diff = 0, base[16];
            eng_set(F_MUTATE, 0, vnow);
            for (j = 0; j < 16; j++)
                base[j] = bell_deg(li, (uint32_t)r, j);
            eng_set(F_MUTATE, 8, vnow);
            for (j = 0; j < 16; j++)
                if (BELL_LINES[li].bar[r & 1][j] != '.' && bell_deg(li, (uint32_t)r, j) != base[j]) {
                    diff++;
                    firsts += j == 0;
                }
            moved += diff > 0;
            many += diff > 1;
        }
        CHECK(moved > 10 && !firsts && !many, "style %d mutate: %d bars moved, %d firsts, %d bars with more", ST[k], moved,
              firsts, many);
    }
    eng_set(F_MUTATE, 0, vnow);
    for (k = 0; k < 4; k++)                              /* in the app: C and F minor, CCs from the line, in time */
        for (r = 0; r < 2; r++) {
            int64_t t0 = -1, bar = 2000 * MS, best;
            fresh();
            eng_set(F_TEMPO, 120, vnow);
            eng_set(F_STYLE, ST[k], vnow);
            eng_set(F_ROOT, r ? 5 : 0, vnow);
            eng_set(F_MINOR, 1, vnow);
            eng_set(F_CLOCK, CLK_INT_OUT, vnow);
            eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
            eng_bell_table(84, TAB);
            eng_set(F_BELL, 1, vnow);
            eng_play(1, vnow);
            run_internal(8000);
            eng_play(0, vnow);
            li = bell_line_of(ST[k]);
            for (i = 0, n = 0, bad = 0; i < nlog; i++) {
                int64_t rel;
                int b, step, want;
                if (!(log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && log_[i].m[1] == 45))
                    continue;
                if (t0 < 0)
                    t0 = log_[i].t;
                rel = log_[i].t - t0 + 30 * MS;
                b = (int)(rel / bar);
                step = (int)(rel % bar / (bar / 16));
                if (b < 1)
                    continue;
                for (j = 0, best = -1; j < nlog; j++)
                    if (log_[j].n == 3 && (log_[j].m[0] & 0xF0) == 0xB0 && log_[j].m[1] == 84 && log_[j].t <= log_[i].t &&
                        log_[j].t > (best < 0 ? -1 : log_[best].t))
                        best = j;
                want = bell_val((g.c->root + scale_semis(bell_deg(li, (uint32_t)b, step))) % 12);
                n++;
                bad += best < 0 || log_[i].t - log_[best].t < 30 * MS || log_[i].t - log_[best].t > 100 * MS ||
                       log_[best].m[2] != want || want == 255;
            }
            CHECK(n > 12 && !bad, "style %d key %s: %d bell hits, %d wrong", ST[k], r ? "F" : "C", n, bad);
        }
    printf("0.3.3: bell lines ok\n");
}

/* 0.3.4: the pocket option: off leaves the drums as they were; on moves them by the pocket's offsets. 0.18.0: the
 * snare and the clap stay where they are in Dilla and Soulquarians, whose own place for them is the style */
static void pocket_style(int style, int keeps)
{
    static uint8_t na[512], nb[512];
    static int64_t ta[512], tb[512];
    int on, i, n[2] = {0, 0}, moved = 0, same = 1, late, still;
    for (on = 0; on < 2; on++) {
        fresh();
        eng_set(F_TEMPO, 120, vnow);
        eng_set(F_STYLE, style, vnow);
        eng_set(F_CLOCK, CLK_INT_OUT, vnow);
        eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
        eng_set(F_POCKET, on, vnow);
        eng_play(1, vnow);
        run_internal(4000);
        eng_play(0, vnow);
        for (i = 0; i < nlog && n[on] < 512; i++)
            if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2]) {
                (on ? nb : na)[n[on]] = log_[i].m[1];
                (on ? tb : ta)[n[on]++] = log_[i].t;
            }
    }
    {                                                    /* (moved hits may swap places: compare note by note) */
        int64_t sa[128] = {0}, sb[128] = {0};
        int ca[128] = {0}, cb[128] = {0};
        for (i = 0; i < n[0]; i++)
            ca[na[i]]++, sa[na[i]] += ta[i];
        for (i = 0; i < n[1]; i++)
            cb[nb[i]]++, sb[nb[i]] += tb[i];
        for (i = 0; i < 128; i++) {
            same &= ca[i] == cb[i];
            moved += sa[i] != sb[i];
        }
        late = sb[37] > sa[37];                          /* the backbeat snares sit later */
        still = ca[37] > 0 && sb[37] == sa[37] && sb[41] == sa[41];
    }
    CHECK(n[0] == n[1] && same && moved >= (keeps ? 1 : 3) && (keeps ? still : late),
          "pocket, style %d: %d / %d notes, same notes %d, %d lanes moved, snares late %d, still %d", style,
          n[0], n[1], same, moved, late, still);
    eng_set(F_POCKET, 0, vnow);
}
static void test_pocket_034(void)
{
    pocket_style(GS_QUINCY, 0);
    pocket_style(GS_DILLA, 1);
    pocket_style(GS_SOULQ, 1);
    printf("0.3.4: pocket ok\n");
}

/* 0.3.5: the Simmons lanes' bar rules (with the Simmons in the drum set) */
static void zap_steps(int style, int lane_note_v, uint16_t out[8])
{
    int i, b, st;
    int64_t t0 = -1, bar = 2000 * MS;
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_DSET, DS_ALL, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);                       /* (no fills: just the grids) */
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_play(1, vnow);
    run_internal(17000);
    eng_play(0, vnow);
    for (i = 0; i < 8; i++)
        out[i] = 0;
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2]) {
            if (t0 < 0)
                t0 = log_[i].t;
            if (log_[i].m[1] != lane_note_v)
                continue;
            b = (int)((log_[i].t - t0 + 30 * MS) / bar);
            st = (int)((log_[i].t - t0 + 30 * MS) % bar / (bar / 16));
            if (b < 8)
                out[b] |= (uint16_t)(1u << st);
        }
}
static void test_zaps_035(void)
{
    uint16_t z[8];
    int b, bad;
    zap_steps(GS_ELECTRO, E.g.lane_note[L_SIM1], z);
    for (b = 0, bad = 0; b < 8; b++)
        bad += z[b] != (b % 4 == 3 ? (1u << 2 | 1u << 10 | 1u << 12 | 1u << 14 | 1u << 15) : 1u << 14);
    CHECK(!bad, "electro zaps: %04x %04x %04x %04x", z[0], z[1], z[2], z[3]);
    zap_steps(GS_ITALO, E.g.lane_note[L_SIM1], z);
    for (b = 0, bad = 0; b < 8; b++)
        bad += (z[b] != 0) != (b % 2 == 1);
    CHECK(!bad, "italo zaps in bars 2 and 4 only: %04x %04x %04x %04x", z[0], z[1], z[2], z[3]);
    zap_steps(GS_GATED, E.g.lane_note[L_SIM2], z);
    for (b = 0, bad = 0; b < 8; b++)
        bad += (z[b] != 0) != (b % 4 == 3);
    CHECK(!bad, "gated noise in every 4th bar only: %04x %04x %04x %04x", z[0], z[1], z[2], z[3]);
    printf("0.3.5: zap rules ok\n");
}

/* 0.3.6: LA beats' pump (CC 11 on the chord channel dips on each kick, back to 127 by the next 8th) and harp run
 * (the arp's eight 32nds up two octaves on the phrase's first beat only); neither in another style */
static void brk_run(int style)
{
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);                       /* (no fills) */
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_CHORD, PF_ON), 1, vnow);
    eng_set(F_PART(GP_ARP, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);         /* (each on its own channel) */
    eng_set(F_PART(GP_CHORD, PF_CHAN), 1, vnow);
    eng_set(F_PART(GP_ARP, PF_CHAN), 2, vnow);
    eng_play(1, vnow);
    run_internal(17000);
    eng_play(0, vnow);
}
static void test_brk_036(void)
{
    int i, j, b, kicks = 0, lows = 0, near = 0, back = 0, cc11 = 0, bad = 0, run[8], last[8];
    int cch, ach, kn = E.g.lane_note[L_KICK], kch;
    int64_t t0 = -1, bar = 2000 * MS, t32 = 2000 * MS / 32;
    brk_run(GS_LABEATS);
    cch = E.g.part[GP_CHORD].chan, ach = E.g.part[GP_ARP].chan, kch = E.g.part[GP_DRUMS].chan;
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && t0 < 0)
            t0 = log_[i].t;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        if (m->n != 3)
            continue;
        if ((m->m[0] & 0xF0) == 0x90 && m->m[2] && m->m[1] == kn && (m->m[0] & 15) == kch && m->t - t0 < 8 * bar)
            kicks++;
        if ((m->m[0] & 0xF0) == 0xB0 && m->m[1] == 11) {
            CHECK((m->m[0] & 15) == cch, "pump CC 11 on channel %d, not the chord part's %d", m->m[0] & 15, cch);
            if (m->m[2] != 40 || m->t - t0 >= 8 * bar)
                continue;
            lows++;
            for (j = 0; j < nlog; j++)                   /* a kick at the same time */
                if (log_[j].n == 3 && (log_[j].m[0] & 0xF0) == 0x90 && log_[j].m[2] && log_[j].m[1] == kn &&
                    (log_[j].m[0] & 15) == kch && llabs(log_[j].t - m->t) <= 2 * MS) {
                    near++;
                    break;
                }
            for (j = i + 1; j < nlog; j++)               /* and back up by the next 8th */
                if (log_[j].n == 3 && log_[j].m[0] == m->m[0] && log_[j].m[1] == 11) {
                    if (log_[j].m[2] == 127 && log_[j].t - m->t <= 2000 * MS / 8 + 2 * MS)
                        back++;
                    if (log_[j].m[2] == 127 || log_[j].m[2] == 40)
                        break;
                }
        }
    }
    CHECK(kicks > 16 && lows == kicks && near == lows && back == lows,
          "pump: %d kicks, %d dips, %d with a kick, %d back to 127 in time", kicks, lows, near, back);
    for (b = 0; b < 8; b++)
        run[b] = 0, last[b] = -1;
    for (i = 0; i < nlog; i++) {                         /* the arp's notes in beat 1 of each bar, 32nds apart, rising */
        const msg_t *m = &log_[i];
        int64_t at;
        if (m->n != 3 || (m->m[0] & 0xF0) != 0x90 || !m->m[2] || (m->m[0] & 15) != ach)
            continue;
        at = m->t - t0 + 5 * MS;
        b = (int)(at / bar);
        if (b >= 8 || at % bar >= bar / 4)
            continue;
        if (b % 4 == 0 && ((last[b] >= 0 && m->m[1] <= last[b]) || llabs(at % bar - 5 * MS - run[b] * t32) > 3 * MS))
            bad++;
        last[b] = m->m[1];
        run[b]++;
    }
    CHECK(run[0] == 8 && run[4] == 8 && run[1] <= 4 && run[2] <= 4 && run[3] <= 4 && run[5] <= 4,
          "harp runs: %d %d %d %d %d %d notes in beat 1", run[0], run[1], run[2], run[3], run[4], run[5]);
    CHECK(!bad, "harp run: %d notes not 32nds apart or not rising", bad);
    nlog = 0;                                            /* leaving the pump: CC 11 back to 127 at once */
    eng_set(F_STYLE, GS_DILLA, vnow);
    CHECK(nlog == 1 && log_[0].m[0] == (0xB0 | cch) && log_[0].m[1] == 11 && log_[0].m[2] == 127,
          "leaving LA beats: %d messages", nlog);
    brk_run(GS_DILLA);
    for (i = 0; i < 8; i++)
        run[i] = 0;
    t0 = -1;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        if (m->n != 3)
            continue;
        if ((m->m[0] & 0xF0) == 0x90 && m->m[2] && t0 < 0)
            t0 = m->t;
        cc11 += (m->m[0] & 0xF0) == 0xB0 && m->m[1] == 11;
        if ((m->m[0] & 0xF0) == 0x90 && m->m[2] && (m->m[0] & 15) == ach && t0 >= 0 && m->t - t0 + 5 * MS < 8 * bar &&
            (m->t - t0 + 5 * MS) % bar < bar / 4)
            run[(m->t - t0 + 5 * MS) / bar]++;
    }
    for (b = 0, bad = 0; b < 8; b++)
        bad += run[b] > 4;                               /* (an arp step and its ratchet: no run) */
    CHECK(!cc11 && !bad, "Dilla: %d CC 11, %d bars with a run", cc11, bad);
    printf("0.3.6: pump and harp run ok\n");
}

/* 0.3.7: the HSE filter sweep: the chord part's cutoff over 16 bars falls to its low at the phrase boundary and
 * climbs to the middle; none in another style; restored when the style is left */
static int hse_cc[20];
static int hse_pocket;
static void hse_run(int style, int cc, int ch)
{
    int i, b;
    int64_t t0 = -1, bar = 2000 * MS;
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_CHORD, PF_ON), 1, vnow);
    eng_set(F_PART(GP_CHORD, PF_CHAN), ch, vnow);
    eng_set(F_POCKET, hse_pocket, vnow);
    eng_play(1, vnow);
    run_internal(33000);
    eng_play(0, vnow);
    for (i = 0; i < 20; i++)
        hse_cc[i] = -1;
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && t0 < 0)
            t0 = log_[i].t;
    for (i = 0; i < nlog; i++) {                         /* the first CC of each bar (on its downbeat) */
        const msg_t *m = &log_[i];
        if (m->n != 3 || m->m[0] != (0xB0 | ch) || m->m[1] != cc || t0 < 0)
            continue;
        b = (int)((m->t - t0 + 20 * MS) / bar);
        if (b < 20 && hse_cc[b] < 0 && (m->t - t0 + 20 * MS) % bar < 40 * MS)
            hse_cc[b] = m->m[2];
    }
}
static void test_hse_037(void)
{
    int rest, cc = gen_sweep_cc(&rest), b, ok = 1, any = 0;
    hse_run(GS_FRENCH, cc, 1);
    for (b = 0; b < 16; b++)
        ok &= hse_cc[b] >= 0;
    CHECK(ok, "sweep: a CC %d on every downbeat (bar 0 %d, 8 %d, 15 %d)", cc, hse_cc[0], hse_cc[8], hse_cc[15]);
    for (b = 1; b <= 8; b++)
        ok &= hse_cc[b] > hse_cc[b - 1];
    for (b = 9; b < 16; b++)
        ok &= hse_cc[b] < hse_cc[b - 1];
    CHECK(ok && hse_cc[0] < 40 && hse_cc[8] > 100 && hse_cc[16] == hse_cc[0],
          "sweep shape: %d %d %d %d %d", hse_cc[0], hse_cc[4], hse_cc[8], hse_cc[12], hse_cc[16]);
    nlog = 0;
    eng_set(F_STYLE, GS_DILLA, vnow);
    CHECK(nlog == 1 && log_[0].m[0] == 0xB1 && log_[0].m[1] == cc && log_[0].m[2] == rest,
          "leaving French touch: %d messages", nlog);
    hse_run(GS_DUBTECH, cc, 1);
    CHECK(hse_cc[0] >= 0 && hse_cc[8] > hse_cc[0] && hse_cc[8] < 100, "Dub techno: %d %d", hse_cc[0], hse_cc[8]);
    for (hse_pocket = 1, b = 0; b < 2; b++) {           /* with the pocket on too: notes and the sweep */
        int notes = 0, i;
        hse_run(b ? GS_DUBTECH : GS_FRENCH, cc, 1);
        for (i = 0; i < nlog; i++)
            notes += log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2];
        CHECK(notes > 200 && hse_cc[0] >= 0 && hse_cc[8] > hse_cc[0], "pocket on, style %d: %d notes", b, notes);
    }
    hse_pocket = 0;
    hse_run(GS_DILLA, cc, 1);
    for (b = 0; b < 16; b++)
        any += hse_cc[b] >= 0 && b > 0 && hse_cc[b] != hse_cc[b - 1];
    CHECK(any < 4, "Dilla: %d bars with a moving cutoff on the downbeat", any);
    printf("0.3.7: filter sweep ok\n");
}

/* 0.3.8: Jungle's break edits (bars after the phrase's first differ from the grid's bar, the first is left as it
 * is) and Dubstep's wobble (CC on the bass channel only in Dubstep; restored when the style is left) */
static void bas_run(int style)
{
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);                       /* (no fills) */
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_CHAN), 3, vnow);
    eng_play(1, vnow);
    run_internal(17000);
    eng_play(0, vnow);
}
static uint32_t bas_bar_sig(int b, int64_t t0, int ch)  /* the bar's drum notes: which, where (16ths), as a hash */
{
    uint32_t h = 2166136261u;
    int i;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        int64_t at = m->t - t0 + 5 * MS;
        if (m->n == 3 && m->m[0] == (0x90 | ch) && m->m[2] && at >= b * 2000 * MS && at < (b + 1) * 2000 * MS)
            h = (h ^ (uint32_t)(m->m[1] * 64 + (int)((at % (2000 * MS)) / (125 * MS)))) * 16777619u;
    }
    return h;
}
static void test_bas_038(void)
{
    int i, b, edited = 0, wob = 0, other = 0, rest, cc = gen_wobble_cc(&rest);
    int64_t t0 = -1;
    uint32_t first;
    bas_run(GS_JUNGLE);
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && t0 < 0)
            t0 = log_[i].t;
    first = bas_bar_sig(0, t0, 9);
    CHECK(first == bas_bar_sig(4, t0, 9), "Jungle: the phrase's first bars (1 and 5) differ: edited");
    for (b = 1; b < 8; b++)
        if (b != 4)
            edited += bas_bar_sig(b, t0, 9) != first;
    CHECK(edited == 6, "Jungle: %d of the 6 other bars edited", edited);
    for (i = 0; i < nlog; i++)
        other += log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0xB0 && log_[i].m[1] == cc && (log_[i].m[0] & 15) == 3;
    CHECK(!other, "Jungle: %d wobble CCs", other);
    bas_run(GS_DUBSTEP);
    for (i = 0; i < nlog; i++)
        wob += log_[i].n == 3 && log_[i].m[0] == (0xB0 | 3) && log_[i].m[1] == cc;
    CHECK(wob >= 8 * 40, "Dubstep: %d wobble CCs on the bass channel in 8 bars", wob);
    nlog = 0;
    eng_set(F_STYLE, GS_DILLA, vnow);
    CHECK(nlog == 1 && log_[0].m[0] == (0xB0 | 3) && log_[0].m[1] == cc && log_[0].m[2] == rest,
          "leaving Dubstep: %d messages", nlog);
    bas_run(GS_UKG);
    for (i = 0, other = 0; i < nlog; i++)
        other += log_[i].n == 3 && log_[i].m[0] == (0xB0 | 3) && log_[i].m[1] == cc;
    CHECK(other < 40, "UK garage: %d CCs on the bass's cutoff", other);
    printf("0.3.8: break edits and wobble ok\n");
}

/* 0.3.9: Braindance's polymeter: the closed hat, tom and claves each repeat at a length of their own (hat 10-14,
 * tom 9-11, claves 5-7) inside the phrase, and the second phrase plays the first again (all lanes line up) */
static int idm_period(const uint8_t *hit, int lo, int hi)
{
    int L, i, ok;
    for (L = lo; L <= hi; L++) {
        for (i = 0, ok = 1; i + L < 64; i++)
            ok &= hit[i] == hit[i + L];
        if (ok)
            return L;
    }
    return 0;
}
static void test_idm_039(void)
{
    static const int NOTE[3] = {43, 40, 46}, LO[3] = {10, 9, 5}, HI[3] = {14, 11, 7};
    uint8_t hit[3][128];
    int i, k, per[3], same = 1, cnt[3] = {0, 0, 0};
    int64_t t0 = -1;
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, GS_REPHLEX, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);                       /* (no fills) */
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
    eng_play(1, vnow);
    run_internal(17000);
    eng_play(0, vnow);
    memset(hit, 0, sizeof hit);
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2] && t0 < 0)
            t0 = log_[i].t;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        int st;
        if (m->n != 3 || m->m[0] != 0x99 || !m->m[2])
            continue;
        st = (int)((m->t - t0 + 62 * MS) / (125 * MS));
        for (k = 0; k < 3; k++)
            if (m->m[1] == NOTE[k] && st < 128)
                hit[k][st] = 1, cnt[k]++;
    }
    for (k = 0; k < 3; k++) {
        per[k] = idm_period(hit[k], LO[k], HI[k]);
        for (i = 0; i < 64; i++)
            same &= hit[k][i] == hit[k][i + 64];
    }
    CHECK(per[0] && per[1] && per[2], "polymeter: lengths hat %d, tom %d, claves %d (hits %d %d %d)", per[0], per[1],
          per[2], cnt[0], cnt[1], cnt[2]);
    CHECK(same, "polymeter: the second phrase differs from the first");
    CHECK(cnt[0] > 32 && cnt[1] > 16 && cnt[2] > 32, "polymeter: hits %d %d %d", cnt[0], cnt[1], cnt[2]);
    CHECK(per[0] != 16 && per[1] != 16, "polymeter: lanes loop at 16");
    printf("0.3.9: polymeter ok (hat %d, tom %d, claves %d)\n", per[0], per[1], per[2]);
}

/* 0.4.0: the WLD batch plays (drums, chords and bass in every new style, the tempo range and family set) and
 * carries none of the bar effects (no CC 11, no cutoff moves beyond the parts' own) */
static void test_wld_040(void)
{
    static const int ST[5] = {GS_DANCEHALL, GS_REGGAETON, GS_REGGAETON2, GS_AFROBEAT, GS_BAILE};
    int k, i;
    for (k = 0; k < 5; k++) {
        int dr = 0, ch = 0, bs = 0, cc11 = 0, lo, hi;
        gen_style_bpm(ST[k], &lo, &hi);
        CHECK(gen_style_cat(ST[k]) == CAT_WLD && lo >= 85 && hi <= 135 && lo < hi && gen_style_tanz(ST[k]),
              "WLD style %d: family %d, %d-%d", ST[k], gen_style_cat(ST[k]), lo, hi);
        CHECK(!gen_style_pump(ST[k]) && !gen_style_sweep(ST[k]) && !gen_style_wobble(ST[k]), "WLD style %d: effects", ST[k]);
        fresh();
        eng_set(F_TEMPO, 100, vnow);
        eng_set(F_STYLE, ST[k], vnow);
        eng_set(F_CLOCK, CLK_INT_OUT, vnow);
        eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
        eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
        eng_set(F_PART(GP_CHORD, PF_ON), 1, vnow);
        eng_set(F_PART(GP_CHORD, PF_CHAN), 1, vnow);
        eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
        eng_set(F_PART(GP_BASS, PF_CHAN), 3, vnow);
        eng_play(1, vnow);
        run_internal(10000);
        eng_play(0, vnow);
        for (i = 0; i < nlog; i++) {
            const msg_t *m = &log_[i];
            if (m->n != 3)
                continue;
            dr += m->m[0] == 0x99 && m->m[2];
            ch += m->m[0] == 0x91 && m->m[2];
            bs += m->m[0] == 0x93 && m->m[2];
            cc11 += (m->m[0] & 0xF0) == 0xB0 && m->m[1] == 11;
        }
        CHECK(dr > 40 && ch > 4 && bs > 4 && !cc11, "WLD style %d: drums %d, chords %d, bass %d, CC 11 %d", ST[k], dr, ch,
              bs, cc11);
    }
    printf("0.4.0: WLD styles ok\n");
}

/* 0.4.1: the Tanzbär knobs as offsets on the style's sound (eng_tanz_mix, eng_tanz_offset) */
static void test_tanz_ofs_041(void)
{
    int s, o, ok = 1;
    fresh();
    for (s = 0; s < TANZ_NOFS; s++)
        ok &= eng_get(F_TANZ_OFS0 + s) == 0;
    CHECK(ok, "tanz offsets: not 0 by default");
    o = eng_tanz_offset(3, 19, 40);
    CHECK(o == 21, "tanz offsets: knob 40 over 19 gives %d", o);
    eng_set(F_TANZ_OFS0 + 3, o, vnow);
    CHECK(eng_get(F_TANZ_OFS0 + 3) == 21, "tanz offsets: kept %d", eng_get(F_TANZ_OFS0 + 3));
    CHECK(eng_tanz_mix(3, 60) == 81, "tanz offsets: the next style's 60 sends %d", eng_tanz_mix(3, 60));
    CHECK(eng_tanz_mix(3, 120) == 127, "tanz offsets: not clamped at 127 (%d)", eng_tanz_mix(3, 120));
    CHECK(eng_tanz_mix(4, 60) == 60 && eng_get(F_TANZ_OFS0 + 4) == 0, "tanz offsets: another slot moved");
    eng_set(F_TANZ_OFS0 + 3, -50, vnow);
    CHECK(eng_tanz_mix(3, 30) == 0, "tanz offsets: not clamped at 0 (%d)", eng_tanz_mix(3, 30));
    o = eng_tanz_offset(5, 0, 127);
    eng_set(F_TANZ_OFS0 + 5, o, vnow);
    CHECK(eng_tanz_mix(5, 0) == 127, "tanz offsets: 127 not reachable from 0 (%d)", eng_tanz_mix(5, 0));
    o = eng_tanz_offset(5, 127, 0);
    eng_set(F_TANZ_OFS0 + 5, o, vnow);
    CHECK(eng_tanz_mix(5, 127) == 0, "tanz offsets: 0 not reachable from 127 (%d)", eng_tanz_mix(5, 127));
    CHECK(eng_tanz_offset(5, 64, 300) == 63 && eng_tanz_offset(5, 64, -9) == -64, "tanz offsets: knob value not clamped");
    eng_set(F_TANZ_OFS0 + 6, 200, vnow);
    CHECK(eng_get(F_TANZ_OFS0 + 6) == 127, "tanz offsets: setting not clamped to 127 (%d)", eng_get(F_TANZ_OFS0 + 6));
    eng_set(F_TANZ_OFS0 + 6, -200, vnow);
    CHECK(eng_get(F_TANZ_OFS0 + 6) == -127, "tanz offsets: setting not clamped to -127");
    CHECK(eng_tanz_mix(TANZ_NOFS, 55) == 55 && eng_tanz_mix(-1, 55) == 55, "tanz offsets: out-of-range slot changed");
    CHECK(eng_tanz_mix(3, -1) == -1, "tanz offsets: a missing style value became %d", eng_tanz_mix(3, -1));
    CHECK(eng_get(F_RATCHET) == 0 && eng_get(F_POCKET) == 0, "tanz offsets: neighbours moved");
    eng_defaults(vnow);
    for (s = 0, ok = 1; s < TANZ_NOFS; s++)
        ok &= eng_get(F_TANZ_OFS0 + s) == 0;
    CHECK(ok, "tanz offsets: eng_defaults left offsets");
    printf("0.4.1: Tanzbär offsets ok\n");
}

/* 0.4.2: batch [A] part 1. Grime's sections (bass in bars 1-8 of 16, the lead in 9-16, a kick-and-clap stop on the
 * last beat of each half), Drum and bass's Reese slower than Dubstep's wobble, every new style plays */
static void a1_run(int style, int secs)
{
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);                       /* (no fills) */
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_CHAN), 3, vnow);
    eng_set(F_PART(GP_LEAD, PF_ON), 1, vnow);
    eng_set(F_PART(GP_LEAD, PF_CHAN), 4, vnow);
    eng_play(1, vnow);
    run_internal(secs * 1000 + 500);
    eng_play(0, vnow);
}
static void test_a1_042(void)
{
    static const int ST[4] = {GS_GRIME, GS_DNB, GS_JACK, GS_JUKE};
    int i, k, bass[16] = {0}, lead[16] = {0}, stop_ok = 1, stop_n = 0, ok = 1, rest, cc = gen_wobble_cc(&rest), reese = 0,
        dub = 0, dilla_late = 0;
    int64_t t0 = -1, bar = 2000 * MS;
    for (k = 0; k < 4; k++) {
        int dr = 0;
        a1_run(ST[k], 8);
        for (i = 0; i < nlog; i++)
            dr += log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2];
        CHECK(dr > 20 && gen_style_cat(ST[k]) >= 0, "batch [A] style %d plays %d drum notes", ST[k], dr);
    }
    a1_run(GS_GRIME, 32);
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2] && t0 < 0)
            t0 = log_[i].t;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        int64_t at = m->t - t0 + 5 * MS;
        int b = (int)(at / bar);
        if (m->n != 3 || (m->m[0] & 0xF0) != 0x90 || !m->m[2] || b >= 16)
            continue;
        if (m->m[0] == 0x93)
            bass[b]++;
        if (m->m[0] == 0x94)
            lead[b]++;
        if (m->m[0] == 0x99 && (b == 7 || b == 15) && at % bar >= 3 * bar / 4 - 20 * MS) {
            stop_n++;
            stop_ok &= m->m[1] == 36 || m->m[1] == 41;
        }
    }
    for (i = 0; i < 16; i++)
        ok &= i < 8 ? !lead[i] : !bass[i];
    CHECK(ok && bass[0] && lead[8], "Grime sections: bass %d %d, lead %d %d", bass[0], bass[8], lead[0], lead[8]);
    CHECK(stop_ok && stop_n == 4, "Grime stop: %d notes on the last beats, only kick and clap: %d", stop_n, stop_ok);
    a1_run(GS_DNB, 4);
    for (i = 0; i < nlog; i++)
        reese += log_[i].n == 3 && log_[i].m[0] == 0xB3 && log_[i].m[1] == cc;
    a1_run(GS_DUBSTEP, 4);
    for (i = 0; i < nlog; i++)
        dub += log_[i].n == 3 && log_[i].m[0] == 0xB3 && log_[i].m[1] == cc;
    CHECK(reese > 0 && reese * 3 < dub, "Reese %d CCs against Dubstep's %d", reese, dub);
    a1_run(GS_DILLA, 20);
    t0 = -1;
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && t0 < 0)
            t0 = log_[i].t;
    for (i = 0; i < nlog; i++)
        dilla_late += log_[i].n == 3 && log_[i].m[0] == 0x93 && log_[i].m[2] && log_[i].t - t0 >= 8 * bar;
    CHECK(dilla_late > 0, "Dilla's bass stops after 8 bars");
    printf("0.4.2: sections, Reese ok\n");
}

/* 0.4.3: batch [A] part 2. The four play; Boards of Canada's warble (bends within 25 cents on the chords and lead,
 * centred when the style is left); Autechre's drift (the bars keep changing and the Grids settings are left as they
 * were); Aphex's cutoff a slow drift; none of it in other styles */
static void a2_run(int style, int secs)
{
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);                       /* (no fills) */
    eng_set(F_CLOCK, CLK_INT_OUT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
    eng_set(F_PART(GP_CHORD, PF_ON), 1, vnow);
    eng_set(F_PART(GP_CHORD, PF_CHAN), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_BASS, PF_CHAN), 3, vnow);
    eng_set(F_PART(GP_LEAD, PF_ON), 1, vnow);
    eng_set(F_PART(GP_LEAD, PF_CHAN), 4, vnow);
    eng_play(1, vnow);
    run_internal(secs * 1000 + 500);
    eng_play(0, vnow);
}
static void test_a2_043(void)
{
    static const int ST[4] = {GS_APHEX, GS_BOC, GS_AUTECHRE, GS_WARP};
    int i, k, bends = 0, wide = 0, lo = 16383, hi = 0, gx, gy, distinct = 0, rest, cc = gen_wobble_cc(&rest), acid = 0;
    int64_t t0 = -1;
    uint32_t sig[16];
    for (k = 0; k < 4; k++) {
        int dr = 0;
        a2_run(ST[k], 6);
        for (i = 0; i < nlog; i++)
            dr += log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2];
        CHECK(dr > 15, "batch [A] style %d plays %d drum notes", ST[k], dr);
    }
    a2_run(GS_BOC, 8);
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        if (m->n == 3 && m->m[0] == 0xE1) {               /* (the chords: the lead may bend by itself too) */
            int v = m->m[1] | m->m[2] << 7;
            bends++;
            lo = v < lo ? v : lo, hi = v > hi ? v : hi;
            wide += v < 8192 - 8192 / 4 || v > 8192 + 8192 / 4;   /* over 25 cents even at a 1-semitone range */
        }
    }
    CHECK(bends >= 4 * 8 && !wide && hi > lo, "warble: %d bends on the chords, %d..%d", bends, lo, hi);
    nlog = 0;
    eng_set(F_STYLE, GS_DILLA, vnow);
    CHECK(nlog == 2 && log_[0].m[0] == 0xE1 && log_[0].m[2] == 64 && log_[1].m[0] == 0xE4 && log_[1].m[2] == 64,
          "leaving the warble: %d messages", nlog);
    a2_run(GS_DILLA, 4);
    for (i = 0, bends = 0; i < nlog; i++)
        bends += log_[i].n == 3 && (log_[i].m[0] == 0xE1 || log_[i].m[0] == 0xE4) && log_[i].m[1] != 0;
    CHECK(!bends, "Dilla: %d warble bends", bends);
    gx = eng_get(F_GX), gy = eng_get(F_GY);
    a2_run(GS_AUTECHRE, 16);
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2] && t0 < 0)
            t0 = log_[i].t;
    for (k = 0; k < 16; k++)
        sig[k] = bas_bar_sig(k, t0, 9);
    for (k = 1; k < 16; k++)
        distinct += sig[k] != sig[k - 1];
    CHECK(distinct >= 8, "drift: only %d of 15 bars changed", distinct);
    CHECK(eng_get(F_GX) == gx && eng_get(F_GY) == gy && eng_get(F_PART(GP_DRUMS, PF_MODE)) == 0,
          "drift: the Grids settings or the drum mode moved");
    a2_run(GS_APHEX, 4);
    for (i = 0; i < nlog; i++)
        acid += log_[i].n == 3 && log_[i].m[0] == 0xB3 && log_[i].m[1] == cc;
    CHECK(acid >= 16 && acid <= 24, "Aphex: %d cutoff CCs in about 2 bars (8 a bar)", acid);
    printf("0.4.3: warble, drift, acid cutoff ok\n");
}

/* 0.4.4: batch [B] part 1. The four play; Gqom has no hats. 0.18.0: Jersey club's kick on 1, 5, 9, 12 and 15 of the
 * 16ths (it had the last two on triplets), Ballroom's crash on 13 only */
static void test_b1_044(void)
{
    static const int ST[4] = {GS_BALLROOM, GS_JERSEY, GS_GQOM, GS_KUDURO};
    int k, i, hats = 0, crash = 0, crash_off = 0;
    unsigned kicks = 0;
    int64_t t0, bar = 2000 * MS;
    for (k = 0; k < 4; k++) {
        int dr = 0;
        a2_run(ST[k], 8);
        t0 = -1;
        for (i = 0; i < nlog; i++)
            if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2] && t0 < 0)
                t0 = log_[i].t;
        for (i = 0; i < nlog; i++) {
            const msg_t *m = &log_[i];
            int64_t at;
            if (m->n != 3 || m->m[0] != 0x99 || !m->m[2])
                continue;
            dr++;
            at = (m->t - t0) % bar;
            if (m->m[1] == 36 && ST[k] == GS_JERSEY) {
                const int64_t p = (at * 384 + bar / 2) / bar;  /* (in 384ths of the bar) */
                kicks |= (p + 3) % 24 <= 6 ? 1u << (p + 3) / 24 % 16 : 1u << 16;
            }
            if (m->m[1] == 47 && ST[k] == GS_BALLROOM) {
                const int64_t p = (at * 384 + bar / 2) / bar;
                crash += llabs(p - 288) <= 3;
                crash_off += llabs(p - 288) > 3 && (m->t - t0) / bar % 4 != 0;   /* (bar 1 of a phrase: its own crash) */
            }
            if (ST[k] == GS_GQOM)
                hats += m->m[1] == 43 || m->m[1] == 39;
        }
        CHECK(dr > 20, "batch [B] style %d plays %d drum notes", ST[k], dr);
    }
    CHECK(kicks == 0x4911u, "Jersey club's kicks: %05x, not 1, 5, 9, 12, 15", kicks);
    CHECK(crash >= 4 && !crash_off, "Ballroom's crash: %d on 13, %d elsewhere", crash, crash_off);
    CHECK(!hats, "Gqom: %d hats", hats);
    printf("0.4.4: batch [B] part 1 ok\n");
}

/* 0.4.5: batch [B] part 2 and Latin freestyle. The four play; Latin freestyle's zap only in bars 2 and 4 of every
 * 4 (its last 16th) and its noise only in bar 4 (with the Simmons in the drum set); no pump (CC 11 dips) and no
 * warble (bends off centre on the chord channel; the lead may slide by itself) in any of them */
static void test_b2_045(void)
{
    static const int ST[4] = {GS_TRIBAL, GS_GHETTOTECH, GS_CUMBIA, GS_FREESTYLE};
    uint16_t z[8], n[8];
    int k, i, b, bad = 0, fx = 0;
    for (k = 0; k < 4; k++) {
        int dr = 0, ch = 0;
        a2_run(ST[k], 8);
        for (i = 0; i < nlog; i++) {
            const msg_t *m = &log_[i];
            if (m->n == 3 && m->m[0] == 0x99 && m->m[2])
                dr++;
            if (m->n == 3 && (m->m[0] & 0xF0) == 0x90 && m->m[2] && (m->m[0] & 15) == 1)
                ch++;
            fx += m->n == 3 && m->m[0] == 0xB1 && m->m[1] == 11 && m->m[2] < 127;   /* (the reset to 127 is not) */
            fx += m->n == 3 && m->m[0] == 0xE1 && (m->m[1] || m->m[2] != 64);       /* (nor the centred bend) */
        }
        CHECK(dr > 20 && ch > 0, "style %d plays %d drum and %d chord notes", ST[k], dr, ch);
    }
    CHECK(!fx, "bar effects in the new styles: %d", fx);
    zap_steps(GS_FREESTYLE, E.g.lane_note[L_SIM1], z);
    zap_steps(GS_FREESTYLE, E.g.lane_note[L_SIM2], n);
    for (b = 0; b < 8; b++) {
        bad += z[b] != (b % 2 == 1 ? 1u << 15 : 0u);
        bad += n[b] != (b % 4 == 3 ? 1u << 12 : 0u);
    }
    CHECK(!bad, "freestyle zaps %04x %04x %04x %04x, noise %04x %04x %04x %04x", z[0], z[1], z[2], z[3], n[0], n[1],
          n[2], n[3]);
    printf("0.4.5: batch [B] part 2 and Latin freestyle ok\n");
}

/* 0.5.0: the portable core. (1) The internal clock and host-driven eng_render give the same messages at the same
 * song times (render in uneven blocks); (2) a locate from stopped, mid-sixteenth and while playing plays what the
 * song plays there; (3) the Tanzbär sound, key fallback and style tempo moved from Store.kt give what it gave */
static void core_setup(int style)
{
    int p;
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    for (p = 0; p < GEN_NPARTS; p++) {
        eng_set(F_PART(p, PF_ON), 1, vnow);
        eng_set(F_PART(p, PF_CHAN), p + 1, vnow);
    }
}
static int core_notes_only;
static int core_ons(int64_t from, int64_t to, msg_t *out, int max)   /* note-ons, CCs and bends in [from, to) */
{
    int i, n = 0;
    for (i = 0; i < nlog && n < max; i++) {
        int st = log_[i].m[0] & 0xF0;
        if (log_[i].n == 3 && log_[i].t >= from && log_[i].t < to &&
            ((st == 0x90 && log_[i].m[2]) || (!core_notes_only && (st == 0xB0 || st == 0xE0))))
            out[n++] = log_[i];
    }
    return n;
}
static int core_same(const msg_t *a, int na, int64_t ta, const msg_t *b, int nb, int64_t tb)
{
    int i, bad = na != nb;
    for (i = 0; i < na && i < nb; i++)
        bad += a[i].t - ta != b[i].t - tb || memcmp(a[i].m, b[i].m, 3) != 0;
    return bad;
}
static void test_core_050(void)
{
    static const int ST[3] = {GS_DILLA, GS_FRENCH, GS_FREESTYLE};
    static msg_t pa[20000], ra[20000], rb[20000];
    const int64_t per = 625000000LL / 120;
    const uint32_t N = 96u * 4u * 12u;           /* twelve bars */
    int k, i, n1, n2, start, bad = 0;
    for (k = 0; k < 3; k++) {
        int64_t t_start = -1, t0 = 5000 * MS;
        uint32_t pos;
        /* (1) the clock thread */
        core_setup(ST[k]);
        eng_set(F_CLOCK, CLK_INT_OUT, vnow);
        eng_play(1, vnow);
        run_internal(25000);
        for (i = 0; i < nlog; i++)
            if (log_[i].n == 1 && log_[i].m[0] == 0xFA)
                t_start = log_[i].t + MS;
        CHECK(t_start > 0, "no Start");
        n1 = core_ons(t_start, t_start + (int64_t)N * per, pa, 20000);
        /* ... and the host, in uneven blocks */
        core_setup(ST[k]);
        eng_set(F_CLOCK, CLK_INT, vnow);
        for (pos = 0; pos < N; ) {
            uint32_t blk = 1u + (pos * 7u + 13u) % 61u;
            if (pos + blk > N)
                blk = N - pos;
            eng_render(1, pos, blk, t0 + (int64_t)pos * per, per);
            pos += blk;
        }
        for (i = 0; i < nlog; i++)
            bad += log_[i].n == 1 && (log_[i].m[0] == 0xF8 || log_[i].m[0] == 0xFA);
        n2 = core_ons(t0, t0 + (int64_t)N * per, ra, 20000);
        CHECK(n1 > 100 && !core_same(pa, n1, t_start, ra, n2, t0), "style %d: clock %d messages, host %d differ",
              ST[k], n1, n2);
        /* (2) a straight render, then from stopped at bar 6 beat 2, from 19 subticks before it (lands on it),
         * and back to it while playing: the song's own notes from there (a locate also centres bends and resets
         * controllers on the parts' channels, as a Song Position Pointer does: notes only here) */
        core_notes_only = 1;
        {
            uint32_t P = 96u * 4u * 5u + 96u;
            core_setup(ST[k]);
            eng_set(F_CLOCK, CLK_INT, vnow);
            eng_render(1, 0, N, t0, per);
            n1 = core_ons(t0 + (int64_t)P * per, t0 + (int64_t)N * per, ra, 20000);
            for (start = 0; start < 3; start++) {
                uint32_t S = start == 1 ? P - 19u : P;   /* mid-sixteenth: lands on P */
                core_setup(ST[k]);
                eng_set(F_CLOCK, CLK_INT, vnow);
                if (start == 2) {                        /* (while playing: bars 1-8, then back to P) */
                    eng_render(1, 0, 96u * 4u * 8u, t0 - (int64_t)(96u * 4u * 8u) * per, per);
                    nlog = 0;
                }
                eng_render(1, S, N - S, t0 + (int64_t)S * per, per);
                n2 = core_ons(t0 + (int64_t)P * per, t0 + (int64_t)N * per, rb, 20000);
                CHECK(n1 > 50 && !core_same(ra, n1, t0, rb, n2, t0), "style %d locate %d: %d vs %d messages differ",
                      ST[k], start, n1, n2);
                if (start == 1)                          /* nothing before the sixteenth it lands on */
                    CHECK(core_ons(0, t0 + (int64_t)P * per, rb, 20000) == 0, "notes before the located sixteenth");
            }
        }
        core_notes_only = 0;
    }
    CHECK(!bad, "host-driven render sent MIDI clock");
    /* (3) the Tanzbär sound (Store.applyTanzSound until 0.4.5): the style's 16 values with the offsets, the kick,
     * the voices the style tunes, then the cowbell in the key unless it plays a line */
    {
        uint8_t cc[ENG_TANZ_MAX], v[ENG_TANZ_MAX];
        int n;
        fresh();
        eng_set(F_STYLE, GS_DILLA, vnow);
        eng_set(F_ROOT, 0, vnow);
        eng_set(F_MINOR, 1, vnow);
        n = eng_tanz_sound(0, 0, cc, v);
        CHECK(n == 18 && cc[0] == 64 && v[0] == 62 && cc[15] == 90 && v[15] == 89 && cc[16] == 3 &&
              v[16] == TANZ_KICK_STYLE[GS_DILLA] && cc[17] == 84 && v[17] == 42, "Dilla in C minor: %d CCs", n);
        n = eng_tanz_sound(1, 0, cc, v);                 /* Kick tune: Key; C is out of its range: the fifth, G */
        CHECK(cc[16] == 3 && v[16] == 38, "kick in C: %d", v[16]);
        eng_set(F_ROOT, 5, vnow);                        /* F: the kick plays F, the cowbell can't (its fifth, C) */
        n = eng_tanz_sound(1, 0, cc, v);
        CHECK(v[16] == 21 && cc[17] == 84 && v[17] == 42, "F: kick %d, bell %d", v[16], v[17]);
        eng_set(F_ROOT, 1, vnow);                        /* C#: the kick's fifth, G# */
        eng_tanz_sound(1, 0, cc, v);
        CHECK(v[16] == 47, "kick in C#: %d", v[16]);
        eng_set(F_TANZ_OFS0 + 0, 21, vnow);              /* an offset on the kick decay; the cowbell decay in a line */
        n = eng_tanz_sound(0, 1, cc, v);
        CHECK(v[0] == 83 && v[10] == TANZ_BELL_DECAY[GS_DILLA] && n == 17 && cc[16] == 3, "offset %d, line %d, n %d",
              v[0], v[10], n);
        eng_set(F_STYLE, GS_BAILE, vnow);                /* tom and conga follow the key (Baile funk) */
        eng_set(F_ROOT, 0, vnow);
        n = eng_tanz_sound(0, 0, cc, v);
        CHECK(n == 20 && cc[17] == 19 && v[17] == 33 && cc[18] == 79 && v[18] == 56, "Baile: %d", n);
        CHECK(eng_tanz_slot(85) == 10 && eng_tanz_slot(3) == -1 && eng_tanz_base(10, 1) == TANZ_BELL_DECAY[GS_BAILE],
              "slots");
        CHECK(eng_bell_melodic(BELL_LINE) && !eng_bell_melodic(BELL_FIXED) && !eng_bell_melodic(BELL_STYLE), "bell");
        eng_set(F_STYLE, GS_BELLFUNK, vnow);
        CHECK(eng_bell_melodic(BELL_STYLE), "a bell style's line");
        eng_set(F_STYLE, GS_MEMPHIS, vnow);              /* 130-150 */
        CHECK(eng_style_tempo(1) == 130 && eng_style_tempo(0) == 120, "tempo %d", eng_style_tempo(1));
        eng_set(F_CLOCK, CLK_EXT, vnow);
        CHECK(eng_style_tempo(1) == 120, "following: tempo moved");
    }
    printf("0.5.0: portable core (clock = host render, locate, Tanzbär sound, style tempo) ok\n");
}

/* 0.5.1: sound locks and Cumbia's bass. Locks off: no lock CCs (and the goldens are unchanged). On: Memphis's kick
 * decay goes up before the bar's last kick and back after; Dilla's snare tone moves only before soft snares; French
 * touch's open hat is choked only in fill bars; nothing in a style without locks or with the drums off the Tanzbär.
 * Cumbia: the bass plays the root on 1, a pickup on the "and" of 2 and the fifth on 3 */
static int lk_run(int style, int locks, int dev, int fills)
{
    int i, n = 0;
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_FILL_EVERY, fills ? 4 : 1, vnow);          /* (fills every 2 bars, or none) */
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
    eng_set(F_PART(GP_DRUMS, PF_DEV), dev, vnow);
    eng_set(F_LOCKS, locks, vnow);
    eng_play(1, vnow);
    run_internal(16000);                                 /* eight bars */
    eng_play(0, vnow);
    for (i = 0; i < nlog; i++)
        n += log_[i].n == 3 && log_[i].m[0] == 0xB9 && (log_[i].m[1] == 64 || log_[i].m[1] == 11 ||
                                                       log_[i].m[1] == 90 || log_[i].m[1] == 75);
    return n;
}
static void test_locks_051(void)
{
    int i, j, up = 0, bad = 0, base = TANZ_STYLE[GS_MEMPHIS][eng_tanz_slot(64)];
    CHECK(lk_run(GS_MEMPHIS, 0, DV_TANZBAR, 0) == 0, "locks off: lock CCs sent");
    CHECK(lk_run(GS_KRAFTWERK, 1, DV_TANZBAR, 0) == 0, "a style without locks sent lock CCs");
    CHECK(lk_run(GS_MEMPHIS, 1, DV_GENERIC, 0) == 0, "drums off the Tanzbär: lock CCs sent");
    CHECK(lk_run(GS_MEMPHIS, 1, DV_TANZBAR, 0) > 0, "Memphis: no kick locks");
    for (i = 0; i < nlog; i++) {                         /* each raised decay comes just before a kick, then back */
        const msg_t *m = &log_[i];
        if (m->n != 3 || m->m[0] != 0xB9 || m->m[1] != 64)
            continue;
        if (m->m[2] == base + 30) {
            int hit = 0, back = 0;
            up++;
            for (j = i + 1; j < nlog; j++) {
                if (!hit && log_[j].n == 3 && log_[j].m[0] == 0x99 && log_[j].m[1] == 36 && log_[j].m[2])
                    hit = log_[j].t - m->t <= 70 * MS;   /* (half a sixteenth: 62 ms at 120) */
                if (log_[j].n == 3 && log_[j].m[0] == 0xB9 && log_[j].m[1] == 64) {
                    back = log_[j].m[2] == base;
                    break;
                }
            }
            bad += !hit || (!back && j < nlog);
        } else {
            bad += m->m[2] != base;
        }
    }
    CHECK(up >= 6 && !bad, "Memphis kick locks: %d raised, %d wrong", up, bad);
    lk_run(GS_DILLA, 1, DV_TANZBAR, 0);                  /* the snare tone moves only before soft snares */
    base = TANZ_STYLE[GS_DILLA][eng_tanz_slot(11)];
    up = bad = 0;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        if (m->n == 3 && m->m[0] == 0xB9 && m->m[1] == 11 && m->m[2] != base) {
            up++;
            for (j = i + 1; j < nlog; j++)
                if (log_[j].n == 3 && log_[j].m[0] == 0x99 && log_[j].m[1] == 37 && log_[j].m[2]) {
                    bad += log_[j].m[2] >= 80;
                    break;
                }
        }
    }
    CHECK(up > 0 && !bad, "Dilla snare locks: %d, %d on loud hits", up, bad);
    CHECK(lk_run(GS_FRENCH, 1, DV_TANZBAR, 0) == 0, "French touch: hat locks without fills");
    CHECK(lk_run(GS_FRENCH, 1, DV_TANZBAR, 1) > 0, "French touch: no hat locks in fill bars");
    {                                                    /* Cumbia's bass: root on 1, pickup on step 7, fifth on 3 */
        int on[16] = {0};
        a2_run(GS_CUMBIA, 8);
        for (i = 0; i < nlog; i++)
            if (log_[i].n == 3 && log_[i].m[0] == 0x93 && log_[i].m[2]) {
                int64_t at = (log_[i].t - 1001 * MS) % (2000 * MS);
                int st = (int)((at + 62 * MS) / (125 * MS)) & 15;
                on[st]++;
            }
        CHECK(on[0] >= 4 && on[6] >= 4 && on[8] >= 4, "Cumbia bass: %d on 1, %d pickups, %d on 3", on[0], on[6], on[8]);
    }
    printf("0.5.1: sound locks, Cumbia bass ok\n");
}

/* 0.5.2: batch [E]. The three play; Acid techno's 303 line is the same in each bar of an 8-bar block and its cutoff
 * drifts over 4 bars (bar 0 and 4 alike, bar 2 apart); Punk-funk's bass repeats every 4 bars within its 8 (two
 * chords of 2 bars); Classic disco's harp run opens the phrase (8 rising 32nds) and only there */
static uint32_t e_bar_sig(int ch, int64_t t0, int b, int *cut)   /* the bass notes of bar b; cut: its first CC */
{
    int i;
    uint32_t h = 2166136261u;
    int64_t bar = 2000 * MS;
    *cut = -1;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        int64_t at = m->t - t0 + 5 * MS;
        if (m->n != 3 || (m->m[0] & 15) != ch || at < b * bar || at >= (b + 1) * bar)
            continue;
        if ((m->m[0] & 0xF0) == 0xB0 && *cut < 0)
            *cut = m->m[2];
        if ((m->m[0] & 0xF0) == 0x90 && m->m[2])
            h = (h ^ (uint32_t)((at - b * bar) * 32 / bar * 131 + m->m[1] * 7 + m->m[2])) * 16777619u;   /* (on 32nds) */
    }
    return h;
}
static void test_e_052(void)
{
    static const int ST[3] = {GS_PUNKFUNK, GS_ACIDTECH, GS_DISCO};
    uint32_t sig[16];
    int cut[16], k, i, b, bad = 0;
    int64_t t0;
    for (k = 0; k < 3; k++) {
        int dr = 0, bs = 0;
        a2_run(ST[k], 32);                               /* sixteen bars */
        t0 = -1;
        for (i = 0; i < nlog; i++) {
            if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2]) {
                dr++;
                if (t0 < 0)
                    t0 = log_[i].t;
            }
            bs += log_[i].n == 3 && log_[i].m[0] == 0x93 && log_[i].m[2];
        }
        CHECK(dr > 100 && bs > 16, "style %d: %d drum and %d bass notes", ST[k], dr, bs);
        for (b = 0; b < 16; b++)
            sig[b] = e_bar_sig(3, t0, b, &cut[b]);
        if (ST[k] == GS_ACIDTECH) {
            for (b = 1; b < 16; b++)
                bad += b % 8 && sig[b] != sig[b - 1];
            CHECK(!bad, "Acid techno: the 303 line changed %d times inside its 8 bars", bad);
            CHECK(cut[0] >= 0 && cut[0] == cut[4] && cut[2] > cut[0] + 30, "Acid techno drift: %d %d %d %d", cut[0],
                  cut[1], cut[2], cut[4]);
        }
        if (ST[k] == GS_PUNKFUNK) {
            for (b = 0; b < 4; b++)
                bad += sig[b] != sig[b + 4] || sig[b + 8] != sig[b + 12];
            CHECK(!bad, "Punk-funk: the ostinato changed inside its 8 bars %d times", bad);
        }
    }
    {                                                    /* the harp run in Classic disco, as in test_brk_036 */
        int run[8] = {0}, last[8] = {-1, -1, -1, -1, -1, -1, -1, -1}, ach;
        int64_t bar = 2000 * MS;
        brk_run(GS_DISCO);
        ach = E.g.part[GP_ARP].chan;
        t0 = -1;
        for (i = 0; i < nlog; i++)
            if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && t0 < 0)
                t0 = log_[i].t;
        bad = 0;
        for (i = 0; i < nlog; i++) {
            const msg_t *m = &log_[i];
            int64_t at;
            if (m->n != 3 || (m->m[0] & 0xF0) != 0x90 || !m->m[2] || (m->m[0] & 15) != ach)
                continue;
            at = m->t - t0 + 5 * MS;
            b = (int)(at / bar);
            if (b >= 8 || at % bar >= bar / 4)
                continue;
            bad += b % 4 == 0 && last[b] >= 0 && m->m[1] <= last[b];
            last[b] = m->m[1];
            run[b]++;
        }
        CHECK(run[0] == 8 && run[4] == 8 && run[1] <= 4 && !bad, "disco harp runs: %d %d %d, %d not rising", run[0],
              run[1], run[4], bad);
    }
    printf("0.5.2: batch [E] ok\n");
}

/* 0.5.3: the lane groups' densities, the Grids controls, Ghosts. Defaults are the golden fingerprints (unchanged);
 * here each control does what it says */
static void gr_begin(int style, int mode)
{
    fresh();
    eng_set(F_TEMPO, 120, vnow);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_FILL_EVERY, 1, vnow);                      /* (no fills) */
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_PART(GP_DRUMS, PF_ON), 1, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
    eng_set(F_PART(GP_DRUMS, PF_MODE), mode, vnow);
}
static void gr_go(int ms)
{
    eng_play(1, vnow);
    run_internal(ms);
    eng_play(0, vnow);
}
static int64_t gr_t0(void)
{
    int i;
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2])
            return log_[i].t;
    return 0;
}
static int gr_count(int note, int vlo, int vhi)          /* drum note-ons of that note and velocity */
{
    int i, n = 0;
    for (i = 0; i < nlog; i++)
        n += log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[1] == note && log_[i].m[2] >= vlo && log_[i].m[2] <= vhi;
    return n;
}
static uint32_t gr_bar(int note, int64_t t0, int b)      /* which sixteenths of bar b the note plays (bit mask) */
{
    int i;
    uint32_t m = 0;
    int64_t bar = 2000 * MS, six = bar / 16;
    for (i = 0; i < nlog; i++) {
        int64_t at = log_[i].t - t0 + six / 3;
        if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[1] == note && log_[i].m[2] && at >= b * bar &&
            at < (b + 1) * bar)
            m |= 1u << (int)((at - b * bar) / six);
    }
    return m;
}
static void test_grids_053(void)
{
    int k, sn, rim, base, lo, hi, i, j, bad = 0;
    int64_t t0;
    uint32_t b0;
    fresh();
    k = E.g.lane_note[L_KICK], sn = E.g.lane_note[L_SNARE];
    /* group densities, Style mode: the kick group down leaves fewer kicks and the snares as they were */
    gr_begin(GS_DILLA, DM_STYLE);
    gr_go(16000);
    base = gr_count(k, 1, 127), i = gr_count(sn, 1, 127);
    gr_begin(GS_DILLA, DM_STYLE);
    eng_set(F_DENS_GRP0 + GEN_GRP_KICK, -64, vnow);
    gr_go(16000);
    CHECK(gr_count(k, 1, 127) < base && gr_count(sn, 1, 127) == i, "kick group: %d kicks (was %d), %d snares (was %d)",
          gr_count(k, 1, 127), base, gr_count(sn, 1, 127), i);
    gr_begin(GS_DILLA, DM_TURING);                       /* ... and in Turing, up */
    gr_go(16000);
    base = gr_count(k, 1, 127);
    gr_begin(GS_DILLA, DM_TURING);
    eng_set(F_DENS_GRP0 + GEN_GRP_KICK, 63, vnow);
    gr_go(16000);
    CHECK(gr_count(k, 1, 127) > base, "Turing kick group up: %d (was %d)", gr_count(k, 1, 127), base);
    /* Grids accents per voice: BD accent 0 never louder than 84; 43 gives 127 */
    gr_begin(GS_DILLA, DM_GRIDS);
    eng_set(F_G_ACC0, 0, vnow);
    eng_set(F_G_ACC0 + 1, 43, vnow);
    gr_go(16000);
    CHECK(gr_count(k, 85, 127) == 0 && gr_count(k, 84, 84) > 0 && gr_count(sn, 127, 127) > 0,
          "accents: %d loud kicks, %d full snares", gr_count(k, 85, 127), gr_count(sn, 127, 127));
    /* Euclidean mode: BD over 5 steps with 3 hits (Density 64): 3 kicks in every 5 sixteenths, the loop's first
     * accented; and Reset restarts the loop on the next bar */
    gr_begin(GS_DILLA, DM_GRIDS);
    eng_set(F_PART(GP_DRUMS, PF_DENS), 64, vnow);
    eng_set(F_G_EUCLID, 1, vnow);
    eng_set(F_G_LEN0, 5, vnow);
    gr_go(20500);                                        /* ten bars: 160 sixteenths, 32 loops */
    t0 = gr_t0();
    for (i = 0, j = 0; i < 10; i++)
        j += __builtin_popcount(gr_bar(k, t0, i));
    CHECK(j == 96, "Euclidean kicks: %d of 96 in ten bars", j);
    b0 = gr_bar(k, t0, 0);
    for (i = 1; i < 5; i++)                              /* (16 and 5: the bars differ until bar 5) */
        bad += gr_bar(k, t0, i) == b0;
    CHECK(!bad && gr_bar(k, t0, 5) == b0, "Euclidean loop across bars: %d bars like the first", bad);
    gr_begin(GS_DILLA, DM_GRIDS);
    eng_set(F_PART(GP_DRUMS, PF_DENS), 64, vnow);
    eng_set(F_G_EUCLID, 1, vnow);
    eng_set(F_G_LEN0, 5, vnow);
    eng_play(1, vnow);
    run_internal(5000);                                  /* into bar 2 (from 0) */
    eng_grids_reset();
    run_internal(5000);
    eng_play(0, vnow);
    t0 = gr_t0();
    CHECK(gr_bar(k, t0, 3) == b0 && gr_bar(k, t0, 2) != b0, "Reset: bars %04x %04x, the first bar %04x",
          gr_bar(k, t0, 2), gr_bar(k, t0, 3), b0);
    /* the clock at half speed: the map's two halves in turn, bars 0 and 2 alike, 0 and 1 not */
    gr_begin(GS_DILLA, DM_GRIDS);
    eng_set(F_CHAOS, 0, vnow);
    eng_set(F_G_RES, 0, vnow);
    gr_go(10500);
    t0 = gr_t0();
    rim = E.g.lane_note[L_CHH];
    CHECK(gr_bar(rim, t0, 0) == gr_bar(rim, t0, 2) && (gr_bar(k, t0, 0) != gr_bar(k, t0, 1) ||
          gr_bar(rim, t0, 0) != gr_bar(rim, t0, 1)), "half speed: bars %04x %04x %04x", gr_bar(rim, t0, 0),
          gr_bar(rim, t0, 1), gr_bar(rim, t0, 2));
    /* Ghosts (Grids, whose own hits are 84 or louder): soft snares and rims appear, never next to a kick or snare */
    gr_begin(GS_DILLA, DM_GRIDS);
    gr_go(16000);
    rim = E.g.lane_note[L_RIM];
    CHECK(gr_count(sn, 1, 50) + gr_count(rim, 1, 50) == 0, "ghosts off: soft hits");
    gr_begin(GS_DILLA, DM_GRIDS);
    eng_set(F_PART(GP_DRUMS, PF_DENS), 30, vnow);       /* (sparse, so there are gaps to fill) */
    eng_set(F_GHOSTS, 127, vnow);
    eng_set(F_FEEL, 0, vnow);                           /* (0.18.0: on the grid, so a time says its step) */
    gr_go(16000);
    k = E.g.lane_note[L_KICK], sn = E.g.lane_note[L_SNARE];
    lo = gr_count(sn, 1, 50), hi = gr_count(rim, 1, 50);
    bad = 0;
    for (i = 0; i < nlog; i++) {
        const msg_t *m = &log_[i];
        if (m->n != 3 || m->m[0] != 0x99 || !m->m[2] || m->m[2] > 50 || (m->m[1] != sn && m->m[1] != rim))
            continue;
        for (j = 0; j < nlog; j++)
            if (log_[j].n == 3 && log_[j].m[0] == 0x99 && log_[j].m[2] > 50 &&
                (log_[j].m[1] == k || log_[j].m[1] == sn) && llabs(log_[j].t - m->t) < 125 * MS * 3 / 2 - 5 * MS)
                bad++;
    }
    CHECK(lo > 8 && hi > 0 && !bad, "ghosts: %d snares, %d rims, %d next to a kick or snare", lo, hi, bad);
    printf("0.5.3: group densities, Grids controls, Ghosts ok\n");
}

/* 0.5.4: the Grids controls as agreed (gen1-grids-source-notes.md), the Marble upgrade, chords make room */
static int mb_notes(int ch, int64_t from, int *note, int64_t *at, int max)   /* note-ons on a channel, in order */
{
    int i, n = 0;
    for (i = 0; i < nlog && n < max; i++)
        if (log_[i].n == 3 && log_[i].m[0] == (0x90 | ch) && log_[i].m[2] && log_[i].t >= from) {
            note[n] = log_[i].m[1];
            at[n++] = log_[i].t;
        }
    return n;
}
static int mb_on_drum(int64_t t)                         /* a kick or snare (drums on channel 1) within 30 ms */
{
    int i;
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] && (log_[i].m[1] == 36 || log_[i].m[1] == 37) &&
            llabs(log_[i].t - t) < 30 * MS)
            return 1;
    return 0;
}
static void test_marble_054(void)
{
    static int nt[4000], nt2[4000];
    static int64_t at[4000], at2[4000];
    const int64_t per = 625000000LL / 120, t0 = 5000 * MS;
    int k, i, n, n2, bad, loud, ons[3];
    uint32_t pat = GRIDS_EUCLID[4 * 32 + 16];
    /* Grids: the module's table (BD 5 steps, density 64: fill 16), its first hit accented, rotation moves it */
    gr_begin(GS_DILLA, DM_GRIDS);
    eng_set(F_PART(GP_DRUMS, PF_DENS), 64, vnow);
    eng_set(F_G_EUCLID, 1, vnow);
    eng_set(F_G_LEN0, 5, vnow);
    gr_go(20500);
    k = E.g.lane_note[L_KICK];
    {
        int64_t tz = gr_t0();
        uint32_t b0 = gr_bar(k, tz, 0);
        for (i = 0, n = 0; i < 10; i++)
            n += __builtin_popcount(gr_bar(k, tz, i));
        CHECK(n == __builtin_popcount(pat & 31u) * 32, "table hits: %d, %d a loop", n, __builtin_popcount(pat & 31u));
        loud = 0;
        for (i = 0; i < nlog; i++)
            loud += log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[1] == k && log_[i].m[2] == 112 &&
                    log_[i].t - tz < 20000 * MS - 60 * MS;
        CHECK(loud == 32, "first-hit accents: %d of 32", loud);
        gr_begin(GS_DILLA, DM_GRIDS);
        eng_set(F_PART(GP_DRUMS, PF_DENS), 64, vnow);
        eng_set(F_G_EUCLID, 1, vnow);
        eng_set(F_G_LEN0, 5, vnow);
        eng_set(F_G_ROT0, 2, vnow);
        gr_go(4500);
        CHECK(gr_bar(k, gr_t0(), 0) != b0, "rotation changed nothing");
    }
    fresh();                                             /* a locate clears Reset (the SPP rule) */
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_render(1, 0, 96, t0, per);
    eng_grids_reset();
    CHECK(E.g.g_origin != 0, "Reset not set");
    eng_render(1, 96u * 4u * 3u, 96, t0, per);
    CHECK(E.g.g_origin == 0, "a locate kept Reset");
    /* Marble, in Acid techno (one chord all along): Shape 0 is one note; Steps 0 the root only; Length 5 repeats
     * every 5 sixteenths; Memory gives the same notes straight through and after a jump */
    for (k = 0; k < 4; k++) {
        core_setup(GS_ACIDTECH);
        eng_set(F_CLOCK, CLK_INT, vnow);
        eng_set(F_PART(GP_RAND, PF_DENS), 100, vnow);
        if (k == 0)
            eng_set(F_M_SHAPE, 0, vnow);
        if (k == 1)
            eng_set(F_M_STEPS, 0, vnow);
        if (k == 2) {
            eng_set(F_M_LEN, 5, vnow);
            eng_set(F_PART(GP_RAND, PF_FLAIR), 0, vnow);
        }
        eng_render(1, 0, 96u * 4u * 8u, t0, per);
        n = mb_notes(7, t0, nt, at, 4000);
        bad = 0;
        for (i = 1; i < n; i++) {
            if (k == 0)
                bad += nt[i] != nt[0];
            if (k == 1)
                bad += nt[i] % 12 != nt[0] % 12;
        }
        if (k == 2) {                                    /* same note 5 sixteenths later, when both play */
            for (i = 0; i < n; i++) {
                int j, si = (int)((at[i] - t0 + per * 12) / (per * 24));
                for (j = i + 1; j < n; j++) {
                    int sj = (int)((at[j] - t0 + per * 12) / (per * 24));
                    if (sj == si + 5)
                        bad += nt[j] != nt[i];
                }
            }
        }
        if (k < 3)
            CHECK(n > 20 && !bad, "Marble %s: %d notes, %d off", k == 0 ? "Shape 0" : k == 1 ? "Steps 0" : "Length 5",
                  n, bad);
    }
    for (k = 0; k < 2; k++) {                            /* Memory: straight vs from bar 6 */
        core_setup(GS_ACIDTECH);
        eng_set(F_CLOCK, CLK_INT, vnow);
        eng_set(F_PART(GP_RAND, PF_DENS), 100, vnow);
        eng_set(F_PART(GP_RAND, PF_FLAIR), 60, vnow);
        eng_set(F_M_MEMORY, 1, vnow);
        if (k == 0) {
            eng_render(1, 0, 96u * 4u * 12u, t0, per);
            n = mb_notes(7, t0 + (int64_t)(96 * 4 * 6) * per, nt, at, 4000);
        } else {
            eng_render(0, 0, 40, t0 - 40 * per, per);
            eng_render(1, 96u * 4u * 6u, 96u * 4u * 6u, t0 + (int64_t)(96 * 4 * 6) * per, per);
            n2 = mb_notes(7, t0 + (int64_t)(96 * 4 * 6) * per, nt2, at2, 4000);
        }
    }
    bad = n != n2;
    for (i = 0; i < n && i < n2; i++)
        bad += nt[i] != nt2[i] || at[i] != at2[i];
    CHECK(n > 20 && !bad, "Memory after a jump: %d vs %d notes, %d differ", n, n2, bad);
    /* the rhythm models: Answer and Markov land on the kick or snare less often than Coin */
    for (k = 0; k < 3; k++) {
        core_setup(GS_DILLA);
        eng_set(F_CLOCK, CLK_INT, vnow);
        eng_set(F_PART(GP_RAND, PF_DENS), 100, vnow);
        eng_set(F_M_RHYTHM, k, vnow);
        eng_render(1, 0, 96u * 4u * 8u, t0, per);
        n = mb_notes(7, t0, nt, at, 4000);
        for (i = 0, ons[k] = 0; i < n; i++)
            ons[k] += mb_on_drum(at[i]);
        ons[k] = n ? ons[k] * 100 / n : 100;
    }
    CHECK(ons[1] < ons[0] && ons[2] < ons[0], "with the drums: coin %d %%, answer %d %%, Markov %d %%", ons[0], ons[1],
          ons[2]);
    /* chords make room: off, some chord note sounds across a lead onset; shorten and drop: none does */
    for (k = 0; k < 3; k++) {
        int j, c, cross = 0;
        core_setup(GS_MODBOOGIE);                        /* (held pads under a solo lead) */
        eng_set(F_CLOCK, CLK_INT, vnow);
        eng_set(F_ROOM, k, vnow);
        eng_render(1, 0, 96u * 4u * 8u, t0, per);
        n = mb_notes(5, t0, nt, at, 4000);              /* the lead's onsets */
        for (i = 0; i < nlog; i++) {
            int64_t a = log_[i].t, e = -1;
            if (log_[i].n != 3 || log_[i].m[0] != 0x92 || !log_[i].m[2])
                continue;
            c = log_[i].m[1];
            for (j = i + 1; j < nlog && e < 0; j++)
                if (log_[j].n == 3 && ((log_[j].m[0] == 0x82 && log_[j].m[1] == c) ||
                                       (log_[j].m[0] == 0x92 && log_[j].m[1] == c && !log_[j].m[2])))
                    e = log_[j].t;
            for (j = 0; j < n && e > 0; j++)
                if (at[j] > a + MS && at[j] < e - MS)
                    cross++;
        }
        if (k == 0)
            CHECK(cross > 0, "room off: no chord note across a lead onset to start with");
        else
            CHECK(cross == 0, "room %d: %d chord notes across a lead onset", k, cross);
    }
    printf("0.5.4: Grids as agreed, Marble upgrade, chords make room ok\n");
}

/* 0.5.5: the ST-224 (drums on channel 10's status nibble 9) and its chop part */
static int st_off(int i)                                   /* the log index of note-on i's note off, or -1 */
{
    int j, st = log_[i].m[0] & 0x0F;
    for (j = i + 1; j < nlog; j++)
        if (log_[j].n == 3 && (log_[j].m[0] & 0x0F) == st && log_[j].m[1] == log_[i].m[1] &&
            ((log_[j].m[0] & 0xF0) == 0x80 || ((log_[j].m[0] & 0xF0) == 0x90 && !log_[j].m[2])))
            return j;
    return -1;
}
static int st_next_on(int i, int note)                     /* the next note-on of that note on i's channel, or -1 */
{
    int j;
    for (j = i + 1; j < nlog; j++)
        if (log_[j].n == 3 && log_[j].m[0] == log_[i].m[0] && log_[j].m[1] == note && log_[j].m[2])
            return j;
    return -1;
}
static void st_begin(int style, int level, int hold)
{
    gr_begin(style, 0);
    eng_set(F_PART(GP_DRUMS, PF_DEV), DV_ST224, vnow);
    eng_set(F_ST_LEVEL, level, vnow);
    eng_set(F_ST_HOLD, hold, vnow);
}
static void test_st224_055(void)
{
    static const int HOLD[16] = {96, 96, 96, 48, 24, 96, 384, 48, 96, 96, 72, 72, 48, 24, 24, 192};
    const int64_t SUB = 500 * MS / 96, TOL = 2 * MS;
    int i, ons, outside, longer, badhold, badcut, badlvl, press, soft37, n43, k, m;
    int lv[128];
    int seen[16];
    /* the kit on Grumo's pads, held until the pad's next hit, levels by pressure */
    st_begin(GS_BOOMBAP, ST_LV_PRESS, 0);
    eng_set(F_GHOSTS, 127, vnow);
    eng_set(F_PART(GP_DRUMS, PF_DENS), 110, vnow);
    gr_go(16000);
    ons = outside = longer = badhold = badcut = badlvl = press = soft37 = n43 = 0;
    for (i = 0; i < 128; i++)
        lv[i] = -1;
    memset(seen, 0, sizeof seen);
    for (i = 0; i < nlog; i++) {
        int st = log_[i].m[0], nt = log_[i].m[1], off, nx, pd;
        if (log_[i].n != 3)
            continue;
        if (st == 0xA9) {
            press++;
            CHECK(nt >= 60 && nt < 76 && log_[i].m[2] >= 1 && log_[i].m[2] <= 99, "pressure %d %d", nt, log_[i].m[2]);
            lv[nt] = log_[i].m[2];
            continue;
        }
        if (st != 0x99 || !log_[i].m[2])
            continue;
        ons++;
        if (nt < 36 || nt > 51) {
            outside++;
            continue;
        }
        pd = nt - 36;
        seen[pd] = 1;
        n43 += nt == 43;
        soft37 += nt == 37 && log_[i].m[2] < 64;
        if (lv[60 + pd] != 1 + log_[i].m[2] * 98 / 127)
            badlvl++;
        off = st_off(i);
        CHECK(off > 0, "drum note %d never ended", nt);
        if (off < 0)
            continue;
        longer += log_[off].t - log_[i].t > 8 * SUB + TOL;
        badhold += log_[off].t - log_[i].t > HOLD[pd] * SUB + TOL;
        nx = st_next_on(i, nt);
        if (nx > 0 && log_[off].t > log_[nx].t + TOL)
            badhold++;
        if (nt == 41 && (nx = st_next_on(i, 40)) > 0 && log_[off].t > log_[nx].t + TOL)
            badcut++;
    }
    CHECK(ons > 100 && outside == 0, "ST-224: %d hits, %d off its pads", ons, outside);
    CHECK(seen[0] && seen[1] && seen[4], "ST-224: kick, snare or closed hat missing");
    CHECK(longer > ons / 4, "ST-224: only %d of %d hits held past the old gate", longer, ons);
    CHECK(badhold == 0, "ST-224: %d hits held too long or past the pad's next hit", badhold);
    CHECK(badcut == 0, "ST-224: %d open hats not cut by the closed hat", badcut);
    CHECK(press > 0 && badlvl == 0, "ST-224: %d pressures, %d hits at the wrong level", press, badlvl);
    CHECK(soft37 > 0 && n43 == 0, "pressure mode: %d soft snares on the snare pad, %d on the ghost pad", soft37, n43);
    CHECK(eng_lane_note(L_CLAP) == 38 && eng_lane_note(L_RIM) == 39 && eng_lane_note(L_CYM) == 42 &&
          eng_lane_note(L_SIM1) == eng_get(F_LANE0 + L_SIM1), "ST-224 lane notes");
    eng_set(F_PART(GP_DRUMS, PF_DEV), DV_TANZBAR, vnow);
    CHECK(eng_lane_note(L_CLAP) == eng_get(F_LANE0 + L_CLAP), "Tanzbär lane notes");
    /* the ghost pad, no pressure */
    st_begin(GS_BOOMBAP, ST_LV_GHOST, 0);
    eng_set(F_GHOSTS, 127, vnow);
    gr_go(16000);
    CHECK(count(0xA0, 9) == 0, "ghost mode sent pressure");
    CHECK(gr_count(43, 1, 127) > 0 && gr_count(37, 1, 63) == 0, "ghost mode: soft snares not on the ghost pad");
    /* both: ghosts on their pad, with levels */
    st_begin(GS_BOOMBAP, ST_LV_BOTH, 0);
    eng_set(F_GHOSTS, 127, vnow);
    gr_go(8000);
    CHECK(count(0xA0, 9) > 0 && gr_count(43, 1, 127) > 0, "both: no pressure or no ghost pad");
    /* Hold 1/16: nothing held longer */
    st_begin(GS_PFUNK, ST_LV_PRESS, 1);
    gr_go(8000);
    for (i = k = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x99 && log_[i].m[2]) {
            int off = st_off(i);
            k += off < 0 || log_[off].t - log_[i].t > 24 * SUB + TOL;
        }
    CHECK(k == 0, "Hold 1/16: %d hits longer", k);
    /* the chop part in order: slices 1..8 an eighth each, held to the next */
    gr_begin(GS_BOOMBAP, 0);
    eng_set(F_PHRASE, 0, vnow);
    eng_set(F_CHOP_CHAN, 0, vnow);
    eng_set(F_CHOP_MIX, 0, vnow);
    eng_set(F_CHOPS, 1, vnow);
    gr_go(8000);
    for (i = k = m = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x90 && log_[i].m[2]) {
            int off = st_off(i);
            CHECK(log_[i].m[1] == 52 + k % 8, "chops in order: slot %d played %d", k, log_[i].m[1]);
            if (off > 0 && log_[off].at < vnow && llabs(log_[off].t - log_[i].t - 48 * SUB) > TOL)   /* (not the stop's) */
                m++;
            k++;
        }
    CHECK(k >= 24 && m == 0, "chops in order: %d slices, %d not an eighth long", k, m);
    /* a bar long: one slice a bar, going round */
    gr_begin(GS_BOOMBAP, 0);
    eng_set(F_CHOP_CHAN, 0, vnow);
    eng_set(F_CHOP_MIX, 0, vnow);
    eng_set(F_CHOP_LEN, 4, vnow);
    eng_set(F_CHOPS, 1, vnow);
    gr_go(10000);
    for (i = k = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x90 && log_[i].m[2]) {
            CHECK(log_[i].m[1] == 52 + k % 8, "bar chops: bar %d played %d", k, log_[i].m[1]);
            k++;
        }
    CHECK(k >= 4 && k <= 6, "bar chops: %d slices in 5 bars", k);
    /* rearranged: not in order, and the same from the same seed */
    {
        uint8_t a[64], b[64];
        int na = 0, nb = 0, diff = 0;
        for (m = 0; m < 2; m++) {
            gr_begin(GS_BOOMBAP, 0);
            eng_set(F_PHRASE, 0, vnow);
            eng_set(F_CHOP_CHAN, 0, vnow);
            eng_set(F_CHOP_MIX, 110, vnow);
            eng_set(F_CHOPS, 1, vnow);
            gr_go(8000);
            for (i = 0; i < nlog; i++)
                if (log_[i].n == 3 && log_[i].m[0] == 0x90 && log_[i].m[2]) {
                    if (m == 0 && na < 64)
                        a[na++] = log_[i].m[1];
                    if (m == 1 && nb < 64)
                        b[nb++] = log_[i].m[1];
                }
        }
        CHECK(na == nb && !memcmp(a, b, (size_t)na), "rearranged chops differ between runs");
        for (i = 0; i < na; i++)
            diff += a[i] != 52 + i % 8;
        CHECK(diff > 0, "rearranged chops play in order");
        CHECK(na >= 24, "rearranged chops: %d slices", na);
    }
    /* panic: no reset of controllers on the ST-224's channel (or the chops') */
    st_begin(GS_BOOMBAP, ST_LV_PRESS, 0);
    eng_set(F_CHOP_CHAN, 2, vnow);
    eng_set(F_CHOPS, 1, vnow);
    nlog = 0;
    eng_panic(vnow);
    for (i = k = m = 0; i < nlog; i++)
        if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0xB0 && log_[i].m[1] == 121) {
            int ch = log_[i].m[0] & 15;
            k += ch == 9 || ch == 2;
            m++;
        }
    CHECK(k == 0 && m == 14, "panic: %d resets on the ST-224's channels, %d in all", k, m);
    printf("0.5.5: ST-224 and chop part ok\n");
}

/* 0.5.6: MIDI export */
typedef struct { uint32_t tick; uint8_t m[3], n; } xref_t;
static xref_t xr[20000], xf[20000];
static int nxr, nxf, x_tracks, x_div, x_tempo;
static char x_name0[64], x_name1[64];
static uint8_t x_out[400000];
static eng_xev_t x_ev[20000];
static uint8_t x_state[200000];
static uint32_t xrd(const uint8_t *b, int k) { uint32_t v = 0; while (k--) v = v << 8 | *b++; return v; }
static int x_parse(const uint8_t *b, int len)            /* the file's channel messages into xf, in track order */
{
    int pos = 14, tr;
    if (len < 14 || memcmp(b, "MThd", 4) || xrd(b + 4, 4) != 6 || xrd(b + 8, 2) != 1)
        return 0;
    x_tracks = (int)xrd(b + 10, 2);
    x_div = (int)xrd(b + 12, 2);
    nxf = 0;
    for (tr = 0; tr < x_tracks; tr++) {
        int end;
        uint32_t t = 0;
        if (pos + 8 > len || memcmp(b + pos, "MTrk", 4))
            return 0;
        end = pos + 8 + (int)xrd(b + pos + 4, 4);
        pos += 8;
        while (pos < end) {
            uint32_t d = 0;
            do d = d << 7 | (b[pos] & 0x7Fu); while (b[pos++] & 0x80u);
            t += d;
            if (b[pos] == 0xFF) {
                int ty = b[pos + 1], l = b[pos + 2];
                if (ty == 0x03 && tr < 2)
                    snprintf(tr ? x_name1 : x_name0, 64, "%.*s", l, (const char *)b + pos + 3);
                if (ty == 0x51)
                    x_tempo = (int)xrd(b + pos + 3, 3);
                pos += 3 + l;
            } else {
                int n = (b[pos] & 0xF0) == 0xC0 || (b[pos] & 0xF0) == 0xD0 ? 2 : 3;
                xf[nxf].tick = t;
                xf[nxf].n = (uint8_t)n;
                memcpy(xf[nxf].m, b + pos, (size_t)n);
                nxf++;
                pos += n;
            }
        }
        if (pos != end)
            return 0;
    }
    return 1;
}
static void x_ref(uint32_t from, int bars)              /* the same bars through eng_render, into xr (by channel) */
{
    int64_t per = 625000000LL / 120, t0 = vnow;
    uint32_t n = (uint32_t)bars * 384u;
    int i, ch;
    nlog = 0;
    eng_render(1, from, n, t0, per);
    eng_render(0, from + n, 1, t0 + (int64_t)n * per, per);
    nxr = 0;
    for (ch = 0; ch < 16; ch++)
        for (i = 0; i < nlog; i++)
            if (log_[i].m[0] < 0xF0 && (log_[i].m[0] & 15) == ch) {
                int64_t tk = (log_[i].t - t0 + per / 2) / per;
                xr[nxr].tick = (uint32_t)(tk > (int64_t)n ? (int64_t)n : tk);
                xr[nxr].n = (uint8_t)log_[i].n;
                memcpy(xr[nxr].m, log_[i].m, 3);
                nxr++;
            }
}
static int x_same(void)
{
    int i;
    if (nxr != nxf)
        return 0;
    for (i = 0; i < nxr; i++)
        if (xr[i].tick != xf[i].tick || xr[i].n != xf[i].n || memcmp(xr[i].m, xf[i].m, xr[i].n))
            return 0;
    return 1;
}
static void test_export_056(void)
{
    static const int ST[3] = {GS_DILLA, GS_FRENCH, GS_PUNKFUNK};
    int k, len, notes, i;
    for (k = 0; k < 3; k++) {
        /* from the top: the file holds what eng_render plays, channel by channel, at 96 ticks a quarter */
        core_setup(ST[k]);
        nlog = 0;
        len = eng_export(8, 1, x_state, x_ev, 20000, x_out, (int)sizeof x_out, 0);
        CHECK(len > 0 && nlog == 0, "export %d: %d bytes, %d messages to the sink", k, len, nlog);
        CHECK(x_parse(x_out, len), "export %d: not a type 1 file", k);
        CHECK(x_div == 96 && x_tempo == 500000, "export %d: division %d tempo %d", k, x_div, x_tempo);
        CHECK(!strncmp(x_name0, "GEN-1: ", 7) && strstr(x_name1, "Drums"), "export names: %s / %s", x_name0, x_name1);
        core_setup(ST[k]);
        x_ref(0, 8);
        for (i = notes = 0; i < nxr; i++)
            notes += (xr[i].m[0] & 0xF0) == 0x90 && xr[i].m[2];
        CHECK(notes > 100 && x_same(), "export %d: %d messages in the file, %d played (%d notes)", k, nxf, nxr, notes);
    }
    /* from the bar the song is at, after playing and stopping; and nothing changes for what plays next */
    {
        static msg_t a[6000];
        int na, bar;
        core_setup(GS_DILLA);
        eng_play(1, vnow);
        run_internal(6900);
        eng_play(0, vnow);
        run_internal(200);
        bar = (int)gen_song_bar();
        nlog = 0;
        len = eng_export(4, 0, x_state, x_ev, 20000, x_out, (int)sizeof x_out, 0);
        CHECK(len > 0 && nlog == 0 && x_parse(x_out, len), "export from the bar: %d", len);
        CHECK(gen_song_bar() == (uint32_t)bar, "export moved the song bar");
        eng_play(1, vnow);
        run_internal(4000);
        eng_play(0, vnow);
        na = nlog < 6000 ? nlog : 6000;
        memcpy(a, log_, (size_t)na * sizeof a[0]);
        core_setup(GS_DILLA);                    /* the same without the export */
        eng_play(1, vnow);
        run_internal(6900);
        eng_play(0, vnow);
        run_internal(200);
        nlog = 0;
        eng_play(1, vnow);
        run_internal(4000);
        eng_play(0, vnow);
        CHECK(nlog == na && !memcmp(a, log_, (size_t)na * sizeof a[0]), "export changed what played after it");
        core_setup(GS_DILLA);
        x_ref((uint32_t)bar * 384u, 4);
        CHECK(bar >= 3 && x_same(), "export from bar %d: %d in the file, %d played", bar, nxf, nxr);
    }
    /* while playing: refused, and the live output as it would be */
    {
        static msg_t a[6000];
        int na, r;
        core_setup(GS_FRENCH);
        eng_play(1, vnow);
        run_internal(2000);
        r = eng_export(4, 1, x_state, x_ev, 20000, x_out, (int)sizeof x_out, 0);
        run_internal(2000);
        eng_play(0, vnow);
        na = nlog < 6000 ? nlog : 6000;
        memcpy(a, log_, (size_t)na * sizeof a[0]);
        core_setup(GS_FRENCH);
        eng_play(1, vnow);
        run_internal(2000);
        run_internal(2000);
        eng_play(0, vnow);
        CHECK(r == ENG_X_PLAYING && nlog == na && !memcmp(a, log_, (size_t)na * sizeof a[0]), "export while playing: %d", r);
    }
    /* small buffers, and names given */
    {
        const char *nm[16] = {0};
        core_setup(GS_DILLA);
        CHECK(eng_export(8, 1, x_state, x_ev, 50, x_out, (int)sizeof x_out, 0) == ENG_X_EVENTS, "export: events");
        CHECK(eng_export(8, 1, x_state, x_ev, 20000, x_out, 100, 0) == ENG_X_SPACE, "export: space");
        nm[1] = "Drums: Tanzbar Lite";
        len = eng_export(4, 1, x_state, x_ev, 20000, x_out, (int)sizeof x_out, nm);
        CHECK(len > 0 && x_parse(x_out, len) && !strcmp(x_name1, "Drums: Tanzbar Lite"), "export names given: %s", x_name1);
        CHECK(eng_export_state_size() <= sizeof x_state, "export state %u", eng_export_state_size());
    }
    printf("0.5.6: MIDI export ok\n");
}

/* 0.5.7: instrument profiles */
static void test_profiles_057(void)
{
    static const struct { const char *key; int chan, dev; } APP[] = {
        {"tanzbar", 4, DV_TANZBAR}, {"mbase", 8, DV_MBASE}, {"mb33", 12, DV_MB33}, {"hades", 9, DV_HADES},
        {"monologue", 3, DV_MONOLOGUE}, {"jv1010", 13, DV_JV1010}, {"jv1010b", 7, DV_JV1010}, {"volca", 2, DV_VOLCAFM},
        {"st224", 1, DV_ST224}, {"gen1drums", 10, DV_TANZBAR},     /* (0.9.0: the built-in drums, the Tanzbär's map) */
        {"gen1kits", 11, DV_ST224},                                /* (0.10.0: the built-in sampler, the ST-224's) */
        {"gen1bass", 14, DV_MB33}, {"gen1kick", 15, DV_MBASE},     /* (0.11.0: the built-in bass and kick) */
        {"gen1lead", 5, DV_MONOLOGUE},                             /* (0.12.0: the built-in lead) */
        {"gen1fm", 6, DV_VOLCAFM},                                 /* (0.13.0: the built-in FM) */
        {"gen1jv", 13, DV_JV1010}, {"gen1jvb", 7, DV_JV1010},      /* (0.14.0: the built-in JV's two parts) */
        {"gen1hades", 9, DV_HADES},                                /* (0.15.0: the built-in Hades-style bass) */
        {"gen1fm2", 2, DV_VOLCAFM}};                               /* (0.17.0: the built-in FM's 2nd part) */
    int i, k, p, t[8], n;
    fresh();
    CHECK(eng_prof_count() == 19 && eng_prof_find("other") < 0 && eng_prof_find(0) < 0, "profiles: %d", eng_prof_count());
    for (i = 0; i < 19; i++) {
        p = eng_prof_find(APP[i].key);
        CHECK(p >= 0 && eng_prof_info(p, PI_CHAN) == APP[i].chan, "profile %s", APP[i].key);
        for (k = 0; k < eng_prof_info(p, PI_NCC); k++) {
            int kind = eng_prof_cc(p, k, PC_KIND), lo = eng_prof_cc(p, k, PC_LO), hi = eng_prof_cc(p, k, PC_HI);
            CHECK(eng_prof_str(p, PS_CC_NAME, k)[0] && lo >= 0 && lo <= hi && hi <= 127 && eng_prof_cc(p, k, PC_NUM) <= 127,
                  "profile %s CC %d", APP[i].key, k);
            CHECK(kind != PK_PC || eng_prof_str(p, PS_CC_OPTIONS, k)[0], "profile %s: a program change without names", APP[i].key);
        }
        /* the cutoff CC agrees with the generator's device table (the sweep and wobble's CC) */
        if (APP[i].dev != DV_TANZBAR && APP[i].dev != DV_ST224 && APP[i].dev != DV_MBASE) {
            eng_set(F_PART(GP_CHORD, PF_DEV), APP[i].dev, vnow);
            k = eng_prof_info(p, PI_CUTOFF);
            CHECK(k < 0 || gen_sweep_cc(0) == k, "%s: cutoff %d, the generator's %d", APP[i].key, k, gen_sweep_cc(0));
        }
    }
    /* the drum maps: the Tanzbär's are the lanes' defaults, the ST-224's its pads */
    p = eng_prof_find("tanzbar");
    CHECK(eng_prof_info(p, PI_VOICES) == PV_DRUM && eng_prof_info(p, PI_NDRUM) == 11, "Tanzbär drums");
    for (k = 0; k < 11; k++) {
        int nt = eng_prof_cc(p, k, PC_DRUM_NOTE), l, hit = 0;
        for (l = 0; l < L_SIM1; l++)
            hit |= eng_get(F_LANE0 + l) == nt;
        CHECK(hit, "Tanzbär note %d (%s) is no lane's", nt, eng_prof_str(p, PS_DRUM_NAME, k));
    }
    p = eng_prof_find("st224");
    CHECK(eng_prof_info(p, PI_NDRUM) == 24, "ST-224 pads");
    for (k = 0; k < 24; k++)
        CHECK(eng_prof_cc(p, k, PC_DRUM_NOTE) == 36 + k, "ST-224 pad %d", k);
    eng_set(F_PART(GP_DRUMS, PF_DEV), DV_ST224, vnow);
    CHECK(eng_lane_note(L_CLAP) == 38 && !strcmp(eng_prof_str(p, PS_DRUM_NAME, 2), "Clap"), "ST-224 clap");
    /* the ST-224's effect page: the effect by program change, its tempo by CC 14 / 15 */
    for (k = n = 0; k < eng_prof_info(p, PI_NCC); k++)
        n += eng_prof_cc(p, k, PC_KIND) == PK_PC && eng_prof_cc(p, k, PC_HI) == 21;
    CHECK(n == 1, "ST-224 effect type");
    CHECK(eng_prof_tempo(p, 120, t, 8) == 2 && t[0] == 14 && t[1] == 80, "ST-224 tempo 120: %d %d", t[0], t[1]);
    CHECK(eng_prof_tempo(p, 200, t, 8) == 2 && t[0] == 15 && t[1] == 32, "ST-224 tempo 200");
    CHECK(eng_prof_tempo(p, 300, t, 8) == 2 && t[0] == 15 && t[1] == 82, "ST-224 tempo 300");
    CHECK(eng_prof_tempo(p, 10, t, 8) == 2 && t[0] == 14 && t[1] == 0, "ST-224 tempo 10");
    CHECK(eng_prof_tempo(eng_prof_find("jv1010"), 120, t, 8) == 0, "JV-1010 has no tempo CC");
    p = eng_prof_find("hades");
    CHECK(!strncmp(eng_prof_str(p, PS_CC_NAME, 0), "Filter movement", 15), "Hades CC 1: %s", eng_prof_str(p, PS_CC_NAME, 0));
    printf("0.5.7: instrument profiles ok\n");
}

/* 0.5.8: the pattern grid's step locks */
static void test_grid_058(void)
{
    static const int MODES[3] = {0, 1, 2};
    int64_t per = 625000000LL / 120;
    int seed, m, i, kick3, snare4, bars, md;
    for (md = 0; md < 3; md++)
        for (seed = 1; seed <= 3; seed++)
            for (m = 0; m < 2; m++) {
                int64_t t0;
                core_setup(GS_DILLA);
                eng_set(F_PART(GP_DRUMS, PF_MODE), MODES[md], vnow);
                eng_set(F_SEED, seed * 777, vnow);
                eng_set(F_MUTATE, m ? 8 : 0, vnow);
                eng_set(F_LOCK_ON0 + L_KICK, 1 << 3, vnow);       /* the kick on step 4 (counting from 1) */
                eng_set(F_LOCK_OFF0 + L_SNARE, 1 << 4, vnow);     /* no snare on the second beat */
                eng_set(F_LOCK_ON0 + L_SNARE, 1 << 4, vnow);      /* (off wins) */
                nlog = 0;
                t0 = vnow;
                eng_render(1, 0, 8u * 384u, t0, per);
                for (bars = 0; bars < 8; bars++) {
                    kick3 = snare4 = 0;
                    for (i = 0; i < nlog; i++) {
                        int64_t pos = (log_[i].t - t0) / per - bars * 384;
                        if (log_[i].n != 3 || log_[i].m[0] != 0x91 || !log_[i].m[2] || pos < 0 || pos >= 384)
                            continue;
                        if (log_[i].m[1] == eng_get(F_LANE0 + L_KICK) && pos >= 66 && pos < 96)
                            kick3++;
                        if (log_[i].m[1] == eng_get(F_LANE0 + L_SNARE) && pos >= 84 && pos < 108)
                            snare4++;
                    }
                    CHECK(kick3 >= 1 && snare4 == 0, "locks: mode %d seed %d mutate %d bar %d: %d kicks on 4, %d snares on 5",
                          md, seed, m, bars, kick3, snare4);
                }
                CHECK((gen_lane_steps(L_KICK) >> 3 & 1) && !(gen_lane_steps(L_SNARE) >> 4 & 1), "locks: the grid's bits");
            }
    /* no locks: as before (the golden check covers every style); a lock on a lane the drum set doesn't send: nothing */
    core_setup(GS_DILLA);
    eng_set(F_LOCK_ON0 + L_SIM1, 0xFFFF, vnow);
    nlog = 0;
    eng_render(1, 0, 384u, vnow, per);
    for (i = kick3 = 0; i < nlog; i++)
        kick3 += log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && log_[i].m[1] == eng_get(F_LANE0 + L_SIM1) &&
                 log_[i].m[0] == 0x91;
    {
        int lo, hi;
        eng_range(F_LOCK_OFF0, &lo, &hi);
        CHECK(eng_get(F_LOCK_ON0 + L_SIM1) == 0xFFFF && lo == 0 && hi == 65535 && kick3 == 0, "lock range, or a lane not sent");
    }
    printf("0.5.8: step locks ok\n");
}

/* 0.6.0: performance controls */
static uint32_t pf_pos;
static int64_t pf_t0, pf_per;
static void pf_begin(int style)
{
    core_setup(style);
    pf_pos = 0;
    pf_per = 625000000LL / 120;
    pf_t0 = vnow;
    nlog = 0;
}
static void pf_run(uint32_t n)
{
    eng_render(1, pf_pos, n, pf_t0 + (int64_t)pf_pos * pf_per, pf_per);
    pf_pos += n;
}
/* note-ons of status st (0: any channel) in bar b, as one string of (note, velocity) for comparing */
static int pf_notes(int st, int bar, uint8_t *out, int max)
{
    int i, k = 0;
    for (i = 0; i < nlog && k + 2 <= max; i++) {
        int64_t pos = (log_[i].t - pf_t0) / pf_per;
        if (log_[i].n != 3 || (log_[i].m[0] & 0xF0) != 0x90 || !log_[i].m[2] || pos / 384 != bar)
            continue;
        if (st && log_[i].m[0] != st)
            continue;
        out[k++] = log_[i].m[1];
        out[k++] = log_[i].m[2];
    }
    return k;
}
static int pf_count(int st, int note, int bar)
{
    uint8_t b[2000];
    int n = pf_notes(st, bar, b, 2000), i, c = 0;
    for (i = 0; i < n; i += 2)
        c += note < 0 || b[i] == note;
    return c;
}
static void test_perf_060(void)
{
    static uint8_t a[4000], b[4000];
    int na, nb, bar, kick = eng_get(F_LANE0 + L_KICK), snare = eng_get(F_LANE0 + L_SNARE), i, n;
    const int DR = 0x91, CH = 0x92, BS = 0x94, MK = 0x96;
    /* lane mute: no snare; the bass (coupled to the kick) as without it */
    pf_begin(GS_DILLA);
    pf_run(4 * 384);
    nb = pf_notes(BS, 2, b, 4000);
    kick = eng_get(F_LANE0 + L_KICK);
    pf_begin(GS_DILLA);
    eng_set(F_LANE_MUTE, 1 << L_SNARE, vnow);
    pf_run(4 * 384);
    na = pf_notes(BS, 2, a, 4000);
    CHECK(pf_count(DR, snare, 2) == 0 && pf_count(DR, kick, 2) > 0 && na == nb && !memcmp(a, b, (size_t)na), "lane mute");
    /* lane solo: the kick only */
    pf_begin(GS_DILLA);
    eng_set(F_LANE_SOLO, 1 << L_KICK, vnow);
    pf_run(2 * 384);
    CHECK(pf_count(DR, -1, 1) == pf_count(DR, kick, 1) && pf_count(DR, kick, 1) > 0, "lane solo");
    /* part mute and solo: the chords quiet, the rest as before */
    pf_begin(GS_DILLA);
    pf_run(2 * 384);
    nb = pf_notes(DR, 1, b, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_PART_MUTE, 1 << GP_CHORD, vnow);
    pf_run(2 * 384);
    na = pf_notes(DR, 1, a, 4000);
    CHECK(pf_count(CH, -1, 1) == 0 && na == nb && !memcmp(a, b, (size_t)na), "part mute");
    pf_begin(GS_DILLA);
    eng_set(F_PART_SOLO, 1 << GP_BASS, vnow);
    pf_run(2 * 384);
    CHECK(pf_count(0, -1, 1) == pf_count(BS, -1, 1) && pf_count(BS, -1, 1) > 0, "part solo");
    /* Hold fill: the bar is a fill bar */
    pf_begin(GS_DILLA);
    eng_set(F_FILL_EVERY, 1, vnow);
    pf_run(384);
    nb = pf_notes(DR, 0, b, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_FILL_EVERY, 1, vnow);
    eng_set(F_HOLD_FILL, 1, vnow);
    pf_run(384);
    na = pf_notes(DR, 0, a, 4000);
    CHECK(na != nb || memcmp(a, b, (size_t)na), "Hold fill changed nothing");
    /* Drop: no kick, bass or melodic kick, hats doubled; let go in bar 2, back at bar 3 */
    pf_begin(GS_DILLA);
    eng_set(F_DROP, 1, vnow);
    pf_run(2 * 384 + 100);
    eng_set(F_DROP, 0, vnow);
    CHECK(eng_get(F_DROP) == 1 && eng_quant_when(vnow) > 0, "Drop let go: waits for the bar line");
    pf_run(2 * 384 - 100);
    for (bar = 0; bar < 3; bar++)
        CHECK(pf_count(DR, kick, bar) == 0 && pf_count(BS, -1, bar) == 0 && pf_count(MK, -1, bar) == 0 &&
              pf_count(DR, eng_get(F_LANE0 + L_CHH), bar) >= 24, "Drop bar %d: %d kicks, %d hats", bar,
              pf_count(DR, kick, bar), pf_count(DR, eng_get(F_LANE0 + L_CHH), bar));
    CHECK(eng_get(F_DROP) == 0 && pf_count(DR, kick, 3) > 0 && pf_count(BS, -1, 3) > 0, "Drop let go: back in bar 4");
    /* lock a part: the bass keeps seed 1000's pattern when the seed changes; the drums follow the new seed */
    pf_begin(GS_DILLA);
    eng_set(F_SEED, 1000, vnow);
    pf_run(2 * 384);
    nb = pf_notes(BS, 1, b, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_SEED, 1000, vnow);
    eng_set(F_PLOCK, 1 << GP_BASS, vnow);
    eng_set(F_SEED, 2000, vnow);
    pf_run(2 * 384);
    na = pf_notes(BS, 1, a, 4000);
    CHECK(eng_get(F_PLOCK_SEED0 + GP_BASS) == 1000 && na == nb && !memcmp(a, b, (size_t)na), "lock a part: the bass changed");
    n = pf_notes(DR, 1, a, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_SEED, 1000, vnow);
    pf_run(2 * 384);
    na = pf_notes(DR, 1, b, 4000);
    CHECK(n != na || memcmp(a, b, (size_t)n), "lock a part: the drums kept the old seed");
    /* quantised: the style changes at the next bar line, not before; the bar after is the new style's own */
    pf_begin(GS_DILLA);
    eng_set(F_QUANT, 1, vnow);
    pf_run(384 + 50);
    eng_set(F_STYLE, GS_FRENCH, vnow);
    CHECK(eng_get(F_STYLE) == GS_DILLA && eng_quant_when(vnow) > vnow, "quantised: waiting");
    {
        uint8_t cc[64], val[64];
        CHECK(eng_quant_tanz(0, 0, cc, val) > 0 && eng_get(F_STYLE) == GS_DILLA, "quantised: the coming Tanzbär sound");
    }
    pf_run(3 * 384 - 50);
    CHECK(eng_get(F_STYLE) == GS_FRENCH && eng_quant_when(vnow) == 0, "quantised: made");
    na = pf_notes(DR, 1, a, 4000);
    i = pf_notes(DR, 2, b, 4000);
    pf_begin(GS_DILLA);
    pf_run(2 * 384);
    nb = pf_notes(DR, 1, b + 2000, 2000);
    CHECK(na == nb && !memcmp(a, b + 2000, (size_t)na), "quantised: bar 2 changed before its end");
    pf_begin(GS_FRENCH);
    pf_run(3 * 384);
    nb = pf_notes(DR, 2, a, 4000);
    CHECK(i == nb && !memcmp(a, b, (size_t)nb), "quantised: bar 3 is not the new style's");
    /* the next 4 bars */
    pf_begin(GS_DILLA);
    eng_set(F_QUANT, 2, vnow);
    pf_run(384 + 50);
    eng_set(F_STYLE, GS_FRENCH, vnow);
    pf_run(2 * 384);
    CHECK(eng_get(F_STYLE) == GS_DILLA, "next 4 bars: too soon");
    pf_run(384);
    CHECK(eng_get(F_STYLE) == GS_FRENCH, "next 4 bars: not made");
    /* the macro knob: velocity up, gate down, the filter at the bar's start */
    pf_begin(GS_DILLA);
    pf_run(384);
    nb = pf_notes(0, 0, b, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_MACRO, 40, vnow);
    pf_run(384);
    na = pf_notes(0, 0, a, 4000);
    for (i = 1, n = 0; i < na && na == nb; i += 2)
        n += a[i] < b[i];
    CHECK(na == nb && n == 0 && memcmp(a, b, (size_t)na), "macro velocity");
    pf_begin(GS_DILLA);
    eng_set(F_PART(GP_CHORD, PF_DEV), DV_JV1010, vnow);
    eng_set(F_MACRO_TGT, 2, vnow);
    eng_set(F_MACRO, 20, vnow);
    pf_run(2 * 384);
    for (i = n = 0; i < nlog; i++)
        n += log_[i].n == 3 && log_[i].m[0] == 0xB2 && log_[i].m[1] == gen_sweep_cc(0) && (log_[i].t - pf_t0) / pf_per % 384 == 0;
    CHECK(n >= 2, "macro filter: %d cutoff CCs at the bar starts", n);
    printf("0.6.0: performance controls ok\n");
}

/* 0.6.1: preset slots (settings by name, many at once, defaults for what an older slot lacks) */
static void test_presets_061(void)
{
    static int ids[F_COUNT], vals[F_COUNT], want[F_COUNT], def[F_COUNT];
    static char saved[F_COUNT][32];
    int id, j, bad = 0, n;
    uint32_t r = 12345u;
    fresh();
    eng_defaults(vnow);
    for (id = 0; id < F_COUNT; id++) {
        def[id] = eng_get(id);
        CHECK(eng_field_name(id)[0] && eng_field_find(eng_field_name(id)) == id, "field name %d: %s", id, eng_field_name(id));
        CHECK(eng_default(id) == def[id], "default of %s: %d, after eng_defaults %d", eng_field_name(id), eng_default(id), def[id]);
    }
    CHECK(eng_field_find("NO_SUCH") < 0 && !strcmp(eng_field_name(F_STYLE), "STYLE"), "field names");
    /* every setting to a value in its range, saved by name */
    for (id = 0; id < F_COUNT; id++) {
        int lo, hi;
        eng_range(id, &lo, &hi);
        r = r * 1103515245u + 12345u;
        eng_set(id, lo + (int)((r >> 8) % (uint32_t)(hi - lo + 1)), vnow);
    }
    for (id = 0; id < F_COUNT; id++) {
        want[id] = eng_get(id);
        snprintf(saved[id], sizeof saved[id], "%s", eng_field_name(id));
    }
    /* loaded by name, all at once, after the defaults: exactly what was saved */
    eng_defaults(vnow);
    for (j = 0; j < F_COUNT; j++) {
        ids[j] = eng_field_find(saved[j]);
        vals[j] = want[j];
    }
    eng_set_many(ids, vals, F_COUNT, vnow);
    for (id = 0; id < F_COUNT; id++)
        bad += eng_get(id) != want[id];
    CHECK(bad == 0, "preset round trip: %d settings differ", bad);
    /* an older slot (made before 0.5.8: nothing from the step locks on): the newer settings get their defaults */
    for (j = n = 0; j < F_COUNT; j++)
        if (ids[j] < F_LOCK_ON0) {
            ids[n] = ids[j];
            vals[n++] = want[j];
        }
    for (id = F_LOCK_ON0; id < F_COUNT; id++) {
        ids[n] = id;
        vals[n++] = eng_default(id);
    }
    eng_set_many(ids, vals, n, vnow);
    for (id = bad = 0; id < F_COUNT; id++)
        bad += eng_get(id) != (id < F_LOCK_ON0 ? want[id] : def[id]);
    CHECK(bad == 0, "older slot: %d settings differ", bad);
    /* while playing: the whole slot at the next bar line, the bar playing as it was */
    pf_begin(GS_DILLA);
    pf_run(384 + 100);
    ids[0] = F_STYLE, vals[0] = GS_FRENCH;
    ids[1] = F_ROOT, vals[1] = 5;
    eng_set_many(ids, vals, 2, vnow);
    CHECK(eng_get(F_STYLE) == GS_DILLA && eng_quant_when(vnow) > 0, "slot while playing: made at once");
    pf_run(384);
    CHECK(eng_get(F_STYLE) == GS_FRENCH && eng_get(F_ROOT) == 5 && eng_quant_when(vnow) == 0, "slot while playing: not made");
    {
        static uint8_t a[4000], b[4000];
        int na = pf_notes(0x91, 1, a, 4000), nb;
        pf_begin(GS_DILLA);
        pf_run(2 * 384);
        nb = pf_notes(0x91, 1, b, 4000);
        CHECK(na == nb && !memcmp(a, b, (size_t)na), "slot while playing: the bar playing changed");
    }
    printf("0.6.1: preset slots ok\n");
}

/* 0.6.2: the review round's checks */
static int rv_steps(int st, int bars, int *note)        /* each sixteenth's note-on (-1: none) on status st */
{
    int i, n = 0;
    for (i = 0; i < bars * 16; i++)
        note[i] = -1;
    for (i = 0; i < nlog; i++) {
        int64_t pos = (log_[i].t - pf_t0) / pf_per, a = (pos + 12) / 24;
        if (log_[i].n != 3 || log_[i].m[0] != st || !log_[i].m[2] || a < 0 || a >= bars * 16)
            continue;
        note[a] = log_[i].m[1];
        n++;
    }
    return n;
}
static void rv_marble(int style, int bars, int dens, int flair, int len, int memory, int shuffle, int shape, int bias,
                      int rhythm)
{
    pf_begin(style);
    eng_set(F_PART(GP_RAND, PF_DENS), dens, vnow);
    eng_set(F_PART(GP_RAND, PF_FLAIR), flair, vnow);
    eng_set(F_M_LEN, len, vnow);
    eng_set(F_M_MEMORY, memory, vnow);
    eng_set(F_M_SHUFFLE, shuffle, vnow);
    eng_set(F_M_SHAPE, shape, vnow);
    eng_set(F_M_BIAS, bias, vnow);
    eng_set(F_M_RHYTHM, rhythm, vnow);
    pf_run((uint32_t)bars * 384u);
}
static void test_review_062(void)
{
    static int map[8], a0[2048], a1[2048], a2[2048];
    int i, k, n, same, inmap, pairs, cont, both, eq0, eq1, lo, hi;
    const int MB = 0x97;
    /* Shuffle (Marbles' upper Déjà vu): the loop's own notes, jumping to another slot and going on from there */
    rv_marble(GS_ACIDTECH, 16, 127, 0, 8, 0, 0, 64, 64, 0);
    rv_steps(MB, 16, a0);
    for (i = 0; i < 8; i++)
        map[i] = a0[i];
    for (i = 8, k = 0; i < 16 * 16; i++)
        k += a0[i] != map[i % 8];
    CHECK(k == 0, "Marble loop of 8 with Chance 0 not a loop: %d", k);
    rv_marble(GS_ACIDTECH, 16, 127, 0, 8, 0, 30, 64, 64, 0);
    n = rv_steps(MB, 16, a1);
    for (i = same = inmap = 0; i < 16 * 16; i++) {
        if (a1[i] < 0)
            continue;
        same += a1[i] == map[i % 8];
        for (k = 0; k < 8 && map[k] != a1[i]; k++)
            ;
        inmap += k < 8;
    }
    for (i = pairs = cont = 0; i + 1 < 16 * 16; i++) {
        if (a1[i] < 0 || a1[i + 1] < 0)
            continue;
        pairs++;
        for (k = 0; k < 8; k++)
            if (map[k] == a1[i] && map[(k + 1) % 8] == a1[i + 1]) {
                cont++;
                break;
            }
    }
    CHECK(n > 100 && inmap == n, "Shuffle: %d of %d notes from the loop", inmap, n);
    CHECK(same * 10 < n * 7, "Shuffle: %d of %d notes where the loop has them (no jumps that go on)", same, n);
    CHECK(cont * 100 >= pairs * 70, "Shuffle: %d of %d steps go on from the slot before", cont, pairs);
    /* Shape 127: every note at an edge; Bias picks the edge (Marbles' Bernoulli end) */
    rv_marble(GS_ACIDTECH, 8, 127, 64, 16, 0, 0, 127, 0, 0);
    rv_steps(MB, 8, a0);
    rv_marble(GS_ACIDTECH, 8, 127, 64, 16, 0, 0, 127, 127, 0);
    rv_steps(MB, 8, a1);
    rv_marble(GS_ACIDTECH, 8, 127, 64, 16, 0, 0, 127, 64, 0);
    rv_steps(MB, 8, a2);
    for (i = both = eq0 = eq1 = k = 0; i < 8 * 16; i++) {
        if (a0[i] < 0 && a1[i] < 0 && a2[i] < 0)
            continue;
        both++;
        k += a0[i] < 0 || a1[i] < 0 || a2[i] < 0 || a1[i] <= a0[i] || (a2[i] != a0[i] && a2[i] != a1[i]);
        eq0 += a2[i] == a0[i];
        eq1 += a2[i] == a1[i];
    }
    CHECK(both > 60 && k == 0 && eq0 * 5 > both && eq1 * 5 > both, "Shape 127: %d steps, %d off an edge, %d low %d high",
          both, k, eq0, eq1);
    /* Bias at Shape 64 (the even draw) tilts it */
    rv_marble(GS_ACIDTECH, 8, 127, 64, 16, 0, 0, 64, 10, 0);
    rv_steps(MB, 8, a0);
    rv_marble(GS_ACIDTECH, 8, 127, 64, 16, 0, 0, 64, 117, 0);
    rv_steps(MB, 8, a1);
    for (i = lo = hi = 0; i < 8 * 16; i++)
        if (a0[i] >= 0 && a1[i] >= 0)
            lo += a0[i], hi += a1[i], k++;
    CHECK(hi > lo + 3 * k, "Bias at Shape 64: no tilt (%d vs %d over %d)", lo, hi, k);
    /* Markov: never more than six silent sixteenths in a bar; the echo a beat after a kick or snare comes more often */
    rv_marble(GS_DILLA, 32, 100, 40, 16, 0, 0, 64, 64, 2);
    rv_steps(MB, 32, a0);
    {
        int kick = eng_get(F_LANE0 + L_KICK), snare = eng_get(F_LANE0 + L_SNARE), b, run, worst = 0;
        int ks[512], en = 0, eh = 0, nn = 0, nh = 0;
        for (i = 0; i < 512; i++)
            ks[i] = 0;
        for (i = 0; i < nlog; i++) {
            int64_t pos = (log_[i].t - pf_t0) / pf_per, a = (pos + 12) / 24;
            if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] && (log_[i].m[1] == kick || log_[i].m[1] == snare) &&
                a >= 0 && a < 512)
                ks[a] = 1;
        }
        for (b = 0; b < 32; b++) {
            for (i = run = 0; i < 16; i++) {
                run = a0[b * 16 + i] < 0 ? run + 1 : 0;
                worst = run > worst ? run : worst;
                if (i >= 4 && !ks[b * 16 + i]) {
                    if (ks[b * 16 + i - 4])
                        en++, eh += a0[b * 16 + i] >= 0;
                    else
                        nn++, nh += a0[b * 16 + i] >= 0;
                }
            }
        }
        CHECK(worst <= 6, "Markov: %d silent sixteenths in a row", worst);
        CHECK(en > 20 && nn > 20 && eh * nn > nh * en, "Markov echo: %d/%d after a kick or snare, %d/%d otherwise", eh, en, nh, nn);
    }
    /* Length 5 with Memory: a fresh note stays in its slot, so the note five sixteenths on matches more often */
    for (k = 0; k < 2; k++) {
        rv_marble(GS_ACIDTECH, 24, 127, 25, 5, k, 0, 64, 64, 0);
        rv_steps(MB, 24, k ? a1 : a0);
    }
    for (i = eq0 = eq1 = lo = hi = 0; i + 5 < 24 * 16; i++) {
        if (a0[i] >= 0 && a0[i + 5] >= 0)
            lo++, eq0 += a0[i] == a0[i + 5];
        if (a1[i] >= 0 && a1[i + 5] >= 0)
            hi++, eq1 += a1[i] == a1[i + 5];
    }
    CHECK(lo > 100 && hi > 100 && eq1 * 100 / hi >= eq0 * 100 / lo + 5, "Length 5 with Memory: %d/%d vs %d/%d without",
          eq1, hi, eq0, lo);
    /* Grids with Chaos: the snare Marble listens to is the snare that plays (the chaos offsets drawn alike) */
    for (k = 0; k < 4; k++) {
        int s16, bad = 0, played;
        uint32_t chs = 40u + 25u * (uint32_t)k;
        pf_begin(GS_DILLA);
        eng_set(F_PART(GP_DRUMS, PF_MODE), DM_GRIDS, vnow);
        eng_set(F_CHAOS, (int)chs, vnow);
        eng_set(F_G_RES, 0, vnow);
        eng_set(F_FILL_EVERY, 1, vnow);
        pf_run(3 * 384 + 100);
        for (s16 = 0; s16 < 16; s16++) {
            const gev_t *e = &wb->ev[GEV_OFF[GP_DRUMS]];
            played = 0;
            for (i = 0; i < wb->n[GP_DRUMS]; i++)
                played |= e[i].kind == EV_NOTE && e[i].a == lnote(L_SNARE) && e[i].ch == lane_ch(L_SNARE) &&
                          e[i].st == s16;
            bad += !played != !snare_src(s16, E.g.part[GP_DRUMS].dens);
        }
        CHECK(bad == 0, "Grids chaos %u: the snare Marble hears differs on %d steps", chs, bad);
    }
    /* a locked bass coupled to the kick follows the kick that plays when Mutate moves the drums on */
    pf_begin(GS_MEMPHIS);
    eng_set(F_PART(GP_DRUMS, PF_MODE), DM_GRIDS, vnow);   /* (Grids with Chaos: a kick that moves with Mutate) */
    eng_set(F_CHAOS, 120, vnow);
    eng_set(F_MUTATE, 8, vnow);
    eng_set(F_PHRASE, 0, vnow);
    eng_set(F_PLOCK, 1 << GP_BASS, vnow);
    pf_run(20 * 384);
    rv_steps(0x94, 20, a0);
    {
        int kick = eng_get(F_LANE0 + L_KICK), off = 0, bn = 0;
        for (i = 0; i < 20 * 16; i++)
            a1[i] = 0;
        for (i = 0; i < nlog; i++) {
            int64_t pos = (log_[i].t - pf_t0) / pf_per, a = (pos + 12) / 24;
            if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] && log_[i].m[1] == kick && a >= 0 && a < 320)
                a1[a] = 1;
        }
        for (i = 0; i < 20 * 16; i++)
            if (a0[i] >= 0)
                bn++, off += !a1[i];
        CHECK(bn > 40 && off == 0, "locked bass: %d of %d notes off the kick", off, bn);
    }
    /* the macro's velocity reaches the ST-224's levels */
    {
        int with = 0, without = 0, nw = 0, nwo = 0;
        for (k = 0; k < 2; k++) {
            pf_begin(GS_DILLA);
            eng_set(F_PART(GP_DRUMS, PF_DEV), DV_ST224, vnow);
            eng_set(F_MACRO, k ? 50 : 0, vnow);
            pf_run(2 * 384);
            for (i = 0; i < nlog; i++)
                if (log_[i].n == 3 && log_[i].m[0] == 0xA1) {
                    if (k)
                        with += log_[i].m[2], nw++;
                    else
                        without += log_[i].m[2], nwo++;
                }
        }
        CHECK(nw && nwo && with * nwo > without * nw, "macro velocity and the ST-224: average level %d vs %d",
              nw ? with / nw : 0, nwo ? without / nwo : 0);   /* (averages: louder levels change less often) */
    }
    /* waiting changes keep their own bar lines; a change made now drops a slot's waiting value */
    pf_begin(GS_DILLA);
    eng_set(F_QUANT, 2, vnow);
    eng_set(F_DROP, 1, vnow);
    pf_run(384 + 50);
    eng_set(F_STYLE, GS_FRENCH, vnow);               /* waits for bar 4 */
    eng_set(F_DROP, 0, vnow);                        /* waits for bar 2 */
    pf_run(384);
    CHECK(eng_get(F_DROP) == 0 && eng_get(F_STYLE) == GS_DILLA, "Drop's let-go moved the style change");
    pf_run(2 * 384);
    CHECK(eng_get(F_STYLE) == GS_FRENCH, "the style change didn't come at bar 4");
    pf_begin(GS_DILLA);
    pf_run(384 + 50);
    {
        int ids[2] = {F_STYLE, F_SWING}, vals[2] = {GS_FRENCH, 9};
        eng_set_many(ids, vals, 2, vnow);
    }
    eng_set(F_STYLE, GS_BOOMBAP, vnow);              /* (Changes happen now: made at once) */
    pf_run(384);
    CHECK(eng_get(F_STYLE) == GS_BOOMBAP && eng_get(F_SWING) == 9, "a slot's waiting style overrode a change made since");
    /* the bar line's time while following the MPC: from its ticks */
    {
        int64_t at = vnow, est = 0, real = 0, tick = 2500000000LL / 100;
        int t;
        fresh();
        eng_set(F_CLOCK, CLK_EXT, vnow);
        eng_set(F_QUANT, 1, vnow);
        for (i = 0; i < GEN_NPARTS; i++)
            eng_set(F_PART(i, PF_ON), i == GP_DRUMS, vnow);
        eng_midi_clock(0xFA, at);
        nlog = 0;
        for (t = 0; t < 24 * 4 * 3; t++) {
            at += tick;
            eng_midi_clock(0xF8, at);
            eng_pump(at);
            if (t == 24 * 4 + 30) {
                eng_set(F_STYLE, GS_FRENCH, at);
                est = eng_quant_when(at);
            }
        }
        for (i = 0; i < nlog && !real; i++)
            if (log_[i].n == 3 && (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2] && log_[i].t >= est - 30 * MS)
                real = log_[i].t;
        CHECK(est > 0 && llabs(est - (at - tick * (24 * 4 * 3 - 1 - 24 * 4 * 2) + E.c.out_delay * MS)) < 2 * MS,
              "bar line under the MPC's clock: estimated %lld, the bar starts %lld", (long long)est,
              (long long)(at - tick * (24 * 4 * 3 - 1 - 24 * 4 * 2) + E.c.out_delay * MS));
        (void)real;
    }
    printf("0.6.2: review checks ok\n");
}

/* 0.6.3: conditions on locked steps, and the macro latch */
static void cond_set(int lane, int step, int code)
{
    int id = F_COND0 + lane * 4 + step / 4, sh = (step % 4) * 6;
    eng_set(id, (eng_get(id) & ~(63 << sh)) | code << sh, vnow);
}
static int cond_code(int a, int b)
{
    int c;
    for (c = GEN_COND_AB; c <= GEN_COND_MAX; c++) {
        int x, y;
        if (gen_cond_ab(c, &x, &y) && x == a && y == b)
            return c;
    }
    return -1;
}
static int cond_hit(int note, int bar, int step)       /* a note-on of the drums near that step of that bar */
{
    int i;
    for (i = 0; i < nlog; i++) {
        int64_t pos = (log_[i].t - pf_t0) / pf_per - bar * 384;
        if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] && log_[i].m[1] == note && pos >= step * 24 - 12 &&
            pos < step * 24 + 11)                       /* (0.18.0: Dilla's snare is up to 12 early) */
            return 1;
    }
    return 0;
}
static void test_cond_063(void)
{
    int kick, snare, bar, m, x, y, n, c;
    /* the A:B codes: 1:2 first, 8:8 last, each pair once */
    for (c = GEN_COND_AB, n = 0; c <= GEN_COND_MAX; c++)
        n += gen_cond_ab(c, &x, &y) && x >= 1 && x <= y && y >= 2 && y <= 8;
    CHECK(n == 35 && cond_code(1, 2) == GEN_COND_AB && cond_code(8, 8) == GEN_COND_MAX && !gen_cond_ab(GEN_COND_PRE, &x, &y),
          "A:B codes: %d", n);
    for (m = 0; m < 2; m++) {
        pf_begin(GS_DILLA);
        kick = eng_get(F_LANE0 + L_KICK), snare = eng_get(F_LANE0 + L_SNARE);
        eng_set(F_MUTATE, m ? 8 : 0, vnow);
        eng_set(F_LOCK_ON0 + L_KICK, 1 << 3 | 1 << 7 | 1 << 11, vnow);
        cond_set(L_KICK, 3, cond_code(1, 2));        /* even bars */
        cond_set(L_KICK, 7, GEN_COND_PRE);            /* as step 4 */
        cond_set(L_KICK, 11, GEN_COND_NPRE);          /* not as step 8: odd bars */
        eng_set(F_LOCK_ON0 + L_SNARE, 1 << 1 | 1 << 13, vnow);
        cond_set(L_SNARE, 13, cond_code(2, 3));       /* bars 1, 4, 7 ... (the second of every three) */
        cond_set(L_SNARE, 1, GEN_COND_PRE);           /* as the bar before's step 14 */
        pf_run(9 * 384);
        for (bar = 0; bar < 9; bar++) {
            int even = bar % 2 == 0, s13 = bar % 3 == 1, prev13 = bar > 0 && (bar - 1) % 3 == 1;
            CHECK(cond_hit(kick, bar, 3) == even && cond_hit(kick, bar, 7) == even && cond_hit(kick, bar, 11) == !even,
                  "A:B, PRE, !PRE (Mutate %d) bar %d: %d %d %d", m, bar, cond_hit(kick, bar, 3), cond_hit(kick, bar, 7),
                  cond_hit(kick, bar, 11));
            CHECK(cond_hit(snare, bar, 13) == s13, "2:3 bar %d", bar);
            CHECK(bar == 0 || cond_hit(snare, bar, 1) == prev13, "PRE across the bar line, bar %d", bar);
        }
    }
    /* the same from a locate as straight through */
    {
        static uint8_t a[4000], b[4000];
        int na, nb;
        pf_begin(GS_DILLA);
        eng_set(F_LOCK_ON0 + L_KICK, 1 << 3 | 1 << 7, vnow);
        cond_set(L_KICK, 3, cond_code(3, 4));
        cond_set(L_KICK, 7, GEN_COND_NPRE);
        pf_run(8 * 384);
        na = pf_notes(0x91, 6, a, 4000);
        pf_begin(GS_DILLA);
        eng_set(F_LOCK_ON0 + L_KICK, 1 << 3 | 1 << 7, vnow);
        cond_set(L_KICK, 3, cond_code(3, 4));
        cond_set(L_KICK, 7, GEN_COND_NPRE);
        pf_pos = 5 * 384;
        pf_run(3 * 384);
        nb = pf_notes(0x91, 6, b, 4000);
        CHECK(na == nb && !memcmp(a, b, (size_t)na), "conditions after a locate");
    }
    /* a condition only counts on a step locked on */
    pf_begin(GS_DILLA);
    cond_set(L_KICK, 0, cond_code(2, 2));
    pf_run(384);
    CHECK(cond_hit(eng_get(F_LANE0 + L_KICK), 0, 0), "a condition on a free step changed it");
    /* the macro latch: stays where let go; unlatched, back to 0 at the next bar (at once when stopped) */
    pf_begin(GS_DILLA);
    eng_set(F_MACRO_LATCH, 1, vnow);
    eng_set(F_MACRO, 40, vnow);
    pf_run(384 + 100);
    eng_set(F_MACRO_LATCH, 0, vnow);
    CHECK(eng_get(F_MACRO) == 40 && eng_quant_when(vnow) > 0, "unlatched: back to 0 too soon");
    pf_run(384);
    CHECK(eng_get(F_MACRO) == 0 && eng_quant_when(vnow) == 0, "unlatched: not back to 0 at the bar");
    fresh();
    eng_set(F_MACRO_LATCH, 1, vnow);
    eng_set(F_MACRO, -30, vnow);
    eng_set(F_MACRO_LATCH, 0, vnow);
    CHECK(eng_get(F_MACRO) == 0, "unlatched while stopped");
    printf("0.6.3: conditions and the macro latch ok\n");
}

/* 0.7.7: the one instrument list. The keys in the app's order (saved by key; the MPC plugin saves by position), the
 * devices and channels as Store.kt had them, a profile for each but "other" with the same name and channel, and the
 * firmware's pairing as each part's default. */
static void test_inst_077(void)
{
    static const char *keys[] = { "tanzbar", "mbase", "mb33", "hades", "monologue", "jv1010", "jv1010b", "volca", "other", "st224",
                                  "gen1drums", "gen1kits", "gen1bass", "gen1kick", "gen1lead", "gen1fm",
                                  "gen1jv", "gen1jvb", "gen1hades", "gen1fm2" };
    static const int devs[] = { DV_TANZBAR, DV_MBASE, DV_MB33, DV_HADES, DV_MONOLOGUE, DV_JV1010, DV_JV1010, DV_VOLCAFM, DV_GENERIC, DV_ST224,
                                DV_TANZBAR, DV_ST224, DV_MB33, DV_MBASE, DV_MONOLOGUE, DV_VOLCAFM, DV_JV1010, DV_JV1010,
                                DV_HADES, DV_VOLCAFM };
    static const int chans[] = { 4, 8, 12, 9, 3, 13, 7, 2, 16, 1, 10, 11, 14, 15, 5, 6, 13, 7, 9, 2 };
    static const int part[GEN_NPARTS] = { 0, 5, 7, 2, 4, 1, 6 };
    CHECK(eng_inst_count() == 20 && ENG_NINST == 20 && ENG_NINST_PLUGIN == 19, "instruments: %d", eng_inst_count());
    for (int i = 0; i < eng_inst_count() && i < 20; i++) {
        /* (0.9.0: every one MIDI out but the built-in ones, kits of app/snd.c; 0.17.0: the last only the app's) */
        static const int outs[] = { SND_DRUMS, SND_SAMPLER, SND_BASS, SND_KICK, SND_LEAD, SND_FM, SND_JV, SND_JV, SND_HADES,
                                    SND_FM };
        CHECK(eng_inst_info(i, II_APP) == (i == 19), "%s: only the app's %d", keys[i], eng_inst_info(i, II_APP));
        CHECK(eng_inst_info(i, II_OUT) == (i >= 10 ? outs[i - 10] : SND_MIDI), "%s: output %d", keys[i],
              eng_inst_info(i, II_OUT));
        const int pr = eng_inst_info(i, II_PROF);
        CHECK(!strcmp(eng_inst_str(i, IS_KEY), keys[i]), "instrument %d: %s", i, eng_inst_str(i, IS_KEY));
        CHECK(eng_inst_info(i, II_DEV) == devs[i] && eng_inst_info(i, II_CHAN) == chans[i], "%s: device %d, channel %d",
              keys[i], eng_inst_info(i, II_DEV), eng_inst_info(i, II_CHAN));
        CHECK(strlen(eng_inst_str(i, IS_SHORT)) >= 1 && strlen(eng_inst_str(i, IS_SHORT)) <= 12, "%s: short name", keys[i]);
        if (!strcmp(keys[i], "other"))
            CHECK(pr == -1 && !strcmp(eng_inst_str(i, IS_NAME), "Other (generic)"), "other: profile %d", pr);
        else
            CHECK(pr == eng_prof_find(keys[i]) && pr >= 0 && !strcmp(eng_inst_str(i, IS_NAME), eng_prof_str(pr, PS_NAME, 0)) &&
                      eng_inst_info(i, II_CHAN) == eng_prof_info(pr, PI_CHAN),
                  "%s: profile %d", keys[i], pr);
    }
    for (int p = 0; p < GEN_NPARTS; p++)
        CHECK(eng_inst_part(p) == part[p], "part %d's instrument %d", p, eng_inst_part(p));
    CHECK(eng_inst_info(20, II_DEV) == -1 && eng_inst_info(0, II_APP + 1) == -1 && !strcmp(eng_inst_str(-1, IS_KEY), "") &&
              eng_inst_part(GEN_NPARTS) == -1, "ranges");
    /* 0.13.0: the built-in FM's program for a style's part: the Volca FM program the style guide names (#n - 1) */
    CHECK(eng_style_prog(GS_GFUNK, GP_ARP, SND_FM) == 10 && eng_style_prog(GS_NJS, GP_CHORD, SND_FM) == 1 &&
              eng_style_prog(GS_DILLA, GP_LEAD, SND_FM) == 0 && eng_style_prog(GS_NJS, GP_RAND, SND_FM) == -1 &&
              eng_style_prog(GS_DILLA, GP_ARP, SND_FM) == -1 && eng_style_prog(GS_GFUNK, GP_BASS, SND_FM) == -1 &&
              eng_style_prog(GS_GFUNK, GP_ARP, SND_LEAD) == -1 && eng_style_prog(-1, GP_ARP, SND_FM) == -1 &&
              eng_style_prog(GEN_NSTYLES, GP_ARP, SND_FM) == -1, "the style's FM programs");
    /* 0.14.0: the built-in JV's: the JV-1010 part the hints name (G-funk: chords 1, Marble 9, lead 12, no arp) */
    CHECK(eng_style_prog(GS_GFUNK, GP_CHORD, SND_JV) == 0 && eng_style_prog(GS_GFUNK, GP_RAND, SND_JV) == 8 &&
              eng_style_prog(GS_GFUNK, GP_LEAD, SND_JV) == 11 && eng_style_prog(GS_GFUNK, GP_ARP, SND_JV) == -1 &&
              eng_style_prog(GS_BOMB, GP_CHORD, SND_JV) == 13 && eng_style_prog(GS_GFUNK, GP_DRUMS, SND_JV) == -1,
          "the style's JV programs");
    /* 0.9.2: the lanes' notes for an instrument on the drums: the defaults, but the built-in drums' own high tom
     * (48) and high conga (49) */
    for (int l = 0; l < GEN_NLANES; l++) {
        CHECK(eng_inst_lane(0, l) == eng_default(F_LANE0 + l), "Tanzbär lane %d: %d", l, eng_inst_lane(0, l));
        CHECK(eng_inst_lane(10, l) == (l == L_TOMH ? 48 : l == L_CONGH ? 49 : eng_default(F_LANE0 + l)), "built-in lane %d: %d",
              l, eng_inst_lane(10, l));
    }
    CHECK(eng_inst_lane(10, GEN_NLANES) == -1 && eng_inst_lane(-1, L_TOMH) == 40, "lane ranges");
    printf("0.7.7: the instrument list ok (0.9.0: with the built-in drums; 0.9.2: their lanes)\n");
}

/* 0.17.0, "Instruments follow the style": every style gives each part a built-in instrument, each once; the drums a
 * drum one, the kick the kick; the guide's units where it names them (G-funk: the Tanzbär's, the Hades', the JV's,
 * the monologue's, the Volca FM's on the arp and its 2nd part on the Marble), the parts it leaves open on their
 * defaults; the style waiting for its bar line */
static void test_style_inst_089(void)
{
    static const char *const want_gfunk[GEN_NPARTS] = { "gen1drums", "gen1jv", "gen1fm", "gen1hades", "gen1lead", "gen1kick",
                                                        "gen1fm2" };
    static const char *const want_dilla[GEN_NPARTS] = { "gen1kits", "gen1jv", "gen1fm2", "gen1hades", "gen1fm", "gen1kick",
                                                        "gen1jvb" };
    int bad = 0, fm2 = 0, kits = 0;
    for (int st = 0; st < GEN_NSTYLES; st++) {
        int seen[ENG_NINST] = { 0 };
        for (int p = 0; p < GEN_NPARTS; p++) {
            const int i = eng_style_inst(st, p), out = eng_inst_info(i, II_OUT);
            if (i < 0 || i >= ENG_NINST || out == SND_MIDI || seen[i]++ ||
                (p == GP_DRUMS) != (out == SND_DRUMS || out == SND_SAMPLER) || (p == GP_KICK) != (out == SND_KICK)) {
                if (bad++ < 5)
                    printf("  style %d part %d: instrument %d (%s)\n", st, p, i, eng_inst_str(i, IS_KEY));
            }
            fm2 += !strcmp(eng_inst_str(i, IS_KEY), "gen1fm2");
            kits += p == GP_DRUMS && out == SND_SAMPLER;
        }
    }
    CHECK(!bad, "style instruments: %d parts off the rules", bad);
    for (int p = 0; p < GEN_NPARTS; p++)
        CHECK(!strcmp(eng_inst_str(eng_style_inst(GS_GFUNK, p), IS_KEY), want_gfunk[p]) &&
                  !strcmp(eng_inst_str(eng_style_inst(GS_DILLA, p), IS_KEY), want_dilla[p]),
              "part %d: G-funk %s, Dilla %s", p, eng_inst_str(eng_style_inst(GS_GFUNK, p), IS_KEY),
              eng_inst_str(eng_style_inst(GS_DILLA, p), IS_KEY));
    CHECK(!strcmp(eng_inst_str(eng_style_inst(GS_ELECTRO2, GP_BASS), IS_KEY), "gen1bass") &&
              !strcmp(eng_inst_str(eng_style_inst(GS_DUBSTEP, GP_BASS), IS_KEY), "gen1lead") &&
              !strcmp(eng_inst_str(eng_style_inst(GS_808, GP_BASS), IS_KEY), "gen1bass"),
          "the bass: the MB-33's, the monologue's, the guide's MBase alone leaves it on its default");
    CHECK(eng_style_inst(-1, 0) == -1 && eng_style_inst(GEN_NSTYLES, 0) == -1 && eng_style_inst(0, GEN_NPARTS) == -1,
          "style instrument ranges");
    /* the style a change waits to bring in, else the one playing */
    eng_init(sink, NULL);
    eng_set(F_STYLE, GS_DILLA, 0);
    CHECK(eng_next_style() == GS_DILLA, "the next style, stopped: %d", eng_next_style());
    eng_set(F_QUANT, 1, 0);
    eng_play(1, 0);
    eng_pump(5000000);
    eng_set(F_STYLE, GS_GFUNK, 5000000);
    CHECK(eng_get(F_STYLE) == GS_DILLA && eng_next_style() == GS_GFUNK, "the next style, waiting: %d (playing %d)",
          eng_next_style(), eng_get(F_STYLE));
    eng_play(0, 6000000);
    printf("0.17.0: instruments follow the style ok (%d styles: every part a built-in, each once; %d on the kits, %d on "
           "the FM's 2nd part); the style coming in\n", GEN_NSTYLES, kits, fm2);
}

/* 0.7.8: note-ons of status st (0: any) and note (-1: any) in bar `bar`, sixteenths s0..s1 */
static int pf_count_steps(int st, int note, int bar, int s0, int s1)
{
    int i, c = 0;
    for (i = 0; i < nlog; i++) {
        int64_t pos = (log_[i].t - pf_t0) / pf_per;
        int step = (int)(pos % 384) / 24;
        if (log_[i].n != 3 || (log_[i].m[0] & 0xF0) != 0x90 || !log_[i].m[2] || pos / 384 != bar || step < s0 || step > s1)
            continue;
        if ((st && log_[i].m[0] != st) || (note >= 0 && log_[i].m[1] != note))
            continue;
        c++;
    }
    return c;
}
static void test_fill_078(void)
{
    static uint8_t a[4000], b[4000];
    const int DR = 0x91, CH = 0x92;
    int snare, na, nb, i, first = 0, last = 0, ok = 1;
    /* Roll: held from bar 1's ninth sixteenth: from the tenth only the snare, one a sixteenth, then two, three; bar 2
     * whole (k 7..22: 1 + 16 + 21 = 38 hits), louder as it goes; let go at bar 3: the groove as without it */
    pf_begin(GS_DILLA);
    eng_set(F_FILL_TYPE, GEN_FT_ROLL, vnow);
    pf_run(4 * 384);
    nb = pf_notes(DR, 3, b, 4000);
    snare = eng_get(F_LANE0 + L_SNARE);
    pf_begin(GS_DILLA);
    eng_set(F_FILL_TYPE, GEN_FT_ROLL, vnow);
    pf_run(384 + 8 * 24 + 4);
    eng_set(F_HOLD_FILL, 1, vnow);
    pf_run(3 * 384 - (384 + 8 * 24 + 4));
    eng_set(F_HOLD_FILL, 0, vnow);
    pf_run(384);
    na = pf_notes(DR, 3, a, 4000);
    CHECK(pf_count_steps(DR, -1, 1, 10, 15) == pf_count_steps(DR, snare, 1, 10, 15) && pf_count_steps(DR, snare, 1, 10, 15) == 6,
          "Roll in bar 1: %d of %d notes snares", pf_count_steps(DR, snare, 1, 10, 15), pf_count_steps(DR, -1, 1, 10, 15));
    CHECK(pf_count(DR, -1, 2) == 38 && pf_count(DR, snare, 2) == 38, "Roll in bar 2: %d hits (%d snares)", pf_count(DR, -1, 2),
          pf_count(DR, snare, 2));
    for (i = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == DR && log_[i].m[2] && (log_[i].t - pf_t0) / pf_per / 384 == 2) {
            if (!first)
                first = log_[i].m[2];
            last = log_[i].m[2];
        }
    CHECK(first && last > first + 20, "Roll grows louder: %d to %d", first, last);
    CHECK(na == nb && !memcmp(a, b, (size_t)na), "let go: bar 3 as without the hold (%d, %d)", na, nb);
    /* Now: held in bar 1's sixth sixteenth: the bar as before up to the next beat, the style's fill from the ninth;
     * bar 2 a fill bar from its start */
    pf_begin(GS_DILLA);
    eng_set(F_FILL_TYPE, GEN_FT_NOW, vnow);
    pf_run(3 * 384);
    nb = pf_count_steps(DR, -1, 1, 0, 6);
    na = pf_count_steps(DR, -1, 2, 0, 15);
    pf_notes(DR, 2, b, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_FILL_TYPE, GEN_FT_NOW, vnow);
    pf_run(384 + 5 * 24 + 4);
    eng_set(F_HOLD_FILL, 1, vnow);
    pf_run(3 * 384 - (384 + 5 * 24 + 4));
    pf_notes(DR, 2, a, 4000);
    CHECK(pf_count_steps(DR, -1, 1, 0, 6) == nb && pf_count_steps(DR, -1, 2, 0, 15) > 0 &&
              (pf_count_steps(DR, -1, 2, 0, 15) != na || memcmp(a, b, (size_t)(2 * na))),
          "Now: bar 1 up to the beat %d (%d), bar 2 a fill", pf_count_steps(DR, -1, 1, 0, 6), nb);
    CHECK(pf_count_steps(DR, snare, 2, 0, 7) > 0, "Now: the fill from bar 2's start (%d snares in its first half)",
          pf_count_steps(DR, snare, 2, 0, 7));
    /* Bar end (the default) as before 0.7.8: the goldens cover the rest */
    eng_set(F_HOLD_FILL, 0, vnow);
    printf("0.7.8: Fill type ok\n");

    /* Density above 64 in Style mode: more drum hits, the same each time; 64 as before (the goldens) */
    {
        static const int st[] = { GS_DILLA, GS_NEP_CLUB, GS_GFUNK, GS_PFUNK };   /* (not Cut-A-Dor's: Density is its own there) */
        for (i = 0; i < 4; i++) {
            int n64, n127, again;
            pf_begin(st[i]);
            pf_run(2 * 384);
            n64 = pf_count(DR, -1, 0) + pf_count(DR, -1, 1);
            pf_begin(st[i]);
            eng_set(F_PART(GP_DRUMS, PF_DENS), 127, vnow);
            pf_run(2 * 384);
            n127 = pf_count(DR, -1, 0) + pf_count(DR, -1, 1);
            nb = pf_notes(DR, 1, b, 4000);
            pf_begin(st[i]);
            eng_set(F_PART(GP_DRUMS, PF_DENS), 127, vnow);
            pf_run(2 * 384);
            again = pf_notes(DR, 1, a, 4000);
            CHECK(n127 > n64 + 8 && again == nb && !memcmp(a, b, (size_t)nb), "Density 127, style %d: %d hits (64: %d)", st[i],
                  n127, n64);
        }
    }
    printf("0.7.8: Density above 64 ok\n");

    /* the JV-1010 velocity offset: the chords on the JV 20 louder (at most 127); on another device, nothing */
    pf_begin(GS_DILLA);
    pf_run(2 * 384);
    nb = pf_notes(CH, 1, b, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_JV_VEL0 + GP_CHORD, 20, vnow);
    pf_run(2 * 384);
    na = pf_notes(CH, 1, a, 4000);
    for (i = 0; i + 1 < na && na == nb; i += 2)
        ok &= a[i] == b[i] && a[i + 1] == (b[i + 1] + 20 > 127 ? 127 : b[i + 1] + 20);
    CHECK(na == nb && na > 0 && ok, "JV velocity +20 on the chords (%d notes)", na / 2);
    pf_begin(GS_DILLA);
    eng_set(F_PART(GP_CHORD, PF_DEV), DV_MONOLOGUE, vnow);
    pf_run(2 * 384);
    nb = pf_notes(CH, 1, b, 4000);
    pf_begin(GS_DILLA);
    eng_set(F_PART(GP_CHORD, PF_DEV), DV_MONOLOGUE, vnow);
    eng_set(F_JV_VEL0 + GP_CHORD, 20, vnow);
    pf_run(2 * 384);
    na = pf_notes(CH, 1, a, 4000);
    CHECK(na == nb && !memcmp(a, b, (size_t)na), "JV velocity: off the JV, nothing");
    CHECK(eng_get(F_JV_VEL0 + GP_CHORD) == 20 && eng_get(F_FILL_TYPE) == 0, "settings read back");
    eng_set(F_JV_VEL0 + GP_CHORD, -100, vnow);
    CHECK(eng_get(F_JV_VEL0 + GP_CHORD) == -64, "JV velocity clamped: %d", eng_get(F_JV_VEL0 + GP_CHORD));
    printf("0.7.8: JV-1010 velocity offsets ok\n");
}

/* 0.8.0: the cowbell on a channel of its own (Grumo, 2026-12-19): its hits leave the drums' channel and the
 * Tanzbär's retune CCs stop; there they are pitched notes, the line's (Bell line) or the key's root, around C3 */
static int pf_cc(int st, int cc, int bar)
{
    int i, c = 0;
    for (i = 0; i < nlog; i++)
        c += log_[i].n == 3 && log_[i].m[0] == st && log_[i].m[1] == cc && (log_[i].t - pf_t0) / pf_per / 384 == bar;
    return c;
}
static void test_cowb_080(void)
{
    const int DR = 0x91, OWN = 0x9F, DRCC = 0xB1;   /* (16: no part of the test rig plays there) */
    uint8_t b[2000];
    int cow, all, nc, tunes, n, i, lo = 127, hi = 0, kinds = 0, seen[12] = {0}, root;
    pf_begin(GS_DETBELL);
    eng_set(F_BELL, 1, vnow);
    pf_run(3 * 384);
    cow = eng_get(F_LANE0 + L_COWB);
    all = pf_count(DR, -1, 2);
    nc = pf_count(DR, cow, 2);
    tunes = pf_cc(DRCC, 84, 2);
    CHECK(nc > 2, "0.8.0: Detroit bell techno has a cowbell (%d hits)", nc);
    pf_begin(GS_DETBELL);
    eng_set(F_BELL, 1, vnow);
    eng_set(F_COWB_CHAN, 16, vnow);
    pf_run(3 * 384);
    CHECK(pf_count(DR, cow, 2) == 0 && pf_count(DR, -1, 2) == all - nc, "0.8.0: the cowbell off the drums' channel (%d of %d left)",
          pf_count(DR, -1, 2), all - nc);
    CHECK(pf_cc(DRCC, 84, 2) == 0, "0.8.0: no retune CCs to the Tanzbär (%d before)", tunes);
    n = pf_notes(OWN, 2, b, 2000);
    for (i = 0; i < n; i += 2) {
        lo = b[i] < lo ? b[i] : lo;
        hi = b[i] > hi ? b[i] : hi;
        kinds += !seen[b[i] % 12]++;
    }
    CHECK(n / 2 == nc && lo >= 60 && hi <= 71 && kinds >= 2, "0.8.0: %d pitched cowbell notes on channel 16 (of %d), %d..%d, %d pitches",
          n / 2, nc, lo, hi, kinds);
    /* Bell line off: the key's root, octave +1 */
    pf_begin(GS_DETBELL);
    eng_set(F_BELL, 0, vnow);
    eng_set(F_COWB_CHAN, 16, vnow);
    eng_set(F_COWB_OCT, 1, vnow);
    pf_run(3 * 384);
    root = eng_get(F_ROOT) % 12;
    n = pf_notes(OWN, 2, b, 2000);
    for (i = 0, kinds = n > 0; i < n; i += 2)
        kinds &= b[i] == 72 + root;
    CHECK(kinds && n / 2 == nc, "0.8.0: Bell line off: the root, %d, on every hit (%d)", 72 + root, n / 2);
    eng_set(F_COWB_CHAN, 0, vnow);
    eng_set(F_COWB_OCT, 0, vnow);
    printf("0.8.0: cowbell channel ok\n");
}

/* 0.7.9: the style guide's suggested sounds (sound_data.h): every style has a sound for each part, valid UTF-8 of
 * the length the plugin's page is laid out for; the notes only where a part needs more than one synth or a hand. */
static int utf8_ok(const char *t)
{
    const unsigned char *u = (const unsigned char *)t;
    while (*u) {
        int n = *u < 0x80 ? 0 : (*u & 0xE0) == 0xC0 ? 1 : (*u & 0xF0) == 0xE0 ? 2 : -1;
        if (n < 0 || *u < 0x20)
            return 0;
        for (u++; n > 0; n--, u++)
            if ((*u & 0xC0) != 0x80)
                return 0;
    }
    return 1;
}
static void test_sounds_079(void)
{
    int notes = 0;
    for (int st = 0; st < GEN_NSTYLES; st++) {
        for (int w = 0; w < SH_COUNT; w++) {
            const char *t = eng_sound_hint(st, w);
            CHECK(t && utf8_ok(t) && strlen(t) <= 2 * 160, "0.7.9: a style's suggested sound is short, valid UTF-8");
            if (w != SH_NOTE)
                CHECK(t[0], "0.7.9: every style suggests a sound for every part");
            else
                notes += t[0] != 0;
        }
    }
    CHECK(notes == 3 && strstr(eng_sound_hint(GS_DUBSTEP, SH_NOTE), "Hades") &&
          strstr(eng_sound_hint(GS_JUNGLE, SH_NOTE), "#43"), "0.7.9: the notes for Dubstep, Drum and bass and Jungle");
    CHECK(strstr(eng_sound_hint(GS_DILLA, SH_LEAD), "#1 Dilla EP") && strstr(eng_sound_hint(GS_ACIDTECH, SH_BASS), "MB-33"),
          "0.7.9: the guide's rows, and the three styles written after it");
    CHECK(!eng_sound_hint(-1, SH_DRUMS)[0] && !eng_sound_hint(GEN_NSTYLES, SH_DRUMS)[0] &&
          !eng_sound_hint(GS_DILLA, SH_COUNT)[0], "0.7.9: out of range gives \"\"");
    printf("0.7.9: suggested sounds ok\n");
}

/* 0.18.0 (gen1-style-accuracy.md): the corrected styles, the written step of a hit that sounds early, and the hats'
 * levels from every source */
typedef struct { int n, lo, hi, sum; } hlv_t;
static void hat_stats(int bars, int chn, int note, hlv_t out[3])   /* by place: the beat, the "and", the other sixteenths */
{
    int i, k;
    for (k = 0; k < 3; k++)
        out[k].n = out[k].sum = out[k].hi = 0, out[k].lo = 999;
    for (i = 0; i < nlog; i++) {
        const int64_t pos = (log_[i].t - pf_t0) / pf_per;
        const int u = (int)((pos + 6) % 96), v = log_[i].m[2];
        if (log_[i].n != 3 || log_[i].m[0] != (0x90 | chn) || !v || log_[i].m[1] != note || pos >= bars * 384)
            continue;
        k = u % 24 > 15 ? 2 : u < 24 ? 0 : u >= 48 && u < 72 ? 1 : 2;   /* (a ratchet's repeats: with the last) */
        out[k].n++, out[k].sum += v;
        out[k].lo = v < out[k].lo ? v : out[k].lo, out[k].hi = v > out[k].hi ? v : out[k].hi;
    }
}
static void hat_run(int style, int mode, int dens, int bars)
{
    int p;
    pf_begin(style);
    for (p = 0; p < GEN_NPARTS; p++)
        eng_set(F_PART(p, PF_ON), p == GP_DRUMS, vnow);
    eng_set(F_PART(GP_DRUMS, PF_MODE), mode, vnow);
    eng_set(F_PART(GP_DRUMS, PF_DENS), dens, vnow);
    pf_run((uint32_t)bars * 384u);
}
static unsigned lane_bits(int note, int bar, int early)      /* the sixteenths a note starts on, `early` subticks allowed for */
{
    unsigned m = 0;
    int i;
    for (i = 0; i < nlog; i++) {
        const int64_t pos = (log_[i].t - pf_t0) / pf_per + early - bar * 384;
        if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] && log_[i].m[1] == note && pos >= 0 && pos < 384)
            m |= 1u << (pos / 24);
    }
    return m;
}
static void test_acc_018(void)
{
    static uint8_t a[4096], b[4096];
    const int CH = 43, OH = 39, SN = 37, KK = 36, CP = 41;
    hlv_t h[3], o[3];
    int st, m, i, k, lo, hi, n, bad, diff;
    unsigned kicks[32];
    CHECK(eng_get(F_LANE0 + L_CHH) == CH && eng_get(F_LANE0 + L_OHH) == OH && eng_get(F_LANE0 + L_SNARE) == SN &&
          eng_get(F_LANE0 + L_KICK) == KK && eng_get(F_LANE0 + L_CLAP) == CP, "0.18.0: the Tanzbär's notes");
    /* the steps, and the tempo ranges */
    hat_run(GS_DETROIT, DM_STYLE, 64, 8);
    for (i = 0; i < 7; i += i % 4 == 2 ? 2 : 1)                 /* (not the fills' bars) */
        CHECK((lane_bits(KK, i, 6) & 0xBFFF) == 0x1111, "Detroit techno bar %d: kick %04x", i, lane_bits(KK, i, 6));
    hat_run(GS_ACIDDREAM, DM_STYLE, 64, 3);
    CHECK(lane_bits(KK, 0, 6) == 0x1111 && lane_bits(KK, 1, 6) == 0x1111, "Acid house: kick %04x", lane_bits(KK, 0, 6));
    gen_style_bpm(GS_BROKEN, &lo, &hi);
    gen_style_bpm(GS_HALFTIME, &k, &n);
    CHECK(lo == 115 && hi == 130 && k == 160 && n == 175, "tempo ranges %d-%d, %d-%d", lo, hi, k, n);
    /* ... which don't move the tempo when a style is only set, as a saved project or a preset does */
    eng_set(F_TEMPO, 101, vnow);
    eng_set(F_STYLE, GS_HALFTIME, vnow);
    CHECK(eng_get(F_TEMPO) == 101, "setting a style moved the tempo to %d", eng_get(F_TEMPO));
    /* Dilla: the snare and claps 10 early, still on their written steps (the grid, Marble, the ghosts); the claps in
     * pairs, the second later and softer; the kick another bar over 16, the same again for the same seed and bar */
    hat_run(GS_DILLA, DM_STYLE, 64, 32);
    for (i = bad = n = 0; i < nlog; i++) {
        const int64_t pos = (log_[i].t - pf_t0) / pf_per % 384;
        if (log_[i].n != 3 || log_[i].m[0] != 0x91 || !log_[i].m[2] || log_[i].m[1] != SN || log_[i].m[2] < 105)
            continue;
        if (pos < 5 * 24)
            n++, bad += pos < 96 - 13 || pos > 96 - 7;
    }
    CHECK(n >= 24 && !bad, "Dilla's snare on 5: %d of %d not 10 early", bad, n);
    for (i = diff = 0; i < 16; i++) {
        kicks[i] = lane_bits(KK, i, 6);
        CHECK(kicks[i] & 1, "Dilla bar %d: no kick on 1", i);
        for (k = 0; k < i && kicks[k] != kicks[i]; k++)
            ;
        diff += k == i;
    }
    CHECK(diff >= 7, "Dilla's kick: %d different bars of 16", diff);
    hat_run(GS_DILLA, DM_STYLE, 64, 16);
    for (i = bad = 0; i < 16; i++)
        bad += lane_bits(KK, i, 6) != kicks[i];
    CHECK(!bad, "Dilla's kick: %d bars differ the second time", bad);
    hat_run(GS_DILLA, DM_STYLE, 110, 16);
    for (i = n = bad = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] && log_[i].m[1] == CP) {
            for (k = i + 1; k < nlog && !(log_[k].m[0] == 0x91 && log_[k].m[2] && log_[k].m[1] == CP); k++)
                ;
            n++;
            bad += k == nlog || log_[k].m[2] >= log_[i].m[2] || log_[k].t - log_[i].t < 3 * pf_per || log_[k].t - log_[i].t > 5 * pf_per;
            i = k;
        }
    CHECK(n >= 8 && !bad, "Dilla's claps: %d of %d pairs not a flam", bad, n);
    pf_begin(GS_DILLA);
    eng_set(F_FILL_EVERY, 1, vnow);
    for (k = 0; k < 8; k++) {
        const gev_t *e;
        pf_run(384);
        e = &wb->ev[GEV_OFF[GP_DRUMS]];
        CHECK((wb->lanes[L_SNARE] & 0x1110u) == 0x1010u, "Dilla's snares recorded on %04x", wb->lanes[L_SNARE]);
        for (i = bad = 0; i < wb->n[GP_DRUMS]; i++)
            if (e[i].kind == EV_NOTE && e[i].a == lnote(L_SNARE) && e[i].b > 100)
                bad += !(wb->lanes[L_SNARE] >> e[i].st & 1u) || !snare_src(e[i].st, 64);
        CHECK(!bad, "%d snares not where Marble hears them", bad);
    }
    /* Soulquarians: the snare on the grid, the chords and the bass about 6 late; the lazy bass elsewhere as before */
    pf_begin(GS_SOULQ);
    eng_set(F_FEEL, 8, vnow);
    eng_set(F_PART(GP_BASS, PF_MODE), BM_STYLE, vnow);
    pf_run(16 * 384);
    for (m = 0; m < 3; m++) {
        const int who = m == 0 ? 0x91 : m == 1 ? 0x92 : 0x94;
        int64_t sum = 0;
        for (i = n = 0; i < nlog; i++) {
            const int64_t pos = (log_[i].t - pf_t0) / pf_per;
            const int off = (int)((pos + 10) % 48) - 10;       /* (the even sixteenths: no swing) */
            if (log_[i].n != 3 || log_[i].m[0] != who || !log_[i].m[2] || off > 12 || pos < 20)
                continue;
            if (m == 0 && (log_[i].m[1] != SN || log_[i].m[2] < 105))
                continue;
            sum += off, n++;
        }
        CHECK(n > 8 && sum * 10 / n >= (m ? 45 : -10) && sum * 10 / n <= (m ? 75 : 10), "Soulquarians %s: %d hits, %d/10 late",
              m == 0 ? "snare" : m == 1 ? "chords" : "bass", n, (int)(sum * 10 / n));
    }
    /* The hats at full weight: 80 on the beat, 66 on the "and", 44 between (P-Funk's grid writes those at 77%) */
    hat_run(GS_PFUNK, DM_STYLE, 64, 32);
    hat_stats(32, 1, CH, h);
    CHECK(abs(h[0].sum / h[0].n - 80) <= 3 && abs(h[1].sum / h[1].n - 66) <= 3 && abs(h[2].sum / h[2].n - 34) <= 3 &&
          h[0].hi - h[0].lo >= 14 && h[0].hi <= 95 && h[0].lo >= 65,
          "P-Funk's hats: %d (%d-%d), %d, %d", h[0].sum / h[0].n, h[0].lo, h[0].hi, h[1].sum / h[1].n, h[2].sum / h[2].n);
    /* a drum machine's: the same means, within 3 */
    hat_run(GS_ELECTRO, DM_STYLE, 64, 32);
    hat_stats(32, 1, CH, h);
    CHECK(abs(h[0].sum / h[0].n - 80) <= 2 && h[0].hi <= 83 && h[0].lo >= 77 && h[1].hi <= 69 && h[1].lo >= 63 && h[0].hi > h[0].lo,
          "Electro's hats: %d-%d, %d-%d", h[0].lo, h[0].hi, h[1].lo, h[1].hi);
    /* the contour: the same place differs from bar to bar, the same bar twice doesn't */
    hat_run(GS_PFUNK, DM_STYLE, 64, 8);
    for (k = 0; k < 2; k++) {
        n = pf_notes(0x91, k, k ? b : a, 4096);
        CHECK(n > 28, "P-Funk bar %d: %d notes", k, n / 2);
    }
    CHECK(memcmp(a, b, (size_t)n) != 0, "two bars of hats alike");
    hat_run(GS_PFUNK, DM_STYLE, 64, 8);
    CHECK(pf_notes(0x91, 1, a, 4096) == n && !memcmp(a, b, (size_t)n), "the same bar again: other velocities");
    /* every other source: at or under the targets and 14 (the hand's 8 + 6), and the hats still there */
    for (m = 0; m < NDM; m++)
        for (k = 0; k < 6; k++) {
            hat_run(k == 5 ? GS_NATIVE : GS_PFUNK, m, k == 1 ? 127 : k == 4 ? 100 : 64, 0);
            eng_set(F_HAT_DENS, k == 2 ? 3 : 0, vnow);
            eng_set(F_G_EUCLID, k == 3, vnow);
            eng_set(F_RATCHET, k == 4 ? 127 : 0, vnow);
            pf_run(16 * 384);
            hat_stats(16, 1, CH, h);
            hat_stats(16, 1, OH, o);
            CHECK(h[0].n + h[1].n + h[2].n > 16, "mode %d case %d: %d hats", m, k, h[0].n + h[1].n + h[2].n);
            CHECK(h[0].hi <= 97 && h[1].hi <= 80 && h[2].hi <= (k == 4 || (m == DM_GRIDS && k != 5) ? 80 : 58) && o[0].hi <= 94 && o[1].hi <= 94 &&
                  o[2].hi <= 94, "mode %d case %d: hats up to %d %d %d, open %d %d %d", m, k, h[0].hi, h[1].hi, h[2].hi,
                  o[0].hi, o[1].hi, o[2].hi);
        }
    /* Wu-Tang's near-silent hats stay so */
    hat_run(GS_WUTANG, DM_STYLE, 64, 16);
    hat_stats(16, 1, CH, h);
    CHECK(h[0].n + h[1].n > 16 && h[0].hi <= 36 && h[1].hi <= 36, "Wu-Tang's hats up to %d, %d", h[0].hi, h[1].hi);
    /* a ratchet's repeats below the hat they follow: Trap's own, and Ratchets in every mode */
    for (m = 0; m <= NDM; m++) {
        hat_run(m < NDM ? GS_ELECTRO : GS_TRAP, m % NDM, 80, 0);
        eng_set(F_RATCHET, m < NDM ? 127 : 0, vnow);
        pf_run(32 * 384);
        for (i = n = bad = 0, k = -1; i < nlog; i++) {
            if (log_[i].n != 3 || log_[i].m[0] != 0x91 || !log_[i].m[2] || log_[i].m[1] != CH)
                continue;
            if (((log_[i].t - pf_t0) / pf_per + 3) % 24 <= 6)
                k = log_[i].m[2];                            /* (on a sixteenth: a hat of its own) */
            else
                n++, bad += log_[i].m[2] >= k;
        }
        CHECK((n > 8 || m == DM_GRIDS || m == DM_TURING) && !bad, "ratchets, mode %d: %d of %d as loud as their hat", m, bad, n);
    }
    eng_set(F_RATCHET, 0, vnow);
    /* Hat level: every hat scaled, nothing else; 0 changes nothing; no hat above 127 or lost */
    for (st = 0; st < 3; st++) {
        static const int LV[3] = {-50, 0, 50};
        pf_begin(GS_PFUNK);
        eng_set(F_HAT_LEVEL, LV[st], vnow);
        pf_run(4 * 384);
        hat_stats(4, 1, CH, &h[0]);
        hat_stats(4, 1, SN, o);
        a[st * 4] = (uint8_t)(h[0].sum / h[0].n);
        a[st * 4 + 1] = (uint8_t)h[0].n;
        a[st * 4 + 2] = (uint8_t)(o[0].sum / o[0].n);
    }
    CHECK(abs(a[0] * 2 - a[4]) <= 2 && abs(a[8] - a[4] * 3 / 2) <= 2 && a[1] == a[5] && a[9] == a[5] && a[2] == a[6] && a[10] == a[6],
          "Hat level -50 / 0 / +50: %d %d %d", a[0], a[4], a[8]);
    eng_range(F_HAT_LEVEL, &lo, &hi);
    CHECK(lo == -50 && hi == 50 && F_HAT_LEVEL == F_COUNT - 1, "Hat level's range %d..%d, the last setting", lo, hi);
    eng_set(F_HAT_LEVEL, 0, vnow);
    /* on the ST-224 the levels are the poly pressures: the hats' pad follows them */
    pf_begin(GS_PFUNK);
    eng_set(F_PART(GP_DRUMS, PF_DEV), DV_ST224, vnow);
    pf_run(16 * 384);
    for (i = n = 0, lo = 999, hi = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0xA1 && log_[i].m[1] == GEN_ST_LEVEL0 + 4)
            n++, lo = log_[i].m[2] < lo ? log_[i].m[2] : lo, hi = log_[i].m[2] > hi ? log_[i].m[2] : hi;
    CHECK(n > 32 && lo >= 15 && lo <= 35 && hi >= 58 && hi <= 74, "the ST-224's hat pad: %d levels, %d to %d", n, lo, hi);
    eng_set(F_PART(GP_DRUMS, PF_DEV), DV_TANZBAR, vnow);
    printf("0.18.0: corrected styles, written steps, hats' levels ok\n");
}

/* 0.19.0, batch [F]: James Brown funk and Old School B as measured from the records, New jazz as designed; and
 * Grumo's notes on 0.18.0 (Dilla's kick never on the sixteenth before a snare, Punk-funk's cowbell softer) */
static int step_vel(int note, int bar, int step, int early)     /* the loudest hit written about there; 0: none */
{
    int i, best = 0;
    for (i = 0; i < nlog; i++) {
        const int64_t pos = (log_[i].t - pf_t0) / pf_per + early - bar * 384 - step * 24;
        if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] > best && log_[i].m[1] == note && pos >= 0 && pos < 24)
            best = log_[i].m[2];
    }
    return best;
}
static void test_batch_f_0190(void)
{
    const int CH = 43, OH = 39, SN = 37, KK = 36, CP = 41, CB = 45;
    int b, i, k, n, nine = 0, bad, hi = 0, lo = 0, nh = 0, nl = 0, sn = 0, gh10 = 0, gh8 = 0;
    CHECK(GS_JBFUNK == 89 && GS_NEWJAZZ == 90 && GS_OLDSCHOOLB == 91 && GEN_NSTYLES == 92, "the new styles' numbers");
    CHECK(!gen_style_tanz(GS_JBFUNK) && !gen_style_tanz(GS_NEWJAZZ) && gen_style_tanz(GS_OLDSCHOOLB) &&
          gen_style_cat(GS_JBFUNK) == CAT_FNK && gen_style_cat(GS_NEWJAZZ) == CAT_FNK && gen_style_cat(GS_OLDSCHOOLB) == CAT_HIP,
          "the new styles' genres and the Tanzbär switch");
    /* James Brown funk */
    hat_run(GS_JBFUNK, DM_STYLE, 64, 32);
    for (b = bad = 0; b < 32; b++) {
        const unsigned kk = lane_bits(KK, b, 6), ss = lane_bits(SN, b, 6), cc = lane_bits(CH, b, 6), oo = lane_bits(OH, b, 6);
        if (b % 4 == 3) {                                /* the fill: 13 and 14, then nothing */
            CHECK((ss >> 12) == 1 && (kk >> 12) == 2 && !(cc >> 12) && !(oo >> 12), "James Brown bar %d: the stop: %04x %04x %04x %04x",
                  b, kk, ss, cc, oo);
            continue;
        }
        nine += kk >> 8 & 1;
        bad += (kk & ~0x100u) != 0x2405 || ss != 0x9290 || cc != 0xDF7F || oo != 0x2080;
        for (k = 0; k < 16; k++) {
            const int v = step_vel(CH, b, k, 6);
            if (k == 6 || k == 14)
                hi += v, nh++;
            else if (v)
                lo += v, nl++;
        }
        sn += step_vel(SN, b, 4, 6), gh10 += step_vel(SN, b, 9, 6), gh8 += step_vel(SN, b, 7, 6);
    }
    CHECK(!bad && nine >= 4 && nine <= 18, "James Brown: %d bars off the measured pattern, the kick on 9 in %d of 24", bad, nine);
    CHECK(abs(hi / nh - 80) <= 4 && abs(lo / nl - 40) <= 4, "James Brown's hats: accents %d, the others %d", hi / nh, lo / nl);
    CHECK(gh10 * 100 / sn >= 42 && gh10 * 100 / sn <= 56 && gh8 * 100 / sn >= 23 && gh8 * 100 / sn <= 36,
          "James Brown's ghosts: 10 at %d%%, 8 at %d%% of the backbeat", gh10 * 100 / sn, gh8 * 100 / sn);
    hat_run(GS_JBFUNK, DM_STYLE, 120, 0);
    eng_set(F_HAT_DENS, 3, vnow);
    pf_run(3 * 384);
    for (b = bad = 0; b < 3; b++)
        bad += (lane_bits(CH, b, 6) & 0x2080) != 0;
    CHECK(!bad, "James Brown: a closed hat on its open ones with Hat density in %d bars", bad);
    /* ... and the whole band stops with the drums: no note starts or goes on in the last eighth; the bass on the One loud */
    for (k = 0; k < 2; k++) {
        int acc = 0, on = 0, ons = 0;
        int64_t held[16][128];
        memset(held, 0, sizeof held);
        pf_begin(GS_JBFUNK);
        eng_set(F_PART(GP_BASS, PF_DEV), DV_GENERIC, vnow);
        eng_set(F_PART(GP_CHORD, PF_MODE), k ? CM_PAD : CM_STYLE, vnow);
        pf_run(8 * 384);
        for (i = bad = 0; i < nlog; i++) {
            const int64_t pos = (log_[i].t - pf_t0) / pf_per;
            const int st = log_[i].m[0] & 0xF0, c = log_[i].m[0] & 15, d1 = log_[i].m[1];
            if (log_[i].n != 3 || (st != 0x90 && st != 0x80))
                continue;
            if (st == 0x90 && log_[i].m[2]) {
                held[c][d1] = pos + 1;
                bad += (pos % 1536) >= 1152 + 336 - 6 && (pos % 1536) < 1530;
                if (c == GP_BASS + 1 && pos % 384 <= 6)
                    ons++, acc += log_[i].m[2] >= 110;
            } else if (held[c][d1]) {
                const int64_t from = held[c][d1] - 1;
                on += from / 1536 == pos / 1536 && from % 1536 < 1152 + 336 && pos % 1536 > 1152 + 336 + 2;
                on += from / 1536 != pos / 1536;
                held[c][d1] = 0;
            }
        }
        CHECK(!bad && !on, "James Brown's stop (chords %s): %d notes start in it, %d sound through it", k ? "held" : "short", bad, on);
        CHECK(ons >= 6 && acc == ons, "James Brown's bass: %d of %d Ones accented", acc, ons);
    }
    /* New jazz: eight bars on the grid, eight with the snare early and every beat's swing its own; the bass never moves */
    hat_run(GS_NEWJAZZ, DM_STYLE, 64, 0);
    eng_set(F_PART(GP_BASS, PF_ON), 1, vnow);
    pf_run(32 * 384);
    {
        int off = 0, early = 0, ne = 0, nb = 0, sw_lo = 99, sw_hi = -99;
        for (i = 0; i < nlog; i++) {
            const int64_t pos = (log_[i].t - pf_t0) / pf_per;
            const int bar = (int)(pos / 384), d = (int)((pos + 12) % 24) - 12, step = (int)((pos + 12) / 24 % 16);
            if (log_[i].n != 3 || (log_[i].m[0] & 0xF0) != 0x90 || !log_[i].m[2] || bar >= 32)
                continue;
            if (log_[i].m[0] == 0x94)
                nb++, off += d != 0;
            else if (log_[i].m[0] == 0x91 && !(bar & 8))
                off += abs(d) > 2;
            else if (log_[i].m[0] == 0x91 && log_[i].m[1] == SN && step == 4 && log_[i].m[2] > 100)
                ne++, early += d >= -9 && d <= -5;
            else if (log_[i].m[0] == 0x91 && log_[i].m[1] == CH && (step & 1))
                sw_lo = d < sw_lo ? d : sw_lo, sw_hi = d > sw_hi ? d : sw_hi;
        }
        CHECK(!off && nb > 40, "New jazz: %d hits off the grid in the straight bars or the bass (%d notes)", off, nb);
        CHECK(ne >= 10 && early == ne, "New jazz: %d of %d snares early in Dilla time", early, ne);
        CHECK(sw_lo <= 4 && sw_hi >= 8, "New jazz's uneven swing: %d to %d subticks", sw_lo, sw_hi);
    }
    /* Old School B, every bar alike: kick 1 2 11, snare 5 8 13, clap 3 6 9 12 about half as loud; no hats, no cowbell */
    hat_run(GS_OLDSCHOOLB, DM_STYLE, 64, 8);
    for (b = bad = 0, hi = lo = 0, n = 0; b < 8; b++) {
        if (b % 4 == 3)
            continue;
        bad += lane_bits(KK, b, 6) != 0x403 || lane_bits(SN, b, 6) != 0x1090 || lane_bits(CP, b, 6) != 0x924 ||
               lane_bits(CH, b, 6) || lane_bits(OH, b, 6) || lane_bits(CB, b, 6);
        for (k = 4; k <= 12; k++) {
            const int v = step_vel(SN, b, k, 6), c = step_vel(CP, b, k, 6);
            bad += (v && abs(v - 116) > 2) || (c && abs(c - 69) > 2);
        }
    }
    CHECK(!bad, "Old School B: %d bars or hits off the measured pattern", bad);
    /* Dilla's kick leaves the sixteenth before a snare alone; Punk-funk's cowbell */
    hat_run(GS_DILLA, DM_STYLE, 127, 16);
    for (b = bad = 0; b < 16; b++)
        if (b % 4 != 3)
            for (k = 3; k <= 11; k += 8)
                bad += dilla_kick(k) != '0';
    for (bb = 0; bb < 64; bb++)
        bad += dilla_kick(3) != '0' || dilla_kick(11) != '0';
    CHECK(!bad, "Dilla: a kick on the sixteenth before a snare in %d bars", bad);
    hat_run(GS_PUNKFUNK, DM_STYLE, 64, 4);
    for (i = n = lo = 0; i < nlog; i++)
        if (log_[i].n == 3 && log_[i].m[0] == 0x91 && log_[i].m[2] && log_[i].m[1] == CB)
            n++, lo += log_[i].m[2];
    CHECK(n > 20 && abs(lo / n - 70) <= 3, "Punk-funk's cowbell: %d hits at %d", n, n ? lo / n : 0);
    printf("0.19.0: batch [F] ok\n");
}

/* 0.23.0: a control moved while the song plays: every style, eight bars in the plugin's blocks (2.9 ms), the control one
 * step on every 20 ms from the second bar, so over every bar line. One that touches no part that plays: every message
 * the same as untouched, to the subtick. One that moves the hits a little (Swing, Feel): each still plays once. (Before,
 * a bar made again in its first eighth of a beat began again from its top: six downbeats for one.) */
static int moved_run(int style, int id, int wide, msg_t *out, int max)
{
    const int64_t per = 625000000LL / 100, t0 = 5000 * MS;
    const uint32_t N = 96u * 4u * 8u;
    uint32_t pos = 0;
    int n = 0, base, lo, hi;
    double at = 0.0, next = 20.0;
    core_setup(style);
    eng_set(F_TEMPO, 100, vnow);
    eng_set(F_CLOCK, CLK_INT, vnow);
    eng_set(F_PART(GP_RAND, PF_ON), 0, vnow);
    eng_set(F_BELL, style % 3 == 0, vnow);       /* (a cowbell line's tunings are messages too) */
    base = eng_get(id);
    eng_range(id, &lo, &hi);
    while (pos < N) {
        uint32_t to;
        if (wide && at >= next && pos > 384u) {  /* (up and down by `wide`) */
            const int k = n++ % (2 * wide), v = base + (k < wide ? k : 2 * wide - k);
            eng_set(id, v > hi ? hi : v < lo ? lo : v, t0 + (int64_t)(at * 1e6));
            next += 20.0;
        }
        at += 2.9;
        to = (uint32_t)(at * 1e6 / (double)per);
        to = to > N ? N : to;
        if (to > pos)
            eng_render(1, pos, to - pos, t0 + (int64_t)pos * per, per);
        pos = to;
    }
    n = core_ons(t0, t0 + (int64_t)N * per, out, max);
    eng_render(0, 0, 4, t0 + (int64_t)N * per, per);        /* (stopped: what still sounds let go) */
    return n;
}
static void test_join_0230(void)
{
    static msg_t a[20000], b[20000];
    static const int ID[5] = {F_M_BIAS, F_G_ROT0, F_HAT_LEVEL, F_SWING, F_FEEL};
    static const char *const NM[5] = {"Marble's Bias", "Grids' rotation", "Hat level", "Swing", "Feel"};
    int s, k, i, j, na, nb;
    for (k = 0; k < 5; k++)
        for (s = 0; s < GEN_NSTYLES; s++) {
            core_notes_only = k >= 2;
            na = moved_run(s, ID[k], 0, a, 20000);
            nb = moved_run(s, ID[k], k < 3 ? 8 : 4, b, 20000);
            CHECK(na > 50, "style %d plays %d messages", s, na);
            if (k < 2) {
                CHECK(!core_same(a, na, 0, b, nb, 0), "style %d: %s, which nothing plays with, moved: %d messages, not %d",
                      s, NM[k], nb, na);
            } else {
                int far = 0;                     /* (each note of the one has its own in the other, near its place) */
                CHECK(nb == na, "style %d: %s moved: %d notes, not %d", s, NM[k], nb, na);
                for (i = 0; i < na; i++) {
                    for (j = 0; j < nb && !(b[j].n == 3 && b[j].m[0] == a[i].m[0] && b[j].m[1] == a[i].m[1] &&
                                            llabs(b[j].t - a[i].t) < 23 * (625000000LL / 100)); j++)
                        ;
                    if (j < nb)
                        b[j].n = 0;
                    else
                        far++;
                }
                CHECK(!far, "style %d: %s moved: %d notes lost", s, NM[k], far);
            }
            check_no_stuck(NM[k]);
        }
    core_notes_only = 0;
}

/* 0.25.0: Miami bass's kick, Soulquarians' mixolydian progression, Jazz-funk's chords and bass (Gemini's melodic
 * reports, checked). The bass as heard: the note on each sixteenth of a bar (0 none), within a third of a step. */
static int bass_step(int bar, int step)
{
    int i;
    for (i = 0; i < nlog; i++) {
        const int64_t pos = (log_[i].t - pf_t0) / pf_per - bar * 384 - step * 24;
        if (log_[i].n == 3 && log_[i].m[0] == 0x94 && log_[i].m[2] && pos > -8 && pos < 12)
            return log_[i].m[1];
    }
    return 0;
}
static void jazz_begin(int seed, int mode)
{
    pf_begin(GS_JAZZFUNK);
    eng_set(F_SEED, seed, vnow);
    eng_set(F_SWING, 0, vnow);
    eng_set(F_PART(GP_BASS, PF_MODE), mode, vnow);
}
static void test_melodic_0250(void)
{
    static const uint8_t WANT[4][2] = {{0, Q_MAJ}, {10, Q_MAJ}, {7, Q_MIN7}, {5, Q_9}};
    int b, i, k, n, seed, bad, root, seen = 0, walks[5] = {0}, kinds = 0, cham = 0, same = 0;
    uint32_t pairs = 0;
    /* Miami bass: 1, 7, 11, and the locked bass on them */
    pf_begin(GS_MIAMI);
    eng_set(F_SWING, 0, vnow);
    pf_run(3 * 384);
    CHECK(eng_get(F_PART(GP_DRUMS, PF_DENS)) == 64, "Miami bass at the default density");
    for (b = bad = 0; b < 3; b++) {
        bad += lane_bits(36, b, 6) != 0x0441;
        for (i = 0; i < 16; i++)
            bad += !!bass_step(b, i) != (i == 0 || i == 6 || i == 10);
    }
    CHECK(!bad, "Miami bass: the kick or its bass off 1, 7, 11 (%d)", bad);
    /* Soulquarians, Major: some seeds draw I-bVII-v7-IV9, a bar each; none the old I-iii-IV-iv */
    for (seed = 0; seed < 64; seed++) {
        pf_begin(GS_SOULQ);
        eng_set(F_MINOR, 0, vnow);
        eng_set(F_SEED, seed, vnow);
        pf_run(384);
        CHECK(cur_prog() != &PROG_MAJ[11], "Soulquarians still has the old progression");
        if (cur_prog() != &PROG_MAJ[15])
            continue;
        seen++;
        for (b = 0; b < 8; b++)
            for (k = 0; k < 2; k++) {
                const chord_t c = chord_at((uint32_t)b, k);
                CHECK(c.root == (g.c->root + WANT[b % 4][0]) % 12 && c.q == WANT[b % 4][1], "Soulquarians bar %d: %d %d", b, c.root, c.q);
            }
    }
    CHECK(seen > 6, "Soulquarians: the new progression on %d of 64 seeds", seen);
    /* Jazz-funk: over i7-IV7 (and its other progressions) */
    for (seed = 0, seen = 0; seed < 200; seed++) {
        int note[9][16], pr[2];
        jazz_begin(seed, BM_STYLE);
        pf_run(9 * 384);
        if (cur_prog() == &PROG_MIN[34])
            seen++;
        CHECK(cur_prog() != &PROG_MIN[1], "Jazz-funk still has two bars a chord");
        for (b = 0; b < 9; b++)
            for (i = 0; i < 16; i++)
                note[b][i] = bass_step(b, i);
        for (b = 0; b < 8; b++) {
            const chord_t c = chord_at((uint32_t)b, 0);
            const uint16_t cm = chord_mask(c);
            CHECK(note[b][0] && note[b][0] % 12 == c.root, "seed %d bar %d: the downbeat is %d, not the root %d", seed, b, note[b][0], c.root);
            CHECK(note[b][3] && note[b][6] && !note[b][1] && !note[b][2] && !note[b][4] && !note[b][5], "seed %d bar %d: no tresillo", seed, b);
            for (i = 3; i <= 6; i += 3)
                CHECK((cm >> (note[b][i] % 12) & 1) && (note[b][i] % 12 - c.root + 12) % 12 != (c.q == Q_MAJ9 || c.q == Q_9 || c.q == Q_13 ? 4 : 3),
                      "seed %d bar %d step %d: %d is no root, fifth or seventh", seed, b, i, note[b][i]);
            for (n = 0; n < 4 && note[b][15 - n] == note[b + 1][0] - 1 - n; n++)
                ;
            CHECK(n >= 2, "seed %d bar %d: a walk-up of %d into %d", seed, b, n, note[b + 1][0]);
            walks[n]++;
        }
        /* the riff's two bars, as intervals; Chameleon's pair is 7th under, root and 5th, 7th, whichever bar comes first */
        root = 0;
        for (k = 0; k < 2; k++) {
            root = note[k][0];
            pr[k] = (note[k][3] - root + 24) * 64 + note[k][6] - root + 24;
        }
        {
            const int s0 = QN[chord_at(0, 0).q] >= 4 ? QIV[chord_at(0, 0).q][3] : 10, s1 = QN[chord_at(1, 0).q] >= 4 ? QIV[chord_at(1, 0).q][3] : 10;
            cham += pr[0] == (s0 - 12 + 24) * 64 + 24 && pr[1] == (7 + 24) * 64 + s1 + 24;
            cham += pr[1] == (s1 - 12 + 24) * 64 + 24 && pr[0] == (7 + 24) * 64 + s0 + 24;
            same += pr[0] == pr[1] && s0 == s1;
        }
        pairs |= 1u << (gh((uint32_t)pr[0], (uint32_t)pr[1]) & 31);
        CHECK(memcmp(note[0], note[2], sizeof note[0]) || memcmp(note[1], note[3], sizeof note[0]) || seed > 190,
              "seed %d: two bars over and over", seed);
    }
    for (i = 0; i < 32; i++)
        kinds += pairs >> i & 1;
    CHECK(seen > 25, "Jazz-funk: i7-IV7 on %d of 200 seeds", seen);
    CHECK(!cham && !same && kinds >= 16, "Jazz-funk: Chameleon's pair %d times, the same bar twice %d, %d kinds", cham, same, kinds);
    CHECK(walks[2] > 200 && walks[3] > 200 && walks[4] > 200, "Jazz-funk's walks: %d of 2, %d of 3, %d of 4", walks[2], walks[3], walks[4]);
    /* less Density: the tresillo goes, the downbeat stays; its own Mode Herbie and the styles that share it: the old line */
    jazz_begin(5, BM_STYLE);
    eng_set(F_PART(GP_BASS, PF_DENS), 0, vnow);
    pf_run(4 * 384);
    for (b = bad = 0; b < 4; b++)
        for (i = 0; i < 16; i++)
            bad += !!bass_step(b, i) != (i == 0 || (i == 8 && chord_at((uint32_t)b, 0).root != chord_at((uint32_t)b, 1).root));
    CHECK(!bad, "Jazz-funk's bass at Density 0 (%d)", bad);
    for (seed = k = 0; seed < 20; seed++) {
        jazz_begin(seed, BM_HERBIE);
        pf_run(4 * 384);
        for (b = 0; b < 4; b++)
            k += bass_step(b, 3) && bass_step(b, 6) && bass_step(b, 14) && bass_step(b, 15);
    }
    CHECK(k < 8, "Mode Herbie plays the new line (%d)", k);
    printf("0.25.0: Miami bass, Soulquarians, Jazz-funk ok\n");
}

/* 0.27.0: the singing leads (G-Funk and its kind): notes held over into the next, across the bar line too; ornaments;
 * vibrato on the mod wheel, up on a note that stands and always back down; Flair 0 plain; only what each device takes */
static void sing_run(int style, int dev, int flair, int seed, int bars)
{
    pf_begin(style);
    for (int p = 0; p < GEN_NPARTS; p++)
        eng_set(F_PART(p, PF_ON), p == GP_LEAD, vnow);
    eng_set(F_PART(GP_LEAD, PF_CHAN), 4, vnow);
    eng_set(F_PART(GP_LEAD, PF_DEV), dev, vnow);
    eng_set(F_PART(GP_LEAD, PF_FLAIR), flair, vnow);
    eng_set(F_SEED, seed, vnow);
    nlog = 0;
    pf_run((uint32_t)bars * 384);
}
static void test_sing_0270(void)
{
    static const int DEVS[4] = {DV_MONOLOGUE, DV_JV1010, DV_HADES, DV_MB33};
    static const int STY[4] = {GS_GFUNK, GS_PFUNK, GS_CHOPPED, GS_JAZZFUNK};
    int notes[4] = {0}, legato[4] = {0}, wheel[4] = {0}, gn = 0, gl = 0, over = 0, lines = 0, plain = 0, sung = 0;
    for (int d = 0; d < 4; d++)
        for (int seed = 0; seed < 60; seed++) {
            const int st = STY[seed & 3];
            int held = 0, w = 0, most = 0;
            sing_run(st, DEVS[d], 65, seed, 8);
            for (int i = 0; i < nlog; i++) {
                const uint8_t *m = log_[i].m;
                const int64_t pos = (log_[i].t - pf_t0) / pf_per;
                if ((m[0] & 0xF0) == 0x90 && m[2]) {
                    notes[d]++;
                    legato[d] += held > 0;
                    if (st == GS_GFUNK && !d)
                        gn++, gl += held > 0;
                    if (st == GS_GFUNK && !d && pos >= 384 && pos % 384 < 12)
                        lines++, over += held > 0;
                    held++;
                } else if ((m[0] & 0xF0) == 0x80 || (m[0] & 0xF0) == 0x90)
                    held--;
                else if ((m[0] & 0xF0) == 0xB0 && m[1] == 1 && DEVS[d] != DV_HADES) {
                    w = m[2];
                    wheel[d] += w > 0;
                }
                CHECK(held >= 0 && held <= 2, "style %d seed %d device %d: %d notes held", st, seed, DEVS[d], held);
                if (held > most)
                    most = held;
            }
            CHECK(w == 0, "style %d seed %d: the wheel left at %d", st, seed, w);
        }
    CHECK(gl * 5 > gn * 3, "G-Funk: %d of %d notes held over", gl, gn);
    CHECK(legato[0] * 3 > notes[0] && legato[1] == 0 && legato[2] > 0 && legato[3] > 0, "held over: %d of %d, %d, %d, %d",
          legato[0], notes[0], legato[1], legato[2], legato[3]);
    CHECK(wheel[0] > 500 && wheel[1] > 500 && !wheel[3], "the wheel: %d, %d, %d", wheel[0], wheel[1], wheel[3]);
    CHECK(over * 2 > lines && lines > 60, "over the bar line: %d of %d", over, lines);
    /* Flair 0: no wheel, no ornaments, nothing but notes; and more notes with it than without */
    for (int seed = 0; seed < 40; seed++) {
        int n0 = 0, n1 = 0, other = 0;
        sing_run(GS_GFUNK, DV_MONOLOGUE, 0, seed, 8);
        for (int i = 0; i < nlog; i++) {
            n0 += (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2];
            other += (log_[i].m[0] & 0xF0) == 0xB0 || (log_[i].m[0] & 0xF0) == 0xE0;
        }
        CHECK(!other, "Flair 0: %d controllers or bends", other);
        sing_run(GS_GFUNK, DV_MONOLOGUE, 100, seed, 8);
        for (int i = 0; i < nlog; i++)
            n1 += (log_[i].m[0] & 0xF0) == 0x90 && log_[i].m[2];
        plain += n0, sung += n1;
    }
    CHECK(sung > plain * 5 / 4, "ornaments: %d notes, %d plain", sung, plain);
    /* the part switched off in the middle of a vibrato: the wheel back down */
    sing_run(GS_GFUNK, DV_MONOLOGUE, 127, 7, 1);
    {
        int down = 0;
        nlog = 0;
        eng_set(F_PART(GP_LEAD, PF_ON), 0, vnow);
        pf_run(4);
        for (int i = 0; i < nlog; i++)
            down += log_[i].m[0] == 0xB4 && log_[i].m[1] == 1 && log_[i].m[2] == 0;
        CHECK(down > 0, "the wheel back down with the part");
    }
    printf("0.27.0: singing leads ok (G-Funk: %d of %d notes held over, %d of %d bar lines; %d wheel moves)\n", gl, gn, over, lines, wheel[0]);
}

/* 0.29.0: the vibrato by the phrase: late in a note, up and down once, at rest before the next note; nearly always on the
 * long notes; and a phrase's last bar ends on a held note, but for Flair 0 */
static void test_phrase_0290(void)
{
    static const int STY[4] = {GS_GFUNK, GS_PFUNK, GS_MODBOOGIE, GS_BLAX};
    int swells = 0, longs = 0, sung = 0, held = 0, open = 0, most = 0;
    for (int seed = 0; seed < 240; seed++) {
        const int st = STY[seed & 3], flair = seed % 3 == 2 ? 0 : seed % 3 ? 127 : 65;
        int64_t on = -1, last_on = -1;               /* (subticks) the note's start; the last bar's last start */
        int w = 0, falling = 0, vib = 0, third = 0;
        sing_run(st, DV_MONOLOGUE, flair, seed, 8);
        if (gb[g.cur].n[GP_LEAD] > most)
            most = gb[g.cur].n[GP_LEAD];
        for (int i = 0; i < nlog; i++) {
            const uint8_t *m = log_[i].m;
            const int64_t pos = (log_[i].t - pf_t0 + pf_per / 2) / pf_per;
            const int bar = (int)(pos / 384), step = (int)(pos % 384 / 24);
            if ((m[0] & 0xF0) == 0x90 && m[2]) {
                CHECK(w == 0, "style %d seed %d: a note starts with the wheel at %d", st, seed, w);
                if (on >= 0 && pos - on >= 8 * 24)
                    longs += flair > 0, sung += vib;
                if (bar % 4 == 3 && step >= 6 && step <= 10) {
                    held += flair > 0 && !third;
                    third = 1;
                } else if (bar % 4 == 3 && step > 10 && third) {
                    CHECK(!flair, "style %d seed %d: a note on step %d after the phrase's last", st, seed, step + 1);
                    open++;
                } else if (bar % 4 != 3)
                    third = 0;
                on = pos, last_on = pos, vib = 0;
            } else if ((m[0] & 0xF0) == 0xB0 && m[1] == 1) {
                if (!w && m[2]) {
                    CHECK(on >= 0 && pos - on >= 24, "style %d seed %d: vibrato %d subticks into a note", st, seed, (int)(pos - on));
                    swells++, vib = 1, falling = 0;
                }
                if (m[2] < w)
                    falling = 1;
                CHECK(m[2] <= w || !falling, "style %d seed %d: the wheel up again on one note", st, seed);
                w = m[2];
            }
        }
        CHECK(w == 0 && last_on >= 0, "style %d seed %d: the wheel left at %d", st, seed, w);
        CHECK(flair || !vib, "Flair 0: a vibrato");
    }
    CHECK(sung * 5 > longs * 4 && longs > 100, "the long notes: %d of %d with vibrato", sung, longs);
    CHECK(held > 60 && open > 20, "the phrase's end: held %d, open at Flair 0 %d", held, open);
    CHECK(most < GEV_OFF[GP_LEAD + 1] - GEV_OFF[GP_LEAD], "the lead's events: %d", most);
    printf("0.29.0: the vibrato by the phrase ok (%d swells; %d of %d long notes; %d phrases end held)\n", swells, sung, longs, held);
}

int main(void)
{
    test_ranges();
    test_internal();
    test_clockless();
    test_external();
    test_parts_fit();
    test_channels_follow();
    test_arp_seq();
    test_bass_range();
    test_new_controls();
    test_stuck_notes();
    test_review_fixes();
    test_styles_030();
    test_qol_031();
    test_bell_032();
    test_bell_lines_033();
    test_pocket_034();
    test_zaps_035();
    test_brk_036();
    test_hse_037();
    test_bas_038();
    test_idm_039();
    test_wld_040();
    test_tanz_ofs_041();
    test_a1_042();
    test_a2_043();
    test_b1_044();
    test_b2_045();
    test_core_050();
    test_locks_051();
    test_e_052();
    test_grids_053();
    test_marble_054();
    test_st224_055();
    test_export_056();
    test_profiles_057();
    test_grid_058();
    test_perf_060();
    test_presets_061();
    test_review_062();
    test_cond_063();
    test_inst_077();
    test_fill_078();
    test_sounds_079();
    test_cowb_080();
    test_style_inst_089();
    test_acc_018();
    test_batch_f_0190();
    test_join_0230();
    test_melodic_0250();
    test_sing_0270();
    test_phrase_0290();
    test_panic();
    printf(fails ? "FAILED (%d)\n" : "ok\n", fails);
    free(log_);
    return fails != 0;
}
