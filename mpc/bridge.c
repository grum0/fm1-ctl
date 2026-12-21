/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: the portable core on the MPC's transport (see bridge.h). */
#include "bridge.h"
#include "out.h"

#include "gen.h"
#include "gen1_engine.h"

/* Where the sink puts the engine's messages during one call. */
static struct {
    tp_ev *out;
    int n, max, port;
    int64_t block_ns;
    double frames_per_ns;
    unsigned long dropped;
} sk;

static const void *owner_of;
static uint8_t chan_port[16];                    /* (0.4.2: for port -1) */

static void sink(void *ud, int64_t when_ns, const uint8_t *msg, int len)
{
    (void)ud;
    if (len < 2 || msg[0] < 0x80 || msg[0] >= 0xF0)
        return;                                  /* clock and other system bytes: the MPC has its own */
    if (!sk.out || sk.n >= sk.max) {
        sk.dropped++;
        return;
    }
    double f = (double)(when_ns - sk.block_ns) * sk.frames_per_ns;
    tp_ev *e = &sk.out[sk.n++];
    e->frame = !(f > 0.0) ? 0 : f > 1e6 ? 1000000 : (int)(f + 0.5);   /* (0.4.5: NaN from a broken rate: 0) */
    e->part = 0xFF;                              /* (not a test-pattern part) */
    e->port = (unsigned char)(sk.port >= 0 && sk.port < OUT_PORTS ? sk.port : chan_port[msg[0] & 15]);
    e->st = msg[0];
    e->note = msg[1];
    e->vel = len > 2 ? msg[2] : 0;
}

void br_open(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    br_reinit();                                 /* (CLK_INT: the MPC is the clock; nothing sent, the render follows it) */
}

void br_reinit(void)
{
    eng_init(sink, 0);
    eng_set(F_CLOCK, CLK_INT, 0);
}

int br_claim(const void *owner)
{
    /* (atomic: a copy may take the engine on its audio thread while another copy closes on the host's) */
    const void *none = 0;
    if (__atomic_compare_exchange_n(&owner_of, &none, owner, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 1;
    return __atomic_load_n(&owner_of, __ATOMIC_ACQUIRE) == owner;
}

int br_owned(void)
{
    return __atomic_load_n(&owner_of, __ATOMIC_ACQUIRE) != 0;
}

void br_release(const void *owner)
{
    const void *me = owner;
    __atomic_compare_exchange_n(&owner_of, &me, (const void *)0, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

void br_set(int id, int value, int64_t now_ns)
{
    if (eng_get(id) != value)
        eng_set(id, value, now_ns);
}

int br_get(int id) { return eng_get(id); }
void br_set_many(const int *ids, const int *vals, int n, int64_t now_ns) { eng_set_many(ids, vals, n, now_ns); }
int br_many_waiting(void) { return eng_many_waiting(); }
const char *br_name(int id) { return eng_field_name(id); }
int br_find(const char *name) { return eng_field_find(name); }
int br_default(int id) { return eng_default(id); }

int br_tanz(int bell_mode, uint8_t *cc, uint8_t *val, int *chan, int64_t now_ns)
{
    /* (0.7.3: the cowbell's mode comes from the caller, as the app's Cowbell pitch: F_BELL is derived here, never set
     * by a parameter of its own, or the next sound would undo it) */
    const int on_tanz = eng_get(F_PART(GP_DRUMS, PF_ON)) == 1 && eng_get(F_PART(GP_DRUMS, PF_DEV)) == DV_TANZBAR;
    const int melodic = (on_tanz || eng_get(F_COWB_CHAN)) && eng_bell_melodic(bell_mode);   /* (0.7.4: or its own channel) */
    br_set(F_BELL, melodic, now_ns);
    *chan = eng_get(F_PART(GP_DRUMS, PF_CHAN)) & 15;
    return on_tanz ? eng_tanz_sound(0, melodic, cc, val) : 0;
}

void br_tanz_sig(int sig[7])
{
    sig[0] = eng_get(F_STYLE);
    sig[1] = eng_get(F_ROOT);
    sig[2] = eng_get(F_MINOR);
    sig[3] = eng_get(F_PART(GP_DRUMS, PF_ON));
    sig[4] = eng_get(F_PART(GP_DRUMS, PF_DEV));
    sig[5] = eng_get(F_PART(GP_DRUMS, PF_CHAN));
    sig[6] = eng_get(F_LOCKS);
}

void br_where(uint32_t *bar, int *step)
{
    *bar = gen_song_bar();
    *step = gen_step();
}
void br_range(int id, int *lo, int *hi) { eng_range(id, lo, hi); }

static void begin(tp_ev *out, int max, int port, int64_t block_ns, double sr)
{
    sk.out = out;
    sk.n = 0;
    sk.max = max;
    sk.port = port;
    sk.block_ns = block_ns;
    sk.frames_per_ns = sr / 1e9;
    sk.dropped = 0;
}

static int end(unsigned long *dropped)
{
    *dropped += sk.dropped;
    sk.out = 0;
    return sk.n;
}

/* First subtick at or after song position x (quarter notes). Before the song (count-in) or NaN: 0; past the
 * engine's range: its end (0.4.5: converting those was undefined). */
static uint32_t sub_at(double x)
{
    double y = x * 96.0 - 1e-6;
    if (!(y > 0.0))
        return 0u;
    if (y >= 4294967295.0)
        return 0xFFFFFFFFu;
    uint32_t s = (uint32_t)y;
    if ((double)s < y)
        s++;
    return s;
}

int br_block(const xp_span *sp, int nsp, int flags, double tempo, double sr, int64_t block_ns, int port,
             tp_ev *out, int max, unsigned long *dropped)
{
    begin(out, max, port, block_ns, sr);
    if (flags & XP_STOP)
        eng_render(0, 0u, 1u, block_ns, 1);      /* stops the song: its notes end */
    /* 0.4.5: only a tempo a host could mean (1..1000 BPM; 0, NaN or 10^9 play nothing), and never more than 64
     * quarter notes in one span (a span that long is a broken position; its last 64 are played, so the engine
     * still ends up where the song is) */
    if (tempo >= 1.0 && tempo <= 1000.0) {
        const double ns_per_q = 60e9 / tempo;
        const int64_t per = (int64_t)(ns_per_q / 96.0 + 0.5);
        for (int i = 0; i < nsp; i++) {
            uint32_t s0 = sub_at(sp[i].a);
            const uint32_t s1 = sub_at(sp[i].b);
            if (s1 <= s0)
                continue;
            if (s1 - s0 > 64u * 96u)
                s0 = s1 - 64u * 96u;
            /* subtick s0 sounds where it falls in the block: `at` places the span's start a, s0 is a little after */
            double beats = sp[i].at + ((double)s0 / 96.0 - sp[i].a);
            if (!(beats > -64.0 && beats < 64.0))
                beats = 0.0;
            eng_render(1, s0, s1 - s0, block_ns + (int64_t)(beats * ns_per_q), per);
        }
    }
    return end(dropped);
}

void br_route(const uint8_t map[16])
{
    for (int c = 0; c < 16; c++)
        chan_port[c] = map[c] < OUT_PORTS ? map[c] : 0;
}

int br_panic(int64_t now_ns, double sr, int port, tp_ev *out, int max, unsigned long *dropped)
{
    begin(out, max, port, now_ns, sr);
    eng_panic(now_ns);
    return end(dropped);
}

int br_stop(int64_t now_ns, double sr, int port, tp_ev *out, int max, unsigned long *dropped)
{
    begin(out, max, port, now_ns, sr);
    eng_render(0, 0u, 1u, now_ns, 1);
    return end(dropped);
}
