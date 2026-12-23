/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The tempo and the first hit of a drum loop from its sound: see beat.h. */
#include "beat.h"
#include <math.h>
#include <string.h>

enum { LOWS, MIDS, HIGHS };
#define TAU 6.28318530718f

/* What a tempo's score is made of, and how much each part counts. Fitted (a softmax over the tempos) to 278 loops of
 * known tempo, each three ways (as it is; with a third of a second before it and some after; with more, running into the
 * next bar): the twelve built-in breaks, ten breaks from records and sixty Amens (not in the repository), and two kits of
 * every style of GEN-1. Four in five taken to fit, the fifth to check: all the records' breaks right, 99% of the styles,
 * 87% of the Amens (the rest are stretched ones, whose tempo is a matter of opinion). */
#define W_16THS 0.60f                            /* the hits on its sixteenths, */
#define W_8THS 1.00f                             /* on its eighths */
#define W_SNARE 0.26f                            /* the snares on 2 and 4 rather than on 1 and 3 */
#define W_ALIKE 0.65f                            /* one bar like the next */
#define ALIKE_NONE 0.63f                         /* (and what counts for it with too little sound to tell) */
#define W_LEN 0.17f                              /* the sound from the first hit 1, 2, 4 or 8 bars long */
#define W_LEAN 0.39f                             /* taken off by the octave from LEAN_BPM, squared */
#define LEAN_BPM 112.0f
#define FAST_BPM 150.0f                          /* a tempo above this must beat its half by so much: a slow break of */
#define FAST_BY 0.36f                            /* eighths and a fast one of beats sound the same (below it, the slow one,
                                                  * as the length alone would have it) */
#define EITHER_BY 0.10f                          /* closer than this, and the other one is given too (alt10) */
#define BEAT_LO 65.0f
#define BEAT_HI 184.0f

/* The rises of the three bands, BEAT_HZ a second: each band's level (its root, so quiet hits count too) held and let
 * fall over 60 ms, and how much it goes up in each step. Returns the steps. */
static int rises(beat_work_t *w, const int16_t *pcm, uint32_t frames, uint32_t rate)
{
    const float r = 1.0f / (float)rate, fall = expf(-1.0f / (0.06f * BEAT_HZ));
    const float a1 = 1.0f - expf(-TAU * 130.0f * r), a2 = 1.0f - expf(-TAU * 400.0f * r);
    const float a3 = 1.0f - expf(-TAU * 3000.0f * r), a4 = 1.0f - expf(-TAU * 5000.0f * r);
    float z[7] = {0}, held[3] = {0}, was[3] = {0};
    uint32_t at = 0;
    int n = 0;
    while (n < BEAT_N) {
        const uint32_t to = (uint32_t)((uint64_t)(n + 1) * rate / BEAT_HZ);
        float sq[3] = {0};
        if (to > frames)
            break;
        for (uint32_t i = at; i < to; i++) {
            const float x = (float)pcm[i] * (1.0f / 32768.0f);
            float h;
            z[0] += a1 * (x - z[0]);             /* lows: under 130 Hz */
            z[1] += a1 * (z[0] - z[1]);
            z[2] += a2 * (x - z[2]);             /* mids: 400 Hz to 3 kHz */
            z[3] += a3 * (x - z[2] - z[3]);
            z[4] += a4 * (x - z[4]);             /* highs: over 5 kHz */
            z[5] += a4 * (x - z[4] - z[5]);
            h = x - z[4] - z[5];
            sq[LOWS] += z[1] * z[1];
            sq[MIDS] += z[3] * z[3];
            sq[HIGHS] += h * h;
        }
        for (int b = 0; b < 3; b++) {
            const float l = sqrtf(sqrtf(sq[b] / (float)(to - at)));
            held[b] = fmaxf(l, held[b] * fall);
            w->e[b][n] = fmaxf(0.0f, held[b] - was[b]);
            was[b] = held[b];
        }
        at = to;
        n++;
    }
    return n;
}

/* The hits: the rises' peaks, 40 ms apart at least; when and how strong in each band (1 the band's strongest) */
static int hits(beat_work_t *w, int n)
{
    float top[3] = {1e-6f, 1e-6f, 1e-6f}, best = 0.0f;
    int k = 0;
    for (int b = 0; b < 3; b++)
        for (int i = 0; i < n; i++)
            top[b] = fmaxf(top[b], w->e[b][i]);
    for (int b = 0; b < 3; b++)                  /* (a band with next to nothing in it doesn't count as much) */
        top[b] = fmaxf(top[b], 0.02f);
    for (int b = 0; b < 3; b++)
        for (int i = 0; i < n; i++)
            w->e[b][i] /= top[b];
    for (int i = 0; i < n && k < BEAT_N / 4; i++) {
        float s = 0.0f, t = 0.0f, v[3] = {0};
        const int lo = i < 8 ? i : 8, hi = n - 1 - i < 8 ? n - 1 - i : 8;
        int peak = 1;
#define ALL(j) (w->e[0][j] + w->e[1][j] + 0.6f * w->e[2][j])
        if (ALL(i) < 0.05f)
            continue;
        for (int j = -lo; j <= hi && peak; j++)
            peak = j < 0 ? ALL(i + j) < ALL(i) : ALL(i + j) <= ALL(i);
        if (!peak)
            continue;
        for (int j = -(lo < 3 ? lo : 3); j <= (hi < 3 ? hi : 3); j++) {
            const float a = ALL(i + j);
            s += a, t += a * (float)j;
            for (int b = 0; b < 3; b++)
                v[b] += w->e[b][i + j];
        }
        w->t[k] = ((float)i + t / s) / BEAT_HZ;
        for (int b = 0; b < 3; b++)
            w->w[b][k] = v[b] > 1.0f ? 1.0f : v[b];
        k++;
    }
    for (int i = 0; i < k; i++)
        best = fmaxf(best, w->w[0][i] + w->w[1][i] + 0.6f * w->w[2][i]);
    for (int i = 0; i < k; i++)                  /* the first strong one is the first beat: the ones before it go */
        if (w->w[0][i] + w->w[1][i] + 0.6f * w->w[2][i] >= 0.3f * best) {
            const float t0 = w->t[i];
            for (int j = i; j < k; j++) {
                w->t[j - i] = w->t[j] - t0;
                for (int b = 0; b < 3; b++)
                    w->w[b][j - i] = w->w[b][j];
            }
            w->t[k - i] = t0;                    /* (where it was, after the last) */
            return k - i;
        }
    return 0;
}

/* How much the bars are alike: the rises against themselves a bar later (0..1; 0 with less than a bar and a half) */
static float alike(const beat_work_t *w, int n, int from, float bar)
{
    const int lag = (int)(bar * BEAT_HZ + 0.5f);
    float ab = 0.0f, aa = 1e-9f, bb = 1e-9f;
    if (n - from < lag * 3 / 2)
        return 0.0f;
    for (int i = from + 3; i + lag + 3 < n; i++) {
        float a = 0.0f, b = 0.0f;
        for (int j = -3; j <= 3; j++)            /* (15 ms either way: a player's timing) */
            a += ALL(i + j), b += ALL(i + lag + j);
        ab += a * b, aa += a * a, bb += b * b;
    }
    return ab / sqrtf(aa * bb);
}

static float on_grid(const beat_work_t *w, int k, float period)   /* the hits on a grid from 0: 1 all, 0 no better than */
{                                                /* chance */
    float s = 0.0f, a = 1e-9f;
    for (int i = 0; i < k; i++) {
        const float v = w->w[0][i] + w->w[1][i] + 0.6f * w->w[2][i];
        s += v * cosf(TAU * w->t[i] / period);
        a += v;
    }
    return s / a;
}

static float tempo_score(const beat_work_t *w, int n, int k, int from, float secs, float bpm)
{
    const float beat = 60.0f / bpm, lean = log2f(bpm / LEAN_BPM);
    float sn = 0.0f, sa = 1e-9f, len = 0.0f, same;
    for (int i = 0; i < k; i++) {
        const float s = w->w[MIDS][i] * w->w[MIDS][i] * (1.0f - w->w[LOWS][i]);   /* (mids without lows: a snare) */
        sn -= s * cosf(TAU * w->t[i] / (2.0f * beat));
        sa += s;
    }
    for (int bars = 1; bars <= 8; bars *= 2) {
        const float off = (4.0f * beat * (float)bars / secs - 1.0f) / 0.005f;
        len = fmaxf(len, expf(-0.5f * off * off));
    }
    same = alike(w, n, from, 4.0f * beat);
    return W_16THS * on_grid(w, k, beat / 4.0f) + W_8THS * on_grid(w, k, beat / 2.0f) + W_SNARE * sn / sa +
           W_ALIKE * (same > 0.0f ? same : ALIKE_NONE) + W_LEN * len - W_LEAN * lean * lean;
}

/* How well the hits keep to a grid wherever it starts (0..1): for the tempo to the last digit, a late first hit or not */
static float keeps(const beat_work_t *w, int k, float period)
{
    float c = 0.0f, s = 0.0f, a = 1e-9f;
    for (int i = 0; i < k; i++) {
        const float v = w->w[0][i] + w->w[1][i] + 0.6f * w->w[2][i];
        c += v * cosf(TAU * w->t[i] / period);
        s += v * sinf(TAU * w->t[i] / period);
        a += v;
    }
    return sqrtf(c * c + s * s) / a;
}

static int level(const int16_t *pcm, uint32_t i) { return pcm[i] < 0 ? -pcm[i] : pcm[i]; }

static int twice(int bpm10, int alt) { return alt > 0 ? bpm10 * 2 : alt < 0 ? (bpm10 + 1) / 2 : 0; }

int beat_find(beat_work_t *w, const int16_t *pcm, uint32_t frames, uint32_t rate, beat_t *out)
{
    const float all = rate ? (float)frames / (float)rate : 0.0f;
    float best = -9.0f, bpm = 0.0f, mean = 0.0f, fine = -9.0f, t0, last;
    uint32_t first = 0;
    int n, k, from, m = 0, alt = 0;
    memset(out, 0, sizeof *out);
    if (rate < 4000 || all < 0.6f)
        return 0;
    n = rises(w, pcm, frames, rate);
    k = hits(w, n);
    if (k < 4)
        return 0;
    t0 = w->t[k];
    last = w->t[k - 1];
    from = (int)(t0 * BEAT_HZ);
    for (float b = BEAT_LO; b <= BEAT_HI; b *= 1.004f, m++) {
        const float s = tempo_score(w, n, k, from, all - t0, b);
        mean += s;
        if (s > best)
            best = s, bpm = b;
    }
    {                                            /* its double or its half, if that is a tempo it looks at */
        const float by = bpm * 2.0f <= BEAT_HI ? 2.0f : bpm * 0.5f >= BEAT_LO ? 0.5f : 0.0f;
        float other = -9.0f;
        for (int i = -2; i <= 2 && by > 0.0f; i++)
            other = fmaxf(other, tempo_score(w, n, k, from, all - t0, bpm * by * (1.0f + 0.002f * (float)i)));
        if (bpm > FAST_BPM && best < other + FAST_BY) {
            bpm *= 0.5f, best = other;
            alt = 2;
        } else if (best < other + EITHER_BY)
            alt = by > 1.0f ? 2 : -2;
    }
    out->score = best - mean / (float)m;
    for (int i = -75; i <= 75; i++) {            /* finer, by the hits' places alone: 1.5% either way */
        const float b = bpm * (1.0f + 0.0002f * (float)i), beat = 60.0f / b;
        const float s = keeps(w, k, beat / 4.0f) + keeps(w, k, beat / 2.0f) + keeps(w, k, beat);
        if (s > fine)
            fine = s, out->bpm10 = (int)lroundf(b * 10.0f), mean = b;
    }
    bpm = mean;
    /* whole bars long as it is, from its start: cut already, and its length says the tempo better than the hits do (a
     * player drifts by a hundredth and more over four bars) */
    for (int bars = 1; bars <= 8; bars *= 2) {
        const float b = 240.0f * (float)bars / all;
        if (fabsf(b / bpm - 1.0f) < (t0 < 0.03f ? 0.016f : 0.008f) && t0 < 0.3f * 60.0f / b) {
            out->bpm10 = (int)lroundf(b * 10.0f);
            out->alt10 = twice(out->bpm10, alt);
            out->bars = bars;
            out->frames = frames;
            return out->score > BEAT_SURE;
        }
    }
    {                                            /* the first hit's own first frame: where it gets to a tenth of its peak */
        const uint32_t a = t0 > 0.03f ? (uint32_t)((t0 - 0.03f) * (float)rate) : 0;
        uint32_t z = (uint32_t)((t0 + 0.02f) * (float)rate);
        int pk = 0;
        z = z < frames ? z : frames;
        for (uint32_t i = a; i < z; i++)
            pk = level(pcm, i) > pk ? level(pcm, i) : pk;
        for (first = a; first < z && level(pcm, first) * 10 < pk; first++)
            ;
        first = first > rate / 1000 ? first - rate / 1000 : 0;   /* (1 ms sooner: a slice fades in over it) */
    }
    /* the most bars that fit after it (a hundredth short at most) and have hits up to their last half bar */
    out->from = first;
    out->alt10 = twice(out->bpm10, alt);
    for (int bars = 1; bars <= 8; bars *= 2) {
        const float len = 240.0f * (float)bars / bpm, f = len * (float)rate;
        if (f * 0.99f > (float)(frames - first) || (bars > 1 && last < len - 120.0f / bpm))
            break;
        out->bars = bars;
        out->frames = f < (float)(frames - first) ? (uint32_t)f : frames - first;
    }
    return out->bars > 0 && out->score > BEAT_SURE;
}
