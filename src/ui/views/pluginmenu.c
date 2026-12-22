/* What the plugins add to the window's menus (ui/tray/plugin_menu.h): the status bar's tools menu, the buttons in the
 * composer, what can be done with a selected text; and one of their commands run (CMD_PLUGIN RUN). */
#include "ui/ui_internal.h"
#include "ui/look/iconnames.h"
#include "ui/tray/plugin_menu.h"
#include "base/util.h"
#include "proto/link.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#define GROUPS 64               /* plugins in the menu; past it not shown */
#define BESIDE 4                /* selection commands as buttons beside a selection; the context menus have them all */
#define SELECTED_MAX (128u << 10)

void ui_plugin_command(const plugin_item *it, const char *text, const ui_thread *t) {   /* text: what was selected, NULL none */
    yc_msg *m = yc_msg_new(CMD_PLUGIN);
    m->i1 = YC_PLUGIN_RUN;
    m->i3 = it->from;
    m->s1 = yc_strdup(it->plugin);
    m->s2 = yc_strdup(it->id);
    if (text) {
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *o = yyjson_mut_obj(d);
        yyjson_mut_doc_set_root(d, o);
        yyjson_mut_obj_add_str(d, o, "text", text);
        m->s3 = yyjson_mut_write(d, 0, NULL);
        yyjson_mut_doc_free(d);
    }
    m->project = t ? t->project : 0;
    m->thread = t ? t->id : 0;
    yc_core_send(m);
}

/* ---- the status bar's menu ---- */

static int groups(const char **ids, const plugin_item **first) {   /* the plugins with something in it */
    const plugin_item *c, *p;
    int nc = plugin_commands(&c), np = plugin_panels(&p), n = 0;
    for (int i = 0; i < nc + np; i++) {
        const plugin_item *it = i < nc ? &c[i] : &p[i - nc];
        if (i < nc && !(it->where & PLUGIN_IN_MENU)) continue;
        int k = 0;
        while (k < n && strcmp(ids[k], it->plugin)) k++;
        if (k == n && n < GROUPS) { ids[n] = it->plugin; first[n++] = it; }
    }
    return n;
}

/* its name: the one plugin's that has something in it, else "Plugins"; NULL: nothing in it */
const char *ui_tools_name(void) {
    const char *ids[GROUPS];
    const plugin_item *first[GROUPS];
    int n = groups(ids, first), all = n + ui_toolbox_on();
    if (!all && !ui_drafts_waiting()) return NULL;
    return all != 1 ? TR(settings_page_plugins) : n ? plugin_text(first[0]->name) : TR(toolbox_name);
}

static void group(cui_ctx *ui, const char *id, const ui_thread *t) {
    const plugin_item *c, *p;
    int nc = plugin_commands(&c), np = plugin_panels(&p);
    for (int pass = 0; pass < 3; pass++)   /* its panels, its commands, its settings */
        for (int i = 0; i < (pass == 1 ? nc : np); i++) {
            const plugin_item *it = pass == 1 ? &c[i] : &p[i];
            if (strcmp(it->plugin, id) || (pass == 1 ? !(it->where & PLUGIN_IN_MENU) : ((it->where & PLUGIN_IN_SETTINGS) != 0) != (pass == 2))) continue;
            const char *icon = ui_icon_named(it->icon);
            cui_push_id_int(ui, pass * PLUGIN_ITEMS + i);
            if (kit_menu_item(ui, plugin_text(it->title), .icon = icon ? icon : pass == 2 ? CUI_ICON_SETTINGS : pass ? NULL : CUI_ICON_PACKAGE, .shortcut = it->shortcut[0] ? it->shortcut : NULL)) {
                if (pass == 1) ui_plugin_command(it, NULL, t);
                else ui_panel_open(it->plugin, it->id);
            }
            cui_pop_id(ui);
        }
}

void ui_tools_menu(cui_ctx *ui, ui_thread *t) {
    const char *ids[GROUPS];
    const plugin_item *first[GROUPS];
    int n = groups(ids, first);
    bool own = ui_toolbox_on();
    ui_drafts_menu(ui);
    if (own) { if (n) kit_menu_label(ui, TR(toolbox_name)); ui_toolbox_menu(ui); }
    for (int i = 0; i < n; i++) {
        if (own || i) kit_menu_separator(ui);
        if (own || n > 1) kit_menu_label(ui, plugin_text(first[i]->name));
        cui_push_id(ui, ids[i]);
        group(ui, ids[i], t);
        cui_pop_id(ui);
    }
}

/* ---- the composer ---- */

static bool speaks(const plugin_item *it) { return !strcmp(it->icon, "mic"); }   /* it has the composer's own place for that */

const plugin_item *ui_composer_mic(void) {
    const plugin_item *it;
    for (int i = 0; (it = plugin_command_in(PLUGIN_IN_COMPOSER, i)); i++) if (speaks(it)) return it;
    return NULL;
}

void ui_composer_commands(cui_ctx *ui, ui_thread *t) {
    const plugin_item *it, *mic = ui_composer_mic();
    for (int i = 0; (it = plugin_command_in(PLUGIN_IN_COMPOSER, i)); i++) {
        if (it == mic) continue;
        const char *icon = ui_icon_named(it->icon);
        cui_push_id(ui, it->plugin);
        cui_push_id(ui, it->id);
        if (kit_icon_button(ui, icon ? icon : CUI_ICON_PACKAGE, plugin_text(it->title))) { t->want_focus = true; ui_plugin_command(it, NULL, t); }
        cui_pop_id(ui);
        cui_pop_id(ui);
    }
}

/* ---- a selected text ---- */

enum { OWN_TRANSLATE, OWN_NOTE, OWN };   /* the built-in toolbox's (Windows); then the plugins' */

int ui_selection_test_own(void) { return OWN; }

int ui_selection_menu(cui_ctx *ui, bool any) {   /* in a context menu: the one picked, for ui_selection_use; -1 none */
    const plugin_item *it;
    int pick = -1;
    for (int i = 0; (it = plugin_command_in(PLUGIN_IN_SELECTION, i)); i++) {
        cui_push_id(ui, it->plugin);
        cui_push_id(ui, it->id);
        if (kit_menu_item(ui, plugin_text(it->title), .icon = ui_icon_named(it->icon), .disabled = !any)) pick = OWN + i;
        cui_pop_id(ui);
        cui_pop_id(ui);
    }
    return pick;
}

int ui_selection_buttons(cui_ctx *ui) {
    const plugin_item *it;
    int pick = -1;
    if (ui_toolbox_on()) {
        if (kit_button(ui, "translate", TR(toolbox_translate), KIT_BUTTON_GHOST, true)) pick = OWN_TRANSLATE;
        if (kit_button(ui, "note", TR(toolbox_save_note), KIT_BUTTON_GHOST, true)) pick = OWN_NOTE;
    }
    for (int i = 0; i < BESIDE && (it = plugin_command_in(PLUGIN_IN_SELECTION, i)); i++) {
        cui_push_id(ui, it->plugin);
        if (kit_button(ui, it->id, plugin_text(it->title), KIT_BUTTON_GHOST, true)) pick = OWN + i;
        cui_pop_id(ui);
    }
    return pick;
}

void ui_selection_use(int pick, const char *text) {
    if (pick < 0 || !text || !*text || strlen(text) > SELECTED_MAX) return;
    const plugin_item *it = pick >= OWN ? plugin_command_in(PLUGIN_IN_SELECTION, pick - OWN) : NULL;
    if (it) ui_plugin_command(it, text, ui_shown_thread());
    else if (pick < OWN) ui_toolbox_run(pick == OWN_NOTE ? "notes" : "translate", text);
}

bool ui_selection_wanted(void) {   /* before a selection is copied out: is anyone told of it */
    return plugin_reads_selection(0) || plugin_reads_selection(1);
}

void ui_text_selected(const char *text) {   /* a text selected with the mouse, let go of */
    if (!text || strlen(text) > SELECTED_MAX || !text[strspn(text, " \n\t\r")]) return;
    for (int from = 0; from < PLUGIN_SOURCES; from++) {
        if (!plugin_reads_selection(from)) continue;
        yc_msg *m = yc_msg_new(CMD_PLUGIN);
        m->i1 = YC_PLUGIN_SELECTED;
        m->i3 = from;
        m->s2 = yc_strdup(text);
        yc_core_send(m);
    }
}
