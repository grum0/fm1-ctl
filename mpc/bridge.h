/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin (work-order item 10.4): GEN-1's portable core driven by the MPC's transport.
 *
 * The spans of xport.h become song subticks (96 a quarter note, song position 0 at the top) for the engine's
 * host-driven render (`eng_render`, 0.5.0); its messages come back through the sink with their times and are
 * placed in the block as events for out.c. A span that doesn't continue the last one (Start, a jump, the loop
 * start) locates the engine there, as a Song Position Pointer does; a stop stops it, which ends its notes.
 *
 * The engine keeps its state in file statics, so there is one per process: only one plugin copy may use it
 * (br_claim). Everything here runs on the audio thread except br_open / br_close. Plain C, no allocation, no
 * blocking. */
#ifndef GEN1_BRIDGE_H
#define GEN1_BRIDGE_H

#include <stdint.h>

#include "testpat.h"
#include "xport.h"

/* The engine set up with its defaults (Grumo's channels); the clock internal and silent. Not on the audio thread. */
void br_open(void);

/* Back to the engine's defaults, transport stopped (tests; a fresh start). Not on the audio thread. */
void br_reinit(void);

/* One copy owns the engine: 1 if `owner` has it (taken if free). br_release gives it back. Any thread (atomic):
 * a copy without it tries again on its audio thread, so it takes over when the owner closes (0.4.1). */
int br_claim(const void *owner);
void br_release(const void *owner);
int br_owned(void);                      /* 0.5.4: 1 if a copy has the engine */

/* A setting, by the engine's id (gen1_engine.h F_*), clamped by the engine. Audio thread. */
void br_set(int id, int value, int64_t now_ns);
int br_get(int id);
/* Several at once, as a preset slot: at once while stopped, at the next bar line while playing (eng_set_many). */
void br_set_many(const int *ids, const int *vals, int n, int64_t now_ns);
/* 0.4.3: 1 while such a set still waits for its bar line (eng_many_waiting). */
int br_many_waiting(void);
/* 0.4.2: where each channel's messages go when br_block / br_stop / br_panic get port -1 (0 All, 1-4 A-D); any
 * other port puts them all on that port. Audio thread. */
void br_route(const uint8_t map[16]);
/* 0.4.2: the app's panic (eng_panic): every note off, then all notes off, all sound off, reset controllers (not
 * the Tanzbaer's or the ST-224's) and pitch bend centred on every channel; the transport goes on. */
int br_panic(int64_t now_ns, double sr, int port, tp_ev *out, int max, unsigned long *dropped);

/* 0.4.1: the Tanzbaer's sound per style and key, as the app sends it from its screen's side (Store.kt,
 * applyTanzSound, with the app's defaults: the sound follows the style, Kick tune = Style, Cowbell pitch = Style).
 * Sets the cowbell's line on or off for the style (F_BELL), then gives the CCs and the drums' channel (0..15);
 * returns how many (0: the drums are off or not on the Tanzbaer); cc and val hold ENG_TANZ_MAX. Audio thread. */
int br_tanz(int bell_mode, uint8_t *cc, uint8_t *val, int *chan, int64_t now_ns);   /* bell_mode: BELL_* (0.7.3) */
/* What the Tanzbaer's sound depends on (style, key, scale, the drums' part and device, sound locks): a change in
 * these means sending it again. */
void br_tanz_sig(int sig[7]);
/* Where the song is: the bar and the 16th the engine plays (a waiting change is made in the last beat before its
 * bar line, so the bar after it is made with it). */
void br_where(uint32_t *bar, int *step);

/* A setting's stable name ("STYLE", "PART0+13") and back (-1 if unknown): constant tables, any thread. */
const char *br_name(int id);
int br_find(const char *name);
int br_default(int id);
void br_range(int id, int *lo, int *hi);

/* One block: the spans (from xp_block, with its flags) at `tempo`, the block's first frame at `block_ns` on the
 * plugin's own clock. Events go to out[0..max) on `port`, frames counted from the block's first (0 or more; an
 * event the engine times after the block keeps its later frame, for Queue timing); returns how many. Messages
 * that don't fit are counted in *dropped. */
int br_block(const xp_span *sp, int nsp, int flags, double tempo, double sr, int64_t block_ns, int port,
             tp_ev *out, int max, unsigned long *dropped);

/* Every note off now (suspend, close, or the source switched away). */
int br_stop(int64_t now_ns, double sr, int port, tp_ev *out, int max, unsigned long *dropped);

#endif
