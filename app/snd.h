/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SND: GEN-1's built-in sounds (app 0.9.0). A part whose instrument is a built-in one (instruments.tsv "out") plays
 * here instead of going out as MIDI: the same messages, on the same channel, so everything that drives a MIDI unit
 * (notes, the scheduled controllers, the sliders and pages) drives the kit too.
 *
 * Kit 1, the drums: an analogue drum machine on the Tanzbär Lite's notes and controllers (808 and 909 circuits as
 * models: a swept sine kick, tuned bodies with noise for the snare, six square waves through band-passes for the
 * hats, cymbal and cowbell, noise bursts for the clap). Tunes and lengths follow the curves measured from Grumo's
 * Tanzbär (snd_tanz.h), so the style sounds, the key tunings and the melodic cowbell come out as on the unit.
 *
 * Portable C, float. No allocation, no locks, no I/O: snd_render and snd_run are for the audio thread. Messages
 * reach it through a queue, stamped with the time they should sound (the caller's clock, ns): snd_push from one
 * writer at a time (the caller serialises its writers, e.g. under the engine's mutex), snd_render from the audio
 * thread, which places each message on its frame. Or, with no queue (a plug-in's block, a test), snd_midi between
 * calls to snd_run. */
#pragma once
#include <stdint.h>

enum { SND_MIDI, SND_DRUMS, SND_NKIT };          /* an instrument's output: MIDI out, or a built-in kit */

/* the drums' voices, and the Tanzbär Lite's note for each (36 kick ... 47 cymbal; 42 plays nothing). 0.9.2: a
 * high tom and a high conga of the kit's own (a fourth and a fifth above the Tanzbär's one tom and one conga, on the
 * same controllers), and the Simmons lanes' two sounds (an SDS-200's zap tom and noisy snare) */
enum { SD_BD, SD_SD, SD_RS, SD_CP, SD_TT, SD_CO, SD_CB, SD_CL, SD_HH, SD_OH, SD_CY, SD_TH, SD_CH, SD_S1, SD_S2,
       SND_NDRUM };
#define SND_NOTE_TOMH 48                         /* the high tom and conga (the core's lane defaults for this kit) */
#define SND_NOTE_CONGH 49
#define SND_NOTE_SIM1 0                          /* the Simmons lanes' notes (as for the SDS-200 on the MPC) */
#define SND_NOTE_SIM2 1

#define SND_QN 1024u                             /* the queue, messages (a power of two) */
#define SND_PN 256                               /* messages taken from it, waiting for their frame */
#define SND_STALE_NS 250000000LL                 /* a note this late is dropped (its controllers still count) */

typedef struct { int64_t when; uint8_t len, now, m[3]; } snd_ev_t;
typedef struct { float ic1, ic2, a1, a2, a3, k; } snd_svf_t;

typedef struct {
    float amp, dec;                              /* the main envelope and its factor per frame */
    float amp2, dec2;                            /* a second one (noise, transient, high band) */
    float sweep, sdec;                           /* the pitch envelope: the ratio above the pitch, its factor */
    float base;                                  /* the pitch, Hz */
    float ph[6], inc[6];                         /* oscillators: phase 0..1, step per frame */
    snd_svf_t f[2];
    float gain, pl, pr, drive;                   /* velocity and level, pan, the kick's drive */
    float last, click, cdec;                     /* the last output; a retrigger's step, faded out */
    uint32_t t, next, sp;                        /* frames since the hit; the clap's next burst (the hats' hold
                                                  * end) and spacing */
    float tail;                                  /* the clap's tail factor; the hats' decay after their hold */
    uint8_t on, rem;                             /* sounding; the clap's bursts still to come */
} snd_voice_t;

typedef struct {
    int rate;
    float inv;                                   /* 1 / rate */
    snd_ev_t q[SND_QN];                          /* the queue */
    uint32_t qw, qr, dropped;                    /* (atomic) */
    snd_ev_t pend[SND_PN];                       /* audio side */
    int npend;
    uint8_t chan_kit[16];                        /* each channel's kit, 0 none (atomic bytes) */
    uint8_t cc[128];                             /* the drums' controllers */
    snd_voice_t v[SND_NDRUM];
    uint32_t noise;
} snd_t;

void snd_init(snd_t *s, int rate);               /* not while the audio thread runs */
void snd_set_rate(snd_t *s, int rate);           /* a new stream's rate (not while the audio thread runs) */
void snd_set_chan(snd_t *s, int ch, int kit);    /* any thread: the kit that plays a channel (0..15), 0 none */
int snd_chan(const snd_t *s, int ch);            /* any thread: the kit on a channel, 0 none */
int snd_push(snd_t *s, int64_t when, int now, const uint8_t *m, int len);   /* 1, or 0 when full (dropped) */
/* n stereo frames into lr (interleaved, overwritten); t0 is the time of the first frame (the caller's clock, less any
 * delay it adds). Messages marked now play at the first frame. Returns how late (ns) the latest timed message was,
 * 0 if none. */
int64_t snd_render(snd_t *s, float *lr, int n, int64_t t0);
void snd_midi(snd_t *s, const uint8_t *m, int len);   /* a message, at once (the plug-in, tests) */
void snd_run(snd_t *s, float *lr, int n);        /* n frames, no queue (adds nothing to lr: overwrites) */
int snd_sounding(const snd_t *s);                /* voices sounding (tests, a meter) */
