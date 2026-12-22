/* The interface languages plugins bring (RK_LANGPACKS; pack.h reads a file): which there are, for the settings' language
 * list, and the one chosen ("ui.languagePack", its tag) put over the built-in language it is based on. Not there (its
 * plugin off or removed): the language chosen before it, and it is back when the plugin is. */
#include "ui/ui_internal.h"
#include "ui/lang/pack.h"
#include "ui/res.h"
#include "ui/tray/plugin_menu.h"
#include <stdlib.h>
#include <string.h>

#define PACKS 32   /* languages listed; past it left out */

static struct {
    uint64_t listed, ver;
    char tag[16];                  /* the one in use, "" none */
    yc_tr_pack *now, *before;      /* before: the last one, kept while a frame's text may still point into it */
    struct { char tag[16], name[64], plugin[100]; } list[PACKS];
    int n, used, bad;
} L;

static void use(yc_tr_pack *p) {
    yc_tr_pack_free(L.before);
    L.before = L.now;
    L.now = p;
    yc_tr_use(p);
}

int ui_langs(int i, const char **tag, const char **name) {
    if (i >= 0 && i < L.n) { *tag = L.list[i].tag; *name = L.list[i].name; }
    return L.n;
}

const char *ui_langs_from(int i) { return i >= 0 && i < L.n ? L.list[i].plugin : ""; }

void ui_langs_frame(void) {
    const ui_res *r = ui_res_use((yc_rkey){ RK_LANGPACKS, 0, 0, NULL }, YC_PRIO_BACKGROUND);
    if (r->blob && r->ver != L.listed) {
        L.listed = r->ver;
        L.n = 0;
        for (const char *p = r->blob, *end = r->blob + r->n; p < end && L.n < PACKS;) {   /* "tag \t name \t plugin" lines */
            const char *nl = memchr(p, '\n', (size_t)(end - p)), *t1 = nl ? memchr(p, '\t', (size_t)(nl - p)) : NULL;
            const char *t2 = t1 ? memchr(t1 + 1, '\t', (size_t)(nl - t1 - 1)) : NULL;
            if (!t2) break;
            yc_snprintf(L.list[L.n].tag, sizeof L.list[0].tag, "%.*s", (int)(t1 - p), p);
            yc_snprintf(L.list[L.n].name, sizeof L.list[0].name, "%.*s", (int)(t2 - t1 - 1), t1 + 1);
            yc_snprintf(L.list[L.n].plugin, sizeof L.list[0].plugin, "%.*s", (int)(nl - t2 - 1), t2 + 1);
            L.list[L.n].plugin[strcspn(L.list[L.n].plugin, ":")] = 0;   /* ("owner/name: file") */
            bool there = false;
            for (int i = 0; i < L.n && !there; i++) there = !strcmp(L.list[i].tag, L.list[L.n].tag);
            L.n += !there;
            p = nl + 1;
        }
    }
    const char *want = ui_pref_text(PREF_TEXT_LANGUAGE_PACK);
    if (!*want) { if (L.now) { use(NULL); L.tag[0] = 0; ui_language_apply(); } return; }
    const ui_res *f = ui_res_use((yc_rkey){ RK_LANGPACKS, 0, 0, (char *)want }, YC_PRIO_VISIBLE);
    if (!f->blob || (f->ver == L.ver && !strcmp(want, L.tag))) return;
    L.ver = f->ver;
    yc_snprintf(L.tag, sizeof L.tag, "%s", want);
    int unknown;
    yc_tr_pack *p = f->n ? yc_tr_pack_parse(f->blob, f->n, &L.used, &L.bad, &unknown) : NULL;
    if (p || L.now) use(p);
    ui_language_apply();
    plugin_text_language(L.now ? yc_tr_pack_tag(L.now) : NULL);
}

const char *ui_language_tag(void) { return L.now ? yc_tr_pack_tag(L.now) : yc_tr_tag(yc_tr_locale()); }

const char *ui_language_name(void) {
    for (int i = 0; L.now && i < L.n; i++) if (!strcmp(L.list[i].tag, yc_tr_pack_tag(L.now))) return L.list[i].name;
    return L.now ? yc_tr_pack_tag(L.now) : yc_tr_native_name(yc_tr_locale());
}

int ui_langs_base(void) { return L.now ? yc_tr_pack_base(L.now) : -1; }

bool ui_langs_test(int *used, int *bad) { *used = L.used; *bad = L.bad; return L.now != NULL; }
