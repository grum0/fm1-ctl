/* SPDX-License-Identifier: GPL-3.0-only */
/* 0.6.4: projects saved by older plugin versions load the same. states/ holds, for 0.5.2-0.5.5 and 0.6.8, a project saved
 * untouched and one with every parameter moved, each written by a build of that version (states/make_states.sh).
 * Each is restored into this build, and then:
 *   - every parameter the old version had shows the same text (by name; the live Status and the momentary ones
 *     aside);
 *   - every GEN-1 setting the old state held is the same in this build's state (what the engine plays);
 *   - each parameter that sets a GEN-1 setting agrees with it (no parameter showing one thing while the engine
 *     plays another), and the pattern grid is empty.
 * usage: state_test <states dir> <name>...   (name: "v0.5.2-1" for v0.5.2-1.state / .params) */
#include "../plugin.c"
#include <limits.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s: ", cur); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *cur = "";
static VstTimeInfo ti;

static intptr_t host(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    (void)e; (void)idx; (void)val; (void)ptr; (void)opt;
    return op == audioMasterGetTime ? (intptr_t)&ti : 0;
}

static char *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = (char *)calloc(1, (size_t)*n + 1);
    if (b && fread(b, 1, (size_t)*n, f) != (size_t)*n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

/* the value of "engine.<name>=" in a state, or INT_MIN */
static int engine_val(const char *state, const char *name)
{
    char key[96];
    snprintf(key, sizeof key, "\nengine.%s=", name);
    const char *p = strstr(state, key);
    return p ? atoi(p + strlen(key)) : INT_MIN;
}

static void blocks(AEffect *e, int n)
{
    static float l[128], r[128];
    float *out[2] = { l, r };
    for (int b = 0; b < n; b++)
        e->processReplacing(e, NULL, out, 128);
}

static void one(const char *dir, const char *name)
{
    cur = name;
    char path[512];
    long sn = 0, pn = 0;
    snprintf(path, sizeof path, "%s/%s.state", dir, name);
    char *old = slurp(path, &sn);
    snprintf(path, sizeof path, "%s/%s.params", dir, name);
    char *pars = slurp(path, &pn);
    CHECK(old && pars, "files");
    if (!old || !pars) {
        free(old);
        free(pars);
        return;
    }
    AEffect *e = VSTPluginMain(host);
    e->dispatcher(e, effSetSampleRate, 0, 0, NULL, 44100.0f);
    e->dispatcher(e, effOpen, 0, 0, NULL, 0.0f);
    e->dispatcher(e, effMainsChanged, 0, 1, NULL, 0.0f);
    blocks(e, 4);
    e->dispatcher(e, effSetChunk, 0, (intptr_t)sn, old, 0.0f);
    blocks(e, 40);
    Inst *s = self(e);
    const int had_styles = strstr(pars, "Styles\t") != NULL;   /* (0.10.0 on) */
    const int had_hat = strstr(pars, "Hat level\t") != NULL;    /* (0.9.0 on) */
    const int had_grid = strstr(pars, "Grid lane\t") != NULL;   /* (0.6.2 on; before strtok cuts it up) */

    /* the parameters the old version had, as it showed them */
    int seen = 0;
    for (char *ln = strtok(pars, "\n"); ln; ln = strtok(NULL, "\n")) {
        char *tab = strchr(ln, '\t');
        if (!tab)
            continue;
        *tab = 0;
        const char *text = tab + 1;
        if (!strcmp(ln, "Status") || !strcmp(ln, "Hold fill") || !strcmp(ln, "Drop") || !strcmp(ln, "Panic") ||
            !strcmp(ln, "Macro"))
            continue;
        int i = 0;
        while (i < NPAR && strcmp(PAR_NAME[i], ln))
            i++;
        CHECK(i < NPAR, "parameter '%s' gone", ln);
        if (i == NPAR)
            continue;
        char buf[64] = { 0 };
        e->dispatcher(e, effGetParamDisplay, i, 0, buf, 0.0f);
        CHECK(!strcmp(buf, text), "%s: '%s', was '%s'", ln, buf, text);
        seen++;
    }
    CHECK(seen >= 30, "only %d parameters compared", seen);
    CHECK(had_styles || (par_get(s, P_STYLES) == par_get(s, P_STYLE) && par_get(s, P_STYLES) < OLD_NSTYLES),
          "Styles %d, Style %d in a project from before it", par_get(s, P_STYLES), par_get(s, P_STYLE));
    CHECK(had_hat || (br_get(F_HAT_LEVEL) == 0 && g_lo[P_HATLEVEL] + par_get(s, P_HATLEVEL) == 0),
          "Hat level %d in a project from before it", br_get(F_HAT_LEVEL));

    /* the GEN-1 settings the old state held */
    void *data = NULL;
    const intptr_t n = e->dispatcher(e, effGetChunk, 0, 0, &data, 0.0f);
    char *now = (char *)calloc(1, (size_t)n + 2);
    now[0] = '\n';
    memcpy(now + 1, data, (size_t)n);
    char *oldn = (char *)calloc(1, (size_t)sn + 2);
    oldn[0] = '\n';
    memcpy(oldn + 1, old, (size_t)sn);
    int settings = 0;
    for (const char *p = strstr(oldn, "\nengine."); p; p = strstr(p + 1, "\nengine.")) {
        char nm[96];
        size_t k = 0;
        p += 8;
        while (p[k] && p[k] != '=' && k < sizeof nm - 1) {
            nm[k] = p[k];
            k++;
        }
        nm[k] = 0;
        const int was = atoi(p + k + 1), is = engine_val(now, nm);
        const int id = br_find(nm);
        if (id >= 0 && not_saved(id))
            continue;
        if (had_grid && id >= F_LOCK_ON0 && id <= F_LOCK_LAST)
            continue;   /* (0.6.9: the shown lane may come back from its On / Out parameters; compared by name above) */
        CHECK(is == was, "setting %s: %d, was %d", nm, is, was);
        settings++;
    }
    CHECK(settings > 100, "only %d settings compared", settings);

    /* (0.6.9: a project saved with Source = Test kept GEN-1's settings as they were while its parameters moved: the
     * parameters take over when GEN-1 plays, in the old version as here. So with GEN-1 on, they must agree.) */
    if (par_get(s, P_SOURCE) == 0) {
        e->setParameter(e, P_SOURCE, 1.0f);
        blocks(e, 40);
        void *d2 = NULL;
        const intptr_t n2 = e->dispatcher(e, effGetChunk, 0, 0, &d2, 0.0f);
        free(now);
        now = (char *)calloc(1, (size_t)n2 + 2);
        now[0] = '\n';
        memcpy(now + 1, d2, (size_t)n2);
    }
    /* each parameter that sets a setting agrees with it; the grid is empty */
    for (int id = 0; id < F_COUNT; id++) {
        int par, k;
        if (!g_by_par[id] || not_saved(id) || !par_for(id, engine_val(now, br_name(id)), &par, &k))
            continue;
        if (par == P_SEED)
            k %= 10000;
        CHECK(par_get(s, par) == k, "%s shows %d, the engine has %d (%s)", PAR_NAME[par], par_get(s, par), k, br_name(id));
    }
    for (int p = 0; p < GEN_NPARTS; p++)
        CHECK(par_get(s, P_ON0 + p) == (engine_val(now, br_name(F_PART(p, PF_ON))) == 1), "%s", PAR_NAME[P_ON0 + p]);
    int locks = 0;
    for (int i = P_GON0; i <= P_GOFF_LAST; i++)
        locks += par_get(s, i);
    for (int id = F_LOCK_ON0; id <= F_LOCK_LAST; id++)
        locks += engine_val(now, br_name(id)) != 0;
    /* (0.6.9: a version with the grid saved its steps; they were compared by name above) */
    CHECK(!locks || had_grid, "grid not empty");
    free(now);
    free(oldn);
    free(old);
    free(pars);
    e->dispatcher(e, effClose, 0, 0, NULL, 0.0f);
}

int main(int argc, char **argv)
{
    ti.sampleRate = 44100.0;
    ti.tempo = 120.0;
    ti.flags = kVstPpqPosValid | kVstTempoValid;   /* stopped */
    for (int a = 2; a < argc; a++)
        one(argv[1], argv[a]);
    printf("mpc state_test: %d states, %s\n", argc - 2, fails ? "FAILED" : "all load the same");
    return fails != 0;
}
