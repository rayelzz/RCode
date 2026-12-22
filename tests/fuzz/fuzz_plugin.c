/* A plugin's description, the marketplace's signed index and a GitHub address (core/plugin/plugdef.c), any bytes: each is
 * refused with a reason or holds. What is kept of a description reads as itself again, its files stay inside the plugin,
 * what it can do is whole lines; an index's entries are each installable or left out. */
#include "base/util.h"
#include "core/plugin/plugdef.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void rights_whole(const char *r) {   /* "kind \t something \n" each, nothing that is not to be shown */
    for (const char *p = r; *p;) {
        const char *nl = strchr(p, '\n'), *tab = nl ? memchr(p, '\t', (size_t)(nl - p)) : NULL;
        if (!tab || tab == p || tab + 1 == nl) abort();
        for (const char *q = tab + 1; q < nl; q++) if ((unsigned char)*q < 32 && *q != '\t') abort();
        p = nl + 1;
    }
}

static bool climbs(const char *path) {   /* a part that is "..", or one that starts at the root */
    if (*path == '/') return true;
    for (const char *p = path; *p; p += strcspn(p, "/") + (p[strcspn(p, "/")] == '/')) if (!strncmp(p, "..", 2) && (!p[2] || p[2] == '/')) return true;
    return false;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const char *all = (const char *)data, *why = NULL;
    char at[80];
    yc_plug p;
    if (yc_plug_parse(all, size, size & 1 ? "macos" : NULL, &p, &why, at)) {
        if (!yc_plug_id_ok(p.id) || !p.version[0] || !p.json) abort();
        for (int k = 0; k < YC_PLUG_KINDS; k++) for (int i = 0; i < p.nfiles[k]; i++) if (!yc_plug_path_ok(p.files[k][i]) || climbs(p.files[k][i])) abort();
        char *rights = yc_plug_rights(&p, (int)(size & 3));
        rights_whole(rights);
        if (yc_plug_rights_grew(rights, rights)) abort();
        yc_plug again;
        if (strlen(p.json) <= YC_PLUG_FILE_MAX) {
            if (!yc_plug_parse(p.json, strlen(p.json), NULL, &again, &why, at) || strcmp(again.json, p.json)) abort();
            char *same = yc_plug_rights(&again, (int)(size & 3));
            if (strcmp(same, rights)) abort();
            free(same);
            yc_plug_free(&again);
        }
        free(rights);
    } else if (!why || strncmp(why, "core-plugin-", 12) || !memchr(at, 0, sizeof at)) abort();
    yc_plug_free(&p);

    size_t nsig = 0;
    const char *json = all;
    size_t n = size;
    if (yc_plug_signed_split(all, size, &nsig)) {
        if (!nsig || nsig >= size) abort();
        json = all + nsig; n = size - nsig;
    }
    yc_plug_index x;
    if (yc_plug_index_parse(json, n, "macos", "0.1.1", &x)) {
        if (x.n > YC_PLUG_OFFERS || !x.json) abort();
        for (int i = 0; i < x.n; i++) {
            const yc_plug_offer *o = &x.offers[i];
            if (!yc_plug_id_ok(o->id) || strncmp(o->url, "https://", 8) || strlen(o->sha256) != 64 || o->size <= 0 || yc_plug_offer_of(&x, o->id) != o) abort();
            rights_whole(o->rights);
        }
        yc_plug_index_free(&x);
    }

    char *text = yc_strndup(all, size), url[300], ref[128], sub[256];
    if (yc_plug_github(text, url, sizeof url, ref, sizeof ref, sub, sizeof sub)) {
        if (strncmp(url, "https://github.com/", 19) || ref[0] == '-' || climbs(sub) || strpbrk(url, " \t\r\n\"'$`\\;&|")) abort();
    }
    free(text);
    return 0;
}
