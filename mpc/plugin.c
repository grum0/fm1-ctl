/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin, test build (work-order item 10.1): "GEN-1 Port Test".
 *
 * A VST2 instrument for MPC OS 3.10.1+ (32-bit ARM on the Live II). MPC OS drops a plugin's VST MIDI output,
 * so, following Open MPC's route (poc/midiport.c in open-mpc/mpc-vst-plugins, MIT, (c) 2026 sd88me), the plugin
 * opens its own ALSA sequencer client, "GEN-1 Test", with five output ports: "All" (every part) and "A".."D"
 * (one part each, for the "4 ports" routing). The MPC picks them up as MIDI inputs any track can use.
 *
 * It plays the fixed pattern of testpat.c from the MPC's transport (xport.c), on four channels set by
 * parameters, and a quiet blip on its own audio at each kick, so its timing can be heard against the MPC.
 * Incoming MIDI is ignored (no echo, so no feedback loop through the port).
 *
 * Real-time path (processReplacing): no allocation, no locks, no logging, no file I/O. ALSA is opened
 * non-blocking, so a full output buffer drops the event (counted, shown by the Status parameter) instead of
 * waiting. Events go out at the block's start (snd_seq_event_output_direct), so timing is to one block; the
 * timestamped queue is item 10.2.
 *
 * The VST2 declarations below are written for this file from the published ABI layout (as Open MPC's and
 * Akai's MIT-licensed SDK headers also do); no Steinberg header is used. */
#include <alsa/asoundlib.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

enum {
    kEffectMagic = 0x56737450,                       /* 'VstP' */
    effFlagsCanReplacing = 1 << 4, effFlagsIsSynth = 1 << 8,
    effOpen = 0, effClose = 1, effSetProgram = 2, effGetProgram = 3, effGetProgramName = 5,
    effGetParamLabel = 6, effGetParamDisplay = 7, effGetParamName = 8, effSetSampleRate = 10,
    effMainsChanged = 12, effProcessEvents = 25, effCanBeAutomated = 26, effGetProgramNameIndexed = 29,
    effGetPlugCategory = 35, effGetEffectName = 45, effGetVendorString = 47, effGetProductString = 48,
    effGetVendorVersion = 49, effCanDo = 51, effGetVstVersion = 58,
    kPlugCategSynth = 2,
    audioMasterGetTime = 7,
    kVstTransportPlaying = 1 << 1, kVstTransportCycleActive = 1 << 2,
    kVstPpqPosValid = 1 << 9, kVstTempoValid = 1 << 10, kVstCyclePosValid = 1 << 12
};

/* ---- identity: must match plugin.json and the folder name "grumo - VST - GEN-1 Port Test" ---- */

#define PT_NAME "GEN-1 Port Test"
#define PT_VENDOR "grumo"
#define PT_UID (('G' << 24) | ('1' << 16) | ('P' << 8) | 'T')
#ifndef PT_VERSION
#define PT_VERSION 100 /* 0.1.0; build.sh passes the real one */
#endif

/* ---- parameters ---- */

enum { P_BLIP, P_ROUTING, P_CH_A, P_CH_B, P_CH_C, P_CH_D, P_PARTS, P_STATUS, NPAR };

static const char *const PAR_NAME[NPAR] = {
    "Blip", "Routing", "Part A ch", "Part B ch", "Part C ch", "Part D ch", "Parts", "Status"
};
static const int PAR_STEPS[NPAR] = { 3, 2, 16, 16, 16, 16, 5, 1 };
/* Defaults: blip low, one port, Grumo's rig (Tanzbaer Lite 4, MB-33 12, Monologue 3, JV-1010 part 1 13). */
static const int PAR_DEF[NPAR] = { 1, 0, 3, 11, 2, 12, 0, 0 };
static const char *const BLIP_TXT[3] = { "Off", "Low", "High" };
static const char *const ROUTE_TXT[2] = { "1 port", "4 ports" };
static const char *const PARTS_TXT[5] = { "All", "A", "B", "C", "D" };
static const char *const PORT_NAME[5] = { "All", "A", "B", "C", "D" };

#define MAX_EV 128
#define STR_MAX 24 /* never write more than this (+NUL) into a host string buffer; the SDK allows 32 */

typedef struct {
    AEffect fx;
    audioMasterCallback master;
    double sr;
    int par[NPAR];              /* choice indices; written by the host's threads, read by the audio thread */
    xp_state xp;
    tp_state tp;
    snd_seq_t *seq;
    int port[5];
    unsigned long sent, failed, dropped;  /* written by the audio thread only */
    float env, phase;           /* blip */
    tp_ev ev[MAX_EV];
} Inst;

static Inst *self(AEffect *e) { return (Inst *)e->object; }
static int par_get(const Inst *s, int i) { return __atomic_load_n(&s->par[i], __ATOMIC_RELAXED); }
static void par_set(Inst *s, int i, int v) { __atomic_store_n(&s->par[i], v, __ATOMIC_RELAXED); }
static unsigned long count_get(const unsigned long *c) { return __atomic_load_n(c, __ATOMIC_RELAXED); }
static void count_add(unsigned long *c, unsigned long n)
{
    __atomic_store_n(c, __atomic_load_n(c, __ATOMIC_RELAXED) + n, __ATOMIC_RELAXED);
}

static void copy_str(void *dst, const char *src)
{
    if (dst)
        snprintf((char *)dst, STR_MAX + 1, "%s", src);
}

/* ---- ALSA ---- */

static void alsa_open(Inst *s)
{
    if (s->seq)
        return;
    if (snd_seq_open(&s->seq, "default", SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK) < 0) {
        s->seq = NULL;
        return;
    }
    snd_seq_set_client_name(s->seq, "GEN-1 Test");
    for (int i = 0; i < 5; i++)
        s->port[i] = snd_seq_create_simple_port(s->seq, PORT_NAME[i],
                                                SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                                SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
}

static void send_ev(Inst *s, const tp_ev *v)
{
    if (!s->seq || v->port > 4 || s->port[v->port] < 0) {
        count_add(&s->failed, 1);
        return;
    }
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, s->port[v->port]);
    snd_seq_ev_set_subs(&ev);
    snd_seq_ev_set_direct(&ev);
    if ((v->st & 0xF0) == 0x90)
        snd_seq_ev_set_noteon(&ev, v->st & 15, v->note, v->vel);
    else
        snd_seq_ev_set_noteoff(&ev, v->st & 15, v->note, 0);
    if (snd_seq_event_output_direct(s->seq, &ev) >= 0)
        count_add(&s->sent, 1);
    else
        count_add(&s->failed, 1);
}

/* Every held note off, now. For suspend and close (the host has stopped processing by then). */
static void all_off_now(Inst *s)
{
    int n = tp_all_off(&s->tp, 0, s->ev, MAX_EV);
    for (int i = 0; i < n; i++)
        send_ev(s, &s->ev[i]);
    xp_reset(&s->xp);
}

/* ---- audio thread ---- */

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

    tp_cfg c;
    for (int p = 0; p < TP_PARTS; p++)
        c.chan[p] = par_get(s, P_CH_A + p);
    c.four_ports = par_get(s, P_ROUTING);
    c.only = par_get(s, P_PARTS);

    unsigned long dropped = 0;
    const double ppf = t.tempo > 0.0 ? t.tempo / (60.0 * s->sr) : 1.0;
    int n = (nsp || (flags & XP_CUT))
        ? tp_block(&s->tp, &c, sp, nsp, flags, ppf, frames, s->ev, MAX_EV, &dropped) : 0;
    if (dropped)
        count_add(&s->dropped, dropped);
    for (int i = 0; i < n; i++)
        send_ev(s, &s->ev[i]);

    /* The blip: a short 1.2 kHz tone at each kick of part A. */
    static const float LEVEL[3] = { 0.0f, 0.08f, 0.25f };
    const float level = LEVEL[par_get(s, P_BLIP) % 3];
    const float dphase = (float)(2.0 * 3.14159265358979 * 1200.0 / s->sr);
    const float decay = (float)(1.0 - 1.0 / (0.012 * s->sr));
    int next = 0;
    for (int f = 0; f < frames; f++) {
        for (; next < n && s->ev[next].frame <= f; next++) {
            const tp_ev *v = &s->ev[next];
            if (v->part == 0 && v->note == 36 && (v->st & 0xF0) == 0x90) {
                s->env = 1.0f;
                s->phase = 0.0f;
            }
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
}

static void process_acc(AEffect *e, float **in, float **out, int32_t frames)
{
    process_replacing(e, in, out, frames); /* the MPC never calls the accumulating path */
}

/* ---- parameters (any thread) ---- */

static void set_parameter(AEffect *e, int32_t i, float v)
{
    Inst *s = self(e);
    if (!s || i < 0 || i >= NPAR || i == P_STATUS)
        return;
    int n = PAR_STEPS[i];
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    int k = (int)(v * (float)(n - 1) + 0.5f);
    par_set(s, i, k < 0 ? 0 : k >= n ? n - 1 : k);
}

static float get_parameter(AEffect *e, int32_t i)
{
    Inst *s = self(e);
    if (!s || i < 0 || i >= NPAR || PAR_STEPS[i] < 2)
        return 0.0f;
    return (float)par_get(s, i) / (float)(PAR_STEPS[i] - 1);
}

static void param_text(Inst *s, int i, char *dst)
{
    char b[STR_MAX + 1];
    int k = par_get(s, i);
    switch (i) {
    case P_BLIP: snprintf(b, sizeof b, "%s", BLIP_TXT[k % 3]); break;
    case P_ROUTING: snprintf(b, sizeof b, "%s", ROUTE_TXT[k & 1]); break;
    case P_PARTS: snprintf(b, sizeof b, "%s", PARTS_TXT[k % 5]); break;
    case P_STATUS: {
        unsigned long bad = count_get(&s->failed) + count_get(&s->dropped);
        if (!s->seq)
            snprintf(b, sizeof b, "No ALSA");
        else if (bad)
            snprintf(b, sizeof b, "Lost %lu", bad > 9999 ? 9999UL : bad);
        else
            snprintf(b, sizeof b, "OK");
        break;
    }
    default: snprintf(b, sizeof b, "%d", k + 1); break;
    }
    copy_str(dst, b);
}

/* ---- dispatcher (UI thread) ---- */

static intptr_t dispatcher(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    Inst *s = self(e);
    if (!s)
        return 0;
    switch (op) {
    case effOpen:
        alsa_open(s); /* the MPC calls open twice; the second does nothing */
        return 0;
    case effClose:
        all_off_now(s);
        if (s->seq)
            snd_seq_close(s->seq);
        e->object = NULL;
        free(s);
        return 0;
    case effSetSampleRate:
        if (opt > 0.0f)
            s->sr = opt;
        return 0;
    case effMainsChanged:
        if (!val)
            all_off_now(s); /* suspend: nothing may stay held */
        return 0;
    case effSetProgram: return 0;
    case effGetProgram: return 0;
    case effGetProgramName: copy_str(ptr, "Default"); return 0;
    case effGetProgramNameIndexed:
        if (idx != 0)
            return 0;
        copy_str(ptr, "Default");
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
    case effProcessEvents: return 1; /* incoming MIDI is ignored */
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
    for (int i = 0; i < 5; i++)
        s->port[i] = -1;
    xp_reset(&s->xp);
    tp_reset(&s->tp);

    AEffect *e = &s->fx;
    e->magic = kEffectMagic;
    e->dispatcher = dispatcher;
    e->process = process_acc;
    e->setParameter = set_parameter;
    e->getParameter = get_parameter;
    e->numPrograms = 1;
    e->numParams = NPAR;
    e->numInputs = 0;
    e->numOutputs = 2;
    e->flags = effFlagsCanReplacing | effFlagsIsSynth;
    e->ioRatio = 1.0f;
    e->object = s;
    e->uniqueID = PT_UID;
    e->version = PT_VERSION;
    e->processReplacing = process_replacing;
    return e;
}
