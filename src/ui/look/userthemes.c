/* S6: the user's own themes (docs/design/product/custom-themes.md). RK_THEMES (the core reads <data>/themes, watched)
 * subscribed always, at the background's priority; each new version parsed here (theme.c's yc_theme_parse: the UI's,
 * the core does not depend on it), the parsed ones added to the registry (those of before forgotten), the others kept
 * with the reason for the settings page. The themes chosen (settings.c "ui.themeLight" / "ui.themeDark") applied again
 * when the files or the choice change: an id not found falls back to the built-in theme of that look (kept chosen:
 * the file back, the theme back). */
#include "ui/ui_internal.h"
#include "ui/look/theme_pairs.h"
#include "ui/res.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BAD_MAX 32

static struct {
    uint64_t ver;
    char applied[2][64];
    bool applied_once;
    struct { char name[128], why[160]; } bad[BAD_MAX];
    int nbad, more;
    struct { char plugin[100], id[32]; } from[64];   /* the plugins' ones, whose each is */
    int nfrom;
} U;

static void bad(const char *file, const char *why) {
    if (U.nbad == BAD_MAX) return;
    yc_snprintf(U.bad[U.nbad].name, sizeof U.bad[0].name, "%s", file);
    yc_snprintf(U.bad[U.nbad++].why, sizeof U.bad[0].why, "%s", why);
}

/* a plugin's file ("owner/name: file"; the person's own have no "/"): its theme does not take the place of the person's,
 * of another plugin's, or of RCode's own two */
static bool taken(const yc_theme_tokens *t) {
    const yc_theme_tokens *x = yc_theme_find(t->id);
    return x && (yc_theme_is_file(x) || x == yc_theme_default(true) || x == yc_theme_default(false));
}

static void parse_all(const ui_res *r) {
    yc_theme_clear_added();
    U.nbad = U.more = U.nfrom = 0;
    const char *p = r->blob, *end = r->blob + r->n;
    while (p && p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) break;
        char head[600];
        yc_snprintf(head, sizeof head, "%.*s", (int)(nl - p), p);
        p = nl + 1;
        char *tab = strchr(head, '\t');
        if (!tab) break;
        *tab = 0;
        long long len = atoll(tab + 1);
        if (!strcmp(head, "more")) { U.more = (int)len; continue; }
        if (len < 0 || len > end - p) {   /* too large (or a blob cut short) */
            bad(head, TR(themes_too_large));
            if (len > 0) break;
            continue;
        }
        yc_theme_tokens t;
        char why[160] = "";
        memset(&t, 0, sizeof t);
        const char *colon = strchr(head, '/') ? strstr(head, ": ") : NULL;
        if (!yc_theme_parse(p, (size_t)len, &t, why, sizeof why)) bad(head, why);
        else if (colon && taken(&t)) bad(head, TR(themes_id_taken));
        else if (!yc_theme_add(&t)) bad(head, TR(themes_full));
        else if (colon && U.nfrom < (int)(sizeof U.from / sizeof U.from[0])) {
            yc_snprintf(U.from[U.nfrom].plugin, sizeof U.from[0].plugin, "%.*s", (int)(colon - head), head);
            yc_snprintf(U.from[U.nfrom++].id, sizeof U.from[0].id, "%s", t.id);
        }
        p += len;
    }
}

void ui_themes_frame(cui_ctx *ui) {
    const ui_res *r = ui_res_use((yc_rkey){ RK_THEMES, 0, 0, NULL }, YC_PRIO_BACKGROUND);
    bool files = r->blob && r->ver != U.ver;
    if (files) { U.ver = r->ver; parse_all(r); }
    const char *dark = ui_pref_theme(true), *light = ui_pref_theme(false);
    if (files || !U.applied_once || strcmp(U.applied[1], dark) || strcmp(U.applied[0], light)) {
        U.applied_once = true;
        yc_snprintf(U.applied[1], sizeof U.applied[1], "%s", dark);
        yc_snprintf(U.applied[0], sizeof U.applied[0], "%s", light);
        const ui_theme_pair *day = light[0] ? ui_pair_find(light) : NULL;
        const ui_theme_pair *night = dark[0] ? ui_pair_find(dark) : NULL;
        const uint32_t *pairs[] = {day ? day->colors : NULL, night ? night->colors : NULL};
        ui_look_choose(ui, night || !dark[0] ? NULL : dark, day || !light[0] ? NULL : light, pairs);
    }
}

/* the settings page's: the files that did not load and why, how many were left out */
int ui_themes_bad(int i, const char **name, const char **why) {
    if (i < 0 || i >= U.nbad) return U.nbad;
    *name = U.bad[i].name;
    *why = U.bad[i].why;
    return U.nbad;
}
int ui_themes_more(void) { return U.more; }

/* a plugin's themes that are in the registry, the i-th; NULL past the last */
const yc_theme_tokens *ui_themes_of(const char *plugin, int i) {
    for (int k = 0; k < U.nfrom; k++)
        if (!strcmp(U.from[k].plugin, plugin) && i-- == 0) return yc_theme_find(U.from[k].id);
    return NULL;
}
