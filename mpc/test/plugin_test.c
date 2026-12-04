/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test for the MPC plugin's VST2 shell (plugin.c), driven the way the MPC's host contract describes:
 * VSTPluginMain, open twice, parameter queries and the parameter-0 nudge, playing blocks of every allowed size in
 * both timings and with a delay, CV Watch and Ramp (no `Private` port here), stop, suspend, close, and the report
 * file. ALSA may be missing here (no sequencer device); the plugin must carry on without it. */
#include "../plugin.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static VstTimeInfo ti;

static intptr_t host(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    (void)e; (void)idx; (void)val; (void)ptr; (void)opt;
    return op == audioMasterGetTime ? (intptr_t)&ti : 0;
}

int main(void)
{
    AEffect *e = VSTPluginMain(host);
    CHECK(e && e->magic == kEffectMagic && e->object && e->resvd2 == 0, "identity");
    if (!e)
        return 1;
    CHECK(e->numParams == NPAR && NPAR == 22 && e->numInputs == 0 && e->numOutputs == 2 && e->uniqueID == PT_UID, "shape");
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
        CHECK(strlen(buf) >= 1 && strlen(buf) <= 9, "param %d text '%s'", i, buf);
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
    /* run 4: GEN-1 (10.4) on the MPC's transport: the engine's messages go out, the blip on every beat, nothing
     * held by the test pattern, and a second copy set to GEN-1 stays silent */
    {
        e->setParameter(e, P_SOURCE, 1.0f);
        e->setParameter(e, P_BAND, 1.0f);   /* all 7 parts */
        e->setParameter(e, P_STYLE, 3.0f / (float)(GEN_NSTYLES - 1));
        CHECK(s->owner, "the first copy has the engine");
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
    CHECK(!strcmp(buf, "Ramp"), "CV out text %s", buf);

    char path[600];
    snprintf(path, sizeof path, "%s", s->report_path);
    e->dispatcher(e, effMainsChanged, 0, 0, NULL, 0.0f);
    e->dispatcher(e, effClose, 0, 0, NULL, 0.0f);

    /* the report, written at close */
    FILE *f = path[0] ? fopen(path, "r") : NULL;
    CHECK(f != NULL, "report at '%s'", path);
    if (f) {
        static char text[16384];
        size_t n = fread(text, 1, sizeof text - 1, f);
        text[n] = 0;
        fclose(f);
        CHECK(strstr(text, "GEN-1 Port Test") && strstr(text, "starts 5, stops 5") && strstr(text, "CV out: Ramp"),
              "report contents:\n%s", text);
        CHECK(strstr(text, "Private") != NULL, "report says what it found of the Private port");
        remove(path);
    }
    if (fails) {
        printf("mpc plugin_test: %d failures\n", fails);
        return 1;
    }
    printf("mpc plugin_test: all passed\n");
    return 0;
}
