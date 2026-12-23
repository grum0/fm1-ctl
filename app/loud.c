/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The WAV export's loudness: see loud.h. */
#include "loud.h"
#include <math.h>
#include <string.h>

/* ------------------------------------------------------------------------------------------- the meter --- */

void loud_init(loud_meter_t *m, int rate)
{
    /* BS.1770's two filters, written for any rate: its 48 kHz coefficients come out of these to the last digits
     * (a +4 dB shelf at 1682 Hz, a high-pass at 38 Hz) */
    const double pi = 3.14159265358979, k1 = tan(pi * 1681.974450955533 / rate), q1 = 0.7071752369554196;
    const double vh = pow(10.0, 3.999843853973347 / 20.0), vb = pow(vh, 0.4996667741545416);
    const double k2 = tan(pi * 38.13547087602444 / rate), q2 = 0.5003270373238773;
    const double a1 = 1.0 + k1 / q1 + k1 * k1, a2 = 1.0 + k2 / q2 + k2 * k2;
    memset(m, 0, sizeof *m);
    m->sh[0] = (vh + vb * k1 / q1 + k1 * k1) / a1;
    m->sh[1] = 2.0 * (k1 * k1 - vh) / a1;
    m->sh[2] = (vh - vb * k1 / q1 + k1 * k1) / a1;
    m->sh[3] = 2.0 * (k1 * k1 - 1.0) / a1;
    m->sh[4] = (1.0 - k1 / q1 + k1 * k1) / a1;
    m->hp[0] = 2.0 * (k2 * k2 - 1.0) / a2;
    m->hp[1] = (1.0 - k2 / q2 + k2 * k2) / a2;
    m->hopn = (uint32_t)(rate / 10);
}

static double lufs(double e) { return -0.691 + 10.0 * log10(e); }

void loud_add(loud_meter_t *m, const float *lr, int n)
{
    for (int i = 0; i < n; i++) {
        for (int c = 0; c < 2; c++) {
            double *z = m->z[c];
            const double x = lr[2 * i + c], y = m->sh[0] * x + z[0];
            double w;
            z[0] = m->sh[1] * x - m->sh[3] * y + z[1];
            z[1] = m->sh[2] * x - m->sh[4] * y;
            w = y + z[2];
            z[2] = -2.0 * y - m->hp[0] * w + z[3];
            z[3] = y - m->hp[1] * w;
            m->sum += w * w;
        }
        if (++m->at < m->hopn)
            continue;
        m->hop[m->nhop++ & 3] = m->sum;          /* (a hop done: with the three before it, a block) */
        m->sum = 0.0;
        m->at = 0;
        if (m->nhop >= 4) {
            const double e = (m->hop[0] + m->hop[1] + m->hop[2] + m->hop[3]) / (4.0 * m->hopn);
            const double l = e > 0.0 ? lufs(e) : -200.0;
            if (l > -70.0) {
                int b = (int)((l + 70.0) * 10.0);
                b = b >= LOUD_NBIN ? LOUD_NBIN - 1 : b;
                m->e[b] += e;
                m->n[b]++;
            }
        }
    }
}

float loud_lufs(const loud_meter_t *m)
{
    double e = 0.0, gate;
    uint32_t n = 0;
    for (int b = 0; b < LOUD_NBIN; b++)
        e += m->e[b], n += m->n[b];
    if (!n)
        return LOUD_NONE;
    gate = lufs(e / n) - 10.0;                   /* (the relative gate, to the tenth) */
    e = 0.0, n = 0;
    for (int b = 0; b < LOUD_NBIN; b++)
        if (0.1 * b - 70.0 >= gate - 0.05)
            e += m->e[b], n += m->n[b];
    return n ? (float)lufs(e / n) : LOUD_NONE;
}

/* ----------------------------------------------------------------------------------------- the limiter --- */

/* The three points between two samples: a sinc under a cosine window, LOUD_TAPS taps, each phase summing to 1 */
static void interp(float h[3][LOUD_TAPS])
{
    for (int p = 0; p < 3; p++) {
        double s = 0.0;
        for (int k = 0; k < LOUD_TAPS; k++) {
            const double x = 3.14159265358979 * ((double)(k - (LOUD_TAPS / 2 - 1)) - 0.25 * (p + 1));
            const double c = cos(x / LOUD_TAPS), y = sin(x) / x * c * c;
            h[p][k] = (float)y;
            s += y;
        }
        for (int k = 0; k < LOUD_TAPS; k++)
            h[p][k] = (float)(h[p][k] / s);
    }
}

void loud_lim_init(loud_lim_t *l, int rate, float gain_db)
{
    const int look = rate / 250;
    memset(l, 0, sizeof *l);
    interp(l->h);
    l->gain = powf(10.0f, gain_db / 20.0f);
    l->look = (uint32_t)(look < 8 ? 8 : look > LOUD_LOOK ? LOUD_LOOK : look);
    l->rel = 1.0f - expf(-1.0f / (0.08f * (float)rate));
    l->env = l->low = 1.0f;
    l->box = l->look;
    for (uint32_t i = 0; i < LOUD_RING; i++)
        l->g[i] = 1.0f;
}

int loud_lim_delay(const loud_lim_t *l) { return (int)l->look + LOUD_TAPS / 2; }

void loud_lim_run(loud_lim_t *l, const float *in, float *out, int n)
{
    const uint32_t R = LOUD_RING - 1u;
    for (int i = 0; i < n; i++) {
        const uint32_t t = l->t++;
        float pk = 0.0f, want, e;
        l->in[0][t & R] = in[2 * i] * l->gain;
        l->in[1][t & R] = in[2 * i + 1] * l->gain;
        for (int c = 0; c < 2; c++) {            /* the peak from the sample LOUD_TAPS / 2 ago to the one after it */
            const float *b = l->in[c];
            float w[LOUD_TAPS];
            for (uint32_t k = 0; k < LOUD_TAPS; k++)
                w[k] = b[(t - (LOUD_TAPS - 1) + k) & R];
            pk = fmaxf(pk, fabsf(w[LOUD_TAPS / 2 - 1]));
            for (int p = 0; p < 3; p++) {
                float y = 0.0f;
                for (int k = 0; k < LOUD_TAPS; k++)
                    y += l->h[p][k] * w[k];
                pk = fmaxf(pk, fabsf(y));
            }
        }
        want = pk > LOUD_CEIL ? LOUD_CEIL / pk : 1.0f;
        /* the lowest gain wanted over the look-ahead (a queue of rising candidates), let go slowly, then its mean over
         * the look-ahead: a smooth ramp down that has arrived when the peak comes out */
        while (l->mn > 0 && l->mv[(l->mh + l->mn - 1) & R] >= want)
            l->mn--;
        l->mv[(l->mh + l->mn) & R] = want;
        l->mt[(l->mh + l->mn) & R] = t;
        l->mn++;
        while (t - l->mt[l->mh & R] > l->look)
            l->mh++, l->mn--;
        want = l->mv[l->mh & R];
        e = l->env + (1.0f - l->env) * l->rel;
        l->env = e < want ? e : want;
        l->box += (double)l->env - (double)l->g[(t - l->look) & R];
        l->g[t & R] = l->env;
        e = (float)(l->box / l->look);
        l->low = e < l->low ? e : l->low;
        for (int c = 0; c < 2; c++) {            /* (the last guard: for rounding, it takes nothing off the sound) */
            const float y = l->in[c][(t - l->look - LOUD_TAPS / 2) & R] * e;
            out[2 * i + c] = y > LOUD_CEIL ? LOUD_CEIL : y < -LOUD_CEIL ? -LOUD_CEIL : y;
        }
    }
}

/* The loudness of n frames through the limiter at a gain (what it still holds at the end run out with silence) */
static float through(loud_work_t *w, const float *lr, uint32_t n, int rate, float gain)
{
    float b[2 * 256];
    uint32_t skip, end;
    loud_init(&w->m, rate);
    loud_lim_init(&w->l, rate, gain);
    skip = (uint32_t)loud_lim_delay(&w->l);
    end = n + skip;
    for (uint32_t i = 0; i < end; i += 256) {
        const uint32_t k = end - i < 256 ? end - i : 256, have = i >= n ? 0 : n - i < k ? n - i : k;
        const uint32_t s = i >= skip ? 0 : skip - i < k ? skip - i : k;
        memcpy(b, lr + 2 * (i < n ? i : n), sizeof *b * 2 * have);
        memset(b + 2 * have, 0, sizeof *b * 2 * (k - have));
        loud_lim_run(&w->l, b, b, (int)k);
        loud_add(&w->m, b + 2 * s, (int)(k - s));
    }
    return loud_lufs(&w->m);
}

float loud_find(loud_work_t *w, const float *lr, uint32_t n, int rate, float target, float *was, float *got, float *lim)
{
    float l0, g = 0.0f, l, pk = 0.0f;
    loud_init(&w->m, rate);
    for (uint32_t i = 0; i < n; i += 4096)
        loud_add(&w->m, lr + 2 * i, n - i < 4096 ? (int)(n - i) : 4096);
    for (uint32_t i = 0; i < 2 * n; i++)
        pk = fmaxf(pk, fabsf(lr[i]));
    l0 = l = loud_lufs(&w->m);
    w->l.low = 1.0f;
    if (l0 > LOUD_NONE) {                        /* (silence: nothing to bring up) */
        const float top = 20.0f * log10f(LOUD_CEIL / pk) + LOUD_MAX_LIM;
        float ga = target - l0, la, gb, lb;
        ga = g = ga < top ? ga : top;            /* right where the limiter has nothing to do, else a little short: */
        la = l = through(w, lr, n, rate, g);     /* then in straight lines between it and the most allowed */
        if (target - l > 0.05f && ga < top) {
            gb = g = top;
            lb = l = through(w, lr, n, rate, g);
            for (int i = 0; i < 8 && lb > target && fabsf(l - target) > 0.05f; i++) {
                g = ga + (gb - ga) * (target - la) / (lb - la);
                l = through(w, lr, n, rate, g);
                if (l < target)
                    ga = g, la = l;
                else
                    gb = g, lb = l;
            }
        }
    }
    if (was)
        *was = l0;
    if (got)
        *got = l;
    if (lim)
        *lim = w->l.low < 1.0f ? -20.0f * log10f(w->l.low) : 0.0f;
    return g;
}
