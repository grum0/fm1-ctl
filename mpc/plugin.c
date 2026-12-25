/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin, test build (work-order items 10.1 to 10.4): "GEN-1 Port Test".
 *
 * A VST2 instrument for MPC OS 3.10.1+ (32-bit ARM on the Live II). MPC OS drops a plugin's VST MIDI output,
 * so, following Open MPC's route (poc/midiport.c in open-mpc/mpc-vst-plugins, MIT, (c) 2026 sd88me), the plugin
 * opens its own ALSA sequencer client, "GEN-1 Test", with five output ports: "All" (every part) and "A".."D"
 * (one part each, for the "4 ports" routing). The MPC picks them up as MIDI inputs any track can use.
 *
 * It plays the fixed pattern of testpat.c (or the 16ths timing pattern) from the MPC's transport (xport.c), on
 * four channels set by parameters, and a quiet blip on its own audio at each kick, so its timing can be heard
 * against the MPC. The only incoming MIDI it takes is the pads of its own track (0.5.3, effProcessEvents); nothing is
 * passed on, and its own notes coming back from the MPC are left out (0.10.4), so there is no loop through the port.
 *  - 10.2 timing: Timing = Direct or Queue and an output delay (out.c); the audio thread measures the host's
 *    position jitter and the callback's timing for the report.
 *  - 10.3 CV: Watch (read-only) or Ramp on the MPC's `Private` port (cv.c), on a worker thread, off by default.
 *  - A report file in the plugin's folder on the stick, rewritten every 2 s by the worker thread: what the
 *    plugin saw, for Grumo to send back (no SSH needed).
 *
 * Real-time path (processReplacing): no allocation, no locks, no logging, no file I/O; everything shared with
 * other threads is a 32-bit atomic or a word read once per block.
 *
 * The VST2 declarations below are written for this file from the published ABI layout (as Open MPC's and
 * Akai's MIT-licensed SDK headers also do); no Steinberg header is used. */
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bridge.h"
#include "stutter.h"
#include "presets.h"
#include "cv.h"
#include "gen.h"            /* (app/: the style count and names) */
#include "gen1_engine.h"    /* (android/app/src/main/cpp/: the settings' ids) */
#include "out.h"
#include "testpat.h"
#include "xport.h"

/* ---- VST 2.4 ABI (the parts used) ---- */

typedef struct AEffect AEffect;
typedef intptr_t (*audioMasterCallback)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
struct AEffect {
    int32_t magic;
    intptr_t (*dispatcher)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
    void (*process)(AEffect *, float **, float **, int32_t);
    void (*setParameter)(AEffect *, int32_t, float);
    float (*getParameter)(AEffect *, int32_t);
    int32_t numPrograms, numParams, numInputs, numOutputs, flags;
    intptr_t resvd1, resvd2;
    int32_t initialDelay, realQualities, offQualities;
    float ioRatio;
    void *object, *user;
    int32_t uniqueID, version;
    void (*processReplacing)(AEffect *, float **, float **, int32_t);
    void (*processDoubleReplacing)(AEffect *, double **, double **, int32_t);
    char future[56];
};
typedef struct {
    double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
    int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags;
} VstTimeInfo;
/* 0.5.3: MIDI from the host (the pads of the plugin's own track) */
typedef struct {
    int32_t type, byteSize, deltaFrames, flags;
} VstEvent;
typedef struct {
    int32_t type, byteSize, deltaFrames, flags, noteLength, noteOffset;
    char midiData[4];
    char detune, noteOffVelocity, reserved1, reserved2;
} VstMidiEvent;
typedef struct {
    int32_t numEvents;
    intptr_t reserved;
    VstEvent *events[2];                             /* (as many as numEvents) */
} VstEvents;
enum { kVstMidiType = 1 };

enum {
    kEffectMagic = 0x56737450,                       /* 'VstP' */
    effFlagsCanReplacing = 1 << 4, effFlagsProgramChunks = 1 << 5, effFlagsIsSynth = 1 << 8,
    effGetChunk = 23, effSetChunk = 24,
    effOpen = 0, effClose = 1, effSetProgram = 2, effGetProgram = 3, effGetProgramName = 5,
    effGetParamLabel = 6, effGetParamDisplay = 7, effGetParamName = 8, effSetSampleRate = 10,
    effMainsChanged = 12, effProcessEvents = 25, effCanBeAutomated = 26, effGetProgramNameIndexed = 29,
    effGetPlugCategory = 35, effGetEffectName = 45, effGetVendorString = 47, effGetProductString = 48,
    effGetVendorVersion = 49, effCanDo = 51, effGetVstVersion = 58,
    kPlugCategSynth = 2,
    audioMasterAutomate = 0, audioMasterGetTime = 7, audioMasterUpdateDisplay = 42,
    kVstTransportPlaying = 1 << 1, kVstTransportCycleActive = 1 << 2,
    kVstPpqPosValid = 1 << 9, kVstTempoValid = 1 << 10, kVstCyclePosValid = 1 << 12
};

/* ---- identity: must match plugin.json and the folder name "grumo - VST - GEN-1 Port Test" ---- */

#define PT_NAME "GEN-1 Port Test"
#define PT_VENDOR "grumo"
#define PT_UID (('G' << 24) | ('1' << 16) | ('P' << 8) | 'T')
#ifndef PT_VERSION
#define PT_VERSION 200 /* 0.2.0; build.sh passes the real one */
#endif
/* 0.10.1: a second build for the stutter test (read-me S3): 0, and the plugin never sends audioMasterUpdateDisplay. The
 * host's contract says that it also rebuilds the plugin's page; the moved values themselves go by audioMasterAutomate
 * in both builds, and the preset list only changes when the plugin loads. build.sh makes both. */
#ifndef PT_DISPLAY
#define PT_DISPLAY 1
#endif
#ifndef PT_VERSION_TEXT
#define PT_VERSION_TEXT "dev"
#endif

/* ---- parameters: new ones only ever at the end (the MPC saves them by index) ---- */

enum {
    P_BLIP, P_ROUTING, P_CH_A, P_CH_B, P_CH_C, P_CH_D, P_PARTS, P_STATUS,           /* 0.1.0 */
    P_TIMING, P_DELAY, P_PATTERN, P_CV, P_CV_SLOT, P_CV_LEVEL, P_CV_TIME, P_REPORT, /* 0.2.0 */
    P_SOURCE, P_STYLE, P_KEY, P_SCALE, P_SEED, P_BAND,                              /* 0.3.0: GEN-1 */
    P_SWING, P_FEEL, P_MUTATE, P_DMODE, P_DDENS, P_BDENS, P_CDENS, P_LDENS,         /* 0.4.0: GEN-1's own */
    P_FILL, P_SPACE, P_QUANT, P_HOLD, P_DROP, P_MACRO_TO, P_MACRO,
    P_CH_DRUMS, P_CH_CHORDS, P_CH_ARP, P_CH_BASS, P_CH_LEAD, P_CH_KICK, P_CH_MARBLE,  /* 0.4.1: GEN-1's channels */
    P_PANIC,                                                                          /* 0.4.2 */
    P_PAD_BASE,                                                                       /* 0.5.3 */
    P_DSET, P_SIM_CH, P_SIM1_NOTE, P_SIM2_NOTE,                                       /* 0.5.4 */
    P_GX, P_GY, P_CHAOS, P_KDENS, P_SDENS, P_PDENS, P_GHOSTS,                         /* 0.5.5 */
    P_ON0, P_ON_LAST = P_ON0 + GEN_NPARTS - 1,  /* 0.5.5: each part on / off (GEN-1's part order) */
    P_GENRE, P_GSTYLE0, P_GSTYLE_LAST = P_GSTYLE0 + GEN_NCATS - 1,   /* 0.5.7: genre, then a style per genre */
    P_INST0, P_INST_LAST = P_INST0 + GEN_NPARTS - 1,                /* 0.5.7: each part's instrument */
    P_TZOFS0, P_TZOFS_LAST = P_TZOFS0 + TANZ_NOFS - 1,              /* 0.5.8: the Tanzbaer's offsets */
    P_SND_INST, P_SND0, P_SND_LAST = P_SND0 + 24,                   /* 0.5.8: an instrument's controls */
    P_GRID_LANE, P_GON0, P_GON_LAST = P_GON0 + 15, P_GOFF0, P_GOFF_LAST = P_GOFF0 + 15,   /* 0.6.2: the pattern grid */
    /* 0.6.9: the app's settings the plugin lacked (Grumo, 2026-12-10). Per part in GEN-1's part order: the six
     * melodic parts' Mode and Octave (the drums' mode is Drum mode), every part's Variation and Flair. */
    P_MODE0, P_MODE_LAST = P_MODE0 + GEN_NPARTS - 2,
    P_VAR0, P_VAR_LAST = P_VAR0 + GEN_NPARTS - 1,
    P_FLAIR0, P_FLAIR_LAST = P_FLAIR0 + GEN_NPARTS - 1,
    P_OCT0, P_OCT_LAST = P_OCT0 + GEN_NPARTS - 2,
    P_COUPLE, P_VOICE, P_ROOM, P_PHRASE,
    P_SPREAD, P_MBIAS, P_MSHAPE, P_MSTEPS, P_MMEM, P_MSHUF, P_MLEN, P_MRHY,              /* Marble */
    P_HATS, P_HATSTR, P_FLAM, P_RATCHET, P_POCKET, P_LOCKS, P_BELL,                      /* drums */
    P_GEUCLID, P_GLEN0, P_GLEN_LAST = P_GLEN0 + 2, P_GROT0, P_GROT_LAST = P_GROT0 + 2,
    P_GACC0, P_GACC_LAST = P_GACC0 + 2, P_GRES, P_GOHAT,                                 /* Grids */
    P_MBXPOSE, P_MBTUNE, P_MBLO, P_BEND, P_STLEVEL, P_STHOLD, P_CHOPS, P_CHOPCH, P_CHOPLEN, P_CHOPMIX,   /* gear */
    P_FILLTYPE, P_JVVEL0, P_JVVEL_LAST = P_JVVEL0 + GEN_NPARTS - 1,   /* 0.7.0: Hold fill's type; JV-1010 velocity per part */
    P_LNOTE0, P_LNOTE_LAST = P_LNOTE0 + L_SIM1 - 1,   /* 0.7.3: the note of each kit lane, Kick .. Cymbal (Simmons: above) */
    P_COWBCH, P_COWBOCT,                                /* 0.7.4: the cowbell's own channel (pitched notes) and octave */
    P_HATLEVEL,                                         /* 0.9.0: a trim on every hat's level, percent */
    P_STYLES,                                           /* 0.10.0: the style, on a scale with room to grow (below) */
    NPAR
};

static const char *const PAR_NAME[NPAR] = {
    "Blip", "Routing", "Part A ch", "Part B ch", "Part C ch", "Part D ch", "Parts", "Status",
    "Timing", "Delay ms", "Pattern", "CV out", "CV slot", "CV level", "CV time", "Report",
    "Source", "Style", "Key", "Scale", "Seed", "Band",
    "Swing", "Feel", "Mutate", "Drum mode", "Drums dens", "Bass dens", "Chord dens", "Lead dens",
    "Fill every", "Space", "Changes", "Hold fill", "Drop", "Macro to", "Macro",
    "Drums ch", "Chords ch", "Arp ch", "Bass ch", "Lead ch", "Kick ch", "Marble ch",
    "Panic", "Pads from",
    "Drum set", "Simmons ch", "Simmons 1", "Simmons 2",
    "Grids X", "Grids Y", "Chaos", "Kick dens", "Snare dens", "Perc dens", "Ghosts",
    "Drums on", "Chords on", "Arp on", "Bass on", "Lead on", "Kick on", "Marble on",
    "Genre", "Style HIP", "Style FNK", "Style RNB", "Style ELC", "Style BRK", "Style HSE", "Style BAS", "Style IDM",
    "Style WLD",
    "Drums inst", "Chords inst", "Arp inst", "Bass inst", "Lead inst", "Kick inst", "Marble inst",
    "Tz BD decay", "Tz BD tone", "Tz SD tone", "Tz SD noise", "Tz SD decay", "Tz CP filter", "Tz CP decay",
    "Tz CP attack", "Tz TT decay", "Tz CO decay", "Tz CB decay", "Tz CL decay", "Tz CY tone", "Tz CY decay",
    "Tz CH decay", "Tz OH decay",
    "Sounds of", "Sound 1", "Sound 2", "Sound 3", "Sound 4", "Sound 5", "Sound 6", "Sound 7", "Sound 8", "Sound 9",
    "Sound 10", "Sound 11", "Sound 12", "Sound 13", "Sound 14", "Sound 15", "Sound 16", "Sound 17", "Sound 18",
    "Sound 19", "Sound 20", "Sound 21", "Sound 22", "Sound 23", "Sound 24", "Sound 25",
    "Grid lane", "On 1", "On 2", "On 3", "On 4", "On 5", "On 6", "On 7", "On 8", "On 9", "On 10", "On 11", "On 12",
    "On 13", "On 14", "On 15", "On 16",
    "Out 1", "Out 2", "Out 3", "Out 4", "Out 5", "Out 6", "Out 7", "Out 8", "Out 9", "Out 10", "Out 11", "Out 12",
    "Out 13", "Out 14", "Out 15", "Out 16",
    "Chords mode", "Arp mode", "Bass mode", "Lead mode", "Kick mode", "Marble mode",
    "Drums var", "Chords var", "Arp var", "Bass var", "Lead var", "Kick var", "Marble var",
    "Drums flair", "Chords flair", "Arp flair", "Bass flair", "Lead flair", "Kick flair", "Chance",
    "Chords oct", "Arp oct", "Bass oct", "Lead oct", "Kick oct", "Marble oct",
    "With kick", "Voicing", "Make room", "Phrase",
    "Spread", "Bias", "Shape", "Steps", "Memory", "Shuffle", "Length", "Rhythm",
    "Hats", "Hat straight", "Flam", "Ratchets", "Pocket", "Sound locks", "Bell line",
    "Euclidean", "BD length", "SD length", "HH length", "BD rotation", "SD rotation", "HH rotation",
    "BD accent", "SD accent", "HH accent", "Grids clock", "Open hats",
    "MBase xpose", "MBase tune", "MBase lowest", "Bend range", "ST levels", "ST hold", "Chops", "Chop ch",
    "Chop length", "Rearrange",
    "Fill type", "JV drums", "JV chords", "JV arp", "JV bass", "JV lead", "JV kick", "JV marble",
    "Kick note", "Snare note", "Rim note", "Clap note", "CH hat note", "OH hat note", "Lo tom note", "Hi tom note",
    "Lo conga nt", "Hi conga nt", "Cowbell note", "Claves note", "Cymbal note",
    "Cowbell ch", "Cowbell oct",
    "Hat level", "Styles"
};
/* 0.10.0: a host keeps a parameter as a fraction of its range, so three styles more on Style's 89 steps would have moved
 * recorded automation and Q-Link values to other styles (from the 16th on), and the Hip-hop and Funk pickers' too. So
 * Style and the nine genre pickers stay as released, on the first 89 styles; Styles, appended, is the one the page and
 * the Q-Links use: 128 steps for good, the styles from 0. They follow each other. A new style is shown by Styles only:
 * Style then rests on its last step (with the playing style's name), the pickers on "-". */
#define OLD_NSTYLES 89
#define STYLE_STEPS 128
_Static_assert(GEN_NSTYLES <= STYLE_STEPS && GEN_NSTYLES >= OLD_NSTYLES, "the Styles parameter's scale");
static const int PAR_STEPS[NPAR] = { 3, 3, 16, 16, 16, 16, 5, 1, 2, 41, 2, 3, 8, 3, 4, 2, 2, OLD_NSTYLES, 12, 2, 10000, 5,
                                     /* 0.4.0: from the engine's ranges at load (g_steps) */ };

/* 0.4.0: plugin parameters that are GEN-1 settings one to one (value = the engine's low end + the step). The
 * MPC can automate them, so Hold fill, Drop and the macro can be played from its pads and Q-Links. */
typedef struct { int par, id; } EngMap;
static const EngMap EMAP[] = {
    { P_SWING, F_SWING }, { P_FEEL, F_FEEL }, { P_MUTATE, F_MUTATE }, { P_DMODE, F_PART(GP_DRUMS, PF_MODE) },
    { P_DDENS, F_PART(GP_DRUMS, PF_DENS) }, { P_BDENS, F_PART(GP_BASS, PF_DENS) },
    { P_CDENS, F_PART(GP_CHORD, PF_DENS) }, { P_LDENS, F_PART(GP_LEAD, PF_DENS) },
    { P_FILL, F_FILL_EVERY }, { P_SPACE, F_SPACE }, { P_QUANT, F_QUANT }, { P_HOLD, F_HOLD_FILL }, { P_DROP, F_DROP },
    { P_MACRO_TO, F_MACRO_TGT }, { P_MACRO, F_MACRO },
    /* 0.4.1: each part's channel (0..15). The engine's own default is channel 1 for every part (the app sets its
     * rig from the screen's side), so these carry their own defaults: the app's rig (RIG_CHAN). */
    { P_CH_DRUMS, F_PART(GP_DRUMS, PF_CHAN) }, { P_CH_CHORDS, F_PART(GP_CHORD, PF_CHAN) },
    { P_CH_ARP, F_PART(GP_ARP, PF_CHAN) }, { P_CH_BASS, F_PART(GP_BASS, PF_CHAN) },
    { P_CH_LEAD, F_PART(GP_LEAD, PF_CHAN) }, { P_CH_KICK, F_PART(GP_KICK, PF_CHAN) },
    { P_CH_MARBLE, F_PART(GP_RAND, PF_CHAN) },
    /* 0.5.4: the Simmons SDS-200 (MPC trigger outs): which drum lanes play, the Simmons lanes' channel (0: the
     * drums') and notes. The plugin's own defaults (SIM_DEF) put it on a channel of its own, on the notes a CV
     * track's pads A01 and A02 take. */
    { P_DSET, F_DSET }, { P_SIM_CH, F_SIM_CHAN },
    { P_SIM1_NOTE, F_LANE0 + L_SIM1 }, { P_SIM2_NOTE, F_LANE0 + L_SIM2 },
    /* 0.5.5: for the skin's Drums page (Grids X and Y as two knobs, Grumo 2026-12-08) */
    { P_GX, F_GX }, { P_GY, F_GY }, { P_CHAOS, F_CHAOS }, { P_KDENS, F_DENS_GRP0 }, { P_SDENS, F_DENS_GRP0 + 1 },
    { P_PDENS, F_DENS_GRP0 + 2 }, { P_GHOSTS, F_GHOSTS },
    /* 0.5.8: the Tanzbaer's offsets on its style sound (TANZ_CCS order, no tunings: they follow the key), as the app's
     * Control page keeps them */
    { P_TZOFS0, F_TANZ_OFS0 }, { P_TZOFS0 + 1, F_TANZ_OFS0 + 1 }, { P_TZOFS0 + 2, F_TANZ_OFS0 + 2 },
    { P_TZOFS0 + 3, F_TANZ_OFS0 + 3 }, { P_TZOFS0 + 4, F_TANZ_OFS0 + 4 }, { P_TZOFS0 + 5, F_TANZ_OFS0 + 5 },
    { P_TZOFS0 + 6, F_TANZ_OFS0 + 6 }, { P_TZOFS0 + 7, F_TANZ_OFS0 + 7 }, { P_TZOFS0 + 8, F_TANZ_OFS0 + 8 },
    { P_TZOFS0 + 9, F_TANZ_OFS0 + 9 }, { P_TZOFS0 + 10, F_TANZ_OFS0 + 10 }, { P_TZOFS0 + 11, F_TANZ_OFS0 + 11 },
    { P_TZOFS0 + 12, F_TANZ_OFS0 + 12 }, { P_TZOFS0 + 13, F_TANZ_OFS0 + 13 }, { P_TZOFS0 + 14, F_TANZ_OFS0 + 14 },
    { P_TZOFS0 + 15, F_TANZ_OFS0 + 15 },
    /* 0.6.9: the rest of the app's settings (Parts, Play, Drums and Rig pages; not the keyboard's or the clock's) */
    { P_MODE0, F_PART(GP_CHORD, PF_MODE) }, { P_MODE0 + 1, F_PART(GP_ARP, PF_MODE) }, { P_MODE0 + 2, F_PART(GP_BASS, PF_MODE) },
    { P_MODE0 + 3, F_PART(GP_LEAD, PF_MODE) }, { P_MODE0 + 4, F_PART(GP_KICK, PF_MODE) }, { P_MODE0 + 5, F_PART(GP_RAND, PF_MODE) },
    { P_VAR0, F_PART(GP_DRUMS, PF_VAR) }, { P_VAR0 + 1, F_PART(GP_CHORD, PF_VAR) }, { P_VAR0 + 2, F_PART(GP_ARP, PF_VAR) },
    { P_VAR0 + 3, F_PART(GP_BASS, PF_VAR) }, { P_VAR0 + 4, F_PART(GP_LEAD, PF_VAR) }, { P_VAR0 + 5, F_PART(GP_KICK, PF_VAR) },
    { P_VAR0 + 6, F_PART(GP_RAND, PF_VAR) },
    { P_FLAIR0, F_PART(GP_DRUMS, PF_FLAIR) }, { P_FLAIR0 + 1, F_PART(GP_CHORD, PF_FLAIR) }, { P_FLAIR0 + 2, F_PART(GP_ARP, PF_FLAIR) },
    { P_FLAIR0 + 3, F_PART(GP_BASS, PF_FLAIR) }, { P_FLAIR0 + 4, F_PART(GP_LEAD, PF_FLAIR) },
    { P_FLAIR0 + 5, F_PART(GP_KICK, PF_FLAIR) }, { P_FLAIR0 + 6, F_PART(GP_RAND, PF_FLAIR) },
    { P_OCT0, F_PART(GP_CHORD, PF_OCT) }, { P_OCT0 + 1, F_PART(GP_ARP, PF_OCT) }, { P_OCT0 + 2, F_PART(GP_BASS, PF_OCT) },
    { P_OCT0 + 3, F_PART(GP_LEAD, PF_OCT) }, { P_OCT0 + 4, F_PART(GP_KICK, PF_OCT) }, { P_OCT0 + 5, F_PART(GP_RAND, PF_OCT) },
    { P_COUPLE, F_COUPLE }, { P_VOICE, F_VOICE }, { P_ROOM, F_ROOM }, { P_PHRASE, F_PHRASE },
    { P_SPREAD, F_SPREAD }, { P_MBIAS, F_M_BIAS }, { P_MSHAPE, F_M_SHAPE }, { P_MSTEPS, F_M_STEPS }, { P_MMEM, F_M_MEMORY },
    { P_MSHUF, F_M_SHUFFLE }, { P_MLEN, F_M_LEN }, { P_MRHY, F_M_RHYTHM },
    { P_HATS, F_HAT_DENS }, { P_HATSTR, F_HAT_STRAIGHT }, { P_FLAM, F_FLAM }, { P_RATCHET, F_RATCHET }, { P_POCKET, F_POCKET },
    { P_LOCKS, F_LOCKS },   /* (P_BELL: not here from 0.7.3; it picks the cowbell's mode for br_tanz, below) */
    { P_GEUCLID, F_G_EUCLID }, { P_GLEN0, F_G_LEN0 }, { P_GLEN0 + 1, F_G_LEN0 + 1 }, { P_GLEN0 + 2, F_G_LEN0 + 2 },
    { P_GROT0, F_G_ROT0 }, { P_GROT0 + 1, F_G_ROT0 + 1 }, { P_GROT0 + 2, F_G_ROT0 + 2 },
    { P_GACC0, F_G_ACC0 }, { P_GACC0 + 1, F_G_ACC0 + 1 }, { P_GACC0 + 2, F_G_ACC0 + 2 }, { P_GRES, F_G_RES }, { P_GOHAT, F_G_OHAT },
    { P_MBXPOSE, F_MB_XPOSE }, { P_MBTUNE, F_MB_TUNE }, { P_MBLO, F_MB_LO }, { P_BEND, F_BEND }, { P_STLEVEL, F_ST_LEVEL },
    { P_STHOLD, F_ST_HOLD }, { P_CHOPS, F_CHOPS }, { P_CHOPCH, F_CHOP_CHAN }, { P_CHOPLEN, F_CHOP_LEN }, { P_CHOPMIX, F_CHOP_MIX },
    /* 0.7.0 (app 0.7.8's core): what Hold fill plays; a velocity offset per part while it plays the JV-1010 */
    { P_FILLTYPE, F_FILL_TYPE },
    { P_JVVEL0, F_JV_VEL0 }, { P_JVVEL0 + 1, F_JV_VEL0 + 1 }, { P_JVVEL0 + 2, F_JV_VEL0 + 2 }, { P_JVVEL0 + 3, F_JV_VEL0 + 3 },
    { P_JVVEL0 + 4, F_JV_VEL0 + 4 }, { P_JVVEL0 + 5, F_JV_VEL0 + 5 }, { P_JVVEL0 + 6, F_JV_VEL0 + 6 },
    /* 0.7.3 (Grumo, 2026-12-19): the kit lanes' notes, as the app's Drums page sets them */
    { P_LNOTE0, F_LANE0 }, { P_LNOTE0 + 1, F_LANE0 + 1 }, { P_LNOTE0 + 2, F_LANE0 + 2 }, { P_LNOTE0 + 3, F_LANE0 + 3 },
    { P_LNOTE0 + 4, F_LANE0 + 4 }, { P_LNOTE0 + 5, F_LANE0 + 5 }, { P_LNOTE0 + 6, F_LANE0 + 6 },
    { P_LNOTE0 + 7, F_LANE0 + 7 }, { P_LNOTE0 + 8, F_LANE0 + 8 }, { P_LNOTE0 + 9, F_LANE0 + 9 },
    { P_LNOTE0 + 10, F_LANE0 + 10 }, { P_LNOTE0 + 11, F_LANE0 + 11 }, { P_LNOTE0 + 12, F_LANE0 + 12 },
    { P_COWBCH, F_COWB_CHAN }, { P_COWBOCT, F_COWB_OCT },   /* 0.7.4 (Grumo, 2026-12-19) */
    { P_HATLEVEL, F_HAT_LEVEL },                            /* 0.9.0 (Grumo, 2026-12-23) */
};
_Static_assert(P_LNOTE_LAST - P_LNOTE0 == L_CYM - L_KICK && L_CYM + 1 == L_SIM1, "0.7.3's lane notes: Kick .. Cymbal");
/* 0.6.9: which GEN-1 part each Mode / Octave parameter is (the drums have none here) */
static const uint8_t MELODIC[GEN_NPARTS - 1] = { GP_CHORD, GP_ARP, GP_BASS, GP_LEAD, GP_KICK, GP_RAND };
/* Grumo's rig as the app has it (Store.kt: INSTRUMENTS, DEFAULT_TARGET): Tanzbaer Lite 4, JV-1010 13, Volca FM 2,
 * MB-33 12, Monologue 3, MBase 11 8, JV-1010 part 2 7 (1-based here). */
/* 0.4.2: Routing = 4 ports for GEN-1, by instrument: A the drum machines (drums, melodic kick), B the bass, C the
 * JV-1010 (chords, Marble), D the other synths (lead, arp). Index: GEN-1's parts. */
static const uint8_t PART_PORT[GEN_NPARTS] = { 1, 3, 4, 2, 4, 1, 3 };
static const struct { int par, chan; } RIG_CHAN[] = {
    { P_CH_DRUMS, 4 }, { P_CH_CHORDS, 13 }, { P_CH_ARP, 2 }, { P_CH_BASS, 12 }, { P_CH_LEAD, 3 }, { P_CH_KICK, 8 },
    { P_CH_MARBLE, 7 },
};
#define NEMAP ((int)(sizeof EMAP / sizeof *EMAP))
static int g_steps[NPAR];       /* every parameter's step count */
static int g_lo[NPAR];          /* the engine's low end, for EMAP parameters */
static int g_def[F_COUNT];      /* the engine's defaults, read once before anything plays */
static int g_pdef[NPAR], g_pdef_ok; /* every parameter's default, for a state that lacks it */
static char g_by_par[F_COUNT];  /* settings a plugin parameter sets (a restore leaves them to the parameter) */
static const char *const FILL_TXT[7] = { "Phrase", "Never", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" };
static const char *const QUANT_TXT[3] = { "Now", "Next bar", "4 bars" };
static const char *const MTGT_TXT[3] = { "Velocity", "Gate", "Filter" };
/* 0.6.9: the app's choices, at most 12 characters (PartsScreen, PlayScreen, DrumsScreen) */
static const char *const COUPLE_TXT[4] = { "Style's", "Free", "Follows kick", "Locked kick" };
static const char *const VOICE_TXT[4] = { "Style", "Tight", "Wide", "Octaves" };
static const char *const ROOM_TXT[3] = { "Off", "Shorten", "Drop chords" };
static const char *const PHRASE_TXT[4] = { "1 bar", "2 bars", "4 bars", "8 bars" };
static const char *const MRHY_TXT[3] = { "Coin", "Answer drums", "Markov" };
static const char *const HATS_TXT[4] = { "With the kit", "1/4", "1/8", "1/16" };
static const char *const GRES_TXT[3] = { "Half speed", "Normal", "Double speed" };
static const char *const STLEVEL_TXT[3] = { "Pressure", "Ghost pad", "Both" };
static const char *const STHOLD_TXT[6] = { "Pad's own", "1/16", "1/8", "1/4", "1/2", "1 bar" };
static const char *const CHOPLEN_TXT[5] = { "1/16", "1/8", "1/4", "1/2", "1 bar" };
static const char *const FILLTYPE_TXT[3] = { "Bar end", "Now", "Roll" };   /* (0.7.0) */
static const char *const DSET_TXT[GEN_NDSET] = { "All", "Kit", "Simmons", "Kick", "No kick" };   /* 0.5.4 */
/* 0.5.0: the plugin parameter that sets a GEN-1 setting, and the step that gives `val` (0 if none; the parts' On
 * go through Band, see best_band). The Seed parameter holds 0..9999 of the engine's 0..65535. */
static int par_for(int id, int val, int *par, int *k)
{
    if (id == F_STYLE)
        *par = P_STYLES, *k = val < GEN_NSTYLES ? val : GEN_NSTYLES - 1;
    else if (id == F_ROOT)
        *par = P_KEY, *k = val;
    else if (id == F_MINOR)
        *par = P_SCALE, *k = val ? 0 : 1;
    else if (id == F_SEED)
        *par = P_SEED, *k = val < 0 ? 0 : val % 10000;
    else {
        int i = 0;
        while (i < NEMAP && EMAP[i].id != id)
            i++;
        if (i == NEMAP)
            return 0;
        const long long d = (long long)val - g_lo[EMAP[i].par];   /* (0.5.5: a negative low end can overflow) */
        *par = EMAP[i].par, *k = d < 0 ? 0 : d > 1000000 ? 1000000 : (int)d;
    }
    if (*k < 0)
        *k = 0;
    if (*k >= g_steps[*par])
        *k = g_steps[*par] - 1;
    return 1;
}

/* Settings the plugin decides, or that are momentary: never in the saved state. */
static int not_saved(int id)
{
    return id == F_CLOCK || id == F_TEMPO || id == F_HOLD_FILL || id == F_DROP || id == F_MACRO ||
           id == F_PART_MUTE || id == F_PART_SOLO;     /* (0.5.6: the pads' mutes and solos, while held) */
}

/* 0.4.0: built-in programs (the MPC's preset list): a style each; 0 changes nothing. */
static const char *const PROGRAMS[] = {
    "As saved", "Dilla", "Boom Bap", "G-Funk", "Electro", "Miami bass", "French touch", "Detroit tech",
    "Acid techno", "Jungle", "Afrobeat", "Dub techno", "Punk-funk",
};                                      /* (0.5.2: the styles' short names, gen_style_short) */
#define NPROG ((int)(sizeof PROGRAMS / sizeof *PROGRAMS))
/* 0.5.0: the app's presets ("GEN-1 presets" beside the report on the stick), after the built-in programs. 0.5.1:
 * each copy reads the folder when it is created, into a table of its own (read-only afterwards, freed when the copy
 * closes), so new files show in any copy made after them, whatever other copies are open. */
typedef struct {
    int n;
    ps_slot slot[UPS_MAX];
} PresetTable;
static const char *g_preset_dir;        /* (tests: another folder) */
/* Defaults: blip low, one port, Grumo's rig (Tanzbaer Lite 4, MB-33 12, Monologue 3, JV-1010 part 1 13), all
 * parts, direct, no delay, the test pattern, CV off (slot 1, 50 %, 4 s), report on. */
static const int PAR_DEF[NPAR] = { 1, 0, 3, 11, 2, 12, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1,
                                   1, 0, 0, 0, 0, 3 }; /* (GEN-1 on; style, key, scale, seed: the engine's, set at load) */
static const char *const SOURCE_TXT[2] = { "Test", "GEN-1" };
static const char *const KEY_TXT[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static const char *const SCALE_TXT[2] = { "Minor", "Major" };
/* Band: which of GEN-1's parts play (the app's Parts switches) */
static const char *const BAND_TXT[5] = { "Drums", "+ Bass", "+ Chords", "+ Lead", "All 7" };
static const unsigned char BAND_PARTS[5] = {
    1u << GP_DRUMS,
    1u << GP_DRUMS | 1u << GP_BASS,
    1u << GP_DRUMS | 1u << GP_BASS | 1u << GP_CHORD,
    1u << GP_DRUMS | 1u << GP_BASS | 1u << GP_CHORD | 1u << GP_LEAD,
    0x7Fu,
};
/* 0.5.0: the Band that plays exactly these parts, else the smallest that plays them all */
static int best_band(unsigned mask)
{
    for (int b = 0; b < 5; b++)
        if (BAND_PARTS[b] == mask)
            return b;
    for (int b = 0; b < 5; b++)
        if ((BAND_PARTS[b] & mask) == mask)
            return b;
    return 4;
}
/* 0.5.6: the plugin track's pads, from "Pads from" (pad A01) up, bank A. Bottom row A01-A04, then A05-A08, the
 * parts on A09-A15 (Band's order). */
enum { PAD_HOLD, PAD_DROP, PAD_PANIC, PAD_MUTATE, PAD_SEED, PAD_PREV, PAD_NEXT, PAD_SOLO, PAD_PART0, PAD_COUNT = PAD_PART0 + 7 };
static const uint8_t PAD_PARTS[7] = { GP_DRUMS, GP_BASS, GP_CHORD, GP_LEAD, GP_ARP, GP_KICK, GP_RAND };
/* 0.5.7: the genres as the page shows them (12 characters at most; the app's names are longer) */
static const char *const GENRE_TXT[GEN_NCATS] = {
    "Hip-hop", "Funk", "R&B / pop", "Electro", "Breaks", "House/techno", "UK bass", "IDM", "World",
};
/* 0.5.7: the app's instruments: a short name for the page, the profile (PF_DEV) and the default channel, in the
 * app's order (instrument parameters are saved by position). 0.6.6: from the core's list (instruments.tsv, the one
 * list for the app, the core and the plugin), copied once at load like the controls below. */
#define NINST ENG_NINST_PLUGIN                   /* (0.8.1: the core's list less the app's own instruments, II_APP) */
static struct { const char *key, *name; uint8_t dev, chan; } INST[NINST];
static uint8_t INST_DEFAULT[GEN_NPARTS];        /* (each part's instrument in a new setup) */
/* 0.5.8: each instrument's controls from the core's profiles (eng_prof_*), copied once at load so the audio thread
 * only reads tables: CC or program change, number, range, default (-1 none), options ("a|b|c" or "") */
#define NSND 25
enum { SK_NONE = -1 };
static struct { int8_t kind; uint8_t num, lo, hi; int16_t def; const char *name, *opts; } g_snd[NINST][NSND];
static uint8_t g_snd_n[NINST];
/* 0.5.7: each genre's styles in the app's order (the style enum's), filled once at load */
static uint8_t g_cat_n[GEN_NCATS], g_cat_style[GEN_NCATS][GEN_NSTYLES], g_style_pos[GEN_NSTYLES];
static const char *const BLIP_TXT[3] = { "Off", "Low", "High" };
static const char *const ROUTE_TXT[3] = { "1 port", "4 ports", "Per part" };   /* (0.8.0: a port per part) */
enum { ROUTE_ONE, ROUTE_FOUR, ROUTE_PART };
static const char *const PARTS_TXT[5] = { "All", "A", "B", "C", "D" };
static const char *const TIMING_TXT[2] = { "Direct", "Queue" };
static const char *const PATTERN_TXT[2] = { "Test", "16ths" };
static const char *const CV_TXT[3] = { "Off", "Watch", "Ramp (n/a)" };    /* (0.5.3: no Ramp, see worker) */
static const char *const LEVEL_TXT[3] = { "25%", "50%", "100%" };
static const double LEVEL_VAL[3] = { 0.25, 0.5, 1.0 };
static const char *const TIME_TXT[4] = { "2 s", "4 s", "8 s", "16 s" };
static const double TIME_VAL[4] = { 2.0, 4.0, 8.0, 16.0 };
/* 0.8.0: the per-part ports in the core's part order (GP_DRUMS ..), so OUT_PART0 + part is a part's */
static const char *const PORT_NAME[OUT_PORTS] = { "All", "A", "B", "C", "D", "Drums", "Chords", "Arp", "Bass", "Lead",
                                                  "Kick", "Marble" };
enum { CV_OFF, CV_WATCH, CV_RAMP };

#define MAX_EV 512
#define STR_MAX 24 /* never write more than this (+NUL) into a host string buffer; the SDK allows 32 */

/* Measurements: written by the audio thread, read by the worker (32-bit atomics). */
enum {
    S_BLOCKS, S_FR_MIN, S_FR_MAX, S_SR, S_TEMPO100, S_PLAYING, S_STARTS, S_STOPS, S_WRAPS, S_CUTS,
    S_PPQ_N, S_PPQ_MIN, S_PPQ_MAX,         /* host position minus expected, micro-quarter-notes, since Start */
    S_CB_N, S_CB_SUM, S_CB_MAX,            /* |callback interval - block length|, microseconds, since Start */
    S_EV_MAX,                              /* most events in one block */
    S_CPU_N, S_CPU_SUM, S_CPU_MAX,         /* 0.3.0: time spent in a block, microseconds, since Start */
    S_CH_GET, S_CH_SET, S_CH_BAD, S_CH_APPLIED, S_PROG_SET, S_PROG_ASKED, /* 0.4.0: what the host does with state */
    S_TZ_SENT, S_TZ_AHEAD, S_TAKEOVER,     /* 0.4.1: Tanzbaer sounds sent (of which ahead of a bar line), engine taken over */
    S_PANIC,                               /* 0.4.2 */
    S_SLOT,                                /* 0.5.0: app presets loaded */
    S_PAD_N, S_PAD_LAST, S_PAD_CH,         /* 0.5.3: notes heard from the track's pads, the last one and its channel */
    S_SND_SENT,                            /* 0.5.8: instrument controls sent */
    S_REPORTED,                            /* 0.5.9: display updates asked of the host (0.10.1: or left out) */
    S_PAD_ECHO,                            /* 0.10.4: its own notes that came back as incoming MIDI (ignored) */
    S_POS,                                 /* 0.10.7: the song's position, quarter notes x 100 (the last one played) */
    NSTAT
};

typedef struct {
    AEffect fx;
    audioMasterCallback master;
    double sr;
    int par[NPAR];              /* choice indices; written by the host's threads, read by the others */
    xp_state xp;
    tp_state tp;
    out_t out;
    int32_t st[NSTAT];
    int64_t load_us;            /* 0.10.7: when it was loaded: the stutter log's times count from here */
    slog slog;                  /* 0.10.7: what happened when, for the report (stutter.h) */
    /* audio thread only */
    float env, phase;           /* blip */
    double last_ppq, last_blk, last_tempo;
    int last_ok;
    struct timespec last_ts;
    int ts_ok;
    tp_ev ev[MAX_EV];
    int64_t samples;            /* frames processed */
    int64_t clock_ns;           /* 0.4.5: the plugin's own clock for the engine, block by block at the rate of each
                                 * (from samples / rate, a rate change moved all of time and sent notes far ahead) */
    int src;                    /* the source playing last block: 0 test pattern, 1 GEN-1 */
    int owner;                  /* this copy has the engine (one per process) */
    int applied[NPAR];          /* audio thread: the value last sent to the engine for a GEN-1 parameter (-1: none) */
    int32_t snap[F_COUNT];      /* the engine's settings, copied by the audio thread each block, for the saved state */
    int snap_ok;
    int pend_vals[F_COUNT];     /* a restored state, waiting for the audio thread (pend_flag) */
    int pend_flag;              /* 0.4.5: 0 none, 1 ready, 2 the audio thread is taking it, 3 the host's thread is
                                 * writing it (a restore no longer waits for a copy that isn't playing GEN-1) */
    int program;
    char *chunk;                /* the last state handed to the host */
    int fresh;                  /* 0.4.1: this copy has just taken the engine (atomic; the audio thread starts it) */
    int last_n;                 /* events in the last block (tests) */
    /* 0.4.1, audio thread: the Tanzbaer's sound per style and key, as the app sends it */
    int tz_sig[7], tz_force, tz_pend;
    double tz_q;                /* song position (quarter notes) to send a waiting sound at */
    int tz_n, tz_ch;
    uint8_t tz_cc[ENG_TANZ_MAX], tz_val[ENG_TANZ_MAX];
    int panic_was;              /* 0.4.2, audio thread: Panic as last seen (it acts when pressed) */
    int pad_held;               /* 0.5.3, audio thread: pads held (bit = pad: 0 Hold fill, 1 Drop, 3 Mutate, 7 Solo;
                                 * 0.6.7: 2 Panic, only for its light) */
    int pad_panic;              /* 0.5.3, audio thread: the Panic pad was pressed (taken by the next block) */
    int touch_panic;            /* 0.6.8: PANIC pressed on the page (taken by the next block, however short the press) */
    int mom_latch;              /* 0.6.8: HOLD FILL / DROP tapped on the page (bit 0 / 1): on until the next tap */
    long mom_at[2];             /* 0.6.8, host thread: when each was last pressed */
    int mom_cancel[2];          /*        and whether that press only let a tapped one go */
    int pad_mute, pad_solo;     /* 0.5.6: parts muted / soloed by pads A09-A15 while held (bit per GEN-1 part) */
    int pad_seed;               /* 0.5.6: the New seed pad was pressed (taken by the next block) */
    int pad_style;              /* 0.5.6: style steps asked by the Prev / Next style pads (taken by the next block) */
    int mute_sent, solo_sent;   /* 0.5.6, audio thread: the mutes / solos last sent (-1: none) */
    uint32_t rng;               /* 0.5.6, audio thread: New seed's numbers (xorshift: rand() may lock) */
    int genre_style;            /* 0.5.7: the style the genre pickers last followed (-1: follow again) */
    uint8_t snd[NINST][NSND];   /* 0.5.8: each instrument's controls as set (0xFF: never set, not sent) */
    uint32_t snd_dirty[NINST];  /* 0.5.8: controls to send (bit per control; set by the host's thread, taken here) */
    int snd_all;                /* 0.5.8: send every set control again (Start, GEN-1 on, a restore, Panic) */
    int lock_on[GEN_NLANES], lock_off[GEN_NLANES];   /* 0.6.2: the pattern grid's locks per drum lane (16 steps), this
                                                      * copy's: the engine gets them from here (restores and presets too) */
    int lock_dirty;             /* 0.6.2: lanes whose locks changed on the page (bit per lane), sent by the next block */
    int wait_vals[F_COUNT];     /* 0.4.3, audio thread: a set given to the engine that waits for its bar line */
    int waiting;
    uint8_t route[16];          /* 0.4.2, audio thread: each channel's port with Routing = 4 ports */
    uint8_t held[OUT_PORTS][16][16];   /* 0.4.5, audio thread: notes sounding, per port and channel (a bit per note) */
    int prog_req;               /* 0.5.0: an app preset picked, for the audio thread (0: none) */
    char wait_has[F_COUNT];     /* 0.5.0: which settings of wait_vals are waiting */
    /* 0.10.4, audio thread: the last two note-ons sent, per channel and note (when, on `samples`, and the velocity), so
     * that one coming back is known for what it is; and those that did, until their note-off (a bit per note) */
    struct { int64_t at[2]; uint8_t vel[2]; } sent[16][128];
    uint8_t echo[16][16];
    uint32_t route_key;         /* 0.4.5: Routing and the channel ports as last sent (route_ok: there is one) */
    int route_ok;
    /* worker */
    pthread_t thread;
    int thread_on, stop;
    int rep[NPAR];              /* 0.5.9: each parameter's value as the host last knew it (set by it, or reported) */
    char report_path[512];
    char preset_dir[512];       /* 0.5.0: where the app's presets were looked for */
    PresetTable *presets;       /* 0.5.1: this copy's (NULL: none could be read) */
} Inst;

static int prog_count(const Inst *s) { return NPROG + (s->presets ? s->presets->n : 0); }
static const char *prog_name(const Inst *s, int i)
{
    return i >= 0 && i < NPROG ? PROGRAMS[i] : i >= NPROG && i < prog_count(s) ? s->presets->slot[i - NPROG].name : "";
}

static Inst *self(AEffect *e) { return (Inst *)e->object; }
static int par_get(const Inst *s, int i) { return __atomic_load_n(&s->par[i], __ATOMIC_RELAXED); }
/* 0.7.3: Bell line On: the cowbell always plays a line (the app's Cowbell pitch Melodic); Off: as the style has it */
static int bell_mode(const Inst *s) { return par_get(s, P_BELL) ? BELL_LINE : BELL_STYLE; }
static void par_set(Inst *s, int i, int v) { __atomic_store_n(&s->par[i], v, __ATOMIC_RELAXED); }
static unsigned on_mask(const Inst *s)
{
    unsigned m = 0;
    for (int p = 0; p < GEN_NPARTS; p++)
        if (par_get(s, P_ON0 + p))
            m |= 1u << p;
    return m;
}
static void set_on_mask(Inst *s, unsigned m)
{
    for (int p = 0; p < GEN_NPARTS; p++)
        par_set(s, P_ON0 + p, (int)(m >> p & 1u));
}
/* 0.5.7: Genre and the per-genre pickers follow a style: its genre, its place in that genre's list (1..), and "-" (0)
 * in the other genres' pickers, so picking any style there is always a change the host sends */
/* 0.5.8: a Sound slot's 0..127 and the control's own range */
static int snd_value(int inst, int i, int k)
{
    const int lo = g_snd[inst][i].lo, hi = g_snd[inst][i].hi;
    return hi > lo ? lo + (k * (hi - lo) + 63) / 127 : lo;
}
static int snd_slot(int inst, int i, int v)
{
    const int lo = g_snd[inst][i].lo, hi = g_snd[inst][i].hi;
    return hi > lo ? ((v - lo) * 127 + (hi - lo) / 2) / (hi - lo) : 0;
}
/* the slots show the chosen instrument's controls (as set, else their default, else the middle) */
static void snd_load(Inst *s, int inst)
{
    inst %= NINST;
    for (int i = 0; i < NSND; i++) {
        if (i >= g_snd_n[inst]) {
            par_set(s, P_SND0 + i, 0);
            continue;
        }
        const int set = __atomic_load_n(&s->snd[inst][i], __ATOMIC_RELAXED);
        const int v = set != 0xFF ? set : g_snd[inst][i].def >= 0 ? g_snd[inst][i].def
                                                                  : (g_snd[inst][i].lo + g_snd[inst][i].hi + 1) / 2;
        par_set(s, P_SND0 + i, snd_slot(inst, i, v));
    }
}
/* 0.6.2: the grid's 32 switches show one drum lane's locks (On: always played; Out: never) */
static void grid_load(Inst *s, int lane)
{
    lane %= GEN_NLANES;
    const int on = __atomic_load_n(&s->lock_on[lane], __ATOMIC_RELAXED), off = __atomic_load_n(&s->lock_off[lane], __ATOMIC_RELAXED);
    for (int i = 0; i < 16; i++) {
        par_set(s, P_GON0 + i, on >> i & 1);
        par_set(s, P_GOFF0 + i, off >> i & 1);
    }
}
static void genre_follow(Inst *s, int style)
{
    style = style < 0 ? 0 : style % GEN_NSTYLES;
    const int c = gen_style_cat(style) % GEN_NCATS;
    par_set(s, P_STYLE, style < OLD_NSTYLES ? style : OLD_NSTYLES - 1);   /* (0.10.0) */
    par_set(s, P_GENRE, c);
    for (int g = 0; g < GEN_NCATS; g++)
        par_set(s, P_GSTYLE0 + g, g == c && style < OLD_NSTYLES ? g_style_pos[style] + 1 : 0);
}
static int32_t st_get(const Inst *s, int i) { return __atomic_load_n(&s->st[i], __ATOMIC_RELAXED); }
static void st_set(Inst *s, int i, int32_t v) { __atomic_store_n(&s->st[i], v, __ATOMIC_RELAXED); }
static void st_inc(Inst *s, int i) { st_set(s, i, st_get(s, i) + 1); }
/* A sum and its count for a mean: both halved before the sum would overflow (0.4.1; it wrapped after ~25 min) */
static void st_mean_add(Inst *s, int sum, int count, int32_t v)
{
    if (v < 0)
        v = 0;
    if ((int64_t)st_get(s, sum) + v > INT32_MAX || st_get(s, count) == INT32_MAX) {
        st_set(s, sum, st_get(s, sum) / 2);
        st_set(s, count, st_get(s, count) / 2);
    }
    st_set(s, sum, st_get(s, sum) + v);
    st_inc(s, count);
}
static unsigned long count_get(const unsigned long *c) { return __atomic_load_n(c, __ATOMIC_RELAXED); }

static void copy_str(void *dst, const char *src)
{
    if (dst)
        snprintf((char *)dst, STR_MAX + 1, "%s", src);
}

/* 0.4.2: each channel's port for GEN-1 from Routing and the parts' channels; the port to give the bridge (-1: by
 * channel). The engine's owner only (the bridge's table is the one engine's). 0.8.0: Routing Per part, each part's
 * channel to that part's own port; the drums' other channels (the Simmons', the cowbell's pitched notes, the
 * ST-224's chops) to the drums' port with either, where no part plays on them (4 ports sent the cowbell's and the
 * chops' to All before). */
static const uint8_t TEST_PART[TP_PARTS] = { GP_DRUMS, GP_BASS, GP_CHORD, GP_LEAD };   /* (the test's A-D, Per part) */
static int part_port(int routing, int part) { return routing == ROUTE_PART ? OUT_PART0 + part : PART_PORT[part]; }

static int route_now(Inst *s)
{
    uint8_t map[16] = { 0 };
    const int r = par_get(s, P_ROUTING);
    if (r == ROUTE_ONE)
        return 0;
    const unsigned on = on_mask(s);
    for (int pass = 0; pass < 2; pass++)         /* (parts that play last, so they win a shared channel) */
        for (int p = 0; p < GEN_NPARTS; p++)
            if ((int)(on >> p & 1u) == pass)
                map[par_get(s, P_CH_DRUMS + p) & 15] = (uint8_t)part_port(r, p);
    if (on & 1u) {
        const int sc = par_get(s, P_SIM_CH);    /* (0.5.4: the Simmons on a channel of its own: 1-16, 0 the drums') */
        const int cb = g_lo[P_COWBCH] + par_get(s, P_COWBCH);   /* (0.7.4: the cowbell's, the same) */
        const int ch = g_lo[P_CHOPCH] + par_get(s, P_CHOPCH);   /* (the chops': 0-15, while Chops is on) */
        const int own[3] = { sc > 0 ? (sc - 1) & 15 : -1, cb > 0 ? (cb - 1) & 15 : -1,
                             g_lo[P_CHOPS] + par_get(s, P_CHOPS) ? ch & 15 : -1 };
        for (int k = 0; k < 3; k++)
            if (own[k] >= 0 && !map[own[k]])
                map[own[k]] = (uint8_t)part_port(r, GP_DRUMS);
    }
    memcpy(s->route, map, sizeof map);
    br_route(map);
    return -1;
}

/* 0.4.2: All Notes Off (CC 123) on each channel GEN-1's parts play on, after its own note-offs: so nothing is left
 * sounding if a note-off went missing on the way. Appended at frame 0 (a stop's events are all there). */
static int notes_off_cc(Inst *s, int n, int port)
{
    const unsigned on = on_mask(s);
    unsigned done = 0;
    for (int p = 0; p < GEN_NPARTS && n < MAX_EV; p++) {
        const int ch = par_get(s, P_CH_DRUMS + p) & 15;
        if (!(on >> p & 1u) || (done >> ch & 1u))
            continue;
        done |= 1u << ch;
        tp_ev *v = &s->ev[n++];
        v->frame = 0;
        v->part = 0xFF;
        v->port = (unsigned char)(port >= 0 ? port : s->route[ch]);
        v->st = (unsigned char)(0xB0 | ch);
        v->note = 123;
        v->vel = 0;
    }
    return n;
}

/* 0.4.5: a ledger of the notes that went out, port by port, so each note-on gets its note-off where it went: a
 * routing change or a stop ends whatever is left, whichever source or setting started it. */
static void ledger_note(Inst *s, const tp_ev *v)
{
    if (v->port >= OUT_PORTS)
        return;
    const int ch = v->st & 15, ty = v->st & 0xF0, k = v->note & 127;
    uint8_t *row = s->held[v->port][ch];
    if (ty == 0x90 && v->vel)
        row[k >> 3] |= (uint8_t)(1u << (k & 7));
    else if (ty == 0x80 || ty == 0x90)
        row[k >> 3] &= (uint8_t)~(1u << (k & 7));
    else if (ty == 0xB0 && (v->note == 123 || v->note == 120))
        memset(row, 0, 16);
}

/* A note-off for every note still sounding, at `frame`, appended; the ledger empties. */
static int ledger_off(Inst *s, int n, int frame)
{
    for (int p = 0; p < OUT_PORTS; p++)
        for (int ch = 0; ch < 16; ch++)
            for (int b = 0; b < 16; b++)
                for (int bit = 0; bit < 8 && s->held[p][ch][b]; bit++)
                    if (s->held[p][ch][b] >> bit & 1u) {
                        s->held[p][ch][b] &= (uint8_t)~(1u << bit);
                        if (n >= MAX_EV)
                            continue;
                        tp_ev *v = &s->ev[n++];
                        v->frame = frame;
                        v->part = 0xFF;
                        v->port = (unsigned char)p;
                        v->st = (unsigned char)(0x80 | ch);
                        v->note = (unsigned char)(b * 8 + bit);
                        v->vel = 0;
                    }
    return n;
}

/* Every held note off, now. For suspend and close (the host has stopped processing by then). */
static void all_off_now(Inst *s)
{
    int n = tp_all_off(&s->tp, 0, s->ev, MAX_EV);
    if (__atomic_load_n(&s->owner, __ATOMIC_ACQUIRE)) {
        unsigned long dropped = 0;
        const int port = par_get(s, P_ROUTING) != ROUTE_ONE ? -1 : 0;
        n += br_stop(s->clock_ns, s->sr, port, s->ev + n, MAX_EV - n, &dropped);
        if (s->src)
            n = notes_off_cc(s, n, port);
    }
    for (int i = 0; i < n; i++)
        ledger_note(s, &s->ev[i]);
    n = ledger_off(s, n, 0);            /* (0.4.5: anything else still sounding, on the port it went to) */
    s->last_n = n;
    out_flush_now(&s->out, s->ev, n);
    xp_reset(&s->xp);
    st_set(s, S_PLAYING, 0);
    sl_end(&s->slog);
}

/* ---- audio thread ---- */

/* 0.4.5: a host's number as an int32 for the report: NaN 0, the rest clamped (converting out-of-range is undefined) */
static int32_t to_i32(double v)
{
    return !(v > -2e9) ? (v == v ? -2000000000 : 0) : v >= 2e9 ? 2000000000 : (int32_t)v;
}

static int64_t ts_us(const struct timespec *t) { return (int64_t)t->tv_sec * 1000000 + t->tv_nsec / 1000; }

static void measure(Inst *s, const xp_time *t, int frames, int flags)
{
    st_inc(s, S_BLOCKS);
    if (st_get(s, S_FR_MIN) == 0 || frames < st_get(s, S_FR_MIN)) st_set(s, S_FR_MIN, frames);
    if (frames > st_get(s, S_FR_MAX)) st_set(s, S_FR_MAX, frames);
    st_set(s, S_SR, to_i32(s->sr));
    st_set(s, S_TEMPO100, to_i32(t->tempo * 100.0 + 0.5));
    if (flags & XP_START) {
        st_inc(s, S_STARTS);
        st_set(s, S_PLAYING, 1);
        static const int reset[] = { S_PPQ_N, S_PPQ_MIN, S_PPQ_MAX, S_CB_N, S_CB_SUM, S_CB_MAX, S_CPU_N, S_CPU_SUM, S_CPU_MAX };
        for (unsigned i = 0; i < sizeof reset / sizeof *reset; i++)
            st_set(s, reset[i], 0);
    }
    if (flags & XP_STOP) { st_inc(s, S_STOPS); st_set(s, S_PLAYING, 0); }
    if (flags & XP_WRAP) st_inc(s, S_WRAPS);
    if ((flags & XP_CUT) && !(flags & XP_STOP)) st_inc(s, S_CUTS);

    const int playing = t->playing && t->ppq_ok && t->tempo_ok && t->tempo > 0.0;
    /* the host's position against the last block's position plus its length, in straight play */
    if (playing && s->last_ok && !(flags & (XP_START | XP_CUT | XP_WRAP)) && t->tempo == s->last_tempo) {
        double dev = t->ppq - (s->last_ppq + s->last_blk);
        if (dev > -0.5 && dev < 0.5) {
            int32_t d = (int32_t)(dev * 1e6);
            if (st_get(s, S_PPQ_N) == 0 || d < st_get(s, S_PPQ_MIN)) st_set(s, S_PPQ_MIN, d);
            if (st_get(s, S_PPQ_N) == 0 || d > st_get(s, S_PPQ_MAX)) st_set(s, S_PPQ_MAX, d);
            st_inc(s, S_PPQ_N);
        }
    }
    /* 0.10.7: and how far it lies past the last block's end, jumps and all (the stutter log: did the song go on?) */
    const double jump = playing && s->last_ok && !(flags & (XP_START | XP_WRAP))
        ? (t->ppq - (s->last_ppq + s->last_blk)) / s->last_tempo * 60e6 : 0.0;
    if (playing)
        st_set(s, S_POS, to_i32(t->ppq * 100.0));
    /* the callback's timing: the time since the last call against the last block's length */
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
        sl_block(&s->slog, (double)(ts_us(&now) - s->load_us), frames, s->sr, (flags & XP_START) != 0, (flags & XP_STOP) != 0,
                 st_get(s, S_POS), jump);
        if (playing && s->ts_ok && s->last_ok && !(flags & XP_START)) {
            double dt = (double)(now.tv_sec - s->last_ts.tv_sec) * 1e6 + (double)(now.tv_nsec - s->last_ts.tv_nsec) / 1e3;
            double want = s->last_blk / s->last_tempo * 60.0 * 1e6;
            double dev = dt - want;
            double ad = dev < 0 ? -dev : dev;
            const int32_t a = to_i32(ad > 1e9 ? 1e9 : ad);   /* (0.4.5: NaN from an odd tempo: 0) */
            st_mean_add(s, S_CB_SUM, S_CB_N, a);
            if (a > st_get(s, S_CB_MAX)) st_set(s, S_CB_MAX, a);
        }
        s->last_ts = now;
        s->ts_ok = 1;
    }
    s->last_ok = playing;
    if (playing) {
        s->last_ppq = t->ppq;
        s->last_tempo = t->tempo;
        s->last_blk = (double)frames * t->tempo / (60.0 * s->sr);
    }
}

/* 0.4.1: the Tanzbaer's sound (tz_cc / tz_val, on the drums' channel) into the block at `frame`, after event
 * `from` and before the block's own events at that frame, keeping the events in order. */
static int tz_emit(Inst *s, int n, int frame, int from)
{
    if (s->tz_n <= 0)
        return n;
    if (n + s->tz_n > MAX_EV) {
        __atomic_store_n(&s->out.dropped, count_get(&s->out.dropped) + (unsigned long)s->tz_n, __ATOMIC_RELAXED);
        return n;
    }
    int at = from < n ? from : n;
    while (at < n && s->ev[at].frame < frame)
        at++;
    memmove(&s->ev[at + s->tz_n], &s->ev[at], (size_t)(n - at) * sizeof *s->ev);
    for (int i = 0; i < s->tz_n; i++) {
        tp_ev *v = &s->ev[at + i];
        v->frame = frame;
        v->part = 0xFF;
        v->port = par_get(s, P_ROUTING) != ROUTE_ONE ? s->route[s->tz_ch & 15] : 0;
        v->st = (unsigned char)(0xB0 | (s->tz_ch & 15));
        v->note = s->tz_cc[i];
        v->vel = s->tz_val[i];
    }
    st_inc(s, S_TZ_SENT);
    s->tz_pend = 0;
    return n + s->tz_n;
}

/* 0.10.4: with the plugin's track armed the MPC can play the plugin's own output back into it (Open MPC's timing notes,
 * a Force on 3.9.1), where its bass and drum notes would press the pads. The block's note-ons are kept as sent; the same
 * bytes coming in within half a second (and the output delay) are that note, not a pad. Audio thread. */
static void echo_note(Inst *s, int n)
{
    for (int i = 0; i < n; i++) {
        const tp_ev *v = &s->ev[i];
        if ((v->st & 0xF0) != 0x90 || !v->vel)
            continue;
        const int c = v->st & 15, k = v->note & 127;
        s->sent[c][k].at[1] = s->sent[c][k].at[0];
        s->sent[c][k].vel[1] = s->sent[c][k].vel[0];
        s->sent[c][k].at[0] = s->samples;
        s->sent[c][k].vel[0] = v->vel & 127;
    }
}
static int is_echo(Inst *s, int ch, int note, int vel, int on)
{
    uint8_t *held = &s->echo[ch][note >> 3];
    const uint8_t bit = (uint8_t)(1u << (note & 7));
    if (!on) {                                   /* (its note-off goes the same way) */
        const int was = *held & bit;
        *held &= (uint8_t)~bit;
        return was != 0;
    }
    for (int i = 0; i < 2; i++)
        if (s->sent[ch][note].vel[i] == vel &&
            (double)(s->samples - s->sent[ch][note].at[i]) < s->sr * (0.5 + 0.001 * par_get(s, P_DELAY))) {
            *held |= bit;
            return 1;
        }
    *held &= (uint8_t)~bit;                      /* (a pad on the same note, meanwhile) */
    return 0;
}

/* 0.5.8: the instruments' controls that changed (or all that were set, after Start, GEN-1 on, a restore, Panic), as
 * the app's Control page sends them: on the channel of the part that plays the instrument (else its own), at the
 * block's start after anything already there. At most 48 a block; the rest go in the next. Audio thread.
 * (0.6.5: gathered first and put in with one move: one move per control cost up to 48 moves of the whole block.) */
#define SND_BLOCK 48
static int snd_emit(Inst *s, int n)
{
    if (__atomic_exchange_n(&s->snd_all, 0, __ATOMIC_ACQ_REL))
        for (int inst = 0; inst < NINST; inst++) {
            uint32_t m = 0;
            for (int c = 0; c < g_snd_n[inst]; c++)
                if (__atomic_load_n(&s->snd[inst][c], __ATOMIC_RELAXED) != 0xFF)
                    m |= 1u << c;
            if (m)
                __atomic_fetch_or(&s->snd_dirty[inst], m, __ATOMIC_RELAXED);
        }
    tp_ev add[SND_BLOCK];
    int k = 0;
    const int room = MAX_EV - n < SND_BLOCK ? MAX_EV - n : SND_BLOCK;
    for (int inst = 0; inst < NINST; inst++) {
        if (!__atomic_load_n(&s->snd_dirty[inst], __ATOMIC_RELAXED))
            continue;
        if (k >= room)
            break;                               /* (the rest stay marked: next block) */
        uint32_t m = __atomic_exchange_n(&s->snd_dirty[inst], 0, __ATOMIC_ACQUIRE);
        int ch = INST[inst].chan - 1;
        for (int p = GEN_NPARTS - 1; p >= 0; p--)   /* (the first part that plays it) */
            if (par_get(s, P_INST0 + p) % NINST == inst)
                ch = par_get(s, P_CH_DRUMS + p) & 15;
        for (int c = 0; c < g_snd_n[inst] && m; c++) {
            if (!(m >> c & 1u))
                continue;
            if (k >= room) {
                __atomic_fetch_or(&s->snd_dirty[inst], m, __ATOMIC_RELAXED);   /* (next block) */
                break;
            }
            m &= ~(1u << c);
            const int v = __atomic_load_n(&s->snd[inst][c], __ATOMIC_RELAXED);
            if (v == 0xFF || (g_snd[inst][c].kind != PK_CC && g_snd[inst][c].kind != PK_PC))
                continue;
            tp_ev *e = &add[k++];
            e->frame = 0;
            e->part = 0xFF;
            e->port = par_get(s, P_ROUTING) != ROUTE_ONE ? s->route[ch] : 0;
            e->st = (unsigned char)((g_snd[inst][c].kind == PK_PC ? 0xC0 : 0xB0) | ch);
            e->note = g_snd[inst][c].kind == PK_PC ? (unsigned char)(v & 127) : g_snd[inst][c].num;
            e->vel = g_snd[inst][c].kind == PK_PC ? 0 : (unsigned char)(v & 127);
            st_inc(s, S_SND_SENT);
        }
    }
    if (!k)
        return n;
    int at = 0;
    while (at < n && s->ev[at].frame <= 0)
        at++;
    memmove(&s->ev[at + k], &s->ev[at], (size_t)(n - at) * sizeof *s->ev);
    memcpy(&s->ev[at], add, (size_t)k * sizeof *add);
    return n + k;
}

/* The engine's settings from a whole set of values (a restored state, or the defaults for a copy that has just
 * taken the engine), leaving out what the plugin's own parameters set and what is never saved. Audio thread. */
static void engine_from(Inst *s, const int *vals, const char *has, int slot, int64_t now_ns)
{
    /* vals: a whole set of settings (`has` NULL: a restored state or a takeover's defaults), or an app preset's
     * (`has` marks which, `slot` 1). A setting a plugin parameter drives goes in with the rest when it agrees with
     * that parameter (a preset sets the parameter first), so an exact Seed (past 9999) or parts no Band matches
     * survive a project's reload; otherwise the parameter sends it again just after. */
    static int ids[F_COUNT];
    static int v[F_COUNT];
    int m = 0;
    if (!slot) {                                 /* (a preset leaves the rest of the page as it was sent) */
        for (int i = 0; i < NPAR; i++)
            s->applied[i] = -1;
        s->mute_sent = s->solo_sent = -1;        /* (0.5.6: the pads' mutes go in again) */
    }
    memset(s->wait_has, 0, sizeof s->wait_has);
    unsigned on = 0, on_has = 0;
    for (int id = 0; id < F_COUNT; id++) {
        if ((has && !has[id]) || not_saved(id))
            continue;
        int part = -1;
        for (int p = 0; p < GEN_NPARTS; p++)
            if (id == F_PART(p, PF_ON))
                part = p;
        if (part >= 0) {                         /* (the parts' On: together, below) */
            on_has |= 1u << part;
            if (vals[id] == 1)
                on |= 1u << part;
            continue;
        }
        if (g_by_par[id]) {
            int par, k;
            if (!par_for(id, vals[id], &par, &k))
                continue;
            if (slot)
                par_set(s, par, k);
            if (par_get(s, par) != k)
                continue;                        /* (the parameter sends its own, just after) */
            s->applied[par] = k;
        }
        int val = vals[id];
        if (id >= F_LOCK_ON0 && id <= F_LOCK_LAST)  /* (0.6.2: this copy's locks, which the state or preset gave) */
            val = id < F_LOCK_OFF0 ? __atomic_load_n(&s->lock_on[id - F_LOCK_ON0], __ATOMIC_RELAXED)
                                   : __atomic_load_n(&s->lock_off[id - F_LOCK_OFF0], __ATOMIC_RELAXED);
        ids[m] = id;
        v[m++] = val;
        s->wait_has[id] = 1;
    }
    if (on_has) {
        /* (0.5.5: the parts' own parameters. A preset sets them (parts it doesn't hold stay as they are, the same
         * sum set_program makes); for a restore they already hold the state's parts (set_chunk), and a part whose
         * parameter differs sends its own just after, like the other parameters. Band shows the nearest.) */
        if (slot)
            set_on_mask(s, (on & on_has) | (on_mask(s) & ~on_has));
        const unsigned mask = on_mask(s);
        par_set(s, P_BAND, best_band(mask));
        s->applied[P_BAND] = par_get(s, P_BAND);
        for (int p = 0; p < GEN_NPARTS; p++)
            if ((on_has >> p & 1u) && (on >> p & 1u) == (mask >> p & 1u)) {
                ids[m] = F_PART(p, PF_ON);
                v[m++] = (int)(on >> p & 1u);
                s->wait_has[F_PART(p, PF_ON)] = 1;
                s->applied[P_ON0 + p] = (int)(on >> p & 1u);
            }
    }
    br_set_many(ids, v, m, now_ns);              /* while playing: at the next bar line, as the app's slots */
    for (int i = 0; i < m; i++)
        s->wait_vals[ids[i]] = v[i];
    s->waiting = 1;
    if (!slot) {
        s->tz_force = 1;                         /* (a preset's new style sends its sound at its bar line) */
        __atomic_store_n(&s->snd_all, 1, __ATOMIC_RELAXED);   /* (0.5.8: and the instruments' controls) */
    }
}

static void process_replacing(AEffect *e, float **in, float **out, int32_t frames)
{
    (void)in;
    Inst *s = self(e);
    if (!s || frames <= 0)
        return;

    VstTimeInfo *ti = (VstTimeInfo *)s->master(e, audioMasterGetTime, 0,
                                                kVstPpqPosValid | kVstTempoValid | kVstCyclePosValid, NULL, 0.0f);
    xp_time t = { 0, 0, 0, 0, 0.0, 0.0, 0.0, 0.0 };
    if (ti) {
        t.playing = (ti->flags & kVstTransportPlaying) != 0;
        t.ppq_ok = (ti->flags & kVstPpqPosValid) != 0;
        t.tempo_ok = (ti->flags & kVstTempoValid) != 0;
        t.cycle_ok = (ti->flags & kVstTransportCycleActive) && (ti->flags & kVstCyclePosValid);
        t.ppq = ti->ppqPos;
        t.tempo = ti->tempo;
        t.cycle_start = ti->cycleStartPos;
        t.cycle_end = ti->cycleEndPos;
    }

    xp_span sp[2];
    int flags;
    int nsp = xp_block(&s->xp, &t, frames, s->sr, sp, &flags);
    measure(s, &t, frames, flags);

    unsigned long dropped = 0;
    const double ppf = t.tempo > 0.0 ? t.tempo / (60.0 * s->sr) : 1.0;
    const int64_t block_ns = s->clock_ns;
    const int want = par_get(s, P_SOURCE) == 1;
    if (want && !__atomic_load_n(&s->owner, __ATOMIC_ACQUIRE) && br_claim(s)) {
        /* 0.4.1: the engine was free (its copy closed, e.g. the last project's after this one opened): ours now */
        __atomic_store_n(&s->owner, 1, __ATOMIC_RELEASE);
        __atomic_store_n(&s->fresh, 1, __ATOMIC_RELEASE);
        st_inc(s, S_TAKEOVER);
    }
    const int src = want && __atomic_load_n(&s->owner, __ATOMIC_ACQUIRE);   /* (a second copy stays silent) */
    const int bport = (src || s->src) ? route_now(s) : 0;
    const int pz = par_get(s, P_PANIC);
    const int pad_pz = __atomic_exchange_n(&s->pad_panic, 0, __ATOMIC_RELAXED);
    const int panic = (pz && !s->panic_was) | pad_pz | __atomic_exchange_n(&s->touch_panic, 0, __ATOMIC_RELAXED);
    s->panic_was = pz;
    if (panic) {            /* (0.5.3: Panic lets go of the pads too, should the host lose a note-off) */
        /* (0.6.7: but a held Panic pad keeps PANIC lit until it is let go) */
        __atomic_fetch_and(&s->pad_held, pad_pz ? 1 << PAD_PANIC : 0, __ATOMIC_RELAXED);
        __atomic_store_n(&s->mom_latch, 0, __ATOMIC_RELAXED);   /* (0.6.8: and a tapped HOLD FILL or DROP) */
        __atomic_store_n(&s->pad_mute, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&s->pad_solo, 0, __ATOMIC_RELAXED);
    }
    int n = 0;
    /* 0.4.5: Routing, or a channel's port, changed: what sounds ends where it went (its note-offs would follow
     * the new routing, and a track listening to the old port would hold the note for good) */
    uint32_t key = (uint32_t)par_get(s, P_ROUTING);
    for (int c = 0; c < 16 && key; c++)
        key = key * 31u + s->route[c] + 1u;     /* (a hash is enough: a false change only ends notes early) */
    if (!s->route_ok || key != s->route_key) {
        if (s->route_ok)
            n = ledger_off(s, n, 0);
        s->route_key = key;
        s->route_ok = 1;
    }
    if (src != s->src) {
        /* the source switched: the old one's notes end, the new one starts where the song is */
        if (s->src)
            n += br_stop(block_ns, s->sr, bport, s->ev + n, MAX_EV - n, &dropped);
        else
            n += tp_all_off(&s->tp, 0, s->ev + n, MAX_EV - n);
        tp_reset(&s->tp);
        s->src = src;
        s->tz_force = 1;                        /* (GEN-1 starts: the Tanzbaer's sound, as when the app's output opens) */
        __atomic_store_n(&s->snd_all, 1, __ATOMIC_RELAXED);
    }
    int blip[8], nblip = 0;
    if (src) {
        /* GEN-1 (10.4): a restored state first (0.4.0), then the plugin's own parameters where they changed,
         * then the spans through eng_render */
        const int fresh = __atomic_exchange_n(&s->fresh, 0, __ATOMIC_ACQ_REL);
        int ready = 1;
        if (__atomic_compare_exchange_n(&s->pend_flag, &ready, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            engine_from(s, s->pend_vals, NULL, 0, block_ns);
            st_inc(s, S_CH_APPLIED);
            __atomic_store_n(&s->pend_flag, 0, __ATOMIC_RELEASE);
        } else if (fresh) {
            engine_from(s, g_def, NULL, 0, block_ns);    /* (0.4.1: nothing left over from the copy that had it before) */
        }
        int pr = __atomic_load_n(&s->prog_req, __ATOMIC_ACQUIRE);
        if (pr <= 0 || !__atomic_compare_exchange_n(&s->prog_req, &pr, 0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            pr = 0;                              /* (none, or the page is still being set: next block) */
        if (pr >= NPROG && pr < prog_count(s)) { /* 0.5.0: an app preset (its table is read-only by now) */
            static int sv[F_COUNT];
            static char sh[F_COUNT];
            const ps_slot *ps = &s->presets->slot[pr - NPROG];
            memset(sh, 0, sizeof sh);
            for (int k = 0; k < ps->n; k++)
                if (ps->id[k] >= 0 && ps->id[k] < F_COUNT) {
                    sv[ps->id[k]] = ps->val[k];
                    sh[ps->id[k]] = 1;
                }
            engine_from(s, sv, sh, 1, block_ns);
            st_inc(s, S_SLOT);
        }
        /* the page's changes; not in a block where a preset was picked meanwhile (0.5.1: the host's thread sets the
         * preset's page at once, and the preset itself comes in with the next block, at its bar line) */
        if (!__atomic_load_n(&s->prog_req, __ATOMIC_ACQUIRE)) {
            if (par_get(s, P_STYLES) != s->applied[P_STYLES]) br_set(F_STYLE, s->applied[P_STYLES] = par_get(s, P_STYLES), block_ns);
            if (par_get(s, P_KEY) != s->applied[P_KEY]) br_set(F_ROOT, s->applied[P_KEY] = par_get(s, P_KEY), block_ns);
            if (par_get(s, P_SCALE) != s->applied[P_SCALE]) br_set(F_MINOR, (s->applied[P_SCALE] = par_get(s, P_SCALE)) == 0, block_ns);
            if (par_get(s, P_SEED) != s->applied[P_SEED]) br_set(F_SEED, s->applied[P_SEED] = par_get(s, P_SEED), block_ns);
            /* 0.5.6: the pads' presses: a new seed (0..999, as the app's button), the style one up or down */
            if (__atomic_exchange_n(&s->pad_seed, 0, __ATOMIC_RELAXED)) {
                s->rng ^= s->rng << 13;
                s->rng ^= s->rng >> 17;
                s->rng ^= s->rng << 5;
                par_set(s, P_SEED, (int)(s->rng % 1000u));
                br_set(F_SEED, s->applied[P_SEED] = par_get(s, P_SEED), block_ns);
            }
            const int steps = __atomic_exchange_n(&s->pad_style, 0, __ATOMIC_RELAXED) % GEN_NSTYLES;
            if (steps) {
                par_set(s, P_STYLES, (par_get(s, P_STYLES) + steps + GEN_NSTYLES) % GEN_NSTYLES);
                br_set(F_STYLE, s->applied[P_STYLES] = par_get(s, P_STYLES), block_ns);
            }
            const int mu = __atomic_load_n(&s->pad_mute, __ATOMIC_RELAXED) & 0x7F,
                      so = __atomic_load_n(&s->pad_solo, __ATOMIC_RELAXED) & 0x7F;
            if (mu != s->mute_sent)
                br_set(F_PART_MUTE, s->mute_sent = mu, block_ns);
            if (so != s->solo_sent)
                br_set(F_PART_SOLO, s->solo_sent = so, block_ns);
            /* 0.5.7: the genre pickers follow Style however it moved (pads, programs, presets, a restore) */
            if (par_get(s, P_STYLES) != __atomic_load_n(&s->genre_style, __ATOMIC_RELAXED)) {
                genre_follow(s, par_get(s, P_STYLES));
                __atomic_store_n(&s->genre_style, par_get(s, P_STYLES), __ATOMIC_RELAXED);
            }
            const int ld = __atomic_exchange_n(&s->lock_dirty, 0, __ATOMIC_ACQ_REL);
            for (int l = 0; l < GEN_NLANES && ld; l++)   /* (0.6.2: the grid's locks, at once as the app's grid) */
                if (ld >> l & 1) {
                    br_set(F_LOCK_ON0 + l, __atomic_load_n(&s->lock_on[l], __ATOMIC_RELAXED), block_ns);
                    br_set(F_LOCK_OFF0 + l, __atomic_load_n(&s->lock_off[l], __ATOMIC_RELAXED), block_ns);
                }
            for (int p = 0; p < GEN_NPARTS; p++) {   /* (0.5.7: each part's instrument: its profile) */
                const int k = par_get(s, P_INST0 + p) % NINST;
                if (k != s->applied[P_INST0 + p])
                    br_set(F_PART(p, PF_DEV), INST[s->applied[P_INST0 + p] = k].dev, block_ns);
            }
            int parts_moved = 0;                    /* (0.5.5: the parts' own switches; Band sets them, set_parameter) */
            for (int p = 0; p < GEN_NPARTS; p++) {
                const int k = par_get(s, P_ON0 + p) ? 1 : 0;
                if (k != s->applied[P_ON0 + p]) {
                    s->applied[P_ON0 + p] = k;
                    br_set(F_PART(p, PF_ON), k, block_ns);
                    parts_moved = 1;
                }
            }
            if (par_get(s, P_BELL) != s->applied[P_BELL]) {   /* (0.7.3: Bell line: the Tanzbaer's sound again, with it) */
                s->applied[P_BELL] = par_get(s, P_BELL);
                s->tz_force = 1;
            }
            if (parts_moved)                        /* (Band shows the nearest) */
                par_set(s, P_BAND, best_band(on_mask(s)));
            for (int i = 0; i < NEMAP; i++) {
                int k = par_get(s, EMAP[i].par);
                if (EMAP[i].par == P_HOLD)          /* (0.5.3: or its pad held; 0.6.8: or tapped on) */
                    k |= (__atomic_load_n(&s->pad_held, __ATOMIC_RELAXED) | __atomic_load_n(&s->mom_latch, __ATOMIC_RELAXED)) & 1;
                else if (EMAP[i].par == P_DROP)
                    k |= (__atomic_load_n(&s->pad_held, __ATOMIC_RELAXED) | __atomic_load_n(&s->mom_latch, __ATOMIC_RELAXED)) >> 1 & 1;
                else if (EMAP[i].par == P_MUTATE && (__atomic_load_n(&s->pad_held, __ATOMIC_RELAXED) >> PAD_MUTATE & 1))
                    k = g_steps[P_MUTATE] - 1;      /* (0.5.6: Mutate's pad: the most, while held) */
                if (k != s->applied[EMAP[i].par]) {
                    s->applied[EMAP[i].par] = k;
                    br_set(EMAP[i].id, g_lo[EMAP[i].par] + k, block_ns);
                    if ((EMAP[i].par >= P_TZOFS0 && EMAP[i].par <= P_TZOFS_LAST) || EMAP[i].par == P_COWBCH)
                        s->tz_force = 1;            /* (0.5.8: an offset: the Tanzbaer's sound again; 0.7.4: the
                                                       cowbell's channel decides its line, F_BELL, there too) */
                }
            }
        }
        if (t.tempo_ok && t.tempo > 0.0) {
            int bpm = t.tempo < 1000.0 ? (int)(t.tempo + 0.5) : 1000;
            br_set(F_TEMPO, bpm < 40 ? 40 : bpm > 240 ? 240 : bpm, block_ns);
        }
        if (panic) {                            /* 0.4.2: the app's panic; the Tanzbaer's sound again after it */
            n += br_panic(block_ns, s->sr, bport, s->ev + n, MAX_EV - n, &dropped);
            s->tz_force = 1;
            __atomic_store_n(&s->snd_all, 1, __ATOMIC_RELAXED);   /* (0.5.8: Panic resets the controllers) */
            st_inc(s, S_PANIC);
        }
        /* 0.4.1: the Tanzbaer's sound, as the app sends it: on Start, when GEN-1 starts, after a restore, and when
         * the style, key, scale or drums change (worked out before the block, so the cowbell's line follows) */
        int sig[7];
        br_tanz_sig(sig);
        const int tz_now = s->tz_force || (flags & XP_START) || memcmp(sig, s->tz_sig, sizeof sig);
        if (tz_now) {
            s->tz_n = br_tanz(bell_mode(s), s->tz_cc, s->tz_val, &s->tz_ch, block_ns);
            memcpy(s->tz_sig, sig, sizeof sig);
            s->tz_force = 0;
            s->tz_pend = 0;
        }
        const int before = n;
        n += br_block(sp, nsp, flags, t.tempo_ok ? t.tempo : 0.0, s->sr, block_ns, bport, s->ev + n, MAX_EV - n, &dropped);
        if (flags & XP_STOP)
            n = notes_off_cc(s, n, bport);      /* (0.4.2: after the stop's own note-offs) */
        if (flags & XP_START)
            __atomic_store_n(&s->snd_all, 1, __ATOMIC_RELAXED);
        n = snd_emit(s, n);                     /* (0.5.8: the instruments' controls) */
        if (tz_now) {
            n = tz_emit(s, n, 0, before);   /* (at the block's start: after the last source's note-offs, before the notes) */
        } else {
            br_tanz_sig(sig);
            if (memcmp(sig, s->tz_sig, sizeof sig)) {
                /* The engine made a waiting change (Changes = Next bar / 4 bars, or a restore while playing): it
                 * does so in the last beat before the bar line it plays from. Its sound goes 10 ms before that
                 * line, as the app sends it. */
                s->tz_n = br_tanz(bell_mode(s), s->tz_cc, s->tz_val, &s->tz_ch, block_ns);
                memcpy(s->tz_sig, sig, sizeof sig);
                uint32_t bar;
                int step;
                br_where(&bar, &step);
                if (nsp && step >= 12) {
                    s->tz_q = (double)(bar + 1u) * 4.0 - 0.010 * (t.tempo > 0.0 ? t.tempo : 120.0) / 60.0;
                    s->tz_pend = 1;
                } else {
                    n = tz_emit(s, n, 0, 0);
                }
            }
        }
        if (s->tz_pend) {
            if (!nsp || (flags & XP_CUT)) {
                n = tz_emit(s, n, 0, 0);                              /* (stopped or moved: now) */
            } else {
                for (int i = 0; i < nsp && s->tz_pend; i++)
                    if (s->tz_q < sp[i].b) {
                        const double q = s->tz_q > sp[i].a ? s->tz_q : sp[i].a;
                        const double f = (sp[i].at + (q - sp[i].a)) / ppf;
                        st_inc(s, S_TZ_AHEAD);
                        n = tz_emit(s, n, !(f > 0.0) ? 0 : f >= (double)frames ? frames - 1 : (int)f, 0);
                    }
                if (s->tz_pend && (flags & XP_WRAP)) {             /* (the loop went back before the line) */
                    const double f = sp[1].at / ppf;
                    n = tz_emit(s, n, !(f > 0.0) ? 0 : f >= (double)frames ? frames - 1 : (int)f, 0);
                }
            }
        }
        /* the engine's settings as they are now, for the saved state (read on the host's thread); a restored set
         * still waiting for its bar line counts as there (0.4.3: a save in that bar kept the settings before it) */
        if (s->waiting && !br_many_waiting())
            s->waiting = 0;
        for (int id = 0; id < F_COUNT; id++)
            __atomic_store_n(&s->snap[id], s->waiting && s->wait_has[id] ? s->wait_vals[id] : br_get(id),
                             __ATOMIC_RELAXED);
        __atomic_store_n(&s->snap_ok, 1, __ATOMIC_RELEASE);
        /* the blip on every beat */
        for (int i = 0; i < nsp; i++) {
            if (!(sp[i].a > -1e9 && sp[i].a < 1e9))
                continue;                   /* (0.4.5: no position a host could mean) */
            double q0 = (double)(int64_t)sp[i].a;
            if (q0 < sp[i].a - 1e-9)
                q0 += 1.0;
            for (double q = q0; q < sp[i].b && nblip < 8; q += 1.0) {
                double f = (sp[i].at + (q - sp[i].a)) / ppf;
                blip[nblip++] = !(f > 0.0) ? 0 : f >= (double)frames ? frames - 1 : (int)f;
            }
        }
    } else if (!want) {
        tp_cfg c;
        for (int p = 0; p < TP_PARTS; p++)
            c.chan[p] = par_get(s, P_CH_A + p);
        c.four_ports = par_get(s, P_ROUTING) != ROUTE_ONE;
        for (int p = 0; p < TP_PARTS; p++)      /* (0.8.0: Per part: A, B, C, D to the drums', bass', chords', lead's) */
            c.port[p] = par_get(s, P_ROUTING) == ROUTE_PART ? (unsigned char)(OUT_PART0 + TEST_PART[p]) : 0;
        c.only = par_get(s, P_PARTS);
        c.sixteenths = par_get(s, P_PATTERN);
        if (panic) {                            /* 0.4.2: held notes off, then all notes / all sound off per part */
            n += tp_all_off(&s->tp, 0, s->ev + n, MAX_EV - n);
            for (int p = 0; p < TP_PARTS && n + 2 <= MAX_EV; p++)
                for (int k = 0; k < 2; k++) {
                    tp_ev *v = &s->ev[n++];
                    v->frame = 0;
                    v->part = 0xFF;
                    v->port = (unsigned char)(!c.four_ports ? 0 : c.port[p] ? c.port[p] : 1 + p);
                    v->st = (unsigned char)(0xB0 | (c.chan[p] & 15));
                    v->note = k ? 120 : 123;
                    v->vel = 0;
                }
            st_inc(s, S_PANIC);
        }
        int m = (nsp || (flags & XP_CUT))
            ? tp_block(&s->tp, &c, sp, nsp, flags, ppf, frames, s->ev + n, MAX_EV - n, &dropped) : 0;
        for (int i = n; i < n + m; i++)
            if (s->ev[i].part == 0 && s->ev[i].note == 36 && (s->ev[i].st & 0xF0) == 0x90 && nblip < 8)
                blip[nblip++] = s->ev[i].frame;
        n += m;
    }
    if (dropped)
        __atomic_store_n(&s->out.dropped, count_get(&s->out.dropped) + dropped, __ATOMIC_RELAXED);
    if (n > st_get(s, S_EV_MAX))
        st_set(s, S_EV_MAX, n);
    /* 0.4.5: in time order, inside the block. The engine times a stop's or a panic's note-offs from its own last
     * time, which can fall after this block's start (or past its end, after an odd rate): those go to the end, and
     * the rest keep their order (the output's delay line sends strictly in order). Nearly sorted: cheap. */
    for (int i = 0; i < n; i++)
        if (s->ev[i].frame >= frames)
            s->ev[i].frame = frames - 1;
    for (int i = 1; i < n; i++)
        if (s->ev[i].frame < s->ev[i - 1].frame) {
            const tp_ev v = s->ev[i];
            int j = i;
            while (j > 0 && s->ev[j - 1].frame > v.frame) {
                s->ev[j] = s->ev[j - 1];
                j--;
            }
            s->ev[j] = v;
        }
    for (int i = 0; i < n; i++)
        ledger_note(s, &s->ev[i]);
    if (flags & XP_STOP)                        /* (0.4.5: whatever the stop's own note-offs missed) */
        n = ledger_off(s, n, frames - 1);
    s->last_n = n;
    const int delay = (int)((double)par_get(s, P_DELAY) * s->sr / 1000.0 + 0.5);
    echo_note(s, n);
    out_block(&s->out, s->ev, n, frames, s->sr, par_get(s, P_TIMING), delay);

    /* The blip: a short 1.2 kHz tone at each kick of part A (each beat in the 16ths pattern), at the event's
     * frame and without the output delay, so it marks where the note was meant to be. */
    static const float LEVEL[3] = { 0.0f, 0.08f, 0.25f };
    const float level = LEVEL[par_get(s, P_BLIP) % 3];
    const float dphase = (float)(2.0 * 3.14159265358979 * 1200.0 / s->sr);
    const float decay = (float)(1.0 - 1.0 / (0.012 * s->sr));
    int next = 0;
    for (int f = 0; f < frames; f++) {
        for (; next < nblip && blip[next] <= f; next++) {
            s->env = 1.0f;
            s->phase = 0.0f;
        }
        float x = 0.0f;
        if (s->env > 0.0005f) {
            /* sin(x) by a quick parabola: a click tone, nothing that needs libm */
            float ph = s->phase;
            float y = ph < 3.14159265f ? ph * (3.14159265f - ph) : (ph - 3.14159265f) * (ph - 6.2831853f);
            x = level * s->env * y * 0.405f;
            s->env *= decay;
            s->phase += dphase;
            if (s->phase >= 6.2831853f)
                s->phase -= 6.2831853f;
        } else {
            s->env = 0.0f;
        }
        out[0][f] = x;
        out[1][f] = x;
    }
    s->samples += frames;
    s->clock_ns += (int64_t)((double)frames * 1e9 / s->sr);
    struct timespec done;
    if (s->ts_ok && st_get(s, S_PLAYING) && clock_gettime(CLOCK_MONOTONIC, &done) == 0) {
        int ons = 0;                            /* (0.10.7: the stutter log: the notes this block sent) */
        for (int i = 0; i < n; i++)
            ons += (s->ev[i].st & 0xF0) == 0x90 && s->ev[i].vel;
        sl_done(&s->slog, (double)(ts_us(&done) - s->load_us), ons, count_get(&s->out.failed) + count_get(&s->out.dropped));
        int32_t us = (int32_t)((done.tv_sec - s->last_ts.tv_sec) * 1000000L + (done.tv_nsec - s->last_ts.tv_nsec) / 1000L);
        st_mean_add(s, S_CPU_SUM, S_CPU_N, us);
        if (us > st_get(s, S_CPU_MAX)) st_set(s, S_CPU_MAX, us);
    }
}

static void process_acc(AEffect *e, float **in, float **out, int32_t frames)
{
    process_replacing(e, in, out, frames); /* the MPC never calls the accumulating path */
}

/* ---- worker thread: CV and the report ---- */

static void param_text_of(Inst *s, int i, int k, int of, char *dst);

static long ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static int64_t us_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return ts_us(&t);
}

static void sleep_ms(int ms)
{
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

static size_t read_text(const char *path, char *buf, size_t len)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(buf, len, "(cannot read %s)\n", path);
        return strlen(buf);
    }
    size_t n = fread(buf, 1, len - 1, f);
    fclose(f);
    buf[n] = 0;
    return n;
}

typedef struct {
    cv_port port;
    int looked;
    long rate, rate_min, rate_max;  /* bytes per second the MPC (and the ramp) sent to the port */
    unsigned long tx_prev;
    long tx_at;
    cv_writer w;
    long open_tried;
    int ramp_on, ramp_slot;
    double ramp_t;
    unsigned last_value;
    char ports[2048], cards[1024];
    int listed;                     /* 0.5.3: the ports and cards above were read (only while the MPC is stopped) */
    int in_play;                    /* 0.5.3: Watch saw the transport playing and has not read the counter since */
    unsigned long play_tx0;         /*        the counter read last before that play */
    long play_t0, play_t1;          /*        when the play was first and last seen */
    long play_bytes[4], play_ms[4]; /*        the last whole plays (newest first): bytes sent to the port, how long */
    long play_age[4];               /*        and how old the counter was at Play, ms */
    int plays;
    long tx_age;                    /*        how old play_tx0 was when the play began, ms */
    sl_view log;                    /* 0.10.7: the stutter log's lists */
} worker_t;

static const char *err_text(int e) { return e ? strerror(-e) : "none"; }

/* ---- the stutter log in the report (0.10.7) ---- */

/* " 128.40  5.2 ": seconds since the plugin loaded, the song's bar.beat in 4/4 ("-": stopped) */
static void log_when(FILE *f, uint32_t at, int32_t pos)
{
    char b[24] = "-";
    if (pos >= 0)
        snprintf(b, sizeof b, "%d.%d", (int)(pos / 400) + 1, (int)(pos / 100 % 4) + 1);
    fprintf(f, "%9.2f %7s  ", at / 1000.0, b);
}

static void log_name(FILE *f, int par, int aux)
{
    if (par == NPAR)
        fprintf(f, "Preset");
    else if (par >= P_SND0 && par <= P_SND_LAST && par - P_SND0 < g_snd_n[aux % NINST])
        fprintf(f, "%s (%s %s)", PAR_NAME[par], INST[aux % NINST].name, g_snd[aux % NINST][par - P_SND0].name);
    else if (par >= P_GON0 && par <= P_GOFF_LAST)
        fprintf(f, "Grid %s %s", gen_lane_name(aux), PAR_NAME[par]);
    else if (par >= 0 && par < NPAR)
        fprintf(f, "%s", PAR_NAME[par]);
}

static void log_value(Inst *s, FILE *f, int par, int aux, int k)
{
    char b[STR_MAX + 1] = "";
    if (par == NPAR)
        snprintf(b, sizeof b, "%s", prog_name(s, k));
    else if (par >= 0 && par < NPAR)
        param_text_of(s, par, k, aux, b);
    fprintf(f, "%s", b);
}

static void log_play(FILE *f, const int32_t *play, uint32_t now, int going)
{
    int32_t p[PL_COUNT];
    for (int i = 0; i < PL_COUNT; i++)
        p[i] = pl_get(play, i);
    const uint32_t end = p[PL_END] ? (uint32_t)p[PL_END] : going ? now : 0u;
    fprintf(f, "Play %d (", p[PL_NO]);
    if (end)
        fprintf(f, "%.1f s ", (end - (uint32_t)p[PL_AT]) / 1000.0);
    fprintf(f, "from %.2f, %d notes): ", (uint32_t)p[PL_AT] / 1000.0, p[PL_NOTES]);
    const double blk = p[PL_BLOCK] / 1000.0;
#define BAR(x) (int)(p[x] / 400) + 1, (int)(p[x] / 100 % 4) + 1
    switch (sl_verdict(p)) {
    case SV_FAST:
        fprintf(f, "faster than real time (a bounce): nothing to judge.\n");
        return;
    case SV_STALL:
        fprintf(f, "THE WHOLE MPC STALLED. Its sound stopped ");
        if (p[PL_LOST_N] == 1)
            fprintf(f, "once, for");
        else
            fprintf(f, "%d times, %.1f ms in all, the longest", p[PL_LOST_N], p[PL_LOST_US] / 1000.0);
        fprintf(f, " %.1f ms (at %.2f, bar %d.%d).\n", p[PL_LOST_MAX] / 1000.0, (uint32_t)p[PL_LOST_AT] / 1000.0,
                BAR(PL_LOST_POS));
        break;
    case SV_SKIP:
        fprintf(f, "ONLY GEN-1 DROPPED OUT. The song went on without it %d time%s, %.1f ms in all.\n", p[PL_SKIP_N],
                p[PL_SKIP_N] == 1 ? "" : "s", p[PL_SKIP_US] / 1000.0);
        break;
    case SV_LATE:
        fprintf(f, "ONLY GEN-1'S NOTES WERE LATE. The MPC's sound went on, but it ran GEN-1 late %d time%s.\n",
                p[PL_LATE_N], p[PL_LATE_N] == 1 ? "" : "s");
        break;
    default:
        fprintf(f, p[PL_LATE_N] ? "NO NOTE LATE. The MPC ran GEN-1 late, but no note fell in it.\n"
                                : "NOTHING LATE. The MPC ran GEN-1 on time and every note left on time.\n");
        fprintf(f, "    If you heard a stutter in this play, it came after GEN-1 had sent the notes: how the MPC took "
                   "them in, or the synth.\n");
        break;
    }
    if (p[PL_LATE_N])
        fprintf(f, "    Late, then caught up: %d time%s, %.1f ms at the most (at %.2f, bar %d.%d); %d notes in it.\n",
                p[PL_LATE_N], p[PL_LATE_N] == 1 ? "" : "s", p[PL_LATE_US] / 1000.0, (uint32_t)p[PL_LATE_AT] / 1000.0,
                BAR(PL_LATE_POS), p[PL_LATE_NOTES]);
    fprintf(f, "    Longest time between two blocks: %.1f ms (a block is %.1f; at %.2f, bar %d.%d).\n    GEN-1's own work: "
               "%.2f ms at the most (at %.2f, bar %d.%d)%s.\n", p[PL_GAP_US] / 1000.0, blk,
            (uint32_t)p[PL_GAP_AT] / 1000.0, BAR(PL_GAP_POS), p[PL_OWN_US] / 1000.0,
            (uint32_t)p[PL_OWN_AT] / 1000.0, BAR(PL_OWN_POS),
            p[PL_OWN_US] > p[PL_BLOCK] ? ", LONGER THAN A BLOCK: it can be the cause" :
            p[PL_OWN_US] > p[PL_BLOCK] / 2 ? ", more than half a block" : "");
#undef BAR
    if (p[PL_FAIL])
        fprintf(f, "    %d messages didn't get out (see \"MIDI out\").\n", p[PL_FAIL]);
}

static void write_log(Inst *s, FILE *f, const sl_view *v)
{
    const slog *l = &s->slog;
    const uint32_t now = (uint32_t)((us_now() - s->load_us) / 1000);
    fprintf(f, "STUTTER LOG (times: seconds since the plugin loaded, now %.2f; then the song's bar.beat in 4/4)\n\n",
            now / 1000.0);
    /* the plays, the last one first */
    int newest = 0, any = 0;
    for (int i = 0; i < SL_PLAYS; i++)
        if (pl_get(l->play[i], PL_NO) > newest)
            newest = pl_get(l->play[i], PL_NO);
    for (int no = newest; no > 0 && no > newest - SL_PLAYS; no--, any = 1)
        log_play(f, l->play[(no - 1) % SL_PLAYS], now, no == newest && st_get(s, S_PLAYING));
    if (!any)
        fprintf(f, "No play yet.\n");
    /* what came before the gaps */
    sv_near near[24];
    int gaps, refresh, writing;
    int nn = sl_near(v, near, 24, &gaps, &refresh, &writing);
    if (nn > 6)
        nn = 6;
    if (gaps) {
        fprintf(f, "\nIn the second before the %d gap%s below: ", gaps, gaps == 1 ? "" : "s");
        for (int i = 0; i < nn; i++) {
            fprintf(f, "%s", i ? ", " : "");
            log_name(f, near[i].par, near[i].aux);
            fprintf(f, " %d", near[i].n);
        }
        fprintf(f, "%s; page refresh %d; this report being written %d.\n", nn ? "" : "no control turned", refresh, writing);
    }
    if (v->wr_n)
        fprintf(f, "%sWriting this report took %d ms at the most (%d times).\n", gaps ? "" : "\n", v->wr_ms, v->wr_n);
    const uint32_t lost = __atomic_load_n(&l->lost, __ATOMIC_RELAXED);
    if (lost || v->chg_lost)
        fprintf(f, "Lines left out, too many at once: %u events, %u changes.\n", (unsigned)lost, (unsigned)v->chg_lost);

    /* the three lists as one, in time order, the newest last */
    fprintf(f, "\n  seconds     bar  what\n");
    uint32_t e = v->ev_n > SV_EVS ? v->ev_n - SV_EVS : 0, r = v->run_n > SV_RUNS ? v->run_n - SV_RUNS : 0,
             t = v->told_n > SV_TOLD ? v->told_n - SV_TOLD : 0;
    while (e != v->ev_n || r != v->run_n || t != v->told_n) {
        const uint32_t ea = e != v->ev_n ? v->ev[e % SV_EVS].at : UINT32_MAX,
                       ra = r != v->run_n ? v->run[r % SV_RUNS].at : UINT32_MAX,
                       ta = t != v->told_n ? v->told[t % SV_TOLD].at : UINT32_MAX;
        if (r != v->run_n && ra <= ea && ra <= ta) {
            const sv_run *x = &v->run[r++ % SV_RUNS];
            log_when(f, x->at, x->pos);
            log_name(f, x->par, x->aux);
            fprintf(f, ": ");
            log_value(s, f, x->par, x->aux, x->from);
            fprintf(f, " > ");
            log_value(s, f, x->par, x->aux, x->to);
            if (x->n > 1)
                fprintf(f, " (%d changes in %.1f s)", x->n, (x->end - x->at) / 1000.0);
            fprintf(f, "\n");
        } else if (t != v->told_n && ta <= ea) {
            const sv_told *x = &v->told[t++ % SV_TOLD];
            log_when(f, x->at, x->pos);
            fprintf(f, "told the MPC: ");
            for (int i = 0; i < 3 && i < x->n; i++) {
                fprintf(f, "%s%s ", i ? ", " : "", PAR_NAME[x->par[i]]);
                log_value(s, f, x->par[i], par_get(s, P_SND_INST), x->val[i]);
            }
            if (x->n > 3)
                fprintf(f, " and %d more", x->n - 3);
            fprintf(f, " (%.1f ms)", x->auto_us / 1000.0);
            if (x->upd == 1)
                fprintf(f, " + PAGE REFRESH, audioMasterUpdateDisplay (%.1f ms)", x->upd_us / 1000.0);
            else if (x->upd == 2)
                fprintf(f, " (page refresh left out: the stutter test build)");
            fprintf(f, "\n");
        } else {
            const int wr = v->ev_wr[e % SV_EVS];
            const sl_ev *x = &v->ev[e++ % SV_EVS];
            log_when(f, x->at, x->pos);
            switch (x->kind) {
            case SL_START: fprintf(f, "--- play %d ---\n", x->gap); break;
            case SL_STOP: fprintf(f, "--- stop ---\n"); break;
            case SL_OWN:
                fprintf(f, "GEN-1's own work took %.2f ms of a %.1f ms block (%d notes)\n", x->own / 1000.0,
                        x->gap / 1000.0, x->notes);
                break;
            default:
                fprintf(f, "GAP: %.1f ms between two blocks; ", x->gap / 1000.0);
                if (x->kind == SL_LATE)
                    fprintf(f, "%.1f ms late, caught up after %d ms, %d notes late", x->late / 1000.0, x->ms, x->notes);
                else
                    fprintf(f, "%s %.1f ms", x->kind == SL_LOST ? "the MPC's sound stopped for" :
                            "the song went on without GEN-1 for", x->late / 1000.0);
                fprintf(f, " (GEN-1's own work around it %.2f ms%s)\n", x->own / 1000.0,
                        wr ? "; this report was being written" : "");
                break;
            }
        }
    }
    fprintf(f, "\n");
}

static void write_report(Inst *s, worker_t *w, long uptime_ms)
{
    char tmp[600];
    snprintf(tmp, sizeof tmp, "%s.tmp", s->report_path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    const out_t *o = &s->out;
    fprintf(f, "GEN-1 Port Test %s report (rewritten every 2 s while Report is On)\n", PT_VERSION_TEXT);
    fprintf(f, "plugin running for %ld s; page updates %s: %d\n\n", uptime_ms / 1000,
            PT_DISPLAY ? "asked of the MPC" : "left out (the stutter test build)", st_get(s, S_REPORTED));
    write_log(s, f, &w->log);
    fprintf(f, "THE REST\n");
    fprintf(f, "MIDI out: %s", o->seq ? "open" : "NOT OPEN");
    if (o->seq)
        fprintf(f, ", ALSA client %d \"GEN-1 Test\", ports All=%d A=%d B=%d C=%d D=%d, queue %d\n", o->client,
                o->port[0], o->port[1], o->port[2], o->port[3], o->port[4], o->queue);
    else
        fprintf(f, " (%s)\n", err_text(o->open_err));
    fprintf(f, "  sent %lu, failed %lu, dropped %lu, most waiting for the delay %lu\n", count_get(&o->sent),
            count_get(&o->failed), count_get(&o->dropped), count_get(&o->queued_max));
    fprintf(f, "source: %s%s; GEN-1 style %s, key %s %s, seed %d, band %s\n",
            SOURCE_TXT[par_get(s, P_SOURCE) & 1],
            (par_get(s, P_SOURCE) == 1 && !__atomic_load_n(&s->owner, __ATOMIC_ACQUIRE)) ? " (another copy has the engine: silent)" : "",
            gen_style_name(par_get(s, P_STYLES)), KEY_TXT[par_get(s, P_KEY) % 12], SCALE_TXT[par_get(s, P_SCALE) & 1],
            par_get(s, P_SEED), BAND_TXT[par_get(s, P_BAND) % 5]);
    fprintf(f, "settings: Timing %s, Delay %d ms, Pattern %s, Routing %s, Parts %s, channels A%d B%d C%d D%d\n",
            TIMING_TXT[par_get(s, P_TIMING) & 1], par_get(s, P_DELAY), PATTERN_TXT[par_get(s, P_PATTERN) & 1],
            ROUTE_TXT[par_get(s, P_ROUTING) % 3], PARTS_TXT[par_get(s, P_PARTS) % 5], par_get(s, P_CH_A) + 1,
            par_get(s, P_CH_B) + 1, par_get(s, P_CH_C) + 1, par_get(s, P_CH_D) + 1);
    fprintf(f, "state: saved %d times, restored %d (%d not ours, %d reached the engine), program %s (picked %d "
               "times, last asked %d)\n", st_get(s, S_CH_GET), st_get(s, S_CH_SET), st_get(s, S_CH_BAD),
            st_get(s, S_CH_APPLIED), prog_name(s, s->program), st_get(s, S_PROG_SET), st_get(s, S_PROG_ASKED));
    fprintf(f, "pads: %d notes heard, the last %s%d (%d) on channel %d; Pads from %s%d (%d): A01 Hold fill, A02 Drop, "
               "A03 Panic, A04 Mutate, A05 New seed, A06 / A07 style down / up, A08 Solo, A09-A15 drums, bass, chords, "
               "lead, arp, kick, Marble%s; %d of GEN-1's own notes came back from the MPC (ignored)\n",
            st_get(s, S_PAD_N), KEY_TXT[st_get(s, S_PAD_LAST) % 12], st_get(s, S_PAD_LAST) / 12 - 2, st_get(s, S_PAD_LAST),
            st_get(s, S_PAD_CH), KEY_TXT[par_get(s, P_PAD_BASE) % 12], par_get(s, P_PAD_BASE) / 12 - 2,
            par_get(s, P_PAD_BASE), __atomic_load_n(&s->pad_held, __ATOMIC_RELAXED) ? " (one held now)" : "",
            st_get(s, S_PAD_ECHO));
    {
        int set = 0;
        for (int i = 0; i < NINST; i++)
            for (int c = 0; c < g_snd_n[i]; c++)
                set += __atomic_load_n(&s->snd[i][c], __ATOMIC_RELAXED) != 0xFF;
        fprintf(f, "sounds: page on %s; %d instrument controls set, sent %d times\n", INST[par_get(s, P_SND_INST) % NINST].name,
                set, st_get(s, S_SND_SENT));
    }
    fprintf(f, "app presets: %d in \"%s\" (%d loaded here)\n", prog_count(s) - NPROG, s->preset_dir, st_get(s, S_SLOT));
    fprintf(f, "GEN-1 channels: drums %d, chords %d, arp %d, bass %d, lead %d, kick %d, marble %d (%s); Tanzbaer "
               "sound sent %d times (%d ahead of a bar line); engine taken over %d times; panics %d\n",
            par_get(s, P_CH_DRUMS) + 1, par_get(s, P_CH_CHORDS) + 1, par_get(s, P_CH_ARP) + 1, par_get(s, P_CH_BASS) + 1,
            par_get(s, P_CH_LEAD) + 1, par_get(s, P_CH_KICK) + 1, par_get(s, P_CH_MARBLE) + 1,
            par_get(s, P_ROUTING) == ROUTE_FOUR ? "ports: A drums and kick, B bass, C chords and Marble, D lead and arp"
            : par_get(s, P_ROUTING) == ROUTE_PART ? "a port per part, named after it"
                                                  : "all on port All",
            st_get(s, S_TZ_SENT), st_get(s, S_TZ_AHEAD), st_get(s, S_TAKEOVER), st_get(s, S_PANIC));
    fprintf(f, "GEN-1 page: swing %d, feel %d, mutate %d, drum mode %s, density D%d B%d C%d L%d, fill %s, space %d, "
               "changes %s, macro to %s\n", par_get(s, P_SWING), par_get(s, P_FEEL), par_get(s, P_MUTATE),
            gen_mode_name(GP_DRUMS, g_lo[P_DMODE] + par_get(s, P_DMODE)), g_lo[P_DDENS] + par_get(s, P_DDENS),
            g_lo[P_BDENS] + par_get(s, P_BDENS), g_lo[P_CDENS] + par_get(s, P_CDENS), g_lo[P_LDENS] + par_get(s, P_LDENS),
            FILL_TXT[par_get(s, P_FILL) % 7], par_get(s, P_SPACE), QUANT_TXT[par_get(s, P_QUANT) % 3],
            MTGT_TXT[par_get(s, P_MACRO_TO) % 3]);
    fprintf(f, "\naudio: %d Hz, blocks %d, block size %d..%d frames, most events in a block %d\n", st_get(s, S_SR),
            st_get(s, S_BLOCKS), st_get(s, S_FR_MIN), st_get(s, S_FR_MAX), st_get(s, S_EV_MAX));
    fprintf(f, "transport: %s at %.2f BPM; starts %d, stops %d, loop wraps %d, jumps %d\n",
            st_get(s, S_PLAYING) ? "playing" : "stopped", st_get(s, S_TEMPO100) / 100.0, st_get(s, S_STARTS),
            st_get(s, S_STOPS), st_get(s, S_WRAPS), st_get(s, S_CUTS));
    int pn = st_get(s, S_PPQ_N), cn = st_get(s, S_CB_N);
    fprintf(f, "since the last Start (%d blocks):\n", pn);
    fprintf(f, "  host position minus expected: %+.4f .. %+.4f quarter notes\n", st_get(s, S_PPQ_MIN) / 1e6,
            st_get(s, S_PPQ_MAX) / 1e6);
    int un = st_get(s, S_CPU_N);
    fprintf(f, "  time spent per block (the plugin, GEN-1 included): mean %.3f ms, worst %.3f ms\n",
            un ? (double)st_get(s, S_CPU_SUM) / un / 1000.0 : 0.0, st_get(s, S_CPU_MAX) / 1000.0);
    fprintf(f, "  callback timing off by: mean %.3f ms, worst %.3f ms\n",
            cn ? (double)st_get(s, S_CB_SUM) / cn / 1000.0 : 0.0, st_get(s, S_CB_MAX) / 1000.0);

    const int mode = par_get(s, P_CV) % 3;
    fprintf(f, "\nCV out: %s, slot %d, level %s, time %s\n", CV_TXT[mode], par_get(s, P_CV_SLOT) + 1,
            LEVEL_TXT[par_get(s, P_CV_LEVEL) % 3], TIME_TXT[par_get(s, P_CV_TIME) & 3]);
    if (w->looked) {
        if (w->port.found) {
            fprintf(f, "  Private port: hw:%d,%d,%d on \"%s\"\n", w->port.card, w->port.device, w->port.sub,
                    w->port.card_name);
            if (w->port.tx_ok)
                fprintf(f, "  bytes sent to it: %lu; while stopped %ld/s (lowest %ld/s, highest %ld/s)\n",
                        w->port.tx, w->rate, w->rate_min, w->rate_max);
            else
                fprintf(f, "  its byte counter could not be read from /proc/asound\n");
            for (int i = 0; i < w->plays && i < 4; i++)
                fprintf(f, "  play %d before the last stop: %ld bytes in %.1f s = %ld/s (counter read %.1f s before Play)\n",
                        i + 1, w->play_bytes[i], w->play_ms[i] / 1000.0,
                        (long)((double)w->play_bytes[i] * 1000.0 / (double)w->play_ms[i]), w->play_age[i] / 1000.0);
            if (!w->plays)
                fprintf(f, "  plays: none seen with Watch on yet (switch Watch on while stopped, then play)\n");
            fprintf(f, "  (0.5.3: Watch reads only while the MPC is stopped; nothing is read while it plays)\n");
        } else {
            fprintf(f, "  no rawmidi output named \"Private\" was found\n");
        }
        fprintf(f, "  ramp: not in this build (0.5.3: the MPC restarted when Watch was switched on while playing)\n");
        (void)err_text;
    } else {
        fprintf(f, "  Private port: not looked for yet (CV out Off)\n");
    }
    fprintf(f, "\nrawmidi ports (from ALSA):\n%s", !w->listed ? "  not listed yet (only while stopped)\n" :
                                                    w->ports[0] ? w->ports : "  none\n");
    fprintf(f, "\n/proc/asound/cards:\n%s", w->listed ? w->cards : "  not read yet (only while stopped)\n");
    if (w->port.found && !st_get(s, S_PLAYING)) {
        char path[64], text[1024];
        snprintf(path, sizeof path, "/proc/asound/card%d/midi%d", w->port.card, w->port.device);
        read_text(path, text, sizeof text);
        fprintf(f, "\n%s:\n%s", path, text);
    }
    if (fclose(f) == 0)
        rename(tmp, s->report_path);
}

static void ramp_off(worker_t *w)
{
    if (w->ramp_on && w->w.out) {
        cv_write(&w->w, w->ramp_slot, 0); /* back to 0 V */
        w->last_value = 0;
    }
    w->ramp_on = 0;
    w->ramp_t = 0.0;
}

/* 0.5.3: the worker touches ALSA and /proc only while the MPC is stopped (a block has run and the transport is
 * not playing). Switching CV out to Watch while the Live II played restarted the MPC; it was fine while stopped. */
static int quiet(Inst *s)
{
    return st_get(s, S_BLOCKS) > 0 && !st_get(s, S_PLAYING);
}

/* 0.5.4: every copy writes the same file, so a second copy (G11: two in one project) wrote over the playing one's
 * report every 2 s. The copy with the engine writes it; a copy without, only if none has it and it plays the test. */
static int reports(Inst *s)
{
    if (__atomic_load_n(&s->owner, __ATOMIC_ACQUIRE))
        return 1;
    return par_get(s, P_SOURCE) != 1 && !br_owned();
}

/* 0.5.9: the host only knows the values it set itself. What the plugin moves on its own (pads, Band's switches, the
 * genre pickers following Style, an instrument's channel, the Sounds slots, presets) goes back to it here, so the
 * plugin page and a skin's controls and when= panels follow. As Open MPC's wrapper does: audioMasterAutomate per
 * moved value from a thread of our own (on the audio thread it can wait on the MPC's UI thread), and an
 * UpdateDisplay at most once a second (the MPC rebuilds its preset list on each). A restore and a program change
 * are not news: the host reads those back itself. */
/* 0.6.7: what the page shows: the value, or what a held pad does to it (Grumo: a pad lights its button as a finger
 * on it would). Hold fill, Drop and Panic lit, Mutate at the most, a part muted or left out of a solo dark. Only
 * shown: the engine still gets the pads as before (process), and the value the host set stays. */
static int shown(Inst *s, int i)
{
    const int v = par_get(s, i), held = __atomic_load_n(&s->pad_held, __ATOMIC_RELAXED),
              latch = __atomic_load_n(&s->mom_latch, __ATOMIC_RELAXED);
    switch (i) {
    case P_HOLD: return v | (held >> PAD_HOLD & 1) | (latch & 1);
    case P_DROP: return v | (held >> PAD_DROP & 1) | (latch >> 1 & 1);
    case P_PANIC: return v | (held >> PAD_PANIC & 1);
    case P_MUTATE: return held >> PAD_MUTATE & 1 ? g_steps[P_MUTATE] - 1 : v;
    default: break;
    }
    if (i >= P_ON0 && i <= P_ON_LAST && v) {   /* (as the core: muted, or a solo without it) */
        const int p = i - P_ON0, mu = __atomic_load_n(&s->pad_mute, __ATOMIC_RELAXED),
                  so = __atomic_load_n(&s->pad_solo, __ATOMIC_RELAXED);
        if ((mu >> p & 1) || (so && !(so >> p & 1)))
            return 0;
    }
    return v;
}

/* 0.6.7: the MPC calls setParameter back from inside audioMasterAutomate (Open MPC's notes, 2026-10-08): set while
 * report_params tells it a value, so set_parameter takes that call as the echo it is (a pad's light must not become
 * the value). */
static _Thread_local int t_echo;

static void report_params(Inst *s, long now, long *upd_at, sl_view *v)
{
    int any = 0;
    sv_told told = { 0 };                       /* (0.10.7: for the stutter log) */
    const int64_t t0 = us_now();
    for (int i = 0; i < NPAR; i++) {
        if (i == P_STATUS || g_steps[i] < 2)
            continue;
        const int k = shown(s, i);
        int last = __atomic_load_n(&s->rep[i], __ATOMIC_RELAXED);
        if (k != last && __atomic_compare_exchange_n(&s->rep[i], &last, k, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
            t_echo = 1;
            s->master(&s->fx, audioMasterAutomate, i, 0, NULL, (float)k / (float)(g_steps[i] - 1));
            t_echo = 0;
            any = 1;
            if (told.n < 3) {
                told.par[told.n] = i;
                told.val[told.n] = k;
            }
            told.n++;
        }
    }
    const int64_t t1 = any ? us_now() : t0;
    if (any && now - *upd_at >= 1000) {
        if (PT_DISPLAY)
            s->master(&s->fx, audioMasterUpdateDisplay, 0, 0, NULL, 0.0f);
        *upd_at = now;
        st_inc(s, S_REPORTED);
        told.upd = PT_DISPLAY ? 1 : 2;
        told.upd_us = sl_us((double)(us_now() - t1));
    }
    if (any) {
        told.at = (uint32_t)((t0 - s->load_us) / 1000);
        told.pos = st_get(s, S_PLAYING) ? st_get(s, S_POS) : -1;
        told.auto_us = sl_us((double)(t1 - t0));
        v->told[v->told_n++ % SV_TOLD] = told;
    }
}

static void rep_sync(Inst *s)       /* (the host has these values: nothing to report) */
{
    for (int i = 0; i < NPAR; i++)
        __atomic_store_n(&s->rep[i], par_get(s, i), __ATOMIC_RELAXED);
}

static void *worker(void *arg)
{
    Inst *s = (Inst *)arg;
    worker_t wk; /* on this thread's own stack */
    worker_t *w = &wk;
    memset(w, 0, sizeof *w);
    w->open_tried = -100000;

    const long t0 = ms_now();
    long next_report = t0, last = t0, upd_at = t0 - 1000;
    while (!__atomic_load_n(&s->stop, __ATOMIC_RELAXED)) {
        const long now = ms_now();
        const double dt = (double)(now - last) / 1000.0;
        last = now;
        int mode = par_get(s, P_CV) % 3;
        if (mode == CV_RAMP)
            mode = CV_WATCH;    /* 0.5.3: Ramp writes to the port while the MPC plays: not until Watch is understood */
        const int calm = quiet(s);

        if (calm && !w->listed) {
            cv_list_ports(w->ports, sizeof w->ports);
            read_text("/proc/asound/cards", w->cards, sizeof w->cards);
            w->listed = 1;
        }
        if (mode != CV_OFF && !w->looked && calm) {
            cv_find(&w->port);
            w->looked = 1;
            w->tx_at = 0;
            w->rate_min = w->rate_max = w->rate = 0;
            w->in_play = 0;
        }
        if (mode == CV_OFF && w->looked) {
            ramp_off(w);
            cv_close(&w->w);
            w->looked = 0; /* looked up again next time it is switched on */
        }
        /* Watch: the port's byte counter once a second while stopped; a play's bytes from the reads around it */
        if (mode != CV_OFF && w->port.found) {
            if (!calm) {
                if (st_get(s, S_PLAYING)) {
                    if (!w->in_play && w->port.tx_ok && w->tx_at) {
                        w->in_play = 1;
                        w->play_tx0 = w->port.tx;
                        w->play_t0 = now;
                        w->tx_age = now - w->tx_at;
                    }
                    if (w->in_play)
                        w->play_t1 = now;
                }
            } else if (w->in_play || now - w->tx_at >= 1000) {
                const unsigned long before = w->port.tx;
                const long at = w->tx_at;
                if (cv_read_tx(&w->port)) {
                    if (w->in_play) {
                        for (int i = 3; i > 0; i--) {
                            w->play_bytes[i] = w->play_bytes[i - 1];
                            w->play_ms[i] = w->play_ms[i - 1];
                            w->play_age[i] = w->play_age[i - 1];
                        }
                        w->play_bytes[0] = (long)(w->port.tx - w->play_tx0);
                        w->play_ms[0] = w->play_t1 - w->play_t0 + 100;  /* (seen every 100 ms) */
                        w->play_age[0] = w->tx_age;
                        if (w->plays < 4)
                            w->plays++;
                        w->in_play = 0;
                    } else if (at) {
                        w->rate = (long)((double)(w->port.tx - before) * 1000.0 / (double)(now - at));
                        if (w->rate < w->rate_min || w->rate_min == 0) w->rate_min = w->rate;
                        if (w->rate > w->rate_max) w->rate_max = w->rate;
                    }
                    w->tx_at = now;
                } else {
                    w->in_play = 0;
                }
            }
        }
        /* Ramp: while the transport plays (not reached in 0.5.3) */
        const int slot = par_get(s, P_CV_SLOT) & 7;
        if (mode == CV_RAMP && st_get(s, S_PLAYING) && w->port.found) {
            if (!w->w.out && now - w->open_tried >= 5000) {
                w->open_tried = now;
                cv_open(&w->w, &w->port);
            }
            if (w->w.out) {
                if (w->ramp_on && slot != w->ramp_slot)
                    ramp_off(w);
                w->ramp_on = 1;
                w->ramp_slot = slot;
                w->ramp_t += dt;
                w->last_value = cv_ramp(w->ramp_t, TIME_VAL[par_get(s, P_CV_TIME) & 3],
                                        LEVEL_VAL[par_get(s, P_CV_LEVEL) % 3]);
                cv_write(&w->w, slot, w->last_value);
            }
        } else if (w->ramp_on) {
            ramp_off(w);
        }

        sl_drain(&s->slog, &w->log);        /* (0.10.7) */
        if (par_get(s, P_REPORT) && s->report_path[0] && now >= next_report && reports(s)) {
            const int64_t w0 = us_now();
            write_report(s, w, now - t0);
            next_report = now + 2000;
            sl_wrote(&w->log, (uint32_t)((w0 - s->load_us) / 1000), (uint32_t)((us_now() - s->load_us) / 1000));
        }
        report_params(s, now, &upd_at, &w->log);    /* (0.5.9) */
        for (int r = 0; r < 5 && !__atomic_load_n(&s->stop, __ATOMIC_RELAXED); r++) {
            sleep_ms(20);                   /* (0.6.7: values every 20 ms, so a pad's light follows the pad; the rest
                                             * of this loop still runs every 100 ms) */
            sl_drain(&s->slog, &w->log);
            report_params(s, ms_now(), &upd_at, &w->log);
        }
    }
    ramp_off(w);
    cv_close(&w->w);
    sl_drain(&s->slog, &w->log);
    if (par_get(s, P_REPORT) && s->report_path[0] && reports(s))
        write_report(s, w, ms_now() - t0);
    return NULL;
}

/* The report goes in the plugin's own folder: two levels up from this library (VST/<file>.so). */
static void find_report_path(Inst *s)
{
    Dl_info di;
    s->report_path[0] = 0;
    if (!dladdr((void *)find_report_path, &di) || !di.dli_fname)
        return;
    char dir[480];
    snprintf(dir, sizeof dir, "%s", di.dli_fname);
    for (int up = 0; up < 2; up++) {
        char *slash = strrchr(dir, '/');
        if (!slash)
            return;
        *slash = 0;
    }
    snprintf(s->report_path, sizeof s->report_path, "%s/GEN-1 report.txt", dir);
    snprintf(s->preset_dir, sizeof s->preset_dir, "%s/GEN-1 presets", dir);
}

/* ---- parameters (any thread) ---- */

/* 0.6.8: HOLD FILL and DROP on the page. Held, they act while held (Hold gesture, back to off at the lift); a tap
 * (let go within MOM_TAP_MS) leaves one on until the next tap. 0.6.7 on the Live II: they lit but never engaged,
 * the MPC's value going back before a block saw it; a tap now always does something. A press on a tapped one only
 * lets it go, and so does a tap the MPC sends as 0 (a lit button's tap). */
#define MOM_TAP_MS 250
static void mom_write(Inst *s, int i, int k)
{
    const int b = i == P_DROP, bit = 1 << b, cur = par_get(s, i);
    const int latched = __atomic_load_n(&s->mom_latch, __ATOMIC_RELAXED) & bit;
    const long now = ms_now();
    if (k && !cur && (__atomic_load_n(&s->pad_held, __ATOMIC_RELAXED) >> (b ? PAD_DROP : PAD_HOLD) & 1))
        return;                                 /* (a held pad's light coming back late: not a press, 0.6.7) */
    if (k && !cur) {                            /* pressed */
        s->mom_cancel[b] = latched != 0;
        if (latched)
            __atomic_fetch_and(&s->mom_latch, ~bit, __ATOMIC_RELAXED);
        s->mom_at[b] = now;
    } else if (!k && cur) {                     /* let go */
        if (!s->mom_cancel[b] && now - s->mom_at[b] < MOM_TAP_MS)
            __atomic_fetch_or(&s->mom_latch, bit, __ATOMIC_RELAXED);
    } else if (!k && latched) {                 /* a tap on it while it was on by a tap */
        __atomic_fetch_and(&s->mom_latch, ~bit, __ATOMIC_RELAXED);
    }
    par_set(s, i, k);
}

/* 0.10.7: a parameter the MPC changed (NPAR: a preset it picked), for the stutter log: any thread, no lock. */
static void note_change(Inst *s, int i, int from, int to)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0)
        return;
    const int aux = i >= P_SND0 && i <= P_SND_LAST ? par_get(s, P_SND_INST) % NINST     /* (whose control, whose step) */
                    : i >= P_GON0 && i <= P_GOFF_LAST ? par_get(s, P_GRID_LANE) % GEN_NLANES : 0;
    sl_change(&s->slog, (uint32_t)((ts_us(&t) - s->load_us) / 1000), st_get(s, S_PLAYING) ? st_get(s, S_POS) : -1, i, aux, from, to);
}

static void set_parameter(AEffect *e, int32_t i, float v)
{
    Inst *s = self(e);
    if (!s || i < 0 || i >= NPAR || i == P_STATUS || t_echo)   /* (0.6.7: our own report coming back) */
        return;
    int n = g_steps[i];
    if (!(v > 0.0f)) v = 0.0f;          /* (0.4.5: and NaN) */
    if (v > 1.0f) v = 1.0f;
    int k = (int)(v * (float)(n - 1) + 0.5f);
    k = k < 0 ? 0 : k >= n ? n - 1 : k;
    /* 0.6.2: a slow Q-Link turn or data-wheel click arrives as the value read back plus 1/128 (or 1/100) of the
     * range, less than half a step on a short list, so it rounded back to where it was and the knob seemed stuck
     * (Open MPC's notes, "Q-Links stuck on integer params"). A move that rounds back goes one step its way.
     * 0.6.4: only a move of more than 1/192: a value re-sent at 7 bits (automation, a controller) is up to 1/254 off
     * its step and must not move it (it would rock between two steps on every re-send). */
    if (n > 1 && n <= 64) {                     /* (longer lists move a step per 1/128 anyway) */
        const int cur = par_get(s, i);
        const float d = v - (float)cur / (float)(n - 1);
        if (k == cur && d > 1.0f / 192.0f && cur < n - 1)
            k = cur + 1;
        else if (k == cur && d < -1.0f / 192.0f && cur > 0)
            k = cur - 1;
    }
    __atomic_store_n(&s->rep[i], k, __ATOMIC_RELAXED);   /* (0.5.9: the host knows this one) */
    if (i == P_HOLD || i == P_DROP) {
        if (k != par_get(s, i))
            note_change(s, i, par_get(s, i), k);
        mom_write(s, i, k);
        return;
    }
    if (i == P_PANIC && k && !par_get(s, i))
        __atomic_store_n(&s->touch_panic, 1, __ATOMIC_RELAXED);   /* (0.6.8: a press shorter than a block counts too) */
    if (k == shown(s, i) && k != par_get(s, i))
        return;     /* (0.6.7: a pad's light coming back later than the report: not a value) */
    if (k != par_get(s, i) && !(i >= P_GSTYLE0 && i <= P_GSTYLE_LAST && (k < 1 || k > g_cat_n[i - P_GSTYLE0])))
        note_change(s, i, par_get(s, i), k);    /* (0.10.7) */
    if (i == P_BAND && k != par_get(s, P_BAND))
        set_on_mask(s, BAND_PARTS[k % 5]);     /* (0.5.5: Band is a shortcut: it sets the seven parts' switches) */
    if (i >= P_GSTYLE0 && i <= P_GSTYLE_LAST && k != par_get(s, i)) {
        if (k > 0 && k <= g_cat_n[i - P_GSTYLE0]) { /* (0.5.7: a style picked in a genre's list sets Style) */
            const int st = g_cat_style[i - P_GSTYLE0][k - 1];
            par_set(s, P_STYLES, st);
            genre_follow(s, st);
        }
        return;
    }
    if (i == P_STYLES && k >= GEN_NSTYLES)      /* (0.10.0: the room left on its scale: the last style) */
        k = GEN_NSTYLES - 1;
    if ((i == P_STYLE || i == P_STYLES) && k != par_get(s, i)) {
        par_set(s, P_STYLES, k);
        genre_follow(s, k);
    }
    if (i >= P_INST0 && i <= P_INST_LAST && k != par_get(s, i))
        par_set(s, P_CH_DRUMS + (i - P_INST0), INST[k % NINST].chan - 1);   /* (0.5.7: its channel, as the app) */
    if (i == P_GRID_LANE && k != par_get(s, i)) {
        par_set(s, i, k);
        grid_load(s, k);                        /* (0.6.2: the switches show this lane's locks) */
        return;
    }
    if (i >= P_GON0 && i <= P_GOFF_LAST && k != par_get(s, i)) {
        /* 0.6.2: a step locked On or knocked Out (not both: the other goes off), as the app's grid cycles them */
        const int lane = par_get(s, P_GRID_LANE) % GEN_NLANES, out = i >= P_GOFF0, st = out ? i - P_GOFF0 : i - P_GON0;
        int *mine = out ? &s->lock_off[lane] : &s->lock_on[lane], *other = out ? &s->lock_on[lane] : &s->lock_off[lane];
        if (k) {
            __atomic_fetch_or(mine, 1 << st, __ATOMIC_RELAXED);
            __atomic_fetch_and(other, ~(1 << st), __ATOMIC_RELAXED);
            par_set(s, (out ? P_GON0 : P_GOFF0) + st, 0);
        } else {
            __atomic_fetch_and(mine, ~(1 << st), __ATOMIC_RELAXED);
        }
        __atomic_fetch_or(&s->lock_dirty, 1 << lane, __ATOMIC_RELEASE);
    }
    if (i == P_SND_INST && k != par_get(s, i)) {
        par_set(s, i, k);
        snd_load(s, k);                         /* (0.5.8: the slots show this instrument's controls) */
        return;
    }
    if (i >= P_SND0 && i <= P_SND_LAST && k != par_get(s, i)) {
        const int inst = par_get(s, P_SND_INST) % NINST, c = i - P_SND0;
        if (c < g_snd_n[inst]) {                /* (0.5.8: kept per instrument, sent by the next block) */
            __atomic_store_n(&s->snd[inst][c], (uint8_t)snd_value(inst, c, k), __ATOMIC_RELAXED);
            __atomic_fetch_or(&s->snd_dirty[inst], 1u << c, __ATOMIC_RELEASE);
        }
    }
    par_set(s, i, k);
}

static float get_parameter(AEffect *e, int32_t i)
{
    Inst *s = self(e);
    if (!s || i < 0 || i >= NPAR || g_steps[i] < 2)
        return 0.0f;
    return (float)shown(s, i) / (float)(g_steps[i] - 1);   /* (0.6.7: as the page shows it) */
}

/* 0.10.7: value `k` of parameter `i`, as the page shows it; `of`: the instrument whose controls the Sound slots are */
static void param_text_of(Inst *s, int i, int k, int of, char *dst)
{
    char b[STR_MAX + 1];
    if (i >= P_GON0 && i <= P_GOFF_LAST) {      /* (0.6.2) */
        copy_str(dst, k ? (i >= P_GOFF0 ? "Out" : "On") : "-");
        return;
    }
    if (i >= P_SND0 && i <= P_SND_LAST) {        /* (0.5.8: the control's value, or its option's name) */
        const int inst = of % NINST, c = i - P_SND0;
        if (c >= g_snd_n[inst]) {
            snprintf(b, sizeof b, "-");
        } else {
            const int v = snd_value(inst, c, k);
            const char *o = g_snd[inst][c].opts;
            int idx = v - g_snd[inst][c].lo;
            while (o && *o && idx > 0) {     /* (the idx-th of "a|b|c") */
                const char *bar = strchr(o, '|');
                o = bar ? bar + 1 : NULL;
                idx--;
            }
            if (o && *o) {
                size_t len = strcspn(o, "|");
                snprintf(b, sizeof b, "%.*s", (int)(len > 12 ? 12 : len), o);
            } else {
                snprintf(b, sizeof b, "%d", v);
            }
        }
        copy_str(dst, b);
        return;
    }
    if (i >= P_GSTYLE0 && i <= P_GSTYLE_LAST) {  /* (0.5.7: a genre's styles by short name; 0 "-") */
        const int c = i - P_GSTYLE0;
        snprintf(b, sizeof b, "%s", k > 0 && k <= g_cat_n[c] ? gen_style_short(g_cat_style[c][k - 1]) : "-");
        copy_str(dst, b);
        return;
    }
    if (i >= P_MODE0) {                          /* 0.6.9 */
        const int v = g_lo[i] + k;
        if (i <= P_MODE_LAST)
            snprintf(b, sizeof b, "%s", gen_mode_name(MELODIC[i - P_MODE0], v));
        else if (i >= P_LNOTE0 && i <= P_LNOTE_LAST)   /* (0.7.3: the MPC's note names, C-2 = 0, as the Simmons') */
            snprintf(b, sizeof b, "%s%d %d", KEY_TXT[(v & 127) % 12], (v & 127) / 12 - 2, v & 127);
        else if (i == P_COWBCH)                    /* (0.7.4) */
            snprintf(b, sizeof b, v ? "%d" : "Drums", v);
        else if (i == P_COWBOCT)                   /* (0.7.4: the octave of its notes: C3 + 12 x this) */
            snprintf(b, sizeof b, "C%d", 3 + v);
        else if (i == P_STYLES)                    /* (0.10.0) */
            snprintf(b, sizeof b, "%s", v < GEN_NSTYLES ? gen_style_short(v) : "-");
        else if (i == P_HATLEVEL)                  /* (0.9.0) */
            snprintf(b, sizeof b, v ? "%+d%%" : "0%%", v);
        else if (i <= P_FLAIR_LAST || (i >= P_GLEN0 && i <= P_GROT_LAST) || (i == P_MBTUNE && v))
            snprintf(b, sizeof b, "%d", v);
        else if (i <= P_OCT_LAST || i == P_MBXPOSE || (i >= P_JVVEL0 && i <= P_JVVEL_LAST))
            snprintf(b, sizeof b, v ? "%+d" : "%d", v);
        else if (i >= P_GACC0 && i <= P_GACC_LAST)
            snprintf(b, sizeof b, "+%d", v);
        else if (i == P_MMEM || i == P_POCKET || i == P_LOCKS || i == P_BELL || i == P_GEUCLID || i == P_GOHAT || i == P_CHOPS)
            snprintf(b, sizeof b, "%s", v ? "On" : "Off");
        else
            switch (i) {
            case P_COUPLE: snprintf(b, sizeof b, "%s", COUPLE_TXT[v & 3]); break;
            case P_VOICE: snprintf(b, sizeof b, "%s", VOICE_TXT[v & 3]); break;
            case P_ROOM: snprintf(b, sizeof b, "%s", ROOM_TXT[v % 3]); break;
            case P_PHRASE: snprintf(b, sizeof b, "%s", PHRASE_TXT[v & 3]); break;
            case P_SPREAD: snprintf(b, sizeof b, "%d steps", v); break;
            case P_MBIAS:
                if (v == 64) snprintf(b, sizeof b, "Middle");
                else snprintf(b, sizeof b, "%s %d", v < 64 ? "Low" : "High", v);
                break;
            case P_MSHAPE:
                if (v == 64) snprintf(b, sizeof b, "Even");
                else snprintf(b, sizeof b, "%s %d", v < 64 ? "Bell" : "Edges", v);
                break;
            case P_MSTEPS:
                snprintf(b, sizeof b, "%s", v >= 127 ? "Whole pool" : v < 32 ? "Root only" : v < 64 ? "Root, 5th" : "With 3rds");
                break;
            case P_MSHUF: case P_FLAM: case P_HATSTR:
                if (!v) snprintf(b, sizeof b, "Off");
                else if (i == P_HATSTR && v == 100) snprintf(b, sizeof b, "Straight");
                else snprintf(b, sizeof b, i == P_HATSTR ? "%d%%" : "%d", v);
                break;
            case P_MLEN: if (v == 16) snprintf(b, sizeof b, "1 bar"); else snprintf(b, sizeof b, "%d steps", v); break;
            case P_MRHY: snprintf(b, sizeof b, "%s", MRHY_TXT[v % 3]); break;
            case P_HATS: snprintf(b, sizeof b, "%s", HATS_TXT[v & 3]); break;
            case P_RATCHET: if (!v) snprintf(b, sizeof b, "Style's"); else snprintf(b, sizeof b, "%d", v); break;
            case P_GRES: snprintf(b, sizeof b, "%s", GRES_TXT[v % 3]); break;
            case P_MBTUNE: snprintf(b, sizeof b, "Off"); break;
            case P_MBLO: snprintf(b, sizeof b, "%s%d %d", KEY_TXT[(v & 127) % 12], (v & 127) / 12 - 2, v & 127); break;
            case P_BEND: snprintf(b, sizeof b, "%d semis", v); break;
            case P_STLEVEL: snprintf(b, sizeof b, "%s", STLEVEL_TXT[v % 3]); break;
            case P_STHOLD: snprintf(b, sizeof b, "%s", STHOLD_TXT[v % 6]); break;
            case P_CHOPCH: snprintf(b, sizeof b, "%d", v + 1); break;
            case P_CHOPLEN: snprintf(b, sizeof b, "%s", CHOPLEN_TXT[v % 5]); break;
            case P_CHOPMIX: if (!v) snprintf(b, sizeof b, "In order"); else snprintf(b, sizeof b, "%d", v); break;
            case P_FILLTYPE: snprintf(b, sizeof b, "%s", FILLTYPE_TXT[v % 3]); break;
            default: snprintf(b, sizeof b, "%d", v); break;
            }
        copy_str(dst, b);
        return;
    }
    switch (i) {
    case P_BLIP: snprintf(b, sizeof b, "%s", BLIP_TXT[k % 3]); break;
    case P_ROUTING: snprintf(b, sizeof b, "%s", ROUTE_TXT[k % 3]); break;
    case P_PARTS: snprintf(b, sizeof b, "%s", PARTS_TXT[k % 5]); break;
    case P_TIMING: snprintf(b, sizeof b, "%s", TIMING_TXT[k & 1]); break;
    case P_DELAY: snprintf(b, sizeof b, "%d", k); break;
    case P_PATTERN: snprintf(b, sizeof b, "%s", PATTERN_TXT[k & 1]); break;
    case P_CV: snprintf(b, sizeof b, "%s", CV_TXT[k % 3]); break;
    case P_CV_LEVEL: snprintf(b, sizeof b, "%s", LEVEL_TXT[k % 3]); break;
    case P_CV_TIME: snprintf(b, sizeof b, "%s", TIME_TXT[k & 3]); break;
    case P_REPORT: snprintf(b, sizeof b, "%s", k ? "On" : "Off"); break;
    case P_SOURCE: snprintf(b, sizeof b, "%s", SOURCE_TXT[k & 1]); break;
    case P_STYLE:                               /* (0.5.2: 12 characters at most) */
        snprintf(b, sizeof b, "%s", gen_style_short(k == OLD_NSTYLES - 1 && par_get(s, P_STYLES) > k ? par_get(s, P_STYLES) : k));
        break;
    case P_GENRE: snprintf(b, sizeof b, "%s", GENRE_TXT[k % GEN_NCATS]); break;
    case P_GRID_LANE: snprintf(b, sizeof b, "%s", gen_lane_name(k)); break;
    case P_SND_INST: snprintf(b, sizeof b, "%s", INST[k % NINST].name); break;
    case P_INST0: case P_INST0 + 1: case P_INST0 + 2: case P_INST0 + 3: case P_INST0 + 4: case P_INST0 + 5:
    case P_INST_LAST:
        snprintf(b, sizeof b, "%s", INST[k % NINST].name);
        break;
    case P_KEY: snprintf(b, sizeof b, "%s", KEY_TXT[k % 12]); break;
    case P_SCALE: snprintf(b, sizeof b, "%s", SCALE_TXT[k & 1]); break;
    case P_SEED: snprintf(b, sizeof b, "%d", k); break;
    case P_BAND: snprintf(b, sizeof b, "%s", BAND_TXT[k % 5]); break;
    case P_SWING: if (k == 0) snprintf(b, sizeof b, "Style"); else snprintf(b, sizeof b, "%d%%", 49 + k); break;
    case P_FEEL: if (k == 8) snprintf(b, sizeof b, "8 as is"); else snprintf(b, sizeof b, "%d", k); break;
    case P_DMODE: snprintf(b, sizeof b, "%s", gen_mode_name(GP_DRUMS, g_lo[P_DMODE] + k)); break;
    case P_FILL: snprintf(b, sizeof b, "%s", FILL_TXT[k % 7]); break;
    case P_QUANT: snprintf(b, sizeof b, "%s", QUANT_TXT[k % 3]); break;
    case P_HOLD: case P_DROP: case P_PANIC: snprintf(b, sizeof b, "%s", k ? "On" : "Off"); break;
    case P_ON0: case P_ON0 + 1: case P_ON0 + 2: case P_ON0 + 3: case P_ON0 + 4: case P_ON0 + 5: case P_ON_LAST:
        snprintf(b, sizeof b, "%s", k ? "On" : "Off");
        break;
    case P_PAD_BASE: case P_SIM1_NOTE: case P_SIM2_NOTE:   /* (the MPC's note names: C-2 = 0) */
        snprintf(b, sizeof b, "%s%d %d", KEY_TXT[(k & 127) % 12], (k & 127) / 12 - 2, k & 127);
        break;
    case P_DSET: snprintf(b, sizeof b, "%s", DSET_TXT[k % GEN_NDSET]); break;
    case P_SIM_CH:
        if (k == 0)
            snprintf(b, sizeof b, "Drums");
        else
            snprintf(b, sizeof b, "%d", k);
        break;
    case P_MACRO_TO: snprintf(b, sizeof b, "%s", MTGT_TXT[k % 3]); break;
    case P_MACRO: snprintf(b, sizeof b, "%+d", g_lo[P_MACRO] + k); break;
    case P_MUTATE: case P_DDENS: case P_BDENS: case P_CDENS: case P_LDENS: case P_SPACE:
    case P_GX: case P_GY: case P_CHAOS: case P_GHOSTS:
        snprintf(b, sizeof b, "%d", g_lo[i] + k); break;
    case P_KDENS: case P_SDENS: case P_PDENS: snprintf(b, sizeof b, "%+d", g_lo[i] + k); break;
    case P_TZOFS0: case P_TZOFS0 + 1: case P_TZOFS0 + 2: case P_TZOFS0 + 3: case P_TZOFS0 + 4: case P_TZOFS0 + 5:
    case P_TZOFS0 + 6: case P_TZOFS0 + 7: case P_TZOFS0 + 8: case P_TZOFS0 + 9: case P_TZOFS0 + 10:
    case P_TZOFS0 + 11: case P_TZOFS0 + 12: case P_TZOFS0 + 13: case P_TZOFS0 + 14: case P_TZOFS_LAST:
        snprintf(b, sizeof b, "%+d", g_lo[i] + k);
        break;
    case P_STATUS: {
        unsigned long bad = count_get(&s->out.failed) + count_get(&s->out.dropped);
        if (!s->out.seq)
            snprintf(b, sizeof b, "No ALSA");
        else if (par_get(s, P_SOURCE) == 1 && !__atomic_load_n(&s->owner, __ATOMIC_ACQUIRE))
            snprintf(b, sizeof b, "One copy only");
        else if (bad)
            snprintf(b, sizeof b, "Lost %lu", bad > 9999 ? 9999UL : bad);
        else
            snprintf(b, sizeof b, PT_DISPLAY ? "OK" : "OK, test");   /* (0.10.1: which build this is) */
        break;
    }
    default: snprintf(b, sizeof b, "%d", k + 1); break; /* channels, CV slot */
    }
    copy_str(dst, b);
}

static void param_text(Inst *s, int i, char *dst) { param_text_of(s, i, par_get(s, i), par_get(s, P_SND_INST), dst); }

/* ---- saved state (0.4.0): the host's thread ----
 * Text, one "key=value" per line: the plugin's parameters by name ("plugin.Style=3"), the program, and every
 * GEN-1 setting by its stable name ("engine.PART0+13=64"), as the app's preset slots. Unknown keys are skipped and
 * missing ones take their defaults, so later versions load older projects. Restoring hands the engine's settings
 * to the audio thread (the engine is only ever called from there). */

static const char CHUNK_HEAD[] = "GEN-1 plugin state 1\n";

static intptr_t get_chunk(Inst *s, void **out)
{
    const int pending = __atomic_load_n(&s->pend_flag, __ATOMIC_ACQUIRE) == 1;
    const int snap = __atomic_load_n(&s->snap_ok, __ATOMIC_ACQUIRE);
    size_t cap = 64 + (size_t)NPAR * 48 + (size_t)F_COUNT * 40 + (size_t)NINST * NSND * 32, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf)
        return 0;
    st_inc(s, S_CH_GET);
    len += (size_t)snprintf(buf + len, cap - len, "%s", CHUNK_HEAD);
    len += (size_t)snprintf(buf + len, cap - len, "program=%d\nprogram.name=%s\n", s->program, prog_name(s, s->program));
    for (int i = 0; i < NPAR && len < cap; i++)
        if (i != P_STATUS && i != P_HOLD && i != P_DROP && i != P_MACRO && i != P_PANIC)
            len += (size_t)snprintf(buf + len, cap - len, "plugin.%s=%d\n", PAR_NAME[i], par_get(s, i));
    for (int id = 0; id < F_COUNT && len < cap; id++) {
        if (not_saved(id) || !br_name(id)[0])
            continue;
        int v = pending ? s->pend_vals[id] : snap ? __atomic_load_n(&s->snap[id], __ATOMIC_RELAXED) : g_def[id];
        if (id >= F_LOCK_ON0 && id <= F_LOCK_LAST)  /* 0.6.9: the grid from this copy's own locks (they are what the
                                                     * page shows; the engine only gets them while GEN-1 plays, so
                                                     * 0.6.2-0.6.8 lost a grid set with Source = Test) */
            v = id < F_LOCK_OFF0 ? __atomic_load_n(&s->lock_on[id - F_LOCK_ON0], __ATOMIC_RELAXED)
                                 : __atomic_load_n(&s->lock_off[id - F_LOCK_OFF0], __ATOMIC_RELAXED);
        len += (size_t)snprintf(buf + len, cap - len, "engine.%s=%d\n", br_name(id), v);
    }
    for (int i = 0; i < NINST && len < cap; i++)  /* (0.5.8: the controls set, by instrument key and control) */
        for (int c = 0; c < g_snd_n[i] && len < cap; c++) {
            const int v = __atomic_load_n(&s->snd[i][c], __ATOMIC_RELAXED);
            if (v != 0xFF)
                len += (size_t)snprintf(buf + len, cap - len, "sound.%s.%d=%d\n", INST[i].key, c, v);
        }
    if (len >= cap)
        len = cap - 1;
    free(s->chunk);
    s->chunk = buf;
    *out = buf;
    return (intptr_t)len;
}

static void set_chunk(Inst *s, const char *data, intptr_t size)
{
    st_inc(s, S_CH_SET);
    if (!data || size < (intptr_t)(sizeof CHUNK_HEAD - 1) || memcmp(data, CHUNK_HEAD, sizeof CHUNK_HEAD - 1)) {
        st_inc(s, S_CH_BAD);
        return;
    }
    /* take the restore buffer (a restore the audio thread hasn't taken yet is replaced; while it is taking one,
     * a few microseconds, wait) */
    for (int w = 0;; w++) {
        int v = __atomic_load_n(&s->pend_flag, __ATOMIC_ACQUIRE);
        if (v != 2 && v != 3 && __atomic_compare_exchange_n(&s->pend_flag, &v, 3, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            break;
        if (w > 2000) {                 /* (never: but a host thread must not hang on it) */
            st_inc(s, S_CH_BAD);
            return;
        }
        struct timespec t = { 0, 100000L };
        nanosleep(&t, NULL);
    }
    for (int id = 0; id < F_COUNT; id++)
        s->pend_vals[id] = g_def[id];
    for (int i = 0; i < NPAR; i++)
        if (i != P_STATUS)
            par_set(s, i, g_pdef[i]);
    const char *p = data + sizeof CHUNK_HEAD - 1, *end = data + size;
    char line[160];
    int saw_on = 0;
    unsigned char saw_par[NPAR] = { 0 }, saw_eng[F_COUNT] = { 0 };
    for (int i = 0; i < NINST; i++)            /* (0.5.8: the state's controls replace these) */
        for (int c = 0; c < NSND; c++)
            __atomic_store_n(&s->snd[i][c], (uint8_t)0xFF, __ATOMIC_RELAXED);
    while (p < end) {
        size_t n = 0;
        while (p < end && *p != '\n' && n < sizeof line - 1)
            line[n++] = *p++;
        while (p < end && *p != '\n')
            p++;
        if (p < end)
            p++;
        line[n] = 0;
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        const int v = atoi(eq + 1);
        if (!strcmp(line, "program")) {
            s->program = v >= 0 && v < NPROG ? v : 0;
        } else if (!strcmp(line, "program.name")) {
            /* 0.5.0: by name, so an app preset is found again even if the folder changed (else "As saved") */
            int found = 0;
            for (int i = 0; i < prog_count(s) && !found; i++)
                if (!strcmp(prog_name(s, i), eq + 1)) {
                    s->program = i;
                    found = 1;
                }
            for (int st = 0; st < GEN_NSTYLES && !found; st++)  /* (a 0.5.0-0.5.1 state: a style's full name) */
                if (!strcmp(gen_style_name(st), eq + 1))
                    for (int i = 1; i < NPROG && !found; i++)
                        if (!strcmp(PROGRAMS[i], gen_style_short(st))) {
                            s->program = i;
                            found = 1;
                        }
            if (!found)
                s->program = 0;
        } else if (!strncmp(line, "plugin.", 7)) {
            for (int i = 0; i < NPAR; i++)
                if (i != P_STATUS && !strcmp(line + 7, PAR_NAME[i])) {
                    par_set(s, i, v < 0 ? 0 : v >= g_steps[i] ? g_steps[i] - 1 : v);
                    saw_on |= i >= P_ON0 && i <= P_ON_LAST;
                    saw_par[i] = 1;
                    break;
                }
        } else if (!strncmp(line, "sound.", 6)) {
            char *dot = strrchr(line + 6, '.');
            if (dot) {
                *dot = 0;
                const int c = atoi(dot + 1);
                for (int i = 0; i < NINST; i++)
                    if (!strcmp(line + 6, INST[i].key) && c >= 0 && c < g_snd_n[i] && v >= 0 && v <= 127)
                        __atomic_store_n(&s->snd[i][c], (uint8_t)v, __ATOMIC_RELAXED);
            }
        } else if (!strncmp(line, "engine.", 7)) {
            int id = br_find(line + 7);
            if (id >= 0 && id < F_COUNT && !not_saved(id)) {
                s->pend_vals[id] = v;
                saw_eng[id] = 1;
            }
        }
    }
    /* (0.6.4: a parameter added since the state was saved shows the setting the state holds, so an older project
     * plays as it did: a 0.5.2-0.5.3 project stays on Drum set Kit with the Simmons on the drums' channel instead
     * of taking the new copies' All and channel 10. Only the parameters appended from 0.5.4 on: older ones carry
     * their own defaults on purpose, e.g. the rig's channels over 0.4.0's channel 1.) */
    for (int m = 0; m < NEMAP; m++) {
        int par, k;
        if (EMAP[m].par >= P_DSET && !saw_par[EMAP[m].par] && saw_eng[EMAP[m].id] &&
            par_for(EMAP[m].id, s->pend_vals[EMAP[m].id], &par, &k))
            par_set(s, par, k);
    }
    if (!saw_par[P_STYLES])                     /* (0.10.0: a state from before: Style is the style) */
        par_set(s, P_STYLES, par_get(s, P_STYLE));
    else if (par_get(s, P_STYLES) >= GEN_NSTYLES)
        par_set(s, P_STYLES, GEN_NSTYLES - 1);
    __atomic_store_n(&s->genre_style, -1, __ATOMIC_RELAXED);   /* (0.5.7: the pickers follow the restored Style) */
    snd_load(s, par_get(s, P_SND_INST));       /* (0.5.8: the slots as the state's controls; sent after the restore) */
    for (int l = 0; l < GEN_NLANES; l++) {      /* (0.6.2: the state's locks, this copy's from now on) */
        __atomic_store_n(&s->lock_on[l], s->pend_vals[F_LOCK_ON0 + l] & 0xFFFF, __ATOMIC_RELAXED);
        __atomic_store_n(&s->lock_off[l], s->pend_vals[F_LOCK_OFF0 + l] & 0xFFFF, __ATOMIC_RELAXED);
    }
    {   /* 0.6.9: 0.6.2-0.6.8 saved the engine's locks, which stay empty while Source = Test, so a grid set then was
         * saved only in the shown lane's On / Out parameters: take that lane from them when the locks are empty */
        const int lane = par_get(s, P_GRID_LANE) % GEN_NLANES;
        int on = 0, off = 0, seen = 0;
        for (int st = 0; st < 16; st++) {
            seen |= saw_par[P_GON0 + st] | saw_par[P_GOFF0 + st];
            on |= par_get(s, P_GON0 + st) ? 1 << st : 0;
            off |= par_get(s, P_GOFF0 + st) ? 1 << st : 0;
        }
        if (seen && (on || off) && !s->lock_on[lane] && !s->lock_off[lane]) {
            __atomic_store_n(&s->lock_on[lane], on, __ATOMIC_RELAXED);
            __atomic_store_n(&s->lock_off[lane], off & ~on, __ATOMIC_RELAXED);
            s->pend_vals[F_LOCK_ON0 + lane] = on;
            s->pend_vals[F_LOCK_OFF0 + lane] = off & ~on;
        }
    }
    grid_load(s, par_get(s, P_GRID_LANE));
    rep_sync(s);                                /* (0.5.9: the host has the state it gave) */
    if (!saw_on)                    /* (0.5.5: a state from before the parts' own parameters: its parts, exactly) */
        for (int p = 0; p < GEN_NPARTS; p++)
            par_set(s, P_ON0 + p, s->pend_vals[F_PART(p, PF_ON)] == 1);
    __atomic_store_n(&s->pend_flag, 1, __ATOMIC_RELEASE);
}

/* A built-in program: its style; an app preset (0.5.0): its settings, on the audio thread from the table read at
 * load (nothing is read or parsed here: the host may call this on its audio thread). 0 changes nothing; picking
 * the program already chosen does nothing either, so a project that reselects its program after restoring its
 * state keeps that state. */
static void set_program(Inst *s, int idx)
{
    st_set(s, S_PROG_ASKED, idx);
    if (idx < 0 || idx >= prog_count(s) || idx == s->program)
        return;
    note_change(s, NPAR, s->program, idx);      /* (0.10.7) */
    s->program = idx;
    st_inc(s, S_PROG_SET);
    if (idx == 0)
        return;
    if (idx >= NPROG) {
        /* 0.5.1: the page shows the preset at once (hosts read the parameters again after a program change); the
         * audio thread sets the same values when it loads the preset. -1 while the page is being set: the audio
         * thread neither loads the preset nor sends the page's changes until it is done. */
        __atomic_store_n(&s->prog_req, -1, __ATOMIC_RELEASE);
        const ps_slot *ps = &s->presets->slot[idx - NPROG];
        unsigned on = 0, on_has = 0, dev_has = 0;
        int dev[GEN_NPARTS] = { 0 };
        for (int k = 0; k < ps->n; k++) {
            const int id = ps->id[k];
            int par, pk;
            for (int p = 0; p < GEN_NPARTS; p++)
                if (id == F_PART(p, PF_DEV)) {
                    dev_has |= 1u << p;
                    dev[p] = ps->val[k];
                }
            if (id >= F_LOCK_ON0 && id <= F_LOCK_LAST)   /* (0.6.2: a slot's grid locks, this copy's now) */
                __atomic_store_n(id < F_LOCK_OFF0 ? &s->lock_on[id - F_LOCK_ON0] : &s->lock_off[id - F_LOCK_OFF0],
                                 ps->val[k] & 0xFFFF, __ATOMIC_RELAXED);
            for (int p = 0; p < GEN_NPARTS; p++)
                if (id == F_PART(p, PF_ON)) {
                    on_has |= 1u << p;
                    on |= (unsigned)(ps->val[k] == 1) << p;
                }
            if (id >= 0 && id < F_COUNT && g_by_par[id] && !not_saved(id) && par_for(id, ps->val[k], &par, &pk))
                par_set(s, par, pk);
        }
        if (on_has) {
            const unsigned mask = (on & on_has) | (on_mask(s) & ~on_has);
            set_on_mask(s, mask);
            par_set(s, P_BAND, best_band(mask));
        }
        for (int p = 0; p < GEN_NPARTS; p++) {   /* (0.5.7: a slot's device as the instrument with it, on its channel) */
            if (!(dev_has >> p & 1u))
                continue;
            int best = -1;
            for (int i = 0; i < NINST; i++)
                if (INST[i].dev == dev[p] && (best < 0 || INST[i].chan == par_get(s, P_CH_DRUMS + p) + 1))
                    best = i;
            if (best >= 0)
                par_set(s, P_INST0 + p, best);
        }
        genre_follow(s, par_get(s, P_STYLES));
        grid_load(s, par_get(s, P_GRID_LANE));
        rep_sync(s);                            /* (0.5.9: hosts read the parameters again after a program change) */
        __atomic_store_n(&s->prog_req, idx, __ATOMIC_RELEASE);
        return;
    }
    for (int st = 0; st < GEN_NSTYLES; st++)
        if (!strcmp(gen_style_short(st), PROGRAMS[idx])) {
            par_set(s, P_STYLES, st);
            genre_follow(s, st);
            rep_sync(s);
            break;
        }
}

/* ---- dispatcher (UI thread) ---- */

static intptr_t dispatcher(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    Inst *s = self(e);
    if (!s)
        return 0;
    switch (op) {
    case effOpen:
        /* the MPC calls open twice; the second does nothing */
        out_open(&s->out, "GEN-1 Test", PORT_NAME);
        if (br_claim(s)) {        /* GEN-1's engine: one copy (another takes it over when this one closes) */
            __atomic_store_n(&s->owner, 1, __ATOMIC_RELEASE);
            __atomic_store_n(&s->fresh, 1, __ATOMIC_RELEASE);   /* (its own state, not the last owner's) */
        }
        if (!s->thread_on && pthread_create(&s->thread, NULL, worker, s) == 0)
            s->thread_on = 1;
        return 0;
    case effClose:
        if (s->thread_on) {
            __atomic_store_n(&s->stop, 1, __ATOMIC_RELAXED);
            pthread_join(s->thread, NULL);
            s->thread_on = 0;
        }
        all_off_now(s);
        out_close(&s->out);
        __atomic_store_n(&s->owner, 0, __ATOMIC_RELEASE);
        br_release(s);
        e->object = NULL;
        free(s->chunk);
        free(s->presets);
        free(s);
        return 0;
    case effSetSampleRate:
        if (opt >= 1000.0f && opt <= 1e6f)  /* (0.4.5: a rate a host could mean; 0, NaN or 10^30 kept out) */
            s->sr = opt;
        return 0;
    case effMainsChanged:
        if (!val)
            all_off_now(s); /* suspend: nothing may stay held */
        return 0;
    case effSetProgram: set_program(s, (int)val); return 0;
    case effGetProgram: return s->program;
    case effGetProgramName: copy_str(ptr, prog_name(s, s->program)); return 0;
    case effGetProgramNameIndexed:
        if (idx < 0 || idx >= prog_count(s))
            return 0;
        copy_str(ptr, prog_name(s, idx));
        return 1;
    case effGetChunk:
        return ptr ? get_chunk(s, (void **)ptr) : 0;
    case effSetChunk:
        set_chunk(s, (const char *)ptr, val);
        return 1;
    case effGetParamLabel: copy_str(ptr, ""); return 0;
    case effGetParamName:
        if (idx >= 0 && idx < NPAR)
            copy_str(ptr, PAR_NAME[idx]);
        return 0;
    case effGetParamDisplay:
        if (idx >= 0 && idx < NPAR && ptr)
            param_text(s, idx, (char *)ptr);
        return 0;
    case effCanBeAutomated: return idx >= 0 && idx < NPAR && idx != P_STATUS;
    case effProcessEvents: {
        /* 0.5.3: the pads of the plugin's own track, from "Pads from" up: the first held = Hold fill, the second
         * held = Drop, the third = Panic. Any channel; other notes ignored. The host calls this on its audio thread
         * just before the block. */
        const VstEvents *ev = (const VstEvents *)ptr;
        if (!ev || ev->numEvents <= 0)
            return 1;
        const int base = par_get(s, P_PAD_BASE);
        for (int i = 0; i < ev->numEvents && i < 4096; i++) {
            const VstEvent *v = ev->events[i];
            if (!v || v->type != kVstMidiType)
                continue;
            const VstMidiEvent *m = (const VstMidiEvent *)v;
            const int st = (unsigned char)m->midiData[0] & 0xF0, note = (unsigned char)m->midiData[1] & 127,
                      vel = (unsigned char)m->midiData[2] & 127;
            if (st != 0x90 && st != 0x80)
                continue;
            const int on = st == 0x90 && vel > 0;
            if (is_echo(s, (unsigned char)m->midiData[0] & 15, note, vel, on)) {
                if (on)
                    st_inc(s, S_PAD_ECHO);
                continue;
            }
            if (on) {
                st_inc(s, S_PAD_N);
                st_set(s, S_PAD_LAST, note);
                st_set(s, S_PAD_CH, ((unsigned char)m->midiData[0] & 15) + 1);
            }
            const int pad = note - base;
            if (pad == PAD_HOLD || pad == PAD_DROP || pad == PAD_MUTATE || pad == PAD_SOLO) {   /* while held */
                if (on)
                    __atomic_fetch_or(&s->pad_held, 1 << pad, __ATOMIC_RELAXED);
                else
                    __atomic_fetch_and(&s->pad_held, ~(1 << pad), __ATOMIC_RELAXED);
            } else if (pad == PAD_PANIC) {         /* (on the press; 0.6.7: lit while held) */
                if (on) {
                    __atomic_store_n(&s->pad_panic, 1, __ATOMIC_RELAXED);
                    __atomic_fetch_or(&s->pad_held, 1 << PAD_PANIC, __ATOMIC_RELAXED);
                } else {
                    __atomic_fetch_and(&s->pad_held, ~(1 << PAD_PANIC), __ATOMIC_RELAXED);
                }
            } else if (pad == PAD_SEED && on) {
                __atomic_store_n(&s->pad_seed, 1, __ATOMIC_RELAXED);
            } else if ((pad == PAD_PREV || pad == PAD_NEXT) && on) {
                __atomic_fetch_add(&s->pad_style, pad == PAD_NEXT ? 1 : -1, __ATOMIC_RELAXED);
            } else if (pad >= PAD_PART0 && pad < PAD_COUNT) {
                /* a part: muted while held, or soloed if Solo (A08) is held when it is pressed */
                const int bit = 1 << PAD_PARTS[pad - PAD_PART0];
                if (on && (__atomic_load_n(&s->pad_held, __ATOMIC_RELAXED) >> PAD_SOLO & 1))
                    __atomic_fetch_or(&s->pad_solo, bit, __ATOMIC_RELAXED);
                else if (on)
                    __atomic_fetch_or(&s->pad_mute, bit, __ATOMIC_RELAXED);
                else {
                    __atomic_fetch_and(&s->pad_mute, ~bit, __ATOMIC_RELAXED);
                    __atomic_fetch_and(&s->pad_solo, ~bit, __ATOMIC_RELAXED);
                }
            }
        }
        return 1;
    }
    case effGetPlugCategory: return kPlugCategSynth;
    case effGetEffectName: copy_str(ptr, PT_NAME); return 1;
    case effGetProductString: copy_str(ptr, PT_NAME); return 1;
    case effGetVendorString: copy_str(ptr, PT_VENDOR); return 1;
    case effGetVendorVersion: return PT_VERSION;
    case effGetVstVersion: return 2400;
    case effCanDo: {
        const char *q = (const char *)ptr;
        if (!q)
            return 0;
        if (!strcmp(q, "receiveVstEvents") || !strcmp(q, "receiveVstMidiEvent") || !strcmp(q, "receiveVstTimeInfo"))
            return 1;
        if (!strcmp(q, "sendVstEvents") || !strcmp(q, "sendVstMidiEvent") || !strcmp(q, "bypass") ||
            !strcmp(q, "offline"))
            return -1;
        return 0;
    }
    default:
        return 0;
    }
}

__attribute__((visibility("default"))) AEffect *VSTPluginMain(audioMasterCallback master)
{
    if (!master)
        return NULL;
    Inst *s = (Inst *)calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->master = master;
    s->sr = 44100.0;
    for (int i = 0; i < NPAR; i++)
        s->par[i] = PAR_DEF[i];
    br_open();
    static int ready;
    if (!ready) {               /* steps, ranges and defaults, once, before any copy plays */
        ready = 1;
        for (int i = 0; i < NPAR; i++)
            g_steps[i] = PAR_STEPS[i] > 0 ? PAR_STEPS[i] : 2;
        g_steps[P_PAD_BASE] = 128;              /* (0.5.3: a note) */
        for (int st = 0; st < GEN_NSTYLES; st++) {   /* (0.5.7: each genre's styles, in the app's order) */
            const int c = gen_style_cat(st) % GEN_NCATS;
            g_style_pos[st] = g_cat_n[c];
            g_cat_style[c][g_cat_n[c]++] = (uint8_t)st;
        }
        g_steps[P_GENRE] = GEN_NCATS;
        for (int c = 0; c < GEN_NCATS; c++) {     /* (0.10.0: a genre's first 89 only; the enum's later ones come after) */
            int n89 = 0;
            for (int j = 0; j < g_cat_n[c]; j++)
                n89 += g_cat_style[c][j] < OLD_NSTYLES;
            g_steps[P_GSTYLE0 + c] = n89 + 1;
        }
        g_steps[P_STYLES] = STYLE_STEPS;
        int ours[ENG_NINST], n = 0;              /* (each of the core's instruments' place here, -1 the app's own) */
        for (int j = 0; j < ENG_NINST; j++) {   /* (0.6.6: the core's instrument list; 0.8.1: the app's own left out) */
            ours[j] = -1;
            if (eng_inst_info(j, II_APP) || n >= NINST)
                continue;
            INST[n].key = eng_inst_str(j, IS_KEY);
            INST[n].name = eng_inst_str(j, IS_SHORT);
            INST[n].dev = (uint8_t)eng_inst_info(j, II_DEV);
            INST[n].chan = (uint8_t)eng_inst_info(j, II_CHAN);
            ours[j] = n++;
        }
        for (int p = 0; p < GEN_NPARTS; p++) {
            const int d = eng_inst_part(p);
            INST_DEFAULT[p] = (uint8_t)(d >= 0 && d < ENG_NINST && ours[d] >= 0 ? ours[d] : 0);
            g_steps[P_INST0 + p] = NINST;
        }
        g_steps[P_SND_INST] = NINST;            /* (0.5.8: the controls of each instrument, from its profile) */
        g_steps[P_GRID_LANE] = GEN_NLANES;      /* (0.6.2) */
        for (int c = 0; c < NSND; c++)
            g_steps[P_SND0 + c] = 128;
        for (int i = 0; i < NINST; i++) {
            const int pr = eng_prof_find(INST[i].key);
            /* (the Tanzbaer's page is its offsets, Tz ..: its style sets its sound and the key its tunings) */
            const int nc = pr < 0 || INST[i].dev == DV_TANZBAR ? 0 : eng_prof_info(pr, PI_NCC);
            int c = 0;
            /* (0.10.4: the controls only the app has are left out; the saved values go by the place in this list, so
             * the others keep theirs) */
            for (int j = 0; j < nc && c < NSND; j++) {
                const int lo = eng_prof_cc(pr, j, PC_LO), hi = eng_prof_cc(pr, j, PC_HI);
                if (eng_prof_cc(pr, j, PC_APP) == 1)
                    continue;
                g_snd[i][c].kind = (int8_t)eng_prof_cc(pr, j, PC_KIND);
                g_snd[i][c].num = (uint8_t)(eng_prof_cc(pr, j, PC_NUM) & 127);
                g_snd[i][c].lo = (uint8_t)(lo < 0 ? 0 : lo > 127 ? 127 : lo);
                g_snd[i][c].hi = (uint8_t)(hi < lo ? g_snd[i][c].lo : hi > 127 ? 127 : hi);
                g_snd[i][c].def = (int16_t)eng_prof_cc(pr, j, PC_DEF);
                g_snd[i][c].name = eng_prof_str(pr, PS_CC_NAME, j);
                g_snd[i][c].opts = eng_prof_str(pr, PS_CC_OPTIONS, j);
                c++;
            }
            g_snd_n[i] = (uint8_t)c;
        }
        for (int i = 0; i < NEMAP; i++) {
            int lo, hi;
            br_range(EMAP[i].id, &lo, &hi);
            g_lo[EMAP[i].par] = lo;
            g_steps[EMAP[i].par] = hi > lo ? hi - lo + 1 : 1;
        }
        for (int id = 0; id < F_COUNT; id++)
            g_def[id] = br_default(id);
        g_by_par[F_STYLE] = g_by_par[F_ROOT] = g_by_par[F_MINOR] = g_by_par[F_SEED] = 1;
        for (int p = 0; p < GEN_NPARTS; p++)
            g_by_par[F_PART(p, PF_ON)] = 1;
        for (int i = 0; i < NEMAP; i++)
            g_by_par[EMAP[i].id] = 1;
    }
    for (int i = 0; i < NEMAP; i++)
        s->par[EMAP[i].par] = g_def[EMAP[i].id] - g_lo[EMAP[i].par];
    for (unsigned i = 0; i < sizeof RIG_CHAN / sizeof *RIG_CHAN; i++)
        s->par[RIG_CHAN[i].par] = RIG_CHAN[i].chan - 1;
    s->mute_sent = s->solo_sent = -1;
    for (int p = 0; p < GEN_NPARTS; p++)        /* (0.5.7: the app's pairing; the channels already match it) */
        s->par[P_INST0 + p] = INST_DEFAULT[p];
    s->genre_style = -1;
    memset(s->snd, 0xFF, sizeof s->snd);        /* (0.5.8: nothing set, nothing sent) */
    snd_load(s, s->par[P_SND_INST]);
    {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        s->load_us = ts_us(&t);                 /* (0.10.7) */
        s->rng = (uint32_t)t.tv_nsec * 2654435761u ^ (uint32_t)(uintptr_t)s;
        if (!s->rng)
            s->rng = 0x9E3779B9u;
    }
    s->par[P_PAD_BASE] = 24;    /* (0.5.3: C0, where a plugin track's pads start on the MPC by default: pad A1) */
    s->par[P_SIM_CH] = 10;      /* (0.5.4: a channel nothing in the rig uses; notes 0 and 1: a CV track's A01, A02) */
    s->par[P_SIM1_NOTE] = 0;
    s->par[P_SIM2_NOTE] = 1;
    s->par[P_DSET] = DS_ALL;    /* (0.5.5: the Simmons has a channel of its own here, so All is safe; Grumo 2026-12-08) */
    for (int p = 0; p < GEN_NPARTS; p++)                  /* (0.5.5: the parts as the default Band plays them) */
        s->par[P_ON0 + p] = (int)(BAND_PARTS[s->par[P_BAND] % 5] >> p & 1u);
    for (int i = 0; i < NPAR; i++)
        s->applied[i] = -1;
    s->par[P_STYLES] = g_def[F_STYLE];      /* (cached: reading a default touches the engine, which may be playing) */
    s->par[P_KEY] = g_def[F_ROOT];
    s->par[P_SCALE] = g_def[F_MINOR] ? 0 : 1;
    s->par[P_SEED] = g_def[F_SEED] % 10000;
    genre_follow(s, s->par[P_STYLES]);      /* (0.5.7) */
    if (!g_pdef_ok) {
        g_pdef_ok = 1;
        memcpy(g_pdef, s->par, sizeof g_pdef);
    }
    memcpy(s->rep, s->par, sizeof s->rep);      /* (0.5.9: the defaults are the host's too) */
    xp_reset(&s->xp);
    tp_reset(&s->tp);
    out_init(&s->out);
    find_report_path(s);
    if (g_preset_dir)
        snprintf(s->preset_dir, sizeof s->preset_dir, "%s", g_preset_dir);
    if ((s->presets = (PresetTable *)calloc(1, sizeof *s->presets)))
        s->presets->n = ps_scan(s->preset_dir, br_find, s->presets->slot, UPS_MAX);

    AEffect *e = &s->fx;
    e->magic = kEffectMagic;
    e->dispatcher = dispatcher;
    e->process = process_acc;
    e->setParameter = set_parameter;
    e->getParameter = get_parameter;
    e->numPrograms = prog_count(s);
    e->numParams = NPAR;
    e->numInputs = 0;
    e->numOutputs = 2;
    e->flags = effFlagsCanReplacing | effFlagsProgramChunks | effFlagsIsSynth;
    e->ioRatio = 1.0f;
    e->object = s;
    e->uniqueID = PT_UID;
    e->version = PT_VERSION;
    e->processReplacing = process_replacing;
    return e;
}
