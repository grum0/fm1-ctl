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
 * Kit 2, the sampler (app 0.10.0): sample playback in the Zoom ST-224's layout, so the core's ST-224 support drives
 * it as it is: pads 36-51 a kit of sounds (Cut-A-Dor's CC0 library, snd_kits.h), pads 52-59 eight slices of a break
 * (the chop part), each pad gated (it plays while held) at the level last set by poly pressure on note 60 + pad. A
 * break's slices play at the song's tempo (CC 14 / 15, as the ST-224 takes its tempo), its pitch moving with it.
 * The samples themselves are the caller's: decoded off the audio thread (snd_wav_decode) and published into a slot
 * (snd_slot_set); the player's own breaks take the slots from SND_USER0.
 *
 * Kit 3, the bass (app 0.11.0): a 303-style mono synth standing in for the MB-33 (the core sends it as one: velocity
 * above 120 an accent, overlapping notes a slide): a saw or square, a resonant 4-pole low-pass swept by its envelope,
 * the accent's louder, brighter, shorter note and its sweep that builds up over accents in a row. Its knobs are
 * controllers of its own (snd.h SND_B_*), since the MB-33 has none.
 * Kit 4, the kick (app 0.11.0): a melodic kick standing in for the Jomox MBase 11, on its controllers (Tune the
 * sweep, Pitch a fine tune, Decay, Harmonics, Pulse, Noise, Attack, Volume), each note its pitch.
 *
 * Kit 5, the lead (app 0.12.0): a Korg monologue-style mono synth standing in for it, on its controllers (snd.h
 * SND_L_*): two oscillators with their waves and shapes (the second's pitch, octave, ring or sync), a resonant
 * 2-pole low-pass, the drive, one envelope (gate, A/G/D or A/D) on the cutoff or the pitch, an LFO (one-shot, slow,
 * fast) on the cutoff, the shape or the pitch; last-note priority, a glide on legato notes, the bend range by RPN 0.
 *
 * Portable C, float. No allocation, no locks, no I/O: snd_render and snd_run are for the audio thread. Messages
 * reach it through a queue, stamped with the time they should sound (the caller's clock, ns): snd_push from one
 * writer at a time (the caller serialises its writers, e.g. under the engine's mutex), snd_render from the audio
 * thread, which places each message on its frame. Or, with no queue (a plug-in's block, a test), snd_midi between
 * calls to snd_run. */
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { SND_MIDI, SND_DRUMS, SND_SAMPLER, SND_BASS, SND_KICK, SND_LEAD, SND_NKIT };   /* an instrument's output: MIDI out, or a
                                                                          * built-in kit */
/* the bass's controllers (0.11.0; 74 is also its filter for the core's macro) */
enum { SND_B_ENV = 12, SND_B_ACCENT = 16, SND_B_DRIVE = 17, SND_B_WAVE = 70, SND_B_RES = 71, SND_B_CUTOFF = 74,
       SND_B_DECAY = 75 };
/* the lead's controllers (0.12.0): the monologue's numbers, and a glide time of its own (CC 5) */
enum { SND_L_GLIDE = 5, SND_L_ATTACK = 16, SND_L_DECAY = 17, SND_L_LFORATE = 24, SND_L_EGINT = 25, SND_L_LFOINT = 26,
       SND_L_DRIVE = 28, SND_L_V2PITCH = 35, SND_L_V1SHAPE = 36, SND_L_V2SHAPE = 37, SND_L_V1LEVEL = 39,
       SND_L_V2LEVEL = 40, SND_L_CUTOFF = 43, SND_L_RES = 44, SND_L_V2OCT = 49, SND_L_V1WAVE = 50, SND_L_V2WAVE = 51,
       SND_L_LFOTGT = 56, SND_L_LFOWAVE = 58, SND_L_LFOMODE = 59, SND_L_SYNC = 60, SND_L_EGTYPE = 61, SND_L_EGTGT = 62 };

/* the drums' voices, and the Tanzbär Lite's note for each (36 kick ... 47 cymbal; 42 plays nothing). 0.9.2: a
 * high tom and a high conga of the kit's own (a fourth and a fifth above the Tanzbär's one tom and one conga, on the
 * same controllers), and the Simmons lanes' two sounds (an SDS-200's zap tom and noisy snare) */
enum { SD_BD, SD_SD, SD_RS, SD_CP, SD_TT, SD_CO, SD_CB, SD_CL, SD_HH, SD_OH, SD_CY, SD_TH, SD_CH, SD_S1, SD_S2,
       SND_NDRUM };
#define SND_NOTE_TOMH 48                         /* the high tom and conga (the core's lane defaults for this kit) */
#define SND_NOTE_CONGH 49
#define SND_NOTE_SIM1 0                          /* the Simmons lanes' notes (as for the SDS-200 on the MPC) */
#define SND_NOTE_SIM2 1

/* the sampler (0.10.0) */
#define SND_NSLOT 128                            /* sample slots: the built-in sounds from 0 (snd_kits.h) */
#define SND_USER0 96                             /* the player's breaks from here */
#define SND_NPAD 24                              /* pads, notes 36..59: 16 kit pads, then 8 slices */
#define SND_CC_KIT 20                            /* the sampler's kit (0..) */
#define SND_CC_BREAK 21                          /* its break: the built-in ones, then the player's (slot SND_USER0..) */
typedef struct { const int16_t *pcm; uint32_t frames, rate; uint16_t bpm10; } snd_sample_t;   /* (fixed once set) */
typedef struct {
    const snd_sample_t *smp;                     /* what it plays (checked against its slot every block) */
    uint32_t ip, end, fade;                      /* frame, the end (a slice's), frames of fade before it */
    float fp, step, env, att, rdec, gain, pl, pr, last, click, cdec;
    uint8_t slot, on, rel;
} snd_pv_t;

#define SND_QN 1024u                             /* the queue, messages (a power of two) */
#define SND_PN 256                               /* messages taken from it, waiting for their frame */
#define SND_STALE_NS 250000000LL                 /* a note this late is dropped (its controllers still count) */

typedef struct { int64_t when; uint8_t len, now, m[3]; } snd_ev_t;
typedef struct { float ic1, ic2, a1, a2, a3, k; } snd_svf_t;
typedef struct {                                 /* the bass's voice (0.11.0) */
    float ph, lf, lt, glide;                     /* phase; log2 frequency now and the target; the slide's factor */
    float fe, fdec, ae, adec, att, rel, accsw;   /* filter and amp envelopes; the accent's sweep */
    float st[4], gain, last, click, cdec;        /* the ladder's states */
    uint8_t note, gate, acc, held[8], nheld;
} snd_bass_t;
typedef struct {                                 /* the lead's voice (0.12.0) */
    float ph1, ph2, lf, lt, glide, bend;         /* phases; log2 frequency now and the target; the glide; bend (semis) */
    float eg, egr, amp, vel, lph, lhold;         /* the envelope and its stage's rate; the amp; velocity; the LFO */
    float nz, last, click, cdec;                 /* (VCO 2's noise, filtered) */
    snd_svf_t f;
    uint8_t note, gate, stage, held[8], nheld, rpn[2], brange, lfo_done;
} snd_lead_t;
typedef struct {                                 /* the kick's voice (0.11.0) */
    float ph, f, sweep, sdec, amp, dec, nz, ndec, pulse, pdec, drive, gain, last, click, cdec;
    snd_svf_t lp, bp;
    uint8_t on;
} snd_kick_t;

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
    const snd_sample_t *slot[SND_NSLOT];         /* the sampler's sounds (atomic: set by the caller's loader) */
    uint8_t scc[128];                            /* its controllers */
    uint8_t lvl[16];                             /* each kit pad's level, 1..99 (poly pressure on note 60 + pad) */
    float tempo;                                 /* the song's tempo (CC 14 / 15), 0 until sent */
    snd_pv_t pv[SND_NPAD];
    uint32_t epoch;                              /* (atomic) +1 after every snd_run */
    uint8_t bcc[128], kcc[128];                  /* the bass's and the kick's controllers (0.11.0) */
    snd_bass_t bass;
    snd_kick_t kick;
    uint8_t lcc[128];                            /* the lead's (0.12.0) */
    snd_lead_t lead;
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

/* The sampler's sounds. Off the audio thread: a WAV file's bytes (PCM 8 / 16 / 24 / 32-bit or float, any channels,
 * mixed to mono) -> its frames and rate (0, or -1 when it isn't one), then decoded into the caller's buffer. */
int snd_wav_info(const uint8_t *wav, size_t len, uint32_t *frames, uint32_t *rate);
int snd_wav_decode(const uint8_t *wav, size_t len, int16_t *pcm, uint32_t frames);   /* frames decoded, or -1 */
/* Any thread: a slot's sound (NULL: none). A replaced one is still read until snd_epoch has risen by 2 since: free
 * it after that (or when no audio thread runs). */
void snd_slot_set(snd_t *s, int slot, const snd_sample_t *d);
const snd_sample_t *snd_slot_get(const snd_t *s, int slot);
uint32_t snd_epoch(const snd_t *s);
/* the built-in sounds' table (snd_kits.h): how many (0 sounds, 1 kits, 2 breaks), a name (0 a sound's file in the
 * app's assets/kits/, 1 a kit's, 2 a break's; "" out of range), a sound's tempo (a break's BPM, 0 for a hit) */
int snd_kits(int what);
const char *snd_kits_name(int what, int i);
int snd_kits_bpm(int slot);
int snd_break_slot(int b);                       /* the slot of break b (CC 21's value), or -1 */
/* a break's tempo x 10 from its file name (the last number 60-200 in it: "amen_175", "Think 113.8 bpm"), else 0;
 * and a guess from its length (the bars, 1 2 4 or 8, that put it nearest 80-160 BPM) */
int snd_name_bpm10(const char *name);
int snd_guess_bpm10(uint32_t frames, uint32_t rate);
