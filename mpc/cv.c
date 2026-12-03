/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin: CV through the `Private` port (see cv.h). Worker thread only. */
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <string.h>

#include "cv.h"

unsigned cv_ramp(double t, double period, double level)
{
    if (period <= 0.0 || t < 0.0)
        return 0;
    if (level < 0.0) level = 0.0;
    if (level > 1.0) level = 1.0;
    double x = t / period;
    x -= (double)(long)x;
    double tri = x < 0.5 ? 2.0 * x : 2.0 - 2.0 * x;
    unsigned v = (unsigned)(tri * level * 16383.0 + 0.5);
    return v > 16383u ? 16383u : v;
}

int cv_msg(int slot, unsigned value, unsigned char out[6])
{
    if (value > 16383u)
        value = 16383u;
    slot &= 15;
    out[0] = 0xBF; out[1] = (unsigned char)(2 * slot);     out[2] = (unsigned char)(value >> 7);
    out[3] = 0xBF; out[4] = (unsigned char)(2 * slot + 1); out[5] = (unsigned char)(value & 0x7F);
    return 6;
}

int cv_parse_proc(const char *text, int sub, unsigned long *tx, char *mode, size_t mode_len)
{
    char want[24];
    snprintf(want, sizeof want, "Output %d\n", sub);
    const char *p = text;
    /* the substream's block starts at the beginning of a line */
    for (;;) {
        p = strstr(p, want);
        if (!p)
            return 0;
        if (p == text || p[-1] == '\n')
            break;
        p++;
    }
    p += strlen(want);
    const char *end = strstr(p, "\nInput ");
    const char *next = strstr(p, "\nOutput ");
    if (!end || (next && next < end))
        end = next;
    const char *t = strstr(p, "Tx bytes");
    if (!t || (end && t > end))
        return 0;
    t = strchr(t, ':');
    if (!t || sscanf(t + 1, "%lu", tx) != 1)
        return 0;
    if (mode && mode_len) {
        mode[0] = 0;
        const char *m = strstr(p, "Mode");
        if (m && (!end || m < end) && (m = strchr(m, ':'))) {
            m++;
            while (*m == ' ')
                m++;
            size_t n = strcspn(m, "\n");
            if (n >= mode_len)
                n = mode_len - 1;
            memcpy(mode, m, n);
            mode[n] = 0;
        }
    }
    return 1;
}

/* Calls fn for every rawmidi subdevice of every card; stops when fn returns nonzero. */
typedef int (*port_fn)(int card, int dev, int sub, int output, const char *name, const char *card_name, void *u);

static int each_port(port_fn fn, void *u)
{
    int card = -1;
    snd_rawmidi_info_t *info;
    snd_ctl_card_info_t *ci;
    snd_rawmidi_info_alloca(&info);
    snd_ctl_card_info_alloca(&ci);
    while (snd_card_next(&card) >= 0 && card >= 0) {
        char hw[16];
        snprintf(hw, sizeof hw, "hw:%d", card);
        snd_ctl_t *ctl;
        if (snd_ctl_open(&ctl, hw, 0) < 0)
            continue;
        const char *cname = snd_ctl_card_info(ctl, ci) >= 0 ? snd_ctl_card_info_get_name(ci) : "";
        int dev = -1;
        while (snd_ctl_rawmidi_next_device(ctl, &dev) >= 0 && dev >= 0) {
            for (int output = 1; output >= 0; output--) {
                snd_rawmidi_info_set_device(info, (unsigned)dev);
                snd_rawmidi_info_set_stream(info, output ? SND_RAWMIDI_STREAM_OUTPUT : SND_RAWMIDI_STREAM_INPUT);
                snd_rawmidi_info_set_subdevice(info, 0);
                if (snd_ctl_rawmidi_info(ctl, info) < 0)
                    continue;
                int subs = (int)snd_rawmidi_info_get_subdevices_count(info);
                for (int sub = 0; sub < subs; sub++) {
                    snd_rawmidi_info_set_subdevice(info, (unsigned)sub);
                    if (snd_ctl_rawmidi_info(ctl, info) < 0)
                        continue;
                    if (fn(card, dev, sub, output, snd_rawmidi_info_get_subdevice_name(info), cname, u)) {
                        snd_ctl_close(ctl);
                        return 1;
                    }
                }
            }
        }
        snd_ctl_close(ctl);
    }
    return 0;
}

static int find_fn(int card, int dev, int sub, int output, const char *name, const char *card_name, void *u)
{
    cv_port *p = (cv_port *)u;
    if (!output || !name || !strstr(name, "Private"))
        return 0;
    p->found = 1;
    p->card = card; p->device = dev; p->sub = sub;
    snprintf(p->card_name, sizeof p->card_name, "%s", card_name ? card_name : "");
    return 1;
}

int cv_find(cv_port *p)
{
    memset(p, 0, sizeof *p);
    each_port(find_fn, p);
    return p->found;
}

int cv_read_tx(cv_port *p)
{
    p->tx_ok = 0;
    if (!p->found)
        return 0;
    char path[64], text[2048];
    snprintf(path, sizeof path, "/proc/asound/card%d/midi%d", p->card, p->device);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    p->tx_ok = cv_parse_proc(text, p->sub, &p->tx, p->mode, sizeof p->mode);
    return p->tx_ok;
}

typedef struct { char *buf; size_t len, used; } list_ctx;

static int list_fn(int card, int dev, int sub, int output, const char *name, const char *card_name, void *u)
{
    list_ctx *c = (list_ctx *)u;
    (void)card_name;
    if (c->used + 1 < c->len) {
        int n = snprintf(c->buf + c->used, c->len - c->used, "  hw:%d,%d,%d %-3s %s\n", card, dev, sub,
                         output ? "out" : "in", name ? name : "");
        if (n > 0)
            c->used += (size_t)n < c->len - c->used ? (size_t)n : c->len - c->used - 1;
    }
    return 0;
}

size_t cv_list_ports(char *buf, size_t len)
{
    if (!len)
        return 0;
    list_ctx c = { buf, len, 0 };
    buf[0] = 0;
    each_port(list_fn, &c);
    return c.used;
}

int cv_open(cv_writer *w, const cv_port *p)
{
    memset(w, 0, sizeof *w);
    if (!p->found)
        return w->err = -ENODEV;
    char name[32];
    snprintf(name, sizeof name, "hw:%d,%d,%d", p->card, p->device, p->sub);
    snd_rawmidi_t *out = NULL;
    /* output only (never the input, which is the MPC's), shared, non-blocking */
    int r = snd_rawmidi_open(NULL, &out, name, SND_RAWMIDI_NONBLOCK | SND_RAWMIDI_APPEND);
    if (r < 0)
        return w->err = r;
    w->out = out;
    return 0;
}

void cv_write(cv_writer *w, int slot, unsigned value)
{
    if (!w->out)
        return;
    unsigned char m[6];
    cv_msg(slot, value, m);
    ssize_t r = snd_rawmidi_write((snd_rawmidi_t *)w->out, m, sizeof m);
    if (r == (ssize_t)sizeof m) {
        w->writes++;
    } else {
        w->fails++;
        w->err = r < 0 ? (int)r : -EIO;
    }
}

void cv_close(cv_writer *w)
{
    if (w->out)
        snd_rawmidi_close((snd_rawmidi_t *)w->out);
    w->out = NULL;
}
