/* paneldef.h: a panel read from what a program sent, which may be anything. */
#include "core/plugin/paneldef.h"
#include "core/plugin/plugdef.h"
#include "base/util.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>


typedef struct { const char *type, *words, *flags, *list; bool acts; } kind;   /* words, flags: names, a space after each; list: the field its nodes are in */
static const kind KINDS[] = {
    { "section", "title ", "", "children", false },
    { "row", "title description ", "", "children", false },
    { "line", "", "", "children", false },
    { "list", "", "", "children", false },
    { "item", "title detail icon ", "checked ", "children", true },
    { "text", "text tone style ", "", NULL, false },
    { "markdown", "text ", "", NULL, false },
    { "note", "text ", "", NULL, false },
    { "empty", "icon title text ", "", NULL, false },
    { "input", "id value placeholder ", "clear disabled ", NULL, true },
    { "select", "value ", "multiple disabled ", "options", true },
    { "switch", "", "value disabled ", NULL, true },
    { "button", "title icon style confirm ", "disabled ", NULL, true },
    { "model", "of provider model ", "disabled ", "options", true },
    { "shortcut", "value ", "disabled ", NULL, true },
    { "progress", "", "", NULL, false },
    { "divider", "", "", NULL, false },
};

typedef struct { yyjson_mut_doc *d; int left; bool cut; } reader;

static bool named(const char *names, const char *name) {   /* "a b " has "a" */
    size_t n = strlen(name);
    for (const char *p = names; *p; p = strchr(p, ' ') + 1) if (!strncmp(p, name, n) && p[n] == ' ') return true;
    return false;
}

/* a text as it is shown: control characters as spaces (a new line and a tab kept where lines may be), cut at the limit */
static yyjson_mut_val *text_of(reader *r, yyjson_val *v, bool lines) {
    const char *s = yyjson_get_str(v);
    size_t n = yyjson_get_len(v), max = lines ? YC_PANEL_TEXT : YC_PANEL_WORD;
    if (n > max) n = yc_utf8_cut(s, n, max);
    char *t = yc_strndup(s, n);
    for (size_t i = 0; i < n; i++) if (((unsigned char)t[i] < 32 && !(lines && (t[i] == '\n' || t[i] == '\t'))) || t[i] == 127) t[i] = ' ';
    yyjson_mut_val *out = yyjson_mut_strncpy(r->d, t, n);
    free(t);
    return out;
}

static void words(reader *r, yyjson_val *v, const kind *k, yyjson_mut_val *o) {
    yyjson_val *key, *x;
    size_t i, n;
    yyjson_obj_foreach(v, i, n, key, x) {
        const char *name = yyjson_get_str(key);
        if (i > 64) break;   /* (more fields than any type has) */
        if (yyjson_mut_obj_get(o, name) || yyjson_get_len(key) != strlen(name)) continue;
        if (yyjson_is_str(x) && named(k->words, name)) {
            if (!strcmp(name, "id") && !yc_plug_name_ok(yyjson_get_str(x))) continue;
            bool lines = !strcmp(name, "text") || (!strcmp(name, "value") && !strcmp(k->type, "input"));
            yyjson_mut_obj_add(o, yyjson_mut_strcpy(r->d, name), text_of(r, x, lines));
        } else if (yyjson_is_bool(x) && named(k->flags, name)) yyjson_mut_obj_add(o, yyjson_mut_strcpy(r->d, name), yyjson_mut_bool(r->d, yyjson_get_bool(x)));
    }
}

static void options(reader *r, yyjson_val *list, yyjson_mut_val *o) {
    yyjson_mut_val *arr = yyjson_mut_arr(r->d);
    yyjson_val *v;
    size_t i, n;
    yyjson_arr_foreach(list, i, n, v) {
        if (r->left <= 0) { r->cut = true; break; }
        if (!yyjson_is_obj(v)) continue;
        r->left--;
        static const kind OPTION = { "option", "value title label icon ", "checked disabled divider ", NULL, false };
        yyjson_mut_val *x = yyjson_mut_obj(r->d);
        words(r, v, &OPTION, x);
        if (yyjson_mut_obj_size(x)) yyjson_mut_arr_append(arr, x);
    }
    yyjson_mut_obj_add_val(r->d, o, "options", arr);
}

static void nodes(reader *r, yyjson_val *list, yyjson_mut_val *arr, int depth);

static yyjson_mut_val *node(reader *r, yyjson_val *v, int depth) {
    const char *type = yyjson_get_str(yyjson_obj_get(v, "type"));
    const kind *k = NULL;
    for (size_t i = 0; type && i < sizeof KINDS / sizeof KINDS[0]; i++) if (!strcmp(type, KINDS[i].type)) k = &KINDS[i];
    if (!k) return NULL;
    yyjson_mut_val *o = yyjson_mut_obj(r->d);
    yyjson_mut_obj_add_str(r->d, o, "type", k->type);
    words(r, v, k, o);
    if (!strcmp(k->type, "progress")) {
        double at = yyjson_get_num(yyjson_obj_get(v, "value"));
        yyjson_mut_obj_add_real(r->d, o, "value", at > 0 && at < 1 ? at : at >= 1 ? 1 : 0);   /* (nan: 0) */
    }
    if (!strcmp(k->type, "input")) {
        int lines = (int)yyjson_get_int(yyjson_obj_get(v, "lines"));
        if (lines > 1) yyjson_mut_obj_add_int(r->d, o, "lines", lines > 20 ? 20 : lines);
    }
    if (k->acts) {
        const char *act = yyjson_get_str(yyjson_obj_get(v, "do"));
        yyjson_val *with = yyjson_obj_get(v, "with");
        size_t len = 0;
        char *args = yyjson_is_obj(with) ? yyjson_val_write(with, 0, &len) : NULL;
        if (yc_plug_name_ok(act) && (!with || (args && len <= YC_PANEL_WITH))) {
            yyjson_mut_obj_add_strcpy(r->d, o, "do", act);
            if (args) yyjson_mut_obj_add_strncpy(r->d, o, "with", args, len);   /* (as text: handed back as it came) */
        }
        free(args);
    }
    yyjson_val *list = k->list ? yyjson_obj_get(v, k->list) : NULL;
    if (yyjson_is_arr(list)) {
        if (!strcmp(k->list, "options")) options(r, list, o);
        else if (depth < YC_PANEL_DEPTH) {
            yyjson_mut_val *arr = yyjson_mut_arr(r->d);
            nodes(r, list, arr, depth + 1);
            yyjson_mut_obj_add_val(r->d, o, "children", arr);
        } else r->cut = true;
    }
    return o;
}

static void nodes(reader *r, yyjson_val *list, yyjson_mut_val *arr, int depth) {
    yyjson_val *v;
    size_t i, n;
    yyjson_arr_foreach(list, i, n, v) {
        if (r->left <= 0) { r->cut = true; return; }
        r->left--;
        yyjson_mut_val *o = yyjson_is_obj(v) ? node(r, v, depth) : NULL;
        if (o) yyjson_mut_arr_append(arr, o);
    }
}

char *yc_panel_read(const char *json, size_t n, size_t *out_n) {
    *out_n = 0;
    yyjson_doc *d = n && n <= YC_PANEL_MAX ? yyjson_read(json, n, 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(d), *list = yyjson_obj_get(root, "children");
    if (!yyjson_is_arr(list)) { yyjson_doc_free(d); return NULL; }
    reader r = { yyjson_mut_doc_new(NULL), YC_PANEL_NODES, false };
    if (!r.d) abort();
    yyjson_mut_val *o = yyjson_mut_obj(r.d), *arr = yyjson_mut_arr(r.d);
    yyjson_mut_doc_set_root(r.d, o);
    static const kind PANEL = { "panel", "title ", "", NULL, false };
    words(&r, root, &PANEL, o);
    nodes(&r, list, arr, 1);
    yyjson_mut_obj_add_val(r.d, o, "children", arr);
    if (r.cut) yyjson_mut_obj_add_bool(r.d, o, "cut", true);
    char *out = yyjson_mut_write(r.d, 0, out_n);
    yyjson_mut_doc_free(r.d);
    yyjson_doc_free(d);
    return out;
}
