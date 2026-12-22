#include "ui/tray/plugin_menu.h"
#include "base/util.h"
#include "ui/lang/tr.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

typedef struct { plugin_item *of; int n; } items;
static items commands, panels;
static yyjson_doc *docs[PLUGIN_SOURCES];
static bool reads[PLUGIN_SOURCES];
static unsigned serial;
static char language[32];

static const char *str(yyjson_val *o, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(o, key));
    return s ? s : "";
}

static void add(items *l, yyjson_val *plugin, yyjson_val *v, unsigned where, int from) {
    if (l->n == PLUGIN_ITEMS || !str(v, "id")[0]) return;
    if (!l->of && !(l->of = malloc(sizeof *l->of * PLUGIN_ITEMS))) abort();
    l->of[l->n++] = (plugin_item){ str(plugin, "id"), str(v, "id"), str(v, "icon"), str(v, "shortcut"), where, from, yyjson_obj_get(v, "title"), yyjson_obj_get(plugin, "name") };
}

void plugin_menu_take(const char *json, int from) {
    if (from < 0 || from >= PLUGIN_SOURCES) return;
    yyjson_doc_free(docs[from]);
    docs[from] = json ? yyjson_read(json, strlen(json), 0) : NULL;
    commands.n = panels.n = 0;
    serial++;
    for (int k = 0; k < PLUGIN_SOURCES; k++) {
        yyjson_val *p, *v;
        size_t i, n, j, m;
        reads[k] = false;
        yyjson_arr_foreach(yyjson_doc_get_root(docs[k]), i, n, p) {
            reads[k] |= yyjson_is_true(yyjson_obj_get(p, "selected"));
            yyjson_arr_foreach(yyjson_obj_get(p, "commands"), j, m, v)
                add(&commands, p, v, (yyjson_is_true(yyjson_obj_get(v, "menu")) ? PLUGIN_IN_MENU : 0) | (yyjson_is_false(yyjson_obj_get(v, "palette")) ? 0 : PLUGIN_IN_PALETTE) |
                                     (yyjson_is_true(yyjson_obj_get(v, "composer")) ? PLUGIN_IN_COMPOSER : 0) | (yyjson_is_true(yyjson_obj_get(v, "selection")) ? PLUGIN_IN_SELECTION : 0), k);
            if (!k) yyjson_arr_foreach(yyjson_obj_get(p, "panels"), j, m, v)   /* (this computer's are not shown in a window on another's) */
                add(&panels, p, v, !strcmp(str(v, "place"), "settings") ? PLUGIN_IN_SETTINGS : 0, k);
        }
    }
}

int plugin_commands(const plugin_item **out) { *out = commands.of; return commands.n; }
int plugin_panels(const plugin_item **out) { *out = panels.of; return panels.n; }

const plugin_item *plugin_command_in(unsigned where, int i) {
    for (int k = 0; k < commands.n; k++) if ((commands.of[k].where & where) && i-- == 0) return &commands.of[k];
    return NULL;
}

const plugin_item *plugin_panel_of(const char *plugin, const char *id) {
    for (int k = 0; plugin && k < panels.n; k++) if (!strcmp(panels.of[k].plugin, plugin) && (!id || !strcmp(panels.of[k].id, id))) return &panels.of[k];
    return NULL;
}

bool plugin_reads_selection(int from) { return from >= 0 && from < PLUGIN_SOURCES && reads[from]; }
unsigned plugin_menu_serial(void) { return serial; }

void plugin_text_language(const char *tag) { yc_snprintf(language, sizeof language, "%s", tag ? tag : ""); }

const char *plugin_text(const void *texts) {
    yyjson_val *v = (yyjson_val *)texts, *t = NULL;
    if (yyjson_is_str(v)) return yyjson_get_str(v);
    if (language[0]) t = yyjson_obj_get(v, language);
    if (!t) t = yyjson_obj_get(v, yc_tr_tag(yc_tr_locale()));
    if (!t) t = yyjson_obj_get(v, "en-US");
    if (!t) {   /* (what it has) */
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        t = yyjson_obj_iter_get_val(yyjson_obj_iter_next(&it));
    }
    return yyjson_is_str(t) ? yyjson_get_str(t) : "";
}
