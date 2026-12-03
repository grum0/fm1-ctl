/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: the output delay for direct output (item 10.2). Events wait here, first in first out, until
 * the block that contains their due time (a running sample count); then they go out at that block's start, so the
 * delay is to one block. Fixed size, no allocation, audio thread only. */
#ifndef GEN1_RING_H
#define GEN1_RING_H

#include <stdint.h>

#include "testpat.h"

#define RING_SIZE 256 /* a power of two */

typedef struct {
    tp_ev ev;
    uint32_t due;           /* sample count, wraps (compared by difference) */
} ring_item;

typedef struct {
    uint32_t head, tail;    /* head - tail = items waiting */
    ring_item item[RING_SIZE];
} ring_t;

static inline void ring_reset(ring_t *r) { r->head = r->tail = 0; }
static inline uint32_t ring_count(const ring_t *r) { return r->head - r->tail; }

/* 0 when full (the event is dropped). */
static inline int ring_push(ring_t *r, const tp_ev *ev, uint32_t due)
{
    if (ring_count(r) >= RING_SIZE)
        return 0;
    ring_item *it = &r->item[r->head & (RING_SIZE - 1)];
    it->ev = *ev;
    it->due = due;
    r->head++;
    return 1;
}

/* The next event due before `until`, or NULL. First in first out: a later item never overtakes an earlier one. */
static inline const tp_ev *ring_pop_due(ring_t *r, uint32_t until)
{
    if (r->head == r->tail)
        return 0;
    ring_item *it = &r->item[r->tail & (RING_SIZE - 1)];
    if ((int32_t)(it->due - until) >= 0)
        return 0;
    r->tail++;
    return &it->ev;
}

/* Everything, due or not (for suspend and close). */
static inline const tp_ev *ring_pop_any(ring_t *r)
{
    if (r->head == r->tail)
        return 0;
    return &r->item[r->tail++ & (RING_SIZE - 1)].ev;
}

#endif
