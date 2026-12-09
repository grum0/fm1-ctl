/* SPDX-License-Identifier: GPL-3.0-only */
/* 0.6.4: saves a project state from an older plugin build, for state_test.c. Built against that version's plugin.c
 * (make_states.sh compiles it in a checkout of the version's tag) and drives it only through the VST2 calls every
 * version has: open, parameters, blocks, effGetChunk.
 * usage: save_state <seed> <out base>   seed 0: the defaults (a project saved untouched); else random parameters.
 * Writes <out base>.state (the chunk as the MPC stores it) and <out base>.params (name TAB the text it showed). */
#include "plugin.c"

static VstTimeInfo ti;

static intptr_t host(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    (void)e; (void)idx; (void)val; (void)ptr; (void)opt;
    return op == audioMasterGetTime ? (intptr_t)&ti : 0;
}

static unsigned rng = 1;

static float rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float)(rng % 100001u) / 100000.0f;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    const int seed = atoi(argv[1]);
    rng = 2463534242u + (unsigned)seed * 7919u;
    AEffect *e = VSTPluginMain(host);
    if (!e)
        return 1;
    e->dispatcher(e, effSetSampleRate, 0, 0, NULL, 44100.0f);
    e->dispatcher(e, effOpen, 0, 0, NULL, 0.0f);
    e->dispatcher(e, effMainsChanged, 0, 1, NULL, 0.0f);
    static float l[128], r[128];
    float *out[2] = { l, r };
    ti.sampleRate = 44100.0;
    ti.tempo = 120.0;
    ti.flags = kVstPpqPosValid | kVstTempoValid;   /* stopped */
    char name[64], text[64];
    if (seed) {
        /* every parameter but the momentary ones, the live text and CV out (its worker reads devices) */
        static const char *skip[] = { "Status", "Hold fill", "Drop", "Panic", "Macro", "CV out" };
        for (int i = 0; i < e->numParams; i++) {
            memset(name, 0, sizeof name);
            e->dispatcher(e, effGetParamName, i, 0, name, 0.0f);
            int sk = 0;
            for (size_t k = 0; k < sizeof skip / sizeof *skip; k++)
                sk |= !strcmp(name, skip[k]);
            const float v = rnd();
            if (!sk)
                e->setParameter(e, i, v);
            if (i % 8 == 7)
                e->processReplacing(e, NULL, out, 128);
        }
    }
    for (int b = 0; b < 40; b++)
        e->processReplacing(e, NULL, out, 128);
    struct timespec t = { 0, 300000000L };     /* (the worker's reports) */
    nanosleep(&t, NULL);
    for (int b = 0; b < 8; b++)
        e->processReplacing(e, NULL, out, 128);
    char path[512];
    snprintf(path, sizeof path, "%s.params", argv[2]);
    FILE *f = fopen(path, "w");
    if (!f)
        return 1;
    for (int i = 0; i < e->numParams; i++) {
        memset(name, 0, sizeof name);
        memset(text, 0, sizeof text);
        e->dispatcher(e, effGetParamName, i, 0, name, 0.0f);
        e->dispatcher(e, effGetParamDisplay, i, 0, text, 0.0f);
        fprintf(f, "%s\t%s\n", name, text);
    }
    fclose(f);
    void *data = NULL;
    const intptr_t n = e->dispatcher(e, effGetChunk, 0, 0, &data, 0.0f);
    snprintf(path, sizeof path, "%s.state", argv[2]);
    if (n <= 0 || !(f = fopen(path, "wb")))
        return 1;
    fwrite(data, 1, (size_t)n, f);
    fclose(f);
    e->dispatcher(e, effClose, 0, 0, NULL, 0.0f);
    return 0;
}
