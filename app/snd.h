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
 * fast) on the cutoff, the shape or the pitch; last-note priority, a glide on legato notes, the bend range by RPN 0. App
 * 0.26.0: what a Minimoog has and a monologue doesn't: a third oscillator, a 4-pole low-pass, a glide on every note.
 * App 0.27.0: vibrato on the mod wheel (CC 1), with an oscillator of its own.
 *
 * Kit 6, the FM (app 0.13.0): a six-operator FM synth standing in for the Korg Volca FM, playing DX7 voices: program
 * change 0-31 picks one of the GEN-1 Styles bank's 32 (snd_fm.h, the bank on Grumo's Volca), and the Volca's controllers
 * move it (snd.h SND_F_*: transpose, the modulators' and carriers' attack and decay, LFO rate and pitch depth, the
 * algorithm; the mod wheel the pitch modulation, as on the pajen firmware). The operators, envelopes, LFO and pitch
 * envelope follow Music Synthesizer for Android's model of the DX7 (as Dexed does). App 0.17.0: multitimbral, a part
 * per channel (its program, controllers, LFO and bend), the voices shared, so two Volca FM parts can play at once.
 *
 * Kit 7, the JV (app 0.14.0): a multitimbral keyboard standing in for the Roland JV-1010, a part per channel (two
 * instruments play it, as the JV's two parts in GEN-1), sixteen voices between them. Program change picks one of its
 * own 25 programs: 0-15 the sounds of the "GEN-1 Keys" performance's parts 1-16 (part 10, off there, a piano here), so
 * the style suggestions (jv1010/hints.tsv) name them as they name the JV's parts, then strings, pads, brass, vibes,
 * choir, a jazz organ. Each a kind of voice: subtractive (up to four oscillators, a noise burst and a falling pitch,
 * a resonant filter with its envelope, or two vowel formants), a drawbar organ (nine sines, percussion, key click, a
 * rotary), FM (its e-pianos, clav, vibes, piano and harp: DX7 voices in snd_fm.h), or recorded players in slots of the
 * sampler's: the orchestra hit (app 0.24.0, SNDK_ORCH) and the flute, pan flute, accordion, pizzicato, horns and toy bells
 * of some styles' leads (0.32.0, SNDK_LEADS, four notes each); with drive, vibrato and tremolo. On the JV-1010's
 * controllers (snd.h SND_J_*), the bend range by RPN 0.
 *
 * Kit 8, the Hades-style bass (app 0.15.0): a dark analogue-style mono bass standing in for the Dreadbox Hades: a
 * saw-to-square oscillator with a square sub an octave down, a wavefolder, a resonant 4-pole low-pass swept by its
 * envelope and by the mod wheel (CC 1, the core's accents and moves, as Grumo's Hades has it patched to the filter),
 * drive; no velocity (the Hades has none), glide on legato, last-note priority, a 3-semitone bend.
 *
 * The mix (app 0.16.0): each kit has a level and two sends, to a reverb (after Freeverb's design: eight combs and
 * four all-passes a side) and a ping-pong delay timed to the song's tempo. The drums, the sampler and the kick make the
 * drum bus, through a compressor; the bass and the Hades-style bass make the bass bus, through its own compressor and
 * ducked at every kick (the drums' bass drum, the sampler's kick pads, the kick's notes: the hit itself, on its frame,
 * not a detector's guess); the rest go straight to the master, then the soft clip. All of it set by snd_mix_set from
 * any thread (no queue: these are the player's settings, not the song's), its buffers inside snd_t.
 *
 * Portable C, float. No allocation, no locks, no I/O: snd_render and snd_run are for the audio thread. Messages
 * reach it through a queue, stamped with the time they should sound (the caller's clock, ns): snd_push from one
 * writer at a time (the caller serialises its writers, e.g. under the engine's mutex), snd_render from the audio
 * thread, which places each message on its frame. Or, with no queue (a plug-in's block, a test), snd_midi between
 * calls to snd_run. */
#pragma once
#include "beat.h"
#include "loud.h"
#include <stddef.h>
#include <stdint.h>

enum { SND_MIDI, SND_DRUMS, SND_SAMPLER, SND_BASS, SND_KICK, SND_LEAD, SND_FM, SND_JV, SND_HADES, SND_NKIT };   /* an instrument's
                                                                                                      * output: MIDI out, or a built-in kit */
/* the bass's controllers (0.11.0; 74 is also its filter for the core's macro) */
enum { SND_B_ENV = 12, SND_B_ACCENT = 16, SND_B_DRIVE = 17, SND_B_WAVE = 70, SND_B_RES = 71, SND_B_CUTOFF = 74,
       SND_B_DECAY = 75 };
/* the lead's controllers (0.12.0): the monologue's numbers, and a glide time of its own (CC 5). 0.26.0: more of its own:
 * the cutoff (74), which the monologue's CC 43 now moves around (the core's Flair, macro and wobble: 64 none, so they
 * no longer leave their own cutoff behind); a third oscillator, a 4-pole filter, how far the cutoff follows the key, a
 * glide on every note, and a trim to make sounds as loud as each other (SND_TRIM, also the basses' and the kick's;
 * 0.31.0 the FM's and the JV's, per channel) */
enum { SND_L_MOD = 1, SND_L_GLIDE = 5, SND_L_ATTACK = 16, SND_L_DECAY = 17, SND_L_LFORATE = 24, SND_L_EGINT = 25, SND_L_LFOINT = 26,
       SND_L_DRIVE = 28, SND_L_V2PITCH = 35, SND_L_V1SHAPE = 36, SND_L_V2SHAPE = 37, SND_L_V1LEVEL = 39,
       SND_L_V2LEVEL = 40, SND_L_CUTOFF = 43, SND_L_RES = 44, SND_L_V2OCT = 49, SND_L_V1WAVE = 50, SND_L_V2WAVE = 51,
       SND_L_LFOTGT = 56, SND_L_LFOWAVE = 58, SND_L_LFOMODE = 59, SND_L_SYNC = 60, SND_L_EGTYPE = 61, SND_L_EGTGT = 62,
       SND_L_BASECUT = 74, SND_L_V3WAVE = 76, SND_L_V3OCT = 77, SND_L_V3PITCH = 78, SND_L_V3LEVEL = 79, SND_L_POLES = 80,
       SND_L_KTRACK = 81, SND_L_GLIDEALL = 82 };
#define SND_TRIM 83                              /* 64 none, 12 dB either way */
/* the FM's (0.13.0): the Volca FM's numbers (and the pajen firmware's mod wheel, to the pitch modulation depth) */
enum { SND_F_WHEEL = 1, SND_F_TRANSPOSE = 40, SND_F_MATTACK = 42, SND_F_MDECAY = 43, SND_F_CATTACK = 44, SND_F_CDECAY = 45,
       SND_F_LFORATE = 46, SND_F_LFOPITCH = 47, SND_F_ALGO = 48 };
#define SND_FM_NV 8                              /* the FM's voices, shared by its parts (0.17.0: 8, for two parts; a
                                                  * Volca has 3: the rest ring on as they fall) */
/* the JV's (0.14.0): the JV-1010's (the mod wheel vibrato, or an organ's rotary fast from 64; cutoff, resonance, attack
 * and release as offsets from 64) */
enum { SND_J_WHEEL = 1, SND_J_PAN = 10, SND_J_EXPR = 11, SND_J_HOLD = 64, SND_J_RES = 71, SND_J_REL = 72, SND_J_ATT = 73,
       SND_J_CUTOFF = 74 };
#define SND_JV_NV 16                             /* the JV's voices, for all its parts */
/* the Hades-style bass's (0.15.0): the mod wheel moves the filter (as on Grumo's Hades, patched to it), by a depth
 * trim; the rest controllers of its own, as the Hades has none over MIDI */
enum { SND_H_WHEEL = 1, SND_H_DEPTH = 2, SND_H_GLIDE = 5, SND_H_ENV = 12, SND_H_DRIVE = 17, SND_H_SUB = 18,
       SND_H_WAVE = 70, SND_H_RES = 71, SND_H_REL = 72, SND_H_ATTACK = 73, SND_H_CUTOFF = 74, SND_H_DECAY = 75,
       SND_H_FOLD = 76, SND_H_DETUNE = 77 };     /* (Detune: 0.30.0) */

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
#define SND_NSLOT 192                            /* sample slots: the built-in sounds from 0 (snd_kits.h) */
#define SND_USER0 160                            /* the player's breaks from here (0.15.0: was 96; 128 slots before) */
#define SND_NPAD 24                              /* pads, notes 36..59: 16 kit pads, then 8 slices */
#define SND_CC_KIT 20                            /* the sampler's kit (0..) */
#define SND_CC_BREAK 21                          /* its break: the built-in ones, then the player's (slot SND_USER0..) */
typedef struct {
    const int16_t *pcm;
    uint32_t frames, rate;
    uint16_t bpm10;
    uint16_t alt10;                              /* (0.23.0) twice or half bpm10, when a break could as well be that:
                                                  * it plays at the one nearer the song's; 0 it is sure */
    uint8_t cut;                                 /* (0.22.0) a break's bars out of a longer sound: pcm starts inside it */
} snd_sample_t;                                  /* (fixed once set) */
typedef struct {
    const snd_sample_t *smp;                     /* what it plays (checked against its slot every block) */
    uint32_t ip, end, fade;                      /* frame, the end (a slice's), frames of fade before it */
    float fp, step, env, att, rdec, gain, pl, pr, last, click, cdec;
    float lpa, lpz, tdec, tenv;                  /* (0.15.1) its tone (a one-pole low-pass) and tail, by level */
    uint8_t slot, on, rel;
} snd_pv_t;

/* The mix's settings (0.16.0), each 0..127. Levels and returns: 100 is 0 dB, 0.4 dB a step, 0 off. */
enum {
    SND_MIX_LEVEL = 0,                           /* + kit (SND_DRUMS..): its level */
    SND_MIX_REV = 16,                            /* + kit: its send to the reverb (after its level) */
    SND_MIX_DLY = 32,                            /* + kit: its send to the delay */
    SND_MIX_DCOMP = 48,                          /* the drum bus's compressor: how much (0 off) */
    SND_MIX_BCOMP,                               /* the bass bus's */
    SND_MIX_DUCK,                                /* the bass ducked at each kick: how deep (0 off, 127 18 dB) */
    SND_MIX_RSIZE,                               /* the reverb's size */
    SND_MIX_RLEVEL,                              /* its return */
    SND_MIX_DTIME,                               /* the delay's time: SND_DT_* */
    SND_MIX_DFB,                                 /* its feedback */
    SND_MIX_DLEVEL,                              /* its return */
    SND_MIX_MASTER,                              /* the master level */
    SND_MIX_N
};
enum { SND_DT_16, SND_DT_8T, SND_DT_8, SND_DT_8D, SND_DT_4T, SND_DT_4, SND_DT_4D, SND_DT_2, SND_DT_N };   /* 1/16 ..
                                                                                                  * 1/2 note */
#define SND_RV_NC 8                              /* the reverb: combs and all-passes a side */
#define SND_RV_NA 4
#define SND_RV_CMAX 3600                         /* their longest at 96 kHz */
#define SND_RV_AMAX 1300
#define SND_DL_MAX 131072u                       /* the delay's line, frames (a power of two: 2.7 s at 48 kHz) */
#define SND_CHUNK 256                            /* the mix works in blocks of this many frames at most */

#define SND_QN 1024u                             /* the queue, messages (a power of two) */
#define SND_PN 256                               /* messages taken from it, waiting for their frame */
#define SND_SCENE_N 192                          /* messages a scene holds (every knob of every kit is under 140) */
#define SND_STALE_NS 250000000LL                 /* a note this late is dropped (its controllers still count) */

typedef struct { int64_t when; uint8_t len, now, m[3]; } snd_ev_t;
typedef struct { float ic1, ic2, a1, a2, a3, k; } snd_svf_t;
typedef struct { float v, to, step; uint32_t left; } snd_glide_t;   /* (0.24.0) a gain on its way to another */
typedef struct {                                 /* the bass's voice (0.11.0) */
    float ph, lf, lt, glide;                     /* phase; log2 frequency now and the target; the slide's factor */
    float fe, fdec, ae, adec, att, rel, accsw;   /* filter and amp envelopes; the accent's sweep */
    float st[4], gain, last, click, cdec;        /* the ladder's states */
    uint8_t note, gate, acc, held[8], nheld;
} snd_bass_t;
typedef struct {                                 /* the lead's voice (0.12.0) */
    float ph1, ph2, ph3, lf, lt, glide, ease, bend;   /* phases; log2 frequency now and the target; the glide, octaves a
                                                  * frame at most, and how its end rounds off; bend (semis) */
    float eg, egr, amp, vel, lph, lhold;         /* the envelope and its stage's rate; the amp; velocity; the LFO */
    float nz, last, click, cdec;                 /* (VCO 2's noise, filtered) */
    snd_svf_t f;
    float st[4];                                 /* (0.26.0) the 4-pole filter's states */
    float vib, vph;                              /* (0.27.0) the mod wheel's vibrato: its depth now (octaves), its phase */
    uint8_t note, gate, stage, held[8], nheld, rpn[2], brange, lfo_done;
} snd_lead_t;
typedef struct {                                 /* a DX7 voice, unpacked (0.13.0); [k] OP6 first, as stored */
    uint8_t r[6][4], l[6][4], bp[6], ld[6], rd[6], lc[6], rc[6], rs[6], det[6], kvs[6], ams[6], ol[6], mode[6],
        coarse[6], fine[6];
    uint8_t pr[4], pl[4], alg, fb, oks, lspeed, ldelay, lpmd, lamd, lsync, lwave, lpms, trans;
} snd_dx7_t;
typedef struct {                                 /* an FM voice: six operators (0.13.0) */
    uint32_t ph[6];                              /* phases (cycles, Q32) */
    float inc[6];                                /* steps per frame at the note's pitch (Q32 cycles) */
    float lv[6], tg[6], rt[6], olv[6];           /* envelopes, in 1/256 octave: level, stage target, step, the
                                                  * operator's output level (OL, key scaling, velocity) */
    uint8_t er[6][4], el[6][4], st[6], up[6];    /* its rates and levels, stage (4 done), rising */
    float fb0, fb1, pe, pt, prt;                 /* feedback; the pitch envelope (octaves), its target and step */
    float last, click, cdec;
    uint32_t age;
    uint8_t pr[4], pl[4], ps, alg, fbs, ams[6], qrs[6], note, down, on, car;   /* (car: the carriers, a bit
                                                                                    *  each) */
    uint8_t ch;                                  /* (0.17.0: the FM's part it plays) */
    float trim;                                  /* (0.20.0) its program's */
} snd_fmv_t;
typedef struct {                                 /* an FM part (0.17.0: a channel's) */
    snd_dx7_t p;                                 /* the program playing */
    uint32_t lph, linc;                          /* the LFO (one for the part's voices, as the DX7's) */
    float ld, ldinc, bend;                       /* its delay (0..1 the fade in), the bend (octaves) */
    uint8_t prog, lrand;
} snd_fmp_t;
typedef struct {                                 /* the FM kit */
    snd_fmv_t v[SND_FM_NV];
    snd_fmp_t pt[16];                            /* (0.17.0: a part per channel) */
    uint32_t age;
    float dcx, dcy;                              /* the DC blocker after it (feedback leaves some) */
} snd_fm_t;
#define HADES_TAPS 48                            /* (0.23.0) its low-pass from four times the rate */
typedef struct {                                 /* the Hades-style bass's voice (0.15.0) */
    float ph, ph2, sph, lf, lt, glide, bend;     /* phases (the oscillator, its detuned second (0.30.0), the sub); log2
                                                  * frequency and its target */
    float fe, fdec, amp, att, rel, last, click, cdec, st[4];
    float fx;                                    /* (0.23.0) the wave as it last went into the folder */
    float os[HADES_TAPS];                        /* (0.23.0) its last frames at four times the rate, a ring */
    uint8_t note, gate, held[8], nheld, rpn[2], brange, osi;
} snd_hades_t;
typedef struct {                                 /* (0.24.0) a recorded sound in a JV voice */
    const snd_sample_t *d;                       /* what it plays (checked against its slot every block), or none */
    uint32_t ip, from, to;                       /* (0.32.0) from, to: its loop, or 0, 0 */
    float fp, step;
    uint8_t slot;
} snd_jvs_t;
typedef struct {                                 /* a JV voice (0.14.0) */
    snd_fmv_t fm;                                /* an FM program's operators */
    snd_jvs_t sm[2];                             /* a recorded lead's note, or the orchestra hit's players and its low */
    uint32_t oph[9];                             /* the organ's drawbars (sines) */
    float ph[4], lr[4];                          /* the oscillators' phases and pitch ratios */
    float f0, amp, akd, akr, ar, fe, fkd, far, nz, nzd, pd, pdd, perc, percd, ck, vph, vdel, vel, cut0;
    float trim, last, click, cdec;               /* (0.20.0: its program's trim) */
    snd_svf_t f, fa, fb;                         /* the filter; the two formants */
    uint32_t age;
    uint8_t ch, note, prog, down, held, on, ast, fst, cnt;
} snd_jvv_t;
typedef struct {                                 /* a JV part, what a channel plays */
    float bend, rot, rotf;                       /* the bend (semitones); the rotary's phase and speed (Hz) */
    uint8_t prog, rpn[2], brange;
} snd_jvp_t;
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
    uint32_t vary;                               /* (0.15.1) the kit pads' hit-to-hit variation, its own sequence */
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
    float sint[1025];                            /* a sine cycle (0.13.0, the FM's operators) */
    uint8_t fcc[16][128];                        /* the FM's controllers (255: not sent, the program's own), a part
                                                  * per channel (0.17.0) */
    snd_fm_t fm;
    uint8_t jcc[16][128];                        /* the JV's, a part per channel (0.14.0) */
    snd_jvp_t jvp[16];
    snd_jvv_t jv[SND_JV_NV];
    uint32_t jvage;
    float jdc[4];                                /* its DC blocker (in and out, left and right) */
    uint8_t hcc[128];                            /* the Hades-style bass's controllers (0.15.0) */
    snd_hades_t hades;
    /* the mix (0.16.0): the settings (atomic bytes and a count of changes), then the audio side's copies */
    uint8_t mix[SND_MIX_N];
    uint32_t mixgen, mixseen;
    int64_t from;                                /* (0.28.0, the audio side) snd_resume: no note from before this */
    /* (0.24.0, 0.25.0) what a preset slot brings, waiting for its time (snd_scene_at): a whole mix, and messages */
    uint8_t mixnext[SND_MIX_N], scenemix;        /* (scenemix: it has a mix) */
    uint8_t scene[SND_SCENE_N][3];
    int32_t scenen;
    uint32_t mixwait;                            /* (atomic) 0 none, 1 waiting, 2 the audio side is taking it */
    int64_t mixwhen;                             /* (atomic) */
    int32_t tempo10;                             /* (atomic) the delay's tempo, BPM x 10, 0 not sent */
    snd_glide_t mlvl[16], mrev[16], mdly[16], master, rret, dret;   /* (0.24.0: gliding, 5 ms) */
    float dfb;
    float comp[2][4];                            /* the drum and bass buses' compressors: threshold dB, slope (1 - 1 /
                                                  * ratio), make-up dB, on */
    float catt[2], crel[2], cenv[2], cgain[2];   /* their detectors' attack and release, the detectors, the gains */
    float duck, dk, dkt, dkrel, dkatt;           /* the duck: its depth (0..1 of the level), now, the hit's, steps */
    uint32_t dkhold;                             /* frames it holds its depth */
    float rvfb, rvd1, rvd2, rvhp, rvhpa;         /* the reverb: feedback, damping, its input's high-pass */
    int rvlen[2][SND_RV_NC + SND_RV_NA], rvi[2][SND_RV_NC + SND_RV_NA];
    float rvst[2][SND_RV_NC];                    /* the combs' damping filters */
    uint32_t rvquiet, dlquiet;                   /* frames the reverb and the delay have been silent (idle past a
                                                  * limit: not run) */
    float dlen, dlglide, dllp[2], dlhp[2], dllpa, dlhpa;   /* the delay: its time (frames, gliding to the tempo's),
                                                            * the filters in its feedback */
    uint32_t dlpos;
    uint8_t dldiv;
    /* (last, and not copied by snd_copy) the effects' memory */
    struct {
        float rvc[2][SND_RV_NC][SND_RV_CMAX];
        float rva[2][SND_RV_NA][SND_RV_AMAX];
        float dl[2][SND_DL_MAX];
        float bus[3][2 * SND_CHUNK], kb[2 * SND_CHUNK], sr[SND_CHUNK], sd[SND_CHUNK];
    } fx;
} snd_t;

void snd_init(snd_t *s, int rate);               /* not while the audio thread runs */
void snd_set_rate(snd_t *s, int rate);           /* a new stream's rate (not while the audio thread runs) */
void snd_set_chan(snd_t *s, int ch, int kit);    /* any thread: the kit that plays a channel (0..15), 0 none */
int snd_chan(const snd_t *s, int ch);            /* any thread: the kit on a channel, 0 none */
int snd_push(snd_t *s, int64_t when, int now, const uint8_t *m, int len);   /* 1, or 0 when full (dropped) */
/* now: 0 a timed message; 1 play it at the next block's first frame, whatever its time; 2 (0.28.0) made at its time, not
 * ahead of it: played on its frame like a timed one (so never before one stamped earlier), but not counted as late */
/* (0.28.0, the audio thread) the stream begins, again: a note-on stamped before t is not played, as the stream was closed
 * then (or the caller is still catching up); its note-off, controllers and programs are. */
void snd_resume(snd_t *s, int64_t t);
/* n stereo frames into lr (interleaved, overwritten); t0 is the time of the first frame (the caller's clock, less any
 * delay it adds). Messages marked now play at the first frame. Returns how late (ns) the latest timed message was
 * (since snd_resume), 0 if none. */
int64_t snd_render(snd_t *s, float *lr, int n, int64_t t0);
void snd_midi(snd_t *s, const uint8_t *m, int len);   /* a message, at once (the plug-in, tests) */
void snd_run(snd_t *s, float *lr, int n);        /* n frames, no queue (adds nothing to lr: overwrites) */
int snd_sounding(const snd_t *s);                /* voices sounding, + 1 for effects still ringing (tests, a meter) */
/* The mix (0.16.0): a setting (SND_MIX_*, 0..127) from any thread, and what it is; a setting's default (the app's
 * starting mix, set by snd_init); every level at 0 dB, no sends, no compression or ducking (tests); the delay's tempo
 * (BPM x 10) from any thread. */
void snd_mix_set(snd_t *s, int param, int value);   /* (these two: one caller at a time) */
/* (0.24.0) a whole mix (SND_MIX_N values) at a time on snd_render's clock, on its frame, or at once (when 0 or less);
 * it replaces one still waiting, and a setting changed meanwhile keeps its new value in it. Never while taking it for
 * longer than it takes to play what waits. */
void snd_mix_at(snd_t *s, const uint8_t *values, int64_t when);
/* (0.25.0) the same with n messages (controllers and program changes, 3 bytes each, SND_SCENE_N at most, 1 or 0 when
 * there were too many: then none of it) played on that frame, after the mix, before the notes on it; values NULL: the
 * mix stays. Kept apart from the queue: it can wait for bars without taking the room of the notes before it, and a
 * later scene replaces it whole. when must be a time (over 0). */
int snd_scene_at(snd_t *s, const uint8_t *values, const uint8_t (*msg)[3], int n, int64_t when);
int snd_mix_get(const snd_t *s, int param);
int snd_mix_default(int param);
/* (0.31.0) a setting of a mix saved with version ver of the starting mix (1 before it was saved with one): its value, or
 * today's starting value where it was still at that version's */
#define SND_MIX_VER 2
int snd_mix_saved(int param, int value, int ver);
void snd_mix_neutral(snd_t *s);
void snd_set_tempo(snd_t *s, int bpm10);
/* (0.16.0, the WAV export) the settings and sounds of src into dst, silent: no voices, no queue, the effects empty.
 * Every slot's sound is shared, not copied: keep it until dst is done with. dst's rate is src's. */
void snd_copy(snd_t *dst, const snd_t *src);    /* (dst's effects' memory isn't touched: zero it, off the audio
                                                  * thread, before its first block) */
/* (0.16.0, the WAV export) off the audio thread, on a copy: the next n frames into lr, with a list's messages (in
 * frame order, frames counted from the render's start) each played on its frame; *at the next message in the list,
 * *pos the frames rendered so far. Then a 24-bit stereo WAV file's 44-byte header (for frames at rate) and n frames
 * of lr as its samples (6 n bytes). */
typedef struct { uint32_t frame, seq; uint8_t len, m[3]; } snd_xev_t;
void snd_run_list(snd_t *s, float *lr, int n, const snd_xev_t *ev, int nev, int *at, uint32_t *pos);
void snd_wav24_header(uint8_t h[44], uint32_t frames, int rate);
void snd_wav24(uint8_t *out, const float *lr, int n);
/* The export itself (0.21.0: here, was the shell's): the events played through s (a copy: snd_copy) into a 24-bit WAV,
 * `end` frames and then the sound's tail until it has ended (SND_TAIL_S at most, faded at the end). Off the audio
 * thread. With a loudness target the render is kept, measured, and written through the limiter at the gain that brings
 * it there (loud.h), in time as without one; with none it goes out as it comes. Returns the file's frames, or -1 when
 * it couldn't be written. */
#define SND_TAIL_S 4
typedef struct {
    int (*put)(void *ctx, const uint8_t *b, size_t n);   /* the file's next bytes; back to its start: 0 when done */
    int (*rewind)(void *ctx);
    void *ctx;
    float target;                                /* LUFS, or 0 for none; with one, the caller's memory: */
    float *keep;                                 /* 2 floats a frame, for end + SND_TAIL_S * the rate frames */
    loud_work_t *work;
    float was, got, lim;                         /* (with one) its loudness before and after, dB off the highest peak */
} snd_export_t;
int64_t snd_export(snd_t *s, const snd_xev_t *ev, int nev, uint32_t end, snd_export_t *x);
void snd_dx7_unpack(snd_dx7_t *p, const uint8_t *packed);   /* (0.13.0) a DX7 voice of 128 bytes (a bank's) */
int snd_jv_count(void);                          /* (0.14.0) the JV's programs, and one's name ("" out of range) */
const char *snd_jv_name(int prog);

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
/* 0.22.0: what of a player's break to play, and its tempo, into d (its pcm, frames and rate set: the whole sound): the
 * tempo in its name and all of it, as before; without one, the tempo and the bars found in the sound (beat.h; w its
 * memory, NULL not to look), and only if nothing sure is in it, the guess from its length (which can't tell a tempo
 * from its double: alt10). Off the audio thread. */
void snd_break_fit(snd_sample_t *d, const char *name, beat_work_t *w);
