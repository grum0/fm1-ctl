/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: MIDI out (see out.h). */
#include <alsa/asoundlib.h>
#include <string.h>

#include "out.h"

static unsigned long ld(const unsigned long *c) { return __atomic_load_n(c, __ATOMIC_RELAXED); }
static void add(unsigned long *c, unsigned long n) { __atomic_store_n(c, ld(c) + n, __ATOMIC_RELAXED); }

void out_init(out_t *o)
{
    memset(o, 0, sizeof *o);
    o->client = -1;
    o->queue = -1;
    for (int i = 0; i < OUT_PORTS; i++)
        o->port[i] = -1;
    ring_reset(&o->ring);
}

int out_open(out_t *o, const char *client_name, const char *const port_names[OUT_PORTS])
{
    if (o->seq)
        return 0;
    snd_seq_t *seq = NULL;
    int r = snd_seq_open(&seq, "default", SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK);
    if (r < 0) {
        o->open_err = r;
        return r;
    }
    o->seq = seq;
    snd_seq_set_client_name(seq, client_name);
    o->client = snd_seq_client_id(seq);
    for (int i = 0; i < OUT_PORTS; i++)
        o->port[i] = snd_seq_create_simple_port(seq, port_names[i],
                                                SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                                SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    /* The queue for Queue timing; started now and left running. If it fails, Queue falls back to direct. */
    o->queue = snd_seq_alloc_named_queue(seq, client_name);
    if (o->queue >= 0) {
        snd_seq_start_queue(seq, o->queue, NULL);
        snd_seq_drain_output(seq);
    }
    return 0;
}

int out_to_seq(const tp_ev *v, void *seq_ev)
{
    snd_seq_event_t *ev = (snd_seq_event_t *)seq_ev;
    const int ch = v->st & 15;
    switch (v->st & 0xF0) {                 /* 0.4.0: every channel message GEN-1 sends (CCs, bends, programs) */
    case 0x90: snd_seq_ev_set_noteon(ev, ch, v->note & 127, v->vel & 127); return 1;
    case 0x80: snd_seq_ev_set_noteoff(ev, ch, v->note & 127, v->vel & 127); return 1;
    case 0xA0: snd_seq_ev_set_keypress(ev, ch, v->note & 127, v->vel & 127); return 1;
    case 0xB0: snd_seq_ev_set_controller(ev, ch, v->note & 127, v->vel & 127); return 1;
    case 0xC0: snd_seq_ev_set_pgmchange(ev, ch, v->note & 127); return 1;
    case 0xD0: snd_seq_ev_set_chanpress(ev, ch, v->note & 127); return 1;
    case 0xE0: snd_seq_ev_set_pitchbend(ev, ch, ((v->vel & 127) << 7 | (v->note & 127)) - 8192); return 1;
    default: return 0;
    }
}

static int send_one(out_t *o, const tp_ev *v, int queued, double when)
{
    snd_seq_t *seq = (snd_seq_t *)o->seq;
    if (!seq || v->port >= OUT_PORTS || o->port[v->port] < 0)
        return 0;
    snd_seq_event_t ev;
    snd_seq_ev_clear(&ev);
    snd_seq_ev_set_source(&ev, o->port[v->port]);
    snd_seq_ev_set_subs(&ev);
    if (queued && o->queue >= 0) {
        snd_seq_real_time_t rt;
        if (when < 0.0)
            when = 0.0;
        rt.tv_sec = (unsigned)when;
        rt.tv_nsec = (unsigned)((when - (double)rt.tv_sec) * 1e9);
        snd_seq_ev_schedule_real(&ev, o->queue, 1, &rt); /* relative to the queue's time now */
    } else {
        snd_seq_ev_set_direct(&ev);
    }
    if (!out_to_seq(v, &ev))
        return 1;                           /* system bytes: never placed by the bridge */
    return snd_seq_event_output_direct(seq, &ev) >= 0;
}

static void count(out_t *o, int ok)
{
    if (ok)
        add(&o->sent, 1);
    else
        add(&o->failed, 1);
}

void out_block(out_t *o, const tp_ev *ev, int n, int frames, double sr, int queue_mode, int delay)
{
    if (delay < 0)
        delay = 0;
    const int queued = queue_mode && o->queue >= 0;
    for (int i = 0; i < n; i++) {
        if (queued) {
            count(o, send_one(o, &ev[i], 1, (double)(ev[i].frame + delay) / sr));
        } else if (delay == 0 && ring_count(&o->ring) == 0) {
            count(o, send_one(o, &ev[i], 0, 0.0));
        } else if (!ring_push(&o->ring, &ev[i], o->clock + (uint32_t)(ev[i].frame + delay))) {
            add(&o->dropped, 1);
        }
    }
    /* Direct output's waiting events whose time falls in this block (also drains the ring after a switch to
     * Queue or to no delay). */
    const tp_ev *v;
    while ((v = ring_pop_due(&o->ring, o->clock + (uint32_t)frames)) != NULL)
        count(o, send_one(o, v, 0, 0.0));
    unsigned long q = ring_count(&o->ring);
    if (q > ld(&o->queued_max))
        __atomic_store_n(&o->queued_max, q, __ATOMIC_RELAXED);
    o->clock += (uint32_t)frames;
}

void out_flush_now(out_t *o, const tp_ev *offs, int n)
{
    snd_seq_t *seq = (snd_seq_t *)o->seq;
    if (seq && o->queue >= 0) {
        /* note-ons still waiting on the queue would sound after the offs below: drop them, keep the offs */
        snd_seq_remove_events_t *rm;
        if (snd_seq_remove_events_malloc(&rm) >= 0) {
            snd_seq_remove_events_set_queue(rm, o->queue);
            snd_seq_remove_events_set_condition(rm, SND_SEQ_REMOVE_OUTPUT | SND_SEQ_REMOVE_IGNORE_OFF);
            snd_seq_remove_events(seq, rm);
            snd_seq_remove_events_free(rm);
        }
    }
    const tp_ev *v;
    while ((v = ring_pop_any(&o->ring)) != NULL)
        if ((v->st & 0xF0) == 0x80)
            count(o, send_one(o, v, 0, 0.0));
    for (int i = 0; i < n; i++)
        count(o, send_one(o, &offs[i], 0, 0.0));
}

void out_close(out_t *o)
{
    snd_seq_t *seq = (snd_seq_t *)o->seq;
    if (!seq)
        return;
    if (o->queue >= 0) {
        snd_seq_stop_queue(seq, o->queue, NULL);
        snd_seq_drain_output(seq);
        snd_seq_free_queue(seq, o->queue);
    }
    snd_seq_close(seq);
    o->seq = NULL;
}
