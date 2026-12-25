/* SPDX-License-Identifier: MPL-2.0
 * Ported in part from CTL-1's engine.c, Copyright (C) 2026 Charles Vestal. See gen1_engine.h. */
#include <string.h>
#include "gen1_engine.h"
#include "tanz_data.h"                          /* (generated: tools/tanzbar/make_tanz.py) */
#include "jv_data.h"                            /* (generated: tools/jv1010/make_jv.py) */
#include "sound_data.h"                         /* (generated: tools/sounds/make_sounds.py; 0.7.9) */
typedef struct { const char *name, *section, *options; uint8_t kind, num, lo, hi; int16_t def; uint8_t app; } prof_cc_t;
typedef struct { const char *name; uint8_t note; } prof_drum_t;
typedef struct {
    const char *key, *name, *source;
    uint8_t chan, voices, parts;
    int16_t cutoff;
    uint16_t cc0, ncc, dr0, ndr;
} prof_t;
typedef struct { const char *key, *name, *shrt; uint8_t dev, chan; int8_t prof; uint8_t out, app; } inst_t;   /* 0.7.7; out
                                                                                                  * 0.9.0, app 0.17.0 */
#include "snd.h"                                /* (0.9.0: the built-in kits, SND_*, for the list) */
#include "profile_data.h"                       /* (generated: tools/profiles/make_profiles.py) */
#include "patch_data.h"                         /* (generated: tools/sounds/make_patches.py; 0.26.0) */
#include "field_names.h"                        /* (generated: tools/gen_fields.sh) */

static const uint8_t RATE_TICKS[NRATE] = {24, 12, 8, 6, 4, 3};
#define SEQ_TICKS 6u                     /* a sixteenth */
#define SEQ_GATE 3u
#define MS 1000000LL
#define EXT_LOST_NS (300 * MS)               /* the followed clock counts as gone after this long without a tick */
#define EXT_OUT_DELAY_DEF 5                  /* ms: following, what a tick makes is stamped this long after it arrived */
#define EXT_OUT_DELAY_NS ((int64_t)E.c.out_delay * MS)   /* (finding 8; F_OUT_DELAY sets it, by ear against the MPC) */
#define SONG_NONE 0xFFFFFFFFu

typedef struct { uint8_t steps, hits, rot, note, mute; uint16_t pat; } trk_t;
typedef struct {
    uint16_t tempo;                      /* 40..240 */
    uint8_t clock, keys_chan, vel, human;
    uint8_t arp_on, arp_mode, arp_rate, arp_oct, arp_latch;
    uint8_t seq_ch, out_delay;
    trk_t trk[NTRACKS];
    int8_t tanz_ofs[TANZ_NOFS];          /* 0.4.1: the player's offsets on the style's Tanzbär sound */
    uint8_t quant;                       /* 0.6.0: changes happen now, at the next bar, at the next 4 bars */
    uint8_t macro_latch;                 /* 0.6.3: the macro knob stays where let go */
} ecfg_t;

static struct {
    eng_sink_t sink;
    void *ud;
    int64_t now, t_cur, last_when;       /* the time of the call; of the message being made; of the last one sent */
    ecfg_t c;
    gen_cfg_t g;
    uint8_t running, start_pending, clk_on, ext_lost;   /* ext_lost: the followed clock went quiet, its notes ended */
    int64_t next_sub;                    /* internal clock: when the next subtick sounds */
    uint32_t sub_n;                      /* ... and its number (a tick every fourth) */
    int64_t ext_last, ext_per;           /* external clock: when the last tick came, and the length of a tick */
    uint32_t song_next, song_wait;       /* host-driven and internal clock: the song subtick expected next, and the
                                          * one a locate waits for (SONG_NONE: not playing) */
    uint32_t ticks, seq_tick, seq_step;
    uint8_t seq_note[NTRACKS], seq_left[NTRACKS];
    uint8_t pool[16], npool;
    uint32_t held[4];
    int arp_pos;
    uint8_t arp_note, arp_left;
    uint32_t rnd;
    uint8_t pend_mask;                   /* 0.6.0: changes waiting for their bar line (PEND_ID), their values, the bar */
    int32_t pend_val[6];
    uint32_t pend_at[6];                 /* (0.6.2 review: each its own bar line: Drop's let-go and a change
                                          * at the next 4 bars no longer move each other) */
    uint8_t pend_many, pm_has[F_COUNT];  /* 0.6.1: a preset's settings waiting for their bar line */
    int32_t pm_val[F_COUNT];
    uint32_t pm_bar;                     /* (0.6.2: its own bar line too) */
} E;

static void service(void);
static void cv_pads(void);
/* ------------------------------------------------------------------ output --- */
static void put(const uint8_t *m, int n)         /* the engine's own messages never go out of order */
{
    int64_t t = E.t_cur < E.last_when ? E.last_when : E.t_cur;
    E.last_when = t;
    if (E.sink)
        E.sink(E.ud, t, m, n);
}
static void send3(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint8_t m[3];
    m[0] = (uint8_t)st;
    m[1] = (uint8_t)(d1 & 127u);
    m[2] = (uint8_t)(d2 & 127u);
    put(m, 3);
}
static void send1(uint8_t b) { put(&b, 1); }

/* ---------------------------------------------------------------- settings --- */
uint16_t euclid(int steps, int hits, int rot);   /* (below) */
static const uint8_t TRK_DEFAULT[NTRACKS][4] = {{16, 4, 0, 36}, {16, 2, 4, 37}, {16, 8, 0, 43}, {12, 3, 2, 41}};

uint16_t euclid(int steps, int hits, int rot)    /* hits spread as evenly as possible over steps, turned right by rot */
{
    uint16_t p = 0;
    int i;
    if (steps < 1 || steps > 16)
        return 0;
    if (hits > steps)
        hits = steps;
    for (i = 0; i < steps; i++)
        if ((i * hits) % steps < hits)
            p |= (uint16_t)(1u << ((i + rot) % steps));
    return p;
}

static void ecfg_defaults(void)
{
    int k;
    memset(&E.c, 0, sizeof E.c);
    E.c.tempo = 120;
    E.c.clock = CLK_INT;                 /* (the phone as the clock, silent, until the player picks Follow) */
    E.c.vel = 100;
    E.c.arp_rate = RATE_16;
    E.c.arp_oct = 1;
    E.c.seq_ch = 9;
    E.c.out_delay = EXT_OUT_DELAY_DEF;
    for (k = 0; k < NTRACKS; k++) {
        trk_t *t = &E.c.trk[k];
        t->steps = TRK_DEFAULT[k][0];
        t->hits = TRK_DEFAULT[k][1];
        t->rot = TRK_DEFAULT[k][2];
        t->note = TRK_DEFAULT[k][3];
        t->pat = euclid(t->steps, t->hits, t->rot);
        t->mute = 1;                     /* a track plays once unmuted */
    }
}

void eng_range(int id, int *lo, int *hi)
{
    int l = 0, h = 127;
    if (id >= F_X0) {
        switch (id) {
        case F_HAT_DENS: case F_COUPLE: case F_VOICE: h = 3; break;
        case F_FILL_EVERY: h = 6; break;
        case F_HAT_STRAIGHT: case F_SPACE: h = 100; break;
        case F_SPREAD: l = 1; h = 24; break;
        case F_OUT_DELAY: h = 40; break;
        case F_BELL: h = 1; break;
        case F_POCKET: h = 1; break;
        case F_LOCKS: case F_G_EUCLID: case F_G_OHAT: h = 1; break;
        case F_G_SWING: h = 25; break;
        case F_G_RES: h = 2; break;
        case F_GHOSTS: case F_M_BIAS: case F_M_SHAPE: case F_M_STEPS: case F_M_SHUFFLE: break;
        case F_M_MEMORY: h = 1; break;
        case F_M_LEN: l = 1, h = 16; break;
        case F_M_RHYTHM: case F_ROOM: case F_ST_LEVEL: h = 2; break;
        case F_ST_HOLD: h = 5; break;
        case F_CHOPS: h = 1; break;
        case F_CHOP_CHAN: h = 15; break;
        case F_CHOP_LEN: h = 4; break;
        case F_CHOP_MIX: break;
        case F_LANE_MUTE: case F_LANE_SOLO: h = 32767; break;
        case F_PART_MUTE: case F_PART_SOLO: case F_PLOCK: h = 127; break;
        case F_HOLD_FILL: case F_DROP: h = 1; break;
        case F_MACRO_TGT: case F_QUANT: h = 2; break;
        case F_MACRO_LATCH: h = 1; break;
        case F_MACRO: l = -64, h = 63; break;
        case F_FILL_TYPE: h = 2; break;
        case F_COWB_CHAN: h = 16; break;
        case F_COWB_OCT: l = -3, h = 3; break;
        case F_HAT_LEVEL: l = -50, h = 50; break;
        default:
            if (id >= F_LOCK_ON0 && id < F_LOCK_LAST + 1)
                h = 65535;
            else if (id >= F_JV_VEL0 && id < F_JV_VEL_LAST + 1)
                l = -64, h = 63;
            else if (id >= F_PLOCK_SEED0 && id < F_PLOCK_LAST + 1)
                h = 65535;
            else if (id >= F_COND0 && id < F_COND_LAST + 1)
                h = 16777215;
            else if (id >= F_G_ROT0 && id < F_G_ROT0 + 3)
                h = 31;
            else
            if (id >= F_DENS_GRP0 && id < F_DENS_GRP0 + GEN_NGRP)
                l = -64, h = 63;
            else if (id >= F_G_ACC0 && id < F_G_ACC0 + 3)
                h = 43;
            else if (id >= F_G_LEN0 && id < F_G_LEN0 + 3)
                l = 1, h = 32;
            else if (id >= F_TANZ_OFS0)  /* the Tanzbär offsets */
                l = -127;
            break;                       /* flam, ratchets: 0..127 */
        }
    } else if (id >= F_TRK0) {
        switch ((id - F_TRK0) % 5) {
        case TF_STEPS: l = 1; h = 16; break;
        case TF_HITS: h = 16; break;
        case TF_ROT: h = 15; break;
        case TF_MUTE: h = 1; break;
        default: break;
        }
    } else if (id >= F_PART0) {
        int p = (id - F_PART0) / 8;
        switch ((id - F_PART0) % 8) {
        case PF_ON: h = 1; break;
        case PF_CHAN: h = 15; break;
        case PF_DEV: h = GEN_NDEV - 1; break;
        case PF_VAR: h = 99; break;
        case PF_MODE: h = gen_nmodes(p) - 1; break;
        case PF_OCT: l = -2; h = 2; break;
        default: break;                  /* density, flair: 0..127 */
        }
    } else {
        switch (id) {
        case F_STYLE: h = GEN_NSTYLES - 1; break;
        case F_ROOT: h = 11; break;
        case F_MINOR: case F_PROG: case F_ARP_ON: case F_ARP_LATCH: h = 1; break;
        case F_PHRASE: h = 3; break;
        case F_FEEL: h = 16; break;
        case F_MUTATE: h = 8; break;
        case F_DSET: h = GEN_NDSET - 1; break;
        case F_SEED: h = 65535; break;
        case F_SIM2: h = 2; break;
        case F_SIM_CHAN: h = 16; break;
        case F_BEND: l = 1; h = 12; break;
        case F_MB_XPOSE: l = -24; h = 24; break;
        case F_MB_LO: l = 12; h = 96; break;
        case F_SWING: h = 26; break;
        case F_TEMPO: l = 40; h = 240; break;
        case F_CLOCK: h = NCLK - 1; break;
        case F_KEYS_CHAN: case F_SEQ_CH: h = 15; break;
        case F_VEL: l = 1; break;
        case F_HUMAN: h = 40; break;
        case F_ARP_MODE: h = NARP - 1; break;
        case F_ARP_RATE: h = NRATE - 1; break;
        case F_ARP_OCT: l = 1; h = 3; break;
        default: break;                  /* the rest, and the lanes' notes: 0..127 */
        }
    }
    *lo = l;
    *hi = h;
}

int eng_get(int id)
{
    if (id < 0 || id >= F_COUNT)
        return 0;
    if (id >= F_X0) {
        switch (id) {
        case F_HAT_DENS: return E.g.hat_dens;
        case F_FLAM: return E.g.flam;
        case F_FILL_EVERY: return E.g.fill_every;
        case F_HAT_STRAIGHT: return E.g.hat_straight;
        case F_SPACE: return E.g.space;
        case F_SPREAD: return E.g.spread;
        case F_COUPLE: return E.g.couple;
        case F_VOICE: return E.g.voice;
        case F_OUT_DELAY: return E.c.out_delay;
        case F_BELL: return E.g.bell;
        case F_POCKET: return E.g.pocket;
        case F_LOCKS: return E.g.locks;
        case F_G_EUCLID: return E.g.g_euclid;
        case F_G_SWING: return E.g.g_swing;
        case F_G_RES: return E.g.g_res;
        case F_G_OHAT: return E.g.g_ohat;
        case F_GHOSTS: return E.g.ghosts;
        case F_M_BIAS: return E.g.m_bias;
        case F_M_SHAPE: return E.g.m_shape;
        case F_M_STEPS: return E.g.m_steps;
        case F_M_MEMORY: return E.g.m_memory;
        case F_M_SHUFFLE: return E.g.m_shuffle;
        case F_M_LEN: return E.g.m_len;
        case F_M_RHYTHM: return E.g.m_rhythm;
        case F_ROOM: return E.g.room;
        case F_ST_LEVEL: return E.g.st_level;
        case F_ST_HOLD: return E.g.st_hold;
        case F_CHOPS: return E.g.chops;
        case F_CHOP_CHAN: return E.g.chop_chan;
        case F_CHOP_LEN: return E.g.chop_len;
        case F_CHOP_MIX: return E.g.chop_mix;
        case F_LANE_MUTE: return E.g.lane_mute;
        case F_LANE_SOLO: return E.g.lane_solo;
        case F_PART_MUTE: return E.g.part_mute;
        case F_PART_SOLO: return E.g.part_solo;
        case F_HOLD_FILL: return E.g.hold_fill;
        case F_DROP: return E.g.drop;
        case F_PLOCK: return E.g.plock;
        case F_MACRO_TGT: return E.g.macro_tgt;
        case F_MACRO: return E.g.macro;
        case F_MACRO_LATCH: return E.c.macro_latch;
        case F_QUANT: return E.c.quant;
        case F_FILL_TYPE: return E.g.fill_type;
        case F_COWB_CHAN: return E.g.cowb_chan;
        case F_COWB_OCT: return E.g.cowb_oct;
        case F_HAT_LEVEL: return E.g.hat_level;
        default:
            if (id >= F_JV_VEL0 && id < F_JV_VEL_LAST + 1)
                return E.g.jv_vel[id - F_JV_VEL0];
            if (id >= F_COND0 && id < F_COND_LAST + 1)
                return (int)E.g.cond[(id - F_COND0) / 4][(id - F_COND0) % 4];
            if (id >= F_PLOCK_SEED0 && id < F_PLOCK_EP0)
                return E.g.plock_seed[id - F_PLOCK_SEED0];
            if (id >= F_PLOCK_EP0 && id < F_PLOCK_LAST + 1)
                return E.g.plock_ep[id - F_PLOCK_EP0];
            if (id >= F_LOCK_ON0 && id < F_LOCK_OFF0)
                return E.g.lock_on[id - F_LOCK_ON0];
            if (id >= F_LOCK_OFF0 && id < F_LOCK_LAST + 1)
                return E.g.lock_off[id - F_LOCK_OFF0];
            if (id >= F_G_ROT0 && id < F_G_ROT0 + 3)
                return E.g.g_rot[id - F_G_ROT0];
            if (id >= F_DENS_GRP0 && id < F_DENS_GRP0 + GEN_NGRP)
                return E.g.dens_grp[id - F_DENS_GRP0];
            if (id >= F_G_ACC0 && id < F_G_ACC0 + 3)
                return E.g.g_acc[id - F_G_ACC0];
            if (id >= F_G_LEN0 && id < F_G_LEN0 + 3)
                return E.g.g_len[id - F_G_LEN0];
            return id >= F_TANZ_OFS0 ? E.c.tanz_ofs[id - F_TANZ_OFS0] : E.g.ratchet;
        }
    }
    if (id >= F_TRK0) {
        const trk_t *t = &E.c.trk[(id - F_TRK0) / 5];
        switch ((id - F_TRK0) % 5) {
        case TF_STEPS: return t->steps;
        case TF_HITS: return t->hits;
        case TF_ROT: return t->rot;
        case TF_NOTE: return t->note;
        default: return t->mute;
        }
    }
    if (id >= F_PART0) {
        const gen_part_t *p = &E.g.part[(id - F_PART0) / 8];
        switch ((id - F_PART0) % 8) {
        case PF_ON: return p->on;
        case PF_CHAN: return p->chan;
        case PF_DEV: return p->dev;
        case PF_VAR: return p->var;
        case PF_DENS: return p->dens;
        case PF_FLAIR: return p->flair;
        case PF_MODE: return p->mode;
        default: return p->oct;
        }
    }
    if (id >= F_LANE0)
        return E.g.lane_note[id - F_LANE0];
    switch (id) {
    case F_STYLE: return E.g.style;
    case F_ROOT: return E.g.root;
    case F_MINOR: return E.g.minor;
    case F_PHRASE: return E.g.phrase;
    case F_FEEL: return E.g.feel;
    case F_MUTATE: return E.g.mutate;
    case F_PROG: return E.g.prog;
    case F_DSET: return E.g.dset;
    case F_SEED: return E.g.seed;
    case F_GX: return E.g.gx;
    case F_GY: return E.g.gy;
    case F_CHAOS: return E.g.chaos;
    case F_SIM2: return E.g.sim2;
    case F_SIM_CHAN: return E.g.sim_chan;
    case F_BEND: return E.g.bend;
    case F_MB_XPOSE: return E.g.mb_xpose;
    case F_MB_TUNE: return E.g.mb_tune;
    case F_MB_LO: return E.g.mb_lo;
    case F_SWING: return E.g.swing;
    case F_TEMPO: return E.c.tempo;
    case F_CLOCK: return E.c.clock;
    case F_KEYS_CHAN: return E.c.keys_chan;
    case F_VEL: return E.c.vel;
    case F_HUMAN: return E.c.human;
    case F_ARP_ON: return E.c.arp_on;
    case F_ARP_MODE: return E.c.arp_mode;
    case F_ARP_RATE: return E.c.arp_rate;
    case F_ARP_OCT: return E.c.arp_oct;
    case F_ARP_LATCH: return E.c.arp_latch;
    default: return E.c.seq_ch;
    }
}

/* ---------------------------------------------------------------- arpeggiator --- */
static uint32_t eng_rand(void)
{
    E.rnd ^= E.rnd << 13;
    E.rnd ^= E.rnd >> 17;
    E.rnd ^= E.rnd << 5;
    return E.rnd;
}
static uint32_t eng_vel(void)                    /* the velocity, spread by Humanize */
{
    int v = E.c.vel;
    if (E.c.human)
        v += (int)(eng_rand() % (2u * E.c.human + 1u)) - E.c.human;
    return (uint32_t)(v < 1 ? 1 : v > 127 ? 127 : v);
}
static int arp_seq(uint8_t *out)                 /* the notes in playing order, octaves included */
{
    uint8_t s[16];
    int n = E.npool, i, j, o, k = 0;
    for (i = 0; i < n; i++)
        s[i] = E.pool[i];
    if (E.c.arp_mode != ARP_PLAYED)              /* sorted, low to high */
        for (i = 1; i < n; i++)
            for (j = i; j > 0 && s[j - 1] > s[j]; j--) {
                uint8_t t = s[j];
                s[j] = s[j - 1];
                s[j - 1] = t;
            }
    for (o = 0; o < E.c.arp_oct; o++)
        for (i = 0; i < n; i++)
            if (s[i] + 12 * o < 128)
                out[k++] = (uint8_t)(s[i] + 12 * o);
    return k;
}
static void arp_off(void)
{
    if (E.arp_note != 0xFF) {
        send3(0x80u | E.c.keys_chan, E.arp_note, 0);
        E.arp_note = 0xFF;
    }
}
static void arp_step(void)
{
    uint8_t q[48];
    int n = arp_seq(q), i;
    arp_off();
    if (!n)
        return;
    switch (E.c.arp_mode) {
    case ARP_DOWN: i = n - 1 - E.arp_pos % n; break;
    case ARP_UPDOWN: {                           /* up, then down, the ends once */
        int per = n > 1 ? 2 * n - 2 : 1, p = E.arp_pos % per;
        i = p < n ? p : per - p;
        break;
    }
    case ARP_RANDOM: i = (int)(eng_rand() % (uint32_t)n); break;
    default: i = E.arp_pos % n; break;
    }
    E.arp_pos++;
    E.arp_note = q[i];
    E.arp_left = (uint8_t)(RATE_TICKS[E.c.arp_rate] / 2u);
    send3(0x90u | E.c.keys_chan, q[i], eng_vel());
}
static int held_has(int n) { return (int)(E.held[n >> 5] >> (n & 31) & 1u); }
static int held_any(void) { return (E.held[0] | E.held[1] | E.held[2] | E.held[3]) != 0; }
static void pool_keep_held(void)
{
    int i, k = 0;
    for (i = 0; i < E.npool; i++)
        if (held_has(E.pool[i]))
            E.pool[k++] = E.pool[i];
    E.npool = (uint8_t)k;
}
void eng_arp_press(int n)
{
    int i;
    if (n < 0 || n > 127)
        return;
    if (E.c.arp_latch && !held_any())            /* latched: a new chord replaces the last */
        E.npool = 0;
    if (!held_any() && !E.npool)
        E.arp_pos = 0;
    E.held[n >> 5] |= 1u << (n & 31);
    for (i = 0; i < E.npool && E.pool[i] != n; i++)
        ;
    if (i == E.npool && E.npool < 16)
        E.pool[E.npool++] = (uint8_t)n;
}
void eng_arp_release(int n)
{
    if (n < 0 || n > 127)
        return;
    E.held[n >> 5] &= ~(1u << (n & 31));
    if (!E.c.arp_latch)
        pool_keep_held();
}
void eng_arp_latch_changed(void)
{
    if (!E.c.arp_latch)
        pool_keep_held();
}
static void arp_set(int on)
{
    E.c.arp_on = (uint8_t)on;
    if (!on) {
        arp_off();
        E.npool = 0;
        memset(E.held, 0, sizeof E.held);
    }
}

/* ------------------------------------------------------------------ sequencer --- */
static void seq_offs(void)
{
    int t;
    for (t = 0; t < NTRACKS; t++)
        if (E.seq_note[t] != 0xFF) {
            send3(0x80u | E.c.seq_ch, E.seq_note[t], 0);
            E.seq_note[t] = 0xFF;
        }
}
static void seq_step(void)
{
    int t;
    for (t = 0; t < NTRACKS; t++) {
        const trk_t *k = &E.c.trk[t];
        uint32_t pos = E.seq_step % k->steps;
        if (k->mute || !(k->pat >> pos & 1u))
            continue;
        if (E.seq_note[t] != 0xFF)
            send3(0x80u | E.c.seq_ch, E.seq_note[t], 0);
        E.seq_note[t] = k->note;
        E.seq_left[t] = SEQ_GATE;
        send3(0x90u | E.c.seq_ch, k->note, eng_vel());
    }
    E.seq_step++;
}

/* ----------------------------------------------------------------- the clock --- */
static void gen_out(uint32_t st, uint32_t d1, uint32_t d2) { send3(st, d1, d2); }

static void clock_tick(void)                     /* one 24th of a beat; the generators' first subtick is here */
{
    int t;
    E.ticks++;
    if (E.arp_note != 0xFF && E.arp_left && --E.arp_left == 0)
        arp_off();
    for (t = 0; t < NTRACKS; t++)
        if (E.seq_note[t] != 0xFF && E.seq_left[t] && --E.seq_left[t] == 0) {
            send3(0x80u | E.c.seq_ch, E.seq_note[t], 0);
            E.seq_note[t] = 0xFF;
        }
    if (E.c.arp_on && E.npool) {                 /* on the sequencer's grid (from the start), or the clock's */
        if ((E.running ? E.seq_tick : E.ticks - 1u) % RATE_TICKS[E.c.arp_rate] == 0u)
            arp_step();
    } else if (!E.npool) {
        arp_off();
    }
    if (E.running) {
        gen_subtick();
        if (E.seq_tick % SEQ_TICKS == 0u)
            seq_step();
        E.seq_tick++;
    }
}
static void seq_start(int from_top)
{
    E.song_next = SONG_NONE;                     /* (the subtick code sets it once it plays) */
    if (from_top)
        E.g.g_origin = 0;                        /* (Grids' Reset counts from the top again) */
    if (from_top) {
        E.seq_tick = 0;
        E.seq_step = 0;
        gen_start();
    } else {
        gen_continue();
    }
    E.running = 1;
}
static void seq_stop(void)
{
    E.running = 0;
    E.song_next = SONG_NONE;
    gen_stop();
    seq_offs();
}

/* Every note the engine has sounding ends now: the parts', the arp's and the sequencer's (the transport stays as it is). */
static void notes_off(void)
{
    int p;
    arp_off();
    seq_offs();
    for (p = 0; p < GEN_NPARTS; p++)
        gen_part_off(p);
}

static int64_t sub_ns(void) { return 625000000LL / E.c.tempo; }   /* 96 subticks a quarter note */

/* Locate the song at song subtick pos (0.5.0): on the next sixteenth, as a Song Position Pointer does; the
 * subticks before it stay quiet. From stopped at the top this is a plain Start. */
static void song_locate(uint32_t pos)
{
    uint32_t s16 = (pos + 23u) / 24u;
    E.song_wait = s16 * 24u;
    if (!E.running && s16 == 0u) {
        seq_start(1);
        return;
    }
    arp_off();
    seq_offs();
    E.seq_tick = s16 * SEQ_TICKS;
    E.seq_step = s16;
    E.g.g_origin = 0;                            /* (0.5.4: a locate clears Grids' Reset, as an SPP does) */
    gen_locate(s16);
    if (!E.running)
        seq_start(0);
    service();                                   /* the bar it lands in, ready before it plays */
}

/* One subtick at time t: the one code path for the internal clock and the host-driven render. pos is the song
 * subtick while playing (96 a quarter note), else any count that is a multiple of 4 on the clock's ticks. */
static void subtick_at(int playing, uint32_t pos, int64_t t)
{
    E.t_cur = t;
    if (!playing) {
        if (E.running)
            seq_stop();
        if ((pos & 3u) == 0u)
            clock_tick();                        /* (the arpeggiator keeps its clock) */
        return;
    }
    if (!E.running || pos != E.song_next)
        song_locate(pos);
    E.song_next = pos + 1u;
    if (pos < E.song_wait)
        return;
    if ((pos & 3u) == 0u)
        clock_tick();
    else
        gen_subtick();
}

void eng_render(int playing, uint32_t pos, uint32_t n, int64_t t0, int64_t per_ns)
{
    uint32_t i;
    E.now = t0;
    E.t_cur = t0;
    service();
    for (i = 0; i < n; i++) {
        if (i && (pos + i) % 24u == 0u)
            service();                           /* (a block may hold more than a bar: the next one made in time) */
        subtick_at(playing, pos + i, t0 + (int64_t)i * per_ns);
    }
}

/* ------------------------------------------------------- instrument profiles --- */
/* 0.7.7: the instrument list (instruments.tsv's inst / parts lines, the one list for the app, the core and the MPC
 * plugin). ENG_NINST is the plugin's compile-time size for it. */
_Static_assert(INST_N == ENG_NINST, "gen1_engine.h ENG_NINST: the instrument count of instruments.tsv");
_Static_assert(INST_N_PLUGIN == ENG_NINST_PLUGIN, "gen1_engine.h ENG_NINST_PLUGIN: instruments.tsv's, less its app lines");
_Static_assert(SOUND_NINST == INST_N, "sound_data.h: run tools/sounds/make_sounds.py after instruments.tsv changes");
_Static_assert(sizeof INST_PART_DEFAULT == GEN_NPARTS, "instruments.tsv parts: one per part");
int eng_inst_count(void) { return INST_N; }
int eng_inst_info(int i, int what)
{
    if (i < 0 || i >= INST_N)
        return -1;
    switch (what) {
    case II_DEV: return INST_DATA[i].dev;
    case II_CHAN: return INST_DATA[i].chan;
    case II_PROF: return INST_DATA[i].prof;
    case II_OUT: return INST_DATA[i].out;
    case II_APP: return INST_DATA[i].app;
    default: return -1;
    }
}
int eng_inst_lane(int inst, int lane)
{
    if (lane < 0 || lane >= GEN_NLANES)
        return -1;
    if (inst >= 0 && inst < INST_N && INST_DATA[inst].out == SND_DRUMS && (lane == L_TOMH || lane == L_CONGH))
        return lane == L_TOMH ? SND_NOTE_TOMH : SND_NOTE_CONGH;
    return eng_default(F_LANE0 + lane);
}
const char *eng_inst_str(int i, int what)
{
    if (i < 0 || i >= INST_N)
        return "";
    return what == IS_KEY ? INST_DATA[i].key : what == IS_NAME ? INST_DATA[i].name : what == IS_SHORT ? INST_DATA[i].shrt : "";
}
int eng_inst_part(int part) { return part >= 0 && part < GEN_NPARTS ? INST_PART_DEFAULT[part] : -1; }
int eng_style_inst(int style, int part)
{
    return style >= 0 && style < GEN_NSTYLES && part >= 0 && part < GEN_NPARTS ? SOUND_INST[style][part] : -1;
}

int eng_prof_count(void) { return PROF_N; }
int eng_prof_find(const char *key)
{
    int p;
    for (p = 0; key && p < PROF_N; p++)
        if (!strcmp(PROF[p].key, key))
            return p;
    return -1;
}
int eng_prof_info(int p, int what)
{
    if (p < 0 || p >= PROF_N)
        return -1;
    switch (what) {
    case PI_CHAN: return PROF[p].chan;
    case PI_VOICES: return PROF[p].voices;
    case PI_PARTS: return PROF[p].parts;
    case PI_CUTOFF: return PROF[p].cutoff;
    case PI_NCC: return PROF[p].ncc;
    case PI_NDRUM: return PROF[p].ndr;
    default: return -1;
    }
}
const char *eng_prof_str(int p, int what, int i)
{
    const prof_cc_t *c;
    if (p < 0 || p >= PROF_N)
        return "";
    if (what == PS_KEY)
        return PROF[p].key;
    if (what == PS_NAME)
        return PROF[p].name;
    if (what == PS_SOURCE)
        return PROF[p].source;
    if (what == PS_DRUM_NAME)
        return i >= 0 && i < PROF[p].ndr ? PROF_DRUM[PROF[p].dr0 + i].name : "";
    if (i < 0 || i >= PROF[p].ncc)
        return "";
    c = &PROF_CC[PROF[p].cc0 + i];
    return what == PS_CC_NAME ? c->name : what == PS_CC_SECTION ? c->section : what == PS_CC_OPTIONS ? c->options : "";
}
int eng_prof_cc(int p, int i, int what)
{
    const prof_cc_t *c;
    if (p < 0 || p >= PROF_N)
        return -1;
    if (what == PC_DRUM_NOTE)
        return i >= 0 && i < PROF[p].ndr ? PROF_DRUM[PROF[p].dr0 + i].note : -1;
    if (i < 0 || i >= PROF[p].ncc)
        return -1;
    c = &PROF_CC[PROF[p].cc0 + i];
    switch (what) {
    case PC_KIND: return c->kind;
    case PC_NUM: return c->num;
    case PC_LO: return c->lo;
    case PC_HI: return c->hi;
    case PC_DEF: return c->def;
    case PC_APP: return c->app;
    default: return -1;
    }
}
/* The tempo by CC: the ST-224's effect BPM is CC n for 40..167 (BPM - 40) and CC n + 1 for 168..250 (BPM - 168). */
int eng_prof_tempo(int p, int bpm, int *out, int max)
{
    int i, k = 0;
    bpm = bpm < 40 ? 40 : bpm > 250 ? 250 : bpm;
    for (i = 0; p >= 0 && p < PROF_N && i < PROF[p].ncc && k + 2 <= max; i++) {
        const prof_cc_t *c = &PROF_CC[PROF[p].cc0 + i];
        if (c->kind != PK_TEMPO)
            continue;
        out[k++] = bpm < 168 ? c->num : c->num + 1;
        out[k++] = bpm < 168 ? bpm - 40 : bpm - 168;
    }
    return k;
}

/* ------------------------------------------------------------- MIDI export --- */
typedef struct { eng_xev_t *ev; int n, cap, over; int64_t per; } xcap_t;
static void x_sink(void *ud, int64_t when, const uint8_t *m, int len)
{
    xcap_t *x = (xcap_t *)ud;
    eng_xev_t *e;
    if (len < 1 || m[0] >= 0xF0u)
        return;                                  /* (no clock or transport bytes in a file) */
    if (x->n >= x->cap) {
        x->over = 1;
        return;
    }
    e = &x->ev[x->n++];
    e->tick = (uint32_t)((when < 0 ? 0 : when + x->per / 2) / x->per);
    e->ns = (int32_t)((when < 0 ? 0 : when) - (int64_t)e->tick * x->per);
    e->n = (uint8_t)(len > 3 ? 3 : len);
    memcpy(e->m, m, e->n);
}
typedef struct { uint8_t *b; int n, cap; } xw_t;
static void xb(xw_t *w, unsigned v)
{
    if (w->n < w->cap)
        w->b[w->n] = (uint8_t)v;
    w->n++;
}
static void xvar(xw_t *w, uint32_t v)
{
    uint8_t t[5];
    int k = 0;
    t[k++] = (uint8_t)(v & 0x7Fu);
    while (v >>= 7)
        t[k++] = (uint8_t)(0x80u | (v & 0x7Fu));
    while (k--)
        xb(w, t[k]);
}
static void xbe(xw_t *w, uint32_t v, int k)
{
    while (k--)
        xb(w, (v >> (8 * k)) & 0xFFu);
}
static void xtext(xw_t *w, const char *s)          /* a track name at delta 0 */
{
    uint32_t n = (uint32_t)strlen(s);
    xvar(w, 0);
    xb(w, 0xFF);
    xb(w, 0x03);
    xvar(w, n);
    while (*s)
        xb(w, (uint8_t)*s++);
}
static int xtrack_begin(xw_t *w)
{
    int at;
    xb(w, 'M'), xb(w, 'T'), xb(w, 'r'), xb(w, 'k');
    at = w->n;
    xbe(w, 0, 4);
    return at;
}
static void xtrack_end(xw_t *w, int at, uint32_t delta)
{
    uint32_t len;
    xvar(w, delta);
    xb(w, 0xFF), xb(w, 0x2F), xb(w, 0x00);
    len = (uint32_t)(w->n - at - 4);
    if (at + 4 <= w->cap) {
        w->b[at] = (uint8_t)(len >> 24);
        w->b[at + 1] = (uint8_t)(len >> 16);
        w->b[at + 2] = (uint8_t)(len >> 8);
        w->b[at + 3] = (uint8_t)len;
    }
}
static void x_name(char *o, int cap, int ch)       /* "Drums + Melodic kick (Tanzbar)", or "Channel 5" */
{
    int p, n = 0, first = -1;
    o[0] = 0;
    for (p = 0; p < GEN_NPARTS; p++) {
        const char *s = gen_part_name(p);
        if (!E.g.part[p].on || E.g.part[p].chan != ch)
            continue;
        if (first < 0)
            first = p;
        else if (n < cap - 4)
            o[n++] = ' ', o[n++] = '+', o[n++] = ' ';
        while (*s && n < cap - 1)
            o[n++] = *s++;
    }
    if (first >= 0) {
        const char *d = gen_dev_name(E.g.part[first].dev);
        if (n < cap - 3)
            o[n++] = ' ', o[n++] = '(';
        while (*d && n < cap - 2)
            o[n++] = *d++;
        o[n++] = ')';
        o[n] = 0;
        return;
    }
    o[n++] = 'C', o[n++] = 'h', o[n++] = ' ';
    if (ch + 1 >= 10)
        o[n++] = (char)('0' + (ch + 1) / 10);
    o[n++] = (char)('0' + (ch + 1) % 10);
    o[n] = 0;
}
unsigned eng_export_state_size(void) { return (unsigned)sizeof E + gen_state_size(); }
int eng_export_events(int bars, int from_top, void *state, eng_xev_t *ev, int ev_cap, uint32_t *ticks,
                      int64_t *tick_ns)
{
    xcap_t x;
    uint32_t from, n;
    if (E.running || E.start_pending)
        return ENG_X_PLAYING;
    bars = bars < 1 ? 1 : bars > 64 ? 64 : bars;
    memcpy(state, &E, sizeof E);
    gen_state_save((uint8_t *)state + sizeof E);
    x.ev = ev, x.n = 0, x.cap = ev_cap, x.over = 0, x.per = sub_ns();
    E.sink = x_sink;
    E.ud = &x;
    E.last_when = 0;
    E.npool = 0;                                 /* (the arpeggiator's held keys stay out of the file) */
    E.arp_left = 0;
    memset(E.held, 0, sizeof E.held);
    from = from_top ? 0u : gen_song_bar() * (uint32_t)GEN_BAR;
    n = (uint32_t)bars * (uint32_t)GEN_BAR;
    eng_render(1, from, n, 0, x.per);
    eng_render(0, from + n, 1, (int64_t)n * x.per, x.per);   /* stop: every note ends on the last tick */
    memcpy(&E, state, sizeof E);
    gen_state_load((const uint8_t *)state + sizeof E);
    if (x.over)
        return ENG_X_EVENTS;
    for (int i = 0; i < x.n; i++)
        if (ev[i].tick >= n) {
            ev[i].tick = n;
            ev[i].ns = 0;
        }
    *ticks = n;
    *tick_ns = x.per;
    return x.n;
}

int eng_export(int bars, int from_top, void *state, eng_xev_t *ev, int ev_cap, uint8_t *out, int out_cap,
               const char *const names[16])
{
    xw_t w;
    uint32_t end = 0, used = 0, tempo = E.c.tempo;
    int64_t per = 0;
    int i, ch, at, ntr = 1, st = E.g.style;
    const int nev = eng_export_events(bars, from_top, state, ev, ev_cap, &end, &per);
    char nm[96];
    if (nev < 0)
        return nev;
    for (i = 0; i < nev; i++)
        used |= 1u << (ev[i].m[0] & 15u);
    for (ch = 0; ch < 16; ch++)
        ntr += (used >> ch) & 1u;
    w.b = out, w.n = 0, w.cap = out_cap;
    xb(&w, 'M'), xb(&w, 'T'), xb(&w, 'h'), xb(&w, 'd');
    xbe(&w, 6, 4);
    xbe(&w, 1, 2);
    xbe(&w, (uint32_t)ntr, 2);
    xbe(&w, 96, 2);
    at = xtrack_begin(&w);                       /* the tempo track */
    strcpy(nm, "GEN-1: ");
    strncat(nm, st >= 0 && st < GEN_NSTYLES ? gen_style_name(st) : "", sizeof nm - 8);
    xtext(&w, nm);
    xvar(&w, 0), xb(&w, 0xFF), xb(&w, 0x58), xb(&w, 4), xb(&w, 4), xb(&w, 2), xb(&w, 24), xb(&w, 8);
    xvar(&w, 0), xb(&w, 0xFF), xb(&w, 0x51), xb(&w, 3);
    xbe(&w, 60000000u / (tempo ? tempo : 120u), 3);
    xtrack_end(&w, at, end);
    for (ch = 0; ch < 16; ch++) {
        uint32_t last = 0;
        if (!((used >> ch) & 1u))
            continue;
        at = xtrack_begin(&w);
        if (names && names[ch] && names[ch][0])
            xtext(&w, names[ch]);
        else {
            x_name(nm, (int)sizeof nm, ch);
            xtext(&w, nm);
        }
        for (i = 0; i < nev; i++) {
            int k;
            if ((ev[i].m[0] & 15u) != (unsigned)ch)
                continue;
            xvar(&w, ev[i].tick - last);
            last = ev[i].tick;
            for (k = 0; k < ev[i].n; k++)
                xb(&w, ev[i].m[k]);
        }
        xtrack_end(&w, at, end - last);
    }
    return w.n > out_cap ? ENG_X_SPACE : w.n;
}

int64_t eng_pump(int64_t now)
{
    E.now = now;
    service();                                   /* the main loop's part: the bars the subticks play */
    if (E.c.clock == CLK_EXT) {
        E.clk_on = 0;
        /* no tick for 300 ms (cable out, the MPC gone) with no Stop: note lengths are counted in ticks, so end them here */
        if (E.ext_last && !E.ext_lost && now - E.ext_last > EXT_LOST_NS) {
            E.t_cur = now;
            notes_off();
            E.ext_lost = 1;
        }
        return now + 5 * MS;
    }
    if (!E.clk_on || E.next_sub < now - 100 * MS) {   /* just on, or held up so long that catching up would burst */
        if (!E.clk_on)
            E.sub_n = 0;
        /* (after a stall the count goes on where it was, so the clock's ticks and the generators' subticks stay in
         * step: a tick is every fourth subtick for both) */
        E.clk_on = 1;
        E.next_sub = now + MS;
    }
    while (E.next_sub <= now + ENG_LOOKAHEAD_NS) {
        int start = 0;
        E.t_cur = E.next_sub;
        if ((E.sub_n & 3u) == 0u) {
            if (E.start_pending) {
                E.start_pending = 0;
                start = 1;
                if (E.c.clock == CLK_INT_OUT) {
                    E.t_cur = E.next_sub - MS;   /* Start just before the tick it starts on */
                    send1(0xFA);
                    E.t_cur = E.next_sub;
                }
            }
            if (E.c.clock == CLK_INT_OUT)
                send1(0xF8);
        }
        /* the internal clock is the song's transport: playing from the top on Start, then subtick by subtick */
        if (start)
            subtick_at(1, 0u, E.next_sub);
        else if (E.running && E.song_next != SONG_NONE)
            subtick_at(1, E.song_next, E.next_sub);
        else
            subtick_at(E.running, E.sub_n, E.next_sub);
        E.sub_n++;
        E.next_sub += sub_ns();
    }
    return E.next_sub - ENG_LOOKAHEAD_NS / 2;
}

void eng_midi_clock(uint8_t b, int64_t at)
{
    if (E.c.clock != CLK_EXT)
        return;
    E.now = at;
    E.t_cur = at;
    if (b == 0xF8) {
        int64_t per = at - E.ext_last, nominal = 2500000000LL / E.c.tempo;
        int k;
        if (!E.ext_last || !E.ext_per || per > 150 * MS)   /* the first tick, or after a gap: the tempo's guess */
            E.ext_per = nominal;
        else if (per >= 3 * MS)                  /* otherwise the last ticks' length, smoothed over four; two ticks */
            E.ext_per = (E.ext_per * 3 + per) / 4;   /* closer than 3 ms (one USB packet) keep the last length */
        E.ext_last = at;
        E.ext_lost = 0;
        /* everything this tick makes is stamped a fixed delay after it arrived, the tick's own messages too, so
         * on-tick and in-between notes keep their spacing whatever the receiving delay was */
        E.t_cur = at + EXT_OUT_DELAY_NS;
        clock_tick();
        if (E.running)                           /* the other three subticks, spread over a tick's length */
            for (k = 1; k < 4; k++) {
                E.t_cur = at + EXT_OUT_DELAY_NS + E.ext_per * k / 4;
                gen_subtick();
            }
    } else if (b == 0xFA) {
        seq_start(1);
    } else if (b == 0xFB) {
        seq_start(0);
        service();                               /* the bar it continues in, ready before the next tick */
    } else if (b == 0xFC) {
        seq_stop();
        arp_off();                               /* its note-off would wait for ticks the MPC may not send */
    }
}

/* Song Position Pointer (F2): the MPC was moved to `sixteenths` from the top while stopped; its Continue (FB) plays
 * from there. The bar count, the phrase rules and the sequencer follow. (While running it is taken as a jump.) */
void eng_midi_spp(int sixteenths, int64_t at)
{
    if (E.c.clock != CLK_EXT || sixteenths < 0)
        return;
    E.now = at;
    E.t_cur = at + EXT_OUT_DELAY_NS;
    arp_off();
    seq_offs();
    E.seq_tick = (uint32_t)sixteenths * SEQ_TICKS;
    E.seq_step = (uint32_t)sixteenths;
    E.g.g_origin = 0;                            /* (0.5.4: Grids' Reset follows the MPC's position) */
    gen_locate((uint32_t)sixteenths);
}

/* the cowbell line's tune CC and its value per pitch class (the Tanzbär profile's table; 255: not playable) */
void eng_bell_table(int cc, const uint8_t tab[12])
{
    int i;
    E.g.bell_cc = (uint8_t)(cc & 127);
    for (i = 0; i < 12; i++)
        E.g.bell_tab[i] = tab[i];
}

void eng_play(int on, int64_t now)
{
    E.now = now;
    E.t_cur = now;
    if (on) {
        if (E.c.clock == CLK_EXT)
            seq_start(1);                        /* the parts start; the clock is the other machine's */
        else
            E.start_pending = 1;                 /* on the next tick, so the clock does not stutter */
    } else {
        E.start_pending = 0;
        if (E.c.clock == CLK_INT_OUT)
            send1(0xFC);
        seq_stop();
    }
}

/* ------------------------------------------------------------ the screen's part --- */
void eng_send_now(uint8_t st, uint8_t d1, uint8_t d2, int64_t now)
{
    uint8_t m[3];
    m[0] = st;
    m[1] = d1 & 127u;
    m[2] = d2 & 127u;
    if (E.sink)
        E.sink(E.ud, now, m, (st & 0xF0u) == 0xC0u || (st & 0xF0u) == 0xD0u ? 2 : 3);
}
void eng_send_at(uint8_t st, uint8_t d1, uint8_t d2, int64_t when) { eng_send_now(st, d1, d2, when); }

void eng_part_off(int p, int64_t now)
{
    if (p < 0 || p >= GEN_NPARTS)
        return;
    E.now = now;
    E.t_cur = now;
    gen_part_off(p);
}

void eng_chord_key(int pc, int64_t now)
{
    (void)now;
    gen_chord_key(pc);
}

void eng_panic(int64_t now)
{
    int p, ch;
    uint32_t tanz_chans = 0;
    E.now = now;
    E.t_cur = now;
    arp_off();
    seq_offs();
    for (p = 0; p < GEN_NPARTS; p++)
        gen_part_off(p);
    E.npool = 0;
    memset(E.held, 0, sizeof E.held);
    for (p = 0; p < GEN_NPARTS; p++)
        if (E.g.part[p].dev == DV_TANZBAR)
            tanz_chans |= 1u << E.g.part[p].chan;
    for (p = 0; p < GEN_NPARTS; p++)            /* (0.5.5: nor the ST-224's: it would set every pad's level to 49, */
        if (E.g.part[p].dev == DV_ST224)        /* its pans to the middle, and its effect and reverse off) */
            tanz_chans |= 1u << E.g.part[p].chan;
    if (E.g.chops)
        tanz_chans |= 1u << E.g.chop_chan;
    for (ch = 0; ch < 16; ch++) {                /* and whatever else is sounding, on every channel */
        send3(0xB0u | (uint32_t)ch, 123, 0);     /* all notes off */
        send3(0xB0u | (uint32_t)ch, 120, 0);     /* all sound off */
        if (!(tanz_chans & 1u << ch))           /* reset all controllers (not the Tanzbär's: its sound stays; the */
            send3(0xB0u | (uint32_t)ch, 121, 0); /* app sends the style's values again after a panic) */
        send3(0xE0u | (uint32_t)ch, 0, 64);      /* pitch bend to the middle */
    }
}

/* 0.4.1: the Tanzbär knobs as offsets on the style's sound. The arithmetic lives here (portable core); the app asks
 * for the value to send and for the offset a knob position means. */
static int clamp127(int v) { return v < 0 ? 0 : v > 127 ? 127 : v; }
int eng_tanz_mix(int slot, int base)
{
    if (base < 0)
        return -1;
    if (slot < 0 || slot >= TANZ_NOFS)
        return base;
    return clamp127(base + E.c.tanz_ofs[slot]);
}
int eng_tanz_offset(int slot, int base, int value)
{
    (void)slot;
    return clamp127(value) - base;
}

/* 0.5.0: the rest of the Tanzbär's sound per style and key, moved here from the app (Store.applyTanzSound), so a
 * plugin shell gets it too. The data is the generated tanz_data.h. */
static int style_now(void) { return eng_get(F_STYLE); }
int eng_bell_melodic(int bell_mode)
{
    int st = style_now();
    return bell_mode == BELL_LINE || (bell_mode == BELL_STYLE && st >= 0 && st < GEN_NSTYLES && gen_style_bell(st));
}
int eng_tanz_slot(int cc)
{
    int i;
    for (i = 0; i < TANZ_NOFS; i++)
        if (TANZ_CCS[i] == cc)
            return i;
    return -1;
}
int eng_tanz_base(int slot, int melodic)
{
    int st = style_now();
    if (slot < 0 || slot >= TANZ_NOFS || st < 0 || st >= GEN_NSTYLES)
        return -1;
    if (melodic && TANZ_CCS[slot] == 85)         /* the cowbell's short decay while it plays a line */
        return TANZ_BELL_DECAY[st];
    return TANZ_STYLE[st][slot];
}
/* the pitch nearest the key that the drum can play: the root, else its fifth, fourth, then the key's third */
static int key_tune(const int8_t tab[12])
{
    int i, r = eng_get(F_ROOT), off[4] = {0, 7, 5, 4};
    off[3] = eng_get(F_MINOR) ? 3 : 4;
    for (i = 0; i < 4; i++)
        if (tab[(r + off[i]) % 12] >= 0)
            return tab[(r + off[i]) % 12];
    return -1;
}
int eng_tanz_sound(int kick_key, int melodic, uint8_t *cc, uint8_t *val)
{
    int i, n = 0, st = style_now(), f;
#define TANZ_PUT(c, v) do { int v_ = (v); if (v_ >= 0) { cc[n] = (uint8_t)(c); val[n] = (uint8_t)v_; n++; } } while (0)
    if (st < 0 || st >= GEN_NSTYLES)
        return 0;
    for (i = 0; i < TANZ_NOFS; i++)              /* the style's values with the player's offsets */
        TANZ_PUT(TANZ_CCS[i], eng_tanz_mix(i, eng_tanz_base(i, melodic)));
    TANZ_PUT(TANZ_KICK_CC, kick_key ? key_tune(TANZ_KICK) : TANZ_KICK_STYLE[st]);
    f = TANZ_FOLLOW[st];
    if (f & 1)
        TANZ_PUT(TANZ_TOM_CC, key_tune(TANZ_TOM));
    if (f & 2)
        TANZ_PUT(TANZ_CONGA_CC, key_tune(TANZ_CONGA));
    if (f & 4)
        TANZ_PUT(TANZ_CLAVE_CC, key_tune(TANZ_CLAVE));
    if (!melodic)                                /* (a line tunes it hit by hit) */
        TANZ_PUT(TANZ_BELL_CC, key_tune(TANZ_BELL));
#undef TANZ_PUT
    return n;
}
int eng_style_tempo(int on)
{
    int st = style_now(), lo, hi, t = E.c.tempo;
    if (!on || E.c.clock == CLK_EXT || st < 0 || st >= GEN_NSTYLES)
        return t;
    gen_style_bpm(st, &lo, &hi);
    return t < lo ? lo : t > hi ? hi : t;
}
int eng_lane_note(int lane) { return gen_lane_out(lane); }
void eng_grids_reset(void)
{
    E.g.g_origin = gen_song_bar() + 1u;          /* (a pure function of the bar again from there) */
}
int eng_jv_hint(int style, int out[4])
{
    int i;
    for (i = 0; i < 4; i++)
        out[i] = style >= 0 && style < GEN_NSTYLES ? JV_HINT[style][i] : 0;
    return style >= 0 && style < GEN_NSTYLES;
}
const char *eng_jv_part(int part) { return part >= 0 && part <= 16 ? JV_PART[part] : ""; }
_Static_assert(SH_COUNT == sizeof SOUND_HINT[0] / sizeof SOUND_HINT[0][0], "SH_* and sound_data.h's columns");
const char *eng_sound_hint(int style, int what)
{
    return style >= 0 && style < GEN_NSTYLES && what >= 0 && what < SH_COUNT ? SOUND_HINT[style][what] : "";
}
int eng_style_prog(int style, int part, int kit)
{
    int col;
    if (style < 0 || style >= GEN_NSTYLES)
        return -1;
    if (kit == SND_FM) {                         /* (the guide's chords, lead, and arp / Marble columns) */
        col = part == GP_CHORD ? 0 : part == GP_LEAD ? 1 : part == GP_ARP || part == GP_RAND ? 2 : -1;
        return col < 0 ? -1 : (int)SOUND_FMPROG[style][col] - 1;
    }
    if (kit == SND_JV) {                         /* (0.14.0: the JV-1010 part the hints name; its programs 0-15 are */
        col = part == GP_CHORD ? 0 : part == GP_RAND ? 1 : part == GP_ARP ? 2 : part == GP_LEAD ? 3 : -1;   /* the parts') */
        if (col == 3 && !JV_HINT[style][col])    /* (0.32.0: the JV-1010's performance has no part for it: the built-in */
            return (int)PATCH_JV_LEAD[style] - 1;    /* JV's own flute, horns...) */
        return col < 0 ? -1 : (int)JV_HINT[style][col] - 1;
    }
    return -1;
}

/* 0.26.0, "Settings follow the style" */
_Static_assert(ENG_SOUND_MAX >= PATCH_LEAD_N && ENG_SOUND_MAX >= PATCH_HADES_N, "ENG_SOUND_MAX: a kit's knobs");
int eng_style_sound(int style, int kit, uint8_t *cc, uint8_t *val)
{
    const uint8_t *k, *v;
    int i, n;
    if (style < 0 || style >= GEN_NSTYLES)
        return 0;
    switch (kit) {
    case SND_LEAD: k = PATCH_LEAD_CC, v = PATCH_LEAD[PATCH_STYLE[style][PS_LEAD]], n = PATCH_LEAD_N; break;
    case SND_HADES: k = PATCH_HADES_CC, v = PATCH_HADES[PATCH_STYLE[style][PS_HADES]], n = PATCH_HADES_N; break;
    case SND_BASS: k = PATCH_BASS_CC, v = PATCH_BASS[PATCH_STYLE[style][PS_BASS]], n = PATCH_BASS_N; break;
    case SND_KICK: k = PATCH_KICK_CC, v = PATCH_KICK[PATCH_STYLE[style][PS_KICK]], n = PATCH_KICK_N; break;
    case SND_SAMPLER:
        cc[0] = SND_CC_KIT, val[0] = PATCH_STYLE[style][PS_KIT];
        cc[1] = SND_CC_BREAK, val[1] = PATCH_STYLE[style][PS_BREAK];
        return 2;
    default: return 0;
    }
    for (i = 0; i < n; i++)
        cc[i] = k[i], val[i] = v[i];
    return n;
}
int eng_style_inst_sound(int style, int inst, int lead, uint8_t *cc, uint8_t *val)
{
    const int kit = eng_inst_info(inst, II_OUT);
    int i, n = eng_style_sound(style, kit, cc, val);
    if (style < 0 || style >= GEN_NSTYLES)
        return 0;
    if (kit == SND_FM || kit == SND_JV)
        cc[n] = SND_TRIM, val[n++] = 64;         /* (their programs are the style's, and even: the trim is the lead's alone) */
    for (i = 0; lead && i < n; i++)
        if (cc[i] == SND_TRIM) {
            const int v = val[i] + PATCH_LEAD_LEV[style];
            val[i] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        }
    return n;
}
int eng_style_flair(int style, int part)
{
    return style >= 0 && style < GEN_NSTYLES && part >= 0 && part < PS_FX - PS_FLAIR ? PATCH_STYLE[style][PS_FLAIR + part] : -1;
}
int eng_style_fx(int style, uint8_t *param, uint8_t *val)
{
    static const uint8_t P[] = {SND_MIX_RSIZE, SND_MIX_RLEVEL, SND_MIX_DTIME, SND_MIX_DFB, SND_MIX_DLEVEL};
    int i;
    if (style < 0 || style >= GEN_NSTYLES)
        return 0;
    for (i = 0; i < (int)sizeof P; i++)
        param[i] = P[i], val[i] = PATCH_FX[PATCH_STYLE[style][PS_FX]][i];
    return (int)sizeof P;
}

/* 0.5.1, sound locks: the CC of each lock voice and the style's value for it (with the player's offset), when the
 * drums play on the Tanzbär; no CCs otherwise (other devices once their profiles exist) */
static void locks_profile(void)
{
    static const uint8_t CC[GEN_NLOCK] = {64, 11, 90, 75};   /* kick decay, snare tone, open hat decay, clap decay */
    int k, st = eng_get(F_STYLE), on = E.g.part[GP_DRUMS].dev == DV_TANZBAR && st >= 0 && st < GEN_NSTYLES;
    for (k = 0; k < GEN_NLOCK; k++) {
        int slot = eng_tanz_slot(CC[k]);
        E.g.lock_cc[k] = (uint8_t)(on && slot >= 0 ? CC[k] : 0);
        E.g.lock_base[k] = (uint8_t)(on && slot >= 0 ? eng_tanz_mix(slot, TANZ_STYLE[st][slot]) : 0);
    }
}

/* the Tanzbär profile's cowbell table, as the line needs it (255: a pitch it cannot play) */
static void bell_profile(void)
{
    uint8_t t[12];
    int i;
    for (i = 0; i < 12; i++)
        t[i] = TANZ_BELL[i] < 0 ? 255u : (uint8_t)TANZ_BELL[i];
    eng_bell_table(TANZ_BELL_CC, t);
}
static void set_one(int id, int v, int64_t now);
static void locks_profile(void);
/* 0.6.0: quantised changes. While playing with Changes happen at the next bar or the next 4, a change of style,
 * key or seed waits (and letting go of Drop always waits for the next bar); it is made in the last beat of the bar
 * before its bar line, the bar playing left as it was made, so the next bar is made with it. */
static const int PEND_ID[6] = {F_STYLE, F_ROOT, F_MINOR, F_SEED, F_DROP, F_MACRO};   /* (F_MACRO: back to 0 after the latch) */
static int quant_due(uint32_t at)                /* (stopped: at once; playing: in the last beat before the line) */
{
    uint32_t bar = gen_song_bar();
    return !E.running || bar >= at || (bar + 1u == at && gen_step() >= 12);
}
static void quant_apply(void)
{
    int k, keep, b = E.pend_many && quant_due(E.pm_bar);
    uint8_t a = 0;
    for (k = 0; k < 6; k++)
        if ((E.pend_mask >> k & 1u) && quant_due(E.pend_at[k]))
            a |= (uint8_t)(1u << k);
    if (!a && !b)
        return;
    keep = gen_current_good();
    for (k = 0; k < 6; k++)
        if (a >> k & 1u)
            set_one(PEND_ID[k], E.pend_val[k], E.now);
    E.pend_mask &= (uint8_t)~a;
    if (b) {
        for (k = 0; k < F_COUNT; k++)
            if (E.pm_has[k])
                set_one(k, E.pm_val[k], E.now);
        memset(E.pm_has, 0, sizeof E.pm_has);
        E.pend_many = 0;
    }
    locks_profile();
    if (keep && E.running)
        gen_keep_current();
}
static void service(void)
{
    quant_apply();
    gen_service();
}
void eng_set(int id, int v, int64_t now)
{
    int k;
    if (id == F_MACRO_LATCH && !v && E.running && E.g.macro) {   /* (0.6.3: unlatched: back to 0 at the next bar) */
        E.pend_mask |= 1u << 5;
        E.pend_val[5] = 0;
        E.pend_at[5] = gen_song_bar() + 1u;
    }
    for (k = 0; k < 5 && E.running; k++)
        if (id == PEND_ID[k] && (k == 4 ? !v && E.g.drop : E.c.quant != 0)) {
            uint32_t bar = gen_song_bar();
            E.pend_mask |= (uint8_t)(1u << k);
            E.pend_val[k] = v;
            E.pend_at[k] = k == 4 || E.c.quant == 1 ? bar + 1u : (bar / 4u + 1u) * 4u;
            return;
        }
    if (id >= 0 && id < F_COUNT) {
        for (k = 0; k < 6; k++)
            if (id == PEND_ID[k])
                E.pend_mask &= (uint8_t)~(1u << k);      /* (a change made now replaces one waiting) */
        E.pm_has[id] = 0;                        /* (0.6.2 review: and a slot's waiting value for it) */
    }
    set_one(id, v, now);
    locks_profile();                             /* (the style, its offsets or the drums' device may have changed) */
}
void eng_set_many(const int *ids, const int *vals, int n, int64_t now)
{
    int i;
    if (!E.running) {
        for (i = 0; i < n; i++)
            if (ids[i] >= 0 && ids[i] < F_COUNT)
                set_one(ids[i], vals[i], now);
        locks_profile();
        return;
    }
    for (i = 0; i < n; i++)
        if (ids[i] >= 0 && ids[i] < F_COUNT) {
            E.pm_has[ids[i]] = 1;
            E.pm_val[ids[i]] = vals[i];
        }
    E.pend_many = 1;
    E.pm_bar = E.c.quant == 2 ? (gen_song_bar() / 4u + 1u) * 4u : gen_song_bar() + 1u;
}
int eng_many_waiting(void) { return E.pend_many; }
int eng_next_style(void)
{
    if (E.pend_mask & 1u)
        return E.pend_val[0];
    if (E.pend_many && E.pm_has[F_STYLE])
        return E.pm_val[F_STYLE];
    return E.g.style;
}
const char *eng_field_name(int id) { return id >= 0 && id < F_COUNT ? FIELD_NAMES[id] : ""; }
int eng_field_find(const char *name)
{
    int id;
    for (id = 0; name && id < F_COUNT; id++)
        if (!strcmp(FIELD_NAMES[id], name))
            return id;
    return -1;
}
int eng_default(int id)
{
    static gen_cfg_t g;                          /* (the settings as they are, kept while the defaults are read) */
    static ecfg_t c;
    int v;
    memcpy(&g, &E.g, sizeof g);
    memcpy(&c, &E.c, sizeof c);
    ecfg_defaults();
    gen_defaults(&E.g), cv_pads();
    v = eng_get(id);
    memcpy(&E.g, &g, sizeof g);
    memcpy(&E.c, &c, sizeof c);
    return v;
}
int64_t eng_quant_when(int64_t now)
{
    uint32_t pos;
    int64_t base;
    uint32_t end;
    if ((!E.pend_mask && !E.pend_many) || !E.running)
        return 0;
    pos = gen_song_bar() * (uint32_t)GEN_BAR + gen_subpos();   /* (the next subtick to play) */
    {                                            /* (the first of the waiting bar lines) */
        int k;
        uint32_t first = E.pend_many ? E.pm_bar : 0xFFFFFFFFu;
        for (k = 0; k < 6; k++)
            if ((E.pend_mask >> k & 1u) && E.pend_at[k] < first)
                first = E.pend_at[k];
        end = first * (uint32_t)GEN_BAR;
    }
    if (end < pos)
        end = pos;
    if (E.c.clock == CLK_EXT) {                  /* (0.6.2 review: the MPC's tempo, from its ticks; the next tick
                                                  * plays the next multiple of 4, its delay after it arrives) */
        int64_t per = E.ext_per ? E.ext_per : 2500000000LL / E.c.tempo;
        uint32_t next = (pos + 3u) & ~3u;
        if (end < next)
            end = next;
        base = (E.ext_last ? E.ext_last : now) + per + EXT_OUT_DELAY_NS;
        return base + (int64_t)((end - next) / 4u) * per;
    }
    base = E.clk_on && E.next_sub > now ? E.next_sub : now;
    return base + (int64_t)(end - pos) * sub_ns();
}
int eng_quant_tanz(int kick_key, int melodic, uint8_t *cc, uint8_t *val)
{
    uint8_t st = E.g.style, rt = E.g.root, mi = E.g.minor;
    int n;
    if (!(E.pend_mask & 7u))
        return 0;
    if (E.pend_mask & 1u)
        E.g.style = (uint8_t)E.pend_val[0];
    if (E.pend_mask & 2u)
        E.g.root = (uint8_t)E.pend_val[1];
    if (E.pend_mask & 4u)
        E.g.minor = (uint8_t)E.pend_val[2];
    n = eng_tanz_sound(kick_key, melodic, cc, val);
    E.g.style = st, E.g.root = rt, E.g.minor = mi;
    return n;
}
static void set_one(int id, int v, int64_t now)
{
    int lo, hi;
    if (id < 0 || id >= F_COUNT)
        return;
    eng_range(id, &lo, &hi);
    if (id >= F_TRK0 && id < F_X0) {
        trk_t *t = &E.c.trk[(id - F_TRK0) / 5];
        int f = (id - F_TRK0) % 5;
        if (f == TF_HITS)
            hi = t->steps;
        else if (f == TF_ROT)
            hi = t->steps - 1;
    }
    v = v < lo ? lo : v > hi ? hi : v;
    E.now = now;
    E.t_cur = now;
    if (id >= F_X0) {
        switch (id) {
        case F_HAT_DENS: E.g.hat_dens = (uint8_t)v; break;
        case F_FLAM: E.g.flam = (uint8_t)v; break;
        case F_FILL_EVERY: E.g.fill_every = (uint8_t)v; break;
        case F_HAT_STRAIGHT: E.g.hat_straight = (uint8_t)v; break;
        case F_SPACE: E.g.space = (uint8_t)v; break;
        case F_SPREAD: E.g.spread = (uint8_t)v; break;
        case F_COUPLE: E.g.couple = (uint8_t)v; break;
        case F_VOICE: E.g.voice = (uint8_t)v; break;
        case F_OUT_DELAY: E.c.out_delay = (uint8_t)v; break;
        case F_BELL: E.g.bell = (uint8_t)v; break;
        case F_POCKET: E.g.pocket = (uint8_t)v; break;
        case F_LOCKS: E.g.locks = (uint8_t)v; break;
        case F_G_EUCLID: E.g.g_euclid = (uint8_t)v; break;
        case F_G_SWING: E.g.g_swing = (uint8_t)v; break;
        case F_G_RES: E.g.g_res = (uint8_t)v; break;
        case F_G_OHAT: E.g.g_ohat = (uint8_t)v; break;
        case F_GHOSTS: E.g.ghosts = (uint8_t)v; break;
        case F_M_BIAS: E.g.m_bias = (uint8_t)v; break;
        case F_M_SHAPE: E.g.m_shape = (uint8_t)v; break;
        case F_M_STEPS: E.g.m_steps = (uint8_t)v; break;
        case F_M_MEMORY: E.g.m_memory = (uint8_t)v; break;
        case F_M_SHUFFLE: E.g.m_shuffle = (uint8_t)v; break;
        case F_M_LEN: E.g.m_len = (uint8_t)v; break;
        case F_M_RHYTHM: E.g.m_rhythm = (uint8_t)v; break;
        case F_ROOM: E.g.room = (uint8_t)v; break;
        case F_ST_LEVEL: E.g.st_level = (uint8_t)v; break;
        case F_ST_HOLD: E.g.st_hold = (uint8_t)v; break;
        case F_CHOPS: E.g.chops = (uint8_t)v; break;
        case F_CHOP_CHAN: E.g.chop_chan = (uint8_t)v; break;
        case F_CHOP_LEN: E.g.chop_len = (uint8_t)v; break;
        case F_CHOP_MIX: E.g.chop_mix = (uint8_t)v; break;
        case F_LANE_MUTE: E.g.lane_mute = (uint16_t)v; break;
        case F_LANE_SOLO: E.g.lane_solo = (uint16_t)v; break;
        case F_PART_MUTE: E.g.part_mute = (uint8_t)v; break;
        case F_PART_SOLO: E.g.part_solo = (uint8_t)v; break;
        case F_HOLD_FILL:
            if (v && !E.g.hold_fill) {           /* 0.7.8: where it began, for Fill type Now and Roll */
                E.g.hold_bar = E.running ? gen_song_bar() : 0u;
                E.g.hold_step = (uint8_t)(E.running ? gen_step() + 1 : 0);
            }
            E.g.hold_fill = (uint8_t)v;
            break;
        case F_FILL_TYPE: E.g.fill_type = (uint8_t)v; break;
        case F_COWB_CHAN: E.g.cowb_chan = (uint8_t)v; break;
        case F_COWB_OCT: E.g.cowb_oct = (int8_t)v; break;
        case F_HAT_LEVEL: E.g.hat_level = (int8_t)v; break;
        case F_DROP: E.g.drop = (uint8_t)v; break;
        case F_PLOCK: {                                  /* a part locked now keeps today's seed and epoch */
            int p;
            for (p = 0; p < GEN_NPARTS; p++)
                if ((v >> p & 1) && !(E.g.plock >> p & 1u)) {
                    E.g.plock_seed[p] = E.g.seed;
                    E.g.plock_ep[p] = (uint16_t)gen_epoch_now();
                }
            E.g.plock = (uint8_t)v;
            break;
        }
        case F_MACRO_TGT: E.g.macro_tgt = (uint8_t)v; break;
        case F_MACRO: E.g.macro = (int8_t)v; break;
        case F_MACRO_LATCH:
            E.c.macro_latch = (uint8_t)v;
            if (!v && !E.running)
                E.g.macro = 0;                   /* (stopped: back to 0 at once) */
            break;
        case F_QUANT: E.c.quant = (uint8_t)v; break;
        default:
            if (id >= F_JV_VEL0 && id < F_JV_VEL_LAST + 1)
                E.g.jv_vel[id - F_JV_VEL0] = (int8_t)v;
            else if (id >= F_COND0 && id < F_COND_LAST + 1)
                E.g.cond[(id - F_COND0) / 4][(id - F_COND0) % 4] = (uint32_t)v & 0xFFFFFFu;
            else if (id >= F_PLOCK_SEED0 && id < F_PLOCK_EP0)
                E.g.plock_seed[id - F_PLOCK_SEED0] = (uint16_t)v;
            else if (id >= F_PLOCK_EP0 && id < F_PLOCK_LAST + 1)
                E.g.plock_ep[id - F_PLOCK_EP0] = (uint16_t)v;
            else
            if (id >= F_LOCK_ON0 && id < F_LOCK_OFF0)
                E.g.lock_on[id - F_LOCK_ON0] = (uint16_t)v;
            else if (id >= F_LOCK_OFF0 && id < F_LOCK_LAST + 1)
                E.g.lock_off[id - F_LOCK_OFF0] = (uint16_t)v;
            else if (id >= F_G_ROT0 && id < F_G_ROT0 + 3)
                E.g.g_rot[id - F_G_ROT0] = (uint8_t)v;
            else
            if (id >= F_DENS_GRP0 && id < F_DENS_GRP0 + GEN_NGRP)
                E.g.dens_grp[id - F_DENS_GRP0] = (int8_t)v;
            else if (id >= F_G_ACC0 && id < F_G_ACC0 + 3)
                E.g.g_acc[id - F_G_ACC0] = (uint8_t)v;
            else if (id >= F_G_LEN0 && id < F_G_LEN0 + 3)
                E.g.g_len[id - F_G_LEN0] = (uint8_t)v;
            else if (id >= F_TANZ_OFS0)
                E.c.tanz_ofs[id - F_TANZ_OFS0] = (int8_t)v;
            else
                E.g.ratchet = (uint8_t)v;
            break;
        }
        return;
    }
    if (id >= F_TRK0) {
        trk_t *t = &E.c.trk[(id - F_TRK0) / 5];
        switch ((id - F_TRK0) % 5) {
        case TF_STEPS: t->steps = (uint8_t)v; break;
        case TF_HITS: t->hits = (uint8_t)v; break;
        case TF_ROT: t->rot = (uint8_t)v; break;
        case TF_NOTE: t->note = (uint8_t)v; break;
        default: t->mute = (uint8_t)v; break;
        }
        if (t->hits > t->steps)
            t->hits = t->steps;
        if (t->rot >= t->steps)
            t->rot = (uint8_t)(t->steps - 1u);
        t->pat = euclid(t->steps, t->hits, t->rot);
        return;
    }
    if (id >= F_PART0) {
        int p = (id - F_PART0) / 8;
        gen_part_t *g = &E.g.part[p];
        switch ((id - F_PART0) % 8) {
        case PF_ON: g->on = (uint8_t)v; break;
        case PF_CHAN:
            if (g->chan != v)
                gen_part_off(p);                 /* its notes end on the channel they began on */
            g->chan = (uint8_t)v;
            break;
        case PF_DEV:
            if (g->dev != v)
                gen_part_off(p);
            g->dev = (uint8_t)v;
            break;
        case PF_VAR: g->var = (uint8_t)v; break;
        case PF_DENS: g->dens = (uint8_t)v; break;
        case PF_FLAIR: g->flair = (uint8_t)v; break;
        case PF_MODE: g->mode = (uint8_t)v; break;
        default: g->oct = (int8_t)v; break;
        }
        return;
    }
    if (id >= F_LANE0) {
        E.g.lane_note[id - F_LANE0] = (uint8_t)v;
        return;
    }
    switch (id) {
    case F_STYLE:
        if (gen_style_pump(E.g.style) && !gen_style_pump(v) && E.g.part[GP_CHORD].on)
            send3(0xB0u | E.g.part[GP_CHORD].chan, 11, 127);   /* leaving the pump: the chords' expression back up */
        if (gen_style_sweep(E.g.style) && !gen_style_sweep(v) && E.g.part[GP_CHORD].on) {
            int rest, cc = gen_sweep_cc(&rest);                   /* leaving the sweep: the chords' cutoff back */
            send3(0xB0u | E.g.part[GP_CHORD].chan, (uint8_t)cc, (uint8_t)rest);
        }
        if (gen_style_warble(E.g.style) && !gen_style_warble(v)) {   /* leaving the warble: bends centred */
            if (E.g.part[GP_CHORD].on)
                send3(0xE0u | E.g.part[GP_CHORD].chan, 0, 64);
            if (E.g.part[GP_LEAD].on)
                send3(0xE0u | E.g.part[GP_LEAD].chan, 0, 64);
        }
        if (gen_style_wobble(E.g.style) && !gen_style_wobble(v) && E.g.part[GP_BASS].on) {
            int rest, cc = gen_wobble_cc(&rest);                  /* leaving the wobble: the bass's cutoff back */
            send3(0xB0u | E.g.part[GP_BASS].chan, (uint8_t)cc, (uint8_t)rest);
        }
        E.g.style = (uint8_t)v;
        break;
    case F_ROOT: E.g.root = (uint8_t)v; break;
    case F_MINOR: E.g.minor = (uint8_t)v; break;
    case F_PHRASE: E.g.phrase = (uint8_t)v; break;
    case F_FEEL: E.g.feel = (uint8_t)v; break;
    case F_MUTATE: E.g.mutate = (uint8_t)v; break;
    case F_PROG: E.g.prog = (uint8_t)v; break;
    case F_DSET: E.g.dset = (uint8_t)v; break;
    case F_SEED: E.g.seed = (uint16_t)v; break;
    case F_GX: E.g.gx = (uint8_t)v; break;
    case F_GY: E.g.gy = (uint8_t)v; break;
    case F_CHAOS: E.g.chaos = (uint8_t)v; break;
    case F_SIM2: E.g.sim2 = (uint8_t)v; break;
    case F_SIM_CHAN: E.g.sim_chan = (uint8_t)v; break;
    case F_BEND: E.g.bend = (uint8_t)v; break;
    case F_MB_XPOSE: E.g.mb_xpose = (int8_t)v; break;
    case F_MB_TUNE: E.g.mb_tune = (uint8_t)v; break;
    case F_MB_LO: E.g.mb_lo = (uint8_t)v; break;
    case F_SWING: E.g.swing = (uint8_t)v; break;
    case F_TEMPO: E.c.tempo = (uint16_t)v; break;
    case F_CLOCK:
        if (E.c.clock != v) {                    /* a new clock: stop the transport and end the notes, none wait for it */
            E.now = now;
            E.t_cur = now;
            E.start_pending = 0;
            if (E.running && E.c.clock == CLK_INT_OUT)
                send1(0xFC);
            seq_stop();
            notes_off();
            E.clk_on = 0;
            E.ext_lost = 0;
            E.ext_last = 0;
            E.ext_per = 0;
        }
        E.c.clock = (uint8_t)v;
        break;
    case F_KEYS_CHAN:
        if (E.c.keys_chan != v)
            arp_off();
        E.c.keys_chan = (uint8_t)v;
        break;
    case F_VEL: E.c.vel = (uint8_t)v; break;
    case F_HUMAN: E.c.human = (uint8_t)v; break;
    case F_ARP_ON: arp_set(v); break;
    case F_ARP_MODE: E.c.arp_mode = (uint8_t)v; break;
    case F_ARP_RATE: E.c.arp_rate = (uint8_t)v; break;
    case F_ARP_OCT: E.c.arp_oct = (uint8_t)v; break;
    case F_ARP_LATCH:
        E.c.arp_latch = (uint8_t)v;
        eng_arp_latch_changed();
        break;
    default:
        if (E.c.seq_ch != v)
            seq_offs();
        E.c.seq_ch = (uint8_t)v;
        break;
    }
}

/* The app's own defaults over the generators': the Simmons lanes go to the MPC's CV track, whose pads A01 and A02
 * are notes 0 and 1 (not 36 and 37); Marble's spread is shown as a number (11: what the generators' 0 means) */
static void cv_pads(void)
{
    E.g.lane_note[L_SIM1] = 0;
    E.g.lane_note[L_SIM2] = 1;
    E.g.spread = 11;
}

void eng_init(eng_sink_t sink, void *ud)
{
    memset(&E, 0, sizeof E);
    E.sink = sink;
    E.ud = ud;
    E.arp_note = 0xFF;
    memset(E.seq_note, 0xFF, sizeof E.seq_note);
    E.rnd = 2463534242u;
    ecfg_defaults();
    gen_defaults(&E.g), cv_pads();
    bell_profile();
    locks_profile();
    E.song_next = SONG_NONE;
    gen_init(&E.g, gen_out);
}

void eng_defaults(int64_t now)
{
    eng_play(0, now);
    eng_panic(now);
    ecfg_defaults();
    gen_defaults(&E.g), cv_pads();
    bell_profile();                              /* (0.5.0: kept after the defaults too) */
    locks_profile();
}

int eng_tempo10(int64_t now)
{
    const int ext = E.c.clock == CLK_EXT && E.ext_last && now - E.ext_last < EXT_LOST_NS && E.ext_per;
    return ext ? (int)(25000000000LL / E.ext_per) : E.c.tempo * 10;
}

void eng_status(int32_t *out, int64_t now)
{
    int p, mask = 0;
    for (p = 0; p < GEN_NPARTS; p++)
        if (gen_part_heard(p))
            mask |= 1 << p;
    out[0] = E.running;
    out[1] = gen_bar();
    out[2] = gen_step();
    out[3] = gen_phrase_bars();
    out[4] = E.ticks % 24u < 6u;
    out[5] = mask;
    out[7] = E.c.clock == CLK_EXT ? E.ext_last && now - E.ext_last < EXT_LOST_NS : 1;
    out[6] = E.c.clock == CLK_EXT && out[7] && E.ext_per ? (int32_t)(25000000000LL / E.ext_per) : E.c.tempo * 10;
}
