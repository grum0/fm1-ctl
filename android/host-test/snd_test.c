/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The built-in sounds (app/snd.c) on a computer: each drum voice (sounds, stays in range, ends, is in tune with the
 * Tanzbär's measured curves, the same every time), the queue (a timed message lands on its frame, a message marked
 * now on the next block, a stale note is dropped, a full queue drops and counts), the routing by channel, the
 * hats' choke and all notes off. Then the engine playing a few styles into the kit, as the app does (the drums'
 * channel taken by the kit, the style's Tanzbär sound sent first): `snd_test wav DIR` also writes them as WAV files
 * to listen to.   run.sh builds it with every warning on and the sanitizers. */
#define GEN_STANDALONE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../../app/gen.c"
#include "../app/src/main/cpp/gen1_engine.c"
#include "../../app/snd.c"

#define RATE 48000
#define MS 1000000LL
static int fails;
static snd_t S;

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static const uint8_t NOTE[SND_NDRUM] = {36, 37, 38, 41, 40, 44, 45, 46, 43, 39, 47, 48, 49, 0, 1};
static const char *const NAME[SND_NDRUM] = {"kick", "snare", "rim", "clap", "tom", "conga", "cowbell", "claves",
                                             "closed hat", "open hat", "cymbal", "high tom", "high conga",
                                             "zap", "sim snare"};

static void kit(void)
{
    snd_init(&S, RATE);
    snd_set_chan(&S, 9, SND_DRUMS);
}

static void midi3(int st, int d1, int d2)
{
    const uint8_t m[3] = {(uint8_t)st, (uint8_t)d1, (uint8_t)d2};
    snd_midi(&S, m, 3);
}

static float buf[2 * RATE * 4];

/* frames rendered after a hit: the peak, the frames until it fell 40 dB below the peak and stayed there, finite */
static void one(int d, int frames, float *peak, int *len, int *finite)
{
    int i, last = 0;
    midi3(0x99, NOTE[d], 127);
    snd_run(&S, buf, frames);
    *peak = 0.0f;
    *finite = 1;
    for (i = 0; i < 2 * frames; i++) {
        if (!isfinite(buf[i]))
            *finite = 0;
        if (fabsf(buf[i]) > *peak)
            *peak = fabsf(buf[i]);
    }
    for (i = 0; i < 2 * frames; i++)
        if (fabsf(buf[i]) > *peak * 0.01f)
            last = i / 2;
    *len = last;
}

static void test_voices(void)
{
    for (int d = 0; d < SND_NDRUM; d++) {
        float peak;
        int len, finite;
        kit();
        one(d, 2 * RATE, &peak, &len, &finite);
        CHECK(finite, "%s: not finite", NAME[d]);
        CHECK(peak > 0.05f && peak <= 1.0f, "%s: peak %.3f", NAME[d], peak);
        CHECK(snd_sounding(&S) == 0, "%s: still sounding after 2 s", NAME[d]);
        printf("  %-10s peak %.2f, %4d ms to -40 dB\n", NAME[d], peak, len * 1000 / RATE);
    }
}

/* zero crossings upwards of the left channel between a and b (frames): the frequency */
static double freq(const float *x, int a, int b)
{
    int first = -1, last = -1, n = 0;
    for (int i = a + 1; i < b; i++)
        if (x[2 * (i - 1)] < 0.0f && x[2 * i] >= 0.0f) {
            if (first < 0)
                first = i;
            else
                n++;
            last = i;
        }
    return n > 0 ? (double)n * RATE / (double)(last - first) : 0.0;
}

static void test_tune(void)
{
    /* each measured point of the kick, tom, conga and claves plays its note (the sine's pitch once the sweep has
     * gone); the cowbell's lower square is set to it */
    static const struct { int d, cc; } T[] = {{SD_BD, 3}, {SD_TT, 19}, {SD_CO, 79}, {SD_CL, 86}, {SD_CB, 84}};
    int bad = 0, n = 0;
    for (unsigned t = 0; t < sizeof T / sizeof T[0]; t++)
        for (int i = 0; i < SNDT_NTUNE; i++) {
            if (SNDT_TUNE[i].cc != T[t].cc)
                continue;
            for (int k = 0; k < SNDT_TUNE[i].n; k++) {
                const double want = 440.0 * pow(2.0, (SNDT_TUNE[i].note[k] - 69) / 12.0);
                double got;
                kit();
                midi3(0xB9, T[t].cc, SNDT_TUNE[i].val[k]);
                if (T[t].d == SD_CO || T[t].d == SD_TT)
                    midi3(0xB9, T[t].d == SD_CO ? 78 : 20, 127);   /* (long enough to count) */
                midi3(0x99, NOTE[T[t].d], 127);
                if (T[t].d == SD_CB) {
                    snd_run(&S, buf, 64);
                    got = S.v[SD_CB].base;
                } else {
                    snd_run(&S, buf, RATE / 2);
                    got = freq(buf, T[t].d == SD_CL ? 400 : RATE / 10, T[t].d == SD_CL ? 2400 : RATE / 2);
                }
                n++;
                if (fabs(got / want - 1.0) > 0.02) {
                    bad++;
                    printf("  %s CC %d = %d: %.1f Hz, want %.1f\n", NAME[T[t].d], T[t].cc, SNDT_TUNE[i].val[k], got, want);
                }
            }
        }
    CHECK(bad == 0, "%d of %d tunings off by more than 2%%", bad, n);
    printf("  tunings: %d measured points within 2%%\n", n);
    /* 0.9.2: the high tom a fourth above the tom, the high conga a fifth above the conga, on their controllers */
    for (int k = 0; k < 2; k++) {
        const int cc = k ? 79 : 19, lo = k ? SD_CO : SD_TT, hi = k ? SD_CH : SD_TH;
        const double ratio = k ? 1.4983 : 1.3348;
        double a, b;
        kit();
        midi3(0xB9, cc, 60);
        midi3(0xB9, k ? 78 : 20, 127);
        midi3(0x99, NOTE[lo], 127);
        snd_run(&S, buf, RATE / 2);
        a = freq(buf, RATE / 10, RATE / 2);
        kit();
        midi3(0xB9, cc, 60);
        midi3(0xB9, k ? 78 : 20, 127);
        midi3(0x99, NOTE[hi], 127);
        snd_run(&S, buf, RATE / 2);
        b = freq(buf, RATE / 10, RATE / 2);
        CHECK(a > 0 && fabs(b / a / ratio - 1.0) < 0.02, "%s %.1f Hz over %s %.1f Hz", NAME[hi], b, NAME[lo], a);
    }
    /* the zap bends down: high at the hit, near 110 Hz by its end */
    kit();
    midi3(0x99, NOTE[SD_S1], 127);
    snd_run(&S, buf, RATE / 2);
    {
        const double early = freq(buf, 48, 480), late = freq(buf, RATE / 4, RATE / 2);
        CHECK(early > 700.0 && late > 95.0 && late < 135.0, "zap: %.0f Hz at the hit, %.0f Hz at the end", early, late);
    }
}

static void test_decay(void)
{
    /* the kick's length follows CC 64 as measured: -40 dB at about the measured time */
    static const int V[] = {0, 64, 127};
    for (unsigned i = 0; i < sizeof V / sizeof V[0]; i++) {
        float peak;
        int len, finite;
        const double want = decay_ms(64, V[i]);
        kit();
        midi3(0xB9, 64, V[i]);
        one(SD_BD, 4 * RATE, &peak, &len, &finite);
        CHECK(fabs(len * 1000.0 / RATE / want - 1.0) < 0.25, "kick decay CC %d: %d ms, measured %.0f", V[i], len * 1000 / RATE, want);
    }
}

static void test_same(void)
{
    static float a[2 * RATE], b[2 * RATE];
    for (int k = 0; k < 2; k++) {
        kit();
        for (int d = 0; d < SND_NDRUM; d++)
            midi3(0x99, NOTE[d], 100);
        snd_run(&S, k ? b : a, RATE);
    }
    CHECK(memcmp(a, b, sizeof a) == 0, "two renders differ");
}

static int first_sound(const float *x, int n)
{
    for (int i = 0; i < n; i++)
        if (x[2 * i] != 0.0f || x[2 * i + 1] != 0.0f)
            return i;
    return -1;
}

static void test_queue(void)
{
    const int64_t t0 = 5000 * MS;
    const uint8_t on[3] = {0x99, 36, 127}, cc[3] = {0xB9, 64, 10};
    int at;
    int64_t late;
    /* a note timed 10 ms after the block's start: frame 480 */
    kit();
    snd_push(&S, t0 + 10 * MS, 0, on, 3);
    late = snd_render(&S, buf, 128, t0);
    CHECK(first_sound(buf, 128) < 0 && late == 0, "nothing before its time");
    for (int b = 1; b < 4; b++)
        snd_render(&S, buf + 256 * b, 128, t0 + 128 * b * 1000000000LL / RATE);
    at = first_sound(buf, 512);
    CHECK(at == 480 || at == 481, "timed note at frame %d, want 480", at);
    /* marked now: at the next block's first frame, whatever its time */
    kit();
    snd_push(&S, t0 + 500 * MS, 1, on, 3);
    snd_render(&S, buf, 64, t0);
    CHECK(first_sound(buf, 64) == 0, "a message marked now plays at once (%d)", first_sound(buf, 64));
    /* late: played at once, and how late reported */
    kit();
    snd_push(&S, t0 - 5 * MS, 0, on, 3);
    late = snd_render(&S, buf, 64, t0);
    CHECK(first_sound(buf, 64) == 0 && late == 5 * MS, "a late note plays at once (%d), %lld ns late", first_sound(buf, 64), (long long)late);
    /* stale (the stream was stopped): the note dropped, the controller kept */
    kit();
    snd_push(&S, t0 - 400 * MS, 0, cc, 3);
    snd_push(&S, t0 - 400 * MS, 0, on, 3);
    snd_render(&S, buf, 64, t0);
    CHECK(first_sound(buf, 64) < 0 && S.cc[64] == 10, "a stale note is dropped, its controller kept");
    /* full: the rest dropped and counted */
    kit();
    {
        int ok = 0;
        for (int i = 0; i < (int)SND_QN + 76; i++)
            ok += snd_push(&S, t0, 0, cc, 3);
        CHECK(ok == (int)SND_QN && S.dropped == 76, "full queue: %d taken, %u dropped", ok, S.dropped);
        snd_render(&S, buf, 64, t0);
        CHECK(snd_push(&S, t0, 0, cc, 3) == 1, "room again once read");
    }
    /* order: same time, the order they came in (the cowbell's tune, then its note) */
    kit();
    {
        const uint8_t tune[3] = {0xB9, 84, 21}, bell[3] = {0x99, 45, 127};
        snd_push(&S, t0 + MS, 0, tune, 3);
        snd_push(&S, t0 + MS, 0, bell, 3);
        snd_render(&S, buf, 128, t0);
        CHECK(fabs(S.v[SD_CB].base - 440.0) < 1.0, "the tune before the note (%.1f Hz)", S.v[SD_CB].base);
    }
}

static void test_routing(void)
{
    kit();
    CHECK(snd_chan(&S, 9) == SND_DRUMS && snd_chan(&S, 3) == 0, "channel 10 the drums, 4 nothing");
    midi3(0x93, 36, 127);                        /* (channel 4: not the kit's) */
    snd_run(&S, buf, 256);
    CHECK(first_sound(buf, 256) < 0, "a channel without a kit plays nothing");
    snd_set_chan(&S, 9, 0);
    midi3(0x99, 36, 127);
    snd_run(&S, buf, 256);
    CHECK(first_sound(buf, 256) < 0, "nothing once the kit is off the channel");
    midi3(0x99, 42, 127);                        /* (42: no voice) */
    CHECK(snd_sounding(&S) == 0, "note 42 plays nothing");
}

static void test_choke_off(void)
{
    kit();
    midi3(0xB9, 90, 127);                        /* a long open hat */
    midi3(0x99, 39, 127);
    snd_run(&S, buf, RATE / 10);
    CHECK(S.v[SD_OH].on, "the open hat sounds");
    midi3(0x99, 43, 127);
    snd_run(&S, buf, RATE / 20);
    CHECK(!S.v[SD_OH].on, "the closed hat chokes the open one");
    kit();
    for (int d = 0; d < SND_NDRUM; d++)
        midi3(0x99, NOTE[d], 127);
    midi3(0xB9, 123, 0);
    snd_run(&S, buf, RATE / 10);
    CHECK(snd_sounding(&S) == 0, "all notes off: silent within 100 ms (%d sounding)", snd_sounding(&S));
    kit();
    midi3(0xB9, 7, 0);
    midi3(0x99, 36, 127);
    snd_run(&S, buf, 256);
    CHECK(first_sound(buf, 256) < 0, "volume 0: silent");
}

/* ---------------------------------------------------------------- the engine into the kit, as the app --- */

static int64_t vnow;
static int notes;

static void sink(void *ud, int64_t when, const uint8_t *m, int len)
{
    (void)ud;
    if (len >= 1 && m[0] >= 0x80 && m[0] < 0xF0 && snd_chan(&S, m[0] & 15)) {
        snd_push(&S, when, when <= vnow, m, len);
        if ((m[0] & 0xF0) == 0x90 && len == 3 && m[2])
            notes++;
    }
}

static void wav(const char *path, const float *x, int frames)
{
    FILE *f = fopen(path, "wb");
    const uint32_t data = (uint32_t)frames * 4u, rate = RATE, bps = RATE * 4u;
    const uint16_t pcm = 1, ch = 2, align = 4, bits = 16;
    const uint32_t riff = 36u + data, fmt = 16u;
    if (!f) {
        printf("cannot write %s\n", path);
        fails++;
        return;
    }
    fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f), fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f), fwrite(&ch, 2, 1, f), fwrite(&rate, 4, 1, f), fwrite(&bps, 4, 1, f);
    fwrite(&align, 2, 1, f), fwrite(&bits, 2, 1, f), fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f);
    for (int i = 0; i < 2 * frames; i++) {
        const float v = x[i] > 1.0f ? 1.0f : x[i] < -1.0f ? -1.0f : x[i];
        const int16_t s = (int16_t)lrintf(v * 32767.0f);
        fwrite(&s, 2, 1, f);
    }
    fclose(f);
}

static void play_style(int style, const char *name, const char *dir)
{
    static float out[2 * RATE * 20];
    const int frames_per = RATE * 4 / 1000;      /* (4 ms, the app's clock period) */
    uint8_t cc[ENG_TANZ_MAX], val[ENG_TANZ_MAX];
    int bpm, n, frames = 0;
    double sum = 0.0;
    float peak = 0.0f;
    kit();
    vnow = 1000 * MS;
    notes = 0;
    eng_init(sink, 0);
    eng_set(F_STYLE, style, vnow);
    bpm = eng_style_tempo(1);
    eng_set(F_TEMPO, bpm, vnow);
    for (int p = 0; p < GEN_NPARTS; p++)
        eng_set(F_PART(p, PF_ON), p == GP_DRUMS, vnow);
    eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
    eng_set(F_PART(GP_DRUMS, PF_DEV), DV_TANZBAR, vnow);
    for (int l = 0; l < GEN_NLANES; l++)          /* (the built-in drums' lanes, as the app sets them) */
        eng_set(F_LANE0 + l, eng_inst_lane(10, l), vnow);
    eng_set(F_BELL, eng_bell_melodic(BELL_STYLE), vnow);
    n = eng_tanz_sound(0, eng_bell_melodic(BELL_STYLE), cc, val);   /* (the app's applyTanzSound) */
    for (int k = 0; k < n; k++)
        eng_send_now((uint8_t)(0xB9), cc[k], val[k], vnow);
    eng_play(1, vnow);
    /* four bars; the audio side renders each 4 ms block 20 ms behind the clock (the shell's delay) */
    while (frames + frames_per <= RATE * 20 && frames < (int)((int64_t)RATE * 4 * 4 * 60 / bpm)) {
        eng_pump(vnow);
        snd_render(&S, out + 2 * frames, frames_per, vnow - 20 * MS);
        frames += frames_per;
        vnow += 4 * MS;
    }
    eng_play(0, vnow);
    for (int i = 0; i < 2 * frames; i++) {
        sum += (double)out[i] * out[i];
        if (fabsf(out[i]) > peak)
            peak = fabsf(out[i]);
    }
    {
        const double rms = sqrt(sum / (2.0 * frames));
        CHECK(notes > 16 && rms > 0.03 && peak <= 1.0f && isfinite(rms), "%s: %d notes, rms %.3f, peak %.2f", name, notes, rms, peak);
        printf("  %-10s %3d BPM, %3d notes, rms %.3f (%.1f dBFS), peak %.2f\n", name, bpm, notes, rms, 20.0 * log10(rms + 1e-9), peak);
    }
    if (dir) {
        char path[512];
        snprintf(path, sizeof path, "%s/gen1-drums-%s.wav", dir, name);
        wav(path, out, frames);
    }
}

static void voices_wav(const char *dir)          /* each voice alone, 0.6 s apart, at its default sound */
{
    static float out[2 * RATE * 6 / 10 * SND_NDRUM];
    char path[512];
    kit();
    for (int d = 0; d < SND_NDRUM; d++) {
        midi3(0x99, NOTE[d], 110);
        snd_run(&S, out + 2 * (d * RATE * 6 / 10), RATE * 6 / 10);
    }
    snprintf(path, sizeof path, "%s/gen1-drums-voices.wav", dir);
    wav(path, out, SND_NDRUM * RATE * 6 / 10);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 2 && !strcmp(argv[1], "wav") ? argv[2] : 0;
    if (dir)
        voices_wav(dir);
    printf("snd: the drum voices\n");
    test_voices();
    test_tune();
    test_decay();
    test_same();
    test_queue();
    test_routing();
    test_choke_off();
    printf("snd: the engine into the kit\n");
    play_style(GS_808, "808", dir);
    play_style(GS_BOOMBAP, "boombap", dir);
    play_style(GS_ELECTRO, "electro", dir);
    play_style(GS_DILLA, "dilla", dir);
    play_style(GS_MIAMIBELL, "miamibell", dir);
    play_style(GS_NEP_MIN, "neptunes", dir);
    play_style(GS_NEP_SYNTH, "synthfunk", dir);
    play_style(GS_DUB, "dub", dir);
    if (fails) {
        printf("snd_test: %d failed\n", fails);
        return 1;
    }
    printf("snd_test: all passed\n");
    return 0;
}
