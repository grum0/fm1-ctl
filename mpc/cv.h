/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: CV through the MPC's internal `Private` rawmidi port (item 10.3). Off unless chosen.
 *
 * From Open MPC's CV_OUTPUTS.md (open-mpc/mpc-vst-plugins, MIT, (c) 2026 sd88me), measured on a Live III, OS
 * 3.10.1: the CV jacks are fed through the rawmidi port named "Private" (card and device found by name, never
 * hard-coded); slot 0 is CC 0 (high 7 bits) then CC 1 (low 7 bits) on channel 16, 0..16383 for 0..5 V; MPC refreshes
 * a slot it drives about 250 times a second. Other slots' CC numbers (2n, 2n+1 here) are a guess. Not seen on a
 * Live II, and no plugin has written to the port before; the same port carries the MPC's panel and LED traffic.
 *
 *  - Watch (read-only): finds the port and reads its byte counters from /proc/asound, so the report shows whether
 *    the Live II has it and how much the MPC writes there with and without a CV track playing. Never opens it.
 *  - Ramp: opens only the port's output, non-blocking and shared (append), and writes a slow triangle to one slot
 *    while the transport plays; 0 V again on stop. If the MPC holds the port exclusively, the open fails cleanly.
 *
 * Everything here runs on the plugin's worker thread, never the audio thread. */
#ifndef GEN1_CV_H
#define GEN1_CV_H

#include <stddef.h>

typedef struct {
    int found;
    int card, device, sub;          /* hw:card,device,sub */
    char card_name[48];
    char mode[24];                  /* the MPC's open mode from /proc ("append", "exclusive"), if shown */
    unsigned long tx;               /* bytes sent to the port so far, from /proc */
    int tx_ok;
} cv_port;

/* Pure helpers (host-tested). */
unsigned cv_ramp(double t, double period, double level);           /* triangle 0..level..0, 14 bits */
int cv_msg(int slot, unsigned value, unsigned char out[6]);         /* BF 2n hi BF 2n+1 lo; returns 6 */
/* From the text of /proc/asound/cardN/midiD: the "Tx bytes" and "Mode" of output substream `sub`. */
int cv_parse_proc(const char *text, int sub, unsigned long *tx, char *mode, size_t mode_len);

/* Worker-thread side (ALSA control and /proc). */
int cv_find(cv_port *p);                    /* 1 if a rawmidi output named "...Private" was found */
int cv_read_tx(cv_port *p);                 /* refreshes p->tx and p->mode; 1 on success */
size_t cv_list_ports(char *buf, size_t len);/* every rawmidi subdevice: "hw:c,d,s in/out name" lines */

typedef struct {
    void *out;          /* snd_rawmidi_t * */
    int err;            /* last error (negative errno), 0 if none */
    unsigned long writes, fails;
} cv_writer;

int cv_open(cv_writer *w, const cv_port *p);     /* 0 or a negative errno */
void cv_write(cv_writer *w, int slot, unsigned value);
void cv_close(cv_writer *w);

#endif
