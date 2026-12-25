/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test for the MPC plugin's VST2 shell (plugin.c), driven the way the MPC's host contract describes:
 * VSTPluginMain, open twice, parameter queries and the parameter-0 nudge, playing blocks of every allowed size in
 * both timings and with a delay, CV Watch and Ramp (no `Private` port here), stop, suspend, close, and the report
 * file. ALSA may be missing here (no sequencer device); the plugin must carry on without it. */
#include "../plugin.c"
#include <unistd.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static VstTimeInfo ti;

static int automated[512], updates;   /* 0.5.9: what the plugin reported (from its worker thread) */
static float reported[512];           /* 0.6.7: the last value reported */

static float rep_of(int i)
{
    float v;
    __atomic_load(&reported[i], &v, __ATOMIC_RELAXED);
    return v;
}

static intptr_t host(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    (void)val; (void)ptr;
    if (op == 0 && idx >= 0 && idx < 512) {
        __atomic_store(&reported[idx], &opt, __ATOMIC_RELAXED);
        __atomic_fetch_add(&automated[idx], 1, __ATOMIC_RELAXED);
        e->setParameter(e, idx, opt);   /* (0.6.7: as the MPC does, from inside audioMasterAutomate) */
    }
    if (op == 42)
        __atomic_fetch_add(&updates, 1, __ATOMIC_RELAXED);
    return op == audioMasterGetTime ? (intptr_t)&ti : 0;
}

/* 0.5.0: two app presets in a folder of their own, written as the app writes them */
static char preset_dir[] = "/tmp/gen1_plugin_presets_XXXXXX";
static int swing_lo;

static void write_presets(void)
{
    br_open();
    int hi;
    br_range(F_SWING, &swing_lo, &hi);
    if (!mkdtemp(preset_dir))
        return;
    char path[256];
    snprintf(path, sizeof path, "%s/Test slot A.json", preset_dir);
    FILE *f = fopen(path, "w");
    if (f) {
        /* drums and lead only (no Band plays just those), a seed past 9999, the lead on channel 6, a setting the
         * plugin has no parameter for, one it doesn't know */
        fprintf(f, "{\n  \"name\": \"Test slot A\",\n  \"kind\": \"all\",\n  \"app\": \"0.7.5\",\n  \"settings\": {\n");
        fprintf(f, "    \"%s\": 7,\n    \"%s\": 43210,\n    \"%s\": 2,\n    \"%s\": %d,\n", br_name(F_STYLE),
                br_name(F_SEED), br_name(F_PHRASE), br_name(F_SWING), swing_lo + 6);
        for (int p = 0; p < GEN_NPARTS; p++)
            fprintf(f, "    \"%s\": %d,\n", br_name(F_PART(p, PF_ON)), p == GP_DRUMS || p == GP_LEAD);
        fprintf(f, "    \"%s\": 5,\n    \"NOT_A_SETTING\": 9\n  },\n", br_name(F_PART(GP_LEAD, PF_CHAN)));
        fprintf(f, "  \"chan\": {\"tanzbar\": 4},\n  \"target\": {\"0\": \"tanzbar\"}\n}\n");
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/zeta.json", preset_dir);
    if ((f = fopen(path, "w"))) {
        fprintf(f, "{\"name\": \"Zeta\", \"kind\": \"song\", \"settings\": {\"%s\": 24}}", br_name(F_STYLE));
        fclose(f);
    }
    g_preset_dir = preset_dir;
}

static void remove_presets(void)
{
    char path[256];
    snprintf(path, sizeof path, "%s/Test slot A.json", preset_dir);
    remove(path);
    snprintf(path, sizeof path, "%s/zeta.json", preset_dir);
    remove(path);
    rmdir(preset_dir);
}

int main(void)
{
    write_presets();
    AEffect *e = VSTPluginMain(host);
    CHECK(e && e->magic == kEffectMagic && e->object && e->resvd2 == 0, "identity");
    if (!e)
        return 1;
    CHECK(e->numParams == NPAR && NPAR == 248 && P_HATLEVEL == 246 && P_STYLES == 247 && e->numInputs == 0 && e->numOutputs == 2 && e->uniqueID == PT_UID, "shape");
    CHECK(e->processReplacing && e->setParameter && e->getParameter && e->process, "functions");

    char buf[64];
    e->dispatcher(e, effSetSampleRate, 0, 0, NULL, 44100.0f);
    e->dispatcher(e, effOpen, 0, 0, NULL, 0.0f);
    e->dispatcher(e, effOpen, 0, 0, NULL, 0.0f); /* the MPC opens twice */
    memset(buf, 0, sizeof buf);
    e->dispatcher(e, effGetEffectName, 0, 0, buf, 0.0f);
    CHECK(!strcmp(buf, PT_NAME), "name %s", buf);
    e->dispatcher(e, effGetVendorString, 0, 0, buf, 0.0f);
    CHECK(!strcmp(buf, PT_VENDOR), "vendor %s", buf);
    for (int i = 0; i < NPAR; i++) {
        memset(buf, 'x', sizeof buf);
        e->dispatcher(e, effGetParamName, i, 0, buf, 0.0f);
        CHECK(strlen(buf) <= 12, "param %d name '%s'", i, buf);
        memset(buf, 'x', sizeof buf);
        e->dispatcher(e, effGetParamDisplay, i, 0, buf, 0.0f);
        CHECK(strlen(buf) >= 1 && strlen(buf) <= 12, "param %d text '%s'", i, buf);
    }
    e->dispatcher(e, effGetParamDisplay, P_CH_A, 0, buf, 0.0f);
    CHECK(!strcmp(buf, "4"), "Part A ch default %s", buf);
    e->dispatcher(e, effGetParamDisplay, P_CH_B, 0, buf, 0.0f);
    CHECK(!strcmp(buf, "12"), "Part B ch default %s", buf);

    /* the parameter-0 nudge: to 1.0 and straight back */
    float b0 = e->getParameter(e, 0);
    e->setParameter(e, 0, 1.0f);
    e->setParameter(e, 0, b0);
    CHECK(e->getParameter(e, 0) == b0, "nudge");
    e->setParameter(e, P_CH_D, 6.0f / 15.0f);
    e->dispatcher(e, effGetParamDisplay, P_CH_D, 0, buf, 0.0f);
    CHECK(!strcmp(buf, "7"), "Part D ch set to 7: %s", buf);
    e->setParameter(e, P_STATUS, 1.0f); /* ignored */
    CHECK(e->dispatcher(e, effCanDo, 0, 0, (void *)"receiveVstTimeInfo", 0.0f) == 1, "canDo time");
    CHECK(e->dispatcher(e, effCanDo, 0, 0, (void *)"bypass", 0.0f) == -1, "canDo bypass");

    e->dispatcher(e, effMainsChanged, 0, 1, NULL, 0.0f);
    static float l[512], r[512];
    float *out[2] = { l, r };
    ti.flags = kVstTransportPlaying | kVstPpqPosValid | kVstTempoValid;
    ti.tempo = 120.0;
    ti.sampleRate = 44100.0;
    Inst *s = self(e);
    double pos = 0.0;
    static const int sizes[] = { 128, 32, 512, 96 };
    /* four runs: direct, direct with 20 ms delay, queue, queue with 7 ms delay and the 16ths pattern, CV Ramp */
    e->setParameter(e, P_SOURCE, 0.0f);   /* runs 0-3: the test pattern */
    for (int run = 0; run < 4; run++) {
        e->setParameter(e, P_TIMING, run >= 2 ? 1.0f : 0.0f);
        e->setParameter(e, P_DELAY, run == 1 ? 20.0f / 40.0f : run == 3 ? 7.0f / 40.0f : 0.0f);
        e->setParameter(e, P_PATTERN, run == 3 ? 1.0f : 0.0f);
        e->setParameter(e, P_CV, run == 3 ? 1.0f : 0.5f);
        unsigned long before = s->out.sent + s->out.failed;
        int loud = 0;
        ti.flags = kVstTransportPlaying | kVstPpqPosValid | kVstTempoValid;
        for (int b = 0; b < 1500; b++) {
            int fr = sizes[b % 4];
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, fr);
            for (int f = 0; f < fr; f++)
                if (l[f] > 0.01f || l[f] < -0.01f) loud++;
            pos += fr * 120.0 / (60.0 * 44100.0);
        }
        CHECK(loud > 100, "run %d: blip heard (%d loud frames)", run, loud);
        CHECK((run == 3 || s->tp.nheld > 0) && s->tp.nheld <= 8, "run %d: held while playing: %d", run, s->tp.nheld);
        if (run == 1)
            CHECK(s->out.queued_max > 0, "run 1: the delay holds events");
        ti.flags = kVstPpqPosValid | kVstTempoValid; /* stop */
        for (int b = 0; b < 20; b++)
            e->processReplacing(e, NULL, out, 128);
        CHECK(s->tp.nheld == 0, "run %d: nothing held after stop: %d", run, s->tp.nheld);
        CHECK(ring_count(&s->out.ring) == 0, "run %d: delay ring empty after stop", run);
        CHECK(s->out.sent + s->out.failed > before + 100, "run %d: events went out", run);
        CHECK(s->out.dropped == 0, "run %d: dropped %lu", run, s->out.dropped);
    }
    /* 0.5.2: the Style parameter shows the short names (12 characters at most) */
    {
        int longest = 0;
        for (int st = 0; st < GEN_NSTYLES; st++) {
            e->setParameter(e, P_STYLES, (float)st / (float)(STYLE_STEPS - 1));
            e->dispatcher(e, effGetParamDisplay, P_STYLE, 0, buf, 0.0f);
            if ((int)strlen(buf) > longest)
                longest = (int)strlen(buf);
            if (st == GS_NEP_CLICK)
                CHECK(!strcmp(buf, "Nep. T-click"), "Neptunes Tongue-click shows '%s'", buf);
        }
        CHECK(longest <= 12, "longest style text %d", longest);
        for (int i = 0; i < NPROG; i++)
            CHECK(strlen(PROGRAMS[i]) <= 12, "program '%s'", PROGRAMS[i]);
        e->setParameter(e, P_STYLE, 0.0f);
    }
    /* 0.4.2: Panic on the test pattern: held notes off, all notes off and all sound off on each part's channel */
    {
        const int pan = st_get(s, S_PANIC);
        e->setParameter(e, P_PANIC, 1.0f);
        e->processReplacing(e, NULL, out, 128);
        int offs = 0;
        for (int i = 0; i < s->last_n; i++)
            offs += (s->ev[i].st & 0xF0) == 0xB0 && (s->ev[i].note == 123 || s->ev[i].note == 120);
        CHECK(st_get(s, S_PANIC) == pan + 1 && offs == 2 * TP_PARTS && s->tp.nheld == 0, "test panic: %d", offs);
        e->setParameter(e, P_PANIC, 0.0f);
        e->processReplacing(e, NULL, out, 128);
    }
    /* run 4: GEN-1 (10.4) on the MPC's transport: the engine's messages go out, the blip on every beat, nothing
     * held by the test pattern, and a second copy set to GEN-1 stays silent */
    {
        e->setParameter(e, P_SOURCE, 1.0f);
        e->setParameter(e, P_BAND, 1.0f);   /* all 7 parts */
        e->setParameter(e, P_STYLES, 3.0f / (float)(STYLE_STEPS - 1));
        CHECK(s->owner, "the first copy has the engine");
        unsigned long before = s->out.sent + s->out.failed;
        int loud = 0, first_st = -1;
        unsigned chmask = 0;
        ti.flags = kVstTransportPlaying | kVstPpqPosValid | kVstTempoValid;
        for (int b = 0; b < 1500; b++) {
            int fr = sizes[b % 4];
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, fr);
            for (int f = 0; f < fr; f++)
                if (l[f] > 0.01f || l[f] < -0.01f) loud++;
            if (first_st < 0 && s->last_n)
                first_st = s->ev[0].st;
            for (int i = 0; i < s->last_n; i++)
                chmask |= 1u << (s->ev[i].st & 15);
            pos += fr * 120.0 / (60.0 * 44100.0);
        }
        /* 0.4.1: the rig's channels (0.3.0-0.4.0 sent every part on channel 1, the ST-224's), and the Tanzbaer's
         * sound first */
        unsigned rig = 0;
        for (unsigned i = 0; i < sizeof RIG_CHAN / sizeof *RIG_CHAN; i++)
            rig |= 1u << (RIG_CHAN[i].chan - 1);
        rig |= 1u << 9;                     /* (0.5.5: the Simmons, Drum set All, on channel 10) */
        CHECK(chmask && !(chmask & 1u) && !(chmask & ~rig) && (chmask & 1u << 3), "GEN-1 channels %04x (rig %04x)", chmask, rig);
        CHECK(first_st == 0xB3 && st_get(s, S_TZ_SENT) >= 1, "Tanzbaer sound first: %02x, sent %d", first_st, st_get(s, S_TZ_SENT));
        unsigned long during = s->out.sent + s->out.failed - before;
        CHECK(during > 200, "GEN-1: %lu messages in about 17 s", during);
        CHECK(loud > 100, "GEN-1: blip heard (%d loud frames)", loud);
        CHECK(br_get(F_STYLE) == 3 && br_get(F_PART(GP_RAND, PF_ON)) == 1, "GEN-1: settings reached the engine");
        CHECK(s->out.dropped == 0, "GEN-1: dropped %lu", s->out.dropped);
        AEffect *e2 = VSTPluginMain(host);
        e2->dispatcher(e2, effOpen, 0, 0, NULL, 0.0f);
        e2->dispatcher(e2, effGetParamDisplay, P_STATUS, 0, buf, 0.0f);
        CHECK(self(e2)->out.seq == NULL || !strcmp(buf, "One copy only"), "second copy: '%s'", buf);
        CHECK(!self(e2)->owner, "the second copy has no engine");
        e2->processReplacing(e2, NULL, out, 128);
        e2->dispatcher(e2, effClose, 0, 0, NULL, 0.0f);
        ti.flags = kVstPpqPosValid | kVstTempoValid; /* stop */
        for (int b = 0; b < 5; b++)
            e->processReplacing(e, NULL, out, 128);
        /* 0.4.0: the saved state, stopped: round trip, then an older state that lacks most keys */
        {
            void *data = NULL;
            static char saved[16384];
            e->setParameter(e, P_SWING, 10.0f / (float)(g_steps[P_SWING] - 1));
            e->setParameter(e, P_DDENS, 100.0f / (float)(g_steps[P_DDENS] - 1));
            br_set(F_PHRASE, 2, 0);                       /* a setting with no parameter */
            e->processReplacing(e, NULL, out, 128);
            CHECK(br_get(F_SWING) == g_lo[P_SWING] + 10 && br_get(F_PART(GP_DRUMS, PF_DENS)) == 100,
                  "parameters reached the engine: swing %d dens %d", br_get(F_SWING), br_get(F_PART(GP_DRUMS, PF_DENS)));
            intptr_t n = e->dispatcher(e, effGetChunk, 0, 0, &data, 0.0f);
            CHECK(n > 100 && data && !memcmp(data, CHUNK_HEAD, sizeof CHUNK_HEAD - 1), "chunk %ld", (long)n);
            CHECK(n > 0 && n < (intptr_t)sizeof saved, "chunk fits");
            if (n > 0 && n < (intptr_t)sizeof saved) {
                memcpy(saved, data, (size_t)n);
                saved[n] = 0;
                CHECK(strstr(saved, "\nplugin.Swing=10\n") && strstr(saved, "\nengine.STYLE=3\n") &&
                      strstr(saved, "\nengine.PHRASE=2\n") && !strstr(saved, "engine.TEMPO=") &&
                      !strstr(saved, "plugin.Status"), "chunk text:\n%.400s", saved);
                e->setParameter(e, P_SWING, 0.0f);
                e->setParameter(e, P_STYLES, 5.0f / (float)(STYLE_STEPS - 1));
                br_set(F_PHRASE, 0, 0);
                e->processReplacing(e, NULL, out, 128);
                CHECK(br_get(F_STYLE) == 5 && br_get(F_SWING) == g_lo[P_SWING], "changed before restore");
                e->dispatcher(e, effSetChunk, 0, (intptr_t)n, saved, 0.0f);
                CHECK(par_get(s, P_SWING) == 10 && par_get(s, P_STYLES) == 3, "parameters restored at once");
                e->processReplacing(e, NULL, out, 128);
                CHECK(br_get(F_STYLE) == 3 && br_get(F_SWING) == g_lo[P_SWING] + 10 && br_get(F_PHRASE) == 2 &&
                      br_get(F_PART(GP_DRUMS, PF_DENS)) == 100, "engine restored: style %d swing %d phrase %d",
                      br_get(F_STYLE), br_get(F_SWING), br_get(F_PHRASE));
                void *again = NULL;
                intptr_t n2 = e->dispatcher(e, effGetChunk, 0, 0, &again, 0.0f);
                CHECK(n2 == n && again && !memcmp(again, saved, (size_t)n), "the same state saved again");
            }
            static const char old[] = "GEN-1 plugin state 1\nprogram=0\nplugin.Style=7\nengine.NOT_A_SETTING=4\nplugin.Gone=1\n";
            e->dispatcher(e, effSetChunk, 0, (intptr_t)(sizeof old - 1), (void *)old, 0.0f);
            e->processReplacing(e, NULL, out, 128);
            CHECK(br_get(F_STYLE) == 7 && br_get(F_PHRASE) == g_def[F_PHRASE] && par_get(s, P_SWING) == g_pdef[P_SWING] &&
                  br_get(F_SWING) == g_def[F_SWING], "older state: the rest at defaults");
            static const char named[] = "GEN-1 plugin state 1\nplugin.Style=7\nprogram.name=Detroit techno\n";
            e->dispatcher(e, effSetChunk, 0, (intptr_t)(sizeof named - 1), (void *)named, 0.0f);
            CHECK(e->dispatcher(e, effGetProgram, 0, 0, NULL, 0.0f) == 7, "a 0.5.1 state's full style name finds its program");
            e->dispatcher(e, effSetChunk, 0, (intptr_t)(sizeof old - 1), (void *)old, 0.0f);
            e->processReplacing(e, NULL, out, 128);
            e->dispatcher(e, effSetChunk, 0, 5, (void *)"junk\n", 0.0f);
            CHECK(par_get(s, P_STYLES) == 7, "junk ignored");
            /* 0.5.5: the parts' own switches. A 0.5.4 state (no switches) keeps its exact parts: drums and lead,
             * which no Band plays alone; Band shows the nearest. The switches send their own; Band sets them. */
            {
                char st[512];
                int len = snprintf(st, sizeof st, "GEN-1 plugin state 1\nplugin.Band=4\n");
                for (int p = 0; p < GEN_NPARTS; p++)
                    len += snprintf(st + len, sizeof st - (size_t)len, "engine.%s=%d\n", br_name(F_PART(p, PF_ON)),
                                    p == GP_DRUMS || p == GP_LEAD);
                e->dispatcher(e, effSetChunk, 0, (intptr_t)len, st, 0.0f);
                e->processReplacing(e, NULL, out, 128);
                unsigned eng = 0;
                for (int p = 0; p < GEN_NPARTS; p++)
                    eng |= (unsigned)(br_get(F_PART(p, PF_ON)) == 1) << p;
                CHECK(on_mask(s) == (1u << GP_DRUMS | 1u << GP_LEAD) && eng == on_mask(s) && par_get(s, P_BAND) == 3,
                      "0.5.4 state: switches %02x, engine %02x, band %d", on_mask(s), eng, par_get(s, P_BAND));
                e->setParameter(e, P_ON0 + GP_ARP, 1.0f);
                e->processReplacing(e, NULL, out, 128);
                CHECK(br_get(F_PART(GP_ARP, PF_ON)) == 1 && par_get(s, P_BAND) == 4, "Arp on: engine %d, band %d",
                      br_get(F_PART(GP_ARP, PF_ON)), par_get(s, P_BAND));
                void *st2 = NULL;
                intptr_t n3 = e->dispatcher(e, effGetChunk, 0, 0, &st2, 0.0f);
                CHECK(n3 > 0 && st2 && strstr((const char *)st2, "\nplugin.Arp on=1\n") &&
                          strstr((const char *)st2, "\nplugin.Bass on=0\n"), "switches saved");
                e->setParameter(e, P_BAND, 0.25f);           /* + Bass: drums and bass only */
                CHECK(on_mask(s) == (1u << GP_DRUMS | 1u << GP_BASS), "Band sets the switches: %02x", on_mask(s));
                e->processReplacing(e, NULL, out, 128);
                CHECK(br_get(F_PART(GP_ARP, PF_ON)) == 0 && br_get(F_PART(GP_BASS, PF_ON)) == 1 &&
                          br_get(F_PART(GP_LEAD, PF_ON)) == 0, "and the engine follows");
                /* the Drums page's new parameters reach the engine */
                e->setParameter(e, P_GX, 100.0f / 127.0f);
                e->setParameter(e, P_KDENS, 74.0f / 127.0f);
                e->processReplacing(e, NULL, out, 128);
                e->dispatcher(e, effGetParamDisplay, P_KDENS, 0, buf, 0.0f);
                CHECK(br_get(F_GX) == 100 && br_get(F_DENS_GRP0) == 10 && !strcmp(buf, "+10"),
                      "Grids X %d, kick density %d '%s'", br_get(F_GX), br_get(F_DENS_GRP0), buf);
                e->setParameter(e, P_GX, 0.0f);
                e->setParameter(e, P_KDENS, 64.0f / 127.0f);
                e->setParameter(e, P_BAND, 0.75f);
                e->processReplacing(e, NULL, out, 128);
            }
            /* 0.5.7: Genre, then a style in that genre's picker; the pickers follow Style however it moves; a part's
             * instrument sets its channel and profile */
            {
                const int c = gen_style_cat(GS_ELECTRO);
                CHECK(c == CAT_ELC && g_cat_n[c] >= 3 && g_cat_style[c][g_style_pos[GS_ELECTRO]] == GS_ELECTRO, "genre table");
                const int st0 = par_get(s, P_STYLES);
                e->setParameter(e, P_GENRE, (float)CAT_ELC / (float)(GEN_NCATS - 1));
                CHECK(par_get(s, P_GENRE) == CAT_ELC && par_get(s, P_STYLES) == st0, "Genre alone changes no style");
                const float v = (float)(g_style_pos[GS_ELECTRO] + 1) / (float)(g_steps[P_GSTYLE0 + c] - 1);
                e->setParameter(e, P_GSTYLE0 + c, v);
                int others = 0;
                for (int g = 0; g < GEN_NCATS; g++)
                    others += g != c && par_get(s, P_GSTYLE0 + g) != 0;
                CHECK(par_get(s, P_STYLES) == GS_ELECTRO && par_get(s, P_GENRE) == c && !others,
                      "picked in the ELC list: style %d genre %d, %d other pickers set", par_get(s, P_STYLES),
                      par_get(s, P_GENRE), others);
                e->dispatcher(e, effGetParamDisplay, P_GSTYLE0 + c, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "Electro"), "ELC picker text '%s'", buf);
                e->dispatcher(e, effGetParamDisplay, P_GSTYLE0 + CAT_HIP, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "-"), "HIP picker text '%s'", buf);
                e->processReplacing(e, NULL, out, 128);
                CHECK(br_get(F_STYLE) == GS_ELECTRO, "the engine has Electro");
                e->setParameter(e, P_STYLES, (float)GS_GFUNK / (float)(STYLE_STEPS - 1));   /* a Q-Link on Style */
                e->processReplacing(e, NULL, out, 128);
                CHECK(par_get(s, P_GENRE) == gen_style_cat(GS_GFUNK) &&
                          par_get(s, P_GSTYLE0 + gen_style_cat(GS_GFUNK)) == g_style_pos[GS_GFUNK] + 1 &&
                          par_get(s, P_GSTYLE0 + c) == 0, "the pickers follow Style");
                e->dispatcher(e, effSetProgram, 0, 4, NULL, 0.0f);          /* the "Electro" program */
                CHECK(par_get(s, P_GENRE) == c && par_get(s, P_GSTYLE0 + c) == g_style_pos[GS_ELECTRO] + 1,
                      "a program moves the pickers");
                e->dispatcher(e, effSetProgram, 0, 0, NULL, 0.0f);
                /* Bass on the Hades: channel 9, the Hades' profile; back to the MB-33 */
                e->setParameter(e, P_INST0 + GP_BASS, 3.0f / (float)(NINST - 1));
                e->processReplacing(e, NULL, out, 128);
                e->dispatcher(e, effGetParamDisplay, P_INST0 + GP_BASS, 0, buf, 0.0f);
                CHECK(par_get(s, P_CH_BASS) == 8 && br_get(F_PART(GP_BASS, PF_CHAN)) == 8 &&
                          br_get(F_PART(GP_BASS, PF_DEV)) == DV_HADES && !strcmp(buf, "Hades"),
                      "Bass on the Hades: ch %d, engine ch %d dev %d '%s'", par_get(s, P_CH_BASS),
                      br_get(F_PART(GP_BASS, PF_CHAN)), br_get(F_PART(GP_BASS, PF_DEV)), buf);
                e->setParameter(e, P_INST0 + GP_BASS, 2.0f / (float)(NINST - 1));
                e->processReplacing(e, NULL, out, 128);
                CHECK(par_get(s, P_CH_BASS) == 11 && br_get(F_PART(GP_BASS, PF_DEV)) == DV_MB33, "back on the MB-33");
                void *gst = NULL;
                e->dispatcher(e, effGetChunk, 0, 0, &gst, 0.0f);
                CHECK(gst && strstr((const char *)gst, "\nplugin.Style ELC=") && strstr((const char *)gst, "\nplugin.Bass inst=2\n"),
                      "pickers and instruments saved");
            }
            /* 0.5.8: the Sounds page. The Tanzbaer's offsets resend its sound; an instrument's controls go on the
             * channel of the part that plays it, are kept per instrument, saved, and sent again after a restore */
            {
                const int tz0 = st_get(s, S_TZ_SENT);
                e->setParameter(e, P_TZOFS0, 137.0f / 254.0f);           /* BD decay +10 */
                e->processReplacing(e, NULL, out, 128);
                e->dispatcher(e, effGetParamDisplay, P_TZOFS0, 0, buf, 0.0f);
                CHECK(br_get(F_TANZ_OFS0) == 10 && st_get(s, S_TZ_SENT) == tz0 + 1 && !strcmp(buf, "+10"),
                      "Tanzbaer offset: engine %d, sound sent %d, '%s'", br_get(F_TANZ_OFS0), st_get(s, S_TZ_SENT) - tz0, buf);
                e->setParameter(e, P_TZOFS0, 127.0f / 254.0f);
                /* 0.6.6: the instruments from the core's list, as the plugin's own table had them */
                {
                    /* (0.7.7: the app's built-in drums at the end; here, for now, the Tanzbaer's MIDI on channel 10) */
                    static const char *shortn[] = { "Tanzbaer", "MBase 11", "MB-33", "Hades", "Monologue", "JV-1010",
                                                    "JV-1010 pt 2", "Volca FM", "Other", "ST-224", "GEN-1 drums", "GEN-1 kits",
                                                    "GEN-1 bass", "GEN-1 kick", "GEN-1 lead", "GEN-1 FM", "GEN-1 JV", "GEN-1 JV pt2",
                                                    "GEN-1 Hades" };
                    static const int chans[] = { 4, 8, 12, 9, 3, 13, 7, 2, 16, 1, 10, 11, 14, 15, 5, 6, 13, 7, 9 }, defs[GEN_NPARTS] = { 0, 5, 7, 2, 4, 1, 6 };
                    int app_out = eng_inst_count() == ENG_NINST && ENG_NINST > NINST;   /* (0.8.1: the app's own */
                    for (int i = 0; i < NINST; i++)                                        /*  left out) */
                        if (!strcmp(INST[i].key, "gen1fm2"))
                            app_out = 0;
                    CHECK(app_out, "the plugin's instruments: the app's own (GEN-1 FM pt2) listed");
                    int same = NINST == 19 && INST[10].dev == DV_TANZBAR && INST[11].dev == DV_ST224 &&   /* (0.7.8: the kits; */
                               INST[12].dev == DV_MB33 && INST[13].dev == DV_MBASE &&                   /*  0.7.9 bass, kick; */
                               INST[14].dev == DV_MONOLOGUE && INST[15].dev == DV_VOLCAFM &&            /*  0.7.10 lead; 0.7.11 FM; */
                               INST[16].dev == DV_JV1010 && INST[17].dev == DV_JV1010 &&                /*  0.7.12 JV; */
                               INST[18].dev == DV_HADES;                                                /*  0.7.13 Hades) */
                    for (int i = 0; i < NINST && i < 19; i++) {
                        e->setParameter(e, P_SND_INST, (float)i / (float)(NINST - 1));
                        e->dispatcher(e, effGetParamDisplay, P_SND_INST, 0, buf, 0.0f);
                        same &= !strcmp(buf, shortn[i]) && INST[i].chan == chans[i];
                    }
                    for (int p = 0; p < GEN_NPARTS; p++)
                        same &= INST_DEFAULT[p] == defs[p];
                    CHECK(same, "the instrument list as before");
                }
                e->setParameter(e, P_SND_INST, 4.0f / (float)(NINST - 1));   /* Monologue */
                e->dispatcher(e, effGetParamDisplay, P_SND_INST, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "Monologue") && g_snd_n[4] == 22 && g_snd[4][11].num == 43, "Monologue's page: %s, %d controls",
                      buf, g_snd_n[4]);
                const int sent0 = st_get(s, S_SND_SENT);
                e->setParameter(e, P_SND0 + 11, 100.0f / 127.0f);   /* its filter cutoff, CC 43 */
                e->processReplacing(e, NULL, out, 128);
                int cut = 0;
                for (int i = 0; i < s->last_n; i++)
                    cut += s->ev[i].st == (0xB0 | par_get(s, P_CH_LEAD)) && s->ev[i].note == 43 && s->ev[i].vel == 100 &&
                           s->ev[i].frame == 0;
                e->dispatcher(e, effGetParamDisplay, P_SND0 + 11, 0, buf, 0.0f);
                CHECK(cut == 1 && st_get(s, S_SND_SENT) == sent0 + 1 && !strcmp(buf, "100"), "cutoff sent %d, text '%s'", cut, buf);
                e->setParameter(e, P_SND_INST, 2.0f / (float)(NINST - 1));   /* the MB-33: no controls */
                e->dispatcher(e, effGetParamDisplay, P_SND0, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "-"), "MB-33 slot '%s'", buf);
                e->setParameter(e, P_SND_INST, 9.0f / (float)(NINST - 1));   /* the ST-224: its effect type, by name */
                e->setParameter(e, P_SND0, (float)snd_slot(9, 0, 3) / 127.0f);
                e->dispatcher(e, effGetParamDisplay, P_SND0, 0, buf, 0.0f);
                e->processReplacing(e, NULL, out, 128);
                int pc = 0;
                for (int i = 0; i < s->last_n; i++)
                    pc += (s->ev[i].st & 0xF0) == 0xC0 && s->ev[i].note == 3;
                CHECK(!strcmp(buf, "Chorus") && pc == 1, "ST-224 effect '%s', program changes %d", buf, pc);
                e->setParameter(e, P_SND_INST, 4.0f / (float)(NINST - 1));
                CHECK(par_get(s, P_SND0 + 11) == 100, "back on the Monologue: its cutoff %d", par_get(s, P_SND0 + 11));
                void *sst = NULL;
                intptr_t sn = e->dispatcher(e, effGetChunk, 0, 0, &sst, 0.0f);
                static char sv[65536];
                CHECK(sn > 0 && sn < (intptr_t)sizeof sv && strstr((const char *)sst, "\nsound.monologue.11=100\n") &&
                          strstr((const char *)sst, "\nsound.st224.0=3\n") && !strstr((const char *)sst, "sound.mb33"),
                      "controls saved");
                if (sn > 0 && sn < (intptr_t)sizeof sv) {
                    memcpy(sv, sst, (size_t)sn);
                    e->dispatcher(e, effSetChunk, 0, 22, (void *)"GEN-1 plugin state 1\n\n", 0.0f);
                    CHECK(s->snd[4][11] == 0xFF, "an empty state clears them");
                    e->processReplacing(e, NULL, out, 128);
                    const int sent1 = st_get(s, S_SND_SENT);
                    e->dispatcher(e, effSetChunk, 0, sn, sv, 0.0f);
                    e->processReplacing(e, NULL, out, 128);
                    CHECK(s->snd[4][11] == 100 && par_get(s, P_SND0 + 11) == 100 && st_get(s, S_SND_SENT) == sent1 + 2,
                          "restored and sent again: %d", st_get(s, S_SND_SENT) - sent1);
                }
                /* 0.6.5: more controls at once than a block takes (48): 48 now, the rest in the next block, each at
                 * the block's start, the block still in time order */
                {
                    static const int insts[3] = { 4, 5, 7 };   /* the Monologue, the JV-1010, the Volca FM */
                    int want = 0;
                    for (int q = 0; q < 3; q++) {
                        e->setParameter(e, P_SND_INST, (float)insts[q] / (float)(NINST - 1));
                        for (int c = 0; c < g_snd_n[insts[q]]; c++) {
                            e->setParameter(e, P_SND0 + c, (float)((par_get(s, P_SND0 + c) + 5) % 128) / 127.0f);
                            want += g_snd[insts[q]][c].kind == PK_CC || g_snd[insts[q]][c].kind == PK_PC;
                        }
                    }
                    const int sent2 = st_get(s, S_SND_SENT);
                    e->processReplacing(e, NULL, out, 128);
                    const int first = st_get(s, S_SND_SENT) - sent2;
                    int ordered = 1, at_start = 0;
                    for (int i = 0; i < s->last_n; i++) {
                        ordered &= i == 0 || s->ev[i].frame >= s->ev[i - 1].frame;
                        at_start += s->ev[i].part == 0xFF && s->ev[i].frame == 0 && (s->ev[i].st & 0xF0) == 0xB0;
                    }
                    e->processReplacing(e, NULL, out, 128);
                    const int second = st_get(s, S_SND_SENT) - sent2 - first;
                    e->processReplacing(e, NULL, out, 128);
                    CHECK(want > 48 && first == 48 && first + second == want && ordered && at_start >= 48 &&
                              st_get(s, S_SND_SENT) - sent2 == want,
                          "controls in two blocks: %d of %d, then %d (ordered %d, at the start %d)", first, want, second,
                          ordered, at_start);
                }
                e->setParameter(e, P_SND_INST, 0.0f);
            }
            /* 0.6.9: the app's other settings: each new parameter reaches its setting, at both ends of its range */
            {
                int moved = 0, bad = 0;
                for (int m = 0; m < NEMAP; m++) {
                    if (EMAP[m].par < P_MODE0)
                        continue;
                    const int i = EMAP[m].par, n = g_steps[i], was = par_get(s, i);
                    for (int end = 0; end < 2; end++) {
                        e->setParameter(e, i, end ? 1.0f : 0.0f);
                        e->processReplacing(e, NULL, out, 128);
                        int lo, hi;
                        br_range(EMAP[m].id, &lo, &hi);
                        if (br_get(EMAP[m].id) != (end ? hi : lo) || n != hi - lo + 1) {
                            bad++;
                            printf("  %s: %d, want %d\n", PAR_NAME[i], br_get(EMAP[m].id), end ? hi : lo);
                        }
                    }
                    e->setParameter(e, i, (float)was / (float)(n - 1));
                    e->processReplacing(e, NULL, out, 128);
                    moved += br_get(EMAP[m].id) == g_lo[i] + was;
                }
                {                                       /* (0.9.0: Hat level's text at its ends and in the middle) */
                    static const char *const T[3] = { "-50%", "0%", "+50%" };
                    char txt[64];
                    for (int k = 0; k < 3; k++) {
                        e->setParameter(e, P_HATLEVEL, (float)k / 2.0f);
                        e->dispatcher(e, effGetParamDisplay, P_HATLEVEL, 0, txt, 0.0f);
                        CHECK(!strcmp(txt, T[k]), "Hat level shows '%s', not '%s'", txt, T[k]);
                    }
                    e->setParameter(e, P_HATLEVEL, 0.5f);
                }
                CHECK(!bad && moved == NPAR - P_MODE0 - 2, "0.6.9's settings: %d wrong, %d of %d back", bad, moved,
                      NPAR - P_MODE0 - 2);        /* (- 2: Bell line, 0.7.3, and Styles, 0.10.0, below) */
            }
            /* 0.7.3: Bell line picks the cowbell's mode when the Tanzbaer's sound is sent (it used to set the engine's
             * F_BELL, which the next sound set back from the style): On = a line in any style, Off = the style's */
            {
                int st = 0;
                while (st < GEN_NSTYLES && gen_style_bell(st))
                    st++;                                   /* (a style without a cowbell line) */
                e->setParameter(e, P_STYLES, (float)st / (float)(g_steps[P_STYLES] - 1));
                e->setParameter(e, P_BELL, 1.0f);
                for (int b = 0; b < 4; b++)
                    e->processReplacing(e, NULL, out, 128);
                const int drums_tanz = br_get(F_PART(GP_DRUMS, PF_DEV)) == DV_TANZBAR && br_get(F_PART(GP_DRUMS, PF_ON)) == 1;
                const int on = br_get(F_BELL);
                e->setParameter(e, P_STYLE, 0.0f);         /* (another style: the sound again; Bell line still on) */
                for (int b = 0; b < 4; b++)
                    e->processReplacing(e, NULL, out, 128);
                const int still = br_get(F_BELL);
                e->setParameter(e, P_BELL, 0.0f);
                e->setParameter(e, P_STYLES, (float)st / (float)(g_steps[P_STYLES] - 1));
                for (int b = 0; b < 4; b++)
                    e->processReplacing(e, NULL, out, 128);
                CHECK(!drums_tanz || (on == 1 && still == 1 && br_get(F_BELL) == 0),
                      "0.7.3: Bell line on %d, after a style change %d, off %d", on, still, br_get(F_BELL));
                CHECK(drums_tanz, "0.7.3: the drums on the Tanzbaer for the Bell line check");
                e->setParameter(e, P_STYLE, 0.0f);
                e->processReplacing(e, NULL, out, 128);
            }
            /* 0.6.2: the pattern grid (one lane's 16 steps: On / Out, not both) and the Q-Link step on short lists */
            {
                e->setParameter(e, P_GRID_LANE, 1.0f / (float)(GEN_NLANES - 1));   /* Snare */
                e->dispatcher(e, effGetParamDisplay, P_GRID_LANE, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "Snare"), "grid lane '%s'", buf);
                e->setParameter(e, P_GON0 + 4, 1.0f);
                e->processReplacing(e, NULL, out, 128);
                CHECK(br_get(F_LOCK_ON0 + 1) == 16 && br_get(F_LOCK_OFF0 + 1) == 0, "snare step 5 on: %d %d",
                      br_get(F_LOCK_ON0 + 1), br_get(F_LOCK_OFF0 + 1));
                e->setParameter(e, P_GOFF0 + 4, 1.0f);
                e->processReplacing(e, NULL, out, 128);
                CHECK(br_get(F_LOCK_ON0 + 1) == 0 && br_get(F_LOCK_OFF0 + 1) == 16 && par_get(s, P_GON0 + 4) == 0,
                      "snare step 5 out: %d %d", br_get(F_LOCK_ON0 + 1), br_get(F_LOCK_OFF0 + 1));
                e->setParameter(e, P_GRID_LANE, 0.0f);                              /* Kick: nothing locked */
                int any = 0;
                for (int i = P_GON0; i <= P_GOFF_LAST; i++)
                    any += par_get(s, i);
                e->setParameter(e, P_GRID_LANE, 1.0f / (float)(GEN_NLANES - 1));
                CHECK(!any && par_get(s, P_GOFF0 + 4) == 1, "the switches follow the lane");
                void *gs = NULL;
                intptr_t gn = e->dispatcher(e, effGetChunk, 0, 0, &gs, 0.0f);
                static char gsv[65536];
                if (gn > 0 && gn < (intptr_t)sizeof gsv) {
                    memcpy(gsv, gs, (size_t)gn);
                    e->dispatcher(e, effSetChunk, 0, 22, (void *)"GEN-1 plugin state 1\n\n", 0.0f);
                    e->processReplacing(e, NULL, out, 128);
                    CHECK(par_get(s, P_GOFF0 + 4) == 0 && br_get(F_LOCK_OFF0 + 1) == 0, "an empty state clears the grid");
                    e->dispatcher(e, effSetChunk, 0, gn, gsv, 0.0f);
                    e->processReplacing(e, NULL, out, 128);
                    CHECK(par_get(s, P_GOFF0 + 4) == 1 && br_get(F_LOCK_OFF0 + 1) == 16, "the grid restored: %d",
                          br_get(F_LOCK_OFF0 + 1));
                }
                e->setParameter(e, P_GOFF0 + 4, 0.0f);
                e->processReplacing(e, NULL, out, 128);
                {   /* 0.6.9: a grid set with Source = Test is saved too (0.6.2-0.6.8 saved the engine's, still empty) */
                    const float src0 = e->getParameter(e, P_SOURCE);
                    e->setParameter(e, P_SOURCE, 0.0f);
                    e->setParameter(e, P_GON0 + 6, 1.0f);
                    e->processReplacing(e, NULL, out, 128);
                    void *ts = NULL;
                    intptr_t tn = e->dispatcher(e, effGetChunk, 0, 0, &ts, 0.0f);
                    static char tsv[65536];
                    if (tn > 0 && tn < (intptr_t)sizeof tsv) {
                        memcpy(tsv, ts, (size_t)tn);
                        tsv[tn] = 0;
                    }
                    CHECK(tn > 0 && strstr(tsv, "\nengine.LOCK_ON0+1=64\n") != NULL, "a grid set with Source = Test saved");
                    e->setParameter(e, P_GON0 + 6, 0.0f);
                    e->setParameter(e, P_SOURCE, src0);
                    e->processReplacing(e, NULL, out, 128);
                }
                /* a slow Q-Link turn: the value read back plus 1/128 */
                const int sw = par_get(s, P_SWING), nsw = g_steps[P_SWING];
                e->setParameter(e, P_SWING, (float)sw / (float)(nsw - 1) + 1.0f / 128.0f);
                CHECK(par_get(s, P_SWING) == sw + 1, "a Q-Link nudge up moves Swing a step: %d -> %d", sw, par_get(s, P_SWING));
                e->setParameter(e, P_SWING, (float)(sw + 1) / (float)(nsw - 1) - 1.0f / 128.0f);
                CHECK(par_get(s, P_SWING) == sw, "and back: %d", par_get(s, P_SWING));
                e->setParameter(e, P_SWING, (float)sw / (float)(nsw - 1));
                CHECK(par_get(s, P_SWING) == sw, "an exact value stays");
                /* 0.6.4: a value re-sent at 7 bits never moves a step, on any short list */
                static const int q7[] = { P_SWING, P_BAND, P_KEY, P_DMODE, P_GENRE, P_GRID_LANE, P_FILL, P_DSET };
                for (size_t q = 0; q < sizeof q7 / sizeof *q7; q++) {
                    const int pi = q7[q], np = g_steps[pi];
                    for (int k = 0; k < np; k++) {
                        e->setParameter(e, pi, (float)k / (float)(np - 1));
                        const float v7 = (float)(int)((float)k / (float)(np - 1) * 127.0f + 0.5f) / 127.0f;
                        for (int rs = 0; rs < 3; rs++) {   /* (each re-send: the old rule rocked between two) */
                            e->setParameter(e, pi, v7);
                            CHECK(par_get(s, pi) == k, "%s step %d of %d re-sent at 7 bits: %d", PAR_NAME[pi], k, np,
                                  par_get(s, pi));
                        }
                    }
                }
                e->setParameter(e, P_GRID_LANE, 0.0f);
                e->setParameter(e, P_SWING, (float)sw / (float)(nsw - 1));
            }
            {   /* 0.10.0: the styles added since 0.9.0 move nothing recorded: Style's 89 steps and the pickers' as released,
                 * each value on the style it had; Styles on its own scale; a new style through Styles, the others at rest */
                static const int PICK[GEN_NCATS] = { 22, 9, 10, 11, 10, 11, 7, 7, 11 };   /* (0.9.0's steps, "-" and the styles) */
                char txt[64];
                int bad = 0, badp = 0;
                CHECK(g_steps[P_STYLE] == 89 && g_steps[P_STYLES] == 128, "Style %d steps, Styles %d", g_steps[P_STYLE],
                      g_steps[P_STYLES]);
                e->setParameter(e, P_STYLE, 50.0f / 88.0f);     /* (so that 0 is a change) */
                for (int k = 0; k < 89; k++) {
                    e->setParameter(e, P_STYLE, (float)k / 88.0f);
                    bad += par_get(s, P_STYLES) != k || par_get(s, P_STYLE) != k || par_get(s, P_GENRE) != gen_style_cat(k);
                }
                for (int c = 0; c < GEN_NCATS; c++) {
                    CHECK(g_steps[P_GSTYLE0 + c] == PICK[c], "picker %d: %d steps, 0.9.0 had %d", c, g_steps[P_GSTYLE0 + c], PICK[c]);
                    for (int k = 1; k < PICK[c]; k++) {
                        e->setParameter(e, P_GSTYLE0 + c, (float)k / (float)(PICK[c] - 1));
                        badp += par_get(s, P_STYLES) != g_cat_style[c][k - 1] || par_get(s, P_STYLES) >= 89;
                    }
                }
                CHECK(!bad && !badp, "old values: %d of Style's, %d of the pickers' on another style", bad, badp);
                e->setParameter(e, P_STYLES, (float)GS_JBFUNK / 127.0f);
                e->processReplacing(e, NULL, out, 128);
                e->dispatcher(e, effGetParamDisplay, P_STYLE, 0, txt, 0.0f);
                CHECK(br_get(F_STYLE) == GS_JBFUNK && par_get(s, P_GENRE) == CAT_FNK && par_get(s, P_STYLE) == 88 &&
                          par_get(s, P_GSTYLE0 + CAT_FNK) == 0 && !strcmp(txt, "James Brown"),
                      "a new style: engine %d, genre %d, Style %d '%s'", br_get(F_STYLE), par_get(s, P_GENRE),
                      par_get(s, P_STYLE), txt);
                e->setParameter(e, P_STYLE, 1.0f);              /* (the host sending Style's value back: nothing moves) */
                CHECK(par_get(s, P_STYLES) == GS_JBFUNK, "Style sent back moved the style to %d", par_get(s, P_STYLES));
                e->setParameter(e, P_STYLES, 1.0f);             /* (past the last: the last) */
                CHECK(par_get(s, P_STYLES) == GEN_NSTYLES - 1, "past the end: %d", par_get(s, P_STYLES));
                e->setParameter(e, P_STYLES, (float)GS_PFUNK / 127.0f);
                e->processReplacing(e, NULL, out, 128);
            }
            /* programs: names, a style each, and picking the same one again changes nothing */
            CHECK(e->dispatcher(e, effGetProgramNameIndexed, 2, 0, buf, 0.0f) == 1 && !strcmp(buf, "Boom Bap"), "program 2 '%s'", buf);
            CHECK(e->dispatcher(e, effGetProgramNameIndexed, prog_count(s), 0, buf, 0.0f) == 0, "no program past the end");
            e->dispatcher(e, effSetProgram, 0, 2, NULL, 0.0f);
            CHECK(!strcmp(gen_style_name(par_get(s, P_STYLES)), "Boom Bap") && e->dispatcher(e, effGetProgram, 0, 0, NULL, 0.0f) == 2,
                  "program 2 picks its style");
            e->setParameter(e, P_STYLE, 0.0f);
            e->dispatcher(e, effSetProgram, 0, 2, NULL, 0.0f);
            CHECK(par_get(s, P_STYLES) == 0, "the same program again leaves the state");
            for (int i = 1; i < NPROG; i++) {
                int found = 0;
                for (int st = 0; st < GEN_NSTYLES; st++)
                    found |= !strcmp(gen_style_short(st), PROGRAMS[i]);
                CHECK(found, "program %d '%s' is a style", i, PROGRAMS[i]);
            }
            /* the first state back (its Delay, CV and Report settings are checked below) */
            e->dispatcher(e, effSetChunk, 0, (intptr_t)strlen(saved), saved, 0.0f);
            e->processReplacing(e, NULL, out, 128);
        }
        /* 0.4.1, playing: the Tanzbaer's sound on a style change (at once with Changes = Now; with Next bar, 10 ms
         * before the bar line the new style plays from), and a restore that waits for a bar line */
        {
            const double ppf = 120.0 / (60.0 * 44100.0);
            ti.flags = kVstTransportPlaying | kVstPpqPosValid | kVstTempoValid;
            pos = 64.0;
            for (int b = 0; b < 50; b++, pos += 128 * ppf) {
                ti.ppqPos = pos;
                e->processReplacing(e, NULL, out, 128);
            }
            int sent = st_get(s, S_TZ_SENT);
            e->setParameter(e, P_STYLES, 12.0f / (float)(STYLE_STEPS - 1));
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, 128);
            pos += 128 * ppf;
            CHECK(br_get(F_STYLE) == 12 && st_get(s, S_TZ_SENT) == sent + 1 && s->last_n && s->ev[0].st == 0xB3,
                  "Changes = Now: style %d, sent %d -> %d, first %02x", br_get(F_STYLE), sent, st_get(s, S_TZ_SENT),
                  s->last_n ? s->ev[0].st : 0);
            e->setParameter(e, P_QUANT, 0.5f);           /* Next bar */
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, 128);
            pos += 128 * ppf;
            sent = st_get(s, S_TZ_SENT);
            const int ahead = st_get(s, S_TZ_AHEAD);
            e->setParameter(e, P_STYLES, 24.0f / (float)(STYLE_STEPS - 1));
            double at_q = -1.0;
            for (int b = 0; b < 5120 && at_q < 0.0; b++, pos += 128 * ppf) {
                ti.ppqPos = pos;
                e->processReplacing(e, NULL, out, 128);
                if (st_get(s, S_TZ_SENT) > sent)
                    for (int i = 0; i < s->last_n; i++)
                        if (s->ev[i].st == 0xB3) {
                            at_q = pos + s->ev[i].frame * ppf;
                            break;
                        }
            }
            const double in_bar = at_q - 4.0 * (double)(long)(at_q / 4.0);
            CHECK(at_q > 0.0 && in_bar > 3.95 && st_get(s, S_TZ_AHEAD) == ahead + 1 && br_get(F_STYLE) == 24,
                  "Next bar: sent at %.4f (%.4f in the bar), ahead %d -> %d, style %d", at_q, in_bar, ahead,
                  st_get(s, S_TZ_AHEAD), br_get(F_STYLE));
            /* a restore while playing: the plugin's settings at once, GEN-1's at the next bar line */
            void *data = NULL;
            intptr_t n = e->dispatcher(e, effGetChunk, 0, 0, &data, 0.0f);
            static char st2[16384];
            if (n > 0 && n < (intptr_t)sizeof st2) {
                memcpy(st2, data, (size_t)n);
                st2[n] = 0;
                /* (0.6.9: a GEN-1 setting with no parameter of its own: Phrase has one now, which would win) */
                const int ph = br_get(F_ARP_MODE), want = ph == 2 ? 1 : 2;
                char *k = strstr(st2, "\nengine.ARP_MODE=");
                CHECK(k != NULL, "ARP_MODE in the state");
                if (k) {
                    k[17] = (char)('0' + want);
                    while (pos - 4.0 * (double)(long)(pos / 4.0) > 1.0) { /* (played on to early in a bar) */
                        ti.ppqPos = pos;
                        e->processReplacing(e, NULL, out, 128);
                        pos += 128 * ppf;
                    }
                    ti.ppqPos = pos;
                    e->dispatcher(e, effSetChunk, 0, n, st2, 0.0f);
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_ARP_MODE) == ph, "restore while playing waits: %d", br_get(F_ARP_MODE));
                    {   /* 0.4.3: a save before that bar line keeps what was restored */
                        void *d2 = NULL;
                        intptr_t n2 = e->dispatcher(e, effGetChunk, 0, 0, &d2, 0.0f);
                        char key[32];
                        snprintf(key, sizeof key, "\nengine.ARP_MODE=%d\n", want);
                        static char got[16384];
                        if (n2 > 0 && n2 < (intptr_t)sizeof got) {
                            memcpy(got, d2, (size_t)n2);
                            got[n2] = 0;
                        }
                        CHECK(n2 > 0 && strstr(got, key) != NULL, "saved while the restore waits: %s", key + 1);
                    }
                    for (int b = 0; b < 800; b++, pos += 128 * ppf) {
                        ti.ppqPos = pos;
                        e->processReplacing(e, NULL, out, 128);
                    }
                    CHECK(br_get(F_ARP_MODE) == want, "restore while playing landed: %d (want %d)", br_get(F_ARP_MODE), want);
                }
            }
            e->setParameter(e, P_QUANT, 0.0f);
            /* 0.4.2: Routing = 4 ports puts each instrument on its port; Panic; All Notes Off at the stop */
            e->setParameter(e, P_ROUTING, 0.5f);                /* (0.8.0: the middle of three) */
            int seen = 0, bad = 0;
            for (int b = 0; b < 400; b++, pos += 128 * ppf) {
                ti.ppqPos = pos;
                e->processReplacing(e, NULL, out, 128);
                for (int i = 0; i < s->last_n; i++) {
                    if ((s->ev[i].st & 0xF0) == 0x80 && b == 0)
                        continue;   /* (0.4.5: the switch ends what sounded, on the port it went to) */
                    int want_port = 0;
                    for (int p = 0; p < GEN_NPARTS; p++)
                        if (par_get(s, P_CH_DRUMS + p) == (s->ev[i].st & 15))
                            want_port = PART_PORT[p];
                    seen++;
                    bad += s->ev[i].port != want_port;
                }
            }
            CHECK(seen > 20 && !bad, "4 ports: %d of %d events on the wrong port", bad, seen);
            /* 0.8.0: Routing Per part: each part's channel on the part's own port; the drums' other channels (the
             * Simmons', the cowbell's, the chops') on the drums' port, with 4 ports too; back to 4 ports, the same */
            {
                int used[OUT_PORTS] = { 0 }, nused = 0;
                e->setParameter(e, P_ROUTING, 1.0f);
                e->dispatcher(e, effGetParamDisplay, P_ROUTING, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "Per part") && par_get(s, P_ROUTING) == ROUTE_PART, "Routing's third choice '%s'", buf);
                seen = 0, bad = 0;
                for (int b = 0; b < 400; b++, pos += 128 * ppf) {
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    for (int i = 0; i < s->last_n; i++) {
                        if ((s->ev[i].st & 0xF0) == 0x80 && b == 0)
                            continue;
                        int want_port = 0;
                        for (int p = 0; p < GEN_NPARTS; p++)
                            if (par_get(s, P_CH_DRUMS + p) == (s->ev[i].st & 15))
                                want_port = OUT_PART0 + p;
                        seen++;
                        bad += s->ev[i].port != want_port;
                        used[s->ev[i].port % OUT_PORTS]++;
                    }
                }
                for (int p = 0; p < OUT_PORTS; p++)
                    nused += used[p] > 0;
                CHECK(seen > 20 && !bad && nused >= 4 && !used[0], "Per part: %d of %d events on the wrong port, %d ports",
                      bad, seen, nused);
                for (int r = 1; r <= 2; r++) {
                    const int sim = par_get(s, P_SIM_CH), cb = par_get(s, P_COWBCH), chops = par_get(s, P_CHOPS),
                              chch = par_get(s, P_CHOPCH), drums = r == 2 ? OUT_PART0 + GP_DRUMS : PART_PORT[GP_DRUMS];
                    par_set(s, P_ROUTING, r);
                    par_set(s, P_SIM_CH, 16);           /* (1-based: channel 16) */
                    par_set(s, P_COWBCH, 15 - g_lo[P_COWBCH]);   /* (1-based: 15) */
                    par_set(s, P_CHOPS, 1 - g_lo[P_CHOPS]);
                    par_set(s, P_CHOPCH, 13 - g_lo[P_CHOPCH]);   /* (0-based: channel 14) */
                    route_now(s);
                    CHECK(s->route[15] == drums && s->route[14] == drums && s->route[13] == drums,
                          "Routing %d: Simmons %d, cowbell %d, chops %d, not the drums' %d", r, s->route[15], s->route[14],
                          s->route[13], drums);
                    par_set(s, P_SIM_CH, sim);
                    par_set(s, P_COWBCH, cb);
                    par_set(s, P_CHOPS, chops);
                    par_set(s, P_CHOPCH, chch);
                }
                e->setParameter(e, P_ROUTING, 0.5f);
                route_now(s);
                printf("  Routing Per part: every event on its part's port, %d ports in use; the drums' other channels "
                       "on the drums' port\n", nused);
            }
            const int pan = st_get(s, S_PANIC);
            e->setParameter(e, P_PANIC, 1.0f);
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, 128);
            pos += 128 * ppf;
            int c123 = 0, bends = 0, tz121 = 0, last123 = -1, tz_after = 0;
            for (int i = 0; i < s->last_n; i++) {
                const tp_ev *v = &s->ev[i];
                if ((v->st & 0xF0) == 0xB0 && v->note == 123) { c123++; last123 = i; }
                if ((v->st & 0xF0) == 0xE0 && v->vel == 64 && v->note == 0) bends++;
                if (v->st == 0xB3 && v->note == 121) tz121++;
                if (v->st == 0xB3 && v->note != 123 && v->note != 120 && v->note != 121 && last123 >= 0) tz_after++;
            }
            CHECK(st_get(s, S_PANIC) == pan + 1 && c123 == 16 && bends >= 16 && !tz121 && tz_after > 5,
                  "panic: %d, CC 123 x%d, bends x%d, Tanzbaer reset %d, its sound after %d", st_get(s, S_PANIC) - pan,
                  c123, bends, tz121, tz_after);
            e->setParameter(e, P_PANIC, 0.0f);
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, 128);
            pos += 128 * ppf;
            CHECK(st_get(s, S_PANIC) == pan + 1, "panic acts once per press");
            /* 0.5.3: the pads of the plugin's own track (A01 = C0 = 24 by default): Hold fill and Drop while held,
             * Panic on the third; other notes and note-offs of a pad not held change nothing */
            {
                VstMidiEvent m[4];
                struct { int32_t numEvents; intptr_t reserved; VstEvent *events[4]; } list; /* (VstEvents, longer) */
                VstEvents *ep = (VstEvents *)(void *)&list;
                memset(m, 0, sizeof m);
                memset(&list, 0, sizeof list);
                for (int i = 0; i < 4; i++) {
                    m[i].type = kVstMidiType;
                    m[i].byteSize = (int32_t)sizeof m[i];
                    list.events[i] = (VstEvent *)(void *)&m[i];
                }
                /* a note on A01 (channel 3), a stray note, a note-off of A02 not held */
                m[0].midiData[0] = (char)0x92; m[0].midiData[1] = 24; m[0].midiData[2] = 100;
                m[1].midiData[0] = (char)0x90; m[1].midiData[1] = 60; m[1].midiData[2] = 100;
                m[2].midiData[0] = (char)0x80; m[2].midiData[1] = 25; m[2].midiData[2] = 0;
                {
                    ep->numEvents = 3;
                    CHECK(e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f) == 1, "events taken");
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_HOLD_FILL) == 1 && br_get(F_DROP) == 0 && st_get(s, S_PAD_N) == 2 &&
                              st_get(s, S_PAD_LAST) == 60 && st_get(s, S_PAD_CH) == 1 &&
                              par_get(s, P_HOLD) == 0, "pad A01 held: hold %d drop %d, %d notes, last %d ch %d",
                          br_get(F_HOLD_FILL), br_get(F_DROP), st_get(s, S_PAD_N), st_get(s, S_PAD_LAST),
                          st_get(s, S_PAD_CH));
                    /* A02 on (as a note-on), A01 off (as a note-on with velocity 0) */
                    m[0].midiData[0] = (char)0x90; m[0].midiData[1] = 25; m[0].midiData[2] = 90;
                    m[1].midiData[0] = (char)0x92; m[1].midiData[1] = 24; m[1].midiData[2] = 0;
                    ep->numEvents = 2;
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_HOLD_FILL) == 0 && br_get(F_DROP) == 1, "pad A02 held: hold %d drop %d",
                          br_get(F_HOLD_FILL), br_get(F_DROP));
                    /* A02 off, A03 on: Panic once */
                    const int pan2 = st_get(s, S_PANIC);
                    m[0].midiData[0] = (char)0x80; m[0].midiData[1] = 25; m[0].midiData[2] = 0;
                    m[1].midiData[0] = (char)0x90; m[1].midiData[1] = 26; m[1].midiData[2] = 100;
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    for (int b = 0; b < 1400 && br_get(F_DROP); b++) {   /* (Drop lets go at the bar line) */
                        ti.ppqPos = pos;
                        e->processReplacing(e, NULL, out, 128);
                        pos += 128 * ppf;
                    }
                    CHECK(br_get(F_DROP) == 0 && st_get(s, S_PANIC) == pan2 + 1, "pad A03: panic %d, drop %d",
                          st_get(s, S_PANIC) - pan2, br_get(F_DROP));
                    /* Pads from moved up an octave: A01 is now 36, and 24 does nothing */
                    e->setParameter(e, P_PAD_BASE, 36.0f / 127.0f);
                    e->dispatcher(e, effGetParamDisplay, P_PAD_BASE, 0, buf, 0.0f);
                    CHECK(par_get(s, P_PAD_BASE) == 36 && !strcmp(buf, "C1 36"), "pads from %d '%s'",
                          par_get(s, P_PAD_BASE), buf);
                    m[0].midiData[0] = (char)0x90; m[0].midiData[1] = 24; m[0].midiData[2] = 100;
                    ep->numEvents = 1;
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_HOLD_FILL) == 0, "the old note does nothing");
                    m[0].midiData[1] = 36;
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_HOLD_FILL) == 1, "the new A01 holds the fill");
                    m[0].midiData[0] = (char)0x80;
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_HOLD_FILL) == 0, "let go");
                    CHECK(e->dispatcher(e, effProcessEvents, 0, 0, NULL, 0.0f) == 1, "no events");
                    /* 0.10.4: a note of its own coming back (the same bytes, within half a second) presses no pad, and
                     * neither does its note-off; with another velocity, or later, it is a pad's */
                    {
                        int k = -1, c = 0, vel = 0;
                        for (int b = 0; b < 4000 && k < 0; b++) {
                            ti.ppqPos = pos;
                            e->processReplacing(e, NULL, out, 128);
                            pos += 128 * ppf;
                            for (int i = 0; i < s->last_n; i++)
                                if ((s->ev[i].st & 0xF0) == 0x90 && s->ev[i].vel > 1 && s->ev[i].note < 100)
                                    k = s->ev[i].note, c = s->ev[i].st & 15, vel = s->ev[i].vel;
                        }
                        CHECK(k >= 0, "a note went out");
                        k = k < 0 ? 0 : k;
                        const int heard = st_get(s, S_PAD_N), back = st_get(s, S_PAD_ECHO);
                        e->setParameter(e, P_PAD_BASE, (float)k / 127.0f);
                        for (int t = 0; t < 6; t++) {      /* on, off as sent; softer, off; as sent but late, off */
                            const int on = !(t & 1);
                            if (t == 4)
                                s->sent[c][k].at[0] = s->sent[c][k].at[1] = s->samples - (int64_t)s->sr;
                            m[0].midiData[0] = (char)((on ? 0x90 : 0x80) | c);
                            m[0].midiData[1] = (char)k;
                            m[0].midiData[2] = (char)(!on ? 0 : t == 2 ? (s->sent[c][k].vel[1] == vel - 1 ? 126 : vel - 1) : vel);
                            if (t == 2)                    /* (whatever went out meanwhile) */
                                s->sent[c][k].vel[0] = s->sent[c][k].vel[1] = (uint8_t)vel;
                            ep->numEvents = 1;
                            e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                            CHECK((__atomic_load_n(&s->pad_held, __ATOMIC_RELAXED) & 1) == (on && t > 1),
                                  "a note back, step %d: pad held %d", t, s->pad_held);
                        }
                        CHECK(st_get(s, S_PAD_N) == heard + 2 && st_get(s, S_PAD_ECHO) == back + 1, "%d pads, %d back",
                              st_get(s, S_PAD_N) - heard, st_get(s, S_PAD_ECHO) - back);
                        ti.ppqPos = pos;
                        e->processReplacing(e, NULL, out, 128);
                        pos += 128 * ppf;
                    }
                    e->setParameter(e, P_PAD_BASE, 24.0f / 127.0f);
                    /* 0.5.6: A04 Mutate (the most while held), A05 New seed, A06 / A07 style down / up, A09 drums
                     * muted while held, A08 Solo + A10: bass soloed */
#define PAD(i, st_, n_, v_) (m[i].midiData[0] = (char)(st_), m[i].midiData[1] = (char)(24 + (n_)), m[i].midiData[2] = (char)(v_))
                    const int seed0 = par_get(s, P_SEED), style0 = par_get(s, P_STYLES);
                    PAD(0, 0x90, 3, 100); PAD(1, 0x90, 4, 100); PAD(2, 0x90, 6, 100); PAD(3, 0x90, 8, 100);
                    ep->numEvents = 4;
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_MUTATE) == g_lo[P_MUTATE] + g_steps[P_MUTATE] - 1 && par_get(s, P_SEED) != seed0 &&
                              par_get(s, P_SEED) < 1000 && br_get(F_SEED) == par_get(s, P_SEED) &&
                              par_get(s, P_STYLES) == (style0 + 1) % GEN_NSTYLES && br_get(F_STYLE) == par_get(s, P_STYLES) &&
                              br_get(F_PART_MUTE) == 1 << GP_DRUMS && br_get(F_PART_SOLO) == 0,
                          "pads: mutate %d, seed %d -> %d, style %d -> %d, mute %02x solo %02x", br_get(F_MUTATE), seed0,
                          par_get(s, P_SEED), style0, par_get(s, P_STYLES), br_get(F_PART_MUTE), br_get(F_PART_SOLO));
                    PAD(0, 0x80, 3, 0); PAD(1, 0x80, 8, 0); PAD(2, 0x90, 7, 100); PAD(3, 0x90, 9, 100);
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_MUTATE) == g_lo[P_MUTATE] + par_get(s, P_MUTATE) && br_get(F_PART_MUTE) == 0 &&
                              br_get(F_PART_SOLO) == 1 << GP_BASS, "let go of Mutate and drums, Solo + bass: %d %02x %02x",
                          br_get(F_MUTATE), br_get(F_PART_MUTE), br_get(F_PART_SOLO));
                    PAD(0, 0x80, 7, 0); PAD(1, 0x80, 9, 0); PAD(2, 0x90, 5, 100); PAD(3, 0x90, 5, 100);
                    e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                    ti.ppqPos = pos;
                    e->processReplacing(e, NULL, out, 128);
                    pos += 128 * ppf;
                    CHECK(br_get(F_PART_SOLO) == 0 && par_get(s, P_STYLES) == (style0 + GEN_NSTYLES - 1) % GEN_NSTYLES,
                          "solo let go; style down twice: %d", par_get(s, P_STYLES));
                    void *pst = NULL;
                    e->dispatcher(e, effGetChunk, 0, 0, &pst, 0.0f);
                    CHECK(pst && !strstr((const char *)pst, "PART_MUTE") && !strstr((const char *)pst, "PART_SOLO"),
                          "mutes and solos not saved");
#undef PAD
                    /* 0.5.9: what the pads moved goes back to the host (the worker reports it within about 100 ms);
                     * what the host set itself doesn't */
                    {
                        struct timespec w = { 0, 350000000L };
                        nanosleep(&w, NULL);
                        const int a_style = __atomic_load_n(&automated[P_STYLES], __ATOMIC_RELAXED),
                                  a_seed = __atomic_load_n(&automated[P_SEED], __ATOMIC_RELAXED),
                                  a_genre = __atomic_load_n(&automated[P_GSTYLE0 + gen_style_cat(par_get(s, P_STYLES))],
                                                            __ATOMIC_RELAXED),
                                  a_base = __atomic_load_n(&automated[P_PAD_BASE], __ATOMIC_RELAXED);
                        CHECK(a_style >= 1 && a_seed >= 1 && a_genre >= 1 && a_base == 0 &&
                                  (PT_DISPLAY ? __atomic_load_n(&updates, __ATOMIC_RELAXED) >= 1 : updates == 0),
                              "reported: style %d seed %d genre picker %d, Pads from (host-set) %d, updates %d", a_style,
                              a_seed, a_genre, a_base, updates);
                    }
                    e->setParameter(e, P_STYLES, (float)style0 / (float)(STYLE_STEPS - 1));
                    /* 0.6.7: a held pad lights its button (reported, and read back by the host) without becoming the
                     * value: A01 Hold fill, A04 Mutate, A09 drums muted; then Panic lit while A03 is held */
                    {
                        struct timespec w = { 0, 120000000L };
#define PAD(i, st_, n_, v_) (m[i].midiData[0] = (char)(st_), m[i].midiData[1] = (char)(24 + (n_)), m[i].midiData[2] = (char)(v_))
                        const int mu0 = par_get(s, P_MUTATE), dr0 = par_get(s, P_ON0 + GP_DRUMS),
                                  bs0 = par_get(s, P_ON0 + GP_BASS);
                        PAD(0, 0x90, 0, 100); PAD(1, 0x90, 3, 100); PAD(2, 0x90, 8, 100);
                        ep->numEvents = 3;
                        e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                        ti.ppqPos = pos;
                        e->processReplacing(e, NULL, out, 128);
                        pos += 128 * ppf;
                        nanosleep(&w, NULL);
                        CHECK(dr0 == 1 && bs0 == 1 && rep_of(P_HOLD) == 1.0f && rep_of(P_MUTATE) == 1.0f &&
                                  rep_of(P_ON0 + GP_DRUMS) == 0.0f && e->getParameter(e, P_HOLD) == 1.0f &&
                                  e->getParameter(e, P_ON0 + GP_DRUMS) == 0.0f && e->getParameter(e, P_ON0 + GP_BASS) == 1.0f &&
                                  par_get(s, P_HOLD) == 0 && par_get(s, P_MUTATE) == mu0 && par_get(s, P_ON0 + GP_DRUMS) == 1,
                              "pads lit: hold %g mutate %g drums %g (values %d %d %d)", (double)rep_of(P_HOLD),
                              (double)rep_of(P_MUTATE), (double)rep_of(P_ON0 + GP_DRUMS), par_get(s, P_HOLD),
                              par_get(s, P_MUTATE), par_get(s, P_ON0 + GP_DRUMS));
                        e->setParameter(e, P_HOLD, 1.0f);   /* (an echo arriving late: still not the value) */
                        CHECK(par_get(s, P_HOLD) == 0, "a late echo of the light: hold %d", par_get(s, P_HOLD));
                        PAD(0, 0x80, 0, 0); PAD(1, 0x80, 3, 0); PAD(2, 0x80, 8, 0);
                        e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                        ti.ppqPos = pos;
                        e->processReplacing(e, NULL, out, 128);
                        pos += 128 * ppf;
                        nanosleep(&w, NULL);
                        CHECK(rep_of(P_HOLD) == 0.0f && rep_of(P_ON0 + GP_DRUMS) == 1.0f &&
                                  rep_of(P_MUTATE) == (float)mu0 / (float)(g_steps[P_MUTATE] - 1) &&
                                  br_get(F_HOLD_FILL) == 0 && par_get(s, P_ON0 + GP_DRUMS) == 1,
                              "pads let go: hold %g drums %g mutate %g", (double)rep_of(P_HOLD),
                              (double)rep_of(P_ON0 + GP_DRUMS), (double)rep_of(P_MUTATE));
                        PAD(0, 0x90, 2, 100);           /* Panic: acts on the press, lit while held */
                        ep->numEvents = 1;
                        const int pan3 = st_get(s, S_PANIC);
                        e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                        for (int b = 0; b < 2; b++) {
                            ti.ppqPos = pos;
                            e->processReplacing(e, NULL, out, 128);
                            pos += 128 * ppf;
                        }
                        nanosleep(&w, NULL);
                        CHECK(st_get(s, S_PANIC) == pan3 + 1 && rep_of(P_PANIC) == 1.0f && par_get(s, P_PANIC) == 0,
                              "Panic pad held: %d panics, lit %g", st_get(s, S_PANIC) - pan3, (double)rep_of(P_PANIC));
                        PAD(0, 0x80, 2, 0);
                        e->dispatcher(e, effProcessEvents, 0, 0, ep, 0.0f);
                        nanosleep(&w, NULL);
                        CHECK(rep_of(P_PANIC) == 0.0f && par_get(s, P_PANIC) == 0, "Panic pad let go: %g",
                              (double)rep_of(P_PANIC));
#undef PAD
                        /* 0.6.8: the page's HOLD FILL / DROP: a tap leaves one on until the next tap (the MPC sends
                         * 0 for a tap on a lit button), a hold acts while held; PANIC counts a press shorter than a
                         * block */
#define BLOCK() (ti.ppqPos = pos, e->processReplacing(e, NULL, out, 128), pos += 128 * ppf)
                        e->setParameter(e, P_HOLD, 1.0f);
                        e->setParameter(e, P_HOLD, 0.0f);
                        BLOCK();
                        nanosleep(&w, NULL);
                        CHECK(br_get(F_HOLD_FILL) == 1 && rep_of(P_HOLD) == 1.0f && par_get(s, P_HOLD) == 0,
                              "a tap on HOLD FILL: engine %d, shown %g", br_get(F_HOLD_FILL), (double)rep_of(P_HOLD));
                        e->setParameter(e, P_HOLD, 0.0f);
                        BLOCK();
                        nanosleep(&w, NULL);
                        CHECK(br_get(F_HOLD_FILL) == 0 && e->getParameter(e, P_HOLD) == 0.0f,   /* (the host sent the 0) */
                              "HOLD FILL tapped again: engine %d, shown %g", br_get(F_HOLD_FILL), (double)e->getParameter(e, P_HOLD));
                        struct timespec hold = { 0, 300000000L };
                        e->setParameter(e, P_HOLD, 1.0f);
                        BLOCK();
                        const int held_on = br_get(F_HOLD_FILL);
                        nanosleep(&hold, NULL);
                        e->setParameter(e, P_HOLD, 0.0f);
                        BLOCK();
                        CHECK(held_on == 1 && br_get(F_HOLD_FILL) == 0 && !s->mom_latch, "HOLD FILL held: %d, then %d",
                              held_on, br_get(F_HOLD_FILL));
                        e->setParameter(e, P_DROP, 1.0f);   /* a tap, then a press-and-tap that only lets it go */
                        e->setParameter(e, P_DROP, 0.0f);
                        const int drop_latched = s->mom_latch == 2;
                        e->setParameter(e, P_DROP, 1.0f);
                        e->setParameter(e, P_DROP, 0.0f);
                        BLOCK();
                        CHECK(drop_latched && !s->mom_latch && par_get(s, P_DROP) == 0, "DROP tapped on, then off: %d %d",
                              drop_latched, s->mom_latch);
                        const int pan4 = st_get(s, S_PANIC);
                        e->setParameter(e, P_PANIC, 1.0f);
                        e->setParameter(e, P_PANIC, 0.0f);
                        BLOCK();
                        CHECK(st_get(s, S_PANIC) == pan4 + 1, "a short PANIC press: %d panics", st_get(s, S_PANIC) - pan4);
#undef BLOCK
                    }
                }
            }
            /* 0.5.4: the Simmons lanes: off with Drum set = Kit; with All, Electro's zaps on channel 10, notes 0 and 1
             * (a CV track's pads A01, A02), on the drums' port with Routing = 4 ports; with Simmons, no kit notes */
            {
                CHECK(par_get(s, P_DSET) == DS_ALL && par_get(s, P_SIM_CH) == 10 && par_get(s, P_SIM1_NOTE) == 0 &&
                          par_get(s, P_SIM2_NOTE) == 1 && br_get(F_SIM_CHAN) == 10 && br_get(F_LANE0 + L_SIM1) == 0,
                      "Simmons defaults: set %d ch %d notes %d %d, engine ch %d", par_get(s, P_DSET),
                      par_get(s, P_SIM_CH), par_get(s, P_SIM1_NOTE), par_get(s, P_SIM2_NOTE), br_get(F_SIM_CHAN));
                e->dispatcher(e, effGetParamDisplay, P_SIM_CH, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "10"), "Simmons ch text '%s'", buf);
                e->dispatcher(e, effGetParamDisplay, P_DSET, 0, buf, 0.0f);
                CHECK(!strcmp(buf, "All"), "Drum set text '%s'", buf);   /* (0.5.5: All for a new copy) */
                e->setParameter(e, P_STYLES, (float)GS_ELECTRO / (float)(STYLE_STEPS - 1));
                int sim[3] = { 0, 0, 0 }, kit[3] = { 0, 0, 0 }, badport[3] = { 0, 0, 0 }, badnote[3] = { 0, 0, 0 };
                for (int phase = 0; phase < 3; phase++) {
                    e->setParameter(e, P_DSET, phase == 0 ? 0.25f : phase == 1 ? 0.0f : 0.5f);   /* Kit, All, Simmons */
                    for (int b = 0; b < 5600; b++) {
                        ti.ppqPos = pos;
                        e->processReplacing(e, NULL, out, 128);
                        pos += 128 * ppf;
                        if (b < 1400)
                            continue;                       /* (a bar or two for the change to come in) */
                        for (int i = 0; i < s->last_n; i++) {
                            const tp_ev *v = &s->ev[i];
                            if ((v->st & 0xF0) != 0x90 || !v->vel)
                                continue;
                            if ((v->st & 15) == 9) {
                                sim[phase]++;
                                badport[phase] += v->port != 1;
                                badnote[phase] += v->note > 1;
                            } else if ((v->st & 15) == 3) {
                                kit[phase]++;
                            }
                        }
                    }
                }
                CHECK(!sim[0] && kit[0] > 50, "Kit: Simmons %d, kit %d", sim[0], kit[0]);
                CHECK(sim[1] >= 3 && kit[1] > 50 && !badport[1] && !badnote[1],
                      "All: Simmons %d (port wrong %d, note wrong %d), kit %d", sim[1], badport[1], badnote[1], kit[1]);
                CHECK(sim[2] >= 3 && !kit[2] && !badport[2] && !badnote[2], "Simmons only: Simmons %d, kit %d", sim[2],
                      kit[2]);
                e->setParameter(e, P_DSET, 0.25f);
            }
            ti.flags = kVstPpqPosValid | kVstTempoValid; /* stop */
            e->processReplacing(e, NULL, out, 128);
            int off123 = 0;
            for (int i = 0; i < s->last_n; i++)
                off123 += (s->ev[i].st & 0xF0) == 0xB0 && s->ev[i].note == 123;
            CHECK(off123 == 7, "stop: All Notes Off on the 7 parts' channels: %d", off123);
            for (int b = 0; b < 5; b++)
                e->processReplacing(e, NULL, out, 128);
            e->setParameter(e, P_ROUTING, 0.0f);
        }
        /* 0.5.0: the app's presets, after the built-in programs */
        {
            const double ppf = 120.0 / (60.0 * 44100.0);
            CHECK(prog_count(s) == NPROG + 2 && e->numPrograms == NPROG + 2, "presets listed: %d", e->numPrograms);
            CHECK(e->dispatcher(e, effGetProgramNameIndexed, NPROG, 0, buf, 0.0f) == 1 && !strcmp(buf, "Test slot A") &&
                  e->dispatcher(e, effGetProgramNameIndexed, NPROG + 1, 0, buf, 0.0f) == 1 && !strcmp(buf, "Zeta") &&
                  e->dispatcher(e, effGetProgramNameIndexed, NPROG + 2, 0, buf, 0.0f) == 0, "preset names");
            static char before[16384];
            void *d0 = NULL;
            const intptr_t n0 = e->dispatcher(e, effGetChunk, 0, 0, &d0, 0.0f);
            if (n0 > 0 && n0 < (intptr_t)sizeof before)
                memcpy(before, d0, (size_t)n0);
            ti.flags = kVstPpqPosValid | kVstTempoValid;
            e->setParameter(e, P_BAND, 1.0f);    /* All 7 */
            e->processReplacing(e, NULL, out, 128);
            const int feel = br_get(F_FEEL), slots = st_get(s, S_SLOT);
            e->dispatcher(e, effSetProgram, 0, NPROG, NULL, 0.0f);
            CHECK(par_get(s, P_STYLES) == 7 && par_get(s, P_SEED) == 3210 && par_get(s, P_BAND) == 3 && s->prog_req == NPROG,
                  "the page shows the preset at once (0.5.1): style %d", par_get(s, P_STYLES));
            e->processReplacing(e, NULL, out, 128);
            unsigned on = 0;
            for (int p = 0; p < GEN_NPARTS; p++)
                on |= (unsigned)(br_get(F_PART(p, PF_ON)) == 1) << p;
            CHECK(st_get(s, S_SLOT) == slots + 1 && br_get(F_STYLE) == 7 && br_get(F_SEED) == 43210 && br_get(F_PHRASE) == 2 &&
                  br_get(F_SWING) == swing_lo + 6 && br_get(F_PART(GP_LEAD, PF_CHAN)) == 5 && br_get(F_FEEL) == feel,
                  "preset: style %d seed %d phrase %d swing %d lead ch %d", br_get(F_STYLE), br_get(F_SEED), br_get(F_PHRASE),
                  br_get(F_SWING), br_get(F_PART(GP_LEAD, PF_CHAN)));
            CHECK(on == (1u << GP_DRUMS | 1u << GP_LEAD) && par_get(s, P_BAND) == 3 && par_get(s, P_STYLES) == 7 &&
                  par_get(s, P_SEED) == 3210 && par_get(s, P_CH_LEAD) == 5 && par_get(s, P_SWING) == 6,
                  "preset's parts %02x, band %d, page: style %d seed %d lead ch %d", on, par_get(s, P_BAND),
                  par_get(s, P_STYLES), par_get(s, P_SEED), par_get(s, P_CH_LEAD));
            e->processReplacing(e, NULL, out, 128);
            CHECK(br_get(F_SEED) == 43210 && on == (1u << GP_DRUMS | 1u << GP_LEAD), "the page doesn't undo it");
            /* the project keeps it exactly (seed past 9999, parts no Band plays), and the preset by name */
            void *data = NULL;
            intptr_t n = e->dispatcher(e, effGetChunk, 0, 0, &data, 0.0f);
            static char kept[16384];
            if (n > 0 && n < (intptr_t)sizeof kept) {
                memcpy(kept, data, (size_t)n);
                kept[n] = 0;
            }
            CHECK(n > 0 && strstr(kept, "\nprogram.name=Test slot A\n"), "preset's name saved");
            e->dispatcher(e, effSetProgram, 0, 0, NULL, 0.0f);
            e->setParameter(e, P_SEED, 0.0f);
            e->setParameter(e, P_BAND, 1.0f);
            e->processReplacing(e, NULL, out, 128);
            CHECK(br_get(F_SEED) == 0 && br_get(F_PART(GP_BASS, PF_ON)) == 1, "changed before reload");
            e->dispatcher(e, effSetChunk, 0, n, kept, 0.0f);
            e->processReplacing(e, NULL, out, 128);
            on = 0;
            for (int p = 0; p < GEN_NPARTS; p++)
                on |= (unsigned)(br_get(F_PART(p, PF_ON)) == 1) << p;
            CHECK(br_get(F_SEED) == 43210 && on == (1u << GP_DRUMS | 1u << GP_LEAD) && e->dispatcher(e, effGetProgram, 0, 0, NULL, 0.0f) == NPROG,
                  "reloaded: seed %d parts %02x program %ld", br_get(F_SEED), on, (long)e->dispatcher(e, effGetProgram, 0, 0, NULL, 0.0f));
            /* the page moved after: the page wins (Band sends its parts) */
            e->setParameter(e, P_BAND, 1.0f);
            e->processReplacing(e, NULL, out, 128);
            CHECK(br_get(F_PART(GP_BASS, PF_ON)) == 1 && br_get(F_PART(GP_RAND, PF_ON)) == 1, "Band after a preset");
            /* while playing: at the next bar line, like the app's slots; what the preset lacks stays */
            ti.flags = kVstTransportPlaying | kVstPpqPosValid | kVstTempoValid;
            pos = 128.0;
            for (int b = 0; b < 60; b++, pos += 128 * ppf) {
                ti.ppqPos = pos;
                e->processReplacing(e, NULL, out, 128);
            }
            const int seed = br_get(F_SEED);
            e->dispatcher(e, effSetProgram, 0, NPROG + 1, NULL, 0.0f);
            CHECK(par_get(s, P_STYLES) == 24, "Zeta on the page at once");
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, 128);
            pos += 128 * ppf;
            CHECK(br_get(F_STYLE) == 7, "Zeta waits for the bar line: style %d", br_get(F_STYLE));
            for (int b = 0; b < 800; b++, pos += 128 * ppf) {
                ti.ppqPos = pos;
                e->processReplacing(e, NULL, out, 128);
            }
            CHECK(br_get(F_STYLE) == 24 && br_get(F_SEED) == seed && par_get(s, P_STYLES) == 24,
                  "Zeta landed: style %d (page %d), seed %d (was %d)", br_get(F_STYLE), par_get(s, P_STYLES), br_get(F_SEED), seed);
            ti.flags = kVstPpqPosValid | kVstTempoValid;
            for (int b = 0; b < 3; b++)
                e->processReplacing(e, NULL, out, 128);
            e->dispatcher(e, effSetChunk, 0, n0, before, 0.0f);  /* (the state from before, for the checks below) */
            /* 0.5.1: a file added while this copy is open shows in the next copy made, not in this one */
            char path[300];
            snprintf(path, sizeof path, "%s/middle.json", preset_dir);
            FILE *f = fopen(path, "w");
            if (f) {
                fputs("{\"name\": \"Test slot A\", \"settings\": {}}", f);
                fclose(f);
            }
            AEffect *e4 = VSTPluginMain(host);
            CHECK(prog_count(self(e4)) == NPROG + 3 && prog_count(s) == NPROG + 2, "new file: %d here, %d in a new copy",
                  prog_count(s) - NPROG, prog_count(self(e4)) - NPROG);
            CHECK(e4->dispatcher(e4, effGetProgramNameIndexed, NPROG + 1, 0, buf, 0.0f) == 1 && !strcmp(buf, "Test slot A 2"),
                  "same name numbered: '%s'", buf);
            e4->dispatcher(e4, effClose, 0, 0, NULL, 0.0f);
            remove(path);
            e->processReplacing(e, NULL, out, 128);
        }
        e->setParameter(e, P_SOURCE, 0.0f);    /* back to the test pattern: the engine's notes end */
        e->processReplacing(e, NULL, out, 128);
        CHECK(s->src == 0, "source switched back");
    }

    e->dispatcher(e, effGetParamDisplay, P_STATUS, 0, buf, 0.0f);
    printf("plugin_test: ALSA %s, status '%s', sent %lu, failed %lu\n", s->out.seq ? "open" : "not available", buf,
           s->out.sent, s->out.failed);
    CHECK(s->out.seq ? (s->out.failed == 0 && s->out.sent > 0) : !strcmp(buf, "No ALSA"), "status");
    e->dispatcher(e, effGetParamDisplay, P_DELAY, 0, buf, 0.0f);
    CHECK(!strcmp(buf, "7"), "Delay ms text %s", buf);
    e->dispatcher(e, effGetParamDisplay, P_CV, 0, buf, 0.0f);
    CHECK(!strcmp(buf, "Ramp (n/a)"), "CV out text %s", buf);

    int caught_up = 0;                          /* (a busy test machine can run the second into a stall of its own) */
    /* 0.10.7: the stutter log: a play at real time, 3 s: a knob turned, then the host held up for 40 ms with the sound
     * stopped; the next style by pad (told to the host, with a page refresh); then held up again, caught up by itself */
    {
        e->setParameter(e, P_SOURCE, 1.0f);
        ti.flags = kVstTransportPlaying | kVstPpqPosValid | kVstTempoValid;
        ti.tempo = 120.0;
        const double q = 128.0 / 44100.0;
        struct timespec at;
        clock_gettime(CLOCK_MONOTONIC, &at);
        double t = (double)at.tv_sec + (double)at.tv_nsec / 1e9;
        const float d0 = e->getParameter(e, P_DDENS);
        for (int b = 0; b < 1030; b++, t += q) {
            if (b >= 250 && b < 300)
                e->setParameter(e, P_DDENS, 0.2f + 0.01f * (float)(b - 250));
            if (b == 310)
                t += 0.040;                     /* (the sound stops: everything after it is later) */
            if (b == 700) {
                VstMidiEvent m;
                memset(&m, 0, sizeof m);
                m.type = kVstMidiType;
                m.byteSize = sizeof m;
                m.midiData[0] = (char)0x90;
                m.midiData[1] = (char)(par_get(s, P_PAD_BASE) + PAD_NEXT);
                m.midiData[2] = 100;
                struct { VstEvents e; VstEvent *more[1]; } evs;
                memset(&evs, 0, sizeof evs);
                evs.e.numEvents = 1;
                evs.e.events[0] = (VstEvent *)&m;
                e->dispatcher(e, effProcessEvents, 0, 0, &evs.e, 0.0f);
            }
            const double due = t + (b == 800 ? 0.040 : 0.0);
            at.tv_sec = (time_t)due;
            at.tv_nsec = (long)((due - (double)at.tv_sec) * 1e9);
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &at, NULL);
            ti.ppqPos = pos;
            e->processReplacing(e, NULL, out, 128);
            pos += 128 * 120.0 / (60.0 * 44100.0);
        }
        ti.flags = kVstPpqPosValid | kVstTempoValid;
        e->processReplacing(e, NULL, out, 128);
        const int32_t *p = s->slog.play[(s->slog.no - 1) % SL_PLAYS];
        CHECK(sl_verdict(p) == SV_STALL && p[PL_LOST_N] >= 1 && p[PL_LOST_US] > 25000 && p[PL_NOTES] > 0,
              "the stutter log's play: verdict %d, stopped %d times (%d us), late %d times", sl_verdict(p), p[PL_LOST_N],
              p[PL_LOST_US], p[PL_LATE_N]);
        caught_up = p[PL_LATE_N];
        e->setParameter(e, P_DDENS, d0);
        e->setParameter(e, P_SOURCE, 0.0f);
        e->processReplacing(e, NULL, out, 128);
    }

    /* 0.4.1: a copy opened while another has the engine (a project loaded before the last one closed) */
    AEffect *e3 = VSTPluginMain(host);
    e3->dispatcher(e3, effOpen, 0, 0, NULL, 0.0f);
    e3->dispatcher(e3, effSetSampleRate, 0, 0, NULL, 44100.0f);
    e3->setParameter(e3, P_SOURCE, 1.0f);
    br_set(F_PHRASE, 2, 0);                               /* (left over by the first copy) */
    ti.flags = kVstPpqPosValid | kVstTempoValid;
    e3->processReplacing(e3, NULL, out, 128);
    CHECK(!self(e3)->owner, "the new copy waits");

    char path[600];
    snprintf(path, sizeof path, "%s", s->report_path);
    e->dispatcher(e, effMainsChanged, 0, 0, NULL, 0.0f);
    e->dispatcher(e, effClose, 0, 0, NULL, 0.0f);

    /* the report, written at close */
    FILE *f = path[0] ? fopen(path, "r") : NULL;
    CHECK(f != NULL, "report at '%s'", path);
    if (f) {
        static char text[65536];
        size_t n = fread(text, 1, sizeof text - 1, f);
        text[n] = 0;
        fclose(f);
        CHECK(strstr(text, "GEN-1 Port Test") && strstr(text, "starts 8, stops 8") && strstr(text, "CV out: Ramp (n/a)"),
              "report contents:\n%s", text);
        CHECK(strstr(text, "Private") != NULL, "report says what it found of the Private port");
        CHECK(strstr(text, "state: saved 12 times, restored 14 (1 not ours, 12 reached the engine)") &&
              strstr(text, "GEN-1 page: swing 10"), "report's state lines:\n%s", text);
        /* 0.10.7: the stutter log, before the rest */
        const char *log = strstr(text, "STUTTER LOG"), *rest = strstr(text, "THE REST"), *knob = strstr(text, "  Drums dens: "),
                   *gap = strstr(text, "GAP: "), *pad = strstr(text, "told the MPC: Style ");
        CHECK(log && rest && log < rest && strstr(text, "THE WHOLE MPC STALLED. Its sound stopped ") &&
                  strstr(text, "faster than real time (a bounce)") && knob && gap && pad && strstr(knob, " changes in ") &&
                  strstr(text, "In the second before the ") && strstr(text, "the MPC's sound stopped for ") &&
                  (!caught_up || strstr(text, "caught up after ")) && strstr(text, "Preset: "),
              "the report's stutter log:\n%s", text);
        CHECK(pad && strstr(pad, PT_DISPLAY ? " + PAGE REFRESH, audioMasterUpdateDisplay (" : "(page refresh left out") &&
                  !strstr(text, PT_DISPLAY ? "left out: the stutter test build" : "+ PAGE REFRESH"), "its page refreshes:\n%s", text);
        if (getenv("SHOW_REPORT"))
            printf("%s", text);
        remove(path);
    }
    /* the first copy has closed: the new one takes the engine over, from its own state (here the defaults) */
    {
        Inst *s3 = self(e3);
        e3->processReplacing(e3, NULL, out, 128);
        CHECK(s3->owner && st_get(s3, S_TAKEOVER) == 1, "taken over: owner %d, %d", s3->owner, st_get(s3, S_TAKEOVER));
        CHECK(br_get(F_PHRASE) == g_def[F_PHRASE] && br_get(F_PART(GP_DRUMS, PF_CHAN)) == 3 &&
              br_get(F_PART(GP_RAND, PF_CHAN)) == 6, "nothing left over: phrase %d, drums ch %d",
              br_get(F_PHRASE), br_get(F_PART(GP_DRUMS, PF_CHAN)));
        e3->dispatcher(e3, effGetParamDisplay, P_STATUS, 0, buf, 0.0f);
        CHECK(strcmp(buf, "One copy only") != 0, "status after the takeover '%s'", buf);
        e3->dispatcher(e3, effGetParamDisplay, P_CH_CHORDS, 0, buf, 0.0f);
        CHECK(!strcmp(buf, "13"), "Chords ch default %s", buf);
        /* a mean's sum near the top: halved with its count, never wrapped */
        st_set(s3, S_CB_SUM, INT32_MAX - 10);
        st_set(s3, S_CB_N, 1000);
        st_mean_add(s3, S_CB_SUM, S_CB_N, 500);
        CHECK(st_get(s3, S_CB_SUM) > 0 && st_get(s3, S_CB_N) == 501, "mean halved: %d / %d", st_get(s3, S_CB_SUM),
              st_get(s3, S_CB_N));
        e3->dispatcher(e3, effClose, 0, 0, NULL, 0.0f);
        CHECK(br_claim(&fails) && (br_release(&fails), 1), "the engine is free after the last copy");
    }
    remove_presets();
    if (fails) {
        printf("mpc plugin_test: %d failures\n", fails);
        return 1;
    }
    printf("mpc plugin_test: all passed\n");
    return 0;
}
