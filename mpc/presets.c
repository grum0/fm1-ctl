/* SPDX-License-Identifier: GPL-3.0-only */
/* The app's preset slots on the MPC (0.5.0): see presets.h. A small JSON reader for the app's slot files: objects,
 * arrays, strings, numbers, true / false / null; no recursion (nesting is skipped by counting), no reading past the
 * end, anything malformed rejects the file. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
/* 64-bit directory offsets on the 32-bit MPC: without them glibc's readdir gives up (EOVERFLOW) on file systems
 * with large offsets, as the ARM build's test showed under emulation */
#define _FILE_OFFSET_BITS 64
#include "presets.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char *p, *end;
} cur;

static void ws(cur *c)
{
    while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r'))
        c->p++;
}

static int eat(cur *c, char ch)
{
    ws(c);
    if (c->p < c->end && *c->p == ch) {
        c->p++;
        return 1;
    }
    return 0;
}

static int hexv(char h)
{
    return h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
}

/* Latin-1 letters (U+00C0..U+00FF) without their accents, for the MPC's screen ("Canción" -> "Cancion") */
static const char LATIN1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnoooooxouuuuyty";

static void put_cp(char *out, size_t cap, size_t *n, unsigned cp)
{
    char ch = cp >= 0x20 && cp < 0x7F ? (char)cp : cp >= 0xC0 && cp <= 0xFF ? LATIN1[cp - 0xC0] : '?';
    if (*n + 1 < cap)
        out[(*n)++] = ch;
}

/* A string into out (cut to fit, kept to printable ASCII); out may be NULL to skip it. */
static int str(cur *c, char *out, size_t cap)
{
    size_t n = 0;
    if (!eat(c, '"'))
        return 0;
    while (c->p < c->end) {
        unsigned char ch = (unsigned char)*c->p++;
        if (ch == '"') {
            if (out && cap)
                out[n] = 0;
            return 1;
        }
        if (ch < 0x20)
            return 0;
        unsigned cp = ch;
        if (ch == '\\') {
            if (c->p >= c->end)
                return 0;
            const char e = *c->p++;
            switch (e) {
            case '"': case '\\': case '/': cp = (unsigned char)e; break;
            case 'b': case 'f': case 'n': case 'r': case 't': cp = ' '; break;
            case 'u': {
                if (c->end - c->p < 4)
                    return 0;
                cp = 0;
                for (int k = 0; k < 4; k++) {
                    const int h = hexv(c->p[k]);
                    if (h < 0)
                        return 0;
                    cp = cp << 4 | (unsigned)h;
                }
                c->p += 4;
                break;
            }
            default: return 0;
            }
        } else if (ch >= 0x80) {        /* UTF-8: two-byte letters decoded, longer ones become '?' */
            int more = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : ch >= 0xC0 ? 1 : 0;
            cp = more == 1 ? ch & 0x1Fu : 0x3Fu;
            for (; more > 0; more--) {
                if (c->p >= c->end || ((unsigned char)*c->p & 0xC0) != 0x80)
                    return 0;
                cp = cp << 6 | ((unsigned char)*c->p++ & 0x3Fu);
            }
            if (ch >= 0xE0 || ch < 0xC0)
                cp = '?';
        }
        if (out)
            put_cp(out, cap, &n, cp);
    }
    return 0;
}

/* A number: its integer part, clamped to int32. Fractions and exponents are read past (the app writes integers). */
static int num(cur *c, int32_t *v)
{
    ws(c);
    const char *p = c->p;
    int neg = 0;
    if (p < c->end && *p == '-') {
        neg = 1;
        p++;
    }
    if (p >= c->end || *p < '0' || *p > '9')
        return 0;
    int64_t x = 0;
    while (p < c->end && *p >= '0' && *p <= '9') {
        if (x < 4000000000LL)
            x = x * 10 + (*p - '0');
        p++;
    }
    if (p < c->end && *p == '.') {
        p++;
        while (p < c->end && *p >= '0' && *p <= '9')
            p++;
    }
    if (p < c->end && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < c->end && (*p == '+' || *p == '-'))
            p++;
        while (p < c->end && *p >= '0' && *p <= '9')
            p++;
    }
    if (neg)
        x = -x;
    *v = x > INT32_MAX ? INT32_MAX : x < INT32_MIN ? INT32_MIN : (int32_t)x;
    c->p = p;
    return 1;
}

/* Any value, read past. Objects and arrays by counting their brackets (strings inside read whole). */
static int skip(cur *c)
{
    ws(c);
    if (c->p >= c->end)
        return 0;
    const char ch = *c->p;
    if (ch == '"')
        return str(c, NULL, 0);
    if (ch == '{' || ch == '[') {
        int depth = 0;
        while (c->p < c->end) {
            const char d = *c->p;
            if (d == '"') {
                if (!str(c, NULL, 0))
                    return 0;
                continue;
            }
            c->p++;
            if (d == '{' || d == '[')
                depth++;
            else if (d == '}' || d == ']') {
                if (--depth == 0)
                    return 1;
            }
        }
        return 0;
    }
    int32_t v;
    if (num(c, &v))
        return 1;
    static const char *const LIT[] = { "true", "false", "null" };
    for (int i = 0; i < 3; i++) {
        const size_t l = strlen(LIT[i]);
        if ((size_t)(c->end - c->p) >= l && !memcmp(c->p, LIT[i], l)) {
            c->p += l;
            return 1;
        }
    }
    return 0;
}

static int settings(cur *c, ps_find_fn find, ps_slot *out)
{
    if (!eat(c, '{'))
        return 0;
    if (eat(c, '}'))
        return 1;
    do {
        char key[64];
        int32_t v;
        if (!str(c, key, sizeof key) || !eat(c, ':'))
            return 0;
        ws(c);
        if (c->p < c->end && (*c->p == '-' || (*c->p >= '0' && *c->p <= '9'))) {
            if (!num(c, &v))
                return 0;
            const int id = find(key);
            if (id >= 0 && id < 32768) {
                int k = 0;
                while (k < out->n && out->id[k] != id)
                    k++;
                if (k < UPS_VALS) {
                    out->id[k] = (int16_t)id;
                    out->val[k] = v;
                    if (k == out->n)
                        out->n++;
                }
            }
        } else if (!skip(c)) {
            return 0;
        }
    } while (eat(c, ','));
    return eat(c, '}');
}

int ps_parse(const char *text, size_t len, ps_find_fn find, const char *fallback, ps_slot *out)
{
    cur c = { text, text + len };
    int have = 0;
    memset(out, 0, sizeof *out);
    char name[UPS_NAME] = "";
    if (!text || !eat(&c, '{'))
        return 0;
    if (!eat(&c, '}')) {
        do {
            char key[32];
            if (!str(&c, key, sizeof key) || !eat(&c, ':'))
                return 0;
            if (!strcmp(key, "name")) {
                ws(&c);
                if (c.p < c.end && *c.p == '"') {
                    if (!str(&c, name, sizeof name))
                        return 0;
                } else if (!skip(&c)) {
                    return 0;
                }
            } else if (!strcmp(key, "settings")) {
                out->n = 0;
                if (!settings(&c, find, out))
                    return 0;
                have = 1;
            } else if (!skip(&c)) {
                return 0;
            }
        } while (eat(&c, ','));
        if (!eat(&c, '}'))
            return 0;
    }
    ws(&c);
    if (!have || c.p != c.end)                  /* (anything after the object: a damaged file) */
        return 0;
    /* the name as the MPC will show it: trimmed, never empty */
    size_t a = 0, b = strlen(name);
    while (a < b && name[a] == ' ')
        a++;
    while (b > a && name[b - 1] == ' ')
        b--;
    if (b > a) {
        memcpy(out->name, name + a, b - a);
        out->name[b - a] = 0;
    } else {
        size_t n = 0;
        for (const char *f = fallback ? fallback : "Preset"; *f && n + 1 < UPS_NAME; f++)
            put_cp(out->name, UPS_NAME, &n, (unsigned char)*f);
        out->name[n] = 0;
    }
    return 1;
}

static int by_name(const void *a, const void *b)
{
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

int ps_scan(const char *dir, ps_find_fn find, ps_slot *slots, int max)
{
    DIR *d = dir ? opendir(dir) : NULL;
    if (!d)
        return 0;
    enum { NAMES = 256, BIG = 256 * 1024 };
    char *names[NAMES];
    int nn = 0;
    struct dirent *de;
    while ((de = readdir(d)) && nn < NAMES) {
        const size_t l = strlen(de->d_name);
        if (de->d_name[0] == '.' || l < 6 || strcasecmp(de->d_name + l - 5, ".json"))
            continue;
        if (!(names[nn] = strdup(de->d_name)))
            break;
        nn++;
    }
    closedir(d);
    qsort(names, (size_t)nn, sizeof *names, by_name);
    char *buf = (char *)malloc(BIG);
    int n = 0;
    for (int i = 0; i < nn; i++) {
        if (buf && n < max) {
            char path[1024];
            snprintf(path, sizeof path, "%s/%s", dir, names[i]);
            FILE *f = fopen(path, "rb");
            if (f) {
                const size_t len = fread(buf, 1, BIG, f);
                fclose(f);
                char fallback[UPS_NAME];
                snprintf(fallback, sizeof fallback, "%.*s", (int)(strlen(names[i]) - 5), names[i]);
                if (len < BIG && ps_parse(buf, len, find, fallback, &slots[n])) {
                    /* (0.5.1: two slots of the same name get " 2", " 3"...: the saved state finds presets by name) */
                    char base[UPS_NAME];
                    snprintf(base, sizeof base, "%s", slots[n].name);
                    for (int dup = 2, again = 1; again && dup < 100; ) {
                        again = 0;
                        for (int k = 0; k < n; k++)
                            if (!strcmp(slots[k].name, slots[n].name))
                                again = 1;
                        if (again) {
                            char tail[8];
                            const int tl = snprintf(tail, sizeof tail, " %d", dup++);
                            snprintf(slots[n].name, UPS_NAME, "%.*s%s", (int)(UPS_NAME - 1 - tl), base, tail);
                        }
                    }
                    n++;
                }
            }
        }
        free(names[i]);
    }
    free(buf);
    return n;
}
