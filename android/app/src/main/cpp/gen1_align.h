/* SPDX-License-Identifier: GPL-3.0-or-later */
/* GEN-1 for Android: when a message is heard, on the phone and at MIDI out (app 0.28.0; the first half is what
 * gen1_audio.c did on its own from 0.9.0). Pure functions, no state of their own, so the host tests run them
 * (host-test/snd_test.c, test_align).
 *
 * The engine stamps a message with the time it should sound and hands it over up to ENG_LOOKAHEAD_NS ahead. A built-in
 * sound also has to get through the phone's audio path. While that path is shorter than the look-ahead, the sound comes
 * out on its stamp. When it is longer, every timed message of the built-in sounds is held back by the same `lag`, so they
 * keep their timing among themselves; and, with Screen recording on and the clock the phone's own, MIDI out is held back
 * as much, so the two stay together. */
#pragma once
#include <stdint.h>
#include "gen1_engine.h"

#define ALIGN_PERIOD_NS 4000000LL                /* the clock thread's period (gen1_jni.c) */
#define ALIGN_MARGIN_NS 3000000LL                /* for a clock thread that runs late */
#define ALIGN_LAG_MAX_NS 400000000LL
#define ALIGN_RESUME_NS 40000000LL               /* a stream opened again while playing: the notes up to this long after its
                                                  * first block are left out (the clock thread is catching up) */
#define ALIGN_DROP INT64_MIN

/* The audio thread, once a block: now, when the block's first frame will be heard (heard) and its length (span) -> the
 * lag, raised to what a timed message needs to be in the queue before its block is made. It never goes down while the
 * stream is open: a delay that moved both ways would be heard. */
static inline int64_t align_lag(int64_t lag, int64_t heard, int64_t now, int64_t span)
{
    const int64_t need = (heard - now) + span - (ENG_LOOKAHEAD_NS - ALIGN_PERIOD_NS - ALIGN_MARGIN_NS);
    if (need <= lag)
        return lag;
    return need > ALIGN_LAG_MAX_NS ? ALIGN_LAG_MAX_NS : (need + 999999) / 1000000 * 1000000;
}
/* ... and when a timed message came late all the same (by late): more from now on */
static inline int64_t align_more(int64_t lag, int64_t late)
{
    if (late <= 0 || lag >= ALIGN_LAG_MAX_NS)
        return lag;
    lag += (late + 999999) / 1000000 * 1000000;
    return lag > ALIGN_LAG_MAX_NS ? ALIGN_LAG_MAX_NS : lag;
}

/* A message for a built-in sound -> snd_push's `now`. direct: from the screen (a key, a slider), not from the engine.
 * What the engine makes at once (a part switched off, a stop) keeps its place behind the notes still held back, or its
 * note-off would go before its note-on and leave the note hanging. */
static inline int align_push(int64_t when, int64_t now, int direct)
{
    return when > now ? 0 : direct ? 1 : 2;
}

/* A message for MIDI out -> when it goes (now or before: at once), or ALIGN_DROP. *last: the engine's last one, 0 at the
 * start. The engine's own never go out of order: when the lag gets shorter (Screen recording off, or the stream opened
 * again), a note-on that would come before what is already on its way is left out, and the rest waits for it, so
 * no note-off passes its note-on. */
static inline int64_t align_out(int64_t *last, int64_t when, int64_t now, int direct, int64_t lag, int note_on)
{
    int64_t t = when + lag;
    if (direct)
        return when <= now ? when : t;
    if (t < *last) {
        if (note_on)
            return ALIGN_DROP;
        t = *last;
    }
    *last = t;
    return t;
}
