/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SND: GEN-1's built-in sounds. See snd.h. */
#include "snd.h"
#include "snd_tanz.h"
#include "snd_kits.h"
#include "snd_leads.h"
#include "snd_fm.h"
#include <math.h>
#include <string.h>

#define TWO_PI 6.28318531f

/* the Tanzbär Lite's notes (36 kick ... 47 cymbal), as voices; -1 none */
static const int8_t NOTE_DRUM[12] = {SD_BD, SD_SD, SD_RS, SD_OH, SD_TT, SD_CP, -1, SD_HH, SD_CO, SD_CB, SD_CL, SD_CY};
/* each voice's level in the mix, and its place (0 left, 1 right; the tom and conga have a pan controller) */
static const float LEVEL[SND_NDRUM] = {1.00f, 0.80f, 0.50f, 0.80f, 0.80f, 0.70f, 0.45f, 0.45f, 0.90f, 0.85f, 0.50f,
                                       0.75f, 0.65f, 0.70f, 0.75f};
static const float PLACE[SND_NDRUM] = {0.50f, 0.50f, 0.45f, 0.50f, 0.50f, 0.50f, 0.40f, 0.62f, 0.58f, 0.58f, 0.60f,
                                       0.50f, 0.50f, 0.42f, 0.56f};
/* the 808's six square waves for the hats, cymbal (Hz) */
static const float METAL[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};

static void duck_hit(snd_t *s, int vel);         /* (0.16.0) a kick: the bass bus ducks */
static void mix_rate(snd_t *s);
static void mix_update(snd_t *s);

/* ------------------------------------------------------------------------------------------ small parts --- */

static float soft(float x)                       /* a soft clip (tanh-like, 1:1 near 0, ±1 beyond ±3) */
{
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

static float white(snd_t *s)                     /* -1..1 */
{
    s->noise = s->noise * 1664525u + 1013904223u;
    return (float)(int32_t)s->noise * (1.0f / 2147483648.0f);
}

static void svf_set(const snd_t *s, snd_svf_t *f, float fc, float q)   /* (Cytomic's trapezoidal state-variable) */
{
    const float top = 0.42f * (float)s->rate;
    float g;
    if (fc > top)
        fc = top;
    if (fc < 20.0f)
        fc = 20.0f;
    g = tanf(3.14159265f * fc * s->inv);
    f->k = 1.0f / q;
    f->a1 = 1.0f / (1.0f + g * (g + f->k));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
    f->ic1 = f->ic2 = 0.0f;
}

static float svf_run(snd_svf_t *f, float x, float *lp, float *hp)       /* returns the band-pass */
{
    const float v3 = x - f->ic2, v1 = f->a1 * f->ic1 + f->a2 * v3, v2 = f->ic2 + f->a2 * f->ic1 + f->a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    if (lp)
        *lp = v2;
    if (hp)
        *hp = x - f->k * v1 - v2;
    return v1;
}

static float fdec(const snd_t *s, float ms)      /* the factor per frame that falls 40 dB in ms */
{
    if (ms < 0.5f)
        ms = 0.5f;
    return expf(-4.60517f * 1000.0f / (ms * (float)s->rate));
}

static float decay_ms(int cc, int v)             /* a decay controller's length (ms to -40 dB), as measured */
{
    static const float AT[5] = {0.0f, 32.0f, 64.0f, 96.0f, 127.0f};
    for (int i = 0; i < SNDT_NDECAY; i++) {
        if (SNDT_DECAY[i].cc != cc)
            continue;
        for (int k = 0; k < 4; k++)
            if ((float)v <= AT[k + 1] || k == 3) {
                const float a = logf((float)SNDT_DECAY[i].ms[k]), b = logf((float)SNDT_DECAY[i].ms[k + 1]);
                return expf(a + (b - a) * ((float)v - AT[k]) / (AT[k + 1] - AT[k]));
            }
    }
    return 200.0f;
}

static float tune_hz(int cc, int v)              /* a tune controller's pitch (Hz), from the measured notes */
{
    for (int i = 0; i < SNDT_NTUNE; i++) {
        const int n = SNDT_TUNE[i].n;
        int k = 0;
        float note;
        if (SNDT_TUNE[i].cc != cc)
            continue;
        while (k < n - 2 && v > SNDT_TUNE[i].val[k + 1])
            k++;                                 /* (the segment it is on, or the end one it is beyond) */
        note = (float)SNDT_TUNE[i].note[k] + (float)(SNDT_TUNE[i].note[k + 1] - SNDT_TUNE[i].note[k]) *
               (float)(v - SNDT_TUNE[i].val[k]) / (float)(SNDT_TUNE[i].val[k + 1] - SNDT_TUNE[i].val[k]);
        return 440.0f * exp2f((note - 69.0f) / 12.0f);
    }
    return 440.0f;
}

static float c01(const snd_t *s, int cc) { return (float)s->cc[cc] * (1.0f / 127.0f); }

static void place(snd_voice_t *v, float p)       /* constant power, 1 each side in the middle */
{
    v->pl = 1.41421356f * cosf(p * 1.57079633f);
    v->pr = 1.41421356f * sinf(p * 1.57079633f);
}

/* ------------------------------------------------------------------------------------------- the voices --- */

static void retune(snd_t *s, int d)              /* a voice's pitch from its tune controller (at the hit, or live) */
{
    snd_voice_t *v = &s->v[d];
    switch (d) {
    case SD_BD: v->base = tune_hz(3, s->cc[3]); break;
    case SD_TT: v->base = tune_hz(19, s->cc[19]); break;
    case SD_CO: v->base = tune_hz(79, s->cc[79]); break;
    case SD_TH: v->base = tune_hz(19, s->cc[19]) * 1.33484f; break;   /* (a fourth up: in any key the tom is in) */
    case SD_CH: v->base = tune_hz(79, s->cc[79]) * 1.49831f; break;   /* (a fifth up) */
    case SD_CL: v->base = tune_hz(86, s->cc[86]); break;
    case SD_CB:
        v->base = tune_hz(84, s->cc[84]);
        v->inc[0] = v->base * s->inv;
        v->inc[1] = v->base * 1.48148f * s->inv;     /* (the 808's 540 and 800 Hz) */
        svf_set(s, &v->f[0], v->base * 1.48148f * 1.2f, 0.9f);
        break;
    case SD_CY: {
        const float k = exp2f(c01(s, 89) - 0.5f);
        for (int i = 0; i < 6; i++)
            v->inc[i] = METAL[i] * k * s->inv;
        break;
    }
    default: break;
    }
}

static void hit(snd_t *s, int d, int vel)
{
    snd_voice_t *v = &s->v[d];
    const float g = (float)vel / 127.0f;
    v->click = v->on ? v->last : 0.0f;           /* a retrigger: the step it makes is faded out over 1.5 ms */
    v->cdec = fdec(s, 6.0f);
    v->gain = LEVEL[d] * g * (0.3f + 0.7f * g);
    v->t = 0;
    v->on = 1;
    if (d == SD_BD)
        duck_hit(s, vel);
    v->amp = 1.0f;
    v->amp2 = 0.0f;
    v->dec2 = 0.0f;
    v->sweep = 0.0f;
    v->sdec = 0.0f;
    place(v, PLACE[d]);
    retune(s, d);
    switch (d) {
    case SD_BD: {
        const float tone = c01(s, 2);
        v->ph[0] = 0.0f;
        v->sweep = 1.5f + 4.0f * tone;
        v->sdec = expf(-1.0f / (0.007f * (float)s->rate));
        v->dec = fdec(s, decay_ms(64, s->cc[64]));
        v->amp2 = 0.08f + 0.35f * tone;          /* the beater's click */
        v->dec2 = fdec(s, 7.0f);
        v->drive = 1.2f + 2.5f * tone;
        svf_set(s, &v->f[0], 2500.0f, 0.7f);
        break;
    }
    case SD_SD: {
        const float k = exp2f(c01(s, 11) - 0.5f), ms = decay_ms(67, s->cc[67]);
        v->ph[0] = v->ph[1] = 0.0f;
        v->inc[0] = 185.0f * k * s->inv;
        v->inc[1] = 330.0f * k * s->inv;
        v->sweep = 0.4f;
        v->sdec = expf(-1.0f / (0.012f * (float)s->rate));
        v->dec = fdec(s, ms * 0.55f);
        v->amp2 = 1.0f;
        v->dec2 = fdec(s, ms);
        svf_set(s, &v->f[0], 1800.0f, 0.7f);
        svf_set(s, &v->f[1], 9000.0f, 0.7f);
        break;
    }
    case SD_RS:
        v->ph[0] = v->ph[1] = 0.0f;
        v->inc[0] = 455.0f * s->inv;
        v->inc[1] = 1667.0f * s->inv;
        v->dec = fdec(s, 25.0f);
        v->amp2 = 1.0f;
        v->dec2 = fdec(s, 15.0f);
        svf_set(s, &v->f[0], 3000.0f, 0.7f);
        break;
    case SD_CP: {
        const int nb = 2 + (int)(c01(s, 77) * 3.0f + 0.5f);
        v->sp = (uint32_t)((0.004f + 0.010f * c01(s, 76)) * (float)s->rate);
        v->rem = (uint8_t)(nb - 1);
        v->next = v->sp;
        v->dec2 = fdec(s, (float)v->sp * 1000.0f * s->inv * 0.8f);   /* (a burst) */
        v->tail = fdec(s, decay_ms(75, s->cc[75]));
        v->dec = v->dec2;
        svf_set(s, &v->f[0], 700.0f * exp2f(2.3f * c01(s, 18)), 1.3f);
        break;
    }
    case SD_TT:
    case SD_TH:                                  /* (the pan controller places the two a little apart) */
        v->ph[0] = 0.0f;
        v->sweep = 0.35f;
        v->sdec = expf(-1.0f / (0.025f * (float)s->rate));
        v->dec = fdec(s, decay_ms(20, s->cc[20]));
        v->amp2 = 0.15f;
        v->dec2 = fdec(s, 25.0f);
        svf_set(s, &v->f[0], 4000.0f, 0.7f);
        place(v, fminf(1.0f, fmaxf(0.0f, c01(s, 73) + (d == SD_TH ? 0.1f : -0.1f))));
        break;
    case SD_CO:
    case SD_CH:
        v->ph[0] = 0.0f;
        v->sweep = 0.12f;
        v->sdec = expf(-1.0f / (0.006f * (float)s->rate));
        v->dec = fdec(s, decay_ms(78, s->cc[78]));
        v->amp2 = 1.0f;
        v->dec2 = fdec(s, 40.0f);
        place(v, fminf(1.0f, fmaxf(0.0f, c01(s, 82) + (d == SD_CH ? 0.1f : -0.1f))));
        break;
    case SD_S1:                                  /* the zap: a sine bent down from 1.2 kHz to 110 Hz */
        v->ph[0] = 0.0f;
        v->base = 110.0f;
        v->sweep = 1200.0f / 110.0f - 1.0f;
        v->sdec = expf(-1.0f / (0.045f * (float)s->rate));
        v->dec = fdec(s, 450.0f);
        v->amp2 = 0.2f;
        v->dec2 = fdec(s, 30.0f);
        v->drive = 2.0f;
        svf_set(s, &v->f[0], 3000.0f, 0.7f);
        break;
    case SD_S2:                                  /* the noisy snare: a short bent body under a long noise */
        v->ph[0] = 0.0f;
        v->base = 200.0f;
        v->sweep = 0.6f;
        v->sdec = expf(-1.0f / (0.015f * (float)s->rate));
        v->dec = fdec(s, 150.0f);
        v->amp2 = 1.0f;
        v->dec2 = fdec(s, 320.0f);
        svf_set(s, &v->f[0], 2200.0f, 0.7f);
        break;
    case SD_CB:
        v->dec = fdec(s, decay_ms(85, s->cc[85]));
        v->amp2 = 1.0f;
        v->dec2 = fdec(s, 25.0f);
        break;
    case SD_CL:
        v->ph[0] = 0.0f;
        v->dec = fdec(s, decay_ms(87, s->cc[87]));
        break;
    case SD_HH:
    case SD_OH: {
        /* 0.9.1: full level for a fifth of the length (3 to 10 ms), then down to -40 dB at the measured length: a
         * plain exponential put nearly all of a short closed hat in its first few ms, a tick more than a hat */
        const float ms = decay_ms(d == SD_HH ? 91 : 90, s->cc[d == SD_HH ? 91 : 90]);
        float hold = ms * 0.2f;
        hold = hold < 3.0f ? 3.0f : hold > 10.0f ? 10.0f : hold;
        for (int i = 0; i < 6; i++)
            v->inc[i] = METAL[i] * s->inv;
        v->next = (uint32_t)(hold * 0.001f * (float)s->rate);
        v->dec = 1.0f;
        v->tail = fdec(s, ms - hold);
        svf_set(s, &v->f[0], 8000.0f, 1.0f);      /* (0.9.1: lower, 10 and 7.5 kHz were mostly above a phone's reach) */
        svf_set(s, &v->f[1], 6000.0f, 0.7f);
        if (d == SD_HH && s->v[SD_OH].on) {      /* the closed hat chokes the open one */
            s->v[SD_OH].dec = s->v[SD_OH].tail = fdec(s, 15.0f);
            s->v[SD_OH].next = 0;
        }
        break;
    }
    case SD_CY: {
        const float ms = decay_ms(88, s->cc[88]);
        v->dec = fdec(s, ms);
        v->amp2 = 1.0f;
        v->dec2 = fdec(s, ms * 0.6f);
        svf_set(s, &v->f[0], 3500.0f * exp2f(c01(s, 89) - 0.5f), 1.2f);
        svf_set(s, &v->f[1], 7500.0f, 0.7f);
        break;
    }
    default: break;
    }
}

static float sq(float ph) { return ph < 0.5f ? 1.0f : -1.0f; }

static float blep(float t, float dt)             /* the step correction near a square's edge (PolyBLEP) */
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static float sq_bl(float ph, float dt)           /* a square with its edges smoothed */
{
    float h = ph + 0.5f;
    if (h >= 1.0f)
        h -= 1.0f;
    return sq(ph) + blep(ph, dt) - blep(h, dt);
}

static float step(float *ph, float inc)
{
    *ph += inc;
    if (*ph >= 1.0f)
        *ph -= 1.0f;
    return *ph;
}

static float metal(snd_voice_t *v)               /* the six squares, -1..1 */
{
    float x = 0.0f;
    for (int i = 0; i < 6; i++)
        x += sq(step(&v->ph[i], v->inc[i]));
    return x * (1.0f / 6.0f);
}

static float voice(snd_t *s, int d)              /* one frame of a sounding voice, mono */
{
    snd_voice_t *v = &s->v[d];
    float x = 0.0f, lp, hp;
    switch (d) {
    case SD_BD: {
        const float f = v->base * (1.0f + v->sweep);
        v->sweep *= v->sdec;
        x = soft(v->drive * sinf(TWO_PI * step(&v->ph[0], f * s->inv))) / soft(v->drive) * v->amp;
        svf_run(&v->f[0], white(s), 0, &hp);
        x += hp * v->amp2;
        break;
    }
    case SD_SD: {
        const float k = 1.0f + v->sweep, nl = c01(s, 13);
        float n;
        v->sweep *= v->sdec;
        x = (0.6f * sinf(TWO_PI * step(&v->ph[0], v->inc[0] * k)) + 0.4f * sinf(TWO_PI * step(&v->ph[1], v->inc[1] * k)))
            * v->amp * (1.0f - 0.4f * nl);
        svf_run(&v->f[0], white(s), 0, &hp);
        svf_run(&v->f[1], hp, &n, 0);
        x += n * v->amp2 * nl * 1.6f;
        break;
    }
    case SD_RS:
        svf_run(&v->f[0], white(s), 0, &hp);
        x = soft(2.0f * (0.5f * sinf(TWO_PI * step(&v->ph[0], v->inc[0])) * v->amp +
                         (0.6f * sinf(TWO_PI * step(&v->ph[1], v->inc[1])) + 0.3f * hp) * v->amp2));
        break;
    case SD_CP:
        if (v->rem && v->t >= v->next) {         /* the next burst */
            v->amp = 1.0f;
            v->rem--;
            v->next += v->sp;
            if (!v->rem)
                v->dec = v->tail;
        }
        x = svf_run(&v->f[0], white(s), 0, 0) * v->amp * 2.2f;
        break;
    case SD_TT:
    case SD_TH: {
        const float f = v->base * (1.0f + v->sweep);
        v->sweep *= v->sdec;
        svf_run(&v->f[0], white(s), &lp, 0);
        x = sinf(TWO_PI * step(&v->ph[0], f * s->inv)) * v->amp + lp * v->amp2;
        break;
    }
    case SD_S1: {
        const float f = v->base * (1.0f + v->sweep);
        v->sweep *= v->sdec;
        svf_run(&v->f[0], white(s), &lp, 0);
        x = soft(v->drive * sinf(TWO_PI * step(&v->ph[0], f * s->inv))) / soft(v->drive) * v->amp + lp * v->amp2;
        break;
    }
    case SD_S2: {
        const float f = v->base * (1.0f + v->sweep);
        v->sweep *= v->sdec;
        x = 0.5f * sinf(TWO_PI * step(&v->ph[0], f * s->inv)) * v->amp + 1.4f * svf_run(&v->f[0], white(s), 0, 0) * v->amp2;
        break;
    }
    case SD_CO:
    case SD_CH: {
        const float f = v->base * (1.0f + v->sweep);
        float p;
        v->sweep *= v->sdec;
        p = step(&v->ph[0], f * s->inv);
        x = (sinf(TWO_PI * p) + 0.1f * sinf(2.0f * TWO_PI * p) * v->amp2) * v->amp;
        break;
    }
    case SD_CB: {
        const float a = sq_bl(step(&v->ph[0], v->inc[0]), v->inc[0]), b = sq_bl(step(&v->ph[1], v->inc[1]), v->inc[1]);
        const float m = 0.5f * (a + b);
        x = (1.6f * svf_run(&v->f[0], m, 0, 0) + 0.3f * m) * (0.65f * v->amp + 0.35f * v->amp2);
        break;
    }
    case SD_CL:
        x = sinf(TWO_PI * step(&v->ph[0], v->base * s->inv)) * v->amp;
        break;
    case SD_HH:
    case SD_OH: {
        const float m = metal(v) + 0.3f * white(s);
        if (v->t == v->next)
            v->dec = v->tail;                    /* (the hold's end) */
        svf_run(&v->f[1], 2.0f * svf_run(&v->f[0], m, 0, 0), 0, &hp);
        x = hp * v->amp;
        break;
    }
    case SD_CY: {
        const float m = metal(v) + 0.2f * white(s), tone = c01(s, 92);
        const float lo = svf_run(&v->f[0], m, 0, 0);
        svf_run(&v->f[1], m, 0, &hp);
        x = 1.5f * lo * (1.0f - 0.6f * tone) * v->amp + hp * (0.4f + 0.8f * tone) * v->amp2;
        break;
    }
    default: break;
    }
    v->amp *= v->dec;
    v->amp2 *= v->dec2;
    v->t++;
    x = x * v->gain + v->click;
    v->click *= v->cdec;
    v->last = x;
    if (v->amp < 1e-4f && v->amp2 < 1e-4f && !v->rem && v->click * v->click < 1e-10f)
        v->on = 0;
    return x;
}

/* ----------------------------------------------------------------------------------------------- the kit --- */

static void drums_defaults(snd_t *s)
{
    memset(s->cc, 64, sizeof s->cc);
    s->cc[7] = 100;                              /* the kit's volume */
}

static void all_off(snd_t *s)
{
    for (int d = 0; d < SND_NDRUM; d++) {
        s->v[d].rem = 0;
        if (s->v[d].on)
            s->v[d].dec = s->v[d].dec2 = fdec(s, 10.0f);
    }
}

static void drums_midi(snd_t *s, const uint8_t *m, int len)
{
    const int k = m[0] & 0xF0;
    if (k == 0x90 && len >= 3 && m[2]) {
        const int n = m[1] - 36;
        if (n >= 0 && n < 12 && NOTE_DRUM[n] >= 0)
            hit(s, NOTE_DRUM[n], m[2]);
        else if (m[1] == SND_NOTE_TOMH || m[1] == SND_NOTE_CONGH || m[1] == SND_NOTE_SIM1 || m[1] == SND_NOTE_SIM2)
            hit(s, m[1] == SND_NOTE_TOMH ? SD_TH : m[1] == SND_NOTE_CONGH ? SD_CH : m[1] == SND_NOTE_SIM1 ? SD_S1 : SD_S2, m[2]);
    } else if (k == 0xB0 && len >= 3) {
        const int c = m[1] & 127;
        if (c == 120 || c == 123)
            all_off(s);
        else if (c == 121)
            drums_defaults(s);
        else {
            s->cc[c] = m[2] & 127;
            if (c == 84 && s->v[SD_CB].on)
                retune(s, SD_CB);                /* (the melodic cowbell: a held note follows its tune) */
        }
    }
}

/* ------------------------------------------------------------------------------------------- the sampler --- */

/* the kit pads' places (the ST-224's order: kick, snare, clap, rim, hats, crash, ghost, toms, congas, cowbell, clave,
 * shaker, second kick); the slices in the middle */
static const float PAD_PLACE[16] = {0.50f, 0.50f, 0.52f, 0.45f, 0.58f, 0.58f, 0.62f, 0.50f, 0.40f, 0.60f, 0.42f, 0.58f,
                                    0.40f, 0.62f, 0.60f, 0.50f};
#define SAMPLER_GAIN 0.7f
/* 0.15.1 (Grumo: the Break Pit's hats "rigid in velocity, very mechanical"): a recorded hit played at every level
 * sounds the same but louder or quieter. So a softer hit is darker (a low-pass from about 1.5 kHz at the softest
 * to open at the loudest), the metal (hats, crash / ride, shaker) is also shorter, and every hit is a few cents and a
 * fraction of a dB off the one before, as a player's are. (0.18.0: the metal follows its level as the other pads do,
 * and darkens less, from 3 kHz: the hats are now written with their own dynamics, and the steeper law on top lost
 * the soft ones.) These are the metal pads' tails at the loudest (ms to -40 dB; 0 none) */
/* 0.19.0 (Grumo: "the open hat on the kits is a bit loud"): the open hat's trim per kit. Measured at one level, its
 * loudest 50 ms stood 2 to 11 dB over the closed hat's; 0.71 is -3 dB, 0.63 -4 dB */
static const float OPEN_HAT[SNDK_NKITS] = {0.71f, 0.63f, 0.71f, 0.71f, 0.71f, 0.71f, 0.63f, 0.71f, 0.71f};
static const uint16_t PAD_TAIL[16] = {0, 0, 0, 0, 400, 1200, 2500, 0, 0, 0, 0, 0, 0, 0, 400, 0};

int snd_kits(int what) { return what == 0 ? SNDK_NSAMPLES : what == 1 ? SNDK_NKITS : what == 2 ? SNDK_NBREAKS : 0; }

const char *snd_kits_name(int what, int i)
{
    if (what == 0 && i >= 0 && i < SNDK_NSAMPLES)
        return SNDK_SAMPLE[i].file;
    if (what == 1 && i >= 0 && i < SNDK_NKITS)
        return SNDK_KIT_NAME[i];
    if (what == 2 && i >= 0 && i < SNDK_NBREAKS)
        return SNDK_SAMPLE[SNDK_BREAK[i]].name;
    return "";
}

int snd_kits_bpm(int slot) { return slot >= 0 && slot < SNDK_NSAMPLES ? SNDK_SAMPLE[slot].bpm : 0; }

int snd_break_slot(int b)
{
    if (b < 0)
        return -1;
    if (b < SNDK_NBREAKS)
        return SNDK_BREAK[b];
    return SND_USER0 + (b - SNDK_NBREAKS) < SND_NSLOT ? SND_USER0 + (b - SNDK_NBREAKS) : -1;
}

void snd_slot_set(snd_t *s, int slot, const snd_sample_t *d)
{
    if (slot >= 0 && slot < SND_NSLOT)
        __atomic_store_n(&s->slot[slot], d, __ATOMIC_RELEASE);
}

const snd_sample_t *snd_slot_get(const snd_t *s, int slot)
{
    return slot >= 0 && slot < SND_NSLOT ? __atomic_load_n(&s->slot[slot], __ATOMIC_ACQUIRE) : 0;
}

uint32_t snd_epoch(const snd_t *s) { return __atomic_load_n(&s->epoch, __ATOMIC_ACQUIRE); }

/* WAV files: RIFF / WAVE with a "fmt " and a "data" chunk; PCM (1) or float (3), or WAVE_FORMAT_EXTENSIBLE naming one */
typedef struct { uint32_t ch, rate, bits, fmt, data, size; } wav_t;
static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

static int wav_parse(const uint8_t *w, size_t n, wav_t *f)
{
    size_t at = 12;
    int got_fmt = 0;
    memset(f, 0, sizeof *f);
    if (!w || n < 12 || memcmp(w, "RIFF", 4) || memcmp(w + 8, "WAVE", 4))
        return -1;
    while (at + 8 <= n) {
        const uint32_t sz = rd32(w + at + 4);
        const size_t body = at + 8;
        if (!memcmp(w + at, "fmt ", 4) && sz >= 16 && body + 16 <= n) {
            f->fmt = rd16(w + body);
            f->ch = rd16(w + body + 2);
            f->rate = rd32(w + body + 4);
            f->bits = rd16(w + body + 14);
            if (f->fmt == 0xFFFEu && sz >= 26 && body + 26 <= n)
                f->fmt = rd16(w + body + 24);            /* (the subformat's first two bytes) */
            got_fmt = 1;
        } else if (!memcmp(w + at, "data", 4)) {
            f->data = (uint32_t)body;
            f->size = (uint32_t)(sz <= n - body ? sz : n - body);
            break;
        }
        if (sz > n - body)
            break;
        at = body + sz + (sz & 1u);
    }
    if (!got_fmt || !f->data || f->ch < 1 || f->ch > 8 || f->rate < 4000 || f->rate > 192000)
        return -1;
    if (!((f->fmt == 1 && (f->bits == 8 || f->bits == 16 || f->bits == 24 || f->bits == 32)) ||
          (f->fmt == 3 && (f->bits == 32 || f->bits == 64))))
        return -1;
    return 0;
}

int snd_wav_info(const uint8_t *wav, size_t len, uint32_t *frames, uint32_t *rate)
{
    wav_t f;
    if (wav_parse(wav, len, &f))
        return -1;
    *frames = f.size / (f.ch * (f.bits / 8u));
    *rate = f.rate;
    return 0;
}

static float wav_sample(const uint8_t *p, const wav_t *f)   /* one sample, -1..1 */
{
    switch (f->fmt == 3 ? f->bits + 100 : f->bits) {
    case 8: return ((float)p[0] - 128.0f) * (1.0f / 128.0f);
    case 16: return (float)(int16_t)rd16(p) * (1.0f / 32768.0f);
    case 24: return (float)((int32_t)(rd16(p) << 8 | (uint32_t)p[2] << 24) >> 8) * (1.0f / 8388608.0f);
    case 32: return (float)(int32_t)rd32(p) * (1.0f / 2147483648.0f);
    case 132: {
        float v;
        uint32_t u = rd32(p);
        memcpy(&v, &u, 4);
        return isfinite(v) ? v : 0.0f;
    }
    case 164: {
        double v;
        uint64_t u = (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32;
        memcpy(&v, &u, 8);
        return isfinite(v) ? (float)v : 0.0f;
    }
    default: return 0.0f;
    }
}

int snd_wav_decode(const uint8_t *wav, size_t len, int16_t *pcm, uint32_t frames)
{
    wav_t f;
    uint32_t n, bpf;
    if (wav_parse(wav, len, &f))
        return -1;
    bpf = f.ch * (f.bits / 8u);
    n = f.size / bpf;
    if (n > frames)
        n = frames;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *p = wav + f.data + (size_t)i * bpf;
        float x = 0.0f;
        for (uint32_t c = 0; c < f.ch; c++)
            x += wav_sample(p + c * (f.bits / 8u), &f);
        x = x / (float)f.ch * 32767.0f;
        pcm[i] = (int16_t)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : (int)lrintf(x));
    }
    return (int)n;
}

int snd_name_bpm10(const char *name)
{
    int best = 0;
    for (const char *p = name; p && *p; p++) {
        if (*p < '0' || *p > '9' || (p > name && p[-1] >= '0' && p[-1] <= '9'))
            continue;
        {
            int v = 0, d = 0, frac = 0;
            const char *q = p;
            while (*q >= '0' && *q <= '9' && v < 10000)
                v = v * 10 + (*q++ - '0');
            if (*q == '.' && q[1] >= '0' && q[1] <= '9')
                frac = q[1] - '0', d = 1;
            if (v >= 60 && v <= 200)
                best = v * 10 + (d ? frac : 0);
        }
    }
    return best;
}

int snd_guess_bpm10(uint32_t frames, uint32_t rate)
{
    const double secs = rate ? (double)frames / rate : 0.0;
    int best = 0;
    double off = 1e9;
    for (int bars = 1; bars <= 8 && secs > 0.1; bars *= 2) {
        const double bpm = bars * 240.0 / secs, o = bpm < 80.0 ? 80.0 - bpm : bpm > 160.0 ? bpm - 160.0 : 0.0;
        if (o < off)
            off = o, best = (int)lround(bpm * 10.0);
    }
    return best;
}

void snd_break_fit(snd_sample_t *d, const char *name, beat_work_t *w)
{
    beat_t b;
    d->bpm10 = (uint16_t)snd_name_bpm10(name);
    d->alt10 = 0;
    d->cut = 0;
    if (d->bpm10)
        return;
    if (!w || !beat_find(w, d->pcm, d->frames, d->rate, &b)) {
        d->bpm10 = (uint16_t)snd_guess_bpm10(d->frames, d->rate);
        d->alt10 = d->bpm10 * 2 <= 1840 ? (uint16_t)(d->bpm10 * 2) : (uint16_t)(d->bpm10 / 2);
        return;
    }
    d->cut = b.frames != d->frames;
    d->pcm += b.from;
    d->frames = b.frames;
    d->bpm10 = (uint16_t)b.bpm10;
    d->alt10 = (uint16_t)b.alt10;
}

static void sampler_defaults(snd_t *s)
{
    memset(s->lvl, 99, sizeof s->lvl);
}

/* How fast a break plays at the song's tempo. 0.23.0: one that may be a tempo or its double (a file with none in its
 * name) as the one that changes its pitch less: a 170 break read as 85 doesn't play at double speed in a 170 song. */
static float break_speed(const snd_sample_t *d, float tempo)
{
    const float a = tempo * 10.0f / (float)d->bpm10, b = d->alt10 ? tempo * 10.0f / (float)d->alt10 : a;
    return fmaxf(b, 1.0f / b) < fmaxf(a, 1.0f / a) ? b : a;
}

static void pad_hit(snd_t *s, int pad, int vel)
{
    snd_pv_t *v = &s->pv[pad];
    int slot;
    const snd_sample_t *d;
    float step;
    if (pad < 16)
        slot = SNDK_KIT[s->scc[SND_CC_KIT] % SNDK_NKITS][pad];
    else
        slot = snd_break_slot(s->scc[SND_CC_BREAK]);
    d = snd_slot_get(s, slot);
    if (!d || !d->pcm || d->frames < 2 || !d->rate) {
        v->on = 0;                               /* (not loaded yet, or no such break) */
        return;
    }
    step = (float)d->rate * s->inv;
    v->ip = 0;
    v->end = d->frames;
    if (pad >= 16) {                             /* a slice: an eighth of the break, at the song's tempo */
        const int k = pad - 16;
        v->ip = (uint32_t)((uint64_t)d->frames * (uint64_t)k / 8u);
        v->end = (uint32_t)((uint64_t)d->frames * (uint64_t)(k + 1) / 8u);
        if (d->bpm10 && s->tempo > 0.0f)
            step *= break_speed(d, s->tempo);
    }
    v->click = v->on ? v->last : 0.0f;
    v->cdec = fdec(s, 6.0f);
    v->smp = d;
    if (pad == 0 || pad == 15)                   /* (the kit's two kicks) */
        duck_hit(s, vel);
    v->slot = (uint8_t)slot;
    v->fp = 0.0f;
    v->step = step;
    v->fade = (uint32_t)(0.003f * (float)d->rate);   /* (3 ms down to the end: a slice cut mid-sound) */
    v->env = 0.0f;
    v->att = 1.0f / (0.001f * (float)s->rate);   /* (1 ms up: a slice starts mid-sound) */
    v->rel = 0;
    v->rdec = fdec(s, 12.0f);
    v->lpa = v->tdec = v->tenv = 1.0f;
    v->lpz = 0.0f;
    if (pad < 16) {
        const float l = (float)s->lvl[pad] / 99.0f;
        const float fc = PAD_TAIL[pad] ? 3000.0f * exp2f(2.7f * l) : 1500.0f * exp2f(3.7f * l);
        float r1, r2;
        s->vary = s->vary * 1664525u + 1013904223u;
        r1 = (float)(int32_t)s->vary * (1.0f / 2147483648.0f);
        s->vary = s->vary * 1664525u + 1013904223u;
        r2 = (float)(int32_t)s->vary * (1.0f / 2147483648.0f);
        v->gain = SAMPLER_GAIN * l * sqrtf(l) * (1.0f + 0.06f * r2);
        if (pad == 5)
            v->gain *= OPEN_HAT[s->scc[SND_CC_KIT] % SNDK_NKITS];
        v->step *= exp2f((PAD_TAIL[pad] ? 22.0f : 8.0f) * r1 * (1.0f / 1200.0f));
        if (fc < 0.4f * (float)s->rate)
            v->lpa = 1.0f - expf(-6.2831853f * fc * s->inv);
        if (PAD_TAIL[pad])
            v->tdec = fdec(s, (float)PAD_TAIL[pad] * (0.15f + 0.85f * l * l));
        v->pl = 1.41421356f * cosf(PAD_PLACE[pad] * 1.57079633f);
        v->pr = 1.41421356f * sinf(PAD_PLACE[pad] * 1.57079633f);
    } else {
        v->gain = SAMPLER_GAIN * (float)vel / 127.0f;
        v->pl = v->pr = 1.0f;
    }
    v->on = 1;
}

static float pad_voice(snd_pv_t *v)              /* one frame of a sounding pad, mono */
{
    const int16_t *p = v->smp->pcm;
    const float a = (float)p[v->ip], b = v->ip + 1 < v->end ? (float)p[v->ip + 1] : a;
    float x = (a + (b - a) * v->fp) * (1.0f / 32768.0f);
    uint32_t adv;
    if (v->end - v->ip < v->fade)
        x *= (float)(v->end - v->ip) / (float)v->fade;
    if (v->env < 1.0f && !v->rel)
        v->env = v->env + v->att > 1.0f ? 1.0f : v->env + v->att;
    if (v->rel) {
        v->env *= v->rdec;
        if (v->env < 1e-4f)
            v->on = 0;
    }
    if (v->lpa < 1.0f)                           /* (0.15.1) its tone and tail by level */
        x = v->lpz += v->lpa * (x - v->lpz);
    if (v->tdec < 1.0f) {
        x *= v->tenv;
        v->tenv *= v->tdec;
        if (v->tenv < 1e-4f)
            v->on = 0;
    }
    x = x * v->gain * v->env + v->click;
    v->click *= v->cdec;
    v->fp += v->step;
    adv = (uint32_t)v->fp;
    v->fp -= (float)adv;
    v->ip += adv;
    if (v->ip >= v->end)
        v->on = 0;
    v->last = x;
    return x;
}

static void sampler_midi(snd_t *s, const uint8_t *m, int len)
{
    const int k = m[0] & 0xF0;
    if (len < 3)
        return;
    if (k == 0x90 && m[2] && m[1] >= 36 && m[1] < 36 + SND_NPAD)
        pad_hit(s, m[1] - 36, m[2]);
    else if ((k == 0x80 || k == 0x90) && m[1] >= 36 && m[1] < 36 + SND_NPAD) {
        if (s->pv[m[1] - 36].on)
            s->pv[m[1] - 36].rel = 1;            /* (gate: the pad stops when let go) */
    } else if (k == 0xA0 && m[1] >= 60 && m[1] < 76)
        s->lvl[m[1] - 60] = (uint8_t)(m[2] < 1 ? 1 : m[2] > 99 ? 99 : m[2]);
    else if (k == 0xB0) {
        const int c = m[1] & 127;
        if (c == 120 || c == 123) {
            for (int i = 0; i < SND_NPAD; i++)
                if (s->pv[i].on)
                    s->pv[i].rel = 1, s->pv[i].rdec = fdec(s, 10.0f);
        } else if (c == 121)
            sampler_defaults(s);                 /* (the levels; kit, break and volume stay) */
        else {
            s->scc[c] = m[2] & 127;
            if (c == 14)
                s->tempo = 40.0f + (float)(m[2] & 127);      /* (the ST-224's: 40-167 on CC 14, 168-250 on 15) */
            else if (c == 15)
                s->tempo = 168.0f + (float)(m[2] & 127);
        }
    }
}

/* ------------------------------------------------------------------------------------ the bass (0.11.0) --- */

/* 0.26.0: a sound's own trim (SND_TRIM): 64 none, 12 dB either way, so the styles' sounds are as loud as each other
 * while Volume stays the player's */
static float sound_trim(int v) { return v == 64 ? 1.0f : exp2f((float)(v - 64) * (1.0f / 32.0f)); }

#define BASS_GAIN 0.40f
static float cb(const snd_t *s, int cc) { return (float)s->bcc[cc] * (1.0f / 127.0f); }

static void bass_defaults(snd_t *s)
{
    memset(s->bcc, 0, sizeof s->bcc);
    s->bcc[7] = 100;
    s->bcc[SND_B_CUTOFF] = 40;
    s->bcc[SND_B_RES] = 85;
    s->bcc[SND_B_ENV] = 70;
    s->bcc[SND_B_DECAY] = 45;
    s->bcc[SND_B_ACCENT] = 80;
    s->bcc[SND_B_DRIVE] = 25;
    s->bcc[SND_TRIM] = 64;
}

static void bass_on(snd_t *s, int note, int vel)
{
    snd_bass_t *b = &s->bass;
    const int slide = b->gate && b->nheld > 0, acc = vel > 120;   /* (a note still held: the 303's slide) */
    if (b->nheld < 8)
        b->held[b->nheld++] = (uint8_t)note;
    b->note = (uint8_t)note;
    b->lt = ((float)note - 69.0f) / 12.0f + 8.78136f;   /* (log2 of the frequency: log2 440 = 8.78136) */
    b->glide = 1.0f - expf(-1.0f / (0.045f * (float)s->rate));
    b->acc = (uint8_t)acc;
    b->gain = BASS_GAIN * sound_trim(s->bcc[SND_TRIM]) * (acc ? 1.0f + 0.8f * cb(s, SND_B_ACCENT) : 1.0f);
    if (acc)                                     /* the accent's sweep: it builds over accents in a row */
        b->accsw = fminf(b->accsw + 0.6f * cb(s, SND_B_ACCENT), 2.0f);
    if (!slide) {                                /* a new note: the envelopes start again (a slide keeps them) */
        b->click = b->ae > 1e-4f ? b->last : 0.0f;
        b->cdec = fdec(s, 6.0f);
        b->lf = b->lt;
        b->fe = acc ? 1.0f + 0.5f * cb(s, SND_B_ACCENT) : 1.0f;
        b->fdec = fdec(s, acc ? 200.0f : 200.0f + 2300.0f * cb(s, SND_B_DECAY));
        b->ae = 0.0f;
        b->att = 1.0f / (0.003f * (float)s->rate);
        b->adec = fdec(s, 3000.0f);
    }
    b->rel = 0.0f;
    b->gate = 1;
}

static void bass_off(snd_t *s, int note)
{
    snd_bass_t *b = &s->bass;
    int j = 0;
    for (int i = 0; i < b->nheld; i++)
        if (b->held[i] != note)
            b->held[j++] = b->held[i];
    b->nheld = (uint8_t)j;
    if (note == b->note && b->gate) {            /* (the note sounding let go: released; an earlier one, nothing) */
        b->gate = 0;
        b->rel = fdec(s, 8.0f);
    }
}

static float bass_voice(snd_t *s)                /* one frame, mono */
{
    snd_bass_t *b = &s->bass;
    float f, dt, x, fc, g, G, G2, G4, k, sig, y4, u;
    b->lf += (b->lt - b->lf) * b->glide;
    f = exp2f(b->lf);
    dt = f * s->inv;
    b->ph += dt;
    if (b->ph >= 1.0f)
        b->ph -= 1.0f;
    if (s->bcc[SND_B_WAVE] >= 64)
        x = 0.8f * sq_bl(b->ph, dt);
    else
        x = 2.0f * b->ph - 1.0f - blep(b->ph, dt);
    if (b->rel > 0.0f)                           /* the amp: attack, a slow fall while held, a quick release */
        b->ae *= b->rel;
    else if (b->att > 0.0f) {
        b->ae += b->att;
        if (b->ae >= 1.0f)
            b->ae = 1.0f, b->att = 0.0f;
    } else
        b->ae *= b->adec;
    fc = 80.0f * exp2f(5.5f * cb(s, SND_B_CUTOFF) + 4.5f * cb(s, SND_B_ENV) * b->fe + 1.5f * b->accsw);
    b->fe *= b->fdec;
    b->accsw *= 0.99986f;                        /* (about 150 ms at 48 kHz) */
    if (fc > 0.45f * (float)s->rate)
        fc = 0.45f * (float)s->rate;
    g = tanf(3.14159265f * fc * s->inv);         /* a 4-pole ladder, zero-delay feedback, the input saturating */
    G = g / (1.0f + g);
    G2 = G * G;
    G4 = G2 * G2;
    k = 3.9f * cb(s, SND_B_RES);
    sig = (G2 * G * b->st[0] + G2 * b->st[1] + G * b->st[2] + b->st[3]) / (1.0f + g);
    y4 = (G4 * x + sig) / (1.0f + k * G4);
    u = soft(x - k * y4);
    for (int i = 0; i < 4; i++) {
        const float v = (u - b->st[i]) * G, y = v + b->st[i];
        b->st[i] = y + v;
        u = y;
    }
    {
        const float dr = 1.0f + 4.0f * cb(s, SND_B_DRIVE);
        x = soft(u * (1.0f + 0.5f * k) * dr) / soft(dr);
    }
    x = x * b->ae * b->gain + b->click;
    b->click *= b->cdec;
    b->last = x;
    return x;
}

static int bass_sounding(const snd_t *s) { return s->bass.gate || s->bass.ae > 1e-4f || s->bass.att > 0.0f; }

static void bass_midi(snd_t *s, const uint8_t *m, int len)
{
    const int k = m[0] & 0xF0;
    if (len < 3)
        return;
    if (k == 0x90 && m[2])
        bass_on(s, m[1] & 127, m[2]);
    else if (k == 0x80 || k == 0x90)
        bass_off(s, m[1] & 127);
    else if (k == 0xB0) {
        const int c = m[1] & 127;
        if (c == 120 || c == 123) {
            s->bass.nheld = 0;
            s->bass.gate = 0;
            s->bass.att = 0.0f;
            s->bass.rel = fdec(s, 8.0f);
        } else if (c == 121)
            ;                                    /* (its knobs stay, as a hardware synth's would) */
        else
            s->bcc[c] = m[2] & 127;
    }
}

/* ------------------------------------------------------------------------------------ the lead (0.12.0) --- */

#define LEAD_GAIN 0.35f
static float cl(const snd_t *s, int cc) { return (float)s->lcc[cc] * (1.0f / 127.0f); }
static int third(const snd_t *s, int cc) { return s->lcc[cc] < 43 ? 0 : s->lcc[cc] < 86 ? 1 : 2; }   /* a 3-way switch */
static float bip(const snd_t *s, int cc) { return ((float)s->lcc[cc] - 64.0f) / 64.0f; }               /* a ± knob */

static void lead_defaults(snd_t *s)              /* a starting sound: two saws a touch apart, the cutoff swept */
{
    static const uint8_t D[][2] = {
        {7, 100}, {SND_L_GLIDE, 20}, {SND_L_ATTACK, 0}, {SND_L_DECAY, 60}, {SND_L_EGINT, 84}, {SND_L_LFORATE, 70},
        {SND_L_LFOINT, 64}, {SND_L_DRIVE, 20}, {SND_L_V2PITCH, 75}, {SND_L_V1SHAPE, 0}, {SND_L_V2SHAPE, 0},
        {SND_L_V1LEVEL, 110}, {SND_L_V2LEVEL, 70}, {SND_L_CUTOFF, 64}, {SND_L_RES, 40}, {SND_L_V2OCT, 40},
        {SND_L_V1WAVE, 100}, {SND_L_V2WAVE, 100}, {SND_L_LFOTGT, 100}, {SND_L_LFOWAVE, 64}, {SND_L_LFOMODE, 64},
        {SND_L_SYNC, 64}, {SND_L_EGTYPE, 64}, {SND_L_EGTGT, 0}, {SND_L_BASECUT, 70}, {SND_L_V3WAVE, 100}, {SND_L_V3OCT, 32},
        {SND_L_V3PITCH, 64}, {SND_L_V3LEVEL, 0}, {SND_L_POLES, 0}, {SND_L_KTRACK, 64}, {SND_L_GLIDEALL, 0}, {SND_TRIM, 64}};
    memset(s->lcc, 0, sizeof s->lcc);
    for (unsigned i = 0; i < sizeof D / sizeof D[0]; i++)
        s->lcc[D[i][0]] = D[i][1];
    s->lead.brange = 2;
    s->lead.rpn[0] = s->lead.rpn[1] = 127;
}

static void lead_go(snd_t *s, int note, int retrig)
{
    snd_lead_t *l = &s->lead;
    const float g = 5.0f + 495.0f * cl(s, SND_L_GLIDE) * cl(s, SND_L_GLIDE);   /* (the glide: 5-500 ms, two semitones') */
    float leap;
    l->note = (uint8_t)note;
    l->lt = ((float)note - 69.0f) / 12.0f + 8.78136f;
    if (retrig) {
        const float ams = 0.5f * exp2f(12.0f * cl(s, SND_L_ATTACK));
        l->click = l->amp > 1e-4f ? l->last : 0.0f;
        l->cdec = fdec(s, 6.0f);
        if (s->lcc[SND_L_GLIDEALL] < 64 || l->lf == 0.0f)   /* (0.26.0: or from the last note, as a Minimoog's) */
            l->lf = l->lt;
        l->stage = 1;
        l->egr = 1.0f / (ams * 0.001f * (float)s->rate);
        l->lph = 0.0f;
        l->lfo_done = 0;
    }
    /* 0.29.0: a steady slide, as a Minimoog's: g for every two semitones. A wide leap takes 3.2 g at most, so that a short
     * note still arrives; the end is rounded off a little */
    leap = 12.0f * fabsf(l->lt - l->lf);
    l->glide = (leap > 6.4f ? leap / 3.2f : 2.0f) / (12.0f * g * 0.001f * (float)s->rate);
    l->ease = 1.0f / ((g < 48.0f ? 0.25f * g : 12.0f) * 0.001f * (float)s->rate);
}

static void lead_on(snd_t *s, int note, int vel)
{
    snd_lead_t *l = &s->lead;
    const int legato = l->gate && l->nheld > 0;  /* (a note still held: glide there, the envelope going on) */
    if (l->nheld < 8)
        l->held[l->nheld++] = (uint8_t)note;
    l->vel = (0.6f + 0.4f * (float)vel / 127.0f) * (vel >= 122 ? 1.4f : 1.0f);
    lead_go(s, note, !legato);
    l->gate = 1;
}

static void lead_off(snd_t *s, int note)
{
    snd_lead_t *l = &s->lead;
    int j = 0;
    for (int i = 0; i < l->nheld; i++)
        if (l->held[i] != note)
            l->held[j++] = l->held[i];
    l->nheld = (uint8_t)j;
    if (note != l->note || !l->gate)
        return;
    if (l->nheld)                                /* last-note priority: back to the one still held, gliding */
        lead_go(s, l->held[l->nheld - 1], 0);
    else
        l->gate = 0;
}

static float lead_osc(int wave, float ph, float dt, float shape)   /* 0 square, 1 triangle, 2 saw; -1..1 */
{
    if (wave == 0) {
        const float pw = 0.5f - 0.45f * shape;
        float h = ph + 1.0f - pw;
        if (h >= 1.0f)
            h -= 1.0f;
        return (ph < pw ? 1.0f : -1.0f) + blep(ph, dt) - blep(h, dt);
    }
    if (wave == 1) {                             /* a triangle, folded back on itself as the shape rises */
        float x = (4.0f * fabsf(ph - 0.5f) - 1.0f) * (1.0f + 3.0f * shape);
        for (int i = 0; i < 4 && (x > 1.0f || x < -1.0f); i++)
            x = x > 1.0f ? 2.0f - x : -2.0f - x;
        return x;
    }
    {
        float p2 = ph + 0.5f;                    /* a saw, with a second half a cycle on as the shape rises */
        if (p2 >= 1.0f)
            p2 -= 1.0f;
        return (1.0f - 0.5f * shape) * (2.0f * ph - 1.0f - blep(ph, dt)) + 0.5f * shape * (2.0f * p2 - 1.0f - blep(p2, dt));
    }
}

static float lead_voice(snd_t *s)
{
    snd_lead_t *l = &s->lead;
    const int type = third(s, SND_L_EGTYPE), etgt = third(s, SND_L_EGTGT), ltgt = third(s, SND_L_LFOTGT);
    const float ei = bip(s, SND_L_EGINT), li = bip(s, SND_L_LFOINT);
    float lfo, p1, p2, dt1, dt2, o1, o2, o3 = 0.0f, x, fc, g, k, sh1, sh2;
    /* the envelope: attack, then hold while the gate is (A/G/D) or fall (A/D, and gate's own) */
    if (l->stage == 1) {
        l->eg += l->egr;
        if (l->eg >= 1.0f) {
            l->eg = 1.0f;
            l->stage = type == 1 && l->gate ? 2 : 3;
            l->egr = fdec(s, 5.0f * exp2f(10.0f * cl(s, SND_L_DECAY)));
        }
    } else if (l->stage == 2) {
        if (!l->gate)
            l->stage = 3;
    } else if (l->stage == 3) {
        l->eg *= l->egr;
        if (l->eg < 1e-5f)
            l->eg = 0.0f, l->stage = 0;
    }
    if (type == 0)                               /* (gate: the amp follows the key, 2 ms up, 5 ms down) */
        l->amp += ((l->gate ? 1.0f : 0.0f) - l->amp) * (l->gate ? 0.01f : 0.004f) * 48000.0f * s->inv;
    else
        l->amp = l->eg;
    /* the LFO */
    {
        const float hz = 0.05f * exp2f(9.0f * cl(s, SND_L_LFORATE)) * (third(s, SND_L_LFOMODE) == 2 ? 12.0f : 1.0f);
        const int w = third(s, SND_L_LFOWAVE);
        if (!l->lfo_done) {
            l->lph += hz * s->inv;
            if (l->lph >= 1.0f) {
                if (third(s, SND_L_LFOMODE) == 0)
                    l->lph = 0.9999f, l->lfo_done = 1;   /* (one-shot: a cycle from the note, then held) */
                else
                    l->lph -= 1.0f;
            }
        }
        lfo = w == 0 ? (l->lph < 0.5f ? 1.0f : -1.0f) : w == 1 ? 4.0f * fabsf(l->lph - 0.5f) - 1.0f : 1.0f - 2.0f * l->lph;
    }
    /* the pitches (log2 Hz): the glide, the bend, the envelope and the LFO where they point */
    p1 = (l->lt - l->lf) * l->ease;
    l->lf += p1 > l->glide ? l->glide : p1 < -l->glide ? -l->glide : p1;
    p1 = l->lf + l->bend / 12.0f;
    if (etgt == 2)
        p1 += ei * fabsf(ei) * 2.0f * l->eg;
    if (ltgt == 2)
        p1 += li * fabsf(li) * lfo;
    {                                            /* (0.27.0) the mod wheel: a vibrato of its own, 5.6 Hz, up to 70 cents */
        const float w = cl(s, SND_L_MOD);
        l->vib += (w * sqrtf(w) * (70.0f / 1200.0f) - l->vib) * (40.0f * s->inv);   /* (25 ms: no steps) */
        if (l->vib > 1e-5f) {
            const float t = l->vph < 0.5f ? 4.0f * l->vph - 1.0f : 3.0f - 4.0f * l->vph;
            p1 += l->vib * t * (1.5f - 0.5f * t * t);
            l->vph += 5.6f * s->inv;
            if (l->vph >= 1.0f)
                l->vph -= 1.0f;
        } else
            l->vph = 0.25f;                      /* (from the note's own pitch) */
    }
    {
        const float d = bip(s, SND_L_V2PITCH);
        p2 = p1 + (float)((s->lcc[SND_L_V2OCT] * 4) / 128 - 1) + d * d * d;   /* (16' 8' 4' 2'; ±1 octave, fine near the middle) */
        if (etgt == 1)
            p2 += ei * fabsf(ei) * 2.0f * l->eg;
    }
    dt1 = exp2f(p1) * s->inv;
    dt2 = exp2f(p2) * s->inv;
    if (dt1 > 0.45f)
        dt1 = 0.45f;
    if (dt2 > 0.45f)
        dt2 = 0.45f;
    sh1 = cl(s, SND_L_V1SHAPE);
    sh2 = cl(s, SND_L_V2SHAPE);
    if (ltgt == 1) {
        sh1 = fminf(1.0f, fmaxf(0.0f, sh1 + 0.5f * li * lfo));
        sh2 = fminf(1.0f, fmaxf(0.0f, sh2 + 0.5f * li * lfo));
    }
    l->ph1 += dt1;
    if (l->ph1 >= 1.0f) {
        l->ph1 -= 1.0f;
        if (third(s, SND_L_SYNC) == 2)
            l->ph2 = l->ph1 * dt2 / dt1;         /* (sync: VCO 2 starts again with VCO 1) */
    }
    l->ph2 += dt2;
    if (l->ph2 >= 1.0f)
        l->ph2 -= 1.0f;
    {
        const int w1 = third(s, SND_L_V1WAVE), w2 = third(s, SND_L_V2WAVE);   /* (VCO 1: square, tri, saw; VCO 2: noise, tri, saw) */
        o1 = lead_osc(w1, l->ph1, dt1, sh1);
        if (w2 == 0) {
            l->nz += (white(s) - l->nz) * (1.0f - 0.95f * sh2);
            o2 = l->nz;
        } else
            o2 = lead_osc(w2, l->ph2, dt2, sh2);
        if (third(s, SND_L_SYNC) == 0)
            o2 *= o1;                            /* (ring) */
    }
    if (s->lcc[SND_L_V3LEVEL]) {                 /* (0.26.0) VCO 3: -3 to +2 octaves in sixths, and its own fine pitch */
        const float d = bip(s, SND_L_V3PITCH);
        float dt3 = exp2f(p1 + (float)(s->lcc[SND_L_V3OCT] * 6 / 128 - 3) + d * d * d) * s->inv;
        if (dt3 > 0.45f)
            dt3 = 0.45f;
        l->ph3 += dt3;
        if (l->ph3 >= 1.0f)
            l->ph3 -= 1.0f;
        o3 = lead_osc(third(s, SND_L_V3WAVE), l->ph3, dt3, 0.0f);
    }
    x = 0.7f * (cl(s, SND_L_V1LEVEL) * o1 + cl(s, SND_L_V2LEVEL) * o2 + cl(s, SND_L_V3LEVEL) * o3);
    /* the filter: 2-pole or 4-pole, the cutoff with its key tracking (half, unless set), the core's moves around it, the
     * envelope and the LFO */
    {
        float oct = 4.32193f + (10.0f / 127.0f) * ((float)s->lcc[SND_L_BASECUT] + (float)s->lcc[SND_L_CUTOFF] - 64.0f) +
                    (float)s->lcc[SND_L_KTRACK] * (1.0f / 128.0f) * (l->lf - 8.03136f);   /* (20 Hz up; C4 the middle) */
        if (etgt == 0)
            oct += ei * 5.0f * l->eg;
        if (ltgt == 0)
            oct += li * 3.0f * lfo;
        fc = exp2f(oct);
    }
    if (fc > 0.45f * (float)s->rate)
        fc = 0.45f * (float)s->rate;
    g = tanf(3.14159265f * fc * s->inv);
    if (s->lcc[SND_L_POLES] < 64) {
        float a1, a2, a3, v1, v2, v3;
        k = 2.0f * (1.0f - 0.97f * cl(s, SND_L_RES));
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        v3 = x - l->f.ic2;
        v1 = a1 * l->f.ic1 + a2 * v3;
        v2 = l->f.ic2 + a2 * l->f.ic1 + a3 * v3;
        l->f.ic1 = 2.0f * v1 - l->f.ic1;
        l->f.ic2 = 2.0f * v2 - l->f.ic2;
        x = v2;
    } else {                                     /* (0.26.0) a 4-pole ladder, as the Hades-style bass's */
        const float G = g / (1.0f + g), G2 = G * G;
        float u, sig = (G2 * G * l->st[0] + G2 * l->st[1] + G * l->st[2] + l->st[3]) * (1.0f - G);
        k = 3.8f * cl(s, SND_L_RES);
        u = soft(x - k * (G2 * G2 * x + sig) / (1.0f + k * G2 * G2));
        for (int i = 0; i < 4; i++) {
            const float v = (u - l->st[i]) * G, y = v + l->st[i];
            l->st[i] = y + v;
            u = y;
        }
        x = u * (1.0f + 0.5f * k);
    }
    {
        const float dr = 1.0f + 5.0f * cl(s, SND_L_DRIVE);
        x = soft(x * dr) / soft(dr);
    }
    x = x * l->amp * l->vel * LEAD_GAIN * sound_trim(s->lcc[SND_TRIM]) + l->click;
    l->click *= l->cdec;
    l->last = x;
    return x;
}

static int lead_sounding(const snd_t *s) { return s->lead.gate || s->lead.stage || s->lead.amp > 1e-4f; }

static void lead_midi(snd_t *s, const uint8_t *m, int len)
{
    snd_lead_t *l = &s->lead;
    const int k = m[0] & 0xF0;
    if (len < 3)
        return;
    if (k == 0x90 && m[2])
        lead_on(s, m[1] & 127, m[2]);
    else if (k == 0x80 || k == 0x90)
        lead_off(s, m[1] & 127);
    else if (k == 0xE0)
        l->bend = (float)((m[1] & 127) | (m[2] & 127) << 7) / 8192.0f - 1.0f, l->bend *= (float)l->brange;
    else if (k == 0xB0) {
        const int c = m[1] & 127;
        if (c == 120 || c == 123) {
            l->nheld = 0;
            l->gate = 0;
            l->stage = 3;
            l->egr = fdec(s, 10.0f);
        } else if (c == 101 || c == 100)
            l->rpn[c == 100] = m[2] & 127;
        else if (c == 6 && !l->rpn[0] && !l->rpn[1])   /* RPN 0: the bend range, in semitones */
            l->brange = (uint8_t)(m[2] < 1 ? 1 : m[2] > 24 ? 24 : m[2]);
        else if (c != 121 && c != 38)
            s->lcc[c] = m[2] & 127;
    }
}

/* -------------------------------------------------------------------------------------- the FM (0.13.0) --- */

/* The DX7's model, after Music Synthesizer for Android (Google, Apache-2.0; as Dexed uses it): levels in 1/256 octave
 * (0.0235 dB), 3840 the loudest, an operator's amplitude 2^(level / 256 - 14), so at its loudest a modulator moves its
 * carrier's phase by two cycles. Each algorithm's operators, OP6 first: bits 0-1 the bus it writes (0 the output, 1
 * or 2 a bus), 4 adds to it, bits 4-5 the bus it reads, 6 and 7 its feedback. */
static const uint8_t FM_ALG[32][6] = {
    {0xc1, 0x11, 0x11, 0x14, 0x01, 0x14}, {0x01, 0x11, 0x11, 0x14, 0xc1, 0x14}, {0xc1, 0x11, 0x14, 0x01, 0x11, 0x14},
    {0xc1, 0x11, 0x94, 0x01, 0x11, 0x14}, {0xc1, 0x14, 0x01, 0x14, 0x01, 0x14}, {0xc1, 0x94, 0x01, 0x14, 0x01, 0x14},
    {0xc1, 0x11, 0x05, 0x14, 0x01, 0x14}, {0x01, 0x11, 0xc5, 0x14, 0x01, 0x14}, {0x01, 0x11, 0x05, 0x14, 0xc1, 0x14},
    {0x01, 0x05, 0x14, 0xc1, 0x11, 0x14}, {0xc1, 0x05, 0x14, 0x01, 0x11, 0x14}, {0x01, 0x05, 0x05, 0x14, 0xc1, 0x14},
    {0xc1, 0x05, 0x05, 0x14, 0x01, 0x14}, {0xc1, 0x05, 0x11, 0x14, 0x01, 0x14}, {0x01, 0x05, 0x11, 0x14, 0xc1, 0x14},
    {0xc1, 0x11, 0x02, 0x25, 0x05, 0x14}, {0x01, 0x11, 0x02, 0x25, 0xc5, 0x14}, {0x01, 0x11, 0x11, 0xc5, 0x05, 0x14},
    {0xc1, 0x14, 0x14, 0x01, 0x11, 0x14}, {0x01, 0x05, 0x14, 0xc1, 0x14, 0x14}, {0x01, 0x14, 0x14, 0xc1, 0x14, 0x14},
    {0xc1, 0x14, 0x14, 0x14, 0x01, 0x14}, {0xc1, 0x14, 0x14, 0x01, 0x14, 0x04}, {0xc1, 0x14, 0x14, 0x14, 0x04, 0x04},
    {0xc1, 0x14, 0x14, 0x04, 0x04, 0x04}, {0xc1, 0x05, 0x14, 0x01, 0x14, 0x04}, {0x01, 0x05, 0x14, 0xc1, 0x14, 0x04},
    {0x04, 0xc1, 0x11, 0x14, 0x01, 0x14}, {0xc1, 0x14, 0x01, 0x14, 0x04, 0x04}, {0x04, 0xc1, 0x11, 0x14, 0x04, 0x04},
    {0xc1, 0x14, 0x04, 0x04, 0x04, 0x04}, {0xc4, 0x04, 0x04, 0x04, 0x04, 0x04}};
static const uint8_t FM_VEL[64] = {0,   70,  86,  97,  106, 114, 121, 126, 132, 138, 142, 148, 152, 156, 160, 163,
                                   166, 170, 173, 174, 178, 181, 184, 186, 189, 190, 194, 196, 198, 200, 202, 205,
                                   206, 209, 211, 214, 216, 218, 220, 222, 224, 225, 227, 229, 230, 232, 233, 235,
                                   237, 238, 240, 241, 242, 243, 244, 246, 246, 248, 249, 250, 251, 252, 253, 254};
static const uint8_t FM_EXPSCALE[33] = {0,  1,  2,  3,  4,  5,  6,  7,   8,   9,   11,  14,  16,  19,  23,  27, 33,
                                        39, 47, 56, 66, 80, 94, 112, 133, 158, 187, 224, 255, 255, 255, 255, 255};
static const int8_t FM_PEGLEVEL[100] = {
    -128, -116, -104, -95, -85, -76, -68, -61, -56, -52, -49, -46, -43, -41, -39, -37, -35, -33, -32, -31,
    -30,  -29,  -28,  -27, -26, -25, -24, -23, -22, -21, -20, -19, -18, -17, -16, -15, -14, -13, -12, -11,
    -10,  -9,   -8,   -7,  -6,  -5,  -4,  -3,  -2,  -1,  0,   1,   2,   3,   4,   5,   6,   7,   8,   9,
    10,   11,   12,   13,  14,  15,  16,  17,  18,  19,  20,  21,  22,  23,  24,  25,  26,  27,  28,  29,
    30,   31,   32,   33,  34,  35,  38,  40,  43,  46,  49,  53,  58,  65,  73,  82,  92,  103, 115, 127};
static const uint8_t FM_PEGRATE[100] = {
    1,  2,  3,  3,  4,  4,  5,  5,  6,  6,  7,  7,  8,  8,  9,  9,  10,  10,  11,  11,  12,  12,  13,  13,  14,
    14, 15, 16, 16, 17, 18, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28,  30,  31,  33,  34,  36,  37,  38,  39,
    41, 42, 44, 46, 47, 49, 51, 53, 54, 56, 58, 60, 62, 64, 66, 68, 70,  72,  74,  76,  79,  82,  85,  88,  91,
    94, 98, 102, 106, 110, 115, 120, 125, 130, 135, 141, 147, 153, 159, 165, 171, 178, 185, 193, 202, 211, 232, 243, 254, 255};
static const uint8_t FM_PMS[8] = {0, 10, 20, 33, 55, 92, 153, 255};
static const float FM_AMS[4] = {0.0f, 0.2588f, 0.4274f, 1.0f};
#define FM_GAIN 0.22f
/* 0.20.0: each program's trim, dB, so the bank's programs play at about one level (they were up to 23 dB apart, and
 * "Program follows the style" jumped with them). Set from each one's loudest 200 ms (BS.1770 weighting, C3 G3 C4 E4 at
 * velocity 100), the chord programs' 2 dB lower, a quarter of the way short for a pluck (they measure quieter than
 * they sound), none so far that its peak passes -5 dBFS, a slow one a little louder (a short note never gets to its
 * full level). To be finished by ear: change them here. The app's sounds
 * only: the voices themselves, and the Volca FM's .syx made from them, stay as they are. */
static const float FM_TRIM[SNDFM_NVOICE] = {
     -6.0f, /*  0 Dilla EP */     -2.5f, /*  1 NJS EP */        1.5f, /*  2 Funk Clav */     6.5f, /*  3 Muted Clav */
      1.5f, /*  4 Blaxp Wah */    -4.0f, /*  5 BombSq Brs */    7.0f, /*  6 BoomBp Brs */    2.5f, /*  7 NeptClubBr */
     -5.5f, /*  8 GoGo Brass */    2.0f, /*  9 Mpls Stab */    -1.5f, /* 10 GFunk Bell */   -1.5f, /* 11 Dark Bell */
      0.0f, /* 12 Trap Pluck */    0.0f, /* 13 Detrt Bell */   -4.0f, /* 14 Sonar Ping */   -2.5f, /* 15 Dusty Bell */
      7.0f, /* 16 Glitch FM */     0.0f, /* 17 Madlib Org */   -2.0f, /* 18 WuTang Pno */   -3.5f, /* 19 Horror Pno */
      2.5f, /* 20 ElectroStb */    2.0f, /* 21 Rave Stab */     1.5f, /* 22 DubTch Chd */    6.0f, /* 23 Vox Chop */
      2.0f, /* 24 Kraftw Arp */    5.0f, /* 25 Italo Arp */     6.5f, /* 26 Chip Sqr */     -0.5f, /* 27 Warp Arp */
      2.5f, /* 28 Timb Koto */    -2.5f, /* 29 LA Harp */      -3.0f, /* 30 Cold Glass */    5.5f, /* 31 Melodica */
};

void snd_dx7_unpack(snd_dx7_t *p, const uint8_t *b)
{
    for (int k = 0; k < 6; k++) {                /* (17 bytes an operator, OP6 first) */
        const uint8_t *o = b + 17 * k;
        for (int i = 0; i < 4; i++)
            p->r[k][i] = (uint8_t)(o[i] > 99 ? 99 : o[i]), p->l[k][i] = (uint8_t)(o[4 + i] > 99 ? 99 : o[4 + i]);
        p->bp[k] = (uint8_t)(o[8] > 99 ? 99 : o[8]);
        p->ld[k] = (uint8_t)(o[9] > 99 ? 99 : o[9]);
        p->rd[k] = (uint8_t)(o[10] > 99 ? 99 : o[10]);
        p->lc[k] = o[11] & 3;
        p->rc[k] = (o[11] >> 2) & 3;
        p->rs[k] = o[12] & 7;
        p->det[k] = (uint8_t)((o[12] >> 3) & 15) > 14 ? 14 : (o[12] >> 3) & 15;
        p->ams[k] = o[13] & 3;
        p->kvs[k] = (o[13] >> 2) & 7;
        p->ol[k] = (uint8_t)(o[14] > 99 ? 99 : o[14]);
        p->mode[k] = o[15] & 1;
        p->coarse[k] = (o[15] >> 1) & 31;
        p->fine[k] = (uint8_t)(o[16] > 99 ? 99 : o[16]);
    }
    for (int i = 0; i < 4; i++)
        p->pr[i] = (uint8_t)(b[102 + i] > 99 ? 99 : b[102 + i]), p->pl[i] = (uint8_t)(b[106 + i] > 99 ? 99 : b[106 + i]);
    p->alg = b[110] & 31;
    p->fb = b[111] & 7;
    p->oks = (b[111] >> 3) & 1;
    p->lspeed = (uint8_t)(b[112] > 99 ? 99 : b[112]);
    p->ldelay = (uint8_t)(b[113] > 99 ? 99 : b[113]);
    p->lpmd = (uint8_t)(b[114] > 99 ? 99 : b[114]);
    p->lamd = (uint8_t)(b[115] > 99 ? 99 : b[115]);
    p->lsync = b[116] & 1;
    p->lwave = (uint8_t)(((b[116] >> 1) & 7) > 5 ? 5 : (b[116] >> 1) & 7);
    p->lpms = (b[116] >> 4) & 7;
    p->trans = (uint8_t)(b[117] > 48 ? 48 : b[117]);
}

static float fexp2(float x)                      /* 2^x (x above -100), to about 1e-4 */
{
    union { float f; int32_t i; } u;
    float fi, f;
    if (x < -100.0f)
        return 0.0f;
    fi = floorf(x);
    f = x - fi;
    u.i = ((int32_t)fi + 127) << 23;
    return u.f * (1.0f + f * (0.6951786f + f * (0.2262203f + f * 0.0782133f)));
}

static float trim_gain(float db)                 /* (0.20.0) a program's trim as a factor */
{
    return fexp2(db * 0.166096f);                /* (6.02 dB a doubling) */
}

static float fsin(const snd_t *s, uint32_t ph)  /* sin(2 pi ph / 2^32) */
{
    const uint32_t i = ph >> 22;
    const float a = s->sint[i], fr = (float)(ph & 0x3FFFFFu) * (1.0f / 4194304.0f);
    return a + (s->sint[i + 1] - a) * fr;
}

static int fm_scaleout(int ol)                   /* an output level 0-99 to its log scale (0-127) */
{
    static const uint8_t lo[20] = {0, 5, 9, 13, 17, 20, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 42, 43, 45, 46};
    return ol < 0 ? 0 : ol >= 20 ? 28 + ol : lo[ol];
}

static int fm_curve(int group, int depth, int curve)
{
    int v = curve == 0 || curve == 3 ? (group * depth * 329) >> 12
                                     : (FM_EXPSCALE[group > 32 ? 32 : group] * depth * 329) >> 15;
    return curve < 2 ? -v : v;
}

static void fm_stage(const snd_t *s, snd_fmv_t *v, int k, int st)   /* an operator's envelope to stage st */
{
    v->st[k] = (uint8_t)st;
    if (st < 4) {
        int q, t = (fm_scaleout(v->el[k][st]) >> 1) * 64 + (int)v->olv[k] - 4256;
        v->tg[k] = (float)(t < 16 ? 16 : t);
        v->up[k] = v->tg[k] > v->lv[k];
        q = ((v->er[k][st] * 41) >> 6) + v->qrs[k];
        if (q > 63)
            q = 63;
        v->rt[k] = (float)(4 + (q & 3)) * ldexpf(1.0f, (q >> 2) - 14) * (44100.0f * s->inv);
    }
}

static void fm_pstage(const snd_t *s, snd_fmv_t *v, int st)          /* the pitch envelope to stage st */
{
    v->ps = (uint8_t)st;
    if (st < 4) {
        v->pt = (float)FM_PEGLEVEL[v->pl[st]] * (1.0f / 32.0f);
        v->prt = (float)FM_PEGRATE[v->pr[st]] * (1.0f / 21.3f) * s->inv;
    }
}

/* A voice starts: p's program, its pitch moved by trans semitones, and the attack and decay rates moved (the Volca's
 * knobs: 64 the program's own; [0] the modulators' attack, [1] their decay, [2] [3] the carriers') */
static void fm_start(snd_t *s, snd_fmv_t *v, const snd_dx7_t *p, int note, int vel, int trans, const uint8_t ad[4],
                     int alg)
{
    const uint8_t *fl = FM_ALG[alg & 31];
    int n = note + (int)p->trans - 24 + trans, x;
    float lf;
    n = n < 0 ? 0 : n > 127 ? 127 : n;
    lf = 8.78136f + ((float)n - 69.0f) / 12.0f;  /* (log2 of the note's frequency) */
    if (v->on && v->last != 0.0f)                /* (a voice taken while it sounds: its step fades out) */
        v->click += v->last;
    v->cdec = fdec(s, 4.0f);
    v->alg = (uint8_t)(alg & 31);
    v->fbs = (uint8_t)(p->fb ? 8 - p->fb : 16);
    v->car = 0;
    x = n / 3 - 7;
    x = x < 0 ? 0 : x > 31 ? 31 : x;
    for (int k = 0; k < 6; k++) {
        const int car = (fl[k] & 3) == 0, off = n - p->bp[k] - 17;
        int o = fm_scaleout(p->ol[k]) + (off >= 0 ? fm_curve((off + 1) / 3, p->rd[k], p->rc[k])
                                                  : fm_curve(-(off - 1) / 3, p->ld[k], p->lc[k]));
        float lfk;
        o = (o > 127 ? 127 : o < 0 ? 0 : o) << 5;
        o += ((p->kvs[k] * ((int)FM_VEL[(vel > 127 ? 127 : vel < 0 ? 0 : vel) >> 1] - 239) + 7) >> 3) * 16;
        v->olv[k] = (float)(o < 0 ? 0 : o);
        if (car)
            v->car |= (uint8_t)(1u << k);
        if (p->mode[k])                          /* (fixed: 1, 10, 100 or 1000 Hz, fine up a decade) */
            lfk = 3.321928f * ((float)(p->coarse[k] & 3) + (float)p->fine[k] * 0.01f);
        else {
            const float dr = 0.0209f * expf(-0.396f * lf) / 7.0f;
            lfk = lf + dr * lf * (float)(p->det[k] - 7) + log2f(p->coarse[k] ? (float)p->coarse[k] : 0.5f) +
                  log2f(1.0f + 0.01f * (float)p->fine[k]);
        }
        v->inc[k] = exp2f(lfk) * s->inv * 4294967296.0f;
        if (p->oks || !v->on)
            v->ph[k] = 0;
        for (int i = 0; i < 4; i++) {
            int r = p->r[k][i];
            if (i == 0)                          /* (the knobs: higher a slower attack, a longer decay) */
                r -= (ad[car ? 2 : 0] - 64) * 3 / 4;
            else
                r -= (ad[car ? 3 : 1] - 64) * 3 / 4;
            v->er[k][i] = (uint8_t)(r < 0 ? 0 : r > 99 ? 99 : r);
            v->el[k][i] = p->l[k][i];
        }
        v->ams[k] = p->ams[k];
        v->lv[k] = 0.0f;
    }
    for (int k = 0; k < 6; k++) {                /* (rate scaling: higher notes faster) */
        v->qrs[k] = (uint8_t)((p->rs[k] * x) >> 3);
        fm_stage(s, v, k, 0);
    }
    memcpy(v->pr, p->pr, 4);
    memcpy(v->pl, p->pl, 4);
    v->pe = (float)FM_PEGLEVEL[p->pl[3]] * (1.0f / 32.0f);
    fm_pstage(s, v, 0);
    v->fb0 = v->fb1 = 0.0f;
    v->note = (uint8_t)note;
    v->down = 1;
    v->on = 1;
}

static void fm_release(const snd_t *s, snd_fmv_t *v)
{
    v->down = 0;
    for (int k = 0; k < 6; k++)
        fm_stage(s, v, k, 3);
    fm_pstage(s, v, 3);
}

/* One frame of a voice, mono: pm the pitch modulation (octaves), am the amplitude modulation (1/256 octave, before
 * each operator's sensitivity) */
static float fm_voice(snd_t *s, snd_fmv_t *v, float pm, float am)
{
    const uint8_t *fl = FM_ALG[v->alg];
    float bus[3] = {0.0f, 0.0f, 0.0f}, fac, x, loud = 0.0f;
    if (v->ps < 3 || (v->ps < 4 && !v->down)) {   /* the pitch envelope */
        if (v->pe < v->pt) {
            v->pe += v->prt;
            if (v->pe >= v->pt)
                v->pe = v->pt, fm_pstage(s, v, v->ps + 1);
        } else {
            v->pe -= v->prt;
            if (v->pe <= v->pt)
                v->pe = v->pt, fm_pstage(s, v, v->ps + 1);
        }
    }
    pm += v->pe;
    fac = pm != 0.0f ? fexp2(pm) : 1.0f;
    for (int k = 0; k < 6; k++) {
        const int f = fl[k], ob = f & 3, ib = (f >> 4) & 3;
        float lv, g, mod, y;
        if (v->st[k] < 3 || (v->st[k] < 4 && !v->down)) {   /* the envelope */
            if (v->up[k]) {
                if (v->lv[k] < 1716.0f)
                    v->lv[k] = 1716.0f;
                v->lv[k] += floorf(17.0f - v->lv[k] * (1.0f / 256.0f)) * v->rt[k];
                if (v->lv[k] >= v->tg[k])
                    v->lv[k] = v->tg[k], fm_stage(s, v, k, v->st[k] + 1);
            } else {
                v->lv[k] -= v->rt[k];
                if (v->lv[k] <= v->tg[k])
                    v->lv[k] = v->tg[k], fm_stage(s, v, k, v->st[k] + 1);
            }
        }
        lv = v->lv[k] - am * FM_AMS[v->ams[k]];
        if ((v->car >> k) & 1 && lv > loud)
            loud = lv;
        g = fexp2(lv * (1.0f / 256.0f) - 14.0f);
        if ((f & 0xc0) == 0xc0 && v->fbs < 16)
            mod = (v->fb0 + v->fb1) * ldexpf(0.5f, -(int)v->fbs);
        else
            mod = ib ? bus[ib] : 0.0f;
        y = g * fsin(s, v->ph[k] + (uint32_t)(int64_t)(mod * 4294967296.0f));
        v->ph[k] += (uint32_t)(int64_t)(v->inc[k] * fac);   /* (modulo a cycle, even above the rate) */
        if (f & 0x80)
            v->fb0 = v->fb1, v->fb1 = y;
        bus[ob] = (f & 4) ? bus[ob] + y : y;
    }
    x = bus[0] * 0.5f * FM_GAIN * v->trim + v->click;
    v->click *= v->cdec;
    v->last = x;
    if (!v->down && loud < 1100.0f && fabsf(v->click) < 1e-5f)   /* (let go and faded: free) */
        v->on = 0, v->last = 0.0f, v->click = 0.0f;
    return x;
}

static void fm_lfo_rate(snd_t *s, int c, int speed, int delay)
{
    snd_fmp_t *f = &s->fm.pt[c];
    int r = speed == 0 ? 1 : (165 * speed) >> 6, a = 99 - delay;
    r *= r < 160 ? 11 : 11 + ((r - 160) >> 4);
    f->linc = (uint32_t)(25190424.0f * (float)r * s->inv);
    if (a >= 99)
        f->ldinc = 2.0f;
    else {
        a = (16 + (a & 15)) << (1 + (a >> 4));
        f->ldinc = 25190424.0f * (float)a * s->inv * (1.0f / 4294967296.0f);
    }
}

static int fmcc(const snd_t *s, int c, int cc, int own)   /* a part's knob sent (0-127 to 0-99), else the program's own */
{
    return s->fcc[c][cc] == 255 ? own : s->fcc[c][cc] * 99 / 127;
}

static void fm_program(snd_t *s, int c, int prog)   /* (the knobs that replace a program's values: its own again) */
{
    snd_fmp_t *f = &s->fm.pt[c];
    s->fcc[c][SND_F_LFORATE] = s->fcc[c][SND_F_LFOPITCH] = s->fcc[c][SND_F_ALGO] = 255;
    f->prog = (uint8_t)(prog % SNDFM_NVOICE);
    snd_dx7_unpack(&f->p, SNDFM_BANK[f->prog]);
    fm_lfo_rate(s, c, fmcc(s, c, SND_F_LFORATE, f->p.lspeed), f->p.ldelay);
}

static void fm_defaults(snd_t *s)
{
    memset(s->fcc, 255, sizeof s->fcc);
    for (int c = 0; c < 16; c++) {
        uint8_t *k = s->fcc[c];
        k[7] = 100;
        k[SND_F_WHEEL] = 0;
        k[SND_F_TRANSPOSE] = k[SND_F_MATTACK] = k[SND_F_MDECAY] = k[SND_F_CATTACK] = k[SND_F_CDECAY] = k[SND_TRIM] = 64;
        s->fm.pt[c].lrand = 0x55;
        fm_program(s, c, 0);
    }
}

static void fm_on(snd_t *s, int c, int note, int vel)
{
    snd_fm_t *f = &s->fm;
    snd_fmp_t *pt = &f->pt[c];
    snd_fmv_t *v = NULL;
    const uint8_t *k = s->fcc[c], ad[4] = {k[SND_F_MATTACK], k[SND_F_MDECAY], k[SND_F_CATTACK], k[SND_F_CDECAY]};
    int tr = ((int)k[SND_F_TRANSPOSE] - 64) * 36 / 63, alg = k[SND_F_ALGO] == 255 ? pt->p.alg : k[SND_F_ALGO] / 4;
    for (int i = 0; i < SND_FM_NV && !v; i++)   /* the part's same note again, else a free voice, else the quietest */
        if (f->v[i].on && f->v[i].ch == c && f->v[i].note == note)   /* let go, else the oldest */
            v = &f->v[i];
    for (int i = 0; i < SND_FM_NV && !v; i++)
        if (!f->v[i].on)
            v = &f->v[i];
    if (!v) {
        float q = 1e9f;
        for (int i = 0; i < SND_FM_NV; i++) {
            float l = 0.0f;
            for (int o = 0; o < 6; o++)
                if ((f->v[i].car >> o) & 1 && f->v[i].lv[o] > l)
                    l = f->v[i].lv[o];
            if (!f->v[i].down && l < q)
                q = l, v = &f->v[i];
        }
    }
    if (!v) {
        v = &f->v[0];
        for (int i = 1; i < SND_FM_NV; i++)
            if (f->v[i].age < v->age)
                v = &f->v[i];
    }
    tr = tr < -36 ? -36 : tr > 36 ? 36 : tr;
    fm_start(s, v, &pt->p, note, vel, tr, ad, alg);
    v->trim = trim_gain(FM_TRIM[pt->prog]);
    v->ch = (uint8_t)c;
    v->age = ++f->age;
    pt->ld = 0.0f;                               /* (the LFO's delay starts again; its phase too when synced) */
    if (pt->p.lsync)
        pt->lph = 0x7FFFFFFFu;
}

static void fm_off(snd_t *s, int c, int note)
{
    for (int i = 0; i < SND_FM_NV; i++)
        if (s->fm.v[i].on && s->fm.v[i].ch == c && s->fm.v[i].down && s->fm.v[i].note == note)
            fm_release(s, &s->fm.v[i]);
}

static float fm_lfo(snd_fmp_t *f, int wave)      /* a part's LFO, 0..1 */
{
    const uint32_t old = f->lph;
    f->lph += f->linc;
    switch (wave) {
    case 0: return (float)(f->lph < 0x80000000u ? f->lph : ~f->lph) * (1.0f / 2147483648.0f);   /* triangle */
    case 1: return 1.0f - (float)f->lph * (1.0f / 4294967296.0f);                                 /* saw down */
    case 2: return (float)f->lph * (1.0f / 4294967296.0f);                                        /* saw up */
    case 3: return f->lph < 0x80000000u ? 1.0f : 0.0f;                                            /* square */
    case 4: return 0.5f + 0.5f * sinf((float)f->lph * (6.28318531f / 4294967296.0f));            /* sine */
    default:                                                                                      /* sample and hold */
        if (f->lph < old)
            f->lrand = (uint8_t)(f->lrand * 179 + 17);
        return (float)f->lrand * (1.0f / 255.0f);
    }
}

static int fm_sounding(const snd_t *s)
{
    int k = 0;
    for (int i = 0; i < SND_FM_NV; i++)
        k += s->fm.v[i].on;
    return k;
}

static void fm_run(snd_t *s, float *lr, int n)  /* adds n frames */
{
    snd_fm_t *f = &s->fm;
    uint8_t cs[16];
    float pmd[16], pms[16], amd[16], vol[16], pm[16], am[16];
    int nc = 0;
    uint32_t used = 0;
    for (int j = 0; j < SND_FM_NV; j++)         /* (the parts with a voice on: their LFOs run) */
        if (f->v[j].on)
            used |= 1u << (f->v[j].ch & 15);
    for (int c = 0; c < 16; c++) {
        const snd_dx7_t *p = &f->pt[c].p;
        const float wheel = (float)s->fcc[c][SND_F_WHEEL] * 2.0f;
        if (!(used >> c & 1u))
            continue;
        cs[nc++] = (uint8_t)c;
        vol[c] = (float)s->fcc[c][7] * (1.0f / 100.0f) * sound_trim(s->fcc[c][SND_TRIM]);
        pmd[c] = (float)((fmcc(s, c, SND_F_LFOPITCH, p->lpmd) * 165) >> 6);
        pms[c] = (float)FM_PMS[p->lpms];
        amd[c] = (float)((p->lamd * 165) >> 6);
        if (wheel > pmd[c]) {                    /* (the wheel: more pitch modulation, felt even if the program has
                                                  *  no sensitivity) */
            pmd[c] = wheel;
            if (pms[c] < 33.0f)
                pms[c] = 33.0f;
        }
    }
    for (int i = 0; i < n; i++) {
        float x = 0.0f;
        for (int k = 0; k < nc; k++) {
            const int c = cs[k];
            snd_fmp_t *pt = &f->pt[c];
            const float u = fm_lfo(pt, pt->p.lwave), d = pt->ld >= 1.0f ? 1.0f : pt->ld < 0.5f ? 0.0f : 2.0f * pt->ld - 1.0f;
            pm[c] = pmd[c] * pms[c] * d * (u - 0.5f) * (1.0f / 32768.0f) + pt->bend;
            am[c] = amd[c] * (1.0f / 255.0f) * d * u * 1024.0f;
            pt->ld += pt->ldinc;
            if (pt->ld > 2.0f)
                pt->ld = 2.0f;
        }
        for (int j = 0; j < SND_FM_NV; j++)
            if (f->v[j].on) {
                const int c = f->v[j].ch & 15;
                x += fm_voice(s, &f->v[j], pm[c], am[c]) * vol[c];
            }
        f->dcy = x - f->dcx + 0.9987f * f->dcy;  /* (a high-pass near 10 Hz; kept off denormal numbers) */
        f->dcx = x;
        if (fabsf(f->dcy) < 1e-20f)
            f->dcy = 0.0f;
        lr[2 * i] += f->dcy;
        lr[2 * i + 1] += f->dcy;
    }
}

static void fm_midi(snd_t *s, const uint8_t *m, int len)
{
    const int k = m[0] & 0xF0, c = m[0] & 15;
    if (k == 0xC0 && len >= 2) {
        if ((m[1] & 127) < SNDFM_NVOICE)         /* (0-31, as the Volca's programs; above, its patterns: none) */
            fm_program(s, c, m[1] & 127);
        return;
    }
    if (len < 3)
        return;
    if (k == 0x90 && m[2])
        fm_on(s, c, m[1] & 127, m[2]);
    else if (k == 0x80 || k == 0x90)
        fm_off(s, c, m[1] & 127);
    else if (k == 0xE0)
        s->fm.pt[c].bend = ((float)((m[1] & 127) | (m[2] & 127) << 7) / 8192.0f - 1.0f) * (2.0f / 12.0f);
    else if (k == 0xB0) {
        const int cc = m[1] & 127;
        if (cc == 120 || cc == 123) {
            for (int i = 0; i < SND_FM_NV; i++)
                if (s->fm.v[i].on && s->fm.v[i].ch == c) {
                    fm_release(s, &s->fm.v[i]);
                    if (cc == 120)
                        for (int j = 0; j < 6; j++)
                            s->fm.v[i].rt[j] = s->fm.v[i].rt[j] < 6.0f ? 6.0f : s->fm.v[i].rt[j];
                }
        } else if (cc != 121) {
            s->fcc[c][cc] = m[2] & 127;
            if (cc == SND_F_LFORATE)
                fm_lfo_rate(s, c, fmcc(s, c, cc, s->fm.pt[c].p.lspeed), s->fm.pt[c].p.ldelay);
        }
    }
}

/* -------------------------------------------------------------------------------------- the JV (0.14.0) --- */

enum { JK_VA, JK_ORGAN, JK_FM, JK_ORCH, JK_REC }; /* a program's kind of voice (the last two recorded) */
enum { JF_LP, JF_BP, JF_AH, JF_OO };             /* its filter: low-pass, band-pass, or the vowels' formants */
enum { JW_SAW, JW_SQUARE, JW_SINE, JW_TRI };
typedef struct { uint8_t w; int8_t semi, cents; uint8_t lvl; } jv_osc_t;
typedef struct {
    const char *name;
    uint8_t kind, fm, nosc;                      /* JK_*; JK_FM: its voice in SNDFM_JV, JK_REC: its recordings, SL_*; JK_VA: oscillators */
    jv_osc_t o[4];
    uint8_t bars[9], perc, rotary;               /* JK_ORGAN: drawbars 16' .. 1' (0-8), percussion (2nd, 3rd), */
    uint8_t ft;                                  /* rotary */
    uint16_t cut;                                /* Hz */
    uint8_t res, kf, fvel;                       /* 0-100: resonance, key follow, velocity on the cutoff */
    int8_t fenv;                                 /* the filter envelope's depth, tenths of an octave */
    uint16_t fa, fd;                             /* its attack and decay (ms), sustain (%) */
    uint8_t fs;
    uint16_t a, d;                               /* the amp's (ms, %; not JK_FM's: its operators') */
    uint8_t sus;
    uint16_t r;
    uint8_t avel, noise;                         /* velocity on the level (%); a noise burst's level */
    uint16_t ndec;                               /* (ms) */
    int8_t pdrop;                                /* the pitch starts this many semitones off, falling in */
    uint16_t pdec;                               /* (ms) */
    uint8_t vib, vibhz, vibdel, trem, drive, gain;   /* cents, tenths of Hz, tens of ms; tremolo %, drive, level */
} jv_prog_t;

static const jv_prog_t JV_PROG[] = {
    /* 0-15: the GEN-1 Keys performance's parts 1-16 (10 is off there: a piano here) */
    {.name = "Jazz Rhodes", .kind = JK_FM, .fm = 0, .ft = JF_LP, .cut = 12000, .trem = 15, .vibhz = 45, .gain = 70},
    {.name = "Vinyl Rhodes", .kind = JK_FM, .fm = 1, .ft = JF_LP, .cut = 3200, .res = 10, .vib = 6, .vibhz = 6, .trem = 10,
     .gain = 75},
    {.name = "Grungy Wurly", .kind = JK_FM, .fm = 2, .ft = JF_LP, .cut = 4500, .res = 5, .drive = 45, .trem = 20, .vibhz = 55,
     .gain = 150},
    {.name = "Clav1", .kind = JK_FM, .fm = 5, .ft = JF_LP, .cut = 9000, .gain = 110},
    {.name = "WahWah Clav1", .kind = JK_FM, .fm = 5, .ft = JF_BP, .cut = 450, .res = 70, .fenv = 28, .fa = 3, .fd = 160,
     .fs = 15, .fvel = 50, .gain = 120},
    {.name = "B3 Sermon", .kind = JK_ORGAN, .bars = {8, 8, 8, 8, 0, 0, 0, 0, 0}, .rotary = 1, .ft = JF_LP, .cut = 9000,
     .a = 3, .sus = 100, .r = 30, .drive = 35, .gain = 60},
    {.name = "House Organ", .kind = JK_ORGAN, .bars = {0, 0, 8, 6, 7, 0, 0, 0, 0}, .ft = JF_LP, .cut = 9000, .a = 2,
     .d = 380, .sus = 22, .r = 90, .drive = 10, .gain = 150},
    {.name = "Moody Tron", .nosc = 2, .o = {{JW_SAW, 0, -6, 70}, {JW_SAW, 0, 5, 70}}, .ft = JF_LP, .cut = 2400, .res = 15,
     .kf = 40, .a = 90, .d = 2000, .sus = 85, .r = 350, .vib = 6, .vibhz = 7, .gain = 75},
    {.name = "Space Tron", .nosc = 3, .o = {{JW_SAW, 0, -9, 65}, {JW_SAW, 0, 9, 65}, {JW_SAW, 12, 0, 30}}, .ft = JF_LP,
     .cut = 3200, .res = 10, .kf = 40, .a = 250, .d = 3000, .sus = 90, .r = 900, .vib = 8, .vibhz = 5, .gain = 70},
    {.name = "Piano", .kind = JK_FM, .fm = 4, .ft = JF_LP, .cut = 14000, .gain = 85},
    {.name = "Tron Choir", .nosc = 3, .o = {{JW_SAW, 0, -7, 60}, {JW_SAW, 0, 7, 60}, {JW_SQUARE, -12, 0, 25}}, .ft = JF_AH,
     .a = 150, .d = 2000, .sus = 90, .r = 500, .vib = 10, .vibhz = 45, .vibdel = 30, .gain = 40},
    {.name = "Old Lead", .nosc = 2, .o = {{JW_SAW, 0, 0, 80}, {JW_SQUARE, 12, 4, 40}}, .ft = JF_LP, .cut = 2800, .res = 35,
     .fenv = 12, .fa = 1, .fd = 400, .fs = 60, .kf = 50, .a = 5, .d = 300, .sus = 90, .r = 120, .vib = 18, .vibhz = 55,
     .vibdel = 40, .drive = 20, .gain = 70},
    {.name = "MKS-80 Brass", .nosc = 2, .o = {{JW_SAW, 0, -8, 70}, {JW_SAW, 0, 8, 70}}, .ft = JF_LP, .cut = 900, .res = 20,
     .fenv = 30, .fa = 60, .fd = 500, .fs = 45, .kf = 50, .fvel = 40, .a = 25, .d = 400, .sus = 80, .r = 200, .gain = 78},
    /* (0.24.0: recorded players, make_orch.py; it was four saws and noise, nothing like one) */
    {.name = "OrchestraHit", .kind = JK_ORCH, .ft = JF_LP, .cut = 10000, .fvel = 100, .sus = 100, .r = 450, .avel = 60,
     .gain = 100},
    {.name = "Harp", .kind = JK_FM, .fm = 6, .ft = JF_LP, .cut = 12000, .gain = 90},
    {.name = "House Chord", .nosc = 3, .o = {{JW_SAW, 0, -10, 70}, {JW_SAW, 0, 10, 70}, {JW_SQUARE, 12, 0, 25}}, .ft = JF_LP,
     .cut = 1500, .res = 25, .fenv = 25, .fa = 1, .fd = 220, .fs = 15, .kf = 40, .a = 2, .d = 450, .sus = 35, .r = 150,
     .gain = 80},
    /* 16-24: more of the sounds the styles ask for */
    {.name = "Strings", .nosc = 3, .o = {{JW_SAW, 0, -7, 60}, {JW_SAW, 0, 7, 60}, {JW_SAW, 12, 3, 30}}, .ft = JF_LP, .cut = 4500,
     .res = 10, .kf = 50, .a = 180, .d = 1000, .sus = 90, .r = 600, .vib = 10, .vibhz = 50, .vibdel = 30, .gain = 75},
    {.name = "Slow Pad", .nosc = 3, .o = {{JW_SAW, 0, -12, 60}, {JW_SAW, 0, 12, 60}, {JW_SQUARE, -12, 0, 35}}, .ft = JF_LP,
     .cut = 1100, .res = 25, .fenv = 12, .fa = 1500, .fd = 3000, .fs = 60, .kf = 30, .a = 700, .d = 2000, .sus = 90, .r = 1600,
     .vib = 4, .vibhz = 3, .gain = 70},
    {.name = "Synth Brass", .nosc = 3, .o = {{JW_SAW, 0, -6, 70}, {JW_SAW, 0, 6, 70}, {JW_SQUARE, 0, 0, 30}}, .ft = JF_LP,
     .cut = 1300, .res = 30, .fenv = 30, .fa = 10, .fd = 300, .fs = 40, .fvel = 50, .kf = 50, .a = 8, .d = 350, .sus = 75,
     .r = 180, .gain = 72},
    {.name = "Brass Section", .nosc = 3, .o = {{JW_SAW, 0, -10, 60}, {JW_SAW, 0, 3, 60}, {JW_SAW, 0, 11, 60}}, .ft = JF_LP,
     .cut = 1000, .res = 15, .fenv = 28, .fa = 80, .fd = 600, .fs = 50, .kf = 50, .a = 40, .d = 500, .sus = 85, .r = 250,
     .vib = 12, .vibhz = 55, .vibdel = 40, .gain = 72},
    {.name = "Vibes", .kind = JK_FM, .fm = 3, .ft = JF_LP, .cut = 14000, .trem = 25, .vibhz = 55, .gain = 90},
    {.name = "Choir Pad", .nosc = 2, .o = {{JW_SAW, 0, -9, 60}, {JW_SAW, 0, 9, 60}}, .ft = JF_OO, .a = 400, .d = 2000,
     .sus = 90, .r = 1000, .vib = 8, .vibhz = 48, .vibdel = 20, .gain = 30},
    {.name = "Poly Synth", .nosc = 3, .o = {{JW_SAW, 0, -7, 65}, {JW_SAW, 0, 7, 65}, {JW_SQUARE, -12, 0, 30}}, .ft = JF_LP,
     .cut = 2600, .res = 30, .fenv = 15, .fa = 1, .fd = 450, .fs = 55, .kf = 60, .fvel = 40, .a = 5, .d = 600, .sus = 70,
     .r = 300, .gain = 72},
    {.name = "Jazz Organ", .kind = JK_ORGAN, .bars = {8, 8, 8, 0, 0, 0, 0, 0, 0}, .perc = 3, .rotary = 1, .ft = JF_LP,
     .cut = 9000, .a = 3, .sus = 100, .r = 30, .drive = 15, .gain = 70},
    {.name = "Dark Pad", .nosc = 2, .o = {{JW_SAW, 0, -10, 65}, {JW_SAW, 0, 10, 65}}, .ft = JF_LP, .cut = 600, .res = 20,
     .fenv = 8, .fa = 1000, .fd = 2000, .fs = 50, .kf = 30, .a = 900, .d = 3000, .sus = 95, .r = 2000, .vib = 3, .vibhz = 2,
     .gain = 85},
    /* 25-31 (0.32.0): recorded leads, for the styles whose lead the guide gives to one of these (make_leads.py) */
    {.name = "Flute", .kind = JK_REC, .fm = SL_FLUTE, .ft = JF_LP, .cut = 9000, .kf = 30, .fvel = 60, .a = 4, .sus = 100, .r = 130,
     .avel = 50, .gain = 100},
    {.name = "Pan Flute", .kind = JK_REC, .fm = SL_PAN, .ft = JF_LP, .cut = 9000, .fvel = 60, .a = 1, .sus = 100, .r = 160,
     .pdrop = -1, .pdec = 30, .avel = 50, .vib = 10, .vibhz = 52, .vibdel = 35, .gain = 100},
    {.name = "Accordion", .kind = JK_REC, .fm = SL_ACCORD, .ft = JF_LP, .cut = 7000, .fvel = 40, .a = 4, .sus = 100, .r = 70,
     .avel = 40, .gain = 100},
    {.name = "Pizzicato", .kind = JK_REC, .fm = SL_PIZZ, .ft = JF_LP, .cut = 9000, .fvel = 80, .a = 0, .sus = 100, .r = 500,
     .avel = 60, .gain = 100},
    {.name = "Horn Section", .kind = JK_REC, .fm = SL_HORNS, .ft = JF_LP, .cut = 3200, .fenv = 14, .fa = 45, .fd = 500, .fs = 55,
     .kf = 50, .fvel = 90, .a = 6, .d = 500, .sus = 88, .r = 120, .avel = 50, .gain = 100},
    {.name = "Horn Stab", .kind = JK_REC, .fm = SL_HORNS, .ft = JF_LP, .cut = 4200, .res = 10, .fvel = 60, .a = 1, .d = 650,
     .sus = 15, .r = 180, .pdrop = -2, .pdec = 45, .avel = 50, .drive = 55, .gain = 100},
    {.name = "Toy Bells", .kind = JK_REC, .fm = SL_BELLS, .ft = JF_LP, .cut = 12000, .fvel = 40, .a = 0, .sus = 100, .r = 900,
     .avel = 60, .gain = 100},
};
#define JV_NPROG (int)(sizeof JV_PROG / sizeof JV_PROG[0])
#define JV_GAIN 0.22f
/* 0.20.0: each program's trim, dB, as the FM's (FM_TRIM; they were up to 14 dB apart) */
static const float JV_TRIM[] = {
     -1.5f, /*  0 Jazz Rhodes */  -2.5f, /*  1 Vinyl Rhodes */  -7.0f, /*  2 Grungy Wurly */   2.5f, /*  3 Clav1 */
     -2.0f, /*  4 WahWah Clav1 */   3.0f, /*  5 B3 Sermon */     4.5f, /*  6 House Organ */   0.0f, /*  7 Moody Tron */
      1.0f, /*  8 Space Tron */    0.0f, /*  9 Piano */        -1.0f, /* 10 Tron Choir */   -0.5f, /* 11 Old Lead */
      1.0f, /* 12 MKS-80 Brass */  -2.4f, /* 13 OrchestraHit */  -1.5f, /* 14 Harp */          4.5f, /* 15 House Chord */
      0.5f, /* 16 Strings */       2.0f, /* 17 Slow Pad */     -0.5f, /* 18 Synth Brass */   0.0f, /* 19 Brass Section */
     -2.0f, /* 20 Vibes */        -1.0f, /* 21 Choir Pad */     2.0f, /* 22 Poly Synth */    3.0f, /* 23 Jazz Organ */
      1.5f, /* 24 Dark Pad */      2.5f, /* 25 Flute */        3.0f, /* 26 Pan Flute */     1.0f, /* 27 Accordion */
      2.5f, /* 28 Pizzicato */     3.0f, /* 29 Horn Section */  -0.8f, /* 30 Horn Stab */    -0.7f, /* 31 Toy Bells */
};
_Static_assert(sizeof JV_TRIM / sizeof JV_TRIM[0] == sizeof JV_PROG / sizeof JV_PROG[0], "a trim for every program");
static const float JV_FOOT[9] = {0.5f, 1.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f};   /* the drawbars' pitches */
static const float JV_BAR[9] = {0.0f, 0.0884f, 0.125f, 0.1768f, 0.25f, 0.3536f, 0.5f, 0.7071f, 1.0f};   /* (3 dB a step) */

int snd_jv_count(void) { return JV_NPROG; }
const char *snd_jv_name(int prog) { return prog >= 0 && prog < JV_NPROG ? JV_PROG[prog].name : ""; }

static void svf_coef(const snd_t *s, snd_svf_t *f, float fc, float q)   /* (as svf_set, keeping its state) */
{
    const float top = 0.42f * (float)s->rate;
    float g;
    fc = fc > top ? top : fc < 20.0f ? 20.0f : fc;
    g = tanf(3.14159265f * fc * s->inv);
    f->k = 1.0f / q;
    f->a1 = 1.0f / (1.0f + g * (g + f->k));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}

static float jcc(const snd_t *s, int ch, int cc) { return ((float)s->jcc[ch][cc] - 64.0f) * (1.0f / 64.0f); }   /* ±1 */

static float ms_rate(const snd_t *s, float ms)  /* a linear rise over ms */
{
    return ms < 0.5f ? 1.0f : 1000.0f / (ms * (float)s->rate);
}

static float ms_fall(const snd_t *s, float ms)  /* the factor that goes 99% of the way in ms */
{
    return ms < 0.5f ? 0.0f : expf(-4.6f / (ms * 0.001f * (float)s->rate));
}

static void jv_defaults(snd_t *s)
{
    for (int c = 0; c < 16; c++) {
        memset(s->jcc[c], 64, 128);
        s->jcc[c][7] = 100;
        s->jcc[c][SND_J_EXPR] = 127;
        s->jcc[c][SND_J_WHEEL] = s->jcc[c][SND_J_HOLD] = 0;
        s->jvp[c].bend = 0.0f;
        s->jvp[c].brange = 2;
        s->jvp[c].rpn[0] = s->jvp[c].rpn[1] = 127;
        s->jvp[c].rotf = 0.8f;
    }
}

static void jv_release(snd_t *s, snd_jvv_t *v)
{
    const jv_prog_t *p = &JV_PROG[v->prog];
    const float rel = (float)p->r * exp2f(2.0f * jcc(s, v->ch, SND_J_REL));
    v->down = v->held = 0;
    v->ast = 3;
    v->akr = rel < 1.0f ? 0.99f : fdec(s, rel);
    v->fst = 3;
    if (p->kind == JK_FM)
        fm_release(s, &v->fm);
}

/* A recording in a player, moved semi semitones: a sampler slot, or none if the slot is empty */
static void rec_sound(const snd_t *s, snd_jvs_t *m, int slot, float semi)
{
    m->slot = (uint8_t)slot;
    m->d = snd_slot_get(s, m->slot);
    m->ip = 0;
    m->fp = 0.0f;
    m->from = m->to = 0;
    if (m->d && (!m->d->pcm || m->d->frames < 4 || !m->d->rate))
        m->d = 0;
    m->step = m->d ? (float)m->d->rate * s->inv * exp2f(semi / 12.0f) : 0.0f;
}

/* 0.32.0: a recorded lead's note: the recording nearest it; a held one goes round its loop (made without a seam) */
static void rec_on(snd_t *s, snd_jvv_t *v, int set)
{
    const snd_rec_t *z = SND_LEADS[set];
    int k = 0;
    while (k < 3 && 2 * v->note > z[k].note + z[k + 1].note)
        k++;
    rec_sound(s, &v->sm[0], SNDK_LEADS + 4 * set + k, (float)(v->note - z[k].note));
    if (v->sm[0].d && z[k].to > z[k].from && z[k].to < v->sm[0].d->frames)
        v->sm[0].from = z[k].from, v->sm[0].to = z[k].to;
}

/* 0.24.0: the orchestra hit. Each note its players (the recording nearest it, moved a few semitones); the low strings,
 * tuba, timpani, bass drum and cymbals once a chord, under its lowest note, whatever order its notes come in. */
#define ORCH_LOW 1.15f                           /* the low against a note's players */
static void orch_on(snd_t *s, snd_jvv_t *v)
{
    const int k = v->note < 56 ? 0 : v->note < 64 ? 1 : 2, under = (v->note + 60 - 52 + 6) % 12 - 6;
    snd_jvs_t *low = &v->sm[1];
    rec_sound(s, &v->sm[0], SNDK_ORCH + 1 + k, (float)(v->note - (52 + 8 * k)));
    rec_sound(s, low, SNDK_ORCH, (float)under);  /* (its own octave: E1 and E2, up to six semitones off) */
    for (int i = 0; i < SND_JV_NV; i++) {        /* (a note of the same chord has it already: 30 ms) */
        snd_jvv_t *o = &s->jv[i];
        snd_jvs_t *h = &o->sm[1];
        if (o == v || !o->on || o->ch != v->ch || o->prog != v->prog || !h->d ||
            (float)h->ip > 0.03f * (float)h->d->rate)
            continue;
        if (o->note < v->note)
            low->d = 0;
        else {                                   /* (this note is lower: it goes under this one, from where it is) */
            const float st = low->step;
            *low = *h;
            low->step = st;
            h->d = 0;
        }
    }
}

static float rec_run(snd_jvs_t *m, float fac)   /* a recorded sound's next frame (four points, a cubic) */
{
    const int16_t *p;
    float a, b, c, d, t, y;
    uint32_t adv;
    if (!m->d)
        return 0.0f;
    p = m->d->pcm + m->ip;
    t = m->fp;
    a = m->ip ? (float)p[-1] : 0.0f;
    b = (float)p[0];
    c = m->ip + 1 < m->d->frames ? (float)p[1] : 0.0f;
    d = m->ip + 2 < m->d->frames ? (float)p[2] : 0.0f;
    y = b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
    m->fp += m->step * fac;
    adv = (uint32_t)m->fp;
    m->fp -= (float)adv;
    m->ip += adv;
    if (m->to && m->ip >= m->to)
        m->ip = m->from + (m->ip - m->to) % (m->to - m->from);
    if (m->ip >= m->d->frames)
        m->d = 0;
    return y * (1.0f / 32768.0f);
}

static void jv_on(snd_t *s, int ch, int note, int vel)
{
    const int prog = s->jvp[ch].prog;
    const jv_prog_t *p = &JV_PROG[prog];
    snd_jvv_t *v = NULL;
    int others = 0;
    for (int i = 0; i < SND_JV_NV; i++)          /* (an organ's percussion only on a key alone, as a B3's) */
        others += s->jv[i].on && s->jv[i].ch == ch && s->jv[i].down;
    for (int i = 0; i < SND_JV_NV && !v; i++)    /* the same note again, a free voice, the quietest let go, the oldest */
        if (s->jv[i].on && s->jv[i].ch == ch && s->jv[i].note == note)
            v = &s->jv[i];
    for (int i = 0; i < SND_JV_NV && !v; i++)
        if (!s->jv[i].on)
            v = &s->jv[i];
    if (!v) {
        float q = 1e9f;
        for (int i = 0; i < SND_JV_NV; i++)
            if (!s->jv[i].down && s->jv[i].amp < q)
                q = s->jv[i].amp, v = &s->jv[i];
    }
    if (!v) {
        v = &s->jv[0];
        for (int i = 1; i < SND_JV_NV; i++)
            if (s->jv[i].age < v->age)
                v = &s->jv[i];
    }
    if (v->on && v->last != 0.0f)                /* (a voice taken while it sounds: its step fades out) */
        v->click += v->last;
    v->cdec = fdec(s, 4.0f);
    v->ch = (uint8_t)ch;
    v->note = (uint8_t)note;
    v->prog = (uint8_t)prog;
    v->trim = trim_gain(JV_TRIM[prog]);
    v->vel = (float)vel * (1.0f / 127.0f);
    v->f0 = 440.0f * exp2f(((float)note - 69.0f) / 12.0f);
    for (int k = 0; k < 4; k++) {
        v->lr[k] = exp2f(((float)p->o[k].semi + 0.01f * (float)p->o[k].cents) / 12.0f);
        v->ph[k] = (float)k * 0.29f;             /* (not all in step: a softer start) */
    }
    for (int k = 0; k < 9; k++)
        v->oph[k] = 0;
    {
        const float att = (float)p->a * exp2f(2.0f * jcc(s, ch, SND_J_ATT));
        v->ast = 0;
        v->amp = 0.0f;
        v->ar = ms_rate(s, att);
        v->akd = ms_fall(s, (float)p->d);
        v->fst = 0;
        v->fe = 0.0f;
        v->far = ms_rate(s, (float)p->fa);
        v->fkd = ms_fall(s, (float)p->fd);
    }
    v->nz = 0.01f * (float)p->noise;
    v->nzd = fdec(s, p->ndec > 0 ? (float)p->ndec : 1.0f);
    v->pd = (float)p->pdrop;
    v->pdd = fdec(s, p->pdec > 0 ? (float)p->pdec : 1.0f);
    v->perc = p->perc && !others ? 0.7f : 0.0f;
    v->percd = fdec(s, 450.0f);
    v->ck = p->kind == JK_ORGAN ? 0.12f : 0.0f;
    v->vph = 0.0f;
    v->vdel = 0.0f;
    v->cut0 = (float)p->cut * exp2f(0.01f * (float)p->kf * ((float)note - 60.0f) / 12.0f +
                                    0.02f * (float)p->fvel * (v->vel - 0.75f));
    if (!v->on)
        v->f.ic1 = v->f.ic2 = 0.0f;
    if (p->ft == JF_AH || p->ft == JF_OO) {
        svf_set(s, &v->fa, p->ft == JF_AH ? 730.0f : 300.0f, 6.0f);
        svf_set(s, &v->fb, p->ft == JF_AH ? 1090.0f : 870.0f, 7.0f);
    }
    v->cnt = 0;
    v->sm[0].d = v->sm[1].d = 0;
    if (p->kind == JK_ORCH)
        orch_on(s, v);
    if (p->kind == JK_REC)
        rec_on(s, v, p->fm);
    if (p->kind == JK_FM) {                      /* (its own envelopes; the operators from the program) */
        static const uint8_t ad[4] = {64, 64, 64, 64};
        snd_dx7_t d;
        snd_dx7_unpack(&d, SNDFM_JV[p->fm % SNDFM_NJV]);
        v->fm.on = 0;
        fm_start(s, &v->fm, &d, note, vel, 0, ad, d.alg);
        v->fm.trim = 1.0f;                       /* (the JV program's own below) */
        v->amp = 1.0f;
        v->ast = 2;
    }
    v->age = ++s->jvage;
    v->down = 1;
    v->held = 0;
    v->on = 1;
}

/* One frame of a voice, mono; rot its part's rotary (the sine of its phase) */
static float jv_voice(snd_t *s, snd_jvv_t *v, float rot)
{
    const jv_prog_t *p = &JV_PROG[v->prog];
    const int ch = v->ch;
    const float wheel = (float)s->jcc[ch][SND_J_WHEEL] * (1.0f / 127.0f);
    float vib = 0.0f, trem = 1.0f, fac, f, x = 0.0f;
    /* the vibrato (and the wheel's, but on an organ: its rotary) after its delay; the tremolo */
    v->vph += (p->vibhz > 0 ? 0.1f * (float)p->vibhz : 5.5f) * s->inv;
    if (v->vph >= 1.0f)
        v->vph -= 1.0f;
    if (v->vdel < 1.0f)
        v->vdel += p->vibdel ? 100.0f / ((float)p->vibdel * (float)s->rate) : 1.0f;
    {
        const float sn = fsin(s, (uint32_t)(v->vph * 4294967296.0f));
        const float depth = (float)p->vib * (v->vdel > 1.0f ? 1.0f : v->vdel) + (p->kind == JK_ORGAN ? 0.0f : 30.0f * wheel);
        vib = 0.01f * depth * sn;
        if (p->trem)
            trem = 1.0f - 0.01f * (float)p->trem * (0.5f + 0.5f * sn);
    }
    if (p->rotary)
        vib += 0.04f * rot;                      /* (the horn's Doppler) */
    v->pd *= v->pdd;
    fac = fexp2((s->jvp[ch].bend + v->pd + vib) * (1.0f / 12.0f));
    if (p->kind == JK_FM)
        x = fm_voice(s, &v->fm, (s->jvp[ch].bend + vib) * (1.0f / 12.0f), 0.0f) * (0.8f / FM_GAIN);
    else if (p->kind == JK_ORCH)
        x = rec_run(&v->sm[0], fac) + ORCH_LOW * rec_run(&v->sm[1], fac);
    else if (p->kind == JK_REC)
        x = 2.0f * rec_run(&v->sm[0], fac);
    else if (p->kind == JK_ORGAN) {
        f = v->f0 * fac;
        for (int k = 0; k < 9; k++) {
            const float fk = f * JV_FOOT[k];
            if (p->bars[k] && fk < 0.45f * (float)s->rate)
                x += fsin(s, v->oph[k]) * JV_BAR[p->bars[k] > 8 ? 8 : p->bars[k]];
            v->oph[k] += (uint32_t)(int64_t)(fk * s->inv * 4294967296.0f);
        }
        x *= 0.25f;
        if (v->perc > 1e-4f) {                   /* (the 2nd or 3rd harmonic's percussion) */
            const int pk = p->perc == 2 ? 3 : 4;
            x += v->perc * 0.5f * fsin(s, v->oph[pk]);
            v->perc *= v->percd;
        }
        if (v->ck > 1e-4f) {                     /* (the key click) */
            x += v->ck * white(s);
            v->ck *= 0.97f;
        }
    } else {
        f = v->f0 * fac * s->inv;
        for (int k = 0; k < p->nosc; k++) {
            const float dt = f * v->lr[k];
            float y;
            v->ph[k] += dt;
            if (v->ph[k] >= 1.0f)
                v->ph[k] -= 1.0f;
            switch (p->o[k].w) {
            case JW_SQUARE: y = sq_bl(v->ph[k], dt); break;
            case JW_SINE: y = fsin(s, (uint32_t)(v->ph[k] * 4294967296.0f)); break;
            case JW_TRI: y = 4.0f * fabsf(v->ph[k] - 0.5f) - 1.0f; break;
            default: y = 2.0f * v->ph[k] - 1.0f - blep(v->ph[k], dt); break;
            }
            x += y * 0.01f * (float)p->o[k].lvl;
        }
        if (v->nz > 1e-4f) {
            x += v->nz * white(s);
            v->nz *= v->nzd;
        }
    }
    /* the filter's envelope, then the filter (its coefficients every 8 frames) */
    if (v->fst == 0) {
        v->fe += v->far;
        if (v->fe >= 1.0f)
            v->fe = 1.0f, v->fst = 1;
    } else if (v->fst == 1)
        v->fe = 0.01f * (float)p->fs + (v->fe - 0.01f * (float)p->fs) * v->fkd;
    else if (v->fst == 3)
        v->fe *= v->akr;
    if (p->ft == JF_AH || p->ft == JF_OO) {
        float b1 = svf_run(&v->fa, x, NULL, NULL), b2 = svf_run(&v->fb, x, NULL, NULL);
        x = 1.6f * b1 + 1.1f * b2 + 0.08f * x;
    } else {
        float lp, hp, bp;
        if (!(v->cnt++ & 7)) {
            const float fc = v->cut0 * exp2f(0.1f * (float)p->fenv * v->fe + 2.0f * jcc(s, ch, SND_J_CUTOFF));
            svf_coef(s, &v->f, fc, 0.6f * exp2f(0.04f * (float)p->res + 2.0f * jcc(s, ch, SND_J_RES)));
        }
        bp = svf_run(&v->f, x, &lp, &hp);
        x = p->ft == JF_BP ? bp * 1.5f : lp;
    }
    if (p->drive) {
        const float dr = 1.0f + 0.06f * (float)p->drive;
        x = soft(x * dr) / soft(dr);
    }
    /* the amp's envelope (an FM program's is its operators') */
    if (p->kind != JK_FM) {
        if (v->ast == 0) {
            v->amp += v->ar;
            if (v->amp >= 1.0f)
                v->amp = 1.0f, v->ast = 1;
        } else if (v->ast == 1)
            v->amp = 0.01f * (float)p->sus + (v->amp - 0.01f * (float)p->sus) * v->akd;
        else if (v->ast == 3)
            v->amp *= v->akr;
    }
    x *= v->amp * trem * (1.0f - 0.01f * (float)(p->avel ? p->avel : 50) * (1.0f - v->vel)) * 0.01f * (float)p->gain;
    x = x * JV_GAIN * v->trim + v->click;
    v->click *= v->cdec;
    v->last = x;
    if (p->kind == JK_FM ? !v->fm.on && fabsf(v->click) < 1e-5f
                         : ((v->ast == 3 && v->amp < 1e-4f) || (p->kind >= JK_ORCH && !v->sm[0].d && !v->sm[1].d)) &&
                               fabsf(v->click) < 1e-5f)
        v->on = 0, v->last = v->click = 0.0f;
    return x;
}

static int jv_sounding(const snd_t *s)
{
    int k = 0;
    for (int i = 0; i < SND_JV_NV; i++)
        k += s->jv[i].on;
    return k;
}

static void jv_run(snd_t *s, float *lr, int n)  /* adds n frames */
{
    float rs[16], vol[16];
    uint8_t live[16];
    for (int c = 0; c < 16; c++) {
        live[c] = snd_chan(s, c) == SND_JV;
        vol[c] = (float)s->jcc[c][7] * (float)s->jcc[c][SND_J_EXPR] * (1.0f / (100.0f * 127.0f)) * sound_trim(s->jcc[c][SND_TRIM]);
    }
    for (int j = 0; j < SND_JV_NV; j++)          /* (0.24.0: a recording replaced in its slot: stopped) */
        for (int k = 0; k < 2; k++)
            if (s->jv[j].sm[k].d && snd_slot_get(s, s->jv[j].sm[k].slot) != s->jv[j].sm[k].d)
                s->jv[j].sm[k].d = 0;
    for (int i = 0; i < n; i++) {
        for (int c = 0; c < 16; c++) {           /* each part's rotary: slow, or fast with the wheel up */
            snd_jvp_t *pt = &s->jvp[c];
            if (!live[c])
                continue;
            pt->rotf += ((s->jcc[c][SND_J_WHEEL] >= 64 ? 6.7f : 0.8f) - pt->rotf) * (1.2f * s->inv);
            pt->rot += pt->rotf * s->inv;
            if (pt->rot >= 1.0f)
                pt->rot -= 1.0f;
            rs[c] = fsin(s, (uint32_t)(pt->rot * 4294967296.0f));
        }
        float sl = 0.0f, sr = 0.0f;
        for (int j = 0; j < SND_JV_NV; j++) {
            snd_jvv_t *v = &s->jv[j];
            const int c = v->ch;
            float x, pan, l, r;
            if (!v->on)
                continue;
            x = jv_voice(s, v, live[c] ? rs[c] : 0.0f) * vol[c];
            pan = 0.5f + 0.5f * jcc(s, c, SND_J_PAN) + 0.004f * ((float)v->note - 60.0f);   /* (a little spread by note) */
            pan = pan < 0.0f ? 0.0f : pan > 1.0f ? 1.0f : pan;
            l = 1.414f * sqrtf(1.0f - pan);
            r = 1.414f * sqrtf(pan);
            if (JV_PROG[v->prog].rotary && live[c]) {   /* (the rotor's swirl, left and right) */
                l *= 1.0f + 0.3f * rs[c];
                r *= 1.0f - 0.3f * rs[c];
            }
            sl += x * l;
            sr += x * r;
        }
        s->jdc[2] = sl - s->jdc[0] + 0.9987f * s->jdc[2];   /* (a high-pass near 10 Hz: the FM's feedback leaves */
        s->jdc[0] = sl;                                  /*  some DC; kept off denormal numbers, which are slow) */
        s->jdc[3] = sr - s->jdc[1] + 0.9987f * s->jdc[3];
        s->jdc[1] = sr;
        if (fabsf(s->jdc[2]) < 1e-20f)
            s->jdc[2] = 0.0f;
        if (fabsf(s->jdc[3]) < 1e-20f)
            s->jdc[3] = 0.0f;
        lr[2 * i] += s->jdc[2];
        lr[2 * i + 1] += s->jdc[3];
    }
}

static void jv_midi(snd_t *s, const uint8_t *m, int len)
{
    const int k = m[0] & 0xF0, ch = m[0] & 15;
    snd_jvp_t *pt = &s->jvp[ch];
    if (k == 0xC0 && len >= 2) {
        if ((m[1] & 127) < JV_NPROG)
            pt->prog = m[1] & 127;
        return;
    }
    if (len < 3)
        return;
    if (k == 0x90 && m[2])
        jv_on(s, ch, m[1] & 127, m[2]);
    else if (k == 0x80 || k == 0x90) {
        for (int i = 0; i < SND_JV_NV; i++) {
            snd_jvv_t *v = &s->jv[i];
            if (v->on && v->down && v->ch == ch && v->note == (m[1] & 127)) {
                if (s->jcc[ch][SND_J_HOLD] >= 64)
                    v->held = 1, v->down = 0;    /* (held by the pedal) */
                else
                    jv_release(s, v);
            }
        }
    } else if (k == 0xE0)
        pt->bend = ((float)((m[1] & 127) | (m[2] & 127) << 7) / 8192.0f - 1.0f) * (float)pt->brange;
    else if (k == 0xB0) {
        const int c = m[1] & 127;
        if (c == 120 || c == 123) {
            for (int i = 0; i < SND_JV_NV; i++)
                if (s->jv[i].on && s->jv[i].ch == ch) {
                    jv_release(s, &s->jv[i]);
                    if (c == 120)
                        s->jv[i].akr = fdec(s, 10.0f);
                }
        } else if (c == 101 || c == 100)
            pt->rpn[c == 100] = m[2] & 127;
        else if (c == 6 && !pt->rpn[0] && !pt->rpn[1])   /* RPN 0: the bend range */
            pt->brange = (uint8_t)(m[2] > 24 ? 24 : m[2]);
        else if (c == 121) {
            s->jcc[ch][SND_J_WHEEL] = 0;
            s->jcc[ch][SND_J_EXPR] = 127;
            s->jcc[ch][SND_J_HOLD] = 0;
            pt->bend = 0.0f;
        } else if (c != 38) {
            s->jcc[ch][c] = m[2] & 127;
            if (c == SND_J_HOLD && m[2] < 64)    /* (the pedal let go: the notes it held) */
                for (int i = 0; i < SND_JV_NV; i++)
                    if (s->jv[i].on && s->jv[i].held && s->jv[i].ch == ch)
                        jv_release(s, &s->jv[i]);
        }
    }
}

/* -------------------------------------------------------------------------------- the Hades (0.15.0) --- */

#define HADES_GAIN 0.341f
static float ch_(const snd_t *s, int cc) { return (float)s->hcc[cc] * (1.0f / 127.0f); }

static void hades_defaults(snd_t *s)             /* a starting sound: dark, a strong sub, a little fold and drive */
{
    memset(s->hcc, 0, sizeof s->hcc);
    s->hcc[7] = 100;
    s->hcc[SND_H_DEPTH] = 80;
    s->hcc[SND_H_CUTOFF] = 48;
    s->hcc[SND_H_RES] = 45;
    s->hcc[SND_H_ENV] = 55;
    s->hcc[SND_H_DECAY] = 50;
    s->hcc[SND_H_WAVE] = 30;
    s->hcc[SND_H_SUB] = 90;
    s->hcc[SND_H_FOLD] = 20;
    s->hcc[SND_H_DRIVE] = 30;
    s->hcc[SND_H_GLIDE] = 30;
    s->hcc[SND_H_REL] = 20;
    s->hcc[SND_TRIM] = 64;
    s->hades.brange = 3;                         /* (the Hades' bend, as the core sends it) */
}

static void hades_go(snd_t *s, int note, int retrig)
{
    snd_hades_t *h = &s->hades;
    h->note = (uint8_t)note;
    h->lt = ((float)note - 69.0f) / 12.0f + 8.78136f;
    h->glide = 1.0f - expf(-1.0f / ((0.005f + 0.4f * ch_(s, SND_H_GLIDE) * ch_(s, SND_H_GLIDE)) * (float)s->rate));
    if (retrig) {                                /* a new note: the envelopes start again (legato glides on) */
        h->click = h->amp > 1e-4f ? h->last : 0.0f;
        h->cdec = fdec(s, 6.0f);
        h->lf = h->lt;
        if (s->hcc[SND_H_DETUNE])                /* (two oscillators start together, so each note beats alike) */
            h->ph = h->ph2 = h->sph = 0.0f;
        h->fe = 1.0f;
        h->fdec = fdec(s, 60.0f + 2500.0f * ch_(s, SND_H_DECAY) * ch_(s, SND_H_DECAY));
        h->att = 1.0f / ((0.002f + 0.5f * ch_(s, SND_H_ATTACK) * ch_(s, SND_H_ATTACK)) * (float)s->rate);
    }
}

static void hades_on(snd_t *s, int note)        /* (no velocity: the Hades has none; accents come on CC 1) */
{
    snd_hades_t *h = &s->hades;
    const int legato = h->gate && h->nheld > 0;
    if (h->nheld < 8)
        h->held[h->nheld++] = (uint8_t)note;
    hades_go(s, note, !legato);
    h->rel = 0.0f;
    h->gate = 1;
}

static void hades_off(snd_t *s, int note)
{
    snd_hades_t *h = &s->hades;
    int j = 0;
    for (int i = 0; i < h->nheld; i++)
        if (h->held[i] != note)
            h->held[j++] = h->held[i];
    h->nheld = (uint8_t)j;
    if (note != h->note || !h->gate)
        return;
    if (h->nheld)                                /* last-note priority, gliding back */
        hades_go(s, h->held[h->nheld - 1], 0);
    else {
        h->gate = 0;
        h->rel = fdec(s, 10.0f + 1500.0f * ch_(s, SND_H_REL) * ch_(s, SND_H_REL));
    }
}

/* 0.23.0: the oscillators, the wavefolder, the filter and the drive run four times a frame. Fold and drive make harmonics
 * far past what the output's rate can hold, and those came back as tones off the note (-25 to -40 dB with both high);
 * now a low-pass takes them away before the rate comes down. Flat to 15 kHz, 48 taps, half of them here (symmetric). */
#define HADES_OS 4
static const float HADES_FIR[HADES_TAPS / 2] = {
    -0.000074f, -0.000183f, -0.000170f, 0.000175f, 0.000866f, 0.001484f,
    0.001249f, -0.000451f, -0.003285f, -0.005583f, -0.004937f, 0.000156f,
    0.008445f, 0.015347f, 0.014726f, 0.002763f, -0.018028f, -0.037430f,
    -0.040634f, -0.015245f, 0.041094f, 0.116830f, 0.189290f, 0.233594f,
};

/* 0.30.0: Detune, a second oscillator of the same wave, a fifth of a cent sharper a step and the louder of the two (matched
 * to a model of the "Flash Light" recipe Grumo picked). At 0 there is only the first, as before. */
#define HADES_SECOND 0.65f

static float hades_voice(snd_t *s)               /* one frame, mono */
{
    snd_hades_t *h = &s->hades;
    const int det = s->hcc[SND_H_DETUNE];
    const float w = ch_(s, SND_H_WAVE), fold = ch_(s, SND_H_FOLD), sublev = 0.8f * ch_(s, SND_H_SUB);
    const float dr = 1.0f + 6.0f * ch_(s, SND_H_DRIVE), k = 3.8f * ch_(s, SND_H_RES), rate = HADES_OS * (float)s->rate;
    const float push = 1.5707963f * (1.0f + 5.0f * fold), makeup = (1.0f + 0.5f * k) * dr, level = 1.0f / soft(dr);
    float dt, dt2, x, fc, g, G, G2, G4, r;
    h->lf += (h->lt - h->lf) * h->glide;
    dt = exp2f(h->lf + h->bend * (1.0f / 12.0f)) / rate;
    dt2 = det ? dt * exp2f((float)det * (0.2f / 1200.0f)) : dt;
    if (h->rel > 0.0f) {                         /* the amp: attack, held, released */
        h->amp *= h->rel;
        if (h->amp < 1e-5f)
            h->amp = 0.0f, h->rel = 0.0f;
    } else if (h->gate && h->amp < 1.0f) {
        h->amp += h->att;
        if (h->amp > 1.0f)
            h->amp = 1.0f;
    }
    /* the cutoff: its knob, the envelope, the mod wheel (patched to it, scaled by the depth trim), half key follow */
    fc = 30.0f * exp2f(7.5f * ch_(s, SND_H_CUTOFF) + 5.0f * ch_(s, SND_H_ENV) * h->fe +
                       4.5f * ch_(s, SND_H_WHEEL) * ch_(s, SND_H_DEPTH) + 0.5f * (h->lf - 7.0f));
    h->fe *= h->fdec;
    if (fc > 0.45f * (float)s->rate)
        fc = 0.45f * (float)s->rate;
    g = tanf(3.14159265f * fc / rate);           /* a 4-pole ladder, zero-delay feedback, the input saturating */
    G = g / (1.0f + g);
    G2 = G * G;
    G4 = G2 * G2;
    r = 1.0f / (1.0f + k * G4);
    for (int o = 0; o < HADES_OS; o++) {
        float sig, u;
        h->ph += dt;
        if (h->ph >= 1.0f)
            h->ph -= 1.0f;
        h->sph += 0.5f * dt;                     /* (the sub: a square an octave down) */
        if (h->sph >= 1.0f)
            h->sph -= 1.0f;
        x = (1.0f - w) * (1.0f - 2.0f * h->ph + blep(h->ph, dt)) + w * sq_bl(h->ph, dt);
        if (det) {
            h->ph2 += dt2;
            if (h->ph2 >= 1.0f)
                h->ph2 -= 1.0f;
            x = (1.0f - HADES_SECOND) * x +
                HADES_SECOND * ((1.0f - w) * (1.0f - 2.0f * h->ph2 + blep(h->ph2, dt2)) + w * sq_bl(h->ph2, dt2));
        }
        x = 0.7f * x + sublev * sq_bl(h->sph, 0.5f * dt);
        if (fold > 0.0f) {                       /* the wavefolder: folded back over itself as it is pushed */
            const float d = x - h->fx, mid = x - 0.5f * d;
            const float y = fabsf(d) < 1e-2f ? sinf(push * mid) : (cosf(push * h->fx) - cosf(push * x)) / (push * d);
            h->fx = x;                           /* (at an edge of the wave, which runs through many folds at once, */
            x = (1.0f - fold) * mid + fold * y;  /* its mean over the way: a point of it would be any of them) */
        }
        sig = (G2 * G * h->st[0] + G2 * h->st[1] + G * h->st[2] + h->st[3]) * (1.0f - G);
        u = soft(x - k * (G4 * x + sig) * r);
        for (int i = 0; i < 4; i++) {
            const float v = (u - h->st[i]) * G, y = v + h->st[i];
            h->st[i] = y + v;
            u = y;
        }
        h->os[h->osi] = soft(u * makeup) * level;
        h->osi = (uint8_t)((h->osi + 1) % HADES_TAPS);
    }
    if (!det)
        h->ph2 = h->ph;                          /* (Detune turned up on a note: from the same place) */
    x = 0.0f;
    for (int i = 0; i < HADES_TAPS / 2; i++) {   /* (osi: the oldest) */
        const int a = h->osi + i, b = h->osi + HADES_TAPS - 1 - i;
        x += HADES_FIR[i] * (h->os[a < HADES_TAPS ? a : a - HADES_TAPS] + h->os[b < HADES_TAPS ? b : b - HADES_TAPS]);
    }
    x = x * h->amp * HADES_GAIN * sound_trim(s->hcc[SND_TRIM]) + h->click;
    h->click *= h->cdec;
    h->last = x;
    return x;
}

static int hades_sounding(const snd_t *s) { return s->hades.gate || s->hades.amp > 0.0f || fabsf(s->hades.click) > 1e-5f; }

static void hades_midi(snd_t *s, const uint8_t *m, int len)
{
    snd_hades_t *h = &s->hades;
    const int k = m[0] & 0xF0;
    if (len < 3)
        return;
    if (k == 0x90 && m[2])
        hades_on(s, m[1] & 127);
    else if (k == 0x80 || k == 0x90)
        hades_off(s, m[1] & 127);
    else if (k == 0xE0)
        h->bend = ((float)((m[1] & 127) | (m[2] & 127) << 7) / 8192.0f - 1.0f) * (float)h->brange;
    else if (k == 0xB0) {
        const int c = m[1] & 127;
        if (c == 120 || c == 123) {
            h->nheld = 0;
            if (h->gate || h->amp > 0.0f)
                h->gate = 0, h->rel = fdec(s, 10.0f);
        } else if (c == 101 || c == 100)
            h->rpn[c == 100] = m[2] & 127;
        else if (c == 6 && !h->rpn[0] && !h->rpn[1])   /* RPN 0: the bend range */
            h->brange = (uint8_t)(m[2] < 1 ? 1 : m[2] > 24 ? 24 : m[2]);
        else if (c == 121)
            h->bend = 0.0f, s->hcc[SND_H_WHEEL] = 0;
        else if (c != 38)
            s->hcc[c] = m[2] & 127;
    }
}

/* ------------------------------------------------------------------------------------ the kick (0.11.0) --- */

static float ck(const snd_t *s, int cc) { return (float)s->kcc[cc] * (1.0f / 127.0f); }

static void kick_defaults(snd_t *s)
{
    memset(s->kcc, 0, sizeof s->kcc);
    s->kcc[100] = 64;                            /* Tune: the sweep */
    s->kcc[101] = 64;                            /* Pitch: a fine tune, ±1 semitone (64: the note's own) */
    s->kcc[102] = 64;                            /* Decay */
    s->kcc[103] = 30;                            /* Harmonics */
    s->kcc[104] = 60;                            /* Pulse */
    s->kcc[105] = 20;                            /* Noise */
    s->kcc[106] = 64;                            /* Attack (scales the pulse and noise) */
    s->kcc[117] = 110;                           /* Volume (velocity scales up to it) */
    s->kcc[SND_TRIM] = 64;
}

static void kick_on(snd_t *s, int note, int vel)
{
    snd_kick_t *k = &s->kick;
    const float a = 2.0f * ck(s, 106), d = ck(s, 102);
    duck_hit(s, vel);
    k->click = k->on ? k->last : 0.0f;
    k->cdec = fdec(s, 6.0f);
    k->f = 440.0f * exp2f(((float)note - 69.0f) / 12.0f + ((float)s->kcc[101] - 64.0f) / (64.0f * 12.0f));
    k->sweep = 0.5f + 6.0f * ck(s, 100);
    k->sdec = expf(-1.0f / (0.012f * (float)s->rate));
    k->ph = 0.0f;
    k->amp = 1.0f;
    k->dec = fdec(s, 80.0f + 2400.0f * d * d);
    k->pulse = 6.0f * ck(s, 104) * a;            /* (an impulse into a band-pass: its ring is the click) */
    k->nz = ck(s, 105) * a;
    k->ndec = fdec(s, 25.0f);
    k->drive = 1.0f + 5.0f * ck(s, 103);
    k->gain = 0.7f * ((float)s->kcc[117] / 127.0f) * ((float)vel / 127.0f) * sound_trim(s->kcc[SND_TRIM]);
    svf_set(s, &k->lp, 5000.0f, 0.7f);
    svf_set(s, &k->bp, 3000.0f, 1.5f);
    k->on = 1;
}

static float kick_voice(snd_t *s)
{
    snd_kick_t *k = &s->kick;
    const float f = k->f * (1.0f + k->sweep);
    float x, lp;
    k->sweep *= k->sdec;
    x = soft(k->drive * sinf(TWO_PI * step(&k->ph, f * s->inv))) / soft(k->drive) * k->amp;
    x += svf_run(&k->bp, k->pulse, 0, 0);
    k->pulse = 0.0f;
    svf_run(&k->lp, white(s), &lp, 0);
    x += lp * k->nz;
    k->amp *= k->dec;
    k->nz *= k->ndec;
    x = x * k->gain + k->click;
    k->click *= k->cdec;
    k->last = x;
    if (k->amp < 1e-4f && k->nz < 1e-4f && k->click * k->click < 1e-10f)
        k->on = 0;
    return x;
}

static void kick_midi(snd_t *s, const uint8_t *m, int len)
{
    const int c = m[0] & 0xF0;
    if (len < 3)
        return;
    if (c == 0x90 && m[2])
        kick_on(s, m[1] & 127, m[2]);
    else if (c == 0xB0) {
        if (m[1] == 120 || m[1] == 123) {
            if (s->kick.on)
                s->kick.dec = s->kick.ndec = fdec(s, 10.0f);
        } else if (m[1] != 121)
            s->kcc[m[1] & 127] = m[2] & 127;
    }
}

/* ------------------------------------------------------------------------------------------------ the API --- */

void snd_set_rate(snd_t *s, int rate)
{
    s->rate = rate < 8000 ? 8000 : rate;
    s->inv = 1.0f / (float)s->rate;
    memset(&s->fx, 0, sizeof s->fx);             /* (0.16.0, the effects: lengths and times at the new rate) */
    mix_rate(s);
}

void snd_init(snd_t *s, int rate)
{
    memset(s, 0, sizeof *s);
    snd_set_rate(s, rate);
    s->noise = 0x12345678u;
    s->vary = 0x2468ACE1u;
    drums_defaults(s);
    s->scc[7] = 100;                             /* the sampler's volume */
    sampler_defaults(s);
    bass_defaults(s);
    kick_defaults(s);
    lead_defaults(s);
    for (int i = 0; i <= 1024; i++)
        s->sint[i] = sinf((float)i * (6.28318531f / 1024.0f));
    fm_defaults(s);
    jv_defaults(s);
    hades_defaults(s);
    for (int p = 0; p < SND_MIX_N; p++)          /* (0.16.0) the starting mix */
        snd_mix_set(s, p, snd_mix_default(p));
    mix_update(s);
    s->mixseen = 0;                              /* (0.24.0: what is set before the first block is there from it) */
}

void snd_set_chan(snd_t *s, int ch, int kit)
{
    if (ch >= 0 && ch < 16)
        __atomic_store_n(&s->chan_kit[ch], (uint8_t)(kit > 0 && kit < SND_NKIT ? kit : 0), __ATOMIC_RELAXED);
}

int snd_chan(const snd_t *s, int ch)
{
    return ch >= 0 && ch < 16 ? __atomic_load_n(&s->chan_kit[ch], __ATOMIC_RELAXED) : 0;
}

int snd_push(snd_t *s, int64_t when, int now, const uint8_t *m, int len)
{
    const uint32_t w = __atomic_load_n(&s->qw, __ATOMIC_RELAXED), r = __atomic_load_n(&s->qr, __ATOMIC_ACQUIRE);
    snd_ev_t *e;
    if (len < 1 || len > 3)
        return 1;
    if (w - r >= SND_QN) {
        __atomic_add_fetch(&s->dropped, 1u, __ATOMIC_RELAXED);
        return 0;
    }
    e = &s->q[w & (SND_QN - 1u)];
    e->when = when;
    e->now = (uint8_t)now;
    e->len = (uint8_t)len;
    memcpy(e->m, m, (size_t)len);
    __atomic_store_n(&s->qw, w + 1u, __ATOMIC_RELEASE);
    return 1;
}

void snd_midi(snd_t *s, const uint8_t *m, int len)
{
    if (len < 1 || m[0] < 0x80 || m[0] >= 0xF0)
        return;
    switch (snd_chan(s, m[0] & 15)) {
    case SND_DRUMS: drums_midi(s, m, len); break;
    case SND_SAMPLER: sampler_midi(s, m, len); break;
    case SND_BASS: bass_midi(s, m, len); break;
    case SND_KICK: kick_midi(s, m, len); break;
    case SND_LEAD: lead_midi(s, m, len); break;
    case SND_FM: fm_midi(s, m, len); break;
    case SND_JV: jv_midi(s, m, len); break;
    case SND_HADES: hades_midi(s, m, len); break;
    default: break;
    }
}

/* ----------------------------------------------------------------------------------------- the mix (0.16.0) --- */

/* each kit's bus: 0 the drums', 1 the bass's, 2 straight to the master */
static const uint8_t KIT_BUS[SND_NKIT] = {2, 0, 0, 1, 0, 2, 2, 2, 1};
/* the reverb, after Freeverb (Jezar at Dreampoint, public domain): its combs' and all-passes' lengths at 44.1 kHz,
 * the right side's 23 frames longer; its input gain (Freeverb's, for a mono send) and our return's */
static const int RV_COMB[SND_RV_NC] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
static const int RV_AP[SND_RV_NA] = {556, 441, 341, 225};
#define RV_SPREAD 23
#define RV_IN 0.03f
#define RV_RET 2.0f                              /* (a send at 0 dB: the room about as loud as the dry sound) */
#define RV_IDLE 8192u                            /* frames of silence in and out: the reverb's memory is spent */
#define QUIET_IN 1e-6f                           /* (-120 dB) */
#define QUIET_OUT 1e-5f                          /* (-100 dB) */
/* the delay's times, in beats */
static const float DL_BEATS[SND_DT_N] = {0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 2.0f / 3.0f, 1.0f, 1.5f, 2.0f};

static float mix_gain(int v) { return v <= 0 ? 0.0f : powf(10.0f, (float)(v - 100) * 0.02f); }   /* 0.4 dB a step */

int snd_mix_default(int p)
{
    /* the starting mix, from measuring the styles' demos: every kit at 0 dB but the Hades-style bass (4 dB hotter
     * than the 303-style one); a touch of room on the drums and the sampler (0.31.0: about 24 dB under a snare; it was
     * 14, too much for Grumo in every style), more on the
     * keys (10 to 12 dB under); echoes on the lead and the FM (the first 14 dB under); the drum bus held together,
     * the bass a little and ducked 6 dB at each kick; the master at 0 dB (the whole band's peaks go 5 dB into the
     * soft clip, as before the mix: its saturation is part of the sound Grumo has heard; the master takes it out) */
    static const uint8_t REV[SND_NKIT] = {0, 36, 38, 0, 0, 57, 66, 68, 0};
    static const uint8_t DLY[SND_NKIT] = {0, 0, 0, 0, 0, 65, 65, 0, 0};
    if (p >= SND_MIX_LEVEL && p < SND_MIX_LEVEL + 16)
        return p == SND_MIX_LEVEL + SND_HADES ? 90 : 100;
    if (p >= SND_MIX_REV && p < SND_MIX_REV + 16)
        return p - SND_MIX_REV < SND_NKIT ? REV[p - SND_MIX_REV] : 0;
    if (p >= SND_MIX_DLY && p < SND_MIX_DLY + 16)
        return p - SND_MIX_DLY < SND_NKIT ? DLY[p - SND_MIX_DLY] : 0;
    switch (p) {
    case SND_MIX_DCOMP: return 45;
    case SND_MIX_BCOMP: return 35;
    case SND_MIX_DUCK: return 45;
    case SND_MIX_RSIZE: return 64;
    case SND_MIX_RLEVEL: return 100;
    case SND_MIX_DTIME: return SND_DT_8D;
    case SND_MIX_DFB: return 45;
    case SND_MIX_DLEVEL: return 100;
    case SND_MIX_MASTER: return 100;
    default: return 0;
    }
}

int snd_mix_saved(int p, int v, int ver)          /* (a setting left at its old starting value takes the new one) */
{
    if (ver < 2 && ((p == SND_MIX_REV + SND_DRUMS && v == 60) || (p == SND_MIX_REV + SND_SAMPLER && v == 62)))
        return snd_mix_default(p);
    return v;
}

static uint8_t mix_val(int v) { return (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v); }

static int mix_withdraw(snd_t *s)                /* (the setter's side) 1: a mix was waiting, now ours again */
{
    for (;;) {
        uint32_t w = 1;
        if (__atomic_compare_exchange_n(&s->mixwait, &w, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return 1;
        if (!w)
            return 0;
    }                                            /* (2: the audio side is copying it, a moment) */
}

void snd_mix_set(snd_t *s, int p, int v)
{
    if (p < 0 || p >= SND_MIX_N)
        return;
    if (mix_withdraw(s)) {                       /* (0.24.0: a change made now stays when the waiting mix comes) */
        s->mixnext[p] = mix_val(v);              /* (of no use, and no harm, in a scene without a mix) */
        __atomic_store_n(&s->mixwait, 1u, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&s->mix[p], mix_val(v), __ATOMIC_RELAXED);
    __atomic_add_fetch(&s->mixgen, 1u, __ATOMIC_RELEASE);
}

void snd_mix_at(snd_t *s, const uint8_t *v, int64_t when)
{
    mix_withdraw(s);
    if (when <= 0) {
        for (int p = 0; p < SND_MIX_N; p++)
            __atomic_store_n(&s->mix[p], mix_val(v[p]), __ATOMIC_RELAXED);
        __atomic_add_fetch(&s->mixgen, 1u, __ATOMIC_RELEASE);
        return;
    }
    snd_scene_at(s, v, 0, 0, when);
}

int snd_scene_at(snd_t *s, const uint8_t *v, const uint8_t (*msg)[3], int n, int64_t when)
{
    mix_withdraw(s);
    if (n < 0 || n > SND_SCENE_N)
        return 0;
    for (int p = 0; v && p < SND_MIX_N; p++)
        s->mixnext[p] = mix_val(v[p]);
    s->scenemix = v != 0;
    if (n)
        memcpy(s->scene, msg, (size_t)n * 3u);
    s->scenen = n;
    __atomic_store_n(&s->mixwhen, when, __ATOMIC_RELAXED);
    __atomic_store_n(&s->mixwait, 1u, __ATOMIC_RELEASE);
    return 1;
}

static int mix_due(const snd_t *s, int64_t t0, int n)   /* (the audio side) the waiting mix's frame in this block, or n */
{
    int64_t d;
    if (__atomic_load_n(&s->mixwait, __ATOMIC_ACQUIRE) != 1u)
        return n;
    d = __atomic_load_n(&s->mixwhen, __ATOMIC_RELAXED) - t0;
    if (d <= 0)
        return 0;
    d = d >= (int64_t)1000000000 ? n : d * s->rate / 1000000000LL;
    return d < n ? (int)d : n;
}

static void mix_take(snd_t *s, int64_t t0, int n)
{
    uint32_t w = 1;
    if (!__atomic_compare_exchange_n(&s->mixwait, &w, 2u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return;
    if (__atomic_load_n(&s->mixwhen, __ATOMIC_RELAXED) - t0 > (int64_t)n * 1000000000LL / s->rate) {
        __atomic_store_n(&s->mixwait, 1u, __ATOMIC_RELEASE);   /* (another one meanwhile, for later) */
        return;
    }
    if (s->scenemix) {
        for (int p = 0; p < SND_MIX_N; p++)
            __atomic_store_n(&s->mix[p], s->mixnext[p], __ATOMIC_RELAXED);
        __atomic_add_fetch(&s->mixgen, 1u, __ATOMIC_RELEASE);
    }
    for (int i = 0; i < s->scenen; i++)          /* (0.25.0: the instruments' programs and knobs) */
        snd_midi(s, s->scene[i], (s->scene[i][0] & 0xE0) == 0xC0 ? 2 : 3);
    __atomic_store_n(&s->mixwait, 0u, __ATOMIC_RELEASE);
}

static void glide_to(snd_glide_t *g, float to, uint32_t n)   /* over n frames; 0 at once */
{
    if (!n) {
        g->v = g->to = to;
        g->left = 0;
    } else if (to != g->to) {
        g->to = to;
        g->left = n;
        g->step = (to - g->v) / (float)n;
    }
}

static float glide(snd_glide_t *g)               /* the next frame's */
{
    if (g->left)
        g->v = --g->left ? g->v + g->step : g->to;
    return g->v;
}

int snd_mix_get(const snd_t *s, int p) { return p >= 0 && p < SND_MIX_N ? __atomic_load_n(&s->mix[p], __ATOMIC_RELAXED) : 0; }

void snd_mix_neutral(snd_t *s)
{
    for (int p = 0; p < SND_MIX_N; p++)
        snd_mix_set(s, p, p < SND_MIX_REV || p == SND_MIX_MASTER ? 100 : p == SND_MIX_RSIZE || p == SND_MIX_DTIME ||
                    p == SND_MIX_RLEVEL || p == SND_MIX_DLEVEL ? snd_mix_default(p) : 0);
}

void snd_set_tempo(snd_t *s, int bpm10) { __atomic_store_n(&s->tempo10, (int32_t)(bpm10 < 0 ? 0 : bpm10), __ATOMIC_RELAXED); }

static void mix_update(snd_t *s)                 /* (the audio side) the settings, when they have changed */
{
    const uint32_t g = __atomic_load_n(&s->mixgen, __ATOMIC_ACQUIRE);
    uint8_t m[SND_MIX_N];
    uint32_t gl;
    if (g == s->mixseen)
        return;
    gl = s->mixseen ? (uint32_t)(0.005f * (float)s->rate) : 0u;   /* (0.24.0: 5 ms, no step; the first time at once) */
    s->mixseen = g;
    for (int i = 0; i < SND_MIX_N; i++)
        m[i] = __atomic_load_n(&s->mix[i], __ATOMIC_RELAXED);
    for (int k = 0; k < 16; k++) {
        glide_to(&s->mlvl[k], mix_gain(m[SND_MIX_LEVEL + k]), gl);
        glide_to(&s->mrev[k], mix_gain(m[SND_MIX_REV + k]), gl);
        glide_to(&s->mdly[k], mix_gain(m[SND_MIX_DLY + k]), gl);
    }
    glide_to(&s->master, mix_gain(m[SND_MIX_MASTER]), gl);
    glide_to(&s->rret, mix_gain(m[SND_MIX_RLEVEL]) * RV_RET, gl);
    glide_to(&s->dret, mix_gain(m[SND_MIX_DLEVEL]), gl);
    s->dfb = 0.85f * (float)m[SND_MIX_DFB] / 127.0f;
    for (int b = 0; b < 2; b++) {                /* more: a lower threshold, a higher ratio (to 4:1), more make-up */
        const float a = (float)m[b ? SND_MIX_BCOMP : SND_MIX_DCOMP] / 127.0f;
        float *c = s->comp[b];
        c[0] = (b ? -10.0f : -8.0f) - 16.0f * a;
        c[1] = 1.0f - 1.0f / (1.0f + 3.0f * a);
        c[2] = (b ? 4.5f : 7.5f) * a;           /* (about what it takes off the styles' demos, on average) */
        c[3] = a > 0.0f ? 1.0f : 0.0f;
    }
    s->duck = 1.0f - powf(10.0f, -0.9f * (float)m[SND_MIX_DUCK] / 127.0f);   /* (to 18 dB) */
    {
        const float sz = (float)m[SND_MIX_RSIZE] / 127.0f;
        s->rvfb = 0.7f + 0.28f * sz;             /* (Freeverb's room size) */
        s->rvd1 = 0.2f + 0.2f * sz;              /* (its damping: a bigger room, darker) */
        s->rvd2 = 1.0f - s->rvd1;
    }
    s->dldiv = m[SND_MIX_DTIME] < SND_DT_N ? m[SND_MIX_DTIME] : SND_DT_8D;
}

static float one_pole(const snd_t *s, float hz) { return 1.0f - expf(-TWO_PI * hz * s->inv); }
static float per_frame(const snd_t *s, float ms) { return 1.0f - expf(-1000.0f / (ms * (float)s->rate)); }

static void mix_quiet(snd_t *s)                  /* the mix's state at rest: effects idle and empty of sound */
{
    s->cenv[0] = s->cenv[1] = 0.0f;
    s->cgain[0] = s->cgain[1] = 1.0f;
    s->dk = s->dkt = 0.0f;
    s->dkhold = 0;
    s->rvhp = 0.0f;
    memset(s->rvst, 0, sizeof s->rvst);
    memset(s->rvi, 0, sizeof s->rvi);
    s->rvquiet = RV_IDLE;
    s->dlquiet = 0x40000000u;
    s->dlen = 0.0f;
    s->dlpos = 0;
    s->dllp[0] = s->dllp[1] = s->dlhp[0] = s->dlhp[1] = 0.0f;
}

static void mix_rate(snd_t *s)                   /* (snd_set_rate) what depends on the rate */
{
    const float r = (float)s->rate / 44100.0f;
    for (int c = 0; c < 2; c++) {
        for (int k = 0; k < SND_RV_NC; k++) {
            const int l = (int)((float)(RV_COMB[k] + c * RV_SPREAD) * r + 0.5f);
            s->rvlen[c][k] = l < 1 ? 1 : l > SND_RV_CMAX ? SND_RV_CMAX : l;
        }
        for (int k = 0; k < SND_RV_NA; k++) {
            const int l = (int)((float)(RV_AP[k] + c * RV_SPREAD) * r + 0.5f);
            s->rvlen[c][SND_RV_NC + k] = l < 1 ? 1 : l > SND_RV_AMAX ? SND_RV_AMAX : l;
        }
    }
    s->catt[0] = per_frame(s, 3.0f);             /* the drum bus: most of a hit's front through, its body held */
    s->crel[0] = per_frame(s, 120.0f);
    s->catt[1] = per_frame(s, 8.0f);             /* the bass bus */
    s->crel[1] = per_frame(s, 160.0f);
    s->dkatt = per_frame(s, 2.0f);
    s->rvhpa = one_pole(s, 150.0f);
    s->dlglide = per_frame(s, 150.0f);
    s->dllpa = one_pole(s, 4500.0f);
    s->dlhpa = one_pole(s, 160.0f);
    mix_quiet(s);
}

static float beat_frames(const snd_t *s)         /* a beat at the delay's tempo */
{
    int t = __atomic_load_n(&s->tempo10, __ATOMIC_RELAXED);
    if (t <= 0)
        t = s->tempo > 0.0f ? (int)(s->tempo * 10.0f) : 1200;
    return 600.0f / (float)t * (float)s->rate;
}

static void duck_hit(snd_t *s, int vel)          /* a kick, now: the bass bus dips and comes back in half a beat */
{
    const float d = s->duck * (vel >= 100 ? 1.0f : (float)vel / 100.0f);
    float rel;
    if (d <= 0.0f)
        return;
    if (!s->dkhold || d > s->dkt)
        s->dkt = d;
    s->dkhold = (uint32_t)(0.02f * (float)s->rate);   /* (20 ms at its depth) */
    rel = 0.5f * beat_frames(s);
    if (rel < 0.06f * (float)s->rate)
        rel = 0.06f * (float)s->rate;
    if (rel > 0.4f * (float)s->rate)
        rel = 0.4f * (float)s->rate;
    s->dkrel = s->dkt / rel;
}

static void bus_comp(snd_t *s, int b, float *x, int n)   /* a stereo bus, in place: feed-forward, a 6 dB knee */
{
    const float *c = s->comp[b];
    float env = s->cenv[b], g = s->cgain[b];
    if (c[3] == 0.0f) {
        s->cenv[b] = 0.0f;
        s->cgain[b] = 1.0f;
        return;
    }
    for (int i = 0; i < n; i += 16) {
        const int m = n - i < 16 ? n - i : 16;
        float over, gr, st;
        for (int j = i; j < i + m; j++) {
            const float a = fmaxf(fabsf(x[2 * j]), fabsf(x[2 * j + 1]));
            env += (a > env ? s->catt[b] : s->crel[b]) * (a - env);
        }
        if (env < 1e-20f)
            env = 0.0f;
        over = 20.0f * log10f(env + 1e-9f) - c[0];
        gr = over <= -3.0f ? 0.0f : over >= 3.0f ? over * c[1] : c[1] * (over + 3.0f) * (over + 3.0f) / 12.0f;
        st = (powf(10.0f, (c[2] - gr) * 0.05f) - g) / (float)m;   /* (to the gain over these frames) */
        for (int j = i; j < i + m; j++) {
            g += st;
            x[2 * j] *= g;
            x[2 * j + 1] *= g;
        }
    }
    s->cenv[b] = env;
    s->cgain[b] = g;
}

static void bus_duck(snd_t *s, float *x, int n)  /* the bass bus (NULL: silent, the state goes on) */
{
    for (int i = 0; i < n && (s->dkhold || s->dk > 0.0f); i++) {
        if (s->dkhold) {
            s->dk += (s->dkt - s->dk) * s->dkatt;
            s->dkhold--;
        } else if ((s->dk -= s->dkrel) < 0.0f)
            s->dk = 0.0f;
        if (x) {
            x[2 * i] *= 1.0f - s->dk;
            x[2 * i + 1] *= 1.0f - s->dk;
        }
    }
}

static void reverb(snd_t *s, int fed, float *out, int n)   /* the send (fx.sr, if fed) in, added to out */
{
    float *sr = s->fx.sr, *o2[2] = {s->fx.kb, s->fx.kb + SND_CHUNK};
    float pin = 0.0f, pout = 0.0f;
    if (fed)
        for (int i = 0; i < n; i++)
            pin = fmaxf(pin, fabsf(sr[i]));
    if (pin < QUIET_IN && s->rvquiet >= RV_IDLE)
        return;
    for (int i = 0; i < n; i++) {                /* (a high-pass first: the lows stay dry) */
        const float x = fed ? sr[i] : 0.0f;
        s->rvhp += s->rvhpa * (x - s->rvhp);
        sr[i] = (x - s->rvhp) * RV_IN;
    }
    if (fabsf(s->rvhp) < 1e-20f)
        s->rvhp = 0.0f;
    for (int c = 0; c < 2; c++) {
        float *o = o2[c];
        memset(o, 0, (size_t)n * sizeof *o);
        for (int k = 0; k < SND_RV_NC; k++) {    /* the combs, side by side */
            float *buf = s->fx.rvc[c][k], st = s->rvst[c][k];
            int p = s->rvi[c][k];
            const int len = s->rvlen[c][k];
            for (int i = 0; i < n; i++) {
                const float y = buf[p];
                st = y * s->rvd2 + st * s->rvd1;
                if (fabsf(st) < 1e-20f)
                    st = 0.0f;
                buf[p] = sr[i] + st * s->rvfb;
                if (++p >= len)
                    p = 0;
                o[i] += y;
            }
            s->rvst[c][k] = st;
            s->rvi[c][k] = p;
        }
        for (int k = 0; k < SND_RV_NA; k++) {    /* then the all-passes, one after another */
            float *buf = s->fx.rva[c][k];
            int p = s->rvi[c][SND_RV_NC + k];
            const int len = s->rvlen[c][SND_RV_NC + k];
            for (int i = 0; i < n; i++) {
                const float b = buf[p];
                float w = o[i] + b * 0.5f;
                if (fabsf(w) < 1e-20f)
                    w = 0.0f;
                buf[p] = w;
                o[i] = b - o[i];
                if (++p >= len)
                    p = 0;
            }
            s->rvi[c][SND_RV_NC + k] = p;
        }
    }
    for (int i = 0; i < n; i++) {
        const float g = glide(&s->rret);
        out[2 * i] += o2[0][i] * g;
        out[2 * i + 1] += o2[1][i] * g;
        pout = fmaxf(pout, fmaxf(fabsf(o2[0][i]), fabsf(o2[1][i])));
    }
    if (pin < QUIET_IN && pout < QUIET_OUT)
        s->rvquiet = s->rvquiet < RV_IDLE ? s->rvquiet + (uint32_t)n : RV_IDLE;
    else
        s->rvquiet = 0;
}

static void delay(snd_t *s, int fed, float *out, int n)    /* the send (fx.sd, if fed) in, added to out: ping-pong,
                                                            * left first, each echo darker */
{
    const uint32_t mask = SND_DL_MAX - 1u;
    float *sd = s->fx.sd, *dl0 = s->fx.dl[0], *dl1 = s->fx.dl[1], pin = 0.0f, pout = 0.0f, target;
    if (fed)
        for (int i = 0; i < n; i++)
            pin = fmaxf(pin, fabsf(sd[i]));
    if (pin < QUIET_IN && s->dlquiet > (uint32_t)s->dlen + SND_CHUNK)
        return;
    target = DL_BEATS[s->dldiv] * beat_frames(s);
    if (target > (float)(SND_DL_MAX - 4u))
        target = (float)(SND_DL_MAX - 4u);
    if (target < 2.0f)
        target = 2.0f;
    if (s->dlquiet > (uint32_t)s->dlen + SND_CHUNK)   /* (from idle: straight to the time, no glide) */
        s->dlen = target;
    for (int i = 0; i < n; i++) {
        uint32_t d, a;
        float fr, yl, yr, wl, wr;
        const float g = glide(&s->dret);
        s->dlen += (target - s->dlen) * s->dlglide;
        d = (uint32_t)s->dlen;
        fr = s->dlen - (float)d;
        a = (s->dlpos - d) & mask;
        yl = dl0[a] + (dl0[(a - 1u) & mask] - dl0[a]) * fr;
        yr = dl1[a] + (dl1[(a - 1u) & mask] - dl1[a]) * fr;
        wl = (fed ? sd[i] : 0.0f) + yr * s->dfb;
        wr = yl * s->dfb;
        s->dllp[0] += s->dllpa * (wl - s->dllp[0]);
        s->dllp[1] += s->dllpa * (wr - s->dllp[1]);
        s->dlhp[0] += s->dlhpa * (s->dllp[0] - s->dlhp[0]);
        s->dlhp[1] += s->dlhpa * (s->dllp[1] - s->dlhp[1]);
        wl = s->dllp[0] - s->dlhp[0];
        wr = s->dllp[1] - s->dlhp[1];
        dl0[s->dlpos & mask] = fabsf(wl) < 1e-20f ? 0.0f : wl;
        dl1[s->dlpos & mask] = fabsf(wr) < 1e-20f ? 0.0f : wr;
        s->dlpos++;
        out[2 * i] += yl * g;
        out[2 * i + 1] += yr * g;
        pout = fmaxf(pout, fmaxf(fabsf(yl), fabsf(yr)));
    }
    for (int c = 0; c < 2; c++) {
        if (fabsf(s->dllp[c]) < 1e-20f)
            s->dllp[c] = 0.0f;
        if (fabsf(s->dlhp[c]) < 1e-20f)
            s->dlhp[c] = 0.0f;
    }
    if (pin < QUIET_IN && pout < QUIET_OUT)
        s->dlquiet = s->dlquiet < 0x40000000u ? s->dlquiet + (uint32_t)n : 0x40000000u;
    else
        s->dlquiet = 0;
}

static int drums_sounding(const snd_t *s)
{
    for (int d = 0; d < SND_NDRUM; d++)
        if (s->v[d].on)
            return 1;
    return 0;
}

static int pads_sounding(const snd_t *s)
{
    for (int p = 0; p < SND_NPAD; p++)
        if (s->pv[p].on)
            return 1;
    return 0;
}

static int kit_sounding(const snd_t *s, int k)
{
    switch (k) {
    case SND_DRUMS: return drums_sounding(s);
    case SND_SAMPLER: return pads_sounding(s);
    case SND_BASS: return bass_sounding(s);
    case SND_KICK: return s->kick.on;
    case SND_LEAD: return lead_sounding(s);
    case SND_FM: return fm_sounding(s);
    case SND_JV: return jv_sounding(s);
    case SND_HADES: return hades_sounding(s);
    default: return 0;
    }
}

static void kit_run(snd_t *s, int k, float *lr, int n)   /* a kit's n frames, added to lr */
{
    switch (k) {
    case SND_DRUMS: {
        const float dvol = (float)s->cc[7] * (1.0f / 100.0f);
        for (int d = 0; d < SND_NDRUM; d++) {
            snd_voice_t *v = &s->v[d];
            const float l = v->pl * dvol, r = v->pr * dvol;
            for (int i = 0; i < n && v->on; i++) {
                const float x = voice(s, d);
                lr[2 * i] += x * l;
                lr[2 * i + 1] += x * r;
            }
        }
        break;
    }
    case SND_SAMPLER: {
        const float svol = (float)s->scc[7] * (1.0f / 100.0f);
        for (int p = 0; p < SND_NPAD; p++) {     /* (a sound replaced in its slot: stopped) */
            snd_pv_t *v = &s->pv[p];
            float l, r;
            if (v->on && snd_slot_get(s, v->slot) != v->smp)
                v->on = 0;
            l = v->pl * svol;
            r = v->pr * svol;
            for (int i = 0; i < n && v->on; i++) {
                const float x = pad_voice(v);
                lr[2 * i] += x * l;
                lr[2 * i + 1] += x * r;
            }
        }
        break;
    }
    case SND_BASS: {                             /* (0.11.0) the bass and the kick, in the middle */
        const float bv = (float)s->bcc[7] * (1.0f / 100.0f);
        for (int i = 0; i < n; i++) {
            const float x = bass_voice(s) * bv;
            lr[2 * i] += x;
            lr[2 * i + 1] += x;
        }
        break;
    }
    case SND_KICK:
        for (int i = 0; i < n && s->kick.on; i++) {
            const float x = kick_voice(s);
            lr[2 * i] += x;
            lr[2 * i + 1] += x;
        }
        break;
    case SND_LEAD: {                             /* (0.12.0) */
        const float lv = (float)s->lcc[7] * (1.0f / 100.0f);
        for (int i = 0; i < n; i++) {
            const float x = lead_voice(s) * lv;
            lr[2 * i] += x;
            lr[2 * i + 1] += x;
        }
        break;
    }
    case SND_FM: fm_run(s, lr, n); break;       /* (0.13.0) */
    case SND_JV: jv_run(s, lr, n); break;       /* (0.14.0) */
    case SND_HADES: {                            /* (0.15.0) in the middle */
        const float hv = (float)s->hcc[7] * (1.0f / 100.0f);
        for (int i = 0; i < n; i++) {
            const float x = hades_voice(s) * hv;
            lr[2 * i] += x;
            lr[2 * i + 1] += x;
        }
        break;
    }
    default: break;
    }
}

static void mix_block(snd_t *s, float *lr, int n)   /* n <= SND_CHUNK frames: the kits through the mix */
{
    float *kb = s->fx.kb, *sr = s->fx.sr, *sd = s->fx.sd;
    int used[3] = {0, 0, 0}, rv = 0, dl = 0;
    const size_t two = (size_t)n * 2u * sizeof *lr;
    for (int k = SND_DRUMS; k < SND_NKIT; k++) {
        const int b = KIT_BUS[k];
        float g;
        float *o = s->fx.bus[b];
        if (!kit_sounding(s, k)) {               /* (silent: its gains go where they are going) */
            glide_to(&s->mlvl[k], s->mlvl[k].to, 0);
            glide_to(&s->mrev[k], s->mrev[k].to, 0);
            glide_to(&s->mdly[k], s->mdly[k].to, 0);
            continue;
        }
        if (!used[b]) {
            memset(o, 0, two);
            used[b] = 1;
        }
        memset(kb, 0, two);
        kit_run(s, k, kb, n);
        if (s->mlvl[k].left || s->mrev[k].left || s->mdly[k].left) {   /* (0.24.0) its gains on their way: by frame */
            if (!rv)
                memset(sr, 0, (size_t)n * sizeof *sr);
            if (!dl)
                memset(sd, 0, (size_t)n * sizeof *sd);
            rv = dl = 1;
            for (int i = 0; i < n; i++) {
                const float l = glide(&s->mlvl[k]), r = kb[2 * i] * l, q = kb[2 * i + 1] * l, m = 0.5f * (r + q);
                o[2 * i] += r;
                o[2 * i + 1] += q;
                sr[i] += m * glide(&s->mrev[k]);
                sd[i] += m * glide(&s->mdly[k]);
            }
            continue;
        }
        g = s->mlvl[k].v;
        if (g == 0.0f)
            continue;
        for (int i = 0; i < 2 * n; i++)
            o[i] += kb[i] * g;
        if (s->mrev[k].v > 0.0f) {               /* (the sends: after the level, the two sides as one) */
            const float r = 0.5f * g * s->mrev[k].v;
            if (!rv)
                memset(sr, 0, (size_t)n * sizeof *sr);
            rv = 1;
            for (int i = 0; i < n; i++)
                sr[i] += (kb[2 * i] + kb[2 * i + 1]) * r;
        }
        if (s->mdly[k].v > 0.0f) {
            const float r = 0.5f * g * s->mdly[k].v;
            if (!dl)
                memset(sd, 0, (size_t)n * sizeof *sd);
            dl = 1;
            for (int i = 0; i < n; i++)
                sd[i] += (kb[2 * i] + kb[2 * i + 1]) * r;
        }
    }
    if (used[0])                                 /* the drum bus, compressed; the bass bus, compressed and ducked */
        bus_comp(s, 0, s->fx.bus[0], n);
    else {
        s->cenv[0] = 0.0f;
        s->cgain[0] = s->comp[0][3] != 0.0f ? powf(10.0f, s->comp[0][2] * 0.05f) : 1.0f;
    }
    if (used[1]) {
        bus_comp(s, 1, s->fx.bus[1], n);
        bus_duck(s, s->fx.bus[1], n);
    } else {
        s->cenv[1] = 0.0f;
        s->cgain[1] = s->comp[1][3] != 0.0f ? powf(10.0f, s->comp[1][2] * 0.05f) : 1.0f;
        bus_duck(s, 0, n);
    }
    memset(lr, 0, two);
    for (int b = 0; b < 3; b++)
        if (used[b])
            for (int i = 0; i < 2 * n; i++)
                lr[i] += s->fx.bus[b][i];
    reverb(s, rv, lr, n);
    delay(s, dl, lr, n);
    for (int i = 0; i < n; i++) {
        const float g = 0.8f * glide(&s->master);
        lr[2 * i] = soft(lr[2 * i] * g);
        lr[2 * i + 1] = soft(lr[2 * i + 1] * g);
    }
}

void snd_run(snd_t *s, float *lr, int n)
{
    mix_update(s);
    while (n > 0) {
        const int m = n < SND_CHUNK ? n : SND_CHUNK;
        mix_block(s, lr, m);
        lr += 2 * m;
        n -= m;
    }
    __atomic_add_fetch(&s->epoch, 1u, __ATOMIC_RELEASE);
}

void snd_copy(snd_t *dst, const snd_t *src)
{
    memcpy(dst, src, offsetof(snd_t, fx));
    dst->qw = dst->qr = dst->dropped = 0;
    dst->mixwait = 0;
    dst->npend = 0;
    for (int d = 0; d < SND_NDRUM; d++)
        dst->v[d].on = dst->v[d].rem = 0;
    for (int p = 0; p < SND_NPAD; p++)
        dst->pv[p].on = 0;
    dst->bass.gate = dst->bass.nheld = 0;
    dst->bass.ae = dst->bass.att = dst->bass.last = dst->bass.click = 0.0f;
    dst->kick.on = 0;
    dst->kick.last = dst->kick.click = 0.0f;
    dst->lead.gate = dst->lead.stage = dst->lead.nheld = 0;
    dst->lead.amp = dst->lead.last = dst->lead.click = 0.0f;
    for (int i = 0; i < SND_FM_NV; i++)
        dst->fm.v[i].on = 0;
    dst->fm.dcx = dst->fm.dcy = 0.0f;
    for (int i = 0; i < SND_JV_NV; i++)
        dst->jv[i].on = 0;
    memset(dst->jdc, 0, sizeof dst->jdc);
    dst->hades.gate = dst->hades.nheld = 0;
    dst->hades.amp = dst->hades.last = dst->hades.click = 0.0f;
    dst->mixseen = dst->mixgen - 1u;             /* (its settings worked out again on its first block) */
    mix_quiet(dst);
}

void snd_run_list(snd_t *s, float *lr, int n, const snd_xev_t *ev, int nev, int *at, uint32_t *pos)
{
    int done = 0;
    while (done < n) {
        uint32_t next = *pos + (uint32_t)(n - done);
        while (*at < nev && ev[*at].frame <= *pos) {
            snd_midi(s, ev[*at].m, ev[*at].len);
            (*at)++;
        }
        if (*at < nev && ev[*at].frame < next)
            next = ev[*at].frame;
        snd_run(s, lr + 2 * done, (int)(next - *pos));
        done += (int)(next - *pos);
        *pos = next;
    }
}

static void le(uint8_t *p, uint32_t v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

void snd_wav24_header(uint8_t h[44], uint32_t frames, int rate)
{
    const uint32_t data = frames * 6u;
    memcpy(h, "RIFF", 4);
    le(h + 4, 36u + data, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    le(h + 16, 16, 4);
    le(h + 20, 1, 2);                            /* PCM */
    le(h + 22, 2, 2);                            /* stereo */
    le(h + 24, (uint32_t)rate, 4);
    le(h + 28, (uint32_t)rate * 6u, 4);
    le(h + 32, 6, 2);
    le(h + 34, 24, 2);
    memcpy(h + 36, "data", 4);
    le(h + 40, data, 4);
}

void snd_wav24(uint8_t *out, const float *lr, int n)
{
    for (int i = 0; i < 2 * n; i++) {
        const float x = lr[i] > 1.0f ? 1.0f : lr[i] < -1.0f ? -1.0f : lr[i];
        le(out + 3 * i, (uint32_t)(int32_t)lrintf(x * 8388607.0f), 3);
    }
}

#define XP_BLOCK 4096                            /* the export's block, frames */

/* the kept render through the limiter at its gain, in step with it (what the limiter holds back skipped, then run out) */
static int export_loud(snd_export_t *x, uint32_t n, int rate, float *lr, uint8_t *b)
{
    const float g = loud_find(x->work, x->keep, n, rate, x->target, &x->was, &x->got, &x->lim);
    loud_lim_t *l = &x->work->l;
    uint32_t skip, end;
    loud_lim_init(l, rate, g);
    skip = (uint32_t)loud_lim_delay(l);
    end = n + skip;
    for (uint32_t i = 0; i < end; i += XP_BLOCK) {
        const uint32_t k = end - i < XP_BLOCK ? end - i : XP_BLOCK, have = i >= n ? 0 : n - i < k ? n - i : k;
        const uint32_t s = i >= skip ? 0 : skip - i < k ? skip - i : k;
        memcpy(lr, x->keep + 2 * (size_t)(i < n ? i : n), sizeof *lr * 2 * have);
        memset(lr + 2 * have, 0, sizeof *lr * 2 * (k - have));
        loud_lim_run(l, lr, lr, (int)k);
        snd_wav24(b, lr + 2 * s, (int)(k - s));
        if (k > s && x->put(x->ctx, b, 6u * (size_t)(k - s)))
            return -1;
    }
    return 0;
}

int64_t snd_export(snd_t *s, const snd_xev_t *ev, int nev, uint32_t end, snd_export_t *x)
{
    float lr[2 * XP_BLOCK];
    uint8_t b[6 * XP_BLOCK], h[44];
    const uint32_t max = end + (uint32_t)(SND_TAIL_S * s->rate), fade = (uint32_t)(s->rate / 4);
    const int loud = x->target < 0.0f && x->keep && x->work;
    uint32_t pos = 0;
    int at = 0;
    x->was = x->got = LOUD_NONE;
    x->lim = 0.0f;
    snd_wav24_header(h, max, s->rate);
    if (!loud && x->put(x->ctx, h, sizeof h))
        return -1;
    while (pos < end || (pos < max && snd_sounding(s))) {
        const uint32_t from = pos;
        const int k = pos >= end && max - pos < XP_BLOCK ? (int)(max - pos) : XP_BLOCK;
        snd_run_list(s, lr, k, ev, nev, &at, &pos);
        for (int i = 0; i < k; i++) {            /* (a tail still sounding at the limit fades out over its last 1/4 s) */
            const uint32_t f = from + (uint32_t)i;
            if (f + fade > max) {
                const float g = f < max ? (float)(max - f) / (float)fade : 0.0f;
                lr[2 * i] *= g;
                lr[2 * i + 1] *= g;
            }
        }
        if (loud) {
            const uint32_t keep = from + (uint32_t)k <= max ? (uint32_t)k : max - from;
            memcpy(x->keep + 2 * (size_t)from, lr, sizeof *lr * 2 * keep);
            continue;
        }
        snd_wav24(b, lr, k);
        if (x->put(x->ctx, b, 6u * (size_t)k))
            return -1;
    }
    if (loud) {                                  /* (its length is known by now) */
        pos = pos < max ? pos : max;
        snd_wav24_header(h, pos, s->rate);
        return x->put(x->ctx, h, sizeof h) || export_loud(x, pos, s->rate, lr, b) ? -1 : (int64_t)pos;
    }
    if (pos < max) {                             /* (ended sooner: the header says so, or, where the file can't be
                                                  * rewound, silence to the length it gave) */
        snd_wav24_header(h, pos, s->rate);
        if (!x->rewind(x->ctx))
            return x->put(x->ctx, h, sizeof h) ? -1 : (int64_t)pos;
        memset(b, 0, sizeof b);
        while (pos < max) {
            const uint32_t k = max - pos < XP_BLOCK ? max - pos : XP_BLOCK;
            if (x->put(x->ctx, b, 6u * (size_t)k))
                return -1;
            pos += k;
        }
    }
    return pos;
}

void snd_resume(snd_t *s, int64_t t) { s->from = t; }

int64_t snd_render(snd_t *s, float *lr, int n, int64_t t0)
{
    uint32_t r = __atomic_load_n(&s->qr, __ATOMIC_RELAXED);
    const uint32_t w = __atomic_load_n(&s->qw, __ATOMIC_ACQUIRE);
    int32_t off[SND_PN];
    int64_t late = 0;
    int pos = 0, keep = 0, mo = mix_due(s, t0, n);
    while (r != w && s->npend < SND_PN)
        s->pend[s->npend++] = s->q[r++ & (SND_QN - 1u)];
    __atomic_store_n(&s->qr, r, __ATOMIC_RELEASE);
    for (int i = 0; i < s->npend; i++) {         /* each message's frame in this block (n or more: a later one) */
        const snd_ev_t *e = &s->pend[i];
        const int64_t d = e->when - t0;
        if (e->now == 1 || d <= 0) {
            off[i] = 0;
            if (!e->now && -d > late && e->when >= s->from)
                late = -d;
        } else
            off[i] = d >= (int64_t)1000000000 ? n : (int32_t)(d * s->rate / 1000000000LL);
    }
    for (;;) {                                   /* in frame order (then the order they came in) */
        int best = -1;
        for (int i = 0; i < s->npend; i++)
            if (off[i] < n && off[i] >= 0 && (best < 0 || off[i] < off[best]))
                best = i;
        if (mo < n && (best < 0 || mo <= off[best])) {   /* (0.24.0: a mix that waited for this frame, before its notes) */
            if (mo > pos)
                snd_run(s, lr + 2 * pos, mo - pos);
            pos = mo;
            mo = n;
            mix_take(s, t0, n);
            continue;
        }
        if (best < 0)
            break;
        if (off[best] > pos) {
            snd_run(s, lr + 2 * pos, off[best] - pos);
            pos = off[best];
        }
        {
            const snd_ev_t *e = &s->pend[best];
            const int note_on = (e->m[0] & 0xF0) == 0x90 && e->len >= 3 && e->m[2];
            /* (a note long overdue: the stream was stopped; 0.28.0: or from before it was opened again) */
            if (!(note_on && (t0 - e->when > SND_STALE_NS || (e->now != 1 && e->when < s->from))))
                snd_midi(s, e->m, e->len);
        }
        off[best] = -1;                          /* (done) */
    }
    if (pos < n)
        snd_run(s, lr + 2 * pos, n - pos);
    for (int i = 0; i < s->npend; i++)           /* the rest wait for a later block */
        if (off[i] >= 0)
            s->pend[keep++] = s->pend[i];
    s->npend = keep;
    return late;
}

int snd_sounding(const snd_t *s)
{
    int k = 0;
    for (int d = 0; d < SND_NDRUM; d++)
        k += s->v[d].on;
    for (int p = 0; p < SND_NPAD; p++)
        k += s->pv[p].on;
    return k + bass_sounding(s) + s->kick.on + lead_sounding(s) + fm_sounding(s) + jv_sounding(s) + hades_sounding(s) +
           (s->rvquiet < RV_IDLE || s->dlquiet <= (uint32_t)s->dlen + SND_CHUNK);
}
