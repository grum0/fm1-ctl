/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test for the MPC plugin's VST2 shell (plugin.c), driven the way the MPC's host contract describes:
 * VSTPluginMain, open twice, parameter queries and the parameter-0 nudge, playing blocks of every allowed size,
 * stop, suspend, close. ALSA may be missing here (no sequencer device); the plugin must carry on without it. */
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
    CHECK(e->numParams == NPAR && e->numInputs == 0 && e->numOutputs == 2 && e->uniqueID == PT_UID, "shape");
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
    double pos = 0.0;
    int loud = 0;
    static const int sizes[] = { 128, 32, 512, 96 };
    for (int b = 0; b < 2000; b++) {
        int fr = sizes[b % 4];
        ti.ppqPos = pos;
        e->processReplacing(e, NULL, out, fr);
        for (int f = 0; f < fr; f++)
            if (l[f] > 0.01f || l[f] < -0.01f) loud++;
        pos += fr * 120.0 / (60.0 * 44100.0);
    }
    CHECK(loud > 100, "blip heard (%d loud frames)", loud);
    Inst *s = self(e);
    CHECK(s->tp.nheld > 0 && s->tp.nheld <= 6, "held while playing: %d", s->tp.nheld);
    ti.flags = kVstPpqPosValid | kVstTempoValid; /* stop */
    e->processReplacing(e, NULL, out, 128);
    CHECK(s->tp.nheld == 0, "nothing held after stop: %d", s->tp.nheld);
    e->dispatcher(e, effGetParamDisplay, P_STATUS, 0, buf, 0.0f);
    printf("plugin_test: ALSA %s, status '%s', sent %lu, failed %lu\n", s->seq ? "open" : "not available", buf,
           s->sent, s->failed);
    CHECK(s->seq ? (s->failed == 0 && s->sent > 0) : !strcmp(buf, "No ALSA"), "status");

    e->dispatcher(e, effMainsChanged, 0, 0, NULL, 0.0f);
    e->dispatcher(e, effClose, 0, 0, NULL, 0.0f);
    if (fails) {
        printf("mpc plugin_test: %d failures\n", fails);
        return 1;
    }
    printf("mpc plugin_test: all passed\n");
    return 0;
}
