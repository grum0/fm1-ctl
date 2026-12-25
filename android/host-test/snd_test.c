/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The built-in sounds (app/snd.c) on a computer: each drum voice (sounds, stays in range, ends, is in tune with the
 * Tanzbär's measured curves, the same every time), the queue (a timed message lands on its frame, a message marked
 * now on the next block, a stale note is dropped, a full queue drops and counts), the routing by channel, the
 * hats' choke and all notes off. Then the engine playing a few styles into the kit, as the app does (the drums'
 * channel taken by the kit, the style's Tanzbär sound sent first): `snd_test wav DIR` also writes them as WAV files
 * to listen to. 0.10.0, the sampler: the app's sound files (assets/kits) all decode as listed, every kit's pads sound,
 * levels by pressure, the gate, a break's slices at the song's tempo, a sound replaced while it plays, the WAV
 * decoder on every format and on junk; the engine playing the ST-224's part with chops into it. 0.11.0, the bass
 * (in tune, the slide glides without starting the envelopes again, the accent louder, the gate, the same every
 * time) and the kick (its pitch follows the note, the fine tune, the decay); the engine playing bass styles. 0.12.0,
 * the lead (in tune, VCO 2's octave and pitch, the glide on legato and back to a held note, the envelope types, the
 * bend range by RPN 0, the same every time); the engine playing styles with the whole built-in band. 0.13.0, the FM
 * (every program of the GEN-1 Styles bank sounds and ends, operators in tune by ratio and fixed, transpose, velocity,
 * six voices at most, program change and the algorithm knob, the same every time, its cost); the engine playing the
 * arp and the chords on it with the style's program. 0.14.0, the JV (every program sounds and ends, two parts at once
 * with their own programs, in tune, sixteen voices between them, the hold pedal, the bend range, the programs' names
 * as the instrument pages list them, the same every time, its cost); the engine playing chords and Marble on it.
 * 0.15.0, the Hades-style bass (in tune, the sub an octave down, the mod wheel opening the filter, glide and last
 * note, no velocity, the bend, the same every time); the engine playing bass styles on it; the expansion kits.
 * 0.16.0, the mix (levels and the master in dB, the buses' compressors, the duck at each kind of kick, the reverb's
 * room and rest, the delay's echoes on the beat, at other rates, the same every time, its cost) and the WAV export
 * (the engine's events through a silent copy of the sounds, the WAV bytes); the styles play through the starting mix.
 *   run.sh builds it with every warning on and the sanitizers. */
#define GEN_STANDALONE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "../../app/gen.c"
#include "../app/src/main/cpp/gen1_engine.c"
#include "../../app/snd.c"
#include "../../app/loud.c"
#include "../../app/beat.c"
#include "../app/src/main/cpp/gen1_align.h"

#define RATE 48000
#define MS 1000000LL
static int fails;
static snd_t S;

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static const uint8_t NOTE[SND_NDRUM] = {36, 37, 38, 41, 40, 44, 45, 46, 43, 39, 47, 48, 49, 0, 1};
static const char *const NAME[SND_NDRUM] = {"kick", "snare", "rim", "clap", "tom", "conga", "cowbell", "claves",
                                             "closed hat", "open hat", "cymbal", "high tom", "high conga",
                                             "zap", "sim snare"};

/* the app's sound files, decoded once (as the app's loader does), into every fresh engine's slots */
static snd_sample_t SMP[SNDK_NSAMPLES];
static int16_t *PCM[SNDK_NSAMPLES];

static void load_assets(void)
{
    for (int i = 0; i < snd_kits(0); i++) {
        char path[256];
        FILE *f;
        long n;
        uint8_t *b;
        uint32_t frames = 0, rate = 0;
        snprintf(path, sizeof path, "../app/src/main/assets/kits/%s", snd_kits_name(0, i));
        f = fopen(path, "rb");
        CHECK(f != 0, "no file %s", path);
        if (!f)
            continue;
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fseek(f, 0, SEEK_SET);
        b = malloc((size_t)n);
        CHECK(b && fread(b, 1, (size_t)n, f) == (size_t)n, "read %s", path);
        fclose(f);
        CHECK(snd_wav_info(b, (size_t)n, &frames, &rate) == 0 && rate == SNDK_SAMPLE[i].rate, "%s: rate %u", path, rate);
        PCM[i] = malloc(frames * sizeof(int16_t));
        CHECK(snd_wav_decode(b, (size_t)n, PCM[i], frames) == (int)frames, "%s: decode", path);
        SMP[i] = (snd_sample_t){PCM[i], frames, rate, (uint16_t)(snd_kits_bpm(i) * 10), 0, 0};
        free(b);
    }
}

static void kit(void)
{
    snd_init(&S, RATE);
    snd_mix_neutral(&S);                         /* (0.16.0: the kits as they are; the mix's own checks set it) */
    snd_set_chan(&S, 9, SND_DRUMS);
    snd_set_chan(&S, 10, SND_SAMPLER);
    snd_set_chan(&S, 13, SND_BASS);
    snd_set_chan(&S, 14, SND_KICK);
    snd_set_chan(&S, 4, SND_LEAD);
    snd_set_chan(&S, 5, SND_FM);
    snd_set_chan(&S, 12, SND_JV);                /* (its two parts, on the JV-1010's channels 13 and 7) */
    snd_set_chan(&S, 6, SND_JV);
    snd_set_chan(&S, 8, SND_HADES);              /* (the Hades' channel 9) */
    for (int i = 0; i < snd_kits(0); i++)
        snd_slot_set(&S, i, PCM[i] ? &SMP[i] : 0);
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

/* skit: -1 the built-in drums; else the sampler with that kit, the ST-224's part (ghost snares and levels by
 * pressure) and the chop part on break sbreak, all on the sampler's channel */
static void (*play_mix)(void);                  /* (0.16.0) the mix the styles play through, after kit(): NULL as is */
static double play_rms, play_peak;               /* (the last style's) */

static void play_style(int style, const char *name, const char *dir, int skit, int sbreak, int band)
{
    static float out[2 * RATE * 20];
    const int frames_per = RATE * 4 / 1000;      /* (4 ms, the app's clock period) */
    uint8_t cc[ENG_TANZ_MAX], val[ENG_TANZ_MAX];
    int bpm, n, frames = 0;
    double sum = 0.0;
    float peak = 0.0f;
    kit();
    if (play_mix)
        play_mix();
    vnow = 1000 * MS;
    notes = 0;
    eng_init(sink, 0);
    eng_set(F_STYLE, style, vnow);
    bpm = eng_style_tempo(1);
    eng_set(F_TEMPO, bpm, vnow);
    /* (band: the built-in bass and kick too, on their channels; 2 the lead; 3 the arp on the FM, 4 the chords on it;
     *  5 the chords and Marble on the JV's two parts; 6 the bass on the Hades-style bass) */
    const int fmpart = band == 3 ? GP_ARP : band == 4 ? GP_CHORD : -1;
    for (int p = 0; p < GEN_NPARTS; p++)
        eng_set(F_PART(p, PF_ON), p == GP_DRUMS || (band && (p == GP_BASS || p == GP_KICK)) || (band > 1 && p == GP_LEAD) ||
                p == fmpart || (band == 5 && (p == GP_CHORD || p == GP_RAND)), vnow);
    if (band == 5)                               /* (the app: each part's program from the style, then the notes) */
        for (int k = 0; k < 2; k++) {
            const int part = k ? GP_RAND : GP_CHORD, ch = k ? 6 : 12, prog = eng_style_prog(style, part, SND_JV);
            eng_set(F_PART(part, PF_CHAN), ch, vnow);
            eng_set(F_PART(part, PF_DEV), DV_JV1010, vnow);
            CHECK(prog >= 0, "%s: no JV program for part %d", name, part);
            eng_send_now((uint8_t)(0xC0 | ch), (uint8_t)(prog < 0 ? 0 : prog), 0, vnow);
        }
    if (fmpart >= 0) {                           /* (the app: the style's program, then the notes) */
        const int prog = eng_style_prog(style, fmpart, SND_FM);
        eng_set(F_PART(fmpart, PF_CHAN), 5, vnow);
        eng_set(F_PART(fmpart, PF_DEV), DV_VOLCAFM, vnow);
        CHECK(prog >= 0, "%s: no FM program for the part", name);
        eng_send_now(0xC5, (uint8_t)(prog < 0 ? 0 : prog), 0, vnow);
    }
    if (band) {
        eng_set(F_PART(GP_BASS, PF_CHAN), band == 6 ? 8 : 13, vnow);
        eng_set(F_PART(GP_BASS, PF_DEV), band == 6 ? DV_HADES : DV_MB33, vnow);
        eng_set(F_PART(GP_KICK, PF_CHAN), 14, vnow);
        eng_set(F_PART(GP_KICK, PF_DEV), DV_MBASE, vnow);
        eng_set(F_PART(GP_LEAD, PF_CHAN), 4, vnow);
        eng_set(F_PART(GP_LEAD, PF_DEV), DV_MONOLOGUE, vnow);
    }
    if (skit < 0) {
        eng_set(F_PART(GP_DRUMS, PF_CHAN), 9, vnow);
        eng_set(F_PART(GP_DRUMS, PF_DEV), DV_TANZBAR, vnow);
        for (int l = 0; l < GEN_NLANES; l++)      /* (the built-in drums' lanes, as the app sets them) */
            eng_set(F_LANE0 + l, eng_inst_lane(10, l), vnow);
        eng_set(F_BELL, eng_bell_melodic(BELL_STYLE), vnow);
        n = eng_tanz_sound(0, eng_bell_melodic(BELL_STYLE), cc, val);   /* (the app's applyTanzSound) */
        for (int k = 0; k < n; k++)
            eng_send_now((uint8_t)(0xB9), cc[k], val[k], vnow);
    } else {                                     /* (the app: the kit, the break and the tempo by CC) */
        eng_set(F_PART(GP_DRUMS, PF_CHAN), 10, vnow);
        eng_set(F_PART(GP_DRUMS, PF_DEV), DV_ST224, vnow);
        eng_set(F_CHOPS, sbreak >= 0, vnow);
        eng_set(F_CHOP_CHAN, 10, vnow);
        eng_send_now(0xBA, SND_CC_KIT, (uint8_t)skit, vnow);
        eng_send_now(0xBA, SND_CC_BREAK, (uint8_t)(sbreak < 0 ? 0 : sbreak), vnow);
        eng_send_now(0xBA, bpm < 168 ? 14 : 15, (uint8_t)(bpm < 168 ? bpm - 40 : bpm - 168), vnow);
    }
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
        play_rms = rms;
        play_peak = peak;
        CHECK(notes > 16 && rms > 0.03 && peak <= 1.0f && isfinite(rms), "%s: %d notes, rms %.3f, peak %.2f", name, notes, rms, peak);
        printf("  %-10s %3d BPM, %3d notes, rms %.3f (%.1f dBFS), peak %.2f\n", name, bpm, notes, rms, 20.0 * log10(rms + 1e-9), peak);
    }
    if (dir) {
        char path[512];
        snprintf(path, sizeof path, "%s/gen1-%s-%s.wav", dir, skit < 0 ? "drums" : "kits", name);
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

/* ---------------------------------------------------------------------------------------- the sampler --- */

static float peak_of(const float *x, int frames)
{
    float p = 0.0f;
    for (int i = 0; i < 2 * frames; i++)
        p = fabsf(x[i]) > p ? fabsf(x[i]) : p;
    return p;
}

static void test_sampler(void)
{
    int quiet = 0;
    /* every kit's sixteen pads sound, in range */
    for (int k = 0; k < snd_kits(1); k++)
        for (int pad = 0; pad < 16; pad++) {
            float pk;
            kit();
            midi3(0xBA, SND_CC_KIT, k);
            midi3(0x9A, 36 + pad, 100);
            snd_run(&S, buf, RATE / 2);
            pk = peak_of(buf, RATE / 2);
            if (!(pk > 0.02f && pk <= 1.0f)) {
                quiet++;
                printf("  kit %s pad %d: peak %.3f\n", snd_kits_name(1, k), 36 + pad, pk);
            }
        }
    CHECK(quiet == 0, "%d kit pads silent or out of range", quiet);
    /* the level by poly pressure (note 60 + pad): about half the level, (1/2)^1.5 of the peak */
    {
        float a, b;
        kit();
        midi3(0x9A, 36, 100);
        snd_run(&S, buf, RATE / 4);
        a = peak_of(buf, RATE / 4);
        kit();
        midi3(0xAA, 60, 49);
        midi3(0x9A, 36, 100);
        snd_run(&S, buf, RATE / 4);
        b = peak_of(buf, RATE / 4);
        CHECK(fabsf(b / a - 0.351f) < 0.03f, "level 49 of 99: %.3f of the peak, want 0.351", b / a);
    }
    /* the gate: let go, silent within 30 ms */
    kit();
    midi3(0x9A, 51, 100);                        /* (the second kick, a long one) */
    snd_run(&S, buf, 480);
    midi3(0x8A, 51, 0);
    snd_run(&S, buf, RATE * 30 / 1000);
    CHECK(!S.pv[15].on, "a pad let go stops (gate)");
    /* a break's slice: an eighth of it, at the song's tempo (CC 14 = BPM - 40) */
    for (int t = 0; t < 2; t++) {
        const int bpm = t ? 164 : 82, slot = snd_break_slot(0);
        int n = 0;
        const double want = (double)SMP[slot].frames / 8.0 * RATE / SMP[slot].rate * 82.0 / bpm;
        kit();
        midi3(0xBA, SND_CC_BREAK, 0);
        midi3(0xBA, 14, bpm - 40);
        midi3(0x9A, 52 + 3, 100);
        while (S.pv[19].on && n < RATE * 4) {
            snd_run(&S, buf, 64);
            n += 64;
        }
        CHECK(fabs(n / want - 1.0) < 0.02, "slice at %d BPM: %d frames, want %.0f", bpm, n, want);
    }
    CHECK(snd_break_slot(12) == SND_USER0 && snd_break_slot(12 + 32) == -1 && snd_break_slot(-1) == -1, "break slots");
    /* the player's own break, replaced while it plays: the pad stops at the next block, the epoch moves */
    {
        static int16_t tone[RATE];
        snd_sample_t a, b;
        uint32_t e;
        for (int i = 0; i < RATE; i++)
            tone[i] = (int16_t)(12000.0 * sin(i * 0.05));
        a = (snd_sample_t){tone, RATE, RATE, 1200, 0, 0};
        b = a;
        kit();
        snd_slot_set(&S, SND_USER0, &a);
        midi3(0xBA, SND_CC_BREAK, snd_kits(2));  /* (the first after the built-in ones) */
        midi3(0x9A, 52, 100);
        snd_run(&S, buf, 256);
        CHECK(S.pv[16].on && peak_of(buf, 256) > 0.05f, "the player's break plays");
        e = snd_epoch(&S);
        snd_slot_set(&S, SND_USER0, &b);
        snd_run(&S, buf, 256);
        CHECK(!S.pv[16].on && snd_epoch(&S) == e + 1, "replaced: the pad stops, the epoch moves");
        snd_slot_set(&S, SND_USER0, 0);
        midi3(0x9A, 52, 100);
        CHECK(!S.pv[16].on, "an empty slot plays nothing");
    }
    /* 0.15.1: a soft closed hat darker and shorter than a loud one; two hits at one level not the same. 0.18.0: its
     * level as the hats are written now: 80 about 6 to 9 dB under a full hit, 44 about 16 to 21 */
    {
        double e[2] = {0, 0}, d[2] = {0, 0};
        int len[2] = {0, 0};
        static float a1[RATE / 2], a2[RATE / 2];
        for (int k = 0; k < 2; k++) {
            kit();
            midi3(0xBA, SND_CC_KIT, 0);
            midi3(0xAA, 64, k ? 99 : 30);
            midi3(0x9A, 40, 100);
            snd_run(&S, buf, RATE / 2);
            for (int i = 1; i < RATE / 2; i++) {
                e[k] += fabs(buf[2 * i]), d[k] += fabs(buf[2 * i] - buf[2 * i - 2]);
                if (fabsf(buf[2 * i]) > 1e-3f)
                    len[k] = i;
            }
        }
        CHECK(d[0] / e[0] < 0.9 * d[1] / e[1] && len[0] < len[1], "the soft hat: brightness %.3f vs %.3f, %d vs %d frames",
              d[0] / e[0], d[1] / e[1], len[0], len[1]);
        for (int n = 0; n < snd_kits(0) && n < SNDK_NKITS; n++) {
            double lv[3] = {0, 0, 0};
            for (int k = 0; k < 3; k++) {
                kit();
                midi3(0xBA, SND_CC_KIT, n);
                midi3(0xAA, 64, st_level(k == 0 ? 118 : k == 1 ? 80 : 44));
                midi3(0x9A, 40, 100);
                snd_run(&S, buf, RATE / 4);
                for (int i = 0; i < RATE / 2; i++)
                    lv[k] += buf[i] * buf[i];
            }
            for (int k = 1; k < 3; k++)
                lv[k] = 10.0 * log10(lv[0] / lv[k]);
            CHECK(lv[1] > 6.0 && lv[1] < 9.0 && lv[2] > 16.0 && lv[2] < 21.0, "%s: a hat at 80 is %.1f dB down, at 44 %.1f",
                  SNDK_KIT_NAME[n], lv[1], lv[2]);
        }
        kit();
        midi3(0xBA, SND_CC_KIT, 0);
        midi3(0xAA, 64, 80);
        midi3(0x9A, 40, 100);
        snd_run(&S, a1, RATE / 4);
        midi3(0x9A, 40, 100);
        snd_run(&S, a2, RATE / 4);
        CHECK(memcmp(a1 + RATE / 100, a2 + RATE / 100, sizeof(float) * RATE / 10) != 0, "two hits at one level the same");
    }
    printf("  sampler: %d kits, %d breaks, levels, gate, slices at the tempo, replacing, softer hits darker, no two the same\n",
           snd_kits(1), snd_kits(2));
}

/* a WAV in memory: channels, bits, format (1 PCM, 3 float), frames of a ramp (right channel inverted and halved) */
static size_t make_wav(uint8_t *w, int ch, int bits, int fmt, int frames, int extensible)
{
    const int bpf = ch * bits / 8, fsz = extensible ? 40 : 16;
    size_t at = 0;
    uint32_t u;
#define P32(v) (u = (uint32_t)(v), memcpy(w + at, &u, 4), at += 4)
#define P16(v) (w[at] = (uint8_t)((v) & 255), w[at + 1] = (uint8_t)((v) >> 8 & 255), at += 2)
    memcpy(w, "RIFF", 4), at = 4;
    P32(4 + 8 + 6 + 8 + fsz + 8 + frames * bpf);
    memcpy(w + at, "WAVE", 4), at += 4;
    memcpy(w + at, "LIST", 4), at += 4;          /* (a chunk to step over, odd-sized, padded) */
    P32(5);
    memcpy(w + at, "abcde\0", 6), at += 6;
    memcpy(w + at, "fmt ", 4), at += 4;
    P32(fsz);
    P16(extensible ? 0xFFFE : fmt), P16(ch), P32(44100), P32(44100 * bpf), P16(bpf), P16(bits);
    if (extensible) {
        P16(22), P16(bits), P32(0), P16(fmt);
        memset(w + at, 0, 14), at += 14;
    }
    memcpy(w + at, "data", 4), at += 4;
    P32(frames * bpf);
    for (int i = 0; i < frames; i++)
        for (int c = 0; c < ch; c++) {
            const double v = (i - frames / 2) / (double)frames * (c ? -0.5 : 1.0);
            if (fmt == 3 && bits == 32) {
                const float f = (float)v;
                memcpy(w + at, &f, 4), at += 4;
            } else if (fmt == 3) {
                memcpy(w + at, &v, 8), at += 8;
            } else if (bits == 8)
                w[at++] = (uint8_t)(128 + lrint(v * 127));
            else if (bits == 16)
                P16((uint16_t)(int16_t)lrint(v * 32767));
            else if (bits == 24) {
                const int32_t x = (int32_t)lrint(v * 8388607);
                w[at] = (uint8_t)(x & 255), w[at + 1] = (uint8_t)(x >> 8 & 255), w[at + 2] = (uint8_t)(x >> 16 & 255), at += 3;
            } else
                P32((uint32_t)(int32_t)lrint(v * 2147483647.0));
        }
#undef P32
#undef P16
    return at;
}

/* 0.22.0: a player's break without a tempo in its name. Every built-in break, twice over, as it is (all of it, the tempo
 * its length says), and untrimmed: a third of a second of hiss before it and some after, or running on into the next
 * bar: the tempo to 0.7%, the first hit to 5 ms, its two bars. A tempo in the name still wins; a sound with no beat in
 * it gets the guess from its length; nothing makes it read outside the sound. */
static void test_break_fit(void)
{
    static beat_work_t w;
    double worst = 0.0;
    uint32_t r = 1;
    for (int b = 0; b < snd_kits(2); b++) {
        const snd_sample_t *d = PCM[snd_break_slot(b)] ? &SMP[snd_break_slot(b)] : 0;
        const double bpm = snd_kits_bpm(snd_break_slot(b));
        if (!d)
            continue;
        for (int k = 0; k < 3; k++) {
            const uint32_t n = d->frames, lead = k ? d->rate * (k == 1 ? 34 : 90) / 100 : 0;
            const uint32_t tail = k == 1 ? d->rate / 5 : k == 2 ? n * 3 / 10 : 0, all = lead + 2 * n + tail;
            int16_t *x = malloc(sizeof *x * all);
            snd_sample_t s = {.pcm = x, .frames = all, .rate = d->rate};
            for (uint32_t i = 0; i < all; i++) {
                int v = i < lead || (k == 1 && i >= lead + 2 * n) ? 0 : d->pcm[(i - lead) % n];
                r = r * 1664525u + 1013904223u;
                v += k ? (int)(r >> 16) % 65 - 32 : 0;
                x[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            snd_break_fit(&s, "my break", &w);
            {
                const double off = s.bpm10 / 10.0 / bpm - 1.0, first = ((double)(s.pcm - x) - lead) / d->rate;
                if (k)
                    worst = fmax(worst, fabs(off));
                CHECK(fabs(off) < 0.007 && s.pcm >= x && s.pcm + s.frames <= x + all, "break %d, %d: %.1f BPM, not %.0f", b, k,
                      s.bpm10 / 10.0, bpm);
                CHECK(k ? s.cut && fabs(first) < 0.005 && fabs((double)s.frames / (2.0 * n) - 1.0) < 0.01
                        : !s.cut && s.pcm == x && s.frames == all, "break %d, %d: from %.3f s, %u frames of %u", b, k, first,
                      s.frames, 2 * n);
            }
            s = (snd_sample_t){.pcm = x, .frames = all, .rate = d->rate};
            snd_break_fit(&s, "my break 97.5", &w);
            CHECK(s.bpm10 == 975 && s.pcm == x && s.frames == all && !s.cut, "the tempo in the name doesn't win");
            CHECK(!s.alt10, "a tempo in the name, and another beside it");
            free(x);
        }
    }
    {                                            /* 0.23.0: half or double, by the song */
        const snd_sample_t d = {.bpm10 = 850, .alt10 = 1700}, e = {.bpm10 = 850};
        CHECK(fabsf(break_speed(&d, 170.0f) - 1.0f) < 1e-4f && fabsf(break_speed(&d, 90.0f) - 90.0f / 85.0f) < 1e-4f &&
              fabsf(break_speed(&d, 140.0f) - 140.0f / 170.0f) < 1e-4f, "85 or 170: %.2f at 170, %.2f at 90, %.2f at 140",
              (double)break_speed(&d, 170.0f), (double)break_speed(&d, 90.0f), (double)break_speed(&d, 140.0f));
        CHECK(fabsf(break_speed(&e, 170.0f) - 2.0f) < 1e-4f, "a sure 85 doesn't follow a song at 170");
    }
    printf("  untrimmed breaks: the tempo to %.2f%% at worst\n", 100.0 * worst);
    for (int k = 0; k < 400; k++) {              /* (silence, hiss, clicks, full scale; any length and rate) */
        static const uint32_t RT[6] = {8000, 11025, 22050, 44100, 96000, 192000};
        const uint32_t rate = RT[k % 6], n = 2 + (uint32_t)((k * 7919u) % (k % 40 ? rate * 3 : rate * 34));
        int16_t *x = malloc(sizeof *x * n);
        snd_sample_t s = {.pcm = x, .frames = n, .rate = rate};
        for (uint32_t i = 0; i < n; i++) {
            r = r * 1664525u + 1013904223u;
            x[i] = (int16_t)(k % 5 == 0 ? 0 : k % 5 == 1 ? (int)(r >> 16) - 32768 : k % 5 == 2 ? (r >> 8) % 5000 == 0 ? -32768 : 0
                             : k % 5 == 3 ? -32768 : i * 5 / n % 2 ? (int)(r >> 20) : 0);
        }
        snd_break_fit(&s, "", &w);
        CHECK(s.frames >= 2 && s.pcm >= x && s.pcm + s.frames <= x + n, "a sound of %u frames at %u Hz: %u from %d", n, rate,
              s.frames, (int)(s.pcm - x));
        if (k % 5 == 0)
            CHECK(s.bpm10 == snd_guess_bpm10(n, rate) && !s.cut && (s.alt10 == s.bpm10 * 2 || s.alt10 == s.bpm10 / 2),
                  "silence: not the guess from its length");
        free(x);
    }
}

static void test_wav(void)
{
    static uint8_t w[1 << 16];
    static int16_t pcm[4096];
    static const struct { int ch, bits, fmt, ext; } F[] = {
        {1, 8, 1, 0}, {1, 16, 1, 0}, {2, 16, 1, 0}, {1, 24, 1, 0}, {2, 24, 1, 1}, {1, 32, 1, 0}, {2, 32, 3, 0},
        {1, 64, 3, 0}, {6, 16, 1, 1}};
    uint32_t frames, rate;
    for (unsigned k = 0; k < sizeof F / sizeof F[0]; k++) {
        const size_t n = make_wav(w, F[k].ch, F[k].bits, F[k].fmt, 1000, F[k].ext);
        int bad = 0;
        CHECK(snd_wav_info(w, n, &frames, &rate) == 0 && frames == 1000 && rate == 44100, "wav %d-bit x%d: info", F[k].bits, F[k].ch);
        CHECK(snd_wav_decode(w, n, pcm, 4096) == 1000, "wav %d-bit x%d: decode", F[k].bits, F[k].ch);
        for (int i = 0; i < 1000; i++) {
            const double v = (i - 500) / 1000.0, mono = (v - 0.5 * v * (F[k].ch - 1)) / F[k].ch;
            if (fabs(pcm[i] / 32767.0 - mono) > (F[k].bits == 8 ? 0.02 : 0.001))
                bad++;
        }
        CHECK(bad == 0, "wav %d-bit x%d (fmt %d%s): %d frames off", F[k].bits, F[k].ch, F[k].fmt, F[k].ext ? ", extensible" : "", bad);
    }
    /* not WAVs: refused, and never read past the end (ASan) */
    {
        const size_t n = make_wav(w, 1, 16, 1, 100, 0);
        CHECK(snd_wav_info(w, 11, &frames, &rate) == -1 && snd_wav_info((const uint8_t *)"RIFF0000WAVX", 12, &frames, &rate) == -1,
              "junk refused");
        for (size_t cut = 0; cut < n; cut += 7) {                /* every truncation */
            uint8_t *c = malloc(cut ? cut : 1);
            memcpy(c, w, cut);
            if (snd_wav_info(c, cut, &frames, &rate) == 0)
                CHECK(snd_wav_decode(c, cut, pcm, 4096) >= 0, "truncated at %zu", cut);
            free(c);
        }
        srand(7);
        for (int t = 0; t < 2000; t++) {                          /* random corruptions */
            uint8_t *c = malloc(n);
            memcpy(c, w, n);
            for (int k = 0; k < 6; k++)
                c[(size_t)rand() % n] = (uint8_t)rand();
            if (snd_wav_info(c, n, &frames, &rate) == 0)
                snd_wav_decode(c, n, pcm, 4096);
            free(c);
        }
    }
    printf("  WAV decoder: 8 / 16 / 24 / 32-bit, float 32 / 64, stereo and more, extensible; junk refused\n");
}

/* ------------------------------------------------------------------------------------- the bass, the kick --- */

static void test_bass(void)
{
    double f;
    float a, b;
    /* in tune: note 45 (A2) is 110 Hz, the square through an open filter */
    kit();
    midi3(0xBD, SND_B_WAVE, 127);
    midi3(0xBD, SND_B_CUTOFF, 127);
    midi3(0xBD, SND_B_RES, 0);
    midi3(0x9D, 45, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 110.0 - 1.0) < 0.01, "bass A2: %.2f Hz, want 110", f);
    /* the slide: a note while one is held glides there (not there at once, there after 300 ms) and doesn't start the
     * filter envelope again */
    kit();
    midi3(0x9D, 36, 100);
    snd_run(&S, buf, RATE / 10);
    {
        const float fe = S.bass.fe, start = S.bass.lf;
        midi3(0x9D, 48, 100);                    /* (overlapping: the core's slide) */
        midi3(0x8D, 36, 0);
        snd_run(&S, buf, RATE / 100);
        CHECK(S.bass.lf > start + 0.05f && S.bass.lf < S.bass.lt - 0.05f, "slide: under way after 10 ms");
        CHECK(S.bass.fe < fe && S.bass.gate, "slide: the filter envelope goes on, the note held");
        snd_run(&S, buf, RATE * 3 / 10);
        CHECK(fabsf(S.bass.lf - S.bass.lt) < 0.01f, "slide: there after 300 ms");
    }
    /* the accent (velocity above 120): louder */
    kit();
    midi3(0x9D, 36, 100);
    snd_run(&S, buf, RATE / 5);
    a = peak_of(buf, RATE / 5);
    kit();
    midi3(0x9D, 36, 127);
    snd_run(&S, buf, RATE / 5);
    b = peak_of(buf, RATE / 5);
    CHECK(b > a * 1.25f && b <= 1.0f, "accent: %.3f against %.3f", b, a);
    /* the gate: let go, silent within 40 ms; and an earlier note let go after a slide leaves the new one sounding */
    kit();
    midi3(0x9D, 40, 100);
    snd_run(&S, buf, 480);
    midi3(0x8D, 40, 0);
    snd_run(&S, buf, RATE * 40 / 1000);
    CHECK(!bass_sounding(&S), "bass: let go, silent");
    /* the same every time */
    {
        static float x1[2 * RATE / 2], x2[2 * RATE / 2];
        for (int k = 0; k < 2; k++) {
            kit();
            midi3(0x9D, 36, 127);
            snd_run(&S, k ? x2 : x1, RATE / 4);
            midi3(0x9D, 43, 100);
            snd_run(&S, (k ? x2 : x1) + RATE / 2, RATE / 4);
        }
        CHECK(memcmp(x1, x2, sizeof x1) == 0, "bass: two renders differ");
    }
    printf("  bass: in tune, slide, accent, gate, the same every time\n");
}

static void test_kick(void)
{
    double f1, f2;
    kit();
    midi3(0xBE, 102, 127);                       /* (long, to count) */
    midi3(0xBE, 103, 0);
    midi3(0xBE, 105, 0);
    midi3(0x9E, 36, 127);                        /* C2: 65.4 Hz */
    snd_run(&S, buf, RATE);
    f1 = freq(buf, RATE / 4, RATE);
    CHECK(fabs(f1 / 65.406 - 1.0) < 0.015, "kick C2: %.2f Hz, want 65.41", f1);
    kit();
    midi3(0xBE, 102, 127);
    midi3(0xBE, 103, 0);
    midi3(0xBE, 105, 0);
    midi3(0xBE, 101, 127);                       /* (Pitch at the top: about a semitone up) */
    midi3(0x9E, 36, 127);
    snd_run(&S, buf, RATE);
    f2 = freq(buf, RATE / 4, RATE);
    CHECK(f2 / f1 > 1.04 && f2 / f1 < 1.07, "kick fine tune: %.3f of the note", f2 / f1);
    kit();
    midi3(0xBE, 102, 0);                         /* (Decay at 0: short) */
    midi3(0x9E, 36, 127);
    snd_run(&S, buf, RATE / 4);
    CHECK(!S.kick.on, "kick decay 0: done within 250 ms");
    printf("  kick: pitch from the note, fine tune, decay\n");
}

/* ----------------------------------------------------------------------------------------------- the lead --- */

static void lead_plain(void)                     /* VCO 1's saw alone, the filter open, no LFO: to count its pitch */
{
    kit();
    midi3(0xB4, SND_L_V2LEVEL, 0);
    midi3(0xB4, SND_L_CUTOFF, 127);
    midi3(0xB4, SND_L_EGINT, 64);
    midi3(0xB4, SND_L_RES, 0);
    midi3(0xB4, SND_L_DRIVE, 0);
}

static void test_lead(void)
{
    double f;
    lead_plain();
    midi3(0x94, 69, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 440.0 - 1.0) < 0.01, "lead A4: %.2f Hz", f);
    /* VCO 2 alone: 4' (an octave up), pitch in the middle (in tune) */
    lead_plain();
    midi3(0xB4, SND_L_V1LEVEL, 0);
    midi3(0xB4, SND_L_V2LEVEL, 127);
    midi3(0xB4, SND_L_V2OCT, 80);
    midi3(0xB4, SND_L_V2PITCH, 64);
    midi3(0x94, 57, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 440.0 - 1.0) < 0.01, "lead VCO 2 at 4': %.2f Hz, want 440", f);
    /* the glide: a legato note glides there; let go, back to the note still held */
    lead_plain();
    midi3(0x94, 60, 100);
    snd_run(&S, buf, RATE / 10);
    midi3(0x94, 72, 100);
    snd_run(&S, buf, RATE / 200);
    CHECK(S.lead.lf < S.lead.lt - 0.1f && S.lead.stage == 2, "glide: under way, the envelope not started again");
    snd_run(&S, buf, RATE / 2);
    CHECK(fabsf(S.lead.lf - S.lead.lt) < 0.01f, "glide: there");
    midi3(0x84, 72, 0);
    CHECK(S.lead.note == 60 && S.lead.gate, "let go: back to the note held");
    /* the envelope types: A/G/D holds while held, A/D falls anyway, gate holds the amp */
    for (int t = 0; t < 3; t++) {
        lead_plain();
        midi3(0xB4, SND_L_EGTYPE, t * 50);
        midi3(0xB4, SND_L_DECAY, 20);
        midi3(0x94, 60, 100);
        snd_run(&S, buf, RATE);
        CHECK(t == 2 ? S.lead.amp < 0.01f : S.lead.amp > 0.9f, "envelope type %d after a held second: amp %.3f", t, S.lead.amp);
        midi3(0x84, 60, 0);
        snd_run(&S, buf, RATE / 2);
        CHECK(!lead_sounding(&S), "envelope type %d: silent after the release", t);
    }
    /* the bend range by RPN 0: 7 semitones, bent to the top */
    lead_plain();
    midi3(0xB4, 101, 0);
    midi3(0xB4, 100, 0);
    midi3(0xB4, 6, 7);
    midi3(0xB4, 101, 127);
    midi3(0xB4, 100, 127);
    midi3(0xE4, 127, 127);
    midi3(0x94, 69, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / (440.0 * pow(2.0, 7.0 / 12.0 * 16383.0 / 16384.0 * 8192.0 / 8192.0)) - 1.0) < 0.012, "bend 7 up: %.1f Hz", f);
    {
        static float x1[RATE], x2[RATE];
        for (int k = 0; k < 2; k++) {
            kit();
            midi3(0xB4, SND_L_V2WAVE, 0);        /* (the noise too) */
            midi3(0x94, 60, 127);
            snd_run(&S, k ? x2 : x1, RATE / 2);
        }
        CHECK(memcmp(x1, x2, sizeof x1) == 0, "lead: two renders differ");
    }
    /* 0.26.0: the third oscillator alone, two octaves down; its octaves in steps; none at the start */
    CHECK(S.lcc[SND_L_V3LEVEL] == 0 && S.lcc[SND_L_POLES] < 64 && S.lcc[SND_L_GLIDEALL] < 64 && S.lcc[SND_L_CUTOFF] == 64 &&
          S.lcc[SND_L_BASECUT] == 70, "lead: the start as before 0.26.0");
    lead_plain();
    midi3(0xB4, SND_L_V1LEVEL, 0);
    midi3(0xB4, SND_L_V3LEVEL, 127);
    midi3(0xB4, SND_L_V3OCT, 32);
    midi3(0x94, 81, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 220.0 - 1.0) < 0.01, "lead VCO 3 two octaves down: %.2f Hz, want 220", f);
    /* the cutoff and the movement around it: 50 with +20 is 70 with none; the four-pole filter takes more off */
    {
        double r[4];
        for (int k = 0; k < 4; k++) {
            lead_plain();
            midi3(0xB4, SND_L_RES, 0);
            midi3(0xB4, SND_L_BASECUT, k == 1 ? 50 : k == 2 ? 50 : 70);
            midi3(0xB4, SND_L_CUTOFF, k == 1 ? 84 : 64);
            midi3(0xB4, SND_L_POLES, k == 3 ? 127 : 0);
            midi3(0x94, 45, 100);
            snd_run(&S, buf, RATE / 2);
            r[k] = 0.0;                          /* (the top: the steps between frames) */
            for (int i = RATE / 4; i < RATE / 2; i++)
                r[k] += (double)(buf[2 * i] - buf[2 * i - 2]) * (buf[2 * i] - buf[2 * i - 2]);
        }
        CHECK(fabs(r[1] / r[0] - 1.0) < 1e-3 && r[2] < 0.8 * r[0], "lead: movement around the cutoff: %.4g %.4g %.4g", r[0], r[1], r[2]);
        CHECK(r[3] < 0.9 * r[0], "lead: four poles %.4g, two %.4g", r[3], r[0]);
    }
    /* glide on every note: one let go before the next still glides, only when it is on */
    for (int on = 0; on < 2; on++) {
        lead_plain();
        midi3(0xB4, SND_L_GLIDEALL, on * 127);
        midi3(0x94, 60, 100);
        snd_run(&S, buf, RATE / 10);
        midi3(0x84, 60, 0);
        snd_run(&S, buf, RATE / 10);
        midi3(0x94, 72, 100);
        snd_run(&S, buf, RATE / 200);
        CHECK((S.lead.lf < S.lead.lt - 0.1f) == (on == 1), "glide on every note %d: %.2f to %.2f", on, S.lead.lf, S.lead.lt);
    }
    /* 0.29.0: a steady glide: the time goes with the interval (half the Glide time a semitone), up and down alike, half way
     * at half the time; from about a fifth on no longer than 3.2 times it, so an octave arrives on a short note */
    {
        static const int LEAP[6] = {2, 4, 6, 9, 12, -4};
        const double g = 5.0 + 495.0 * (48.0 / 127.0) * (48.0 / 127.0);
        double ms[6];
        for (int k = 0; k < 6; k++) {
            const double want = abs(LEAP[k]) > 6 ? 3.2 * g : 0.5 * g * abs(LEAP[k]);
            double half = 0.0;
            float from;
            int n = 0;
            lead_plain();
            midi3(0xB4, SND_L_GLIDE, 48);
            midi3(0x94, 60, 100);
            snd_run(&S, buf, RATE / 10);
            from = S.lead.lf;
            midi3(0x94, 60 + LEAP[k], 100);
            while (fabsf(S.lead.lf - S.lead.lt) > 0.05f / 12.0f && n < RATE) {
                snd_run(&S, buf, RATE / 1000);
                n += RATE / 1000;
                if (half == 0.0 && fabsf(S.lead.lf - from) >= 0.5f * fabsf(S.lead.lt - from))
                    half = 1000.0 * n / RATE;
            }
            ms[k] = 1000.0 * n / RATE;
            CHECK(ms[k] > want && ms[k] < want + 45.0, "glide over %d semitones: %.0f ms, want %.0f and its rounded end", LEAP[k], ms[k], want);
            CHECK(fabs(half - 0.5 * want) < 3.0, "glide over %d semitones: half way after %.0f ms, want %.0f", LEAP[k], half, 0.5 * want);
        }
        printf("  lead: the glide over 2, 4, 6, 9, 12 semitones: %.0f, %.0f, %.0f, %.0f, %.0f ms\n", ms[0], ms[1], ms[2], ms[3], ms[4]);
        CHECK(fabs(ms[1] - ms[5]) < 2.0, "glide down %.0f ms, up %.0f", ms[5], ms[1]);
    }
    /* 0.27.0: the mod wheel's vibrato: the pitch counted 5 ms at a time, 5.6 Hz up and down, up to 70 cents; at rest none */
    for (int k = 0; k < 2; k++) {
        double lo = 1e9, hi = 0.0;
        int turns = 0, was = 0;
        lead_plain();
        midi3(0xB4, SND_L_MOD, k * 127);
        midi3(0x94, 93, 100);                    /* (A6, 1760 Hz: enough cycles in 10 ms) */
        snd_run(&S, buf, RATE / 2);
        snd_run(&S, buf, RATE);
        for (int i = 0; i + RATE / 50 <= RATE; i += RATE / 100) {
            const double c = freq(buf, i, i + RATE / 50);
            const int up = c > 1760.0;
            lo = c < lo ? c : lo, hi = c > hi ? c : hi;
            turns += i && up != was;
            was = up;
        }
        const double cents = 600.0 * log2(hi / lo);
        CHECK(k ? cents > 50.0 && cents < 75.0 && turns >= 10 && turns <= 13 : cents < 6.0, "vibrato, wheel %d: +-%.1f cents, %d turns a second",
              k * 127, cents, turns);
    }
    printf("  lead: in tune, VCO 2 octave, glide, last note, envelope types, bend range, the same every time\n");
}


static void fm_sine(int alg, int ratio, int fixed)   /* one operator (OP1), a sine: ratio, or fixed (100 Hz x 10^fine/100) */
{
    uint8_t b[128];
    memset(b, 0, sizeof b);
    for (int k = 0; k < 6; k++) {                /* (OP6 first) */
        uint8_t *o = b + 17 * k;
        o[0] = o[1] = o[2] = o[3] = 99;
        o[4] = o[5] = o[6] = 99;                 /* (held at the top; let go, the release falls to 0) */
        o[8] = 39;
        o[12] = 7 << 3;                          /* (no detune) */
        o[14] = k == 5 ? 99 : 0;
        o[15] = (uint8_t)((k == 5 ? ratio : 1) << 1 | (k == 5 && fixed));
    }
    for (int i = 0; i < 4; i++)                  /* (the pitch envelope flat) */
        b[102 + i] = 99, b[106 + i] = 50;
    b[110] = (uint8_t)alg;
    b[111] = 1 << 3;                             /* (key sync) */
    b[112] = 35;
    b[117] = 24;
    snd_dx7_unpack(&S.fm.pt[5].p, b);
}

static void test_fm(void)
{
    double f;
    /* every program sounds (a chord), stays finite and in range, and ends after the release */
    for (int p = 0; p < SNDFM_NVOICE; p++) {
        float peak = 0.0f;
        int finite = 1;
        kit();
        midi3(0xC5, p, 0);
        CHECK(S.fm.pt[5].prog == p, "program %d", p);
        midi3(0x95, 60, 100), midi3(0x95, 64, 100), midi3(0x95, 67, 100);
        snd_run(&S, buf, RATE / 2);
        for (int i = 0; i < RATE; i++) {
            if (!isfinite(buf[i]))
                finite = 0;
            if (fabsf(buf[i]) > peak)
                peak = fabsf(buf[i]);
        }
        midi3(0x85, 60, 0), midi3(0x85, 64, 0), midi3(0x85, 67, 0);
        for (int k = 0; k < 16; k++)
            snd_run(&S, buf, RATE / 2);
        CHECK(finite && peak > 0.05f && peak <= 1.0f, "FM %d %.10s: peak %.3f", p + 1, (const char *)SNDFM_BANK[p] + 118, peak);
        CHECK(fm_sounding(&S) == 0, "FM %d %.10s: still sounding 8 s after the release", p + 1, (const char *)SNDFM_BANK[p] + 118);
    }
    /* in tune: a sine at the note's pitch, by ratio (x 2), fixed (1000 Hz), and transposed 36 semitones up */
    kit();
    fm_sine(31, 1, 0);
    midi3(0x95, 69, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 440.0 - 1.0) < 0.003, "FM A4: %.2f Hz", f);
    kit();
    fm_sine(31, 2, 0);
    midi3(0x95, 57, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 440.0 - 1.0) < 0.003, "FM ratio 2 on A3: %.2f Hz", f);
    kit();
    fm_sine(31, 3, 1);                           /* (fixed, coarse 3: 1000 Hz whatever the note) */
    midi3(0x95, 40, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 1000.0 - 1.0) < 0.003, "FM fixed 1000 Hz: %.2f Hz", f);
    kit();
    midi3(0xB5, SND_F_TRANSPOSE, 127);
    fm_sine(31, 1, 0);
    midi3(0x95, 33, 100);
    snd_run(&S, buf, RATE / 2);
    f = freq(buf, RATE / 10, RATE / 2);
    CHECK(fabs(f / 440.0 - 1.0) < 0.003, "FM transposed 36 up from A1: %.2f Hz", f);
    /* velocity: the e-piano softer and darker played softly */
    {
        float pk[2];
        for (int k = 0; k < 2; k++) {
            kit();
            midi3(0x95, 60, k ? 127 : 30);
            snd_run(&S, buf, RATE / 4);
            pk[k] = peak_of(buf, RATE / 4);
        }
        CHECK(pk[0] < 0.5f * pk[1], "FM velocity: %.3f at 30, %.3f at 127", pk[0], pk[1]);
    }
    /* SND_FM_NV voices at most (8 from 0.17.0); more notes take them */
    kit();
    midi3(0xC5, 17, 0);                          /* (Madlib Org: it holds) */
    for (int n = 0; n < SND_FM_NV + 2; n++)
        midi3(0x95, 48 + 3 * n, 100);
    snd_run(&S, buf, RATE / 4);
    CHECK(fm_sounding(&S) == SND_FM_NV && isfinite(buf[0]), "FM voices: %d", fm_sounding(&S));
    /* the algorithm knob replaces the program's, until another program is chosen; programs above 31: none */
    kit();
    midi3(0xB5, SND_F_ALGO, 127);
    midi3(0x95, 60, 100);
    CHECK(S.fm.v[0].alg == 31, "the algorithm knob: %d", S.fm.v[0].alg);
    midi3(0xC5, 2, 0);
    midi3(0xC5, 40, 0);
    midi3(0x95, 62, 100);
    CHECK(S.fm.pt[5].prog == 2 && S.fm.v[1].alg == S.fm.pt[5].p.alg && S.fm.pt[5].p.alg == 2, "a program change: its own algorithm (%d)",
          S.fm.v[1].alg);
    /* 0.17.0, two parts (channels 6 and 2, the built-in FM's and its 2nd part's): each its own program, knobs and
     * bend; the voices shared; a part's notes off, all notes off and program changes touch only its own */
    {
        static float a[2 * RATE], b2[2 * RATE];
        double f1, f2;
        kit();
        snd_set_chan(&S, 1, SND_FM);
        midi3(0xC5, 4, 0), midi3(0xC1, 11, 0);
        CHECK(S.fm.pt[5].prog == 4 && S.fm.pt[1].prog == 11, "two FM parts' programs: %d and %d", S.fm.pt[5].prog,
              S.fm.pt[1].prog);
        midi3(0xB1, SND_F_TRANSPOSE, 127);       /* (the 2nd part 36 up; the first as it was) */
        CHECK(S.fcc[1][SND_F_TRANSPOSE] == 127 && S.fcc[5][SND_F_TRANSPOSE] == 64, "an FM part's knob moved the other's");
        midi3(0x95, 60, 100), midi3(0x91, 60, 100);
        CHECK(fm_sounding(&S) == 2 && S.fm.v[0].ch == 5 && S.fm.v[1].ch == 1, "two FM parts' notes: %d voices", fm_sounding(&S));
        midi3(0x81, 60, 0);                      /* (the 2nd part's note off: the first's still held) */
        CHECK(S.fm.v[0].down && !S.fm.v[1].down, "a part's note off let go of the other's");
        midi3(0xB5, 123, 0);
        CHECK(!S.fm.v[0].down, "all notes off on the first part");
        kit();
        snd_set_chan(&S, 1, SND_FM);
        fm_sine(31, 1, 0);                       /* (the first part a sine; the 2nd part a sine too, transposed) */
        memcpy(&S.fm.pt[1].p, &S.fm.pt[5].p, sizeof S.fm.pt[1].p);
        midi3(0xB1, SND_F_TRANSPOSE, 127);
        midi3(0x95, 57, 100);
        snd_run(&S, a, RATE / 2);
        f1 = freq(a, RATE / 10, RATE / 2);
        midi3(0x85, 57, 0);
        for (int k = 0; k < 8; k++)
            snd_run(&S, a, RATE / 2);
        midi3(0x91, 21, 100);                    /* (A0, 36 up: A3) */
        snd_run(&S, b2, RATE / 2);
        f2 = freq(b2, RATE / 10, RATE / 2);
        CHECK(fabs(f1 / 220.0 - 1.0) < 0.003 && fabs(f2 / 220.0 - 1.0) < 0.003, "two FM parts in tune: %.2f and %.2f Hz", f1, f2);
        midi3(0xE1, 127, 127);                   /* (the 2nd part bent: the first not) */
        CHECK(S.fm.pt[1].bend > 0.15f && S.fm.pt[5].bend == 0.0f, "a part's bend: %.3f, the other's %.3f", S.fm.pt[1].bend,
              S.fm.pt[5].bend);
        midi3(0xC1, 3, 0);
        CHECK(S.fm.pt[1].prog == 3 && S.fm.pt[5].prog == 0, "a part's program change moved the other's");
        snd_set_chan(&S, 1, SND_MIDI);
        printf("  fm, two parts: their own programs, knobs, notes, bend; in tune; the voices shared\n");
    }
    /* the same every time; and what six voices cost */
    {
        static float x1[RATE], x2[RATE];
        for (int k = 0; k < 2; k++) {
            kit();
            midi3(0xC5, 5, 0);
            midi3(0xB5, SND_F_WHEEL, 100);
            midi3(0x95, 60, 127), midi3(0x95, 63, 90);
            snd_run(&S, k ? x2 : x1, RATE / 2);
        }
        CHECK(memcmp(x1, x2, sizeof x1) == 0, "FM: two renders differ");
    }
    {
        const clock_t c0 = clock();
        kit();
        midi3(0xC5, 17, 0);
        for (int n = 0; n < 6; n++)
            midi3(0x95, 48 + 4 * n, 100);
        for (int k = 0; k < 20; k++)
            snd_run(&S, buf, RATE / 2);
        printf("  fm: 32 programs sound and end, in tune (ratio, fixed, transpose), velocity, six voices, programs and the\n"
               "      algorithm knob, the same every time; six voices for 10 s: %.0f ms of CPU here (with the sanitizers)\n",
               1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC);
    }
}

/* the period by autocorrelation (the left channel, frames a..b; 50-1000 Hz): for sounds with many harmonics */
static double acf_freq(const float *x, int a, int b)
{
    static double c[RATE / 50 + 2];
    int best = 0;
    double top = 0.0;
    for (int lag = RATE / 1000 - 1; lag <= RATE / 50 + 1; lag++) {
        c[lag] = 0.0;
        for (int i = a; i + lag < b; i++)
            c[lag] += (double)x[2 * i] * x[2 * (i + lag)];
        if (lag >= RATE / 1000 && lag <= RATE / 50 && c[lag] > top)
            top = c[lag];
    }
    for (int lag = RATE / 1000; lag <= RATE / 50 && !best; lag++)   /* (the first peak near the top: not a multiple) */
        if (c[lag] >= 0.85 * top && c[lag] >= c[lag - 1] && c[lag] >= c[lag + 1])
            best = lag;
    if (!best)
        return 0.0;
    {                                            /* (between frames: a parabola through the peak) */
        const double d = c[best - 1] - 2.0 * c[best] + c[best + 1];
        return (double)RATE / ((double)best + (d != 0.0 ? 0.5 * (c[best - 1] - c[best + 1]) / d : 0.0));
    }
}

static void test_jv(void)
{
    double f;
    /* every program sounds (a chord on the first part), stays finite and in range, ends after the release */
    for (int p = 0; p < snd_jv_count(); p++) {
        float peak = 0.0f;
        int finite = 1;
        kit();
        midi3(0xCC, p, 0);
        CHECK(S.jvp[12].prog == p, "JV program %d", p);
        midi3(0x9C, 48, 100), midi3(0x9C, 60, 100), midi3(0x9C, 64, 100), midi3(0x9C, 67, 100);
        snd_run(&S, buf, RATE / 2);
        for (int i = 0; i < RATE; i++) {
            if (!isfinite(buf[i]))
                finite = 0;
            if (fabsf(buf[i]) > peak)
                peak = fabsf(buf[i]);
        }
        midi3(0x8C, 48, 0), midi3(0x8C, 60, 0), midi3(0x8C, 64, 0), midi3(0x8C, 67, 0);
        for (int k = 0; k < 12; k++)
            snd_run(&S, buf, RATE / 2);
        CHECK(finite && peak > 0.05f && peak <= 1.0f, "JV %d %s: peak %.3f", p, snd_jv_name(p), peak);
        CHECK(jv_sounding(&S) == 0, "JV %d %s: still sounding 6 s after the release", p, snd_jv_name(p));
    }
    CHECK(snd_jv_count() >= 16 && !strcmp(snd_jv_name(0), "Jazz Rhodes") && !strcmp(snd_jv_name(13), "OrchestraHit") &&
              !strcmp(snd_jv_name(snd_jv_count()), ""), "the JV's programs: the GEN-1 Keys parts first");
    /* the names the instrument pages list are the programs' (the FM's: the bank's) */
    {
        const int pj = eng_prof_find("gen1jv"), pf = eng_prof_find("gen1fm");
        char want[2048] = "";
        for (int p = 0; p < snd_jv_count(); p++)
            strcat(strcat(want, p ? "|" : ""), snd_jv_name(p));
        CHECK(pj >= 0 && eng_prof_find("gen1jvb") >= 0 && !strcmp(eng_prof_str(pj, PS_CC_OPTIONS, 0), want),
              "gen1jv.csv's programs are not snd.c's: %s", pj >= 0 ? eng_prof_str(pj, PS_CC_OPTIONS, 0) : "-");
        want[0] = 0;
        for (int p = 0; p < SNDFM_NVOICE; p++) {
            char nm[11];
            int n = 10;
            memcpy(nm, SNDFM_BANK[p] + 118, 10);
            while (n > 0 && nm[n - 1] == ' ')
                n--;
            nm[n] = 0;
            strcat(strcat(want, p ? "|" : ""), nm);
        }
        CHECK(pf >= 0 && !strcmp(eng_prof_str(pf, PS_CC_OPTIONS, 0), want), "gen1fm.csv's programs are not the bank's");
    }
    /* two parts at once, each its own program; in tune (Moody Tron's two saws on A3, the filter's top harmonics gone) */
    kit();
    midi3(0xCC, 7, 0);
    midi3(0xC6, 5, 0);
    midi3(0x9C, 57, 100);
    midi3(0x96, 72, 100);
    CHECK(S.jv[0].prog == 7 && S.jv[1].prog == 5 && S.jv[0].ch == 12 && S.jv[1].ch == 6, "JV: two parts' programs");
    kit();
    midi3(0xCC, 7, 0);
    midi3(0x9C, 57, 100);
    snd_run(&S, buf, RATE / 2);
    f = acf_freq(buf, RATE / 5, RATE / 5 + 4800);
    CHECK(fabs(f / 220.0 - 1.0) < 0.01, "JV Moody Tron A3: %.2f Hz", f);
    /* the bend range by RPN 0 (12), bent to the top: an octave up */
    kit();
    midi3(0xCC, 7, 0);
    midi3(0xBC, 101, 0), midi3(0xBC, 100, 0), midi3(0xBC, 6, 12), midi3(0xBC, 101, 127), midi3(0xBC, 100, 127);
    midi3(0xEC, 127, 127);
    midi3(0x9C, 57, 100);
    snd_run(&S, buf, RATE / 2);
    f = acf_freq(buf, RATE / 5, RATE / 5 + 4800);
    CHECK(fabs(f / 440.0 - 1.0) < 0.01, "JV bent an octave up from A3: %.2f Hz", f);
    /* sixteen voices between the parts; the hold pedal keeps notes let go until it is */
    kit();
    midi3(0xCC, 16, 0);                          /* (Strings: they hold) */
    for (int n = 0; n < 20; n++)
        midi3(n & 1 ? 0x96 : 0x9C, 40 + 2 * n, 100);
    snd_run(&S, buf, RATE / 4);
    CHECK(jv_sounding(&S) == SND_JV_NV && isfinite(buf[0]), "JV voices: %d", jv_sounding(&S));
    kit();
    midi3(0xCC, 16, 0);
    midi3(0xBC, SND_J_HOLD, 127);
    midi3(0x9C, 60, 100);
    midi3(0x8C, 60, 0);
    snd_run(&S, buf, RATE);
    CHECK(jv_sounding(&S) == 1 && S.jv[0].held && S.jv[0].ast == 1, "JV hold: the note still held");
    midi3(0xBC, SND_J_HOLD, 0);
    for (int k = 0; k < 4; k++)
        snd_run(&S, buf, RATE / 2);
    CHECK(jv_sounding(&S) == 0, "JV hold let go: the note released");
    /* the same every time; and what sixteen voices cost (the organ, strings and e-piano at once) */
    {
        static float x1[RATE], x2[RATE];
        for (int k = 0; k < 2; k++) {
            kit();
            midi3(0xCC, 13, 0);                  /* (OrchestraHit: its noise too) */
            midi3(0xC6, 5, 0);
            midi3(0xB6, SND_J_WHEEL, 100);
            midi3(0x9C, 60, 127), midi3(0x96, 63, 90);
            snd_run(&S, k ? x2 : x1, RATE / 2);
        }
        CHECK(memcmp(x1, x2, sizeof x1) == 0, "JV: two renders differ");
    }
    {
        const clock_t c0 = clock();
        kit();
        midi3(0xCC, 5, 0);
        midi3(0xC6, 16, 0);
        for (int n = 0; n < 6; n++)
            midi3(0x9C, 48 + 4 * n, 100);
        for (int n = 0; n < 6; n++)
            midi3(0x96, 50 + 4 * n, 100);
        midi3(0xC6, 0, 0);
        for (int n = 0; n < 4; n++)
            midi3(0x96, 60 + 3 * n, 100);
        for (int k = 0; k < 20; k++)
            snd_run(&S, buf, RATE / 2);
        printf("  jv: %d programs sound and end, two parts, in tune, bend range, sixteen voices, the hold pedal, the\n"
               "      pages' names, the same every time; sixteen voices for 10 s: %.0f ms of CPU here (with the sanitizers)\n",
               snd_jv_count(), 1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC);
    }
}

/* 0.24.0: the orchestra hit: every note from C2 to C7 in tune (over the octaves its own pitch class leads all but the
 * fifth, its third harmonic, by 3 dB or more, and the fifth isn't far above it), a chord's low once and under its lowest note whatever order the notes come in (also a few ms apart), its
 * end by itself while the notes are held, silent without its recordings, and no trouble when one is replaced */
static double db(double a, double b);
static void test_orch(void)
{
    static const uint8_t CH[3][4] = {{48, 60, 63, 67}, {67, 63, 60, 48}, {60, 67, 48, 63}};
    double worst = 99.0;
    for (int note = 36; note <= 96; note++) {
        double c[12] = {0}, next = 0.0, own, fifth;
        int top = 0;
        kit();
        midi3(0xCC, 13, 0);
        midi3(0x9C, note, 100);
        snd_run(&S, buf, RATE / 2);
        for (int m = 43; m < 104; m++) {         /* (Goertzel at each semitone, frames 1/50 s to 0.35 s) */
            const double w = 6.283185307179586 * 440.0 * pow(2.0, (m - 69) / 12.0) / RATE, k = 2.0 * cos(w);
            double a = 0.0, b = 0.0;
            for (int i = RATE / 50; i < RATE * 35 / 100; i++) {
                const double x = buf[2 * i] * (0.5 - 0.5 * cos(6.283185307179586 * (i - RATE / 50) / (RATE * 33 / 100))) + k * a - b;
                b = a;
                a = x;
            }
            c[m % 12] += a * a + b * b - k * a * b;
        }
        own = c[note % 12];
        for (int i = 0; i < 12; i++)
            if (i != note % 12 && i != (note + 7) % 12 && c[i] > next)
                next = c[i], top = i;
        fifth = db(sqrt(c[(note + 7) % 12]), sqrt(own));
        worst = fmin(worst, db(sqrt(own), sqrt(next)));
        CHECK(db(sqrt(own), sqrt(next)) > 3.0 && fifth < 6.0, "orchestra hit %d: %.1f dB over pitch class %d, the fifth at %+.1f",
              note, db(sqrt(own), sqrt(next)), top, fifth);
    }
    for (int k = 0; k < 6; k++) {
        int lows = 0, under = -1;
        kit();
        midi3(0xCC, 13, 0);
        for (int i = 0; i < 4; i++) {
            midi3(0x9C, CH[k % 3][i], 100);
            if (k >= 3)
                snd_run(&S, buf, RATE / 200);
        }
        for (int i = 0; i < SND_JV_NV; i++)
            if (S.jv[i].on && S.jv[i].sm[1].d)
                lows++, under = S.jv[i].note;
        CHECK(lows == 1 && under == 48, "orchestra hit, order %d: %d lows, under %d", k, lows, under);
        for (int i = 0; i < 6; i++)
            snd_run(&S, buf, RATE / 2);
        CHECK(jv_sounding(&S) == 0, "orchestra hit: %d voices 3 s after a held chord", jv_sounding(&S));
    }
    kit();
    midi3(0xCC, 13, 0);
    midi3(0x9C, 60, 100);
    snd_run(&S, buf, RATE / 10);
    for (int i = 0; i < 4; i++)
        snd_slot_set(&S, SNDK_ORCH + i, 0);
    snd_run(&S, buf, RATE / 2);
    CHECK(jv_sounding(&S) == 0 && isfinite(buf[0]), "orchestra hit: still sounding without its recordings");
    midi3(0x9C, 60, 100);
    memset(buf, 0, sizeof buf);
    snd_run(&S, buf, RATE / 10);
    CHECK(jv_sounding(&S) == 0 && peak_of(buf, RATE / 10) < 1e-2f, "orchestra hit: sounds without its recordings");
    printf("  orchestra hit: C2 to C7 in tune (its pitch class %.1f dB over any but the fifth's), one low a chord,\n"
           "      ends by itself\n", worst);
}

/* 0.32.0: the recorded leads (JV programs 25-31). Every note from C4 to C7 in tune (the toy bells an octave up, as a
 * glockenspiel is written), a held one going on round its loop as loud as before and without a click where it turns, a
 * plucked one ending by itself; silent without their recordings. */
static double level_at(int from, int n)         /* frames of buf, dB */
{
    double e = 0.0;
    for (int i = from; i < from + n; i++)
        e += buf[2 * i] * (double)buf[2 * i] + buf[2 * i + 1] * (double)buf[2 * i + 1];
    return 10.0 * log10(e / n + 1e-12);
}
static double cents_off(const float *x, int n, double f)   /* the strongest pitch within 60 cents of f, cents from it */
{
    double best = 0.0, at = 0.0;
    for (int c = -60; c <= 60; c += 2) {
        double e = 0.0;
        for (int h = 1; h <= 2; h++) {
            const double k = 2.0 * cos(6.283185307179586 * h * f * pow(2.0, c / 1200.0) / RATE);
            double a = 0.0, b = 0.0;
            for (int i = 0; i < n; i++) {
                const double y = x[2 * i] * (0.5 - 0.5 * cos(6.283185307179586 * i / n)) + k * a - b;
                b = a;
                a = y;
            }
            e += a * a + b * b - k * a * b;
        }
        if (e > best)
            best = e, at = c;
    }
    return at;
}
static void test_jv_leads(void)
{
    double off = 0.0, dip = 0.0, click = -99.0;
    CHECK(snd_jv_count() == 32 && !strcmp(snd_jv_name(25), "Flute") && !strcmp(snd_jv_name(31), "Toy Bells"), "the recorded leads");
    for (int p = 25; p < 32; p++) {
        const int bells = p == 31, held = p != 31 && p != 28 && p != 30;
        for (int note = 60; note <= 96; note++) {
            double c, was, lv;
            kit();
            midi3(0xCC, p, 0);
            midi3(0xBC, SND_J_WHEEL, 0);
            midi3(0x9C, note, 100);
            snd_run(&S, buf, RATE / 2);
            c = cents_off(buf + 2 * (RATE / 10), RATE * 3 / 10, 440.0 * pow(2.0, (note + 12 * bells - 69) / 12.0));
            off = fmax(off, fabs(c));
            CHECK(fabs(c) <= 25.0, "%s, note %d: %+.0f cents", snd_jv_name(p), note, c);
            was = level_at(RATE / 4, RATE / 4);
            for (int k = 1; k < 8; k++) {        /* four seconds: round its loop a few times */
                snd_run(&S, buf, RATE / 2);
                lv = level_at(0, RATE / 2) - was;
                if (held) {
                    dip = fmax(dip, fabs(lv));
                    CHECK(fabs(lv) < 3.5, "%s, note %d: %+.1f dB after %.1f s", snd_jv_name(p), note, lv, 0.5 * k);
                }
            }
            CHECK(held ? jv_sounding(&S) == 1 : p == 30 || jv_sounding(&S) == 0, "%s, note %d after 4 s: %d voices", snd_jv_name(p),
                  note, jv_sounding(&S));
            midi3(0x8C, note, 0);
            for (int k = 0; k < 4; k++)
                snd_run(&S, buf, RATE / 2);
            CHECK(jv_sounding(&S) == 0, "%s, note %d: still sounding 2 s after its release", snd_jv_name(p), note);
        }
    }
    for (int i = 0; i < 4 * SL_N; i++) {         /* the loops themselves: the step where each turns, against the steps around it */
        const snd_rec_t *z = &SND_LEADS[i / 4][i % 4];
        const int16_t *x = SMP[SNDK_LEADS + i].pcm;
        double most = 1.0, turn;
        if (!z->to)
            continue;
        CHECK(z->to < SMP[SNDK_LEADS + i].frames && z->from + 4000 < z->to, "lead recording %d: its loop", i);
        for (uint32_t k = z->to - 2000; k < z->to - 2; k++)
            most = fmax(most, abs(x[k + 1] - 2 * x[k] + x[k - 1]));
        turn = fmax(abs(x[z->from] - 2 * x[z->to - 1] + x[z->to - 2]), abs(x[z->from + 1] - 2 * x[z->from] + x[z->to - 1]));
        click = fmax(click, db(turn, most));
        CHECK(turn <= 1.1 * most, "lead recording %d: a step of %.0f where it turns, %.0f before it", i, turn, most);
    }
    kit();
    midi3(0xCC, 25, 0);
    midi3(0x9C, 72, 100);
    snd_run(&S, buf, RATE / 10);
    for (int i = 0; i < 4 * SL_N; i++)
        snd_slot_set(&S, SNDK_LEADS + i, 0);
    snd_run(&S, buf, RATE / 2);
    CHECK(jv_sounding(&S) == 0 && isfinite(buf[0]), "a recorded lead: still sounding without its recording");
    midi3(0x9C, 72, 100);
    memset(buf, 0, sizeof buf);
    snd_run(&S, buf, RATE / 10);
    CHECK(jv_sounding(&S) == 0 && peak_of(buf, RATE / 10) < 1e-2f, "a recorded lead: sounds without its recording");
    printf("  recorded leads: seven programs, C4 to C7 within %.0f cents, held notes within %.1f dB over 4 s, no click where a\n"
           "      loop turns (%.1f dB against the wave's own steps)\n", off, dip, click);
}

/* 0.32.0: each style's lead program on the built-in JV, where the JV-1010's performance has no part for it (patches.tsv,
 * jvlead); the hints of the real one stay as they were, and no style is left with a lead on a built-in FM or JV and no
 * program. */
static void test_lead_programs(void)
{
    static const struct { int style; const char *name; } LEAD[] = {
        {GS_MADLIB, "Vibes"}, {GS_BLAX, "Flute"}, {GS_JUNGLE, "Horn Stab"}, {GS_REPHLEX, "Toy Bells"},
        {GS_AFROBEAT, "Horn Section"}, {GS_GRIME, "Pizzicato"}, {GS_TRIBAL, "Pan Flute"}, {GS_CUMBIA, "Accordion"}};
    for (unsigned i = 0; i < sizeof LEAD / sizeof LEAD[0]; i++) {
        const int kit = eng_inst_info(eng_style_inst(LEAD[i].style, GP_LEAD), II_OUT), pr = eng_style_prog(LEAD[i].style, GP_LEAD, SND_JV);
        int part[4];
        CHECK(kit == SND_JV && !strcmp(snd_jv_name(pr), LEAD[i].name), "%s: kit %d, the lead's program %d %s",
              gen_style_name(LEAD[i].style), kit, pr, snd_jv_name(pr));
        CHECK(eng_jv_hint(LEAD[i].style, part) && part[3] == 0, "%s: the JV-1010's hint", gen_style_name(LEAD[i].style));
    }
    for (int st = 0; st < GEN_NSTYLES; st++) {
        const int kit = eng_inst_info(eng_style_inst(st, GP_LEAD), II_OUT), pr = eng_style_prog(st, GP_LEAD, kit);
        CHECK((kit != SND_FM && kit != SND_JV) || pr >= 0, "%s: a lead without a program", gen_style_name(st));
        CHECK(eng_style_prog(st, GP_LEAD, SND_JV) < snd_jv_count(), "%s: JV program %d", gen_style_name(st), pr);
    }
    printf("  leads: eight styles with a program of their own on the built-in JV, none on the FM or JV without one\n");
}

static void fm_programs_wav(const char *dir)    /* each program: a chord, then three notes up, two seconds each */
{
    static float out[2 * RATE * 2 * SNDFM_NVOICE];
    static const int chord[3] = {60, 63, 67}, line[3] = {72, 75, 79};
    char path[512];
    memset(out, 0, sizeof out);
    for (int p = 0; p < SNDFM_NVOICE; p++) {
        float *o = out + 2 * RATE * 2 * p;
        kit();
        midi3(0xC5, p, 0);
        for (int k = 0; k < 3; k++)
            midi3(0x95, chord[k], 100);
        snd_run(&S, o, RATE * 6 / 10);
        for (int k = 0; k < 3; k++)
            midi3(0x85, chord[k], 0);
        for (int k = 0; k < 3; k++) {
            midi3(0x95, line[k], 90 + 10 * k);
            snd_run(&S, o + 2 * (RATE * 6 / 10 + k * RATE / 5), RATE / 5);
            midi3(0x85, line[k], 0);
        }
        snd_run(&S, o + 2 * (RATE * 12 / 10), RATE * 8 / 10);
    }
    snprintf(path, sizeof path, "%s/gen1-fm-programs.wav", dir);
    wav(path, out, RATE * 2 * SNDFM_NVOICE);
}

static float hades_brightness(int wheel)        /* how much is above 700 Hz (not its share: the note's own pitch is loud) */
{
    const double c = 1.0 - exp(-2.0 * 3.14159265358979 * 700.0 / RATE);
    double z = 0.0, d = 0.0;
    kit();
    midi3(0xB8, SND_H_SUB, 0);
    midi3(0xB8, SND_H_WHEEL, wheel);
    midi3(0x98, 45, 100);
    snd_run(&S, buf, RATE / 2);
    for (int i = 0; i < RATE / 2; i++) {
        z += c * (buf[2 * i] - z);
        if (i >= RATE / 4)
            d += (buf[2 * i] - z) * (buf[2 * i] - z);
    }
    return (float)sqrt(d / (RATE / 4));
}

/* 0.20.0: the FM's and the JV's programs at about one level. Each program's loudest 200 ms (BS.1770's weighting, both
 * sides together, C3 G3 C4 E4 at velocity 100) and its peak; the trims are FM_TRIM and JV_TRIM (snd.c). */
static double kweight(double *z, double x)
{
    const double y = 1.53512485958697 * x + z[0];
    double w;
    z[0] = -2.69169618940638 * x + 1.69065929318241 * y + z[1];
    z[1] = 1.19839281085285 * x - 0.73248077421585 * y;
    w = y + z[2];
    z[2] = -2.0 * y + 1.99004745483398 * w + z[3];
    z[3] = y - 0.99007225036621 * w;
    return w;
}

static double prog_level(int ch, int prog, float *peak)
{
    static const uint8_t LOW[4] = {48, 55, 60, 64}, HIGH[4] = {67, 72, 79, 84};
    const uint8_t *N = ch == 12 && prog >= 25 ? HIGH : LOW;   /* (0.32.0: the recorded leads where leads play) */
    static float x[RATE * 4];
    static double e[RATE * 2 + 1];
    double sum = 0.0;
    *peak = 0.0f;
    for (int q = 0; q < 4; q++) {
        double zl[4] = {0}, zr[4] = {0}, best = 0.0;
        kit();
        midi3(0xC0 | ch, prog, 0);
        midi3(0x90 | ch, N[q], 100);
        memset(x, 0, sizeof x);
        snd_run(&S, x, RATE * 2);
        for (int i = 0; i < RATE * 2; i++) {
            const double l = kweight(zl, x[2 * i]), r = kweight(zr, x[2 * i + 1]);
            e[i + 1] = e[i] + l * l + r * r;
            *peak = fmaxf(*peak, fmaxf(fabsf(x[2 * i]), fabsf(x[2 * i + 1])));
        }
        for (int i = 0; i + RATE / 5 <= RATE * 2; i += RATE / 100)
            best = fmax(best, e[i + RATE / 5] - e[i]);
        sum += best / (RATE / 5);
    }
    return -0.691 + 10.0 * log10(sum / 4.0 + 1e-12);
}

static void test_trims(void)
{
    for (int k = 0; k < 2; k++) {
        const int n = k ? snd_jv_count() : SNDFM_NVOICE;
        double lo = 0.0, hi = -99.0;
        for (int i = 0; i < n; i++) {
            float pk;
            const double l = prog_level(k ? 12 : 5, i, &pk);
            const int clav = !k && i == 3;       /* (the Muted Clav: a click, quieter than the rest at any safe peak) */
            if (!clav)
                lo = fmin(lo, l), hi = fmax(hi, l);
            CHECK(pk < 0.57f && (!clav || l > -27.5), "%s program %d: %.1f LUFS, peak %.2f", k ? "JV" : "FM", i, l,
                  (double)pk);
        }
        printf("  %s programs %.1f to %.1f LUFS\n", k ? "JV" : "FM", lo, hi);
        CHECK(hi - lo < (k ? 4.0 : 7.0), "the %s programs are %.1f dB apart", k ? "JV" : "FM", hi - lo);
    }
}

/* 0.23.0: a held note's energy off its harmonics (those of the sub, an octave down), against the energy on them, dB:
 * what comes back from past the top of the output's rate. A window with its sides 90 dB down, 2^15 points. */
static double off_harmonics(int note)
{
    enum { N = 1 << 15 };
    static float x[2 * (N + RATE / 2)];
    static double re[N], im[N];
    const double f = 220.0 * pow(2.0, (note - 69) / 12.0);
    double on = 0.0, off = 0.0;
    midi3(0x98, note, 100);
    memset(x, 0, sizeof x);
    snd_run(&S, x, N + RATE / 2);
    for (int i = 0, j = 0; i < N; i++) {         /* (into bit-reversed places) */
        const double p = 2.0 * 3.14159265358979 * i / N;
        re[j] = x[2 * (i + RATE / 2)] * (0.35875 - 0.48829 * cos(p) + 0.14128 * cos(2 * p) - 0.01168 * cos(3 * p));
        im[j] = 0.0;
        for (int b = N >> 1; (j ^= b) < b && b > 1; b >>= 1)
            ;
    }
    for (int l = 2; l <= N; l <<= 1)
        for (int k = 0; k < l / 2; k++) {
            const double c = cos(-2.0 * 3.14159265358979 * k / l), d = sin(-2.0 * 3.14159265358979 * k / l);
            for (int i = k; i < N; i += l) {
                const int q = i + l / 2;
                const double a = re[q] * c - im[q] * d, b = re[q] * d + im[q] * c;
                re[q] = re[i] - a, im[q] = im[i] - b;
                re[i] += a, im[i] += b;
            }
        }
    for (int i = 6; i < N / 2; i++) {
        const double r = (double)i * RATE / N / f, e = re[i] * re[i] + im[i] * im[i];
        *(fabs(r - floor(r + 0.5)) * f * N / RATE < 6.0 ? &on : &off) += e;
    }
    return 10.0 * log10(off / on);
}

static void test_hades_clean(void)
{
    static const int8_t SET[3][3] = {{20, 30, 48}, {100, 100, 100}, {127, 20, 127}};   /* fold, drive, cutoff */
    static const float MOST[3] = {-75.0f, -45.0f, -45.0f};   /* (before 0.23.0: -59, -33 and -26) */
    for (int k = 0; k < 3; k++) {
        double worst = -200.0;
        for (int n = 28; n <= 64; n += 9) {
            double d;
            kit();
            midi3(0xB8, SND_H_FOLD, SET[k][0]), midi3(0xB8, SND_H_DRIVE, SET[k][1]), midi3(0xB8, SND_H_CUTOFF, SET[k][2]);
            midi3(0xB8, SND_H_ENV, 0), midi3(0xB8, SND_H_RES, 20);
            d = off_harmonics(n);
            worst = d > worst ? d : worst;
        }
        printf("  hades, fold %d, drive %d, cutoff %d: %.0f dB off the note at worst\n", SET[k][0], SET[k][1], SET[k][2], worst);
        CHECK(worst < MOST[k], "Hades, fold %d, drive %d: %.1f dB off the note", SET[k][0], SET[k][1], worst);
    }
}

static void test_hades(void)
{
    double f;
    float b0, b1, pk[2];
    /* in tune (A2, no sub, the filter opened by the wheel), and the sub alone an octave down */
    kit();
    midi3(0xB8, SND_H_SUB, 0), midi3(0xB8, SND_H_FOLD, 0), midi3(0xB8, SND_H_WHEEL, 127), midi3(0xB8, SND_H_CUTOFF, 100);
    midi3(0x98, 45, 100);
    snd_run(&S, buf, RATE / 2);
    f = acf_freq(buf, RATE / 5, RATE / 5 + 4800);
    CHECK(fabs(f / 110.0 - 1.0) < 0.01, "Hades A2: %.2f Hz", f);
    kit();
    midi3(0xB8, SND_H_SUB, 127), midi3(0xB8, SND_H_WAVE, 0), midi3(0xB8, SND_H_FOLD, 0), midi3(0xB8, SND_H_CUTOFF, 0),
        midi3(0xB8, SND_H_ENV, 0), midi3(0xB8, SND_H_RES, 0);
    midi3(0x98, 45, 100);
    snd_run(&S, buf, RATE);
    f = acf_freq(buf, RATE / 5, RATE / 5 + 9600);
    CHECK(fabs(f / 55.0 - 1.0) < 0.01, "Hades sub of A2, filter closed: %.2f Hz", f);
    /* the mod wheel opens the filter (the core's moves and accents) */
    b0 = hades_brightness(0);
    b1 = hades_brightness(127);
    CHECK(b1 > 1.5f * b0, "Hades: the wheel opens the filter (%.4f to %.4f)", b0, b1);
    /* no velocity: a soft note as loud as a hard one */
    for (int k = 0; k < 2; k++) {
        kit();
        midi3(0x98, 40, k ? 127 : 20);
        snd_run(&S, buf, RATE / 4);
        pk[k] = peak_of(buf, RATE / 4);
    }
    CHECK(fabsf(pk[0] - pk[1]) < 1e-6f, "Hades: velocity %.3f vs %.3f", pk[0], pk[1]);
    /* glide on legato; let go, back to the held note; released, silent */
    kit();
    midi3(0x98, 36, 100);
    snd_run(&S, buf, RATE / 10);
    midi3(0x98, 48, 100);
    snd_run(&S, buf, RATE / 200);
    CHECK(S.hades.lf < S.hades.lt - 0.1f && S.hades.fe < 0.99f, "Hades glide: under way, the envelope not started again");
    midi3(0x88, 48, 0);
    CHECK(S.hades.note == 36 && S.hades.gate, "Hades: back to the note held");
    midi3(0x88, 36, 0);
    snd_run(&S, buf, RATE);
    CHECK(!hades_sounding(&S), "Hades: silent after the release");
    /* the bend: 3 semitones up at the top */
    kit();
    midi3(0xB8, SND_H_SUB, 0), midi3(0xB8, SND_H_FOLD, 0), midi3(0xB8, SND_H_WHEEL, 127), midi3(0xB8, SND_H_CUTOFF, 100);
    midi3(0xE8, 127, 127);
    midi3(0x98, 45, 100);
    snd_run(&S, buf, RATE / 2);
    f = acf_freq(buf, RATE / 5, RATE / 5 + 4800);
    CHECK(fabs(f / (110.0 * pow(2.0, 3.0 / 12.0)) - 1.0) < 0.01, "Hades bent 3 up from A2: %.2f Hz", f);
    {
        static float x1[RATE], x2[RATE];
        for (int k = 0; k < 2; k++) {
            kit();
            midi3(0xB8, SND_H_FOLD, 90);
            midi3(0x98, 38, 100);
            midi3(0xB8, SND_H_WHEEL, 70);
            snd_run(&S, k ? x2 : x1, RATE / 2);
        }
        CHECK(memcmp(x1, x2, sizeof x1) == 0, "Hades: two renders differ");
    }
    printf("  hades: in tune, the sub, the wheel on the filter, no velocity, glide and last note, bend, the same every time\n");
}

/* 0.30.0, the Hades' Detune: a second oscillator, 5 cents up at 25: the note's own level swells and dips once per beat
 * (0.35 against 0.65 of it: 10.5 dB), alike on every note; at 0 one oscillator, steady */
static void test_hades_detune(void)
{
    const double beat = 440.0 * (pow(2.0, 5.0 / 1200.0) - 1.0);
    for (int det = 0; det <= 25; det += 25) {
        double lo = 1e9, hi = 0.0, at = 0.0;
        kit();
        midi3(0xB8, SND_H_WAVE, 0), midi3(0xB8, SND_H_SUB, 0), midi3(0xB8, SND_H_FOLD, 0), midi3(0xB8, SND_H_DRIVE, 0);
        midi3(0xB8, SND_H_CUTOFF, 127), midi3(0xB8, SND_H_RES, 0), midi3(0xB8, SND_H_ENV, 0), midi3(0xB8, SND_H_DETUNE, det);
        midi3(0x98, 69, 100);
        snd_run(&S, buf, RATE);
        for (int a = RATE / 50; a + 4800 <= RATE; a += 480) {
            double re = 0.0, im = 0.0, m;
            for (int i = 0; i < 4800; i++) {
                const double p = 2.0 * 3.14159265358979 * 440.0 * (a + i) / RATE;
                re += buf[2 * (a + i)] * cos(p), im += buf[2 * (a + i)] * sin(p);
            }
            m = sqrt(re * re + im * im);
            if (m < lo)
                lo = m, at = (double)(a + 2400) / RATE;
            if (m > hi)
                hi = m;
        }
        if (!det)
            CHECK(20.0 * log10(hi / lo) < 0.5, "Hades, no detune: the note moves by %.1f dB", 20.0 * log10(hi / lo));
        else {
            CHECK(20.0 * log10(hi / lo) > 7.0 && 20.0 * log10(hi / lo) < 12.0, "Hades detuned: the note moves by %.1f dB", 20.0 * log10(hi / lo));
            CHECK(fabs(at - 0.5 / beat) < 0.04, "Hades detuned 5 cents: the first dip after %.2f s, want %.2f", at, 0.5 / beat);
        }
    }
    midi3(0x88, 69, 0);
    midi3(0x98, 45, 100);
    CHECK(S.hades.ph == S.hades.ph2 && S.hades.ph == S.hades.sph, "Hades detuned: a note's oscillators start together");
    midi3(0xB8, SND_H_DETUNE, 0);
    snd_run(&S, buf, RATE / 10);
    CHECK(S.hades.ph == S.hades.ph2, "Hades: Detune at 0, the second waits with the first");
    printf("  hades: Detune beats at its 5 cents, notes alike; none at 0\n");
}

static void jv_programs_wav(const char *dir)    /* each JV program: a chord held a second, then three notes up */
{
    static float out[2 * RATE * 3 * 40];
    static const int chord[4] = {48, 60, 63, 67}, line[3] = {72, 75, 79};
    const int n = snd_jv_count() < 40 ? snd_jv_count() : 40;
    char path[512];
    memset(out, 0, sizeof out);
    for (int p = 0; p < n; p++) {
        float *o = out + 2 * RATE * 3 * p;
        kit();
        midi3(0xCC, p, 0);
        for (int k = 0; k < 4; k++)
            midi3(0x9C, chord[k], 100);
        snd_run(&S, o, RATE);
        for (int k = 0; k < 4; k++)
            midi3(0x8C, chord[k], 0);
        for (int k = 0; k < 3; k++) {
            midi3(0x9C, line[k], 90 + 10 * k);
            snd_run(&S, o + 2 * (RATE + k * RATE / 4), RATE / 4);
            midi3(0x8C, line[k], 0);
        }
        snd_run(&S, o + 2 * (RATE * 7 / 4), RATE * 5 / 4);
    }
    snprintf(path, sizeof path, "%s/gen1-jv-programs.wav", dir);
    wav(path, out, RATE * 3 * n);
}

/* ------------------------------------------------------------------------------------ the mix (0.16.0) --- */

static double rms_at(const float *x, int a, int b, int side)   /* frames a..b: one side (0, 1) or both (-1) */
{
    double s = 0.0;
    int k = 0;
    for (int i = a; i < b; i++)
        for (int c = 0; c < 2; c++)
            if (side < 0 || side == c) {
                s += (double)x[2 * i + c] * x[2 * i + c];
                k++;
            }
    return k ? sqrt(s / k) : 0.0;
}

static int peak_at(const float *x, int a, int b, int side)    /* the frame of the loudest sample in a..b */
{
    int at = a;
    for (int i = a; i < b; i++)
        if (fabsf(x[2 * i + side]) > fabsf(x[2 * at + side]))
            at = i;
    return at;
}

static double db(double a, double b) { return 20.0 * log10((a + 1e-12) / (b + 1e-12)); }

static void quiet_mix(void)                      /* neutral, the master 20 dB down: the soft clip nearly linear */
{
    kit();
    snd_mix_set(&S, SND_MIX_MASTER, 50);
}

static void test_mix(void)
{
    static float x1[2 * RATE * 3], x2[2 * RATE * 3];
    double a, b;
    int ok = 1;
    /* the starting mix is the defaults', each in range */
    snd_init(&S, RATE);
    for (int p = 0; p < SND_MIX_N; p++) {
        const int v = snd_mix_default(p);
        if (snd_mix_get(&S, p) != v || v < 0 || v > 127)
            ok = 0;
    }
    CHECK(ok && snd_mix_default(SND_MIX_DTIME) < SND_DT_N, "the starting mix isn't the defaults'");
    /* 0.31.0: a saved mix from before: the drums' room moves to the new start where it was left alone; no later one does */
    for (int p = 0; p < SND_MIX_N; p++) {
        const int old = p == SND_MIX_REV + SND_DRUMS ? 60 : p == SND_MIX_REV + SND_SAMPLER ? 62 : snd_mix_default(p);
        CHECK(snd_mix_saved(p, old, 1) == snd_mix_default(p) && snd_mix_saved(p, 77, 1) == 77 && snd_mix_saved(p, old, SND_MIX_VER) == old,
              "a saved mix, setting %d: %d", p, snd_mix_saved(p, old, 1));
    }
    /* a kit's level: 25 steps down is 10 dB down; 0 silences it while its voices play on */
    quiet_mix();
    midi3(0x99, 38, 120);
    snd_run(&S, x1, RATE / 2);
    quiet_mix();
    snd_mix_set(&S, SND_MIX_LEVEL + SND_DRUMS, 75);
    midi3(0x99, 38, 120);
    snd_run(&S, x2, RATE / 2);
    a = db(rms_at(x2, 0, RATE / 2, -1), rms_at(x1, 0, RATE / 2, -1));
    CHECK(fabs(a + 10.0) < 0.3, "a level 25 steps down: %.2f dB", a);
    quiet_mix();
    snd_mix_set(&S, SND_MIX_LEVEL + SND_DRUMS, 0);
    midi3(0x99, 36, 120);
    snd_run(&S, x2, RATE / 20);
    CHECK(peak_of(x2, RATE / 20) == 0.0f && snd_sounding(&S) > 0, "level 0: not silent, or the voice stopped");
    /* the master: 25 steps down, 10 dB down */
    quiet_mix();
    snd_mix_set(&S, SND_MIX_MASTER, 25);
    midi3(0x99, 38, 120);
    snd_run(&S, x2, RATE / 2);
    a = db(rms_at(x2, 0, RATE / 2, -1), rms_at(x1, 0, RATE / 2, -1));
    CHECK(fabs(a + 10.0) < 0.3, "the master 25 steps down: %.2f dB", a);

    /* each bus's compressor narrows the range: a kit at its volume and 12 dB under it, nearer with it on */
    for (int bus = 0; bus < 2; bus++) {
        double d[2];
        for (int on = 0; on < 2; on++) {
            double r[2];
            for (int lo = 0; lo < 2; lo++) {
                quiet_mix();
                snd_mix_set(&S, bus ? SND_MIX_BCOMP : SND_MIX_DCOMP, on ? 127 : 0);
                if (bus) {                       /* (the Hades-style bass, held) */
                    midi3(0xB8, 7, lo ? 25 : 100);
                    midi3(0x98, 36, 100);
                } else {                         /* (the bass drum's body) */
                    midi3(0xB9, 7, lo ? 25 : 100);
                    midi3(0x99, 36, 127);
                }
                snd_run(&S, x1, RATE / 2);
                r[lo] = bus ? rms_at(x1, RATE / 10, RATE / 2, -1) : rms_at(x1, RATE / 100, RATE * 15 / 100, -1);
            }
            d[on] = db(r[0], r[1]);
        }
        CHECK(d[0] > 11.0 && d[1] < d[0] - 4.0, "%s bus: %.1f dB apart, %.1f with the compressor", bus ? "bass" : "drum", d[0], d[1]);
        printf("  the %s bus's compressor at full: 12 dB apart -> %.1f dB\n", bus ? "bass" : "drum", d[1]);
    }

    /* the duck: a held bass (the Hades-style), a kick (its own level 0: only the duck is heard) */
    {
        static const struct { int st, note, vel; const char *what; double lo, hi; } K[] = {
            {0x9E, 36, 127, "the kick's note", -19.0, -16.0}, {0x99, 36, 127, "the drums' bass drum", -19.0, -16.0},
            {0x9A, 36, 127, "the sampler's kick", -19.0, -16.0}, {0x9A, 51, 127, "the sampler's kick 2", -19.0, -16.0},
            {0x9E, 36, 50, "a soft kick", -7.0, -3.5}, {0x99, 37, 127, "a snare", -1.0, 1.0}};
        for (unsigned k = 0; k < sizeof K / sizeof K[0]; k++) {
            double r0, r1, r2;
            quiet_mix();
            snd_mix_set(&S, SND_MIX_DUCK, 127);
            for (int c = SND_DRUMS; c < SND_NKIT; c++)
                if (c != SND_HADES)
                    snd_mix_set(&S, SND_MIX_LEVEL + c, 0);
            snd_set_tempo(&S, 1200);
            midi3(0x98, 48, 100);
            snd_run(&S, x1, RATE * 4 / 10);
            midi3(K[k].st, K[k].note, K[k].vel);
            snd_run(&S, x1 + 2 * (RATE * 4 / 10), RATE * 6 / 10);
            r0 = rms_at(x1, RATE * 3 / 10, RATE * 4 / 10, -1);
            r1 = rms_at(x1, RATE * 4 / 10 + RATE / 200, RATE * 4 / 10 + RATE / 50, -1);   /* (5-20 ms after) */
            r2 = rms_at(x1, RATE * 4 / 10 + RATE * 3 / 10, RATE * 4 / 10 + RATE * 4 / 10, -1);   /* (300-400 ms) */
            CHECK(db(r1, r0) > K[k].lo && db(r1, r0) < K[k].hi && fabs(db(r2, r0)) < 1.0,
                  "duck, %s: %.1f dB, then %.1f dB", K[k].what, db(r1, r0), db(r2, r0));
        }
        printf("  the duck: 18 dB at a kick (the kick's, the drums', the sampler's two), less soft, none at a snare, back in half a beat\n");
    }

    /* the reverb: a clap's room goes on after the clap, dies away, then the reverb rests (silent, not run) */
    {
        double tail[2];
        for (int big = 0; big < 2; big++) {
            quiet_mix();
            snd_mix_set(&S, SND_MIX_REV + SND_DRUMS, 100);
            snd_mix_set(&S, SND_MIX_RSIZE, big ? 127 : 0);
            midi3(0x99, 41, 127);
            snd_run(&S, x1, RATE * 2);
            a = rms_at(x1, 0, RATE / 10, -1);
            tail[big] = db(rms_at(x1, RATE * 7 / 10, RATE * 8 / 10, -1), a);
            CHECK(db(rms_at(x1, RATE * 3 / 10, RATE * 4 / 10, -1), a) > -45.0, "reverb size %d: no room after the clap", big);
            CHECK(rms_at(x1, RATE * 18 / 10, RATE * 2, -1) < rms_at(x1, RATE * 3 / 10, RATE * 4 / 10, -1) / 4.0,
                  "reverb size %d: doesn't die away", big);
            for (int k = 0; k < 40 && snd_sounding(&S); k++)
                snd_run(&S, x1, RATE / 2);
            snd_run(&S, x1, RATE / 10);
            CHECK(snd_sounding(&S) == 0 && peak_of(x1, RATE / 10) == 0.0f, "reverb size %d: doesn't rest", big);
        }
        CHECK(tail[1] > tail[0] + 6.0, "a bigger room isn't longer: %.1f vs %.1f dB at 0.7 s", tail[1], tail[0]);
        printf("  the reverb: the room after a clap, at 0.7 s %.0f dB (smallest) to %.0f dB (largest), then rests\n", tail[0], tail[1]);
    }

    /* the delay: a clave's echoes, left at the time, right at twice it, left again, each quieter; on the tempo */
    {
        static const struct { int t10, div; double beats; } T[] = {{1200, SND_DT_8D, 0.75}, {900, SND_DT_8D, 0.75},
                                                                {1200, SND_DT_4, 1.0}, {1000, SND_DT_8T, 1.0 / 3.0}};
        for (unsigned k = 0; k < sizeof T / sizeof T[0]; k++) {
            const int d = (int)(T[k].beats * 60.0 / (T[k].t10 / 10.0) * RATE + 0.5);
            int p0, p1, p2, p3;
            quiet_mix();
            snd_mix_set(&S, SND_MIX_DLY + SND_DRUMS, 100);
            snd_mix_set(&S, SND_MIX_DTIME, T[k].div);
            snd_mix_set(&S, SND_MIX_DFB, 64);
            snd_set_tempo(&S, T[k].t10);
            midi3(0x99, 46, 127);
            snd_run(&S, x1, d * 3 + RATE / 20 < RATE * 3 ? d * 3 + RATE / 20 : RATE * 3);
            p0 = peak_at(x1, 0, RATE / 50, 0);
            p1 = peak_at(x1, d - RATE / 50, d + RATE / 50, 0);
            p2 = peak_at(x1, 2 * d - RATE / 50, 2 * d + RATE / 50, 1);
            p3 = peak_at(x1, 3 * d - RATE / 50, 3 * d + RATE / 50, 0);
            CHECK(abs(p1 - p0 - d) <= RATE / 1000 && abs(p2 - p0 - 2 * d) <= RATE / 1000 && abs(p3 - p0 - 3 * d) <= RATE / 1000,
                  "delay %d.%d BPM: echoes at %d %d %d, not %d apart", T[k].t10 / 10, T[k].t10 % 10, p1 - p0, p2 - p0, p3 - p0, d);
            CHECK(fabsf(x1[2 * p2 + 1]) > 3.0f * rms_at(x1, 2 * d - RATE / 50, 2 * d + RATE / 50, 0) &&
                      fabsf(x1[2 * p1]) > 3.0f * rms_at(x1, d - RATE / 50, d + RATE / 50, 1) &&
                      fabsf(x1[2 * p3]) < 0.35f * fabsf(x1[2 * p1]),
                  "delay: the echoes don't go left, right, left, quieter");
        }
        for (int k = 0; k < 40 && snd_sounding(&S); k++)
            snd_run(&S, x1, RATE / 2);
        CHECK(snd_sounding(&S) == 0, "the delay doesn't rest");
        printf("  the delay: echoes left, right, left, quieter, on the beat at 90-120 BPM (1/4, dotted 1/8, 1/8 triplet)\n");
    }

    /* the whole mix (its defaults): the same every time, finite, in range; then at 44.1 and 96 kHz */
    for (int k = 0; k < 2; k++) {
        kit();
        for (int p = 0; p < SND_MIX_N; p++)
            snd_mix_set(&S, p, snd_mix_default(p));
        snd_set_tempo(&S, 950);
        midi3(0x98, 36, 100), midi3(0x99, 36, 127), midi3(0x99, 38, 110), midi3(0x95, 60, 100), midi3(0x9C, 64, 90);
        midi3(0x94, 72, 100), midi3(0x9A, 36, 120);
        snd_run(&S, k ? x2 : x1, RATE * 3);
    }
    ok = 1;
    for (int i = 0; i < 2 * RATE * 3; i++)
        if (!isfinite(x1[i]) || fabsf(x1[i]) > 1.0f)
            ok = 0;
    CHECK(ok && memcmp(x1, x2, sizeof x1) == 0, "the mix: not finite, out of range, or two renders differ");
    for (int r = 0; r < 2; r++) {
        const int rate = r ? 96000 : 44100, d = (int)(0.75 * 60.0 / 120.0 * rate + 0.5);
        int p0, p1;
        kit();
        snd_set_rate(&S, rate);
        snd_mix_set(&S, SND_MIX_MASTER, 50);
        snd_mix_set(&S, SND_MIX_DLY + SND_DRUMS, 100);
        snd_mix_set(&S, SND_MIX_REV + SND_DRUMS, 100);
        snd_mix_set(&S, SND_MIX_RSIZE, 127);
        snd_set_tempo(&S, 1200);
        midi3(0x99, 46, 127);
        snd_run(&S, x1, RATE * 3 / 2 < rate ? RATE * 3 / 2 : rate);
        p0 = peak_at(x1, 0, rate / 50, 0);
        p1 = peak_at(x1, d - rate / 50, d + rate / 50, 0);
        CHECK(abs(p1 - p0 - d) <= rate / 1000, "at %d Hz: the echo at %d, not %d", rate, p1 - p0, d);
    }
    kit();
    printf("  the whole mix: the same every time, finite, in range; the echo on time at 44.1 and 96 kHz\n");

    /* its cost: the band's kits (drums, bass, lead, FM chords, JV chords) through the whole mix for 10 s, and the same
     * kits with no mix */
    for (int m = 0; m < 2; m++) {
        const clock_t c0 = clock();
        kit();
        if (m)
            for (int p = 0; p < SND_MIX_N; p++)
                snd_mix_set(&S, p, snd_mix_default(p));
        for (int k = 0; k < 20; k++) {
            midi3(0x99, 36, 127), midi3(0x99, 38, 110), midi3(0x99, 43, 90), midi3(0x9D, 36, 100);
            midi3(0x94, 72, 100), midi3(0x95, 60, 100), midi3(0x95, 64, 100), midi3(0x9C, 67, 90), midi3(0x9C, 71, 90);
            snd_run(&S, x1, RATE / 2);
            midi3(0x9D, 36, 0), midi3(0x94, 72, 0), midi3(0x95, 60, 0), midi3(0x95, 64, 0), midi3(0x9C, 67, 0), midi3(0x9C, 71, 0);
        }
        b = 1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC;
        if (!m)
            a = b;
        else
            printf("  its cost: the band for 10 s, %.0f ms of CPU here with the mix, %.0f ms without (with the sanitizers)\n", b, a);
    }
}

/* 0.24.0: a whole mix that waits for its time: nothing before, all of it on its frame, a setting changed meanwhile kept,
 * a later one instead of an earlier one, at once with no time, none waiting in a copy; and no step in a held note */
static void test_mix_at(void)
{
    static float x[2 * RATE], ref[2 * RATE];
    static snd_t copy;
    const uint8_t m[3] = {0x9C, 57, 100};
    uint8_t v[SND_MIX_N];
    double a;
    float step[2] = {0.0f, 0.0f};
    for (int late = -1; late < 2; late++) {      /* (-1 as it is, to compare; 1: the mix changed 0.6 s in, not 0.5) */
        const int at = late > 0 ? RATE * 6 / 10 + 7 : RATE / 2;
        quiet_mix();
        midi3(0xCC, 16, 0);                      /* (Strings, held) */
        for (int p = 0; p < SND_MIX_N; p++)
            v[p] = (uint8_t)snd_mix_get(&S, p);
        v[SND_MIX_LEVEL + SND_JV] = 50;          /* (20 dB down) */
        snd_push(&S, 1000000000LL, 0, m, 3);
        if (late > 0)
            snd_mix_at(&S, v, 1000000000LL + 100000000LL);
        if (late >= 0) {
            snd_mix_at(&S, v, 1000000000LL + (int64_t)at * 1000000000LL / RATE + 1000LL);
            snd_mix_set(&S, SND_MIX_LEVEL + SND_FM, 77);
        }
        for (int i = 0; i < RATE; i += 480)
            snd_render(&S, x + 2 * i, 480, 1000000000LL + (int64_t)i * 1000000000LL / RATE);
        if (late < 0) {
            memcpy(ref, x, sizeof ref);
            continue;
        }
        CHECK(snd_mix_get(&S, SND_MIX_LEVEL + SND_JV) == 50 && snd_mix_get(&S, SND_MIX_LEVEL + SND_FM) == 77 && !S.mixwait,
              "a waiting mix: level %d, the one changed meanwhile %d", snd_mix_get(&S, SND_MIX_LEVEL + SND_JV),
              snd_mix_get(&S, SND_MIX_LEVEL + SND_FM));
        a = db(rms_at(x, at + RATE / 100, at + RATE * 11 / 100, -1), rms_at(ref, at + RATE / 100, at + RATE * 11 / 100, -1));
        CHECK(!memcmp(x, ref, (size_t)at * 2 * sizeof *x) && x[2 * at + 40] != ref[2 * at + 40] && fabs(a + 20.0) < 0.2,
              "a waiting mix: not on its frame, or %.1f dB after it", a);
    }
    for (int i = RATE * 6 / 10; i < RATE * 62 / 100; i++) {   /* the steps from frame to frame: no larger at the change */
        step[0] = fmaxf(step[0], fabsf(ref[2 * i] - ref[2 * i - 2]));
        step[1] = fmaxf(step[1], fabsf(x[2 * i] - x[2 * i - 2]));
    }
    CHECK(step[1] <= step[0], "a waiting mix: a step of %.4f (%.4f without it)", (double)step[1], (double)step[0]);
    printf("  a mix that waits: on its frame, no step, a change made meanwhile kept; a scene with the instruments' knobs\n");
    /* 0.25.0: a scene: the mix and the instruments' messages on one frame (what a chord played on it sounds like), a
     * scene without a mix leaves the mix, one that is too long is refused and leaves none waiting */
    {
        static const uint8_t sc[4][3] = {{0xCC, 13, 0}, {0xBC, SND_J_CUTOFF, 30}, {0xBA, SND_CC_KIT, 5}, {0xBD, 74, 99}};
        static uint8_t many[SND_SCENE_N + 1][3];
        const uint8_t on[3] = {0x9C, 60, 110};
        const int64_t at = 1000000000LL + 100000000LL;
        for (int by_hand = 0; by_hand < 2; by_hand++) {
            quiet_mix();
            for (int p = 0; p < SND_MIX_N; p++)
                v[p] = (uint8_t)snd_mix_get(&S, p);
            v[SND_MIX_LEVEL + SND_JV] = 60;
            if (by_hand) {
                snd_mix_at(&S, v, at);
                for (int i = 0; i < 4; i++)
                    snd_push(&S, at, 0, sc[i], i ? 3 : 2);
            } else {
                snd_scene_at(&S, 0, sc, 1, at);  /* (replaced) */
                CHECK(snd_scene_at(&S, v, sc, 4, at) == 1, "a scene of 4 messages refused");
            }
            snd_push(&S, at, 0, on, 3);
            for (int i = 0; i < RATE / 2; i += 480) {
                snd_render(&S, (by_hand ? ref : x) + 2 * i, 480, 1000000000LL + (int64_t)i * 1000000000LL / RATE);
                if (i < RATE / 10 - 480)
                    CHECK(S.jvp[12].prog != 13 && S.bcc[74] != 99, "a scene comes too soon");
            }
        }
        CHECK(!memcmp(x, ref, (size_t)RATE * sizeof *x), "a scene and the same sent by hand differ");
        CHECK(S.jvp[12].prog == 13 && S.scc[SND_CC_KIT] == 5 && S.bcc[74] == 99, "a scene's messages");
        snd_mix_set(&S, SND_MIX_MASTER, 44);
        snd_scene_at(&S, 0, sc, 4, at);
        snd_mix_set(&S, SND_MIX_MASTER, 45);
        snd_render(&S, x, 480, at);
        CHECK(!S.mixwait && snd_mix_get(&S, SND_MIX_MASTER) == 45, "a scene without a mix changed the mix");
        CHECK(snd_scene_at(&S, 0, sc, 4, at) == 1 && snd_scene_at(&S, 0, many, SND_SCENE_N + 1, at) == 0 && !S.mixwait,
              "a scene that is too long");
    }
    snd_mix_at(&S, v, 1LL << 60);
    snd_copy(&copy, &S);
    CHECK(S.mixwait == 1 && !copy.mixwait, "a mix waits in a copy");
    v[SND_MIX_MASTER] = 33;
    snd_mix_at(&S, v, 0);
    CHECK(!S.mixwait && snd_mix_get(&S, SND_MIX_MASTER) == 33, "a mix at once: %d", snd_mix_get(&S, SND_MIX_MASTER));
}

/* 0.21.0: the loudness meter against the EBU's test signals (Tech 3341: a 1 kHz tone at a level reads that level, the
 * gates leave the quiet parts out), at three rates; the limiter: nothing over the ceiling, between the samples either,
 * a quiet sound through it untouched and exactly its delay late */
static float tone_lufs(int rate, const float *dbfs, const int *secs, int n)
{
    static loud_meter_t m;
    float b[2 * 100];
    double ph = 0.0;
    int k = 0;
    loud_init(&m, rate);
    for (int s = 0; s < n; s++)
        for (int i = 0; i < secs[s] * rate; i++) {
            b[2 * k] = b[2 * k + 1] = powf(10.0f, dbfs[s] / 20.0f) * (float)sin(2.0 * 3.14159265358979 * ph);
            ph += 1000.0 / rate;
            if (++k == 100)
                loud_add(&m, b, k), k = 0;
        }
    return loud_lufs(&m);
}

/* the highest point between the samples, by a sinc of 64 taps eight times over (not the limiter's own filter) */
static float true_peak(const float *lr, int n)
{
    float pk = 0.0f;
    for (int c = 0; c < 2; c++)
        for (int i = 32; i + 32 < n; i++) {
            if (fabsf(lr[2 * i + c]) < 0.5f && fabsf(lr[2 * i + 2 + c]) < 0.5f)
                continue;
            for (int p = 0; p < 8; p++) {
                double y = 0.0;
                for (int k = -31; k <= 32; k++) {
                    const double x = 3.14159265358979 * (k - 0.125 * p), w = cos(x / 66.0);
                    y += lr[2 * (i + k) + c] * (fabs(x) < 1e-9 ? 1.0 : sin(x) / x * w * w);
                }
                pk = fmaxf(pk, (float)fabs(y));
            }
        }
    return pk;
}

static void test_loud(void)
{
    static const int RT[3] = {44100, 48000, 96000};
    static const float d1[1] = {-23.0f}, d3[3] = {-36.0f, -23.0f, -36.0f}, d5[5] = {-72.0f, -36.0f, -23.0f, -36.0f, -72.0f};
    static const int s1[1] = {20}, s3[3] = {10, 60, 10}, s5[5] = {10, 10, 60, 10, 10};
    static loud_lim_t l;
    static float x[2 * RATE], y[2 * RATE];
    uint32_t r = 1;
    int d, ok = 1;
    for (int k = 0; k < 3; k++) {
        const float a = tone_lufs(RT[k], d1, s1, 1), b = tone_lufs(RT[k], d3, s3, 3), c = tone_lufs(RT[k], d5, s5, 5);
        CHECK(fabsf(a + 23.0f) < 0.1f && fabsf(b + 23.0f) < 0.1f && fabsf(c + 23.0f) < 0.1f,
              "the meter at %d Hz: %.2f %.2f %.2f, not -23", RT[k], (double)a, (double)b, (double)c);
    }
    {
        static const float q[1] = {-80.0f};
        CHECK(tone_lufs(RATE, q, s1, 1) <= LOUD_NONE, "a tone under the gate has a loudness");
    }
    for (int i = 0; i < 2 * RATE; i++) {         /* (noise with bursts 14 dB over the ceiling) */
        r = r * 1664525u + 1013904223u;
        x[i] = ((float)(r >> 8) / 8388608.0f - 1.0f) * ((i / 9600) % 3 == 1 ? 1.0f : 0.1f);
    }
    loud_lim_init(&l, RATE, 14.0f);
    loud_lim_run(&l, x, y, RATE);
    {
        float pk = 0.0f;
        for (int i = 0; i < 2 * RATE; i++)
            pk = fmaxf(pk, fabsf(y[i]));
        CHECK(pk <= LOUD_CEIL && l.low < 0.25f, "the limiter: a peak of %.3f, at most %.1f dB down", (double)pk,
              20.0 * log10(l.low));
        CHECK(true_peak(y, RATE) < 1.0f, "the limiter: %.3f between the samples", (double)true_peak(y, RATE));
    }
    loud_lim_init(&l, RATE, 0.0f);
    d = loud_lim_delay(&l);
    for (int i = 0; i < 2 * RATE; i++)
        x[i] *= 0.4f;
    loud_lim_run(&l, x, y, RATE);
    for (int i = d; i < RATE; i++)
        ok &= y[2 * i] == x[2 * (i - d)] && y[2 * i + 1] == x[2 * (i - d) + 1];
    CHECK(ok, "the limiter changes a sound under the ceiling, or its delay isn't %d frames", d);
}

/* a WAV in memory for snd_export: can it go back to the start? */
typedef struct { uint8_t *b; size_t n, at, cap; int seek; } memfile_t;
static int mem_put(void *c, const uint8_t *b, size_t n)
{
    memfile_t *f = c;
    if (f->at + n > f->cap)
        return -1;
    memcpy(f->b + f->at, b, n);
    f->at += n;
    f->n = f->at > f->n ? f->at : f->n;
    return 0;
}
static int mem_rewind(void *c)
{
    memfile_t *f = c;
    f->at = f->seek ? 0 : f->at;
    return f->seek ? 0 : -1;
}
static float s24(const uint8_t *p) { return (float)((int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8) / 8388607.0f; }
static uint32_t u32le(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* 0.21.0: the file: as it is, the same bytes as the bars rendered by hand (`want`, frames of them); with a target, the
 * same length and time, at the target or as near as the limiter may go, and not clipped */
static void test_export_file(const snd_t *from, const snd_xev_t *xe, int n, uint32_t end, const uint8_t *want, uint32_t frames)
{
    static snd_t d;
    static loud_work_t w;
    const uint32_t max = end + SND_TAIL_S * RATE;
    float *keep = malloc(sizeof *keep * 2 * max), *back = malloc(sizeof *back * 2 * max);
    memfile_t f = {.cap = 44 + 6u * (size_t)(max + XP_BLOCK), .seek = 1};
    snd_export_t x = {.put = mem_put, .rewind = mem_rewind, .ctx = &f, .keep = keep, .work = &w};
    f.b = malloc(f.cap);
    for (int k = 0; k < 4; k++) {                /* as it is, to a file that can go back and one that can't; -14; -10 */
        const float target = k < 2 ? 0.0f : k == 2 ? -14.0f : -10.0f;
        int64_t r;
        snd_copy(&d, from);
        memset(&d.fx, 0, sizeof d.fx);
        f.n = f.at = 0;
        f.seek = k != 1;
        x.target = target;
        r = snd_export(&d, xe, n, end, &x);
        CHECK(r == (k == 1 ? (int64_t)max : (int64_t)frames) && f.n == 44 + 6u * (size_t)r && u32le(f.b + 40) == 6u * (uint32_t)r,
              "export %d: %lld frames, a file of %zu bytes, its header %u", k, (long long)r, f.n, u32le(f.b + 40));
        if (k < 2) {
            CHECK(!memcmp(f.b + 44, want, 6u * (size_t)frames), "export %d: not the bars as they were rendered", k);
            continue;
        }
        {
            static loud_meter_t m;
            float pk = 0.0f, l;
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (uint32_t i = 0; i < 2 * frames; i++) {
                const double a = s24(want + 3 * (size_t)i);
                back[i] = s24(f.b + 44 + 3 * (size_t)i);
                pk = fmaxf(pk, fabsf(back[i]));
                xy += a * back[i], xx += a * a, yy += (double)back[i] * back[i];
            }
            loud_init(&m, RATE);
            loud_add(&m, back, (int)frames);
            l = loud_lufs(&m);
            CHECK(fabsf(l - x.got) < 0.05f && fabsf(l - target) < 0.15f, "export to %.0f LUFS: %.2f (said %.2f)",
                  (double)target, (double)l, (double)x.got);
            CHECK(pk <= LOUD_CEIL + 1e-6f && true_peak(back, (int)frames) < 1.0f && x.lim <= LOUD_MAX_LIM + 0.5f,
                  "export to %.0f LUFS: a peak of %.3f, %.1f dB of limiting", (double)target, (double)pk, (double)x.lim);
            CHECK(xy / sqrt(xx * yy) > 0.97, "export to %.0f LUFS: not in time with the plain one (%.3f)", (double)target,
                  xy / sqrt(xx * yy));
            printf("  to %.0f LUFS: from %.1f to %.1f, the limiter %.1f dB at most\n", (double)target, (double)x.was,
                   (double)x.got, (double)x.lim);
        }
    }
    f.cap = 1000;                                /* (a full disk) */
    f.n = f.at = 0;
    snd_copy(&d, from);
    memset(&d.fx, 0, sizeof d.fx);
    CHECK(snd_export(&d, xe, n, end, &x) < 0, "the export doesn't say that the file couldn't be written");
    free(f.b);
    free(keep);
    free(back);
}

/* the WAV export (0.16.0): a style's bars from the engine's export, through a silent copy of the sounds, into WAV bytes */
static void test_export(void)
{
    static eng_xev_t ev[16384];
    static snd_xev_t xe[16384];
    static float lr[2 * 4096];
    static uint8_t w[6 * 4096];
    static snd_t D, D2;
    const unsigned ss = eng_export_state_size();
    void *st = malloc(ss);
    uint32_t ticks = 0, pos;
    int64_t per = 0;
    int n, at, bad = 0, ok;
    double sum = 0.0, sum2 = 0.0;
    float pk = 0.0f;
    uint8_t h[44];
    /* the bytes: the header, and samples at full scale, half, silence */
    {
        static const float v[6] = {1.0f, -1.0f, 0.5f, -0.5f, 0.0f, 2.0f};
        static const uint8_t want[18] = {0xFF, 0xFF, 0x7F, 0x01, 0x00, 0x80, 0x00, 0x00, 0x40, 0x00, 0x00, 0xC0,
                                         0, 0, 0, 0xFF, 0xFF, 0x7F};
        snd_wav24_header(h, 1000, 48000);
        snd_wav24(w, v, 3);
        CHECK(!memcmp(h, "RIFF", 4) && h[4] == (36 + 6000) % 256 && !memcmp(h + 8, "WAVEfmt ", 8) && h[22] == 2 &&
                  h[24] == 0x80 && h[25] == 0xBB && h[34] == 24 && !memcmp(h + 36, "data", 4) && h[40] == 6000 % 256 &&
                  h[41] == 6000 / 256,
              "the WAV header");
        CHECK(!memcmp(w, want, 18), "24-bit samples: %02x %02x %02x / %02x %02x %02x", w[0], w[1], w[2], w[3], w[4], w[5]);
    }
    play_mix = 0;
    play_style(GS_GFUNK, "gfunk-band", 0, -1, -1, 2);   /* (the engine set up and stopped, the kits as it left them) */
    eng_pump(vnow);
    n = eng_export_events(4, 1, st, ev, 16384, &ticks, &per);
    CHECK(n > 100 && ticks == 4u * GEN_BAR && per > 0, "the export's events: %d, %u ticks", n, ticks);
    for (int ch = 0; ch < 16; ch++) {            /* (the MIDI file counts ticks from each one before on its channel) */
        uint32_t last = 0;
        for (int i = 0; i < n; i++)
            if ((ev[i].m[0] & 15) == ch) {
                if (ev[i].tick < last)
                    bad++;
                last = ev[i].tick;
            }
    }
    CHECK(bad == 0, "the export: %d events before the one ahead of them on their channel", bad);
    for (int i = 0; i < n; i++) {
        const int64_t t = (int64_t)ev[i].tick * per + ev[i].ns;
        xe[i].frame = (uint32_t)(t * RATE / 1000000000LL);
        xe[i].seq = (uint32_t)i;
        xe[i].len = ev[i].n;
        memcpy(xe[i].m, ev[i].m, 3);
    }
    for (int i = 1; i < n; i++)                  /* (in time order; the engine's own order where they tie) */
        for (int j = i; j > 0 && xe[j].frame < xe[j - 1].frame; j--) {
            const snd_xev_t t = xe[j];
            xe[j] = xe[j - 1];
            xe[j - 1] = t;
        }
    snd_copy(&D, &S);
    memset(&D.fx, 0, sizeof D.fx);
    snd_copy(&D2, &S);
    memset(&D2.fx, 0, sizeof D2.fx);
    CHECK(snd_sounding(&D) == 0, "the copy isn't silent");
    {
        const uint32_t end = (uint32_t)((int64_t)ticks * per * RATE / 1000000000LL);
        int at2 = 0;
        uint32_t pos2 = 0;
        uint8_t *all = malloc(6u * (size_t)(end + RATE * 4u + 4096u));
        at = 0, pos = 0, ok = 1;
        while (pos < end || (snd_sounding(&D) && pos < end + RATE * 4u)) {
            static float lr2[2 * 4096];
            snd_run_list(&D, lr, 4096, xe, n, &at, &pos);
            snd_run_list(&D2, lr2, 4096, xe, n, &at2, &pos2);
            if (memcmp(lr, lr2, sizeof lr))
                ok = 0;
            snd_wav24(w, lr, 4096);
            memcpy(all + 6u * (size_t)(pos - 4096u), w, sizeof w);
            for (int i = 0; i < 2 * 4096; i++) {
                if (pos - 4096u + (uint32_t)(i / 2) < end)
                    sum += (double)lr[i] * lr[i], sum2 += 1.0;
                pk = fabsf(lr[i]) > pk ? fabsf(lr[i]) : pk;
            }
        }
        CHECK(at == n && ok, "the export: %d of %d events played, or two renders differ", at, n);
        CHECK(snd_sounding(&D) == 0 && pos < end + RATE * 4u, "the export: still sounding %.1f s after the bars", (pos - end) / (double)RATE);
        {
            const double rms = sqrt(sum / sum2);
            CHECK(pk <= 1.0f && fabs(db(rms, play_rms)) < 1.5, "the export's rms %.1f dB, played %.1f dB", 20 * log10(rms), 20 * log10(play_rms));
            printf("  the WAV export: 4 bars of gfunk-band, %d events, rms %.1f dB (played: %.1f dB), %.2f s of tail, the same twice\n",
                   n, 20 * log10(rms), 20 * log10(play_rms), (pos - end) / (double)RATE);
        }
        test_export_file(&S, xe, n, end, all, pos);
        free(all);
    }
    free(st);
}

static void mix_defaults(void)                   /* (0.16.0) the app's starting mix */
{
    for (int p = 0; p < SND_MIX_N; p++)
        snd_mix_set(&S, p, snd_mix_default(p));
}

/* 0.26.0: the styles' own sounds (patches.tsv): a style's own line on one built-in kit alone, four bars, no effects; its
 * loudness, and its peak. Without its sound: the kit's starting one. */
static double patch_loud(int style, int kitn, int own, float *peak, int *sounds)
{
    static float out[2 * RATE * 20];
    static loud_meter_t meter;
    const int frames_per = RATE * 4 / 1000;
    uint8_t cc[ENG_SOUND_MAX], val[ENG_SOUND_MAX];
    const int lead_bass = eng_inst_info(eng_style_inst(style, GP_BASS), II_OUT) == SND_LEAD;   /* (Dubstep, Grime, Drum and bass) */
    const int part = kitn == SND_KICK ? GP_KICK : kitn == SND_LEAD && !lead_bass ? GP_LEAD : GP_BASS;
    const int ch = 3, dev = kitn == SND_KICK ? DV_MBASE : kitn == SND_LEAD ? DV_MONOLOGUE : kitn == SND_BASS ? DV_MB33 : DV_HADES;
    int bpm, frames = 0, n;
    kit();
    snd_set_chan(&S, ch, kitn);
    vnow = 1000 * MS;
    notes = 0;
    eng_init(sink, 0);
    eng_set(F_STYLE, style, vnow);
    bpm = eng_style_tempo(1);
    eng_set(F_TEMPO, bpm, vnow);
    for (int p = 0; p < GEN_NPARTS; p++)
        eng_set(F_PART(p, PF_ON), p == part, vnow);
    eng_set(F_PART(part, PF_CHAN), ch, vnow);
    eng_set(F_PART(part, PF_DEV), dev, vnow);
    if (own) {
        n = eng_style_sound(style, kitn, cc, val);
        for (int k = 0; k < n; k++)
            eng_send_now((uint8_t)(0xB0 | ch), cc[k], val[k], vnow);
        eng_set(F_PART(part, PF_FLAIR), eng_style_flair(style, part), vnow);
    }
    eng_play(1, vnow);
    loud_init(&meter, RATE);
    *peak = 0.0f;
    while (frames + frames_per <= RATE * 20 && frames < (int)((int64_t)RATE * 4 * 4 * 60 / bpm)) {
        eng_pump(vnow);
        snd_render(&S, out, frames_per, vnow - 20 * MS);
        loud_add(&meter, out, frames_per);
        for (int i = 0; i < 2 * frames_per; i++)
            if (fabsf(out[i]) > *peak)
                *peak = fabsf(out[i]);
        frames += frames_per;
        vnow += 4 * MS;
    }
    eng_play(0, vnow);
    *sounds = notes;
    return loud_lufs(&meter);
}

/* the styles' own sounds: every style has one for each kit, every knob in range and none of the player's or the core's
 * own; the mix's effects and the Flair too; each sound plays, neither faint nor clipping, on a style that uses it; and
 * every kit's page fits a scene */
static void test_patches(void)
{
    static const int KITS[5] = {SND_LEAD, SND_HADES, SND_BASS, SND_KICK, SND_SAMPLER};
    static uint8_t seen[SND_NKIT][128];
    uint8_t cc[ENG_SOUND_MAX], val[ENG_SOUND_MAX];
    int most = 0, played = 0;
    double lo = 99.0, hi = -99.0;
    for (int k = 0; k < 5; k++) {
        const int n = eng_style_sound(0, KITS[k], cc, val);
        CHECK(n > 0 && n <= ENG_SOUND_MAX, "kit %d: %d knobs", KITS[k], n);
        most += n;
        for (int st = 0; st < GEN_NSTYLES; st++) {
            CHECK(eng_style_sound(st, KITS[k], cc, val) == n, "style %d kit %d: another number of knobs", st, KITS[k]);
            for (int i = 0; i < n; i++)
                CHECK(cc[i] < 120 && val[i] < 128 && cc[i] != 7 && cc[i] != 117 && !(KITS[k] == SND_LEAD && (cc[i] == SND_L_CUTOFF || cc[i] == SND_L_MOD)) &&
                      !(KITS[k] == SND_HADES && cc[i] == 1), "style %d kit %d: controller %d is %d", st, KITS[k], cc[i], val[i]);
            if (KITS[k] == SND_SAMPLER)
                CHECK(val[0] < SNDK_NKITS && val[1] < SNDK_NBREAKS, "style %d: kit %d, break %d", st, val[0], val[1]);
        }
    }
    CHECK(most + 40 < SND_SCENE_N, "a scene: %d knobs", most);
    CHECK(!eng_style_sound(-1, SND_LEAD, cc, val) && !eng_style_sound(GEN_NSTYLES, SND_LEAD, cc, val) &&
          !eng_style_sound(0, SND_FM, cc, val) && !eng_style_sound(0, SND_MIDI, cc, val), "no sound where there is none");
    for (int st = 0; st < GEN_NSTYLES; st++) {
        const int n = eng_style_fx(st, cc, val);
        CHECK(n == 5 && val[2] < SND_DT_N, "style %d: %d effects, echo time %d", st, n, val[2]);
        for (int p = 0; p < GEN_NPARTS; p++)
            CHECK(p == GP_RAND ? eng_style_flair(st, p) == -1 : eng_style_flair(st, p) >= 0 && eng_style_flair(st, p) < 128,
                  "style %d part %d: Flair %d", st, p, eng_style_flair(st, p));
    }
    for (int k = 0; k < 4; k++)
        for (int st = 0; st < GEN_NSTYLES; st++) {
            float peak;
            int sounds;
            double l;
            uint8_t *was = &seen[KITS[k]][PATCH_STYLE[st][k]];   /* (PS_LEAD, PS_HADES, PS_BASS, PS_KICK) */
            if (*was)
                continue;
            *was = 1;
            l = patch_loud(st, KITS[k], 1, &peak, &sounds);
            if (!sounds)
                continue;
            played++;
            CHECK(l > -40.0 && l < -8.0 && peak > 0.05f && peak < 0.95f, "style %d kit %d: %.1f LUFS, peak %.2f", st, KITS[k], l, peak);
            if (l < lo) lo = l;
            if (l > hi) hi = l;
        }
    CHECK(played >= 90, "%d sounds played", played);
    printf("  %d of the styles' sounds: %.1f to %.1f LUFS alone; %d knobs a style\n", played, lo, hi, most);
}

/* `snd_test trims`: each sound's loudness over the styles that use it, and the trim that brings it to its kit's starting
 * sound (for patches.tsv) */
static void patch_trims(void)
{
    static const struct { int kit, col, count; const char *name; } K[] = {
        {SND_LEAD, PS_LEAD, sizeof PATCH_LEAD / sizeof PATCH_LEAD[0], "lead"},
        {SND_HADES, PS_HADES, sizeof PATCH_HADES / sizeof PATCH_HADES[0], "hades"},
        {SND_BASS, PS_BASS, sizeof PATCH_BASS / sizeof PATCH_BASS[0], "bass"},
        {SND_KICK, PS_KICK, sizeof PATCH_KICK / sizeof PATCH_KICK[0], "kick"}};
    for (unsigned k = 0; k < sizeof K / sizeof K[0]; k++)
        for (int q = 0; q < K[k].count; q++) {
            double d = 0.0;
            float hi = 0.0f;
            int c = 0, now = 64;
            for (int st = 0; st < GEN_NSTYLES; st++) {
                float pa, pb;
                int na, nb;
                double a, b;
                uint8_t cc[ENG_SOUND_MAX], val[ENG_SOUND_MAX];
                if (PATCH_STYLE[st][K[k].col] != q)
                    continue;
                a = patch_loud(st, K[k].kit, 1, &pa, &na);
                b = patch_loud(st, K[k].kit, 0, &pb, &nb);
                for (int i = eng_style_sound(st, K[k].kit, cc, val) - 1; i >= 0; i--)
                    if (cc[i] == SND_TRIM)
                        now = val[i];
                if (a < -70.0 || b < -70.0)
                    continue;
                d += b - a, c++;
                if (pa > hi)
                    hi = pa;
            }
            d = c ? d / c - (K[k].kit == SND_LEAD ? 2.0 : 0.0) : 0.0;   /* (the starting lead is a loud, bright one) */
            if (hi > 0.0f && d > 20.0 * log10(0.6 / hi))                 /* (a short pluck stays under a peak of 0.6) */
                d = 20.0 * log10(0.6 / hi);
            printf("trim %s %d %d now %d: %+.1f dB over %d styles, peak %.2f\n", K[k].name, q,
                   (int)lrint(now + d * (32.0 / 6.0206)), now, d, c, hi);
        }
}

/* 0.31.0: a style's band as the app plays it (each part on the style's instrument with its program and sound, the starting
 * mix, the style's room and echo): the loudness of the parts in `parts`, LUFS; lev: with the lead's level */
static double band_loud(int style, unsigned parts, int seed, int bars, int lev)
{
    static float out[2 * RATE / 250];
    static loud_meter_t meter;
    const int frames_per = RATE * 4 / 1000;
    uint8_t cc[ENG_TANZ_MAX > ENG_SOUND_MAX ? ENG_TANZ_MAX : ENG_SOUND_MAX], val[sizeof cc];
    int lo, hi, bpm, n;
    kit();
    for (int c = 0; c < 16; c++)
        snd_set_chan(&S, c, 0);
    for (int i = 0; i < eng_inst_count(); i++)
        if (eng_inst_info(i, II_OUT) != SND_MIDI)
            snd_set_chan(&S, eng_inst_info(i, II_CHAN) - 1, eng_inst_info(i, II_OUT));
    mix_defaults();
    vnow = 1000 * MS;
    eng_init(sink, 0);
    eng_set(F_STYLE, style, vnow);
    eng_set(F_SEED, seed, vnow);
    gen_style_bpm(style, &lo, &hi);
    bpm = (lo + hi) / 2;
    eng_set(F_TEMPO, bpm, vnow);
    snd_set_tempo(&S, bpm * 10);
    n = eng_style_fx(style, cc, val);
    for (int k = 0; k < n; k++)
        snd_mix_set(&S, cc[k], val[k]);
    for (int p = 0; p < GEN_NPARTS; p++) {
        const int i = eng_style_inst(style, p), ch = eng_inst_info(i, II_CHAN) - 1, kitn = eng_inst_info(i, II_OUT);
        const int prog = eng_style_prog(style, p, kitn);
        eng_set(F_PART(p, PF_ON), (int)(parts >> p & 1u), vnow);
        eng_set(F_PART(p, PF_CHAN), ch, vnow);
        eng_set(F_PART(p, PF_DEV), eng_inst_info(i, II_DEV), vnow);
        if (eng_style_flair(style, p) >= 0)
            eng_set(F_PART(p, PF_FLAIR), eng_style_flair(style, p), vnow);
        if (!(parts >> p & 1u))
            continue;
        if ((kitn == SND_FM || kitn == SND_JV) && prog >= 0)
            eng_send_now((uint8_t)(0xC0 | ch), (uint8_t)prog, 0, vnow);
        if (p == GP_DRUMS) {
            for (int l = 0; l < GEN_NLANES; l++)
                eng_set(F_LANE0 + l, eng_inst_lane(i, l), vnow);
            if (kitn == SND_DRUMS) {
                eng_set(F_BELL, eng_bell_melodic(BELL_STYLE), vnow);
                n = eng_tanz_sound(0, eng_bell_melodic(BELL_STYLE), cc, val);
                for (int k = 0; k < n; k++)
                    eng_send_now((uint8_t)(0xB0 | ch), cc[k], val[k], vnow);
            }
        }
        n = eng_style_inst_sound(style, i, lev && p == GP_LEAD, cc, val);
        for (int k = 0; k < n; k++)
            eng_send_now((uint8_t)(0xB0 | ch), cc[k], val[k], vnow);
    }
    eng_play(1, vnow);
    loud_init(&meter, RATE);
    for (int fr = (int)((int64_t)RATE * bars * 4 * 60 / bpm); fr >= frames_per; fr -= frames_per) {
        eng_pump(vnow);
        snd_render(&S, out, frames_per, vnow - 20 * MS);
        loud_add(&meter, out, frames_per);
        vnow += 4 * MS;
    }
    return loud_lufs(&meter);
}
#define BAND_REST (1u << GP_DRUMS | 1u << GP_CHORD | 1u << GP_BASS | 1u << GP_KICK)
static double lead_over(int style, int bars, int lev)   /* the lead against the rest of the band, dB (two seeds) */
{
    double d = 0.0;
    int c = 0;
    for (int k = 0; k < 2; k++) {
        const double a = band_loud(style, 1u << GP_LEAD, k ? 32 : 7, bars, lev), b = band_loud(style, BAND_REST, k ? 32 : 7, bars, 0);
        if (a > -70.0 && b > -70.0)
            d += a - b, c++;
    }
    return c ? d / c : -99.0;
}
/* `snd_test leads`: the lead's level in each style (patches.tsv, leadlev): 8 dB under the rest of the band, with a third
 * of what sets the style apart from the usual 3 dB under; down only */
static void lead_levels(void)
{
    for (int st = 0; st < GEN_NSTYLES; st++) {
        const double at8 = lead_over(st, 8, 0), was = at8 > -90.0 ? at8 : lead_over(st, 16, 0);   /* (Grime's: bars 9 to 16) */
        const double want = -8.0 + 0.3 * (was + 3.0), d = was < -90.0 ? 0.0 : fmin(0.0, want - was);
        printf("lead %d %.1f (%s: %.1f, then %.1f dB)\n", st, 0.5 * floor(2.0 * d + 0.5), gen_style_name(st), was, was + d);
        fflush(stdout);
    }
}
static void test_lead_level(void)
{
    static const int ST[] = {GS_PFUNK, GS_JAZZFUNK, GS_WUTANG, GS_DUB};   /* (the built-in lead twice, the FM twice) */
    uint8_t cc[ENG_SOUND_MAX], val[ENG_SOUND_MAX];
    for (unsigned k = 0; k < sizeof ST / sizeof ST[0]; k++) {
        const double d = lead_over(ST[k], 4, 1);
        CHECK(d < -5.0 && d > -12.0, "%s: the lead is %.1f dB over the rest of the band", gen_style_name(ST[k]), d);
    }
    for (int st = 0; st < GEN_NSTYLES; st++)     /* every other instrument is at its sound's own level, the FM's and JV's 64 */
        for (int i = 0; i < eng_inst_count(); i++) {
            uint8_t c2[ENG_SOUND_MAX], v2[ENG_SOUND_MAX];
            const int kitn = eng_inst_info(i, II_OUT), n = eng_style_inst_sound(st, i, 0, cc, val), m = eng_style_sound(st, kitn, c2, v2);
            CHECK(n == (kitn == SND_FM || kitn == SND_JV ? 1 : m) && (n != 1 || (cc[0] == SND_TRIM && val[0] == 64)) &&
                      (n < 2 || (!memcmp(cc, c2, (size_t)n) && !memcmp(val, v2, (size_t)n))), "style %d instrument %d: %d knobs", st, i, n);
            CHECK(eng_style_inst_sound(st, i, 1, cc, val) == n && eng_style_inst_sound(-1, i, 1, cc, val) == 0, "style %d instrument %d, lead", st, i);
        }
}

/* 0.28.0, Screen recording: the app's clock thread, its audio stream and MIDI out, simulated: a note every 125 ms, each
 * for a built-in sound and for MIDI out at once, made 30 ms ahead as the engine does; the stream closed and opened again
 * on the other path (rec: the long one) while it plays, the clock thread standing still meanwhile (as in gen1_audio.c). */
#define SIM_NEV 48
typedef struct { int64_t on, moff, mon; int heard_n; int64_t heard; } sim_note_t;
typedef struct { int64_t t; int note, on; } sim_mid_t;
static struct {
    sim_note_t v[SIM_NEV];
    sim_mid_t m[4 * SIM_NEV];
    int nm, strays, most;
    int64_t lag_end;
} sim;
static void sim_run(int kitn, int ch, int note, const int64_t flip[2], int64_t path_on, int64_t path_off, int ext)
{
    static float out[2 * 4096];
    const int64_t t00 = 1000 * MS, end = t00 + (int64_t)SIM_NEV * 125 * MS + 700 * MS;
    int64_t now, pump = t00, first = t00 + 5 * MS, lag = 0, last = 0, quiet = 0, a_lag = 0;
    int made = 0, rec = 0, fresh = 1, flips = 0;
    int64_t written = 0;
    kit();
    snd_set_chan(&S, ch, kitn);
    memset(&sim, 0, sizeof sim);
    for (now = t00; now < end; now += MS / 4) {
        const int n = rec ? 960 : 96;            /* (a block of the mixer's, 20 ms, or of the low-latency path's) */
        const int64_t path = rec ? path_on : path_off;
        /* the stream: closed at a flip, open again 60 ms later, its first block 15 ms after that */
        if (flips < 2 && now >= t00 + flip[flips]) {
            flips++;
            rec = !rec;
            first = now + 75 * MS, pump = now + 60 * MS;
            written = 0, lag = 0, fresh = 1, a_lag = 0;
            continue;
        }
        if (now >= pump) {                       /* the clock thread: the engine's messages, on its grid */
            pump = now + 4 * MS;
            while (made < SIM_NEV && t00 + 100 * MS + made * 125 * MS <= now + ENG_LOOKAHEAD_NS) {
                const int64_t when = t00 + 100 * MS + made * 125 * MS, off = when + 60 * MS;
                const uint8_t on[3] = {(uint8_t)(0x90 | ch), (uint8_t)note, 100}, of[3] = {(uint8_t)(0x80 | ch), (uint8_t)note, 0};
                int64_t t;
                sim.v[made].on = when;
                snd_push(&S, when, align_push(when, now, 0), on, 3);
                t = align_out(&last, when, now, 0, rec && !ext ? a_lag : 0, 1);
                sim.v[made].mon = t;
                if (t != ALIGN_DROP)
                    sim.m[sim.nm++] = (sim_mid_t){t > now ? t : now, note, 1};
                snd_push(&S, off, align_push(off, now, 0), of, 3);   /* (made with it: in order all the same) */
                t = align_out(&last, off, now, 0, rec && !ext ? a_lag : 0, 0);
                sim.m[sim.nm++] = (sim_mid_t){t > now ? t : now, note, 0};
                made++;
            }
        }
        while (first + written * 1000000000LL / RATE <= now) {   /* the audio thread */
            const int64_t cb = first + written * 1000000000LL / RATE, real = cb + path;
            /* (before the stream's first timestamp, a quarter of a second in, only its buffer is known) */
            const int64_t heard = written >= RATE / 4 ? real : cb + (rec ? path / 3 : path);
            lag = align_lag(lag, heard, cb, (int64_t)n * 1000000000LL / RATE);
            if (fresh)
                fresh = 0, snd_resume(&S, heard - lag + ALIGN_RESUME_NS);
            const int64_t was = lag;
            lag = align_more(lag, snd_render(&S, out, n, heard - lag));
            a_lag = lag;
            if (S.npend > sim.most)
                sim.most = S.npend;
            for (int i = 0; i < n; i++) {
                if (fabsf(out[2 * i]) > 1e-3f) {
                    if (quiet > RATE / 50) {     /* (sound after 20 ms of none: a note begins; whose?) */
                        const int64_t at = real + i * 1000000000LL / RATE, on = heard - was + i * 1000000000LL / RATE;
                        const int k = (int)((on - (t00 + 100 * MS) + 62 * MS) / (125 * MS));
                        if (k >= 0 && k < SIM_NEV)
                            sim.v[k].heard_n++, sim.v[k].heard = at;
                        else
                            sim.strays++;
                    }
                    quiet = 0;
                } else
                    quiet++;
            }
            written += n;
        }
    }
    sim.lag_end = lag;
}
static void test_align(void)
{
    static const int64_t PATH[5] = {40 * MS, 90 * MS, 160 * MS, 300 * MS, 390 * MS};
    int64_t lags[5];
    int gone = 0, most = 0;
    for (int p = 0; p < 5; p++) {
        /* on 1.6 s in (between two notes), off at 4 s: after each opening has settled, every note once, on the phone and at
         * MIDI out at the same moment while it is on */
        const int64_t flip[2] = {1700 * MS, 4075 * MS};
        int64_t off_lag = -1, on_lag = -1;
        sim_run(SND_DRUMS, 9, 46, flip, PATH[p], 8 * MS, 0);
        for (int k = 0; k < SIM_NEV; k++) {
            const sim_note_t *v = &sim.v[k];
            const int64_t t = v->on - 1000 * MS;
            CHECK(v->heard_n <= 1, "path %d ms, note %d heard %d times", (int)(PATH[p] / MS), k, v->heard_n);
            gone += v->heard_n == 0;
            if (t < flip[0] - 200 * MS || t > flip[1] + 500 * MS) {   /* off: on its stamp, MIDI out untouched */
                CHECK(v->heard_n == 1 && llabs(v->heard - v->on) < MS && v->mon == v->on, "path %d ms, off, note %d: heard %+.2f ms, "
                      "MIDI %+.2f ms", (int)(PATH[p] / MS), k, (double)(v->heard - v->on) / MS, (double)(v->mon - v->on) / MS);
                off_lag = v->mon - v->on;
            } else if (t > flip[0] + 500 * MS && t < flip[1] - 450 * MS) {
                CHECK(v->heard_n == 1 && llabs(v->heard - v->mon) < MS, "path %d ms, on, note %d: heard %+.2f ms, MIDI %+.2f ms",
                      (int)(PATH[p] / MS), k, (double)(v->heard - v->on) / MS, (double)(v->mon - v->on) / MS);
                CHECK(on_lag < 0 || v->mon - v->on == on_lag, "path %d ms: the delay moves", (int)(PATH[p] / MS));
                on_lag = v->mon - v->on;
            }
        }
        CHECK(off_lag == 0 && on_lag >= 0 && on_lag <= PATH[p] + 25 * MS && !sim.strays, "path %d ms: delay %d ms, %d strays", (int)(PATH[p] / MS),
              (int)(on_lag / MS), sim.strays);
        lags[p] = on_lag / MS;
        most = sim.most > most ? sim.most : most;
        /* following the MPC: MIDI out is never held back */
        sim_run(SND_DRUMS, 9, 46, flip, PATH[p], 8 * MS, 1);
        for (int k = 0; k < SIM_NEV; k++)
            CHECK(sim.v[k].mon == sim.v[k].on, "following: MIDI out %+.2f ms", (double)(sim.v[k].mon - sim.v[k].on) / MS);
    }
    CHECK(gone < 5 * 12, "%d notes left out around ten switches", gone);
    /* switched at every point of a note: nothing left hanging, on the phone or at MIDI out, nor struck twice there */
    for (int k = 0; k < 125; k += 4) {
        const int64_t flip[2] = {(1000 + k) * MS, (3000 + 2 * k) * MS};
        int on = 0;
        sim_run(SND_LEAD, 4, 60, flip, 120 * MS, 8 * MS, 0);
        CHECK(!S.lead.gate && !S.lead.nheld, "switched %d ms into a beat: the lead's note hangs", k);
        for (int i = 1; i < sim.nm; i++)
            CHECK(sim.m[i].t >= sim.m[i - 1].t, "MIDI out goes back in time");
        for (int i = 0; i < sim.nm; i++) {
            CHECK(!sim.m[i].on || !on, "MIDI out: a note struck twice");
            on = sim.m[i].on;
        }
        CHECK(!on, "MIDI out: a note hangs");
    }
    /* a part switched off while its note is still held back: the off keeps its place behind the note-on (marked now, as
     * before 0.28.0, it went first and the note stayed) */
    for (int as = 1; as < 3; as++) {
        const int64_t t = 9000 * MS;
        const uint8_t on[3] = {0x94, 60, 100}, off[3] = {0x84, 60, 0};
        kit();
        snd_push(&S, t, 0, on, 3);
        snd_render(&S, buf, 480, t - 100 * MS);  /* (100 ms of delay: not yet) */
        CHECK(align_push(t + 20 * MS, t + 20 * MS, 0) == 2 && align_push(t, t, 1) == 1 && align_push(t + 1, t, 0) == 0, "align_push");
        snd_push(&S, t + 20 * MS, as, off, 3);
        for (int b = 1; b < 20; b++)
            snd_render(&S, buf, 480, t - 100 * MS + b * 10 * MS);
        CHECK(S.lead.gate == (as == 1), "a note-off marked %d: gate %d", as, S.lead.gate);
    }
    /* a key and a slider: at once, whatever the delay; a controller timed for a bar line waits with the notes */
    {
        int64_t last = 5000 * MS;
        CHECK(align_out(&last, 1000 * MS, 1000 * MS, 1, 150 * MS, 1) == 1000 * MS && last == 5000 * MS, "a key at MIDI out waits");
        CHECK(align_out(&last, 9000 * MS, 1000 * MS, 1, 150 * MS, 0) == 9150 * MS && last == 5000 * MS, "a timed controller");
    }
    printf("  the delay on paths of 40, 90, 160, 300, 390 ms: %d, %d, %d, %d, %d ms; the same at MIDI out, to 1 ms\n", (int)lags[0],
           (int)lags[1], (int)lags[2], (int)lags[3], (int)lags[4]);
}
/* the longest delay (400 ms) under every style with the whole band on built-in sounds: the queue and the messages waiting for
 * their frame hold it, and it sounds the same as with none */
static void test_align_full(void)
{
    static float a[2 * RATE / 100];
    int most = 0, queued = 0;
    for (int st = 0; st < GEN_NSTYLES; st++) {
        uint32_t ha = 0, hb = 0;
        for (int pass = 0; pass < 2; pass++) {
            const int64_t back = pass ? 410 * MS : 20 * MS;
            uint32_t h = 2166136261u;
            kit();
            vnow = 1000 * MS;
            for (int i = 0; i < eng_inst_count(); i++)
                if (eng_inst_info(i, II_OUT) != SND_MIDI)
                    snd_set_chan(&S, eng_inst_info(i, II_CHAN) - 1, eng_inst_info(i, II_OUT));
            eng_init(sink, 0);
            eng_set(F_STYLE, st, vnow);
            eng_set(F_TEMPO, 180, vnow);
            for (int p = 0; p < GEN_NPARTS; p++) {
                const int i = eng_style_inst(st, p);
                eng_set(F_PART(p, PF_CHAN), eng_inst_info(i, II_CHAN) - 1, vnow);
                eng_set(F_PART(p, PF_DEV), eng_inst_info(i, II_DEV), vnow);
                eng_set(F_PART(p, PF_ON), 1, vnow);
                eng_set(F_PART(p, PF_FLAIR), 127, vnow);
                eng_set(F_PART(p, PF_DENS), 100, vnow);
            }
            eng_play(1, vnow);
            for (int k = 0; k < 270 + (pass ? 39 : 0); k++) {   /* (10 ms at a time; the second pass 390 ms behind) */
                eng_pump(vnow);
                queued = (int)(S.qw - S.qr) > queued ? (int)(S.qw - S.qr) : queued;
                snd_render(&S, a, RATE / 100, vnow - back);
                if (pass && S.npend > most)
                    most = S.npend;
                if (k >= (pass ? 39 : 0) + 3)
                    for (int i = 0; i < 2 * RATE / 100; i++) {
                        uint32_t u;
                        memcpy(&u, &a[i], 4);
                        h = (h ^ (a[i] == 0.0f ? 0u : u)) * 16777619u;
                    }
                vnow += 10 * MS;
            }
            eng_play(0, vnow);
            CHECK(!S.dropped, "style %d: %u messages dropped", st, S.dropped);
            *(pass ? &hb : &ha) = h;
        }
        CHECK(ha == hb, "style %d sounds otherwise 400 ms late", st);
    }
    CHECK(most < SND_PN && queued < (int)SND_QN, "waiting: %d of %d, queued %d of %d", most, SND_PN, queued, (int)SND_QN);
    printf("  400 ms of delay, 92 styles, the whole band at 180 BPM, Flair full: %d of %d waiting at most, the same sound\n", most, SND_PN);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 2 && !strcmp(argv[1], "wav") ? argv[2] : 0;
    load_assets();
    if (fails) {                                 /* (no demos without the kits' sounds: they would come out silent) */
        printf("snd_test: the app's sound files were not found: run it from android/host-test\n");
        return 1;
    }
    if (argc > 1 && !strcmp(argv[1], "trims"))
        return patch_trims(), 0;
    if (argc > 1 && !strcmp(argv[1], "leads"))
        return lead_levels(), 0;
    if (dir)
        voices_wav(dir), fm_programs_wav(dir), jv_programs_wav(dir);
    printf("snd: the drum voices\n");
    test_voices();
    test_tune();
    test_decay();
    test_same();
    test_queue();
    test_routing();
    test_choke_off();
    printf("snd: a longer audio path (Screen recording)\n");
    test_align();
    test_align_full();
    printf("snd: the sampler\n");
    test_sampler();
    test_wav();
    test_break_fit();
    printf("snd: the bass and the kick\n");
    test_bass();
    test_kick();
    printf("snd: the lead\n");
    test_lead();
    printf("snd: the FM\n");
    test_fm();
    printf("snd: the JV\n");
    test_jv();
    test_orch();
    test_jv_leads();
    test_lead_programs();
    test_trims();
    printf("snd: the Hades-style bass\n");
    test_hades();
    test_hades_detune();
    test_hades_clean();
    printf("snd: the styles' own sounds\n");
    test_patches();
    test_lead_level();
    printf("snd: the mix\n");
    test_mix();
    test_mix_at();
    printf("snd: the engine into the kit (0.16.0: through the starting mix)\n");
    play_mix = mix_defaults;
    play_style(GS_808, "808", dir, -1, -1, 0);
    play_style(GS_BOOMBAP, "boombap", dir, -1, -1, 0);
    play_style(GS_ELECTRO, "electro", dir, -1, -1, 0);
    play_style(GS_DILLA, "dilla", dir, -1, -1, 0);
    play_style(GS_MIAMIBELL, "miamibell", dir, -1, -1, 0);
    play_style(GS_NEP_MIN, "neptunes", dir, -1, -1, 0);
    play_style(GS_NEP_SYNTH, "synthfunk", dir, -1, -1, 0);
    play_style(GS_DUB, "dub", dir, -1, -1, 0);
    printf("snd: the engine into the drums, bass and kick\n");
    play_style(GS_ACIDTECH, "acid", dir, -1, -1, 1);
    play_style(GS_ELECTRO, "electro-band", dir, -1, -1, 1);
    play_style(GS_GFUNK, "gfunk-band", dir, -1, -1, 2);
    play_style(GS_NEP_SYNTH, "synthfunk-band", dir, -1, -1, 2);
    play_style(GS_MPLS, "mpls-band", dir, -1, -1, 2);
    printf("snd: the engine into the FM (the arp, the chords; the style's program)\n");
    play_style(GS_GFUNK, "gfunk-fm", dir, -1, -1, 3);         /* (GFunk Bell) */
    play_style(GS_DETROIT, "detroit-fm", dir, -1, -1, 3);     /* (Detrt Bell) */
    play_style(GS_NJS, "njs-fm", dir, -1, -1, 4);             /* (NJS EP) */
    play_style(GS_ELECTRO, "electro-fm", dir, -1, -1, 4);     /* (ElectroStb) */
    printf("snd: the engine into the JV (chords and Marble on its two parts; the style's programs)\n");
    play_style(GS_DILLA, "dilla-jv", dir, -1, -1, 5);         /* (Jazz Rhodes, Grungy Wurly) */
    play_style(GS_GFUNK, "gfunk-jv", dir, -1, -1, 5);         /* (Jazz Rhodes, Space Tron) */
    play_style(GS_BOMB, "bomb-jv", dir, -1, -1, 5);           /* (OrchestraHit, MKS-80 Brass) */
    play_style(GS_NPG, "npg-jv", dir, -1, -1, 5);             /* (B3 Sermon, Jazz Rhodes) */
    play_style(GS_DETROIT, "detroit-jv", dir, -1, -1, 5);     /* (Space Tron, House Chord) */
    printf("snd: the engine into the Hades-style bass\n");
    play_style(GS_GFUNK, "gfunk-hades", dir, -1, -1, 6);
    play_style(GS_DILLA, "dilla-hades", dir, -1, -1, 6);
    play_style(GS_HALFTIME, "halftime-hades", dir, -1, -1, 6);
    printf("snd: the engine into the sampler (the ST-224's part, chops)\n");
    play_style(GS_BOOMBAP, "boombap-dusty", dir, 0, 3, 0);     /* (Dusty, SOUL POCKET) */
    play_style(GS_DILLA, "dilla-vintage", dir, 2, 0, 0);       /* (Vintage, DOJO DUST) */
    play_style(GS_ELECTRO, "electro-electro", dir, 3, -1, 0);  /* (Electro, no chops) */
    play_style(GS_BIGBEAT, "bigbeat-heavy", dir, 5, 10, 0);    /* (Heavy, FAST HANDS) */
    play_style(GS_BOOMBAP, "boombap-dustyroom", dir, 6, 3, 0); /* (0.15.0: the expansion's Dusty Room, Velvet Cut, */
    play_style(GS_DILLA, "dilla-velvet", dir, 7, -1, 0);       /*  Break Pit) */
    play_style(GS_PFUNK, "pfunk-breakpit", dir, 8, 1, 0);
    printf("snd: the WAV export\n");
    test_loud();
    test_export();
    if (fails) {
        printf("snd_test: %d failed\n", fails);
        return 1;
    }
    printf("snd_test: all passed\n");
    return 0;
}
