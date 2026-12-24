/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GEN-1 for Android: the built-in sounds' output. See gen1_audio.h.
 *
 * The engine stamps every message with the time it should sound (CLOCK_MONOTONIC) and makes them up to
 * ENG_LOOKAHEAD_NS ahead; the data callback works out when the first frame it fills will be heard (the stream's
 * timestamp) and has the kits place each message on its frame. When the output's latency is longer than the
 * engine's look-ahead (a slow audio path, Bluetooth), every timed message is delayed by the same amount, so the
 * timing stays steady instead of late notes jumping to the next block: the delay grows to what the stream needs
 * and stays (it starts at 0 each time the stream opens). Messages marked now (keys, pads, sliders) play at once.
 *
 * Screen recording (0.28.0). Android's screen recorder takes the sound from the system's mixer (AudioPlaybackCapture). A
 * low-latency stream can be MMAP, which goes to the hardware beside that mixer, so the recording is silent. With the
 * switch on the stream asks for no performance mode, which AAudio never gives MMAP; the path is longer, and the delay
 * above grows to it. The clock thread opens the stream again in the other mode, as after a lost one: the notes sounding go
 * on where they were, and those stamped while no stream ran are left out (snd_resume) rather than played in a bunch.
 *
 * The callback (the audio thread) takes no lock, allocates nothing and logs nothing. Opening and closing are under
 * their own mutex, never the engine's; a stream lost (headphones pulled, a USB card unplugged) is opened again by
 * the clock thread, between its turns, as AAudio asks (not from the error callback). */
#include <aaudio/AAudio.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gen1_audio.h"
#include "gen1_align.h"

snd_t gen1_snd;
static pthread_mutex_t amu = PTHREAD_MUTEX_INITIALIZER;
static AAudioStream *stream;
static int want, lost, last_err;                 /* (atomic) */
static int32_t a_rate, a_burst, a_buf, a_xruns, a_lag_ms;   /* (atomic copies for the screen) */
static int rec;                                  /* (atomic) 0.28.0: Screen recording is on */
static int a_rec, a_mmap = -1;                   /* (amu) the stream open now: in that mode; MMAP (-1: not known) */
static int64_t polled;

/* the audio thread's own */
static int64_t lag, ref_frame, ref_ns, ts_next;
static int fresh;                                /* (0.28.0) the stream's first block is still to come */

static int64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* 0.16.0, the WAV export: a copy of the sounds asked of the audio thread (it owns them while the stream runs) */
enum { SNAP_IDLE, SNAP_ASKED, SNAP_COPYING, SNAP_DONE };
static int snap;                                 /* (atomic) */
static snd_t *snap_dst;

static aaudio_data_callback_result_t on_data(AAudioStream *st, void *ud, void *data, int32_t n)
{
    const int64_t now = mono_ns(), written = AAudioStream_getFramesWritten(st);
    const int32_t rate = a_rate > 0 ? a_rate : 48000;
    const int64_t span = (int64_t)n * 1000000000LL / rate;
    int64_t t0, late;
    (void)ud;
    if (written >= ts_next) {                    /* (the stream's timestamp, four times a second) */
        int64_t fp = 0, tn = 0;
        if (AAudioStream_getTimestamp(st, CLOCK_MONOTONIC, &fp, &tn) == AAUDIO_OK && tn > 0) {
            ref_frame = fp;
            ref_ns = tn;
        }
        ts_next = written + rate / 4;
    }
    if (ref_ns)                                  /* when this block's first frame is heard */
        t0 = ref_ns + (written - ref_frame) * 1000000000LL / rate;
    else
        t0 = now + (int64_t)AAudioStream_getBufferSizeInFrames(st) * 1000000000LL / rate;
    lag = align_lag(lag, t0, now, span);         /* the delay a timed message needs to be in the queue in time */
    if (fresh) {                                 /* (0.28.0: nothing from while no stream ran) */
        fresh = 0;
        snd_resume(&gen1_snd, t0 - lag + ALIGN_RESUME_NS);
    }
    late = snd_render(&gen1_snd, (float *)data, n, t0 - lag);
    if (__atomic_load_n(&snap, __ATOMIC_ACQUIRE) == SNAP_ASKED) {   /* (0.16.0: the WAV export's copy, between blocks) */
        int asked = SNAP_ASKED;
        if (__atomic_compare_exchange_n(&snap, &asked, SNAP_COPYING, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            snd_copy(snap_dst, &gen1_snd);
            __atomic_store_n(&snap, SNAP_DONE, __ATOMIC_RELEASE);
        }
    }
    lag = align_more(lag, late);                 /* (one came late all the same: more delay from now on) */
    __atomic_store_n(&a_lag_ms, (int32_t)(lag / 1000000), __ATOMIC_RELAXED);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void on_error(AAudioStream *st, void *ud, aaudio_result_t err)
{
    (void)st, (void)ud;
    __atomic_store_n(&last_err, (int)err, __ATOMIC_RELAXED);
    __atomic_store_n(&lost, 1, __ATOMIC_RELEASE);
}

static void close_stream(void)                   /* (amu held) */
{
    if (!stream)
        return;
    AAudioStream_requestStop(stream);
    AAudioStream_close(stream);
    stream = 0;
    __atomic_store_n(&a_lag_ms, 0, __ATOMIC_RELAXED);   /* (0.28.0: MIDI out waits for no one) */
}

/* 0.28.0, for the Rig page: is the stream on MMAP (1), or not (0)? The function is in the system's library but not in the
 * NDK's headers (Oboe asks the same way); -1 when it isn't there. Never on the audio thread. */
static int mmap_used(AAudioStream *st)           /* (amu held) */
{
    static int looked;
    static bool (*used)(AAudioStream *);
    if (!looked) {
        void *lib = dlopen("libaaudio.so", RTLD_NOW), *f = lib ? dlsym(lib, "AAudioStream_isMMapUsed") : 0;
        memcpy(&used, &f, sizeof used);
        looked = 1;
    }
    return used ? used(st) : -1;
}

static int open_stream(void)                     /* (amu held) */
{
    AAudioStreamBuilder *b = 0;
    AAudioStream *st = 0;
    const int recording = __atomic_load_n(&rec, __ATOMIC_RELAXED);
    aaudio_result_t r = AAudio_createStreamBuilder(&b);
    if (r != AAUDIO_OK)
        return r;
    AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setPerformanceMode(b, recording ? AAUDIO_PERFORMANCE_MODE_NONE : AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
    AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
    AAudioStreamBuilder_setDataCallback(b, on_data, 0);
    AAudioStreamBuilder_setErrorCallback(b, on_error, 0);
    a_rec = recording;                           /* (tried, whether it opens or not) */
    r = AAudioStreamBuilder_openStream(b, &st);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK)
        return r;
    if (AAudioStream_getFormat(st) != AAUDIO_FORMAT_PCM_FLOAT || AAudioStream_getChannelCount(st) != 2) {
        AAudioStream_close(st);
        return AAUDIO_ERROR_UNIMPLEMENTED;
    }
    a_rate = AAudioStream_getSampleRate(st);
    a_burst = AAudioStream_getFramesPerBurst(st);
    if (a_burst > 0 && !recording)               /* (recording: the mixer's own size, or its first second would crackle) */
        AAudioStream_setBufferSizeInFrames(st, 2 * a_burst);   /* (two bursts: grown after an underrun) */
    a_buf = AAudioStream_getBufferSizeInFrames(st);
    a_xruns = 0;
    a_mmap = mmap_used(st);
    snd_set_rate(&gen1_snd, a_rate);             /* (no callback yet) */
    lag = ref_frame = ref_ns = ts_next = 0;
    fresh = 1;
    __atomic_store_n(&a_lag_ms, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&lost, 0, __ATOMIC_RELAXED);
    r = AAudioStream_requestStart(st);
    if (r != AAUDIO_OK) {
        AAudioStream_close(st);
        return r;
    }
    stream = st;
    return AAUDIO_OK;
}

/* ------------------------------------------------------------------ the sampler's sounds (0.10.0) --- *
 * A slot's sound is one allocation (the description, then the frames). A replaced one waits in `retired` until the
 * engine's epoch has moved on by 2 (no block can still hold it) or no stream is open, then is freed. */
#define NRETIRED SND_NSLOT                       /* (every slot's sound replaced at once) */
static pthread_mutex_t lmu = PTHREAD_MUTEX_INITIALIZER;   /* (the loaders; never the audio thread) */
static struct { snd_sample_t *d; uint32_t epoch; } retired[NRETIRED];

static int holding;                              /* (lmu) 0.16.0: a WAV export reads the sounds: none freed */

static void reap(int no_stream)                  /* (lmu held) */
{
    const uint32_t now = snd_epoch(&gen1_snd);
    if (holding)
        return;
    for (int i = 0; i < NRETIRED; i++)
        if (retired[i].d && (no_stream || now - retired[i].epoch >= 2u)) {
            free(retired[i].d);
            retired[i].d = 0;
        }
}

static int retire(snd_sample_t *d)               /* (lmu held) 0, or -1 when there is no room yet */
{
    if (!d)
        return 0;
    for (int i = 0; i < NRETIRED; i++)
        if (!retired[i].d) {
            retired[i].d = d;
            retired[i].epoch = snd_epoch(&gen1_snd);
            return 0;
        }
    return -1;
}

static int put(int slot, snd_sample_t *d)        /* (lmu held) */
{
    snd_sample_t *old = (snd_sample_t *)(uintptr_t)snd_slot_get(&gen1_snd, slot);
    reap(0);
    if (old && retire(old))
        return -1;                               /* (too many waiting: try again shortly) */
    snd_slot_set(&gen1_snd, slot, d);
    return 0;
}

int gen1_snd_load(int slot, const uint8_t *wav, size_t len, const char *name)
{
    uint32_t frames = 0, rate = 0;
    snd_sample_t *d;
    int bpm10, r;
    if (slot < 0 || slot >= SND_NSLOT || snd_wav_info(wav, len, &frames, &rate) || frames < 2 || frames > 192000u * 60u)
        return -1;
    d = malloc(sizeof *d + (size_t)frames * sizeof(int16_t));
    if (!d)
        return -1;
    if (snd_wav_decode(wav, len, (int16_t *)(d + 1), frames) != (int)frames) {
        free(d);
        return -1;
    }
    d->pcm = (const int16_t *)(d + 1);
    d->frames = frames;
    d->rate = rate;
    d->bpm10 = (uint16_t)(snd_kits_bpm(slot) * 10);
    d->alt10 = 0;
    d->cut = 0;
    if (slot >= SND_USER0) {                     /* (0.22.0: the tempo and the bars from the sound itself, if need be) */
        beat_work_t *w = malloc(sizeof *w);
        snd_break_fit(d, name ? name : "", w);
        free(w);
    }
    bpm10 = d->bpm10;
    pthread_mutex_lock(&lmu);
    r = put(slot, d);
    pthread_mutex_unlock(&lmu);
    if (r) {
        free(d);
        return -1;
    }
    return bpm10;
}

void gen1_snd_clear(int slot)
{
    if (slot < 0 || slot >= SND_NSLOT)
        return;
    pthread_mutex_lock(&lmu);
    put(slot, 0);
    pthread_mutex_unlock(&lmu);
}

void gen1_snd_info(int slot, int32_t out[5])
{
    const snd_sample_t *d = snd_slot_get(&gen1_snd, slot);
    out[0] = d ? (int32_t)d->frames : 0;
    out[1] = d ? (int32_t)d->rate : 0;
    out[2] = d ? d->bpm10 : 0;
    out[3] = d ? d->cut : 0;
    out[4] = d ? d->alt10 : 0;
}

void gen1_audio_init(void)
{
    snd_init(&gen1_snd, 48000);
}

int gen1_audio_set(int on)
{
    int r = 0;
    pthread_mutex_lock(&amu);
    __atomic_store_n(&want, on != 0, __ATOMIC_RELAXED);
    if (on && !stream)
        r = open_stream();
    else if (!on)
        close_stream();
    __atomic_store_n(&last_err, r, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&amu);
    return r;
}

void gen1_audio_poll(void)
{
    const int64_t now = mono_ns();
    if (now - polled < 100000000LL)              /* (ten times a second is plenty) */
        return;
    polled = now;
    pthread_mutex_lock(&amu);
    pthread_mutex_lock(&lmu);
    reap(!stream);                               /* (0.10.0: replaced sounds no block can hold any more) */
    pthread_mutex_unlock(&lmu);
    if (!__atomic_load_n(&want, __ATOMIC_RELAXED)) {
        pthread_mutex_unlock(&amu);
        return;
    }
    if (__atomic_load_n(&lost, __ATOMIC_ACQUIRE) || !stream ||   /* lost, or failed to open: try again */
        a_rec != __atomic_load_n(&rec, __ATOMIC_RELAXED)) {      /* 0.28.0: or Screen recording switched */
        close_stream();
        __atomic_store_n(&last_err, open_stream(), __ATOMIC_RELAXED);
    } else {
        const int32_t x = AAudioStream_getXRunCount(stream);
        if (x > a_xruns) {                       /* underruns: a burst more of buffer (and the delay follows) */
            const int32_t cap = AAudioStream_getBufferCapacityInFrames(stream);
            if (a_burst > 0 && a_buf + a_burst <= cap)
                AAudioStream_setBufferSizeInFrames(stream, a_buf + a_burst);
            a_buf = AAudioStream_getBufferSizeInFrames(stream);
            a_xruns = x;
        }
    }
    pthread_mutex_unlock(&amu);
}

void gen1_audio_rec(int on) { __atomic_store_n(&rec, on != 0, __ATOMIC_RELAXED); }

int64_t gen1_audio_out_lag(void)
{
    return __atomic_load_n(&rec, __ATOMIC_RELAXED) ? (int64_t)__atomic_load_n(&a_lag_ms, __ATOMIC_RELAXED) * 1000000LL : 0;
}

void gen1_audio_hold(int on)
{
    pthread_mutex_lock(&lmu);
    holding += on ? 1 : -1;
    if (holding < 0)
        holding = 0;
    pthread_mutex_unlock(&lmu);
}

int gen1_audio_copy(snd_t *dst, pthread_mutex_t *engine)
{
    struct timespec nap = {0, 5000000};
    int asked = SNAP_ASKED;
    snap_dst = dst;
    __atomic_store_n(&snap, SNAP_ASKED, __ATOMIC_RELEASE);
    for (int i = 0; i < 100 && __atomic_load_n(&snap, __ATOMIC_ACQUIRE) != SNAP_DONE; i++)
        nanosleep(&nap, 0);                      /* (half a second at most: a running stream answers in a block) */
    if (!__atomic_compare_exchange_n(&snap, &asked, SNAP_IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&snap, __ATOMIC_ACQUIRE) != SNAP_DONE)   /* (copying or copied) */
            nanosleep(&nap, 0);
        __atomic_store_n(&snap, SNAP_IDLE, __ATOMIC_RELAXED);
        return 0;
    }
    /* no audio thread answered: no stream runs, so the sounds are the queue's writer's (under the engine's lock) */
    pthread_mutex_lock(engine);
    pthread_mutex_lock(&amu);
    if (!stream)
        snd_copy(dst, &gen1_snd);
    pthread_mutex_unlock(&amu);
    pthread_mutex_unlock(engine);
    return stream ? -1 : 0;
}

void gen1_audio_info(int32_t out[GEN1_AUDIO_NINFO])
{
    pthread_mutex_lock(&amu);
    out[0] = stream != 0;
    out[1] = a_rate;
    out[2] = a_burst;
    out[3] = a_buf;
    out[4] = __atomic_load_n(&a_lag_ms, __ATOMIC_RELAXED);
    out[5] = a_xruns;
    out[6] = (int32_t)__atomic_load_n(&gen1_snd.dropped, __ATOMIC_RELAXED);
    out[7] = __atomic_load_n(&last_err, __ATOMIC_RELAXED);
    out[8] = a_rec;
    out[9] = stream ? a_mmap : -1;
    pthread_mutex_unlock(&amu);
}
