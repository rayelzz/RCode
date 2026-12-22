/* The settings' Plugins page: the marketplace (RK_MARKET, the signed index as the core took it) and the plugins here
 * (RK_PLUGINS), the toolbox among them; one installed, updated, turned off, gone back from, uninstalled (CMD_PLUGIN; the
 * core does all of it), its details, what a new one can do asked about first (EV_PLUGIN_STAGED), and one of the person's own.
 *
 * Both resources are JSON, parsed once a version and kept: the rows point into them, only the ones in view are built. A
 * plugin's texts are {"en-US": .., "zh-CN": ..}, picked when drawn. */
#include "ui/ui_internal.h"
#include "ui/look/iconnames.h"
#include "ui/look/theme_pairs.h"
#include "ui/res.h"
#include "ui/tray/plugin_menu.h"
#include "proto/link.h"
#include "base/util.h"
#include <cui/cui_app.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#define ROW 60.0f
#define TILE 36.0f
#define STAGED 8                /* asked about, one after the other; past it the oldest is not installed */
#define PUBLISH_URL "https://github.com/rayelzz/rcode-plugins"
#define TOOLBOX "rcode/toolbox"

static const struct { const char *key; int label; const char *icon; } KIND[] = {   /* the first one a plugin has is its icon */
    { "themes", TR_plugins_kind_themes, CUI_ICON_PALETTE },
    { "panels", TR_plugins_kind_panels, CUI_ICON_LAYOUT_DASHBOARD },
    { "commands", TR_plugins_kind_commands, CUI_ICON_TERMINAL },
    { "mcpServers", TR_plugins_kind_tools, CUI_ICON_SERVER },
    { "skills", TR_plugins_kind_skills, CUI_ICON_LAYERS },
    { "languages", TR_plugins_kind_languages, CUI_ICON_GLOBE },
    { "syntaxes", TR_plugins_kind_syntaxes, CUI_ICON_CODE },
};
enum { KINDS = sizeof KIND / sizeof KIND[0] };
enum { TAB_MARKET, TAB_MINE };

typedef struct { uint64_t ver; yyjson_doc *doc; } copy;

static struct {
    copy market, mine;
    int tab, kind;                  /* kind: 0 all, else KIND's index + 1 */
    char query[96];
    yyjson_val **row;               /* what the search and the kind keep, again only when one of them changes */
    int n, cap, updates;
    char key[180];
    bool asked_open;                /* the details' plugin gone: closed */
    char open_id[100];              /* the details shown; "" none */
    char gone_id[100];              /* asked about removing; "" none */
    bool gone_data;                 /* with what it kept */
    char log_id[100];               /* its program's log shown; "" none */
    bool github, focus, fresh;      /* the two small dialogs */
    char typed[400];
    struct { char *token; yyjson_doc *doc; } staged[STAGED];
    int nstaged;
} P;

void ui_plugin_run(int op, const char *what, int more) {
    yc_msg *m = yc_msg_new(CMD_PLUGIN);
    m->i1 = op;
    m->s1 = yc_strdup(what ? what : "");
    m->i2 = more;
    yc_core_send(m);
}

/* ---- reading them ---- */

static void take(copy *c, const ui_res *r) {
    if (!r->blob || r->ver == c->ver) return;
    yyjson_doc *d = yyjson_read(r->blob, r->n, 0);
    c->ver = r->ver;
    if (!d) return;
    yyjson_doc_free(c->doc);
    c->doc = d;
    P.key[0] = 0;
    P.n = 0;   /* (they pointed into the one before) */
}

static const char *str(yyjson_val *o, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(o, key));
    return s ? s : "";
}

static const char *said(yyjson_val *o, const char *key) { return plugin_text(yyjson_obj_get(o, key)); }

static yyjson_val *mine(void) { return P.mine.doc ? yyjson_obj_get(yyjson_doc_get_root(P.mine.doc), "plugins") : NULL; }
static yyjson_val *market(void) { return P.market.doc ? yyjson_doc_get_root(P.market.doc) : NULL; }

static yyjson_val *by_id(yyjson_val *list, const char *id) {
    size_t i, n;
    yyjson_val *o;
    yyjson_arr_foreach(list, i, n, o) if (!strcmp(str(o, "id"), id)) return o;
    return NULL;
}

static bool on(yyjson_val *o, const char *key) { return yyjson_is_true(yyjson_obj_get(o, key)); }

static bool working(const char *id) {   /* being fetched or put in */
    size_t i, n;
    yyjson_val *v, *busy = P.mine.doc ? yyjson_obj_get(yyjson_doc_get_root(P.mine.doc), "busy") : NULL;
    yyjson_arr_foreach(busy, i, n, v) if (yyjson_equals_str(v, id)) return true;
    return false;
}

/* its files of a kind: names (the marketplace's "has"), or paths and servers (one's own description) */
static yyjson_val *brings(yyjson_val *o, int kind) {
    yyjson_val *has = yyjson_obj_get(o, "has");
    return yyjson_obj_get(has ? has : yyjson_obj_get(o, "contributes"), KIND[kind].key);
}

static const char *icon_of(yyjson_val *o) {
    for (int k = 0; k < KINDS; k++) if (yyjson_arr_size(brings(o, k))) return KIND[k].icon;
    return CUI_ICON_PACKAGE;
}

static bool icontains(const char *s, const char *q) {
    size_t n = strlen(q);
    for (; *s; s++) if (!strncasecmp(s, q, n)) return true;
    return false;
}

static void filter(void) {
    char key[180];
    yc_snprintf(key, sizeof key, "%d\t%d\t%s\t%u", P.tab, P.kind, P.query, yc_tr_revision());
    if (!strcmp(key, P.key)) return;
    yc_snprintf(P.key, sizeof P.key, "%s", key);
    yyjson_val *list = P.tab == TAB_MINE ? mine() : market(), *o;
    size_t i, max;
    P.n = 0;
    yyjson_arr_foreach(list, i, max, o) {
        if (P.kind && !yyjson_arr_size(brings(o, P.kind - 1))) continue;
        if (P.query[0] && !icontains(said(o, "name"), P.query) && !icontains(said(o, "description"), P.query) && !icontains(str(o, "id"), P.query) &&
            !icontains(str(o, "author"), P.query)) continue;
        if (P.n == P.cap) {
            P.cap = P.cap ? P.cap * 2 : 64;
            P.row = realloc(P.row, sizeof *P.row * (size_t)P.cap);
            if (!P.row) abort();
        }
        P.row[P.n++] = o;
    }
    P.updates = 0;
    yyjson_arr_foreach(mine(), i, max, o) P.updates += str(o, "update")[0] != 0;
}

/* ---- using what one brings ---- */

enum { USE_NONE, USE_CAN, USE_IS };

static int use_state(yyjson_val *m) {
    if (!m || !on(m, "enabled")) return USE_NONE;
    const char *id = str(m, "id"), *now = ui_pref_theme(ui_pal()->dark), *tag, *name;
    int s = USE_NONE;
    const yc_theme_tokens *t;
    for (int i = 0; (t = ui_themes_of(id, i)); i++) { if (!strcmp(t->id, now)) return USE_IS; s = USE_CAN; }
    for (int i = 0, n = ui_langs(-1, NULL, NULL); i < n; i++) {
        if (strcmp(ui_langs_from(i), id)) continue;
        ui_langs(i, &tag, &name);
        if (!strcmp(tag, ui_pref_text(PREF_TEXT_LANGUAGE_PACK))) return USE_IS;
        s = USE_CAN;
    }
    return s;
}

static void use_theme(const yc_theme_tokens *t) {   /* its look comes with it */
    bool dark = t->dark;
    ui_pref_set_theme(dark, t->id);
    if (ui_pal()->dark != dark) ui_pref_set(PREF_THEME, dark ? 1 : 0);
}

static void use_first(const char *id) {   /* its first theme of each look; the look goes on when it has one for it */
    const yc_theme_tokens *t, *of[2] = { NULL, NULL };
    for (int i = 0; (t = ui_themes_of(id, i)); i++) if (!of[t->dark]) of[t->dark] = t;
    bool dark = ui_pal()->dark;
    if (of[!dark]) {
        if (of[dark]) ui_pref_set_theme(!dark, of[!dark]->id);
        else use_theme(of[!dark]);
    }
    if (of[dark]) ui_pref_set_theme(dark, of[dark]->id);
    if (of[0] || of[1]) return;
    const char *tag, *name;
    for (int i = 0, n = ui_langs(-1, NULL, NULL); i < n; i++)
        if (!strcmp(ui_langs_from(i), id)) { ui_langs(i, &tag, &name); ui_pref_set_text(PREF_TEXT_LANGUAGE_PACK, tag); return; }
}

/* ---- a row ---- */

typedef struct { char name[200], meta[200], desc[600]; cui_color c[3]; const char *icon; bool colors, official, hovered, bad, off; } row_paint;

static bool colors_of(yyjson_val *o, cui_color c[3]) {
    yyjson_val *list = yyjson_obj_get(o, "colors");
    if (yyjson_arr_size(list) != 3) return false;
    for (int i = 0; i < 3; i++) {
        const char *s = yyjson_get_str(yyjson_arr_get(list, (size_t)i));
        if (!s || s[0] != '#') return false;
        c[i] = CUI_RGB((unsigned)strtoul(s + 1, NULL, 16));
    }
    return true;
}

/* a theme's is a small window in its colors, any other its kind's icon */
static void paint_tile(cui_ctx *ui, cui_rect r, const row_paint *x) {
    const yc_palette *p = ui_pal();
    if (!x->colors) {
        cui_draw_rect(ui, r, CUI_CORNERS(9), ui_c(p->selected_inactive));
        cui_draw_icon(ui, x->icon, r, r.w * 0.47f, ui_c(p->text_muted));
        return;
    }
    cui_draw_rect_border(ui, r, CUI_CORNERS(9), x->c[0], ui_c(p->separator), 1);
    float u = r.w / 36;
    cui_draw_rect(ui, (cui_rect){ r.x + 8 * u, r.y + 9 * u, 12 * u, 4 * u }, CUI_CORNERS(2 * u), x->c[1]);
    cui_color text = x->c[2];
    cui_draw_rect(ui, (cui_rect){ r.x + 8 * u, r.y + 16.5f * u, 20 * u, 3 * u }, CUI_CORNERS(1.5f * u), text);
    text.a = text.a / 2;
    cui_draw_rect(ui, (cui_rect){ r.x + 8 * u, r.y + 23 * u, 14 * u, 3 * u }, CUI_CORNERS(1.5f * u), text);
}

static void clipped(cui_ctx *ui, cui_font f, float size, float x, float right, cui_rect line, const char *s, yc_color c) {
    char fit[640];
    if (right <= x) return;
    ui_fit_text(ui, f, size, s, right - x, false, fit, sizeof fit);
    cui_draw_text(ui, f, size, (cui_vec2){ x, ui_text_top(ui, f, size, line.y, line.h) }, ui_c(c), fit, -1);
}

static void paint_row(cui_ctx *ui, cui_rect r, void *user) {
    const row_paint *x = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, r, false, false, x->hovered);
    paint_tile(ui, (cui_rect){ r.x + 14, r.y + (r.h - TILE) / 2, TILE, TILE }, x);
    cui_rect top = { r.x, r.y + 11, r.w, 19 }, low = { r.x, r.y + 31, r.w, 17 };
    float left = r.x + 14 + TILE + 12, right = r.x + r.w - 12;
    float mark = x->official ? 18 : 0, room = right - left - mark;
    float nw = cui_measure_text(ui, CUI_FONT_MEDIUM, UI_FONT, x->name, -1).width, mw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, x->meta, -1).width;
    if (nw + 8 + mw > room) nw = fminf(nw, fmaxf(room - 8 - mw, room * 0.6f));
    clipped(ui, CUI_FONT_MEDIUM, UI_FONT, left, left + nw + 1, top, x->name, x->off ? p->text_muted : p->text);
    if (x->official) cui_draw_icon(ui, CUI_ICON_BADGE_CHECK, (cui_rect){ left + nw + 4, top.y, 14, top.h }, 13, ui_c(p->accent));
    clipped(ui, CUI_FONT_BODY, UI_FONT_SMALL, left + nw + mark + 8, right, top, x->meta, p->text_dim);
    clipped(ui, CUI_FONT_BODY, UI_FONT_SMALL, left, right, low, x->desc, x->bad ? p->warning : p->text_muted);
}

static void row_of(yyjson_val *o, row_paint *x) {
    memset(x, 0, sizeof *x);
    const char *author = str(o, "author"), *name = said(o, "name");
    yc_snprintf(x->name, sizeof x->name, "%s", *name ? name : str(o, "id"));
    if (!strcmp(str(o, "from"), "builtin")) yc_snprintf(x->meta, sizeof x->meta, "%s", TR(plugins_builtin));
    else yc_snprintf(x->meta, sizeof x->meta, "%s%s%s", author, *author ? " \xc2\xb7 " : "", str(o, "version"));
    yc_snprintf(x->desc, sizeof x->desc, "%s", said(o, "description"));
    x->official = on(o, "official");
    x->icon = icon_of(o);
    x->colors = colors_of(o, x->c);
}

static void open_details(const char *id) { yc_snprintf(P.open_id, sizeof P.open_id, "%s", id); }
static void ask_remove(const char *id) { yc_snprintf(P.gone_id, sizeof P.gone_id, "%s", id); P.gone_data = false; }

static void busy_mark(cui_ctx *ui) {
    kit_loader(ui, KIT_LOADER_ORBIT, 16);
    kit_tooltip(ui, TR(plugins_working), 0);
}

/* what can be done with it at once: installed, updated, used. m: it among the plugins here, NULL not */
static void main_action(cui_ctx *ui, const char *id, yyjson_val *m, yyjson_val *offer, bool dialog) {
    int use = use_state(m);
    if (working(id)) busy_mark(ui);
    else if (m && str(m, "update")[0]) {
        if (kit_button(ui, "update", TR(plugins_update), dialog ? KIT_BUTTON_PRIMARY : KIT_BUTTON_TINTED, true)) ui_plugin_run(YC_PLUGIN_UPDATE, id, 0);
    } else if (use == USE_CAN) {
        if (kit_button(ui, "use", TR(plugins_use), dialog ? KIT_BUTTON_PRIMARY : KIT_BUTTON_NEUTRAL, true)) use_first(id);
    } else if (use == USE_IS) kit_text(ui, TR(plugins_in_use), .small = true, .tone = KIT_TONE_ACCENT, .nowrap = true);
    else if (m) { if (!dialog && P.tab == TAB_MARKET) kit_text(ui, on(m, "enabled") ? TR(plugins_installed) : TR(plugins_off), .small = true, .tone = KIT_TONE_DIM, .nowrap = true); }
    else if (offer && !on(offer, "fits")) kit_text(ui, TR(plugins_unfit), .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
    else if (offer && kit_button(ui, "install", TR(plugins_install), dialog ? KIT_BUTTON_PRIMARY : KIT_BUTTON_TINTED, true)) ui_plugin_run(YC_PLUGIN_INSTALL, id, 0);
}

static void more_menu(cui_ctx *ui, yyjson_val *m) {
    const char *id = str(m, "id"), *from = str(m, "from"), *folder = str(m, "folder"), *home = str(m, "homepage");
    bool in_place = !strcmp(from, "folder"), builtin = !strcmp(from, "builtin");
    kit_dropdown(ui, "more", .icon = CUI_ICON_ELLIPSIS, .tip = TR(common_more), .placement = CUI_PLACE_BOTTOM_END) {
        if (kit_menu_item(ui, TR(plugins_details), .icon = CUI_ICON_INFO)) open_details(id);
        const plugin_item *panels;
        for (int i = 0, n = plugin_panels(&panels); i < n; i++) {
            if (strcmp(panels[i].plugin, id)) continue;
            cui_push_id_int(ui, i);
            if (kit_menu_item(ui, plugin_text(panels[i].title), .icon = ui_icon_named(panels[i].icon) ? ui_icon_named(panels[i].icon) : CUI_ICON_LAYOUT_DASHBOARD)) ui_panel_open(id, panels[i].id);
            cui_pop_id(ui);
        }
        if (!strcmp(id, TOOLBOX) && ui_toolbox_on() && kit_menu_item(ui, TR(plugins_setup), .icon = CUI_ICON_SETTINGS)) ui_settings_open(SET_PAGE_TOOLBOX);
        if (!builtin && !ui_remote()) {
            if (in_place && kit_menu_item(ui, TR(plugins_open_project), .icon = CUI_ICON_FOLDER_OPEN)) { ui_trust_then_import(folder, NULL, NULL, NULL); ui_settings_close(); }
            if (kit_menu_item(ui, TR(plugins_show), .icon = CUI_ICON_FOLDER)) ui_cmd(CMD_REVEAL, 0, 0, folder, NULL, 0, 0);
        }
        if (*home && kit_menu_item(ui, TR(plugins_homepage), .icon = CUI_ICON_EXTERNAL_LINK)) ui_open_link(ui, 0, NULL, 0, true, home);
        if (str(m, "previous")[0] && kit_menu_item(ui, TRS(plugins_rollback, TS("version", str(m, "previous"))), .icon = CUI_ICON_ROTATE_CCW)) ui_plugin_run(YC_PLUGIN_ROLLBACK, id, 0);
        if (!builtin) {
            kit_menu_separator(ui);
            if (kit_menu_item(ui, in_place ? TR(common_remove) : TR(plugins_uninstall), .icon = CUI_ICON_TRASH_2, .danger = true)) ask_remove(id);
        }
    }
}

static void line(cui_ctx *ui, yyjson_val *o) {
    const char *id = str(o, "id");
    yyjson_val *m = P.tab == TAB_MINE ? o : by_id(mine(), id);
    row_paint x;
    row_of(o, &x);
    char why[400];
    yyjson_val *program = yyjson_obj_get(o, "program");
    const char *wrong = str(o, "bad")[0] ? str(o, "bad") : !strcmp(str(program, "state"), "failed") ? str(program, "error") : "";
    if (P.tab == TAB_MINE && *wrong) { yc_snprintf(x.desc, sizeof x.desc, "%s", yc_tr_core(wrong, why, sizeof why)); x.bad = true; }
    x.off = P.tab == TAB_MINE && !on(o, "enabled");
    cui_push_id(ui, id);
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(ROW), .gap = 10, .align = CUI_ALIGN_CENTER, .pad_right = 12) {
        x.hovered = ui_hovering(ui, "row");
        cui_canvas_result r = ui_painted(ui, "row", CUI_FILL, CUI_PX(ROW), paint_row, &x, sizeof x);
        if (r.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
        if (r.clicked) open_details(id);
        main_action(ui, id, m, P.tab == TAB_MARKET ? o : NULL, false);
        if (P.tab == TAB_MINE) {
            if (kit_switch(ui, "on", on(o, "enabled"))) ui_plugin_run(YC_PLUGIN_ENABLE, id, !on(o, "enabled"));
            more_menu(ui, o);
        }
    }
    cui_pop_id(ui);
}

/* ---- the page ---- */

static void add_menu(cui_ctx *ui) {
    char path[4096];
    kit_dropdown(ui, "plugin-add", .label = TR(plugins_add), .placement = CUI_PLACE_BOTTOM_END) {
        if (kit_menu_item(ui, TR(plugins_add_new), .icon = CUI_ICON_PLUS)) { P.fresh = P.focus = true; P.typed[0] = 0; }
        kit_menu_separator(ui);
        if (kit_menu_item(ui, TR(plugins_add_github), .icon = CUI_ICON_GIT_BRANCH)) { P.github = P.focus = true; P.typed[0] = 0; }
        if (!ui_remote()) {   /* (these are of this computer's disk) */
            if (kit_menu_item(ui, TR(plugins_add_folder), .icon = CUI_ICON_FOLDER) &&
                cui_app_file_dialog(NULL, &(cui_file_dialog_opts){ .kind = CUI_FILE_FOLDER, .title = TR(plugins_add_folder) }, path, sizeof path)) {
                ui_plugin_run(YC_PLUGIN_ADD, path, 1);
                P.tab = TAB_MINE;
            }
            if (kit_menu_item(ui, TR(plugins_add_zip), .icon = CUI_ICON_ARCHIVE) &&
                cui_app_file_dialog(NULL, &(cui_file_dialog_opts){ .kind = CUI_FILE_OPEN, .title = TR(plugins_add_zip), .filter_name = "zip", .filter = "zip" }, path, sizeof path)) {
                ui_plugin_run(YC_PLUGIN_ADD, path, 0);
                P.tab = TAB_MINE;
            }
        }
        kit_menu_separator(ui);
        if (kit_menu_item(ui, TR(plugins_publish), .icon = CUI_ICON_UPLOAD)) ui_open_link(ui, 0, NULL, 0, true, PUBLISH_URL);
    }
}

static void nothing(cui_ctx *ui, const ui_res *r) {
    bool any = yyjson_arr_size(P.tab == TAB_MINE ? mine() : market()) > 0;
    cui_box(ui, .width = CUI_FILL, .pad_y = 40) {
        if (any) kit_empty(ui, TR(plugins_none_match), CUI_ICON_SEARCH, NULL, NULL);
        else if (P.tab == TAB_MINE) kit_empty(ui, TR(plugins_none), CUI_ICON_PACKAGE, TR(plugins_none_desc), NULL);
        else kit_empty(ui, TR(plugins_market_empty), CUI_ICON_PACKAGE, NULL, NULL);
    }
    (void)r;
}

void ui_plugins_page(cui_ctx *ui) {
    const ui_res *here = ui_res_use(ui_rkey(RK_PLUGINS, 0), YC_PRIO_VISIBLE);
    const ui_res *shop = P.tab == TAB_MARKET ? ui_res_use(ui_rkey(RK_MARKET, 0), YC_PRIO_VISIBLE) : NULL;
    take(&P.mine, here);
    if (shop) take(&P.market, shop);
    filter();
    yyjson_val *state = P.mine.doc ? yyjson_obj_get(yyjson_doc_get_root(P.mine.doc), "market") : NULL;
    bool checking = !strcmp(str(state, "state"), "checking"), failed = !strcmp(str(state, "state"), "failed");
    int count = (int)yyjson_arr_size(mine());
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        const char *tabs[2] = { TR(plugins_market), count ? TRS(plugins_mine_n, TN("n", count)) : TR(plugins_mine) };
        if (kit_segmented(ui, "plugins-tab", tabs, 2, &P.tab)) { P.query[0] = 0; cui_request_redraw(ui); }
        cui_spacer(ui);
        if (P.updates > 1 && kit_button(ui, "update-all", TRS(plugins_update_all, TN("n", P.updates)), KIT_BUTTON_TINTED, true)) ui_plugin_run(YC_PLUGIN_UPDATE, "", 0);
        if (checking) kit_loader(ui, KIT_LOADER_ORBIT, 14);
        else if (ui_icon_button(ui, "plugins-refresh", ICON_REFRESH, UI_BUTTON, TR(common_refresh))) ui_plugin_run(YC_PLUGIN_REFRESH, "", 0);
        add_menu(ui);
    }
    cui_gap(ui, 10);
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_box(ui, .width = CUI_FILL) { kit_search_field(ui, "plugins-search", P.query, sizeof P.query, TR(plugins_search), false, NULL); }
        cui_box(ui, .width = CUI_PX(160)) {
            kit_select_field(ui, "plugins-kind", P.kind ? yc_tr(KIND[P.kind - 1].label) : TR(plugins_all)) {
                if (kit_menu_item(ui, TR(plugins_all), .checked = !P.kind)) P.kind = 0;
                for (int k = 0; k < KINDS; k++) if (kit_menu_item(ui, yc_tr(KIND[k].label), .icon = KIND[k].icon, .checked = P.kind == k + 1)) P.kind = k + 1;
            }
        }
    }
    cui_gap(ui, 10);
    const ui_res *r = P.tab == TAB_MINE ? here : shop;
    char why[600];
    if (P.tab == TAB_MARKET && failed && market())
        cui_box(ui, .width = CUI_FILL, .pad_bottom = 8) { kit_text(ui, TRS(plugins_market_stale, TS("why", yc_tr_core(str(state, "error"), why, sizeof why))), .small = true, .tone = KIT_TONE_WARNING, .fill = true); }
    if (P.tab == TAB_MARKET && !market() && r && r->state == RS_ERROR) {
        cui_column(ui, .width = CUI_FILL, .pad_y = 32, .gap = 10, .align = CUI_ALIGN_CENTER) {
            kit_empty(ui, TR(plugins_market_failed), CUI_ICON_CIRCLE_ALERT, yc_tr_core(r->error, why, sizeof why), NULL);
            if (checking) kit_loader(ui, KIT_LOADER_ORBIT, 16);
            else if (kit_button(ui, "market-retry", TR(plugins_retry), KIT_BUTTON_PRIMARY, true)) ui_plugin_run(YC_PLUGIN_REFRESH, "", 0);
        }
    } else if (!(P.tab == TAB_MINE ? mine() : market())) kit_skeleton(ui, "plugins-wait", 6, ROW, 14, KIT_AT_ONCE(r ? r->loading_since : cui_time(ui)));
    else if (!P.n) nothing(ui, r);
    else kit_section(ui, NULL) {
        /* as high as its rows, at most what the page shows under the two bars: they stay in sight while it scrolls */
        cui_scroll_info si = cui_scroll_get(ui, "settings-body");
        float h = (float)P.n * ROW, most = fmaxf(4 * ROW, si.view_h - (P.tab == TAB_MINE ? 190 : 110));
        int first = 0, last = 0;
        cui_virtual_list(ui, P.tab == TAB_MINE ? "plugins-mine" : "plugins-market", P.n, ROW, CUI_PX(fminf(h, most)), &first, &last) {
            for (int i = first; i < last && i < P.n; i++) line(ui, P.row[i]);
        }
    }
    if (P.tab == TAB_MINE) {
        cui_gap(ui, 16);
        kit_section(ui, NULL) {
            kit_setting_begin_ex(ui, "plugins-auto", TR(plugins_auto), &(kit_setting_opts){ .description = TR(plugins_auto_desc) });
            if (kit_switch(ui, "switch", ui_pref(PREF_PLUGIN_UPDATE) != 0)) ui_pref_set(PREF_PLUGIN_UPDATE, !ui_pref(PREF_PLUGIN_UPDATE));
            kit_setting_end(ui);
        }
    }
}

/* ---- what it can do, a line each (plugdef.h's rights) ---- */

static bool agreed(const char *old, const char *l, size_t n) {
    if (n > 7 && !strncmp(l, "script\t", 7)) return !strncmp(old, "script\t", 7) || strstr(old, "\nscript\t");
    for (const char *p = old; *p;) {
        size_t m = strcspn(p, "\n");
        if (m == n && !memcmp(p, l, n)) return true;
        p += m + (p[m] == '\n');
    }
    return false;
}

static void rights_lines(cui_ctx *ui, const char *rights, const char *old) {   /* old: what was agreed to before, NULL not said */
    bool runs = false;
    int k = 0;
    for (const char *p = rights; *p; k++) {
        size_t n = strcspn(p, "\n");
        const char *tab = memchr(p, '\t', n);
        char what[600], text[900] = "";
        const char *icon = CUI_ICON_LAYERS;
        yc_snprintf(what, sizeof what, "%.*s", tab ? (int)(n - (size_t)(tab + 1 - p)) : 0, tab ? tab + 1 : "");
        if (!strncmp(p, "skill\t", 6)) TRF(text, sizeof text, plugins_right_skill, TS("name", what));
        else if (!strncmp(p, "script\t", 7)) { TRF(text, sizeof text, plugins_right_script, TN("n", atoi(what))); icon = CUI_ICON_FILE_TEXT; runs = true; }
        else if (!strncmp(p, "run\t", 4)) { TRF(text, sizeof text, plugins_right_run, TS("command", what)); icon = CUI_ICON_TERMINAL; runs = true; }
        else if (!strncmp(p, "background\t", 11)) { yc_snprintf(text, sizeof text, "%s", TR(plugins_right_background)); icon = CUI_ICON_ACTIVITY; }
        else if (!strncmp(p, "uses\t", 5)) {
            bool ai = !strcmp(what, "ai"), keys = !strcmp(what, "providers");
            yc_snprintf(text, sizeof text, "%s", ai ? TR(plugins_right_ai) : keys ? TR(plugins_right_providers) : TR(plugins_right_selection));
            icon = ai ? CUI_ICON_SPARKLES : keys ? CUI_ICON_KEY_ROUND : CUI_ICON_TYPE;
        }
        else if (!strncmp(p, "net\t", 4)) { TRF(text, sizeof text, plugins_right_net, TS("host", what)); icon = CUI_ICON_GLOBE; }
        if (text[0]) {
            cui_push_id_int(ui, k);
            cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_START) {
                cui_box(ui, .pad_top = 1) { cui_icon(ui, icon, 14, ui_c(ui_pal()->text_muted)); }
                kit_text(ui, text, .fill = true, .anywhere = true);
                if (old && !agreed(old, p, n)) kit_text(ui, TR(plugins_new_right), .small = true, .medium = true, .tone = KIT_TONE_ACCENT, .nowrap = true);
            }
            cui_pop_id(ui);
        }
        p += n + (p[n] == '\n');
    }
    if (!*rights) kit_text(ui, TR(plugins_right_looks), .fill = true);
    if (runs) kit_text(ui, TR(plugins_programs_note), .caption = true, .fill = true);
}

/* ---- the dialogs ---- */

static const char *from_text(const char *from) {
    return !strcmp(from, "github") ? TR(plugins_from_github) : !strcmp(from, "file") ? TR(plugins_from_file) : !strcmp(from, "folder") ? TR(plugins_from_folder)
         : TR(plugins_from_market);
}

static void heading(cui_ctx *ui, const char *text) { kit_text(ui, text, .small = true, .medium = true, .tone = KIT_TONE_DIM); }

/* a file as a name: "themes/nord.json" -> "nord", a server its name */
static void item_name(yyjson_val *v, char *out, size_t cap) {
    const char *s = yyjson_is_obj(v) ? str(v, "name") : yyjson_get_str(v);
    const char *b = yc_basename(s ? s : ""), *dot = strrchr(b, '.');
    yc_snprintf(out, cap, "%.*s", dot && !strcmp(dot, ".json") ? (int)(dot - b) : (int)strlen(b), b);
}

static void contents(cui_ctx *ui, yyjson_val *o, yyjson_val *m) {
    const char *id = str(o, "id");
    bool live = m && on(m, "enabled");
    for (int k = 0; k < KINDS; k++) {
        yyjson_val *list = brings(o, k), *v;
        if (!yyjson_arr_size(list)) continue;
        const yc_theme_tokens *t = NULL;
        cui_push_id_int(ui, k);
        cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START) {
            cui_box(ui, .width = CUI_PX(112)) { kit_text(ui, yc_tr(KIND[k].label), .tone = KIT_TONE_MUTED); }
            cui_column(ui, .width = CUI_FILL, .gap = 4) {
                if (live && !strcmp(KIND[k].key, "themes") && ui_themes_of(id, 0)) {   /* each to use at once */
                    for (int i = 0; (t = ui_themes_of(id, i)); i++) {
                        cui_push_id_int(ui, i);
                        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER, .height = CUI_PX(24)) {
                            cui_icon(ui, t->dark ? CUI_ICON_MOON : CUI_ICON_SUN, 13, ui_c(ui_pal()->text_dim));
                            kit_text(ui, t->name[0] ? t->name : t->id, .fill = true, .nowrap = true);
                            if (!strcmp(ui_pref_theme(t->dark), t->id) && ui_pal()->dark == t->dark) kit_text(ui, TR(plugins_in_use), .small = true, .tone = KIT_TONE_ACCENT);
                            else if (kit_link(ui, "use", TR(plugins_use))) use_theme(t);
                        }
                        cui_pop_id(ui);
                    }
                } else {
                    char names[900] = "", one[200];
                    size_t i, n, at = 0;
                    yyjson_arr_foreach(list, i, n, v) {
                        const char *title = said(v, "title");
                        if (*title) yc_snprintf(one, sizeof one, "%s", yc_tr_find(title) >= 0 ? yc_tr(yc_tr_find(title)) : title);   /* (the built-in one's are message ids) */
                        else item_name(v, one, sizeof one);
                        if (!one[0] || at > sizeof names - 210) continue;
                        yc_snprintf(names + at, sizeof names - at, "%s%s", at ? " \xc2\xb7 " : "", one);
                        at += strlen(names + at);
                    }
                    kit_text(ui, names, .fill = true, .anywhere = true);
                }
            }
        }
        cui_pop_id(ui);
    }
}

/* its program: does it run, why not, what it said, started again */
static void program(cui_ctx *ui, const char *id, yyjson_val *m) {
    yyjson_val *p = yyjson_obj_get(m, "program");
    if (!p || !on(m, "enabled")) return;
    const char *state = str(p, "state");
    char why[600];
    bool failed = !strcmp(state, "failed"), running = !strcmp(state, "running");
    cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_CENTER, .height = CUI_PX(26)) {
        cui_box(ui, .width = CUI_PX(112)) { kit_text(ui, TR(plugins_program), .tone = KIT_TONE_MUTED); }
        kit_text(ui, running ? TR(plugins_program_running) : failed ? TR(plugins_program_failed) : !strcmp(state, "starting") ? TR(plugins_program_starting) : TR(plugins_program_off),
                 .tone = failed ? KIT_TONE_WARNING : KIT_TONE_TEXT, .nowrap = true);
        cui_spacer(ui);
        if (kit_link(ui, "program-log", TR(plugins_log))) yc_snprintf(P.log_id, sizeof P.log_id, "%s", id);
        if (kit_link(ui, "program-restart", TR(plugins_restart))) ui_plugin_run(YC_PLUGIN_RESTART, id, 0);
    }
    if (str(p, "error")[0]) kit_text(ui, yc_tr_core(str(p, "error"), why, sizeof why), .small = true, .tone = KIT_TONE_WARNING, .fill = true, .anywhere = true);
}

static void log_dialog(cui_ctx *ui) {
    bool open = true;
    char name[240];
    yc_snprintf(name, sizeof name, "%s", said(by_id(mine(), P.log_id), "name"));
    const ui_res *r = ui_res_use((yc_rkey){ RK_PLUGIN_LOG, 0, 0, P.log_id }, YC_PRIO_VISIBLE);
    kit_dialog(ui, name[0] ? name : P.log_id, &open, .width = 640, .description = TR(plugins_log_desc)) {
        if (r->n) cui_selectable(ui, "log-text") { kit_text(ui, r->blob, .mono = true, .small = true, .fill = true, .anywhere = true); }
        else kit_text(ui, TR(plugins_log_empty), .tone = KIT_TONE_DIM);
        kit_dialog_footer(ui) {
            if (r->n) kit_copy_button(ui, "log-copy", r->blob);
            cui_spacer(ui);
            if (kit_button(ui, "log-close", TR(settings_close), KIT_BUTTON_NEUTRAL, true)) open = false;
        }
    }
    if (!open) P.log_id[0] = 0;
}

static void details(cui_ctx *ui) {
    yyjson_val *m = by_id(mine(), P.open_id), *offer = by_id(market(), P.open_id), *o = m ? m : offer;
    if (!o) { P.open_id[0] = 0; return; }
    bool open = true, builtin = !strcmp(str(o, "from"), "builtin");
    row_paint x;
    row_of(o, &x);
    char title[240], meta[600], why[400];
    yc_snprintf(title, sizeof title, "%s", x.name);
    const char *more[4] = { str(o, "author"), builtin ? "" : str(o, "version"), str(o, "license"), offer ? str(offer, "updated") : "" };
    size_t at = 0;
    meta[0] = 0;
    for (int i = 0; i < 4; i++) if (more[i][0] && at < sizeof meta - 160) { yc_snprintf(meta + at, sizeof meta - at, "%s%.140s", at ? " \xc2\xb7 " : "", more[i]); at += strlen(meta + at); }
    kit_dialog(ui, title, &open, .width = 560, .description = x.desc[0] ? x.desc : NULL) {
        cui_column(ui, .width = CUI_FILL, .gap = 4) {
            if (meta[0]) kit_text(ui, meta, .small = true, .tone = KIT_TONE_DIM, .fill = true, .anywhere = true);
            if (m) {
                char from[1200];
                const char *where = str(m, "where");
                if (builtin) yc_snprintf(from, sizeof from, "%s", TR(plugins_builtin));
                else TRF(from, sizeof from, plugins_from_where, TS("where", *where ? where : from_text(str(m, "from"))));
                kit_text(ui, from, .small = true, .tone = KIT_TONE_DIM, .fill = true, .anywhere = true);
            }
        }
        if (m && str(m, "bad")[0]) kit_alert(ui, yc_tr_core(str(m, "bad"), why, sizeof why), NULL, KIT_TONE_WARNING);
        kit_separator(ui);
        heading(ui, TR(plugins_contents));
        contents(ui, o, m);
        if (m) program(ui, P.open_id, m);
        kit_separator(ui);
        heading(ui, TR(plugins_rights));
        if (builtin) kit_text(ui, TR(plugins_right_app), .fill = true);
        else rights_lines(ui, str(o, "rights"), NULL);
        kit_dialog_footer(ui) {
            if (m && !builtin && kit_button(ui, "details-remove", !strcmp(str(m, "from"), "folder") ? TR(common_remove) : TR(plugins_uninstall), KIT_BUTTON_DANGER, !working(P.open_id)))
                ask_remove(P.open_id);
            if (str(o, "homepage")[0] && kit_button(ui, "details-home", TR(plugins_homepage), KIT_BUTTON_GHOST, true)) ui_open_link(ui, 0, NULL, 0, true, str(o, "homepage"));
            cui_spacer(ui);
            if (builtin && ui_toolbox_on() && kit_button(ui, "details-setup", TR(plugins_setup), KIT_BUTTON_NEUTRAL, true)) { open = false; ui_settings_open(SET_PAGE_TOOLBOX); }
            main_action(ui, P.open_id, m, offer, true);
        }
    }
    if (!open) P.open_id[0] = 0;
}

static void remove_dialog(cui_ctx *ui) {
    yyjson_val *m = by_id(mine(), P.gone_id);
    if (!m) { P.gone_id[0] = 0; return; }
    bool open = true, in_place = !strcmp(str(m, "from"), "folder");
    char title[300];
    if (in_place) TRF(title, sizeof title, plugins_remove_title, TS("name", said(m, "name")));
    else TRF(title, sizeof title, plugins_uninstall_title, TS("name", said(m, "name")));
    kit_dialog(ui, title, &open, .width = 440, .description = in_place ? TR(plugins_remove_desc) : TR(plugins_uninstall_desc)) {
        if (yyjson_obj_get(m, "program")) kit_checkbox(ui, "gone-data", TR(plugins_uninstall_data), &P.gone_data);   /* (what it kept: its program's own files) */
        kit_dialog_footer(ui) {
            if (kit_button(ui, "gone-cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) open = false;
            if (kit_button(ui, "gone-ok", in_place ? TR(common_remove) : TR(plugins_uninstall), KIT_BUTTON_DANGER, true)) {
                ui_plugin_run(YC_PLUGIN_REMOVE, P.gone_id, P.gone_data);
                P.open_id[0] = 0;
                open = false;
            }
        }
    }
    if (!open) P.gone_id[0] = 0;
}

static void github_dialog(cui_ctx *ui) {
    kit_dialog(ui, TR(plugins_github_title), &P.github, .width = 480, .description = TR(plugins_github_desc)) {
        int f = kit_input(ui, "plugin-address", P.typed, sizeof P.typed, .framed = true, .autofocus = P.focus, .placeholder = "https://github.com/owner/repository");
        P.focus = false;
        kit_dialog_footer(ui) {
            if (kit_button(ui, "address-cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) P.github = false;
            if ((kit_button(ui, "address-ok", TR(plugins_github_fetch), KIT_BUTTON_PRIMARY, P.typed[0] != 0) || (f & CUI_SUBMITTED)) && P.typed[0]) {
                ui_plugin_run(YC_PLUGIN_ADD, P.typed, 0);
                P.github = false;
                P.tab = TAB_MINE;
            }
        }
    }
}

static void new_dialog(cui_ctx *ui) {
    kit_dialog(ui, TR(plugins_new_title), &P.fresh, .width = 480, .description = TR(plugins_new_desc)) {
        int f = kit_input(ui, "plugin-name", P.typed, 81, .framed = true, .autofocus = P.focus, .placeholder = TR(plugins_new_name));
        P.focus = false;
        kit_dialog_footer(ui) {
            if (kit_button(ui, "new-cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) P.fresh = false;
            if ((kit_button(ui, "new-ok", TR(plugins_new_create), KIT_BUTTON_PRIMARY, P.typed[0] != 0) || (f & CUI_SUBMITTED)) && P.typed[0]) {
                ui_plugin_run(YC_PLUGIN_NEW, P.typed, 0);
                P.fresh = false;
                P.tab = TAB_MINE;
                P.kind = 0;
                P.query[0] = 0;
            }
        }
    }
}

static void staged_answer(int i, bool yes) {
    ui_plugin_run(yes ? YC_PLUGIN_CONFIRM : YC_PLUGIN_DISCARD, P.staged[i].token, 0);
    free(P.staged[i].token);
    yyjson_doc_free(P.staged[i].doc);
    memmove(&P.staged[i], &P.staged[i + 1], sizeof P.staged[0] * (size_t)(P.nstaged - i - 1));
    P.nstaged--;
}

void ui_plugin_staged(const yc_msg *m) {
    yyjson_doc *d = m->s1 && m->s2 ? yyjson_read(m->s2, strlen(m->s2), 0) : NULL;
    if (!d) return;
    if (P.nstaged == STAGED) staged_answer(0, false);
    P.staged[P.nstaged].token = yc_strdup(m->s1);
    P.staged[P.nstaged++].doc = d;
}

static void staged_dialog(cui_ctx *ui) {
    yyjson_val *o = yyjson_doc_get_root(P.staged[0].doc);
    const char *name = said(o, "name"), *old = str(o, "old"), *where = str(o, "where");
    bool open = true, replaces = on(o, "replaces"), update = *old && !replaces;
    char title[300], from[1200];
    int answer = -1;
    if (update) TRF(title, sizeof title, plugins_confirm_update, TS("name", name), TS("version", str(o, "version")));
    else if (replaces) TRF(title, sizeof title, plugins_confirm_replace, TS("name", name));
    else TRF(title, sizeof title, plugins_confirm_install, TS("name", name));
    TRF(from, sizeof from, plugins_from_where, TS("where", *where ? where : from_text(str(o, "from"))));
    if (str(o, "author")[0]) { size_t n = strlen(from); yc_snprintf(from + n, sizeof from - n, " \xc2\xb7 %s", str(o, "author")); }
    kit_dialog(ui, title, &open, .width = 520, .description = update ? TR(plugins_confirm_update_desc) : replaces ? TR(plugins_confirm_replace_desc) : TR(plugins_confirm_desc)) {
        if (str(o, "note")[0]) { char note[400]; kit_text(ui, yc_tr_core(str(o, "note"), note, sizeof note), .fill = true); }
        kit_text(ui, from, .small = true, .tone = KIT_TONE_DIM, .fill = true, .anywhere = true);
        kit_separator(ui);
        rights_lines(ui, str(o, "rights"), update ? str(o, "old_rights") : NULL);
        kit_dialog_footer(ui) {
            if (kit_button(ui, "staged-no", TR(common_cancel), KIT_BUTTON_GHOST, true)) answer = 0;
            if (kit_button(ui, "staged-yes", update ? TR(plugins_update) : replaces ? TR(plugins_replace) : TR(plugins_install), KIT_BUTTON_PRIMARY, true)) answer = 1;
        }
    }
    if (!open || answer >= 0) staged_answer(0, open && answer == 1);
}

void ui_plugin_dialogs(cui_ctx *ui) {
    if (P.open_id[0]) {   /* (over the page or not: its data goes on coming) */
        take(&P.mine, ui_res_use(ui_rkey(RK_PLUGINS, 0), YC_PRIO_VISIBLE));
        details(ui);
    }
    if (P.gone_id[0]) remove_dialog(ui);
    if (P.log_id[0]) log_dialog(ui);
    if (P.github) github_dialog(ui);
    if (P.fresh) new_dialog(ui);
    if (P.nstaged) staged_dialog(ui);
}

/* ---- self test ---- */

void ui_plugin_test_page(int tab, const char *details_of, const char *query, int kind) {
    P.tab = tab;
    P.kind = kind;
    yc_snprintf(P.open_id, sizeof P.open_id, "%s", details_of ? details_of : "");
    yc_snprintf(P.query, sizeof P.query, "%s", query ? query : "");
}
/* one here: 1 on, 0 off, -1 not here; its version, the newer one there is, why it does not read */
int ui_plugin_test_here(const char *id, char *version, char *update, char *bad, size_t cap) {
    yyjson_val *m = by_id(mine(), id);
    yc_snprintf(version, cap, "%s", m ? str(m, "version") : "");
    yc_snprintf(update, cap, "%s", m ? str(m, "update") : "");
    yc_snprintf(bad, cap, "%s", m ? str(m, "bad") : "");
    return !m ? -1 : on(m, "enabled");
}
int ui_plugin_test_offers(void) { return (int)yyjson_arr_size(market()); }
int ui_plugin_test_rows(void) { return P.n; }
bool ui_plugin_test_busy(void) { return P.mine.doc && yyjson_arr_size(yyjson_obj_get(yyjson_doc_get_root(P.mine.doc), "busy")) > 0; }
const char *ui_plugin_test_market_state(void) { return P.mine.doc ? str(yyjson_obj_get(yyjson_doc_get_root(P.mine.doc), "market"), "state") : ""; }
bool ui_plugin_test_staged(char *id, char *rights, size_t cap) {
    if (!P.nstaged) return false;
    yyjson_val *o = yyjson_doc_get_root(P.staged[0].doc);
    yc_snprintf(id, cap, "%s", str(o, "id"));
    yc_snprintf(rights, cap, "%s", str(o, "rights"));
    return true;
}
const char *ui_plugin_test_program(const char *id) { return str(yyjson_obj_get(by_id(mine(), id), "program"), "state"); }
bool ui_plugin_test_log(const char *has) {
    const ui_res *r = P.log_id[0] ? ui_res_peek((yc_rkey){ RK_PLUGIN_LOG, 0, 0, P.log_id }) : NULL;
    return r && r->blob && strstr(r->blob, has);
}
void ui_plugin_test_show(const char *log_of, const char *remove, bool data) {   /* its log, or the question before it is removed */
    yc_snprintf(P.log_id, sizeof P.log_id, "%s", log_of ? log_of : "");
    ask_remove(remove ? remove : "");
    P.gone_data = data;
}
void ui_plugin_test_answer(bool yes) { if (P.nstaged) staged_answer(0, yes); }
int ui_plugin_test_use(const char *id, bool now) {   /* what "Use" would do for it: 0 nothing, 1 can, 2 in use */
    if (now) use_first(id);
    return use_state(by_id(mine(), id));
}
