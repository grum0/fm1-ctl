/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: MIDI out through the plugin's own ALSA sequencer client (Open MPC's route, see plugin.c).
 *
 * Two ways to send (item 10.2, the Timing parameter):
 *  - Direct: at the start of the block (snd_seq_event_output_direct, as Open MPC's plugins do). Timing to one block
 *    (2.9 ms at 128 frames). An output delay holds events in a ring until the block that contains their due time.
 *  - Queue: each event is put on the client's own ALSA queue, timed relative to now by its place in the block plus
 *    the output delay, so it keeps its position inside the block. The kernel sends it when due. Untested by anyone
 *    on an MPC: the thing 10.2 compares.
 * Either way the audio thread makes one non-blocking system call per event: a full buffer drops the event and
 * counts it. Nothing allocates, locks or logs on the audio thread. */
#ifndef GEN1_OUT_H
#define GEN1_OUT_H

#include <stdint.h>

#include "ring.h"
#include "testpat.h"

/* the plugin's ports: 0 All, 1-4 A-D (Routing 4 ports), 5-11 one per GEN-1 part (0.8.0, Routing Per part: drums,
 * chords, arp, bass, lead, kick, Marble, in the core's part order) */
#define OUT_PORTS 12
#define OUT_PART0 5

typedef struct {
    void *seq;                  /* snd_seq_t * */
    int client, queue;
    int port[OUT_PORTS];
    int open_err;               /* why it could not open (negative errno), 0 if fine */
    ring_t ring;                /* direct output's delay */
    uint32_t clock;             /* samples processed (wraps) */
    /* written by the audio thread, read by the worker: */
    unsigned long sent, failed, dropped, queued_max;
} out_t;

void out_init(out_t *o);
int out_open(out_t *o, const char *client_name, const char *const port_names[OUT_PORTS]);   /* non-RT */
/* Suspend or close: queued note-ons are dropped, note-offs kept, then `n` offs sent at once. Non-RT. */
void out_flush_now(out_t *o, const tp_ev *offs, int n);
void out_close(out_t *o);                                                                    /* non-RT */
/* 0.4.3: one message as an ALSA sequencer event (`seq_ev`: a cleared snd_seq_event_t; its type and data are set,
 * not its source, port or timing). 0 for what isn't sent (system bytes). For the tests too. */
int out_to_seq(const tp_ev *v, void *seq_ev);

/* Audio thread. One block: send `ev[0..n)` (frames inside this block of `frames` at `sr`), by `queue_mode`,
 * `delay` frames late. Then advances the sample clock. */
void out_block(out_t *o, const tp_ev *ev, int n, int frames, double sr, int queue_mode, int delay);

#endif
