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
 * The callback (the audio thread) takes no lock, allocates nothing and logs nothing. Opening and closing are under
 * their own mutex, never the engine's; a stream lost (headphones pulled, a USB card unplugged) is opened again by
 * the clock thread, between its turns, as AAudio asks (not from the error callback). */
#include <aaudio/AAudio.h>
#include <pthread.h>
#include <string.h>
#include <time.h>
#include "gen1_audio.h"
#include "gen1_engine.h"

#define PERIOD_NS 4000000LL                      /* the clock thread's period (gen1_jni.c) */
#define MARGIN_NS 3000000LL                      /* for a clock thread that runs late */
#define LAG_MAX_NS 400000000LL

snd_t gen1_snd;
static pthread_mutex_t amu = PTHREAD_MUTEX_INITIALIZER;
static AAudioStream *stream;
static int want, lost, last_err;                 /* (atomic) */
static int32_t a_rate, a_burst, a_buf, a_xruns, a_lag_ms;   /* (atomic copies for the screen) */
static int64_t polled;

/* the audio thread's own */
static int64_t lag, ref_frame, ref_ns, ts_next;

static int64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static aaudio_data_callback_result_t on_data(AAudioStream *st, void *ud, void *data, int32_t n)
{
    const int64_t now = mono_ns(), written = AAudioStream_getFramesWritten(st);
    const int32_t rate = a_rate > 0 ? a_rate : 48000;
    const int64_t span = (int64_t)n * 1000000000LL / rate;
    int64_t t0, need, late;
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
    /* the delay a timed message needs to be in the queue before its block is made */
    need = (t0 - now) + span - (ENG_LOOKAHEAD_NS - PERIOD_NS - MARGIN_NS);
    if (need > lag)
        lag = need > LAG_MAX_NS ? LAG_MAX_NS : (need + 999999) / 1000000 * 1000000;
    late = snd_render(&gen1_snd, (float *)data, n, t0 - lag);
    if (late > 0 && lag < LAG_MAX_NS) {          /* (one came late all the same: more delay from now on) */
        lag += (late + 999999) / 1000000 * 1000000;
        if (lag > LAG_MAX_NS)
            lag = LAG_MAX_NS;
    }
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
}

static int open_stream(void)                     /* (amu held) */
{
    AAudioStreamBuilder *b = 0;
    AAudioStream *st = 0;
    aaudio_result_t r = AAudio_createStreamBuilder(&b);
    if (r != AAUDIO_OK)
        return r;
    AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
    AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
    AAudioStreamBuilder_setDataCallback(b, on_data, 0);
    AAudioStreamBuilder_setErrorCallback(b, on_error, 0);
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
    if (a_burst > 0)
        AAudioStream_setBufferSizeInFrames(st, 2 * a_burst);   /* (two bursts: grown after an underrun) */
    a_buf = AAudioStream_getBufferSizeInFrames(st);
    a_xruns = 0;
    snd_set_rate(&gen1_snd, a_rate);             /* (no callback yet) */
    lag = ref_frame = ref_ns = ts_next = 0;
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
    if (!__atomic_load_n(&want, __ATOMIC_RELAXED))
        return;
    pthread_mutex_lock(&amu);
    if (__atomic_load_n(&lost, __ATOMIC_ACQUIRE) || !stream) {   /* lost, or failed to open: try again */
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

void gen1_audio_info(int32_t out[8])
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
    pthread_mutex_unlock(&amu);
}
