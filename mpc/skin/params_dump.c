/* SPDX-License-Identifier: GPL-3.0-only */
/* GEN-1 MPC plugin (0.5.9): the plugin's parameters as the skin builder's parameter list (Open MPC's params.json
 * shape: the list order is the VST index; each has a key, a name, and options or a min / max). Built on the host by
 * skin/build_skin.sh and run there; never shipped. Option texts come from the plugin itself (its parameter text at
 * each value), so the skin's baked option names match what the plugin shows. */
#include "../plugin.c"

static intptr_t host(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt)
{
    (void)e; (void)op; (void)idx; (void)val; (void)ptr; (void)opt;
    return 0;
}

static void json_str(const char *t)
{
    putchar('"');
    for (; *t; t++) {
        if (*t == '"' || *t == '\\')
            putchar('\\');
        if ((unsigned char)*t >= 32)
            putchar(*t);
    }
    putchar('"');
}

/* a key from a parameter's name: "Part A ch" -> "part_a_ch" (unique: the names are) */
static void key_of(int i, char *k, size_t n)
{
    size_t j = 0;
    for (const char *c = PAR_NAME[i]; *c && j + 1 < n; c++) {
        const char ch = *c;
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))
            k[j++] = ch;
        else if (ch >= 'A' && ch <= 'Z')
            k[j++] = (char)(ch - 'A' + 'a');
        else if (j && k[j - 1] != '_')
            k[j++] = '_';
    }
    while (j && k[j - 1] == '_')
        j--;
    k[j] = 0;
}

int main(void)
{
    AEffect *e = VSTPluginMain(host);
    if (!e)
        return 1;
    Inst *s = self(e);
    printf("{\n  \"name\": \"GEN-1 Port Test\",\n  \"params\": [\n");
    for (int i = 0; i < NPAR; i++) {
        char key[64], txt[STR_MAX + 1];
        key_of(i, key, sizeof key);
        printf("    {\"key\": ");
        json_str(key);
        printf(", \"name\": ");
        json_str(PAR_NAME[i]);
        const int n = g_steps[i], keep = par_get(s, i);
        /* options for short lists the plugin names; numbers otherwise (the Sound slots change meaning with
         * "Sounds of", so they stay numbers) */
        if (((n >= 2 && n <= 100) || i == P_STYLES) && !(i >= P_SND0 && i <= P_SND_LAST)) {
            printf(", \"options\": [");
            for (int k = 0; k < n; k++) {
                par_set(s, i, k);
                param_text(s, i, txt);
                printf("%s", k ? ", " : "");
                json_str(txt);
            }
            printf("]");
        } else {
            printf(", \"min\": 0, \"max\": %d, \"display\": \"int\"", n > 1 ? n - 1 : 1);
        }
        par_set(s, i, keep);
        printf(", \"default\": %d", keep);
        if (i == P_HOLD || i == P_DROP || i == P_PANIC)
            printf(", \"momentary\": true");
        printf("}%s\n", i + 1 < NPAR ? "," : "");
    }
    printf("  ],\n  \"sounds\": [\n");   /* (0.6.1: each instrument's control names, for the SOUNDS page) */
    for (int i = 0; i < NINST; i++) {
        printf("    {\"name\": ");
        json_str(INST[i].name);
        printf(", \"controls\": [");
        for (int c = 0; c < g_snd_n[i]; c++) {
            printf("%s", c ? ", " : "");
            json_str(g_snd[i][c].name ? g_snd[i][c].name : "");
        }
        printf("]}%s\n", i + 1 < NINST ? "," : "");
    }
    /* (0.7.1: each style's name, tempo range, JV-1010 parts and the style guide's suggested sounds, for the SUGGESTED
     * page: the core's own tables, so the page says what the app says) */
    printf("  ],\n  \"styles\": [\n");
    for (int st = 0; st < GEN_NSTYLES; st++) {
        int lo, hi, jv[4];
        gen_style_bpm(st, &lo, &hi);
        eng_jv_hint(st, jv);
        printf("    {\"name\": ");
        json_str(gen_style_name(st));
        printf(", \"cat\": %d", gen_style_cat(st));   /* (0.10.0: the STYLE page's tiles, a genre's in the enum's order) */
        printf(", \"bpm\": [%d, %d], \"jv\": [", lo, hi);
        for (int k = 0; k < 4; k++) {
            printf("%s[%d, ", k ? ", " : "", jv[k]);
            json_str(eng_jv_part(jv[k]));
            printf("]");
        }
        printf("], \"sounds\": [");
        for (int w = 0; w < SH_COUNT; w++) {
            printf("%s", w ? ", " : "");
            json_str(eng_sound_hint(st, w));
        }
        printf("]}%s\n", st + 1 < GEN_NSTYLES ? "," : "");
    }
    printf("  ]\n}\n");
    e->dispatcher(e, effClose, 0, 0, NULL, 0.0f);
    return 0;
}
