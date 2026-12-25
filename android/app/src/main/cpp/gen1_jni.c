/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GEN-1 for Android: the glue between Kotlin (Native.kt), the engine (gen1_engine.c) and the phone's MIDI service
 * (the NDK's AMidi). One thread makes the internal clock and the generators' bars; one mutex serialises it with the
 * screen and the MIDI input. Messages go out stamped with the time they should sound (CLOCK_MONOTONIC, the same
 * clock as System.nanoTime), so a late thread does not make late notes. A channel a built-in kit plays (0.9.0) goes
 * to the kits' queue instead (gen1_audio.c, app/snd.c), with the same stamps. */
#include <math.h>
#include <jni.h>
#include <amidi/AMidi.h>
#include <android/log.h>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include "gen1_engine.h"
#include "gen1_align.h"
#include "gen1_audio.h"

#define TAG "GEN-1"
#define PERIOD_NS 4000000L               /* the thread wakes every 4 ms; the engine looks 30 ms ahead */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static AMidiDevice *out_dev;
static AMidiInputPort *out_port;         /* (AMidi's "input port" is the device's input: where we send) */
static pthread_t thr;
static volatile int thr_run, inited;

static int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* What has been sent to the instruments, and when it should sound: so that a cable that drops out (taking with it the
 * note-offs made meanwhile, and those still queued in Android's MIDI service) cannot leave a note hanging. When the
 * port is back, every note that may still be sounding is ended and a pitch bend left off-centre is centred. */
static int64_t on_t[16][128];            /* the time of each note's last note-on that went out, or 0 */
static int64_t offs_t[16][128];          /* ... and of its last note-off */
static uint16_t bend_moved;              /* channels with the pitch bend off centre */
static int64_t close_t;                  /* when the port was last lost or closed */
#define DETECT_NS 200000000LL            /* a dropout is noticed late: look back this far */

/* A note-off is sent again 60 ms and 250 ms after it sounded, unless that note has been struck since: a USB packet
 * lost on a poor cable would otherwise leave the note held (a mono synth falls back to it when the next ends). */
#define NREP 128                         /* (0.28.0: 64 until then; MIDI out held back keeps them longer) */
static struct { int64_t due; uint8_t ch, note, stage; } rep[NREP];
static int rep_head;

static void rep_add(int64_t when, int ch, int note, int stage, int64_t gap)
{
    int i = rep_head++ & (NREP - 1);
    rep[i].due = when + gap;
    rep[i].ch = (uint8_t)ch;
    rep[i].note = (uint8_t)note;
    rep[i].stage = (uint8_t)stage;
}

static void rep_run(int64_t now)         /* (mu held) */
{
    int i;
    if (!out_port)
        return;
    for (i = 0; i < NREP; i++) {
        if (!rep[i].due || rep[i].due > now)
            continue;
        /* only once the last note-off has sounded: if the note was struck again and its own note-off is still to
         * come, a resend now would cut it short (that note-off has its own entry) */
        if (on_t[rep[i].ch][rep[i].note] <= offs_t[rep[i].ch][rep[i].note] && offs_t[rep[i].ch][rep[i].note] <= now) {
            uint8_t m[3];
            m[0] = (uint8_t)(0x80 | rep[i].ch);
            m[1] = rep[i].note;
            m[2] = 0;
            AMidiInputPort_sendWithTimestamp(out_port, m, 3, 0);
            if (rep[i].stage == 0) {
                rep[i].stage = 1;
                rep[i].due = now + 190000000LL;
                continue;
            }
        }
        rep[i].due = 0;
    }
}

static void track(int64_t when, const uint8_t *m, int len)
{
    int ch, k;
    if (len < 3)
        return;
    ch = m[0] & 15;
    k = m[0] & 0xF0;
    if (k == 0x90 && m[2])
        on_t[ch][m[1] & 127] = when ? when : 1;
    else if (k == 0x80 || k == 0x90) {
        offs_t[ch][m[1] & 127] = when;
        rep_add(when > 0 ? when : now_ns(), ch, m[1] & 127, 0, 60000000LL);
    }
    else if (k == 0xE0) {
        if (m[1] == 0 && m[2] == 64)
            bend_moved &= (uint16_t)~(1u << ch);
        else
            bend_moved |= (uint16_t)(1u << ch);
    }
}

static void settle(void)                 /* (mu held, the port open) */
{
    int ch, n;
    int64_t t0 = close_t - DETECT_NS;
    for (ch = 0; ch < 16; ch++) {
        for (n = 0; n < 128; n++) {
            int64_t on = on_t[ch][n], off = offs_t[ch][n];
            if (on && (on > off || off > t0)) {      /* no off after it, or an off that may not have arrived */
                uint8_t m[3];
                m[0] = (uint8_t)(0x80 | ch);
                m[1] = (uint8_t)n;
                m[2] = 0;
                AMidiInputPort_sendWithTimestamp(out_port, m, 3, 0);
            }
            on_t[ch][n] = 0;
            offs_t[ch][n] = 0;
        }
        if (bend_moved >> ch & 1u) {
            uint8_t m[3];
            m[0] = (uint8_t)(0xE0 | ch);
            m[1] = 0;
            m[2] = 64;
            AMidiInputPort_sendWithTimestamp(out_port, m, 3, 0);
        }
    }
    bend_moved = 0;
    memset(rep, 0, sizeof rep);
}

/* ---------------------------------------------------------------- MIDI monitor --- *
 * The real-time side (the output sink and MIDI in, both under mu, so one writer at a time) writes fixed-size
 * records into a ring while the monitor is open, and nothing else: no allocation, no logging, no lock of its own.
 * The screen reads it without the lock (nMonRead); a record overwritten while being read is dropped. */
#define MON_N 1024u
typedef struct { int64_t t; uint8_t dir, len, b[3]; } mon_t;   /* dir 0 out, 1 in */
static mon_t mon[MON_N];
static uint32_t mon_w;                   /* records written, ever (atomic) */
static int mon_on;                       /* (atomic) */

static void mon_put(int dir, int64_t t, const uint8_t *m, int len)
{
    uint32_t w;
    mon_t *r;
    if (!__atomic_load_n(&mon_on, __ATOMIC_RELAXED))
        return;
    w = __atomic_load_n(&mon_w, __ATOMIC_RELAXED);
    r = &mon[w % MON_N];
    r->t = t;
    r->dir = (uint8_t)dir;
    r->len = (uint8_t)(len > 3 ? 3 : len);
    r->b[0] = m[0];
    r->b[1] = len > 1 ? m[1] : 0;
    r->b[2] = len > 2 ? m[2] : 0;
    __atomic_store_n(&mon_w, w + 1u, __ATOMIC_RELEASE);
}

static int direct;                       /* (mu) 0.28.0: the screen's own message (nSend, nSendAt), not the engine's */
static int64_t out_last;                 /* (mu) align_out's */

static void sink(void *ud, int64_t when, const uint8_t *m, int len)   /* (mu held) */
{
    const int64_t now = now_ns();
    int64_t t;
    (void)ud;
    if (len >= 1 && m[0] >= 0x80 && m[0] < 0xF0 && snd_chan(&gen1_snd, m[0] & 15)) {   /* (0.9.0: a built-in kit's) */
        snd_push(&gen1_snd, when, align_push(when, now, direct), m, len);
        mon_put(0, when, m, len);
        return;
    }
    if (!out_port)
        return;                          /* (not tracked: it never went out) */
    /* (0.28.0: Screen recording on, the clock the phone's: as late as the built-in sounds, gen1_align.h) */
    t = align_out(&out_last, when, now, direct, eng_get(F_CLOCK) == CLK_EXT ? 0 : gen1_audio_out_lag(),
                  len == 3 && (m[0] & 0xF0) == 0x90 && m[2]);
    if (t == ALIGN_DROP)
        return;
    if (AMidiInputPort_sendWithTimestamp(out_port, m, (size_t)len, t <= now ? 0 : t) >= 0) {
        track(t, m, len);
        mon_put(0, t, m, len);
    }
}

static void *loop(void *arg)
{
    (void)arg;
    setpriority(PRIO_PROCESS, 0, -19);   /* the audio priority, if the system lets us */
    while (thr_run) {
        struct timespec nap = {0, PERIOD_NS};
        pthread_mutex_lock(&mu);
        eng_pump(now_ns());
        rep_run(now_ns());
        snd_set_tempo(&gen1_snd, eng_tempo10(now_ns()));   /* (0.16.0: the built-in delay's tempo) */
        pthread_mutex_unlock(&mu);
        gen1_audio_poll();               /* (0.9.0: the built-in sounds' stream, outside the lock) */
        nanosleep(&nap, 0);
    }
    return 0;
}

#define J(name) Java_com_grum0_gen1_Native_##name

JNIEXPORT void JNICALL J(nInit)(JNIEnv *env, jobject self)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    if (!inited) {
        gen1_audio_init();
        eng_init(sink, 0);
        inited = 1;
    }
    pthread_mutex_unlock(&mu);
    if (!thr_run) {
        thr_run = 1;
        if (pthread_create(&thr, 0, loop, 0)) {
            thr_run = 0;
            __android_log_print(ANDROID_LOG_ERROR, TAG, "no thread");
        }
    }
}

JNIEXPORT void JNICALL J(nShutdown)(JNIEnv *env, jobject self)
{
    (void)env, (void)self;
    if (thr_run) {
        thr_run = 0;
        pthread_join(thr, 0);
    }
    gen1_audio_set(0);
}

JNIEXPORT jint JNICALL J(nOpenOut)(JNIEnv *env, jobject self, jobject midi_device, jint port)
{
    AMidiDevice *d = 0;
    AMidiInputPort *p = 0;
    media_status_t st;
    (void)self;
    st = AMidiDevice_fromJava(env, midi_device, &d);
    if (st != AMEDIA_OK)
        return (jint)st;
    st = AMidiInputPort_open(d, port, &p);
    if (st != AMEDIA_OK) {
        AMidiDevice_release(d);
        return (jint)st;
    }
    pthread_mutex_lock(&mu);
    if (out_port) {
        close_t = now_ns();
        AMidiInputPort_close(out_port);
    }
    if (out_dev)
        AMidiDevice_release(out_dev);
    out_dev = d;
    out_port = p;
    settle();                            /* whatever the last connection left sounding, off */
    pthread_mutex_unlock(&mu);
    return 0;
}

JNIEXPORT void JNICALL J(nCloseOut)(JNIEnv *env, jobject self)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    close_t = now_ns();
    if (out_port)
        AMidiInputPort_close(out_port);
    if (out_dev)
        AMidiDevice_release(out_dev);
    out_port = 0;
    out_dev = 0;
    pthread_mutex_unlock(&mu);
}

/* MIDI in: the realtime bytes that matter (clock, start, continue, stop), stamped as the USB read them */
/* MIDI in, a byte at a time (a message may be split over two packets): the clock bytes and Song Position Pointer
 * go to the engine, every whole message to the monitor. Running status is kept; real-time bytes may come between
 * a message's bytes; system exclusive is skipped. (mu held) */
static uint8_t in_st, in_need, in_have, in_msg[3], in_sysex;
static void in_byte(uint8_t b, int64_t t)
{
    if (b >= 0xF8) {                             /* real time: on its own, anywhere */
        if (b == 0xF8 || b == 0xFA || b == 0xFB || b == 0xFC)
            eng_midi_clock(b, t);
        mon_put(1, t, &b, 1);
        return;
    }
    if (b & 0x80u) {
        in_sysex = b == 0xF0;
        in_have = 0;
        in_st = b;
        in_msg[0] = b;
        if (b >= 0xF0) {
            in_need = b == 0xF2 ? 2 : (b == 0xF1 || b == 0xF3) ? 1 : 0;
            if (!in_need) {
                if (!in_sysex && b != 0xF7)
                    mon_put(1, t, &b, 1);
                in_st = 0;                       /* (system messages cancel running status) */
            }
        } else {
            in_need = (b & 0xF0u) == 0xC0u || (b & 0xF0u) == 0xD0u ? 1 : 2;
        }
        return;
    }
    if (in_sysex || !in_st)
        return;
    if (in_have == 0)
        in_msg[0] = in_st;
    in_msg[1 + in_have++] = b;
    if (in_have < in_need)
        return;
    if (in_st == 0xF2)
        eng_midi_spp(in_msg[1] | in_msg[2] << 7, t);
    mon_put(1, t, in_msg, 1 + in_need);
    in_have = 0;
    if (in_st >= 0xF0)
        in_st = 0;
}

/* 0.7.6: a packet longer than the buffer is taken in pieces (it used to stop at 256 bytes; the parser carries a
 * message across pieces as it does across packets). The lock is let go between pieces. */
JNIEXPORT void JNICALL J(nMidiIn)(JNIEnv *env, jobject self, jbyteArray data, jint off, jint count, jlong ts)
{
    jbyte buf[256];
    int64_t now = now_ns(), t = (int64_t)ts;
    (void)self;
    if (t <= 0 || t > now || t < now - 1000000000LL)
        t = now;
    for (int done = 0; done < count;) {
        const int n = count - done > (int)sizeof buf ? (int)sizeof buf : count - done;
        (*env)->GetByteArrayRegion(env, data, off + done, n, buf);
        if ((*env)->ExceptionCheck(env))
            return;                             /* (a range outside the array: Java throws on return) */
        pthread_mutex_lock(&mu);
        for (int i = 0; i < n; i++)
            in_byte((uint8_t)buf[i], t);
        pthread_mutex_unlock(&mu);
        done += n;
    }
}


/* the monitor: on while the screen shows it (records are only made then) */
JNIEXPORT void JNICALL J(nMonOpen)(JNIEnv *env, jobject self, jint on)
{
    (void)env, (void)self;
    __atomic_store_n(&mon_on, on ? 1 : 0, __ATOMIC_RELAXED);
}

/* The records from `since` (a count of records, as returned before; 0 at first) to now, at most what the arrays
 * hold: t[] their times (ns, the same clock as the engine's: out the time they sound, in the time they arrived),
 * b[] five bytes each (direction 0 out / 1 in, length, the message). res[0] the count to pass next time, res[1]
 * how many were filled in, res[2] how many were lost (overwritten before they were read). Takes no lock. */
JNIEXPORT void JNICALL J(nMonRead)(JNIEnv *env, jobject self, jint since, jlongArray t, jbyteArray b, jintArray res)
{
    static jlong ts[256];
    static jbyte bs[256 * 5];
    jint r[3];
    uint32_t w, from = (uint32_t)since, i, n, cap, lost = 0;
    (void)self;
    cap = (uint32_t)(*env)->GetArrayLength(env, t);
    if (cap > 256)
        cap = 256;
    w = __atomic_load_n(&mon_w, __ATOMIC_ACQUIRE);
    if (w - from > MON_N) {                      /* (the ring went round since the last read) */
        lost = w - from - MON_N;
        from = w - MON_N;
    }
    n = w - from < cap ? w - from : cap;
    for (i = 0; i < n; i++) {
        const mon_t *m = &mon[(from + i) % MON_N];
        ts[i] = m->t;
        bs[i * 5] = (jbyte)m->dir;
        bs[i * 5 + 1] = (jbyte)m->len;
        bs[i * 5 + 2] = (jbyte)m->b[0];
        bs[i * 5 + 3] = (jbyte)m->b[1];
        bs[i * 5 + 4] = (jbyte)m->b[2];
    }
    w = __atomic_load_n(&mon_w, __ATOMIC_ACQUIRE);
    if (w - from > MON_N) {                      /* some were overwritten while being copied: drop them */
        uint32_t bad = w - from - MON_N;
        if (bad > n)
            bad = n;
        memmove(ts, ts + bad, (n - bad) * sizeof ts[0]);
        memmove(bs, bs + bad * 5, (n - bad) * 5);
        n -= bad;
        lost += bad;
        from += bad;
    }
    (*env)->SetLongArrayRegion(env, t, 0, (jsize)n, ts);
    (*env)->SetByteArrayRegion(env, b, 0, (jsize)(n * 5), bs);
    r[0] = (jint)(from + n);
    r[1] = (jint)n;
    r[2] = (jint)lost;
    (*env)->SetIntArrayRegion(env, res, 0, 3, r);
}

JNIEXPORT jint JNICALL J(nGet)(JNIEnv *env, jobject self, jint id)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_get(id);
    pthread_mutex_unlock(&mu);
    return v;
}

JNIEXPORT void JNICALL J(nSet)(JNIEnv *env, jobject self, jint id, jint v)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_set(id, v, now_ns());
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nRange)(JNIEnv *env, jobject self, jint id, jintArray out)
{
    jint r[2];
    int lo, hi;
    (void)self;
    eng_range(id, &lo, &hi);
    r[0] = lo;
    r[1] = hi;
    (*env)->SetIntArrayRegion(env, out, 0, 2, r);
}

JNIEXPORT void JNICALL J(nPlay)(JNIEnv *env, jobject self, jint on)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_play(on, now_ns());
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nPanic)(JNIEnv *env, jobject self)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_panic(now_ns());
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nDefaults)(JNIEnv *env, jobject self)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_defaults(now_ns());
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nSend)(JNIEnv *env, jobject self, jint st, jint d1, jint d2)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    direct = 1;
    eng_send_now((uint8_t)st, (uint8_t)d1, (uint8_t)d2, now_ns());
    direct = 0;
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nArp)(JNIEnv *env, jobject self, jint note, jint down)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    if (down)
        eng_arp_press(note);
    else
        eng_arp_release(note);
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nChordKey)(JNIEnv *env, jobject self, jint pc)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_chord_key(pc, now_ns());
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nPartOff)(JNIEnv *env, jobject self, jint p)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_part_off(p, now_ns());
    pthread_mutex_unlock(&mu);
}

JNIEXPORT void JNICALL J(nStatus)(JNIEnv *env, jobject self, jintArray out)
{
    int32_t s[8];
    (void)self;
    pthread_mutex_lock(&mu);
    eng_status(s, now_ns());
    pthread_mutex_unlock(&mu);
    (*env)->SetIntArrayRegion(env, out, 0, 8, (const jint *)s);
}

JNIEXPORT jstring JNICALL J(nChordText)(JNIEnv *env, jobject self)
{
    char b[32];
    (void)self;
    memset(b, 0, sizeof b);
    pthread_mutex_lock(&mu);
    gen_chord_text(b);
    pthread_mutex_unlock(&mu);
    b[sizeof b - 1] = 0;
    return (*env)->NewStringUTF(env, b);
}

JNIEXPORT jint JNICALL J(nLaneSteps)(JNIEnv *env, jobject self, jint lane)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = lane >= 0 && lane < GEN_NLANES ? gen_lane_steps(lane) : 0;
    pthread_mutex_unlock(&mu);
    return v;
}

/* names: kind 0 style, 1 device, 2 part, 3 lane, 4 drum set, 5 a part's mode (idx = part << 8 | mode), 6 a style
 * family, 7 its three letters, 8 a style's artists or scene */
JNIEXPORT jstring JNICALL J(nName)(JNIEnv *env, jobject self, jint kind, jint idx)
{
    const char *s = "";
    (void)self;
    switch (kind) {
    case 0: s = idx >= 0 && idx < GEN_NSTYLES ? gen_style_name(idx) : ""; break;
    case 1: s = idx >= 0 && idx < GEN_NDEV ? gen_dev_name(idx) : ""; break;
    case 2: s = idx >= 0 && idx < GEN_NPARTS ? gen_part_name(idx) : ""; break;
    case 3: s = idx >= 0 && idx < GEN_NLANES ? gen_lane_name(idx) : ""; break;
    case 4: s = idx >= 0 && idx < GEN_NDSET ? gen_dset_name(idx) : ""; break;
    case 5:
        if ((idx >> 8) >= 0 && (idx >> 8) < GEN_NPARTS && (idx & 255) < gen_nmodes(idx >> 8))
            s = gen_mode_name(idx >> 8, idx & 255);
        break;
    case 6: s = idx >= 0 && idx < GEN_NCATS ? gen_cat_name(idx) : ""; break;
    case 7: s = idx >= 0 && idx < GEN_NCATS ? gen_cat_code(idx) : ""; break;
    case 8: s = idx >= 0 && idx < GEN_NSTYLES ? gen_style_ref(idx) : ""; break;
    default: break;
    }
    return (*env)->NewStringUTF(env, s);
}

JNIEXPORT jint JNICALL J(nCount)(JNIEnv *env, jobject self, jint kind)
{
    (void)env, (void)self;
    switch (kind) {
    case 0: return GEN_NSTYLES;
    case 1: return GEN_NDEV;
    case 2: return GEN_NPARTS;
    case 3: return GEN_NLANES;
    case 4: return GEN_NDSET;
    case 5: return F_COUNT;
    case 6: return GEN_NCATS;
    default: return 0;
    }
}

/* 0.4.1: the offset that a knob at value means over the style's base */
JNIEXPORT jint JNICALL J(nTanzOffset)(JNIEnv *env, jobject self, jint slot, jint base, jint value)
{
    (void)env, (void)self;
    return eng_tanz_offset(slot, base, value);
}
/* 0.5.3: Grids' Reset (its pattern starts again from the next bar) */
JNIEXPORT void JNICALL J(nGridsReset)(JNIEnv *env, jobject self)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_grids_reset();
    pthread_mutex_unlock(&mu);
}

/* 0.5.8: the sixteenth playing now (-1 stopped), for the pattern grid's playhead, read once per display frame */
JNIEXPORT jint JNICALL J(nPlayStep)(JNIEnv *env, jobject self)
{
    int32_t s[8];
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    eng_status(s, now_ns());
    pthread_mutex_unlock(&mu);
    return s[0] ? s[2] : -1;
}

/* 0.5.7: instrument profiles (const data: no lock needed) */
JNIEXPORT jint JNICALL J(nProfFind)(JNIEnv *env, jobject self, jstring key)
{
    const char *k = (*env)->GetStringUTFChars(env, key, NULL);
    int p = k ? eng_prof_find(k) : -1;
    (void)self;
    if (k)
        (*env)->ReleaseStringUTFChars(env, key, k);
    return p;
}
JNIEXPORT jint JNICALL J(nProfInfo)(JNIEnv *env, jobject self, jint p, jint what)
{
    (void)env, (void)self;
    return eng_prof_info(p, what);
}
JNIEXPORT jstring JNICALL J(nProfStr)(JNIEnv *env, jobject self, jint p, jint what, jint i)
{
    (void)self;
    return (*env)->NewStringUTF(env, eng_prof_str(p, what, i));
}
/* 0.7.9: the style guide's suggested sound for a style's part (F.SH_*); BMP-only UTF-8 (make_sounds.py checks) */
JNIEXPORT jstring JNICALL J(nSoundHint)(JNIEnv *env, jobject self, jint style, jint what)
{
    (void)self;
    return (*env)->NewStringUTF(env, eng_sound_hint(style, what));
}
/* 0.13.0: a built-in kit's program for a style's part, -1 none */
JNIEXPORT jint JNICALL J(nStyleProg)(JNIEnv *env, jobject self, jint style, jint part, jint kit)
{
    (void)env, (void)self;
    return eng_style_prog(style, part, kit);
}
/* 0.26.0: "Settings follow the style": a built-in kit's knobs, a part's Flair, the mix's effects; (number, value) pairs
 * into out, the count returned */
static jint pairs(JNIEnv *env, jintArray out, const uint8_t *a, const uint8_t *b, int n)
{
    jint w[2 * ENG_SOUND_MAX];
    if (2 * n > (*env)->GetArrayLength(env, out))
        return 0;
    for (int i = 0; i < n; i++)
        w[2 * i] = a[i], w[2 * i + 1] = b[i];
    (*env)->SetIntArrayRegion(env, out, 0, 2 * n, w);
    return n;
}
JNIEXPORT jint JNICALL J(nStyleSound)(JNIEnv *env, jobject self, jint style, jint inst, jboolean lead, jintArray out)
{
    uint8_t cc[ENG_SOUND_MAX], v[ENG_SOUND_MAX];
    (void)self;
    return pairs(env, out, cc, v, eng_style_inst_sound(style, inst, lead, cc, v));
}
JNIEXPORT jint JNICALL J(nStyleFlair)(JNIEnv *env, jobject self, jint style, jint part)
{
    (void)env, (void)self;
    return eng_style_flair(style, part);
}
JNIEXPORT jint JNICALL J(nStyleFx)(JNIEnv *env, jobject self, jint style, jintArray out)
{
    uint8_t p[ENG_SOUND_MAX], v[ENG_SOUND_MAX];
    (void)self;
    return pairs(env, out, p, v, eng_style_fx(style, p, v));
}
/* 0.17.0: "Instruments follow the style": a part's built-in instrument for a style; the style coming in */
JNIEXPORT jint JNICALL J(nStyleInst)(JNIEnv *env, jobject self, jint style, jint part)
{
    (void)env, (void)self;
    return eng_style_inst(style, part);
}
JNIEXPORT jint JNICALL J(nNextStyle)(JNIEnv *env, jobject self)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_next_style();
    pthread_mutex_unlock(&mu);
    return v;
}
JNIEXPORT jint JNICALL J(nProfCc)(JNIEnv *env, jobject self, jint p, jint i, jint what)
{
    (void)env, (void)self;
    return eng_prof_cc(p, i, what);
}
JNIEXPORT jint JNICALL J(nProfTempo)(JNIEnv *env, jobject self, jint p, jint bpm, jintArray out)
{
    int v[8], n, k;
    jint w[8];
    (void)self;
    n = eng_prof_tempo(p, bpm, v, 8);
    for (k = 0; k < n; k++)
        w[k] = v[k];
    if (n > (*env)->GetArrayLength(env, out))
        n = (*env)->GetArrayLength(env, out);
    (*env)->SetIntArrayRegion(env, out, 0, n, w);
    return n;
}

/* 0.5.6: MIDI export (screen side only; while stopped). The buffers are the app's, made here outside the lock; the
 * engine holds the lock while it renders, a few milliseconds in which the clock thread only has the arpeggiator
 * to play. Returns the file, or null while playing or if it doesn't fit (the caller says which). */
#define X_EVENTS 65536
JNIEXPORT jbyteArray JNICALL J(nExport)(JNIEnv *env, jobject self, jint bars, jboolean from_top, jobjectArray names)
{
    const char *nm[16] = {0};
    jstring js[16] = {0};
    unsigned ss = eng_export_state_size();
    int i, len, cap = X_EVENTS * 8 + 65536;
    void *st = malloc(ss);
    eng_xev_t *ev = malloc(sizeof(eng_xev_t) * X_EVENTS);
    uint8_t *out = malloc((size_t)cap);
    jbyteArray r = NULL;
    (void)self;
    for (i = 0; names && i < 16 && i < (*env)->GetArrayLength(env, names); i++) {
        js[i] = (jstring)(*env)->GetObjectArrayElement(env, names, i);
        nm[i] = js[i] ? (*env)->GetStringUTFChars(env, js[i], NULL) : NULL;
    }
    if (st && ev && out) {
        pthread_mutex_lock(&mu);
        len = eng_export(bars, from_top ? 1 : 0, st, ev, X_EVENTS, out, cap, nm);
        pthread_mutex_unlock(&mu);
        if (len > 0 && (r = (*env)->NewByteArray(env, len)) != NULL)
            (*env)->SetByteArrayRegion(env, r, 0, len, (const jbyte *)out);
    }
    for (i = 0; i < 16; i++)
        if (js[i]) {
            if (nm[i])
                (*env)->ReleaseStringUTFChars(env, js[i], nm[i]);
            (*env)->DeleteLocalRef(env, js[i]);
        }
    free(st);
    free(ev);
    free(out);
    return r;
}

/* 0.5.5: the note a drum lane sends now (on the ST-224 its pad, which the lane-note setting doesn't move) */
JNIEXPORT jint JNICALL J(nLaneNote)(JNIEnv *env, jobject self, jint lane)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_lane_note(lane);
    pthread_mutex_unlock(&mu);
    return v;
}

/* 0.5.0: the Tanzbär's sound, worked out by the engine; the screen sends what these return */
JNIEXPORT jint JNICALL J(nBellMelodic)(JNIEnv *env, jobject self, jint mode)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_bell_melodic(mode);
    pthread_mutex_unlock(&mu);
    return v;
}
JNIEXPORT jint JNICALL J(nTanzSlot)(JNIEnv *env, jobject self, jint cc)
{
    (void)env, (void)self;
    return eng_tanz_slot(cc);
}
JNIEXPORT jint JNICALL J(nTanzBase)(JNIEnv *env, jobject self, jint slot, jint melodic)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_tanz_base(slot, melodic);
    pthread_mutex_unlock(&mu);
    return v;
}
/* the CCs to send, as (cc, value) pairs into out (2 * ENG_TANZ_MAX ints); returns how many pairs */
JNIEXPORT jint JNICALL J(nTanzSound)(JNIEnv *env, jobject self, jint kick_key, jint melodic, jintArray out)
{
    uint8_t cc[ENG_TANZ_MAX], v[ENG_TANZ_MAX];
    jint r[2 * ENG_TANZ_MAX];
    int i, n;
    (void)self;
    if ((*env)->GetArrayLength(env, out) < 2 * ENG_TANZ_MAX)
        return 0;
    pthread_mutex_lock(&mu);
    n = eng_tanz_sound(kick_key, melodic, cc, v);
    pthread_mutex_unlock(&mu);
    for (i = 0; i < n; i++) {
        r[2 * i] = cc[i];
        r[2 * i + 1] = v[i];
    }
    if (n)
        (*env)->SetIntArrayRegion(env, out, 0, 2 * n, r);
    return n;
}
/* 0.6.1: a preset slot's settings, all at once (at the next bar line while playing); a setting's default */
JNIEXPORT void JNICALL J(nSetMany)(JNIEnv *env, jobject self, jintArray ids, jintArray vals)
{
    jint n = (*env)->GetArrayLength(env, ids);
    jint *a, *b;
    (void)self;
    if (n != (*env)->GetArrayLength(env, vals) || n <= 0)
        return;
    a = (*env)->GetIntArrayElements(env, ids, NULL);
    b = (*env)->GetIntArrayElements(env, vals, NULL);
    if (a && b) {
        pthread_mutex_lock(&mu);
        eng_set_many((const int *)a, (const int *)b, n, now_ns());
        pthread_mutex_unlock(&mu);
    }
    if (a)
        (*env)->ReleaseIntArrayElements(env, ids, a, JNI_ABORT);
    if (b)
        (*env)->ReleaseIntArrayElements(env, vals, b, JNI_ABORT);
}
JNIEXPORT jint JNICALL J(nDefault)(JNIEnv *env, jobject self, jint id)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_default(id);
    pthread_mutex_unlock(&mu);
    return v;
}

/* 0.6.0: a quantised change waiting: when its bar starts (ns, 0: none), the Tanzbär sound it brings, a timed send */
JNIEXPORT jlong JNICALL J(nQuantWhen)(JNIEnv *env, jobject self)
{
    int64_t t;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    t = eng_quant_when(now_ns());
    pthread_mutex_unlock(&mu);
    return t;
}
JNIEXPORT jint JNICALL J(nQuantTanz)(JNIEnv *env, jobject self, jint kick_key, jint melodic, jintArray out)
{
    uint8_t cc[ENG_TANZ_MAX], v[ENG_TANZ_MAX];
    jint r[2 * ENG_TANZ_MAX];
    int i, n;
    (void)self;
    if ((*env)->GetArrayLength(env, out) < 2 * ENG_TANZ_MAX)
        return 0;
    pthread_mutex_lock(&mu);
    n = eng_quant_tanz(kick_key, melodic, cc, v);
    pthread_mutex_unlock(&mu);
    for (i = 0; i < n; i++) {
        r[2 * i] = cc[i];
        r[2 * i + 1] = v[i];
    }
    if (n)
        (*env)->SetIntArrayRegion(env, out, 0, 2 * n, r);
    return n;
}
JNIEXPORT void JNICALL J(nSendAt)(JNIEnv *env, jobject self, jint st, jint d1, jint d2, jlong when)
{
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    direct = 1;
    eng_send_at((uint8_t)st, (uint8_t)d1, (uint8_t)d2, when);
    direct = 0;
    pthread_mutex_unlock(&mu);
}
JNIEXPORT jint JNICALL J(nStyleTempo)(JNIEnv *env, jobject self, jint on)
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_style_tempo(on);
    pthread_mutex_unlock(&mu);
    return v;
}

/* a style's family and the tempos it sits at: out[0] CAT_*, [1] lowest BPM, [2] highest, [3] 1 if it suits the
 * Tanzbär Lite */
JNIEXPORT void JNICALL J(nStyleInfo)(JNIEnv *env, jobject self, jint style, jintArray out)
{
    jint r[4] = {0, 0, 0, 1};
    int lo = 0, hi = 0;
    (void)self;
    if (style >= 0 && style < GEN_NSTYLES) {
        gen_style_bpm(style, &lo, &hi);
        r[0] = gen_style_cat(style);
        r[1] = lo;
        r[2] = hi;
        r[3] = gen_style_tanz(style);
    }
    (*env)->SetIntArrayRegion(env, out, 0, 4, r);
}

JNIEXPORT jint JNICALL J(nModeCount)(JNIEnv *env, jobject self, jint part)
{
    (void)env, (void)self;
    return part >= 0 && part < GEN_NPARTS ? gen_nmodes(part) : 0;
}

/* 0.9.0: the built-in sounds. Which kit plays a channel (0 none: the channel goes to MIDI out), the output opened
 * or closed (0, or an AAudio error), and its state for the screen (gen1_audio_info). */
JNIEXPORT jint JNICALL J(nInstLane)(JNIEnv *env, jobject self, jint inst, jint lane)   /* 0.9.2 */
{
    int v;
    (void)env, (void)self;
    pthread_mutex_lock(&mu);
    v = eng_inst_lane(inst, lane);
    pthread_mutex_unlock(&mu);
    return v;
}

JNIEXPORT void JNICALL J(nSndChan)(JNIEnv *env, jobject self, jint ch, jint kit)
{
    (void)env, (void)self;
    snd_set_chan(&gen1_snd, ch, kit);
}

/* 0.16.0: the built-in sounds' mix (snd.h SND_MIX_*, 0..127), from the screen; a setting's default */
JNIEXPORT void JNICALL J(nSndMix)(JNIEnv *env, jobject self, jint param, jint value)
{
    (void)env, (void)self;
    snd_mix_set(&gen1_snd, param, value);
}

/* 0.24.0: a whole mix (a preset slot's), when its bar line comes (ns, the engine's clock) or at once (0) */
JNIEXPORT void JNICALL J(nSndMixAt)(JNIEnv *env, jobject self, jintArray values, jlong when)
{
    jint v[SND_MIX_N];
    uint8_t b[SND_MIX_N];
    (void)self;
    if ((*env)->GetArrayLength(env, values) != SND_MIX_N)
        return;
    (*env)->GetIntArrayRegion(env, values, 0, SND_MIX_N, v);
    for (int p = 0; p < SND_MIX_N; p++)
        b[p] = (uint8_t)(v[p] < 0 ? 0 : v[p] > 127 ? 127 : v[p]);
    snd_mix_at(&gen1_snd, b, when);
}

/* 0.25.0: a preset slot's mix (or null: it stays) and its built-in instruments' messages (3 bytes each, one int each:
 * status << 16 | data 1 << 8 | data 2), on their bar line, or at once (0: a time long past). False: more than it holds */
JNIEXPORT jboolean JNICALL J(nSndSceneAt)(JNIEnv *env, jobject self, jintArray values, jintArray msgs, jlong when)
{
    jint v[SND_MIX_N], q[SND_SCENE_N];
    uint8_t b[SND_MIX_N], m[SND_SCENE_N][3];
    const int n = (*env)->GetArrayLength(env, msgs);
    (void)self;
    if (n > SND_SCENE_N || (values && (*env)->GetArrayLength(env, values) != SND_MIX_N))
        return JNI_FALSE;
    if (values) {
        (*env)->GetIntArrayRegion(env, values, 0, SND_MIX_N, v);
        for (int p = 0; p < SND_MIX_N; p++)
            b[p] = (uint8_t)(v[p] < 0 ? 0 : v[p] > 127 ? 127 : v[p]);
    }
    (*env)->GetIntArrayRegion(env, msgs, 0, n, q);
    for (int i = 0; i < n; i++) {
        m[i][0] = (uint8_t)(q[i] >> 16);
        m[i][1] = (uint8_t)(q[i] >> 8 & 127);
        m[i][2] = (uint8_t)(q[i] & 127);
    }
    return snd_scene_at(&gen1_snd, values ? b : 0, (const uint8_t (*)[3])m, n, when > 0 ? when : 1) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL J(nSndMixDefault)(JNIEnv *env, jobject self, jint param)
{
    (void)env, (void)self;
    return snd_mix_default(param);
}
JNIEXPORT jint JNICALL J(nSndMixSaved)(JNIEnv *env, jobject self, jint param, jint value, jint ver)
{
    (void)env, (void)self;
    return snd_mix_saved(param, value, ver);
}

/* 0.16.0, the WAV export: the bars the MIDI export would make, played through a silent copy of the built-in sounds as
 * they are now (their settings, programs and mix), offline, written to fd as a 24-bit stereo WAV at the output's
 * rate, then the sound's tail (snd_export). Off the screen's thread: it takes a few seconds. 0.21.0: target is a
 * loudness in LUFS (0: as it is); info gets, in tenths, the loudness before and after and the most dB the limiter took
 * off. Returns the frames written, or ENG_X_PLAYING / ENG_X_EVENTS, WAV_NOMEM, WAV_NOCOPY (the sound output didn't
 * answer), WAV_WRITE (the file couldn't be written). */
enum { WAV_NOMEM = -10, WAV_NOCOPY = -11, WAV_WRITE = -12 };

static int xev_cmp(const void *a, const void *b)
{
    const snd_xev_t *x = (const snd_xev_t *)a, *y = (const snd_xev_t *)b;
    return x->frame != y->frame ? (x->frame < y->frame ? -1 : 1) : x->seq < y->seq ? -1 : x->seq > y->seq;
}

static int put_all(void *ctx, const uint8_t *b, size_t n)
{
    while (n > 0) {
        const ssize_t w = write(*(const int *)ctx, b, n);
        if (w <= 0)
            return -1;
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

static int to_start(void *ctx) { return lseek(*(const int *)ctx, 0, SEEK_SET) == 0 ? 0 : -1; }

JNIEXPORT jint JNICALL J(nWavExport)(JNIEnv *env, jobject self, jint bars, jboolean from_top, jint fd, jint target,
                                     jintArray info)
{
    const unsigned ss = eng_export_state_size();
    void *st = malloc(ss);
    eng_xev_t *ev = malloc(sizeof *ev * X_EVENTS);
    snd_xev_t *xe = malloc(sizeof *xe * X_EVENTS);
    snd_t *d = calloc(1, sizeof *d);             /* (its effects' memory zero, as snd_copy wants) */
    snd_export_t x = {.put = put_all, .rewind = to_start, .ctx = &fd, .target = (float)target};
    uint32_t ticks = 0;
    int64_t per = 0;
    int n = WAV_NOMEM;
    (void)self;
    if (st && ev && xe && d) {
        pthread_mutex_lock(&mu);
        n = eng_export_events(bars, from_top ? 1 : 0, st, ev, X_EVENTS, &ticks, &per);
        pthread_mutex_unlock(&mu);
    }
    if (n >= 0) {
        gen1_audio_hold(1);                      /* (the sounds the copy shares stay until it is done) */
        if (gen1_audio_copy(d, &mu))
            n = WAV_NOCOPY;
        else {
            const int rate = d->rate;
            const uint32_t end = (uint32_t)((int64_t)ticks * per * rate / 1000000000LL);
            for (int i = 0; i < n; i++) {
                const int64_t t = (int64_t)ev[i].tick * per + ev[i].ns;
                xe[i].frame = (uint32_t)((t < 0 ? 0 : t) * rate / 1000000000LL);
                xe[i].seq = (uint32_t)i;
                xe[i].len = ev[i].n;
                memcpy(xe[i].m, ev[i].m, 3);
            }
            qsort(xe, (size_t)n, sizeof *xe, xev_cmp);   /* (in time order; the engine's own order where they tie) */
            if (target < 0) {
                x.keep = malloc(sizeof(float) * 2 * ((size_t)end + (size_t)(SND_TAIL_S * rate)));
                x.work = malloc(sizeof *x.work);
            }
            if (target < 0 && (!x.keep || !x.work))
                n = WAV_NOMEM;
            else {
                const int64_t r = snd_export(d, xe, n, end, &x);
                n = r < 0 ? WAV_WRITE : (int)r;
            }
        }
        gen1_audio_hold(0);
    }
    if (n > 0 && info && (*env)->GetArrayLength(env, info) >= 3) {
        const jint v[3] = {(jint)lrintf(x.was * 10.0f), (jint)lrintf(x.got * 10.0f), (jint)lrintf(x.lim * 10.0f)};
        (*env)->SetIntArrayRegion(env, info, 0, 3, v);
    }
    free(x.keep);
    free(x.work);
    free(st);
    free(ev);
    free(xe);
    free(d);
    return n;
}

JNIEXPORT jint JNICALL J(nAudio)(JNIEnv *env, jobject self, jboolean on)
{
    (void)env, (void)self;
    return gen1_audio_set(on ? 1 : 0);
}

JNIEXPORT void JNICALL J(nAudioInfo)(JNIEnv *env, jobject self, jintArray out)
{
    int32_t a[GEN1_AUDIO_NINFO];
    const jsize n = (*env)->GetArrayLength(env, out);
    (void)self;
    gen1_audio_info(a);
    (*env)->SetIntArrayRegion(env, out, 0, n < GEN1_AUDIO_NINFO ? n : GEN1_AUDIO_NINFO, (const jint *)a);
}

/* 0.28.0: Screen recording (gen1_audio_rec); the clock thread opens the stream again within a tenth of a second */
JNIEXPORT void JNICALL J(nAudioRec)(JNIEnv *env, jobject self, jboolean on)
{
    (void)env, (void)self;
    gen1_audio_rec(on ? 1 : 0);
}

/* 0.10.0: the sampler's sounds, from a loader thread: a WAV file's bytes into a slot (its tempo x 10, 0 for a hit,
 * or -1), a slot cleared, a slot's frames / rate / tempo, and the built-in sounds' table (snd_kits). */
JNIEXPORT jint JNICALL J(nSndLoad)(JNIEnv *env, jobject self, jint slot, jbyteArray data, jstring name)
{
    const jsize n = data ? (*env)->GetArrayLength(env, data) : 0;
    jbyte *b;
    const char *nm;
    int r;
    (void)self;
    if (n <= 0)
        return -1;
    b = (*env)->GetByteArrayElements(env, data, 0);
    if (!b)
        return -1;
    nm = name ? (*env)->GetStringUTFChars(env, name, 0) : 0;
    r = gen1_snd_load(slot, (const uint8_t *)b, (size_t)n, nm);
    if (nm)
        (*env)->ReleaseStringUTFChars(env, name, nm);
    (*env)->ReleaseByteArrayElements(env, data, b, JNI_ABORT);
    return r;
}

JNIEXPORT void JNICALL J(nSndClear)(JNIEnv *env, jobject self, jint slot)
{
    (void)env, (void)self;
    gen1_snd_clear(slot);
}

JNIEXPORT void JNICALL J(nSndInfo)(JNIEnv *env, jobject self, jint slot, jintArray out)
{
    int32_t a[5];
    (void)self;
    gen1_snd_info(slot, a);
    if ((*env)->GetArrayLength(env, out) >= 5)
        (*env)->SetIntArrayRegion(env, out, 0, 5, (const jint *)a);
}

JNIEXPORT jint JNICALL J(nSndKits)(JNIEnv *env, jobject self, jint what)
{
    (void)env, (void)self;
    return snd_kits(what);
}

JNIEXPORT jstring JNICALL J(nSndKitsName)(JNIEnv *env, jobject self, jint what, jint i)
{
    (void)self;
    return (*env)->NewStringUTF(env, snd_kits_name(what, i));
}
