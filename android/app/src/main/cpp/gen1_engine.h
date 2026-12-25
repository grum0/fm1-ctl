/* SPDX-License-Identifier: MPL-2.0
 * The clock, arpeggiator and four-track sequencer are ported from CTL-1's engine.c (Copyright (C) 2026 Charles
 * Vestal, MPL-2.0); the rest is GEN-1 for Android (GPL-3.0-or-later, like app/gen.c, which this drives). */
/* GEN-1 for Android: the engine around app/gen.c, with no Android in it so it can be tested on a computer.
 *
 * Time is in nanoseconds on any monotonic clock the caller likes. Every message goes out through one sink with
 * the time it should sound; the Android layer hands it to the MIDI service with that timestamp, so the output is
 * steady even though the thread that makes it wakes up late now and then.
 *
 *   internal clock   eng_pump(now), called every few milliseconds, makes the clock and the generators' subticks up
 *                    to LOOKAHEAD ahead of now.
 *   external clock   eng_midi_clock(byte, time) for each F8 FA FB FC received; a tick makes its own four subticks,
 *                    spread over the last tick's length.
 *   host-driven      eng_render(playing, pos, n, t0, per): the caller's transport, as a plugin host gives it (0.5.0).
 *                    The internal clock is one caller of the same subtick code, so the two cannot drift apart.
 * Not thread safe: the caller serialises every call. */
#pragma once
#include <stdint.h>
#include "gen.h"

enum { CLK_INT_OUT, CLK_INT, CLK_EXT, NCLK };   /* clock kept and sent out / kept in / followed from MIDI in */
enum { ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_RANDOM, ARP_PLAYED, NARP };
enum { RATE_4, RATE_8, RATE_8T, RATE_16, RATE_16T, RATE_32, NRATE };
#define NTRACKS 4
#define ENG_LOOKAHEAD_NS 30000000LL      /* how far ahead the internal clock is made */

/* A setting is one integer with an id; Kotlin has the same ids (tools/gen_fields.sh makes Fields.kt). */
#define TANZ_NOFS 16                    /* the Tanzbär values a style sets that the player can offset (0.4.1) */
enum {
    F_STYLE, F_ROOT, F_MINOR, F_PHRASE, F_FEEL, F_MUTATE, F_PROG, F_DSET, F_SEED, F_GX, F_GY, F_CHAOS, F_SIM2,
    F_SIM_CHAN, F_BEND, F_MB_XPOSE, F_MB_TUNE, F_MB_LO, F_SWING,
    F_TEMPO, F_CLOCK, F_KEYS_CHAN, F_VEL, F_HUMAN, F_ARP_ON, F_ARP_MODE, F_ARP_RATE, F_ARP_OCT, F_ARP_LATCH, F_SEQ_CH,
    F_LANE0,                             /* + lane: the note it sends */
    F_PART0 = F_LANE0 + GEN_NLANES,      /* + part * 8 + PF_* */
    F_TRK0 = F_PART0 + GEN_NPARTS * 8,   /* + track * 5 + TF_* */
    F_X0 = F_TRK0 + NTRACKS * 5,         /* added since: at the end, so settings saved before keep their numbers */
    F_HAT_DENS = F_X0, F_FLAM, F_FILL_EVERY, F_HAT_STRAIGHT, F_SPACE, F_SPREAD, F_COUPLE, F_VOICE, F_RATCHET,
    F_OUT_DELAY,                         /* 0.3.1: following, ms from a tick's arrival to what it plays (default 5) */
    F_BELL,                              /* 0.3.2: the cowbell plays a line (the app sets it from Cowbell pitch) */
    F_POCKET,                            /* 0.3.4: Cut-A-Dor's pocket on the styles' drums (Style mode), by Feel */
    F_TANZ_OFS0,                         /* 0.4.1: TANZ_NOFS offsets on the Tanzbär's style sound (TANZ_CCS order) */
    F_LOCKS = F_TANZ_OFS0 + TANZ_NOFS,   /* 0.5.1: sound locks (per-hit CCs on the Tanzbär in some styles), 0 off */
    F_DENS_GRP0,                         /* 0.5.3: GEN_NGRP density offsets, kick / snare / percussion (-64..63, 0) */
    F_G_ACC0 = F_DENS_GRP0 + GEN_NGRP,   /*        Grids: accent velocity above 84 for BD, SD, HH (0..43, 28) */
    F_G_EUCLID = F_G_ACC0 + 3,           /*        Grids: Euclidean mode (0, 1) */
    F_G_LEN0,                            /*        its three lengths (1..32, 16) */
    F_G_SWING = F_G_LEN0 + 3,            /*        Grids' own swing above 50 % (0 = the global Swing, ..25); 0.5.4: not
                                          *        shown (gen1-grids-source-notes.md: Grids keeps the global Swing),
                                          *        kept so the settings after it keep their numbers */
    F_G_RES,                             /*        Grids' clock: 0 half, 1 normal, 2 double */
    F_G_OHAT,                            /*        the loudest hat steps to the open hat (1) */
    F_GHOSTS,                            /*        Ghosts (0..127, 0) */
    F_G_ROT0,                            /* 0.5.4: Grids Euclidean rotation per voice (0..31, 0) */
    F_M_BIAS = F_G_ROT0 + 3,             /*        Marble: Bias (64), Shape (64 even), Steps (127 all), Memory (0),
                                          *        Shuffle (0), Length (16), Rhythm (0 coin, 1 answer, 2 Markov) */
    F_M_SHAPE, F_M_STEPS, F_M_MEMORY, F_M_SHUFFLE, F_M_LEN, F_M_RHYTHM,
    F_ROOM,                              /*        chords make room for the lead (0 off, 1 shorten, 2 drop) */
    F_ST_LEVEL,                          /* 0.5.5: the ST-224's hit levels (ST_LV_*: pressure, ghost pad, both; 0) */
    F_ST_HOLD,                           /*        its pads held at most: 0 each pad's own, 1..5 1/16 .. 1 bar (0) */
    F_CHOPS,                             /*        the chop part on its bank 3 (0 off, 1 on) */
    F_CHOP_CHAN,                         /*        its channel 0..15 (the app sets the ST-224's; 0) */
    F_CHOP_LEN,                          /*        chop length 0..4: 1/16, 1/8, 1/4, 1/2, 1 bar (1) */
    F_CHOP_MIX,                          /*        Rearrange 0..127 (64) */
    F_LOCK_ON0,                          /* 0.5.8: the pattern grid's locks, per drum lane (GEN_NLANES each), 0..65535: */
    F_LOCK_OFF0 = F_LOCK_ON0 + GEN_NLANES,   /* steps always played (on) and never (off; off wins) */
    F_LOCK_LAST = F_LOCK_OFF0 + GEN_NLANES - 1,
    F_LANE_MUTE,                         /* 0.6.0, performance: drum lanes muted (bit per lane, 0..32767) */
    F_LANE_SOLO,                         /*        drum lanes soloed */
    F_PART_MUTE,                         /*        parts muted (bit per part, 0..127) */
    F_PART_SOLO,                         /*        parts soloed */
    F_HOLD_FILL,                         /*        1 while Hold fill is held */
    F_DROP,                              /*        1 while Drop is held (let go: off at the next bar) */
    F_PLOCK,                             /*        parts locked (bit per part): their seed and epoch kept */
    F_MACRO_TGT,                         /*        the macro knob's target: 0 velocity, 1 gate, 2 filter */
    F_MACRO,                             /*        the macro knob, -64..63 */
    F_QUANT,                             /*        changes of style, key and seed happen: 0 now, 1 next bar, 2 next 4 */
    F_PLOCK_SEED0,                       /*        a locked part's seed (GEN_NPARTS, 0..65535) */
    F_PLOCK_EP0 = F_PLOCK_SEED0 + GEN_NPARTS,   /* and its Mutate epoch (0..65535) */
    F_PLOCK_LAST = F_PLOCK_EP0 + GEN_NPARTS - 1,
    F_MACRO_LATCH,                       /* 0.6.3: the macro knob stays where let go (off: back to 0 at the next bar) */
    F_COND0,                             /*        conditions on locked steps: per drum lane 4 settings of 4 steps, */
    F_COND_LAST = F_COND0 + GEN_NLANES * 4 - 1,   /* 6 bits each (GEN_COND_*: 0 none, PRE, !PRE, A:B), 0..16777215 */
    F_FILL_TYPE,                         /* 0.7.8: what Hold fill plays (GEN_FT_*: bar end, now, roll; 0) */
    F_JV_VEL0,                           /*        a velocity offset per part while it plays the JV-1010 (-64..63, 0) */
    F_JV_VEL_LAST = F_JV_VEL0 + GEN_NPARTS - 1,
    F_COWB_CHAN,                         /* 0.8.0: the cowbell's own channel 1..16 (pitched notes, off the Tanzbär); 0 */
    F_COWB_OCT,                          /*        there, the octave of its notes around C3 (-3..3, 0) */
    F_HAT_LEVEL,                         /* 0.18.0: a trim on every hat's level, percent (-50..50, 0) */
    F_COUNT
};
enum { PF_ON, PF_CHAN, PF_DEV, PF_VAR, PF_DENS, PF_FLAIR, PF_MODE, PF_OCT };
enum { TF_STEPS, TF_HITS, TF_ROT, TF_NOTE, TF_MUTE };
#define F_PART(p, f) (F_PART0 + (p) * 8 + (f))
#define F_TRK(t, f) (F_TRK0 + (t) * 5 + (f))

/* the sink: a MIDI message (1 or 3 bytes) to sound at when_ns */
typedef void (*eng_sink_t)(void *ud, int64_t when_ns, const uint8_t *msg, int len);

void eng_init(eng_sink_t sink, void *ud);
int eng_get(int id);
int eng_tanz_mix(int slot, int base);            /* a style's Tanzbär value with the player's offset: 0..127 (-1: none) */
int eng_tanz_offset(int slot, int base, int value);   /* the offset that turns base into value (value clamped) */
void eng_range(int id, int *lo, int *hi);
void eng_set(int id, int v, int64_t now);        /* clamped; a part's channel or device change ends its notes first */
void eng_defaults(int64_t now);                  /* everything back to its default (stops, notes off) */

int64_t eng_pump(int64_t now);                   /* the internal clock and the generators' main loop; returns the time to call again by */
void eng_midi_clock(uint8_t byte, int64_t at);   /* F8 FA FB FC from MIDI in, as received at `at` */
void eng_midi_spp(int sixteenths, int64_t at);   /* F2 (Song Position Pointer) from MIDI in */
void eng_play(int on, int64_t now);              /* the transport */
void eng_bell_table(int cc, const uint8_t tab[12]);   /* the cowbell line's tune CC and values (eng_init sets the
                                                        * Tanzbär profile's; a caller may set another) */

/* Host-driven render (0.5.0): everything for the subticks [pos, pos + n) of the song (96 a quarter note; song
 * position 0 is the top), subtick pos sounding at t0 and each next one per_ns later. A pos that is not where the
 * last call ended (the first call, a jump, a Continue from elsewhere) locates the song there first, as a Song
 * Position Pointer does: on the next sixteenth, quiet until it. playing 0 stops (the arpeggiator keeps its clock).
 * No MIDI clock is sent: the host has its own. Not for use with CLK_EXT (that clock comes from MIDI in). */
void eng_render(int playing, uint32_t pos, uint32_t n, int64_t t0, int64_t per_ns);
/* 0.5.6, MIDI export: `bars` bars (from bar 1, or from the bar the song is at) rendered at the app's tempo into a
 * standard MIDI file (type 1, 96 ticks a quarter note: a tempo track, then a track per channel used, named
 * names[ch] or after its parts and device). Only while stopped (the transport, not the arpeggiator): the engine and
 * the generator are saved into `state` (eng_export_state_size() bytes) first and put back after, and nothing goes
 * to the sink, so nothing that sounds or the song position changes. The caller gives every buffer; no allocation.
 * Returns the file's length, or ENG_X_PLAYING, ENG_X_EVENTS (ev too small) or ENG_X_SPACE (out too small). */
/* 0.5.7: instrument profiles (tools/profiles/ -> profile_data.h): per instrument key its name, default channel,
 * voices, multitimbral parts, the cutoff CC, its CC map (names, sections, ranges; program changes with their
 * names; a tempo the unit takes by CC) and its drum note map. The app builds the CC pages from these, and sends
 * the values from the screen's side; the sound locks and the macro knob's filter can read them later. */
enum { PV_DRUM, PV_MONO, PV_POLY };                       /* voices */
enum { PK_CC, PK_PC, PK_TEMPO };                          /* a CC, a program change (options), the tempo by CC */
enum { PI_CHAN, PI_VOICES, PI_PARTS, PI_CUTOFF, PI_NCC, PI_NDRUM };
enum { PS_KEY, PS_NAME, PS_SOURCE, PS_CC_NAME, PS_CC_SECTION, PS_CC_OPTIONS, PS_DRUM_NAME };
enum { PC_KIND, PC_NUM, PC_LO, PC_HI, PC_DEF, PC_DRUM_NOTE, PC_APP };   /* (PC_APP 0.26.0: 1 for a control only the app shows) */
/* 0.7.7: the instrument list (tools/profiles/instruments.tsv, the one list for the app's Rig, the core and the MPC
 * plugin): in its order, by key, never reordered; each with a name, a short name (the plugin page), its device
 * (DV_*), default channel and profile (-1 none), and each part's instrument in a new setup. 0.9.0: its output,
 * SND_MIDI or a built-in kit (app/snd.h; the device it stands in for is its DV_*, so the core treats it as that). */
#define ENG_NINST 20                                      /* (checked against the list when the core builds) */
#define ENG_NINST_PLUGIN 19                               /* (0.17.0) the MPC plugin's: all but the app's own */
enum { II_DEV, II_CHAN, II_PROF, II_OUT, II_APP };        /* (II_APP 0.17.0: 1 for an instrument only the app lists) */
enum { IS_KEY, IS_NAME, IS_SHORT };
int eng_inst_count(void);
int eng_inst_info(int i, int what);                       /* II_*; -1 if out of range */
const char *eng_inst_str(int i, int what);                /* IS_*; "" if out of range */
int eng_inst_part(int part);                              /* a part's instrument in a new setup, or -1 */
/* 0.17.0, "Instruments follow the style" (the app's switch): the built-in instrument standing in for the unit the
 * style guide names first for the part (tools/sounds/sounds.tsv: each stand-in once a style, the parts it leaves open
 * on their built-in defaults), an index into the list, or -1; and the style a change or a slot waits to bring in at
 * its bar line, else the one playing. */
int eng_style_inst(int style, int part);
int eng_next_style(void);
/* 0.9.2: a drum lane's note in a new setup when an instrument plays the drums: the Tanzbär's (the defaults), but
 * the built-in drums' own high tom and high conga (snd.h); -1 for a lane out of range */
int eng_inst_lane(int inst, int lane);
int eng_prof_count(void);
int eng_prof_find(const char *key);                       /* the profile of an instrument key, or -1 */
int eng_prof_info(int p, int what);                       /* PI_*; -1 if none (no cutoff CC) */
const char *eng_prof_str(int p, int what, int i);         /* PS_*: i is the CC's or drum's index; "" if none */
int eng_prof_cc(int p, int i, int what);                  /* PC_*: for CC i, or PC_DRUM_NOTE for drum i; -1 if none */
int eng_prof_tempo(int p, int bpm, int *out, int max);    /* (cc, value) pairs that set the unit to bpm; how many */
/* 0.6.0: a change waiting for its bar line (Changes happen: next bar / next 4 bars): when that bar starts (ns, an
 * estimate from the tempo; 0: nothing waiting), and the Tanzbär sound it will bring, to send just before it */
int64_t eng_quant_when(int64_t now);
int eng_quant_tanz(int kick_key, int melodic, uint8_t *cc, uint8_t *val);
int eng_many_waiting(void);                      /* 1 while a set from eng_set_many waits for its bar line */
void eng_send_at(uint8_t st, uint8_t d1, uint8_t d2, int64_t when);   /* a message from the screen, timed */
/* 0.6.1, preset slots: many settings at once. Stopped, now; playing, together at the next bar line (the next 4
 * bars with Changes happen at "next 4 bars"), made like a quantised change. Unknown ids are skipped. */
void eng_set_many(const int *ids, const int *vals, int n, int64_t now);
int eng_default(int id);                         /* a setting's default (what eng_defaults would give it) */
const char *eng_field_name(int id);              /* a setting's stable name ("STYLE", "PART0+13"), or "" */
int eng_field_find(const char *name);            /* its id, or -1 (a name from a newer build) */
typedef struct { uint32_t tick; int32_t ns; uint8_t m[3], n; } eng_xev_t;   /* (ns: the time from the tick, 0.16.0) */
enum { ENG_X_PLAYING = -1, ENG_X_EVENTS = -2, ENG_X_SPACE = -3 };
unsigned eng_export_state_size(void);
int eng_export(int bars, int from_top, void *state, eng_xev_t *ev, int ev_cap, uint8_t *out, int out_cap,
               const char *const names[16]);
/* 0.16.0, the WAV export: the same bars' events only (as eng_export renders them, the same rules), each on its tick
 * and the ns from it; *ticks the bars' length, *tick_ns a tick's length. Returns how many, or ENG_X_PLAYING /
 * ENG_X_EVENTS. In the order the engine sent them, which is not always the order of their times. */
int eng_export_events(int bars, int from_top, void *state, eng_xev_t *ev, int ev_cap, uint32_t *ticks,
                      int64_t *tick_ns);
/* 0.16.0: the tempo the song plays at (BPM x 10): the app's, or the MPC's clock while it follows it */
int eng_tempo10(int64_t now);

/* The Tanzbär's sound per style and key (0.5.0, moved from the app's Kotlin): what to send, for the screen side to
 * send it (never from the clock). Cowbell pitch: */
enum { BELL_STYLE, BELL_FIXED, BELL_LINE, NBELLMODE };
#define ENG_TANZ_MAX 21                          /* the most CCs eng_tanz_sound returns */
int eng_bell_melodic(int bell_mode);             /* 1 if the cowbell plays a line in the current style */
int eng_tanz_slot(int cc);                       /* the offset slot of a CC the style sets, else -1 */
int eng_tanz_base(int slot, int melodic);        /* the current style's own value in that slot */
int eng_tanz_sound(int kick_key, int melodic, uint8_t *cc, uint8_t *val);   /* the CCs, in order; returns how many */
int eng_style_tempo(int on);                     /* the tempo a style change moves to ("Picking a style moves the
                                                  * tempo"); the current one when off, following, or in range */
void eng_grids_reset(void);                      /* Grids' Reset: its pattern starts again from the next bar */
int eng_lane_note(int lane);                     /* the note a drum lane sends now (on the ST-224: its pad, fixed) */
int eng_jv_hint(int style, int out[4]);          /* the JV-1010 parts for chords, Marble, arp, lead (0 none); 1 if known */
const char *eng_jv_part(int part);               /* a part's name in the performance ("" if none) */
/* 0.7.9: the style guide's suggested instrument and sound for a style's part (sound_data.h), text to show only */
enum { SH_DRUMS, SH_BASS, SH_CHORDS, SH_LEAD, SH_ARP, SH_NOTE, SH_COUNT };   /* SH_BASS: bass and melodic kick; SH_ARP: arp and Marble */
const char *eng_sound_hint(int style, int what);  /* UTF-8, "" if none */
/* 0.13.0: the program a built-in kit (SND_* of app/snd.h) takes for a style's part (GP_*) when it follows the style:
 * the built-in FM the Volca FM program the style guide names for that part (sound_data.h); 0.14.0, the built-in JV
 * the JV-1010 part the suggestions name (jv_data.h: its programs 0-15 are the parts 1-16); -1 none (keep its own) */
int eng_style_prog(int style, int part, int kit);
/* 0.26.0, "Settings follow the style" (patches.tsv): a built-in kit's knobs for a style, every one but its volume, into cc
 * and val (ENG_SOUND_MAX each; for the sampler its kit and break); returns how many, 0 for a kit without. A part's
 * Flair (drums to melodic kick; -1 for Marble's Chance). The mix's effects (SND_MIX_* of the room and the echo). */
#define ENG_SOUND_MAX 40
int eng_style_sound(int style, int kit, uint8_t *cc, uint8_t *val);
/* 0.31.0: the same for an instrument (eng_inst_*); lead: it plays the lead, whose level in the style (patches.tsv, leadlev:
 * its place under the band) goes on its trim. The FM's and the JV's parts have only that trim. */
int eng_style_inst_sound(int style, int inst, int lead, uint8_t *cc, uint8_t *val);
int eng_style_flair(int style, int part);
int eng_style_fx(int style, uint8_t *param, uint8_t *val);
void eng_panic(int64_t now);                     /* every note off; all notes off, all sound off, reset controllers
                                                  * and pitch bend centred on every channel (transport unchanged) */
void eng_send_now(uint8_t st, uint8_t d1, uint8_t d2, int64_t now);   /* a message from the screen: keys, knobs, wheels */
void eng_arp_press(int note);
void eng_arp_release(int note);
void eng_arp_latch_changed(void);
void eng_chord_key(int pc, int64_t now);
void eng_part_off(int p, int64_t now);

/* for the screen: out[0] running, [1] bar, [2] sixteenth, [3] phrase bars, [4] beat light, [5] parts sounding (bits),
 * [6] tempo x 10 (followed from the clock when it is external), [7] clock seen lately */
void eng_status(int32_t *out, int64_t now);
