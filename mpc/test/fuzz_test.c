/* SPDX-License-Identifier: GPL-3.0-only */
/* Crash-proofing (round 38): a random host thrown at GEN-1's core (through the bridge) and at the plugin's VST2
 * shell, run under ASan / UBSan. A plugin that crashes takes the whole MPC app down, so anything a host or a
 * project could hand it must be survivable: odd block sizes and sample rates, positions that jump, run backwards
 * or go negative (count-in), loops that are empty or upside down, tempos of 0, NaN or 10^9, missing time info,
 * out-of-range parameters, damaged or foreign saved states, unknown programs, copies opened and closed in any
 * order, panic at any time.
 *
 * Checked on every block: no more events than the buffer holds, frames inside the block and in order, ports and
 * MIDI bytes valid. Checked at every orderly stop: every note that went out was ended (note-off, or All Notes
 * Off on its port and channel), unless the plugin counted events it had to drop.
 *
 * FUZZ_STEPS (default 60000) and FUZZ_SEED (default 1) in the environment set the length and the seed; run.sh
 * runs a few seeds. A failure prints its seed and step so it can be replayed; FUZZ_TRACE=<step> then prints every
 * event and parameter change from that step on, FUZZ_DEBUG=1 the blocks out of order and the copies' state. */
#include "../plugin.c"
#include <unistd.h>

static int fails;
#define CHECK(c, ...)                                                                                          \
    do {                                                                                                       \
        if (!(c)) {                                                                                            \
            if (fails++ < 25) {                                                                                \
                printf("FAIL seed %llu step %ld %s:%d: ", (unsigned long long)seed0, step, __FILE__, __LINE__); \
                printf(__VA_ARGS__);                                                                           \
                printf("\n");                                                                                  \
            }                                                                                                  \
        }                                                                                                      \
    } while (0)

static unsigned long long seed0;
static long step;
static uint64_t rs;

static uint32_t rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return (uint32_t)(rs >> 16);
}
static int rn(int n) { return n > 0 ? (int)(rnd() % (unsigned)n) : 0; }
static int chance(int pct) { return rn(100) < pct; }
static double rd(double lo, double hi) { return lo + (hi - lo) * (double)rnd() / 4294967295.0; }
/* a number a broken or unusual host might send */
static double weird(void)
{
    static const double W[] = { 0.0, -0.0, -1.0, 1e-300, 1e300, -1e300, 1e9, -1e9, 4294967296.0, 2147483647.5 };
    switch (rn(4)) {
    case 0: return __builtin_nan("");
    case 1: return rn(2) ? __builtin_inf() : -__builtin_inf();
    default: return W[rn((int)(sizeof W / sizeof *W))];
    }
}

/* ---------------------------------------------------------------------------------------------------------- */
/* Phase 1: the core through the bridge: random settings (in and out of range, by id and by name), random spans */

static void phase_core(long steps)
{
    static tp_ev ev[512];
    static const char *const JUNK[] = { "", "STYLE", "STYLE ", "style", "PART0+13", "PART9+13", "PART0+999",
                                        "PART-1+0", "NOT_A_SETTING", "PART", "+", "PART0+", "SEED\n", "TEMPO" };
    br_open();
    br_claim(&fails);
    int64_t now = 0;
    for (step = 0; step < steps; step++) {
        unsigned long dropped = 0;
        int n = 0;
        switch (rn(12)) {
        case 0: case 1: {           /* one setting: inside its range, at its ends, or far outside */
            const int id = rn(F_COUNT);
            int lo, hi;
            br_range(id, &lo, &hi);
            const int v = chance(70) ? lo + rn(hi - lo + 1) : chance(50) ? (rn(2) ? lo - 1 : hi + 1)
                                                                          : (int)(rnd() ^ 0x80000000u);
            br_set(id, v, now);
            if (id != F_CLOCK && id != F_TEMPO) {
                const int g = br_get(id);
                CHECK(g >= lo && g <= hi, "setting %s: %d outside %d..%d after %d", br_name(id), g, lo, hi, v);
            }
            break;
        }
        case 2: {                   /* a preset slot by names, some unknown (as a newer build's slot) */
            int ids[64], vals[64], m = 0;
            for (int k = rn(64); k > 0; k--) {
                const char *name = chance(80) ? br_name(rn(F_COUNT)) : JUNK[rn((int)(sizeof JUNK / sizeof *JUNK))];
                const int id = br_find(name);
                if (id < 0)
                    continue;
                ids[m] = id;
                vals[m++] = chance(90) ? rn(200) - 20 : (int)rnd();
            }
            br_set_many(ids, vals, m, now);
            break;
        }
        case 3: case 4: {           /* (one random call per statement: the same run with any compiler) */
            const double r = rd(8000, 192000);
            const int port = rn(OUT_PORTS + 1) - 1;
            n = rn(2) ? br_stop(now, r, port, ev, 512, &dropped) : br_panic(now, r, port, ev, 512, &dropped);
            break;
        }
        case 5: {
            uint8_t cc[ENG_TANZ_MAX], val[ENG_TANZ_MAX];
            int ch = -1;
            const int k = br_tanz(rn(3), cc, val, &ch, now);
            CHECK(k >= 0 && k <= ENG_TANZ_MAX && ch >= 0 && ch < 16, "tanz %d ch %d", k, ch);
            for (int i = 0; i < k; i++)
                CHECK(cc[i] < 128 && val[i] < 128, "tanz cc %d=%d", cc[i], val[i]);
            break;
        }
        case 6: {
            uint8_t map[16];
            for (int c = 0; c < 16; c++)
                map[c] = (uint8_t)rn(7);
            br_route(map);
            break;
        }
        default: {                  /* a block: one or two spans anywhere, any tempo, any rate */
            xp_span sp[2];
            const int nsp = rn(3);
            double a = chance(80) ? rd(-8.0, 4000.0) : weird();
            for (int i = 0; i < nsp; i++) {
                const double len = chance(80) ? rd(0.0, 0.5) : weird();
                sp[i].a = a;
                sp[i].b = a + len;
                sp[i].at = chance(80) ? rd(-0.01, 0.5) : weird();
                sp[i].anchor = rn(2);
                a = chance(50) ? rd(0.0, 8.0) : sp[i].b;
            }
            const double tempo = chance(80) ? rd(20.0, 300.0) : weird();
            const double sr = chance(80) ? rd(8000.0, 192000.0) : weird();
            const int flags = (int)(rnd() & 15u);
            const int port = rn(6) - 1;
            const int room = chance(90) ? 512 : rn(4);
            n = br_block(sp, nsp, flags, tempo, sr, now, port, ev, room, &dropped);
            now += chance(95) ? (int64_t)rd(0, 3e7) : (int64_t)rnd() * 1000;
        }
        }
        CHECK(n >= 0 && n <= 512, "events %d", n);
        for (int i = 0; i < n && i < 512; i++) {
            CHECK(ev[i].st >= 0x80 && ev[i].st < 0xF0 && ev[i].note < 128 && ev[i].vel < 128 && ev[i].port < OUT_PORTS,
                  "event %02x %d %d port %d", ev[i].st, ev[i].note, ev[i].vel, ev[i].port);
        }
    }
    br_release(&fails);
    /* (the engine is the plugin's from here: back to a clean start) */
    br_reinit();
}

/* ---------------------------------------------------------------------------------------------------------- */
/* Phase 2: the plugin shell, as a random host */

static VstTimeInfo ti;
static int give_time = 1;

static intptr_t host(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    (void)e; (void)idx; (void)val; (void)ptr; (void)opt;
    return op == audioMasterGetTime && give_time ? (intptr_t)&ti : 0;
}

#define NCOPY 3
static AEffect *copy[NCOPY];
static int npreset_files;           /* (phase 2's preset folder, written below) */

/* what is sounding on the MIDI side: [port][channel][note] */
static unsigned char held[OUT_PORTS][16][128];
static long on_step[OUT_PORTS][16][128];
static int on_copy[OUT_PORTS][16][128], cur_copy;
static unsigned long seen_dropped;
static long n_notes, n_stops, n_takeovers, n_restores;   /* (how much ground a run covered) */

static int debug_left = 3;

static void track(Inst *s, int frames)
{
    const int n = s->last_n;
    if (getenv("FUZZ_DEBUG") && debug_left > 0)
        for (int i = 1; i < n; i++)
            if (s->ev[i].frame < s->ev[i - 1].frame) {
                debug_left--;
                printf("step %ld frames %d sr %.0f tempo %g ppq %g flags %x playing %d src %d:\n", step, frames, s->sr,
                       ti.tempo, ti.ppqPos, ti.flags, st_get(s, S_PLAYING), s->src);
                for (int k = 0; k < n; k++)
                    printf("  %d: f %d %02x %d %d port %d part %d\n", k, s->ev[k].frame, s->ev[k].st, s->ev[k].note,
                           s->ev[k].vel, s->ev[k].port, s->ev[k].part);
                break;
            }
    CHECK(n >= 0 && n <= MAX_EV, "events %d", n);
    for (int i = 0; i < n && i < MAX_EV; i++) {
        const tp_ev *v = &s->ev[i];
        if (frames >= 0) {          /* (frames < 0: events sent at once, outside a block) */
            CHECK(v->frame >= 0 && v->frame <= frames, "frame %d of %d (event %d/%d %02x)", v->frame, frames, i, n,
                  v->st);
            CHECK(i == 0 || v->frame >= s->ev[i - 1].frame, "frames out of order at %d: %d after %d", i, v->frame,
                  s->ev[i - 1].frame);
        }
        CHECK(v->port < OUT_PORTS && v->st >= 0x80 && v->st < 0xF0 && v->note < 128 && v->vel < 128,
              "event %02x %d %d port %d", v->st, v->note, v->vel, v->port);
        if (v->port >= OUT_PORTS)
            continue;
        const int ch = v->st & 15, ty = v->st & 0xF0;
        if (getenv("FUZZ_TRACE") && step >= atol(getenv("FUZZ_TRACE")))   /* (replaying a failure) */
            printf("    step %ld copy %d: ev f%d %02x %d %d port %d (n %d)\n", step, cur_copy, v->frame, v->st, v->note,
                   v->vel, v->port, n);
        if (ty == 0x90 && v->vel) {
            held[v->port][ch][v->note & 127] = 1;
            on_step[v->port][ch][v->note & 127] = step;
            on_copy[v->port][ch][v->note & 127] = cur_copy;
            n_notes++;
        }
        else if (ty == 0x80 || ty == 0x90)
            held[v->port][ch][v->note & 127] = 0;
        else if (ty == 0xB0 && (v->note == 123 || v->note == 120))
            memset(held[v->port][ch], 0, 128);
    }
}

static unsigned long all_dropped(void)
{
    unsigned long d = 0;
    for (int i = 0; i < NCOPY; i++)
        if (copy[i]) {
            Inst *s = self(copy[i]);
            d += count_get(&s->out.dropped);
        }
    return d;
}

static float outl[8192], outr[8192];

static void process(int i, int frames)
{
    float *o[2] = { outl, outr };
    cur_copy = i;
    copy[i]->processReplacing(copy[i], NULL, o, frames);
    if (frames > 0)
        track(self(copy[i]), frames);

    for (int f = 0; f < frames && f < 8192; f++)
        CHECK(outl[f] == outl[f] && outl[f] <= 1.0f && outl[f] >= -1.0f, "audio %f at %d", (double)outl[f], f);
}

static void open_copy(int i)
{
    copy[i] = VSTPluginMain(host);
    if (rn(2))
        copy[i]->dispatcher(copy[i], effSetSampleRate, 0, 0, NULL, chance(90) ? (float)rd(8000, 192000) : (float)weird());
    copy[i]->dispatcher(copy[i], effOpen, 0, 0, NULL, 0.0f);
    if (rn(2))
        copy[i]->dispatcher(copy[i], effOpen, 0, 0, NULL, 0.0f);    /* (the MPC opens twice) */
    CHECK(prog_count(self(copy[i])) == NPROG + 6, "presets read: %d of %d files (6 are presets)",
          prog_count(self(copy[i])) - NPROG, npreset_files);
}

static void close_copy(int i)
{
    n_takeovers += st_get(self(copy[i]), S_TAKEOVER);
    n_restores += st_get(self(copy[i]), S_CH_APPLIED);
    copy[i]->dispatcher(copy[i], effClose, 0, 0, NULL, 0.0f);
    copy[i] = NULL;
    memset(held, 0, sizeof held);   /* (its last note-offs went out from effClose, not seen here) */
}

/* the transport the host shows */
static double pos, tempo = 120.0, sr = 44100.0;
static int playing;

static void time_info(void)
{
    ti.ppqPos = pos;
    ti.tempo = tempo;
    ti.sampleRate = sr;
    ti.flags = (playing ? kVstTransportPlaying : 0) | kVstPpqPosValid | kVstTempoValid;
    if (chance(3))
        ti.flags = (int32_t)rnd();
}

/* a saved state: the plugin's own, damaged, or not ours at all */
static char st_buf[20000];

static void fuzz_chunk(AEffect *e)
{
    void *data = NULL;
    const int bank = rn(2);
    intptr_t n = e->dispatcher(e, effGetChunk, bank, 0, &data, 0.0f);
    CHECK(n >= 0 && n < (intptr_t)sizeof st_buf && (n == 0 || data), "chunk %ld", (long)n);
    if (n <= 0 || n >= (intptr_t)sizeof st_buf)
        return;
    memcpy(st_buf, data, (size_t)n);
    switch (rn(6)) {
    case 0: break;                                              /* as saved */
    case 1:                                                     /* bytes changed */
        for (int k = 1 + rn(20); k > 0; k--)
            st_buf[rn((int)n)] = (char)rnd();
        break;
    case 2: n = rn((int)n + 1); break;                          /* cut short */
    case 3: {                                                   /* values pushed out of range */
        for (intptr_t i = 0; i + 1 < n; i++)
            if (st_buf[i] == '=' && chance(30)) {
                static const char *const V[] = { "-1", "99999999999", "-2147483649", "x", "", "1e9", " 3" };
                const char *v = V[rn(7)];
                const size_t l = strlen(v);
                if (i + 1 + (intptr_t)l < n)
                    memcpy(st_buf + i + 1, v, l);
            }
        break;
    }
    case 4:                                                     /* nothing like ours */
        for (intptr_t i = 0; i < n; i++)
            st_buf[i] = (char)rnd();
        break;
    default: {                                                  /* one very long line */
        memcpy(st_buf, "GEN-1 plugin state 1\nplugin.Style=", 34);
        for (int i = 34; i < 2000; i++)
            st_buf[i] = (char)('0' + rn(10));
        n = 2000;
    }
    }
    const intptr_t give = chance(95) ? n : 0;
    const int index = rn(2);
    char *const ptr = chance(97) ? st_buf : NULL;
    e->dispatcher(e, effSetChunk, index, give, ptr, 0.0f);
}

/* 0.5.0: app presets on the "stick": random settings by name (in and out of range, unknown names), and files
 * that are no presets at all */
static char preset_dir[] = "/tmp/gen1_fuzz_presets_XXXXXX";

static void write_presets(void)
{
    if (!mkdtemp(preset_dir))
        return;
    char path[256];
    for (int i = 0; i < 8; i++) {
        snprintf(path, sizeof path, "%s/slot %d.json", preset_dir, i);
        FILE *f = fopen(path, "w");
        if (!f)
            continue;
        npreset_files++;
        if (i == 6) {                           /* bytes, not JSON */
            for (int k = 0; k < 500; k++)
                fputc((int)(rnd() & 255u), f);
        } else {
            fprintf(f, "{\"name\": \"Fuzz %d\", \"kind\": \"all\", \"settings\": {", i);
            for (int k = rn(300); k > 0; k--)
                fprintf(f, "\"%s\": %d, ", chance(90) ? br_name(rn(F_COUNT)) : "NOT_A_SETTING",
                        chance(80) ? rn(130) - 2 : (int)(rnd() ^ 0x80000000u));
            fprintf(f, "\"%s\": 1}%s}", br_name(F_STYLE), i == 7 ? ", " : "");   /* (7: damaged) */
        }
        fclose(f);
    }
    g_preset_dir = preset_dir;
}

static void remove_presets(void)
{
    char path[256];
    for (int i = 0; i < 8; i++) {
        snprintf(path, sizeof path, "%s/slot %d.json", preset_dir, i);
        remove(path);
    }
    rmdir(preset_dir);
}

static void phase_plugin(long steps)
{
    write_presets();
    open_copy(0);
    for (step = 0; step < steps; step++) {
        int i = rn(NCOPY);
        if (!copy[i]) {
            if (chance(30))
                open_copy(i);
            continue;
        }
        AEffect *e = copy[i];
        char buf[256];
        switch (rn(40)) {
        case 0:                                                 /* a copy closes (a project closes) */
            if (chance(20))
                close_copy(i);
            break;
        case 1: case 2: {                                       /* a parameter, in range or not */
            const int idx = chance(95) ? rn(NPAR) : rn(NPAR + 20) - 10;
            const float v = chance(85) ? (float)rd(0, 1) : (float)weird();
            if (getenv("FUZZ_TRACE") && step >= atol(getenv("FUZZ_TRACE")))
                printf("    step %ld copy %d: param %d = %f\n", step, i, idx, (double)v);
            if (idx >= 0 && idx < NPAR)
                e->setParameter(e, idx, v);
            else
                e->setParameter(e, idx, v);    /* (out of range: must be ignored) */
            const float g = e->getParameter(e, idx);
            CHECK(g == g && g >= 0.0f && g <= 1.0f, "param %d reads %f", idx, (double)g);
            break;
        }
        case 3: {                                               /* the host reads names and texts */
            const int idx = rn(NPAR + 6) - 3;
            static const int OPS[] = { effGetParamName, effGetParamLabel, effGetParamDisplay, effGetProgramName,
                                       effGetEffectName, effGetVendorString, effGetProductString };
            const int op = OPS[rn(7)];
            memset(buf, 0x7F, sizeof buf);
            e->dispatcher(e, op, idx, 0, buf, 0.0f);
            /* (a parameter text for an index that doesn't exist may be left unwritten) */
            if (!(op == effGetParamName || op == effGetParamLabel || op == effGetParamDisplay) || (idx >= 0 && idx < NPAR))
                CHECK(memchr(buf, 0, 64) != NULL, "text %d for %d not ended within 64 bytes", op, idx);
            break;
        }
        case 4: {                                               /* programs */
            const int p = chance(80) ? rn(prog_count(self(e)) + 1) : chance(50) ? rn(2000001) - 1000000 : rn(2) ? INT32_MIN : INT32_MAX;
            if (rn(2))
                e->dispatcher(e, effSetProgram, 0, p, NULL, 0.0f);
            memset(buf, 0x7F, sizeof buf);
            if (e->dispatcher(e, effGetProgramNameIndexed, p, 0, buf, 0.0f))
                CHECK(p >= 0 && p < prog_count(self(e)) && memchr(buf, 0, 64) != NULL, "program name %d not ended", p);
            const intptr_t cur = e->dispatcher(e, effGetProgram, 0, 0, NULL, 0.0f);
            CHECK(cur >= 0 && cur < prog_count(self(e)), "program %ld", (long)cur);
            break;
        }
        case 5: case 6:                                         /* saved states */
            fuzz_chunk(e);
            break;
        case 7: {                                               /* suspend / resume */
            const int on = rn(2);
            e->dispatcher(e, effMainsChanged, 0, on, NULL, 0.0f);
            if (!on)
                track(self(e), -1);     /* (what suspend sent at once) */
            break;
        }
        case 8: {                                               /* sample rate (hosts change it while stopped) */
            const double r = chance(90) ? rd(8000, 192000) : weird();
            e->dispatcher(e, effSetSampleRate, 0, 0, NULL, (float)r);
            if (r == r && r > 1000.0 && r < 1e6)
                sr = r;
            break;
        }
        case 9: {                                               /* the transport moves */
            switch (rn(8)) {
            case 0: playing = !playing; break;
            case 1: pos = rd(-8.0, 2000.0); break;              /* a jump (count-in included) */
            case 2: pos = weird(); break;
            case 3: tempo = rd(20.0, 300.0); break;
            case 4: tempo = weird(); break;
            case 5: give_time = chance(80); break;
            case 6: pos -= rd(0.0, 4.0); break;                 /* backwards */
            default: {                                          /* a loop, sensible or not */
                ti.cycleStartPos = chance(80) ? 4.0 * rn(8) : weird();
                ti.cycleEndPos = chance(80) ? ti.cycleStartPos + 4.0 * rn(4) : weird();
                break;
            }
            }
            break;
        }
        case 10: {                                              /* Panic, Hold fill, Drop: pads */
            const int which = rn(3);
            const float on = (float)rn(2);
            e->setParameter(e, which == 0 ? P_PANIC : which == 1 ? P_HOLD : P_DROP, on);
            break;
        }
        case 11: {                                              /* 0.5.3: MIDI from the host (pads, and odd events) */
            static VstMidiEvent m[8];
            static struct { int32_t numEvents; intptr_t reserved; VstEvent *events[8]; } list;
            const int n = rn(9);
            for (int k = 0; k < n; k++) {
                memset(&m[k], 0, sizeof m[k]);
                m[k].type = chance(90) ? kVstMidiType : rn(5);
                m[k].byteSize = (int32_t)sizeof m[k];
                const int kind = rn(4);
                const int st = kind == 0 ? 0x80 : kind == 1 ? 0x90 : rn(256);
                const int ch = rn(16);
                const int note = chance(70) ? par_get(self(e), P_PAD_BASE) + rn(16) : rn(256);
                const int vel = rn(3) ? rn(128) : 0;
                m[k].midiData[0] = (char)(st | (st >= 0x80 && st < 0xF0 ? ch : 0));
                m[k].midiData[1] = (char)note;
                m[k].midiData[2] = (char)vel;
                list.events[k] = chance(97) ? (VstEvent *)(void *)&m[k] : NULL;
            }
            list.numEvents = chance(5) ? -rn(5) : n;
            e->dispatcher(e, effProcessEvents, 0, 0, chance(97) ? (void *)&list : NULL, 0.0f);
            break;
        }
        default: {                                              /* a block */
            int frames;
            switch (rn(10)) {
            case 0: frames = rn(3); break;
            case 1: frames = 4096 + rn(4097); break;
            case 2: frames = 1 + rn(4096); break;
            default: frames = 128 << rn(3);
            }
            if (!playing && chance(5))
                playing = 1;                                    /* (mostly playing: that is where notes are) */
            if (!(tempo >= 20.0 && tempo <= 300.0) && chance(10))
                tempo = rd(60.0, 180.0);                        /* (odd values come and go) */
            if (!(pos > -8.0 && pos < 1e5) && chance(10))
                pos = rd(0.0, 64.0);
            if (!give_time && chance(10))
                give_time = 1;
            time_info();
            if (chance(30) && ti.cycleEndPos > ti.cycleStartPos)
                ti.flags |= kVstTransportCycleActive | kVstCyclePosValid;
            process(i, frames);
            if (playing && tempo == tempo && tempo > 0.0 && tempo < 1e4 && pos == pos && pos < 1e7)
                pos += frames * tempo / (60.0 * sr) + (chance(2) ? rd(-0.01, 0.01) : 0.0);
            /* every so often: an orderly stop, then nothing may still sound */
            if (chance(1) && give_time) {
                playing = 0;
                tempo = 120.0;
                pos = pos == pos && pos > -1e6 && pos < 1e7 ? pos : 0.0;
                for (int j = 0; j < NCOPY; j++)
                    if (copy[j]) {
                        copy[j]->setParameter(copy[j], P_PANIC, 0.0f);
                        for (int k = 0; k < 3; k++) {
                            time_info();
                            ti.flags = kVstPpqPosValid | kVstTempoValid;
                            process(j, 128);
                        }
                    }
                const unsigned long d = all_dropped();
                n_stops++;
                if (d == seen_dropped) {
                    int hung = 0, hp = 0, hc = 0, hn = 0;
                    for (int p = 0; p < OUT_PORTS; p++)
                        for (int c = 0; c < 16; c++)
                            for (int k = 0; k < 128; k++)
                                if (held[p][c][k]) {
                                    hung++;
                                    hp = p, hc = c, hn = k;
                                }
                    CHECK(!hung, "%d notes still sounding after a stop (e.g. port %d ch %d note %d, on at step %ld from "
                          "copy %d)", hung, hp, hc + 1, hn, on_step[hp][hc][hn], on_copy[hp][hc][hn]);
                    if (hung && getenv("FUZZ_DEBUG"))
                        for (int j = 0; j < NCOPY; j++)
                            if (copy[j]) {
                                Inst *x = self(copy[j]);
                                printf("  copy %d: source %d owner %d src %d xp.playing %d routing %d band %d parts %d\n",
                                       j, par_get(x, P_SOURCE), x->owner, x->src, x->xp.playing, par_get(x, P_ROUTING),
                                       par_get(x, P_BAND), par_get(x, P_PARTS));
                            }
                }
                seen_dropped = d;
                memset(held, 0, sizeof held);
            }
        }
        }
    }
    for (int i = 0; i < NCOPY; i++)
        if (copy[i])
            close_copy(i);
    remove_presets();
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *e = getenv("FUZZ_STEPS");
    const long steps = e ? atol(e) : 60000;
    e = getenv("FUZZ_SEED");
    seed0 = e ? strtoull(e, NULL, 10) : 1;
    rs = 0x9E3779B97F4A7C15ull ^ (seed0 * 0xBF58476D1CE4E5B9ull);
    if (!rs)
        rs = 1;
    phase_core(steps / 3);
    phase_plugin(steps);
    if (fails) {
        printf("mpc fuzz_test (seed %llu, %ld steps): %d failures\n", seed0, steps, fails);
        return 1;
    }
    printf("mpc fuzz_test: seed %llu, %ld steps, all passed (%ld notes, %ld stops checked, %ld restores, %ld takeovers)\n",
           seed0, steps, n_notes, n_stops, n_restores, n_takeovers);
    return 0;
}
