/* A plugin's panel (RK_PANEL, "owner/name#panel"): what its program says it shows (core/plugin/paneldef.h has the types and
 * their fields), drawn with RCode's own controls: in a tab of the panel, or as a page of the settings ("place": "settings").
 *
 * The JSON is read once a version and kept; a long list builds only its rows in view. A control that is used runs a tool of
 * the program's (CMD_PLUGIN RUN) with its "with", its value and the texts of the panel's inputs ("fields"), and shows its new
 * value at once: until the program's next answer, HOLD_SECONDS at most. What is typed in an input is the window's; it is
 * replaced when the program sends another value than it sent before. */
#include "ui/ui_internal.h"
#include "ui/look/iconnames.h"
#include "ui/res.h"
#include "ui/tray/plugin_menu.h"
#include "base/util.h"
#include "proto/link.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#define FIELDS 48               /* inputs whose texts are kept, over all panels; past it the one longest not shown goes */
#define FIELD_LINE 4096         /* bytes of one, and of one with several lines */
#define FIELD_TEXT (64u << 10)
#define LISTS 16                /* a panel's lists measured; a further one: as high as rows with a detail are */
#define HOLD_SECONDS 3.0
#define ROW_LOW 34.0f
#define ROW_TALL 48.0f
#define CONTROL_W 220.0f        /* a choice's and a text's width at the right of a row; a model's */
#define MODEL_W 260.0f
#define PAGE_W 760.0f           /* a tab's content is no wider */

typedef struct { yyjson_val *of; int n; bool tall, icons; } list_look;
typedef struct { yyjson_doc *doc; yyjson_val *nodes; const char *state, *error, *title; bool cut; list_look list[LISTS]; int nlists; } view;

typedef struct { char panel[160], id[48]; char *text, *given; size_t cap; bool typed; double used; } field;
static field F[FIELDS];

static struct { char panel[160], key[256], value[256]; uint64_t ver; double until; } HOLD;   /* the control just used, as it will be */
static struct { bool open; char panel[160], title[200], text[1000], button[80]; char *act, *args; bool danger; } ASK;   /* a button that asks first */
static float rest_h[2];         /* what is beside the lists last frame (a tab, a settings page): the lists get the others */

static struct { char act[40]; cui_rect r; } SEEN[64];   /* self test: the controls built last frame */
static int nseen;
static bool SEEN_ON;
static char shown_path[160];

typedef struct { cui_ctx *ui; const char *path; view *v; uint64_t ver; float room, lists; bool section, item; } frame;

/* ---- reading it ---- */

static const char *str(yyjson_val *o, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(o, key));
    return s ? s : "";
}
static bool on(yyjson_val *o, const char *key) { return yyjson_is_true(yyjson_obj_get(o, key)); }
static bool is(yyjson_val *o, const char *type) { return yyjson_equals_str(yyjson_obj_get(o, "type"), type); }

static void measure(view *v, yyjson_val *nodes) {   /* its lists' rows: one height each, however long */
    yyjson_val *o, *item;
    size_t i, n, j, m;
    yyjson_arr_foreach(nodes, i, n, o) {
        yyjson_val *kids = yyjson_obj_get(o, "children");
        if (!is(o, "list")) { if (!is(o, "item")) measure(v, kids); continue; }
        if (v->nlists == LISTS) return;
        list_look *l = &v->list[v->nlists++];
        *l = (list_look){ kids, (int)yyjson_arr_size(kids), false, false };
        yyjson_arr_foreach(kids, j, m, item) { l->tall |= str(item, "detail")[0] != 0; l->icons |= str(item, "icon")[0] != 0; }
    }
}

static void *decode(const ui_res *r) {
    view *v = calloc(1, sizeof *v);
    if (!v) abort();
    v->doc = yyjson_read(r->blob, r->n, 0);
    yyjson_val *root = yyjson_doc_get_root(v->doc), *panel = yyjson_obj_get(root, "panel");
    v->state = str(root, "state");
    v->error = str(root, "error");
    v->title = str(panel, "title");
    v->nodes = yyjson_obj_get(panel, "children");
    v->cut = on(panel, "cut");
    measure(v, v->nodes);
    return v;
}
static void view_free(void *data) { view *v = data; yyjson_doc_free(v->doc); free(v); }

static yc_rkey key_of(const char *path) {
    static bool set;
    if (!set) { set = true; ui_res_kind_set(RK_PANEL, &(ui_res_kind){ .decode = decode, .free_data = view_free }); }
    return (yc_rkey){ RK_PANEL, 0, 0, (char *)path };
}

static bool split(const char *path, char plugin[128], const char **id) {
    const char *hash = path ? strchr(path, '#') : NULL;
    if (!hash || hash - path >= 128) return false;
    yc_snprintf(plugin, 128, "%.*s", (int)(hash - path), path);
    *id = hash + 1;
    return true;
}

static const plugin_item *item_of(const char *path) {
    char plugin[128];
    const char *id;
    return split(path, plugin, &id) ? plugin_panel_of(plugin, id) : NULL;
}

/* its name: what the program last said, else its description's */
void ui_panel_title(const char *path, char *out, size_t cap) {
    const ui_res *r = path ? ui_res_peek(key_of(path)) : NULL;
    const plugin_item *it = item_of(path);
    const view *v = r ? r->data : NULL;
    yc_snprintf(out, cap, "%s", v && v->title[0] ? v->title : it ? plugin_text(it->title) : path ? path : "");
}
const char *ui_panel_icon(const char *path) {
    const plugin_item *it = item_of(path);
    const char *icon = it ? ui_icon_named(it->icon) : NULL;
    return icon ? icon : CUI_ICON_PACKAGE;
}

/* ---- using it ---- */

static field *field_of(const char *panel, yyjson_val *node, double now) {
    const char *id = str(node, "id"), *given = str(node, "value");
    int at = 0;
    if (!*id) id = str(node, "do");
    for (int i = 0; i < FIELDS; i++) {
        if (F[i].text && !strcmp(F[i].panel, panel) && !strcmp(F[i].id, id)) { at = i; goto found; }
        if (!F[i].text) { if (F[at].text) at = i; }
        else if (F[at].text && F[i].used < F[at].used) at = i;
    }
    free(F[at].text); free(F[at].given);
    F[at] = (field){ .cap = yyjson_get_int(yyjson_obj_get(node, "lines")) > 1 ? FIELD_TEXT : FIELD_LINE };
    F[at].text = calloc(1, F[at].cap);
    if (!F[at].text) abort();
    yc_snprintf(F[at].panel, sizeof F[at].panel, "%s", panel);
    yc_snprintf(F[at].id, sizeof F[at].id, "%s", id);
found:
    F[at].used = now;
    if (!F[at].given || strcmp(F[at].given, given)) {
        yc_replace(&F[at].given, given);
        yc_snprintf(F[at].text, F[at].cap, "%s", given);
        F[at].typed = false;
    }
    return &F[at];
}

static char *json_of(const char *text) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_doc_set_root(d, yyjson_mut_strcpy(d, text));
    char *s = yyjson_mut_write(d, 0, NULL);
    yyjson_mut_doc_free(d);
    return s ? s : yc_strdup("\"\"");
}

static char *args_of(const char *panel, yyjson_val *node, const char *value) {   /* value: JSON, NULL none */
    const char *with = str(node, "with");
    yyjson_doc *wd = *with ? yyjson_read(with, strlen(with), 0) : NULL, *vd = value ? yyjson_read(value, strlen(value), 0) : NULL;
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = wd ? yyjson_val_mut_copy(d, yyjson_doc_get_root(wd)) : yyjson_mut_obj(d), *fields = NULL;
    yyjson_mut_doc_set_root(d, o);
    if (vd) { yyjson_mut_obj_remove_key(o, "value"); yyjson_mut_obj_add_val(d, o, "value", yyjson_val_mut_copy(d, yyjson_doc_get_root(vd))); }
    for (int i = 0; i < FIELDS; i++) {
        if (!F[i].text || strcmp(F[i].panel, panel)) continue;
        if (!fields) { yyjson_mut_obj_remove_key(o, "fields"); fields = yyjson_mut_obj_add_obj(d, o, "fields"); }
        yyjson_mut_obj_add_strcpy(d, fields, F[i].id, F[i].text);
    }
    char *s = yyjson_mut_write(d, 0, NULL);
    yyjson_mut_doc_free(d);
    yyjson_doc_free(wd); yyjson_doc_free(vd);
    return s ? s : yc_strdup("{}");
}

static void run(const char *panel, const char *act, const char *args) {
    char plugin[128];
    const char *id;
    if (!split(panel, plugin, &id)) return;
    const ui_thread *t = ui_shown_thread();
    yc_msg *m = yc_msg_new(CMD_PLUGIN);
    m->i1 = YC_PLUGIN_RUN;
    m->s1 = yc_strdup(plugin); m->s2 = yc_strdup(act); m->s3 = yc_strdup(args); m->s4 = yc_strdup(id);
    m->project = t ? t->project : 0;
    m->thread = t ? t->id : 0;
    yc_core_send(m);
}

static void hold_key(yyjson_val *node, char out[256]) { yc_snprintf(out, 256, "%s %s %s", str(node, "do"), str(node, "id"), str(node, "with")); }

/* a control used: what it does is asked of the program, and the control shows it */
static void use(frame *f, yyjson_val *node, const char *value) {
    const char *act = str(node, "do");
    if (!*act) return;
    char *args = args_of(f->path, node, value);
    const char *ask = str(node, "confirm");
    if (*ask) {
        free(ASK.act); free(ASK.args);
        ASK.act = yc_strdup(act); ASK.args = args;
        ASK.open = true;
        ASK.danger = !strcmp(str(node, "style"), "danger");
        yc_snprintf(ASK.panel, sizeof ASK.panel, "%s", f->path);
        yc_snprintf(ASK.text, sizeof ASK.text, "%s", ask);
        yc_snprintf(ASK.button, sizeof ASK.button, "%s", str(node, "title")[0] ? str(node, "title") : TR(plugins_go_on));
        ui_panel_title(f->path, ASK.title, sizeof ASK.title);
        return;
    }
    run(f->path, act, args);
    free(args);
    if (value && strlen(value) < sizeof HOLD.value) {
        yc_snprintf(HOLD.panel, sizeof HOLD.panel, "%s", f->path);
        hold_key(node, HOLD.key);
        yc_snprintf(HOLD.value, sizeof HOLD.value, "%s", value);
        HOLD.ver = f->ver;
        HOLD.until = cui_time(f->ui) + HOLD_SECONDS;
        cui_request_redraw(f->ui);
    }
}

static const char *held(frame *f, yyjson_val *node) {   /* its value until the program answers (JSON), NULL as it says */
    char key[256];
    if (!HOLD.until || HOLD.ver != f->ver || strcmp(HOLD.panel, f->path)) return NULL;
    if (cui_time(f->ui) > HOLD.until) { HOLD.until = 0; return NULL; }
    hold_key(node, key);
    return strcmp(HOLD.key, key) ? NULL : HOLD.value;
}
static bool held_bool(frame *f, yyjson_val *node, const char *field_name) {
    const char *h = held(f, node);
    return h ? !strcmp(h, "true") : on(node, field_name);
}

/* ---- its controls ---- */

static void input(frame *f, yyjson_val *node, cui_size width) {
    cui_ctx *ui = f->ui;
    field *x = field_of(f->path, node, cui_time(ui));
    int lines = (int)yyjson_get_int(yyjson_obj_get(node, "lines")), e = 0;
    const char *hint = str(node, "placeholder");
    bool off = on(node, "disabled");
    cui_box(ui, .width = width) {
        if (lines > 1) e = kit_textarea(ui, "text", x->text, x->cap, .framed = true, .placeholder = hint, .disabled = off, .height = 12 + 18 * (float)lines);
        else e = kit_input(ui, "text", x->text, x->cap, .framed = true, .placeholder = hint, .disabled = off);
    }
    if (e & CUI_CHANGED) x->typed = true;
    bool clear = on(node, "clear"), enter = (e & CUI_SUBMITTED) && lines <= 1;
    if (!(enter || ((e & CUI_BLURRED) && x->typed && !clear)) || !str(node, "do")[0] || (clear && !x->text[strspn(x->text, " \t")])) return;
    char *value = json_of(x->text);
    use(f, node, value);
    free(value);
    x->typed = false;
    if (clear) x->text[0] = 0;
}

static void choice(frame *f, yyjson_val *node, cui_size width) {
    cui_ctx *ui = f->ui;
    yyjson_val *list = yyjson_obj_get(node, "options"), *o;
    bool many = on(node, "multiple"), off = on(node, "disabled");
    char label[400] = "", now[256];
    const char *h = held(f, node), *is_now = str(node, "value");
    size_t i, n;
    if (h && !many) {
        yyjson_doc *d = yyjson_read(h, strlen(h), 0);
        yc_snprintf(now, sizeof now, "%s", yyjson_get_str(yyjson_doc_get_root(d)) ? yyjson_get_str(yyjson_doc_get_root(d)) : "");
        yyjson_doc_free(d);
        is_now = now;
    }
    yyjson_arr_foreach(list, i, n, o) {
        size_t at = strlen(label);
        bool chosen = many ? on(o, "checked") : yyjson_equals_str(yyjson_obj_get(o, "value"), is_now);
        if (chosen && at < sizeof label - 4) yc_snprintf(label + at, sizeof label - at, "%s%s", at ? ", " : "", str(o, "title"));
        if (chosen && !many) break;
    }
    if (off) { kit_text(ui, label, .tone = KIT_TONE_DIM, .nowrap = true); return; }
    cui_box(ui, .width = width) {
        kit_select_field(ui, "choice", label[0] ? label : TR(plugins_choose)) {
            yyjson_arr_foreach(list, i, n, o) {
                if (on(o, "divider")) { kit_menu_separator(ui); continue; }
                if (str(o, "label")[0]) { kit_menu_label(ui, str(o, "label")); continue; }
                bool checked = many ? on(o, "checked") : yyjson_equals_str(yyjson_obj_get(o, "value"), is_now);
                cui_push_id_int(ui, (int)i);
                if (kit_menu_item(ui, str(o, "title"), .checked = checked, .disabled = on(o, "disabled"), .icon = ui_icon_named(str(o, "icon"))) && (many || !checked)) {
                    char *value = json_of(str(o, "value"));
                    use(f, node, value);
                    free(value);
                }
                cui_pop_id(ui);
            }
        }
    }
}

static void model(frame *f, yyjson_val *node, cui_size width) {   /* RCode's own providers and models, some choices of the program's before them */
    cui_ctx *ui = f->ui;
    const char *of = str(node, "of"), *provider = str(node, "provider"), *name = str(node, "model");
    int kind = !strcmp(of, "speech") ? YC_MODEL_SPEECH : !strcmp(of, "translation") ? YC_MODEL_TRANSLATION : YC_MODEL_AGENT;
    const ui_agent *a = *provider ? model_agent(provider) : NULL;
    yyjson_val *list = yyjson_obj_get(node, "options"), *o;
    char label[300] = "", p[128] = "", m[256] = "";
    size_t i, n;
    if (*provider) yc_snprintf(label, sizeof label, "%s%s%s", a && !a->disabled ? a->name ? a->name : provider : TR(plugins_model_gone), a && *name ? " \xc2\xb7 " : "", a ? name : "");
    else yyjson_arr_foreach(list, i, n, o) if (on(o, "checked")) yc_snprintf(label, sizeof label, "%s", str(o, "title"));
    if (on(node, "disabled")) { kit_text(ui, label, .tone = KIT_TONE_DIM, .nowrap = true); return; }
    cui_box(ui, .width = width) {
        kit_select_field(ui, "model", label[0] ? label : TR(plugins_choose)) {
            yyjson_arr_foreach(list, i, n, o) {
                if (on(o, "divider")) { kit_menu_separator(ui); continue; }
                if (str(o, "label")[0]) { kit_menu_label(ui, str(o, "label")); continue; }
                bool checked = !*provider && on(o, "checked");
                cui_push_id_int(ui, (int)i);
                if (kit_menu_item(ui, str(o, "title"), .checked = checked, .disabled = on(o, "disabled")) && !checked) {
                    char *value = json_of(str(o, "value"));
                    use(f, node, value);
                    free(value);
                }
                cui_pop_id(ui);
            }
            if (yyjson_arr_size(list)) kit_menu_separator(ui);
            if (ui_model_menu(ui, kind, provider, name, p, sizeof p, m, sizeof m)) {
                yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
                yyjson_mut_val *v = yyjson_mut_obj(d);
                yyjson_mut_doc_set_root(d, v);
                yyjson_mut_obj_add_str(d, v, "provider", p);
                yyjson_mut_obj_add_str(d, v, "model", m);
                char *value = yyjson_mut_write(d, 0, NULL);
                use(f, node, value);
                free(value);
                yyjson_mut_doc_free(d);
            }
        }
    }
}

static void button(frame *f, yyjson_val *node) {
    const char *title = str(node, "title"), *style = str(node, "style"), *icon = ui_icon_named(str(node, "icon"));
    bool enabled = !on(node, "disabled") && str(node, "do")[0], hit;
    if (icon && (f->item || !*title)) hit = kit_icon_button_on(f->ui, icon, title, enabled);
    else if (!strcmp(style, "link")) hit = enabled && kit_link(f->ui, "button", title);
    else hit = kit_button(f->ui, "button", title, !strcmp(style, "primary") ? KIT_BUTTON_PRIMARY : !strcmp(style, "danger") ? KIT_BUTTON_DANGER : KIT_BUTTON_NEUTRAL, enabled);
    if (hit) use(f, node, NULL);
}

static void paint_progress(cui_ctx *ui, cui_rect r, void *user) {
    float at = *(const float *)user;
    cui_rect track = { r.x, r.y + r.h / 2 - 3, r.w, 6 };
    cui_draw_rect(ui, track, CUI_CORNERS(3), ui_c(ui_pal()->border));
    if (at > 0) cui_draw_rect(ui, (cui_rect){ track.x, track.y, fmaxf(6, r.w * at), 6 }, CUI_CORNERS(3), ui_c(ui_pal()->accent));
}

static int tone_of(const char *t) {
    static const struct { const char *name; int tone; } TONES[] = { { "muted", KIT_TONE_MUTED }, { "accent", KIT_TONE_ACCENT }, { "success", KIT_TONE_ADDED },
                                                                    { "warning", KIT_TONE_WARNING }, { "danger", KIT_TONE_ERROR } };
    for (size_t i = 0; i < sizeof TONES / sizeof TONES[0]; i++) if (!strcmp(t, TONES[i].name)) return TONES[i].tone;
    return KIT_TONE_TEXT;
}

/* one that stands in a row or a line; fill: as wide as it is given. False: not one of those */
static bool control(frame *f, yyjson_val *node, bool fill) {
    cui_ctx *ui = f->ui;
    cui_size wide = fill ? CUI_FILL : CUI_PX(CONTROL_W);
    if (is(node, "input")) input(f, node, wide);
    else if (is(node, "select")) choice(f, node, wide);
    else if (is(node, "model")) model(f, node, fill ? CUI_FILL : CUI_PX(MODEL_W));
    else if (is(node, "button")) button(f, node);
    else if (is(node, "switch")) {
        bool now = held_bool(f, node, "value");
        if (kit_switch(ui, "switch", now) && !on(node, "disabled")) use(f, node, now ? "false" : "true");
    } else if (is(node, "shortcut")) {
        char id[240], value[96] = "";
        yc_snprintf(id, sizeof id, "%s %s %s", f->path, str(node, "do"), str(node, "with"));
        if (ui_shortcut_control(ui, id, str(node, "value"), !on(node, "disabled") && str(node, "do")[0], value, sizeof value)) {
            char *json = json_of(value);
            use(f, node, json);
            free(json);
        }
    } else if (is(node, "progress")) {
        float at = cui_animate_ease(ui, cui_make_id(ui, "at"), (float)yyjson_get_num(yyjson_obj_get(node, "value")), 0.22f);
        ui_painted(ui, "at", fill ? CUI_FILL : CUI_PX(140), CUI_PX(16), paint_progress, &at, sizeof at);
    } else if (is(node, "text")) {
        const char *style = str(node, "style");
        kit_text(ui, str(node, "text"), .tone = tone_of(str(node, "tone")), .mono = !strcmp(style, "mono"), .medium = !strcmp(style, "title"),
                 .fill = fill, .anywhere = true, .nowrap = !fill);
    } else return false;
    return true;
}

static void seen(frame *f, yyjson_val *node) {
    if (!SEEN_ON || nseen == (int)(sizeof SEEN / sizeof SEEN[0]) || !str(node, "do")[0]) return;
    yc_snprintf(SEEN[nseen].act, sizeof SEEN[nseen].act, "%s", str(node, "do"));
    SEEN[nseen++].r = cui_last_rect(f->ui);
}

static void controls(frame *f, yyjson_val *list, bool fill) {
    yyjson_val *o;
    size_t i, n;
    yyjson_arr_foreach(list, i, n, o) {
        cui_push_id_int(f->ui, (int)i);
        if (control(f, o, fill && (is(o, "input") || is(o, "text") || is(o, "progress")))) seen(f, o);
        cui_pop_id(f->ui);
    }
}

/* ---- its lists ---- */

typedef struct { char title[400], detail[400]; const char *icon; int box; bool hovered, icons; } item_paint;   /* box: -1 none, 0, 1 checked */

static void paint_item(cui_ctx *ui, cui_rect r, void *user) {
    const item_paint *x = user;
    const yc_palette *p = ui_pal();
    char fit[420];
    kit_row_band(ui, r, false, false, x->hovered);
    float at = r.x + 14, right = r.x + r.w - 6;
    if (x->box >= 0) {
        cui_draw_icon(ui, x->box ? CUI_ICON_CIRCLE_CHECK : CUI_ICON_CIRCLE, (cui_rect){ at, r.y, 16, r.h }, 16, ui_c(x->box ? p->accent : p->text_dim));
        at += 26;
    }
    if (x->icon) cui_draw_icon(ui, x->icon, (cui_rect){ at, r.y, 16, r.h }, 15, ui_c(p->text_muted));
    if (x->icons) at += 26;
    if (right <= at) return;
    cui_rect top = x->detail[0] ? (cui_rect){ at, r.y + 6, right - at, 19 } : (cui_rect){ at, r.y, right - at, r.h };
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT, x->title, right - at, false, fit, sizeof fit);
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ at, ui_text_top(ui, CUI_FONT_BODY, UI_FONT, top.y, top.h) }, ui_c(x->box > 0 ? p->text_dim : p->text), fit, -1);
    if (!x->detail[0]) return;
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, x->detail, right - at, false, fit, sizeof fit);
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ at, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y + 25, 17) }, ui_c(p->text_muted), fit, -1);
}

static void list_row(frame *f, yyjson_val *node, const list_look *l, float h) {
    cui_ctx *ui = f->ui;
    item_paint x;
    memset(&x, 0, sizeof x);
    yc_snprintf(x.title, sizeof x.title, "%s", str(node, "title"));
    yc_snprintf(x.detail, sizeof x.detail, "%s", str(node, "detail"));
    for (char *c = x.title; *c; c++) if (*c == '\n') *c = ' ';
    x.icon = ui_icon_named(str(node, "icon"));
    x.icons = l->icons;
    bool box = yyjson_obj_get(node, "checked") != NULL, now = box && held_bool(f, node, "checked"), acts = str(node, "do")[0] != 0;
    x.box = box ? now : -1;
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(h), .gap = 8, .align = CUI_ALIGN_CENTER, .pad_right = 12) {
        x.hovered = acts && ui_hovering(ui, "item");
        cui_canvas_result r = ui_painted(ui, "item", CUI_FILL, CUI_PX(h), paint_item, &x, sizeof x);
        if (acts && r.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
        if (acts && r.clicked) use(f, node, box ? now ? "false" : "true" : NULL);
        seen(f, node);
        f->item = true;
        controls(f, yyjson_obj_get(node, "children"), false);
        f->item = false;
    }
}

static void list(frame *f, yyjson_val *node) {
    cui_ctx *ui = f->ui;
    yyjson_val *kids = yyjson_obj_get(node, "children"), *o;
    list_look look = { kids, (int)yyjson_arr_size(kids), true, true };
    for (int i = 0; i < f->v->nlists; i++) if (f->v->list[i].of == kids) look = f->v->list[i];
    if (!look.n) return;
    float row = look.tall ? ROW_TALL : ROW_LOW, h = fminf((float)look.n * row, fmaxf(6 * row, f->room));
    f->lists += h;
    int first = 0, last = 0, i = 0;
    cui_virtual_list(ui, "rows", look.n, row, CUI_PX(h), &first, &last) {
        yyjson_arr_iter it = yyjson_arr_iter_with(kids);
        while ((o = yyjson_arr_iter_next(&it)) && i < last) {
            if (i++ < first) continue;
            cui_push_id_int(ui, i);
            list_row(f, o, &look, row);
            cui_pop_id(ui);
        }
    }
}

/* ---- the panel ---- */

static void rows(frame *f, yyjson_val *node) {   /* a "row": what it is at the left, its controls at the right (several lines: under it) */
    cui_ctx *ui = f->ui;
    yyjson_val *kids = yyjson_obj_get(node, "children"), *o;
    bool stacked = false;
    const char *why = "";
    char id[240];
    size_t i, n;
    yyjson_arr_foreach(kids, i, n, o) {
        stacked |= is(o, "input") && yyjson_get_int(yyjson_obj_get(o, "lines")) > 1;
        if (!is(o, "shortcut")) continue;
        yc_snprintf(id, sizeof id, "%s %s %s", f->path, str(o, "do"), str(o, "with"));
        why = ui_shortcut_why(id);
    }
    kit_setting_begin_ex(ui, "row", str(node, "title"), &(kit_setting_opts){ .description = str(node, "description"), .stacked = stacked });
    controls(f, kids, stacked);
    kit_setting_end(ui);
    if (*why) cui_row(ui, .width = CUI_FILL, .pad_x = KIT_SETTING_INSET, .pad_bottom = 8) { kit_text(ui, why, .tone = KIT_TONE_WARNING, .small = true, .fill = true); }
}

static void nodes(frame *f, yyjson_val *arr);

static void one(frame *f, yyjson_val *node) {
    cui_ctx *ui = f->ui;
    if (is(node, "section")) {
        const char *title = str(node, "title");
        yyjson_val *kids = yyjson_obj_get(node, "children");
        bool outer = f->section;
        if (outer) { nodes(f, kids); return; }   /* (one in another: its rows are the outer one's) */
        f->section = true;
        kit_section(ui, *title ? title : NULL) { nodes(f, kids); }
        f->section = false;
    } else if (is(node, "row")) rows(f, node);
    else if (is(node, "note")) {
        if (f->section) kit_section_note(ui, str(node, "text"));
        else kit_text(ui, str(node, "text"), .caption = true, .fill = true, .tone = KIT_TONE_DIM);
    } else if (is(node, "list")) list(f, node);
    else if (is(node, "divider")) kit_separator(ui);
    else if (is(node, "empty")) {
        const char *icon = ui_icon_named(str(node, "icon")), *text = str(node, "text");
        cui_box(ui, .width = CUI_FILL, .pad_y = 32) { kit_empty(ui, str(node, "title"), icon ? icon : CUI_ICON_INBOX, *text ? text : NULL, NULL); }
    } else cui_box(ui, .width = CUI_FILL, .pad_x = f->section ? KIT_SETTING_INSET : 0, .pad_y = f->section ? 8 : 0) {
        if (is(node, "line")) cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER, .wrap = true) { controls(f, yyjson_obj_get(node, "children"), true); }
        else if (is(node, "markdown")) {
            cui_selectable(ui, "sel") {
                cui_markdown_result m = cui_markdown(ui, "md", str(node, "text"), .size = UI_MESSAGE_FONT, .code_size = UI_CODE_FONT, .color = ui_c(ui_pal()->text), .code_block = ui_markdown_code);
                if (m.link) ui_open_link(ui, 0, NULL, 0, true, m.link);
            }
        } else control(f, node, !is(node, "button"));
    }
}

static bool in_box(yyjson_val *o) { return is(o, "row") || is(o, "list"); }

static void nodes(frame *f, yyjson_val *arr) {
    yyjson_val *o;
    size_t i, n;
    bool boxed = false;   /* rows and lists on their own, one after the other: a box round them */
    yyjson_arr_foreach(arr, i, n, o) {
        if (!f->section && in_box(o)) { kit_section_begin(f->ui, NULL); f->section = boxed = true; }
        cui_push_id_int(f->ui, (int)i);
        one(f, o);
        cui_pop_id(f->ui);
        if (boxed && !(i + 1 < n && in_box(unsafe_yyjson_get_next(o)))) { kit_section_end(f->ui); f->section = boxed = false; }
    }
}

/* nothing of it to show, and what can be done about that; true: the button was clicked */
static bool nothing(cui_ctx *ui, const char *title, const char *icon, const char *why, const char *button_title) {
    bool hit = false;
    cui_column(ui, .width = CUI_FILL, .pad_y = 48, .align = CUI_ALIGN_CENTER) {
        kit_empty(ui, title, icon, why, NULL);
        hit = kit_button(ui, "panel-way-out", button_title, KIT_BUTTON_NEUTRAL, true);
    }
    return hit;
}

static void body(cui_ctx *ui, const char *path, int place, float room) {
    const ui_res *r = ui_res_use(key_of(path), YC_PRIO_VISIBLE);
    view *v = r->data;
    char plugin[128], why[600];
    const char *id;
    bool known = split(path, plugin, &id) && plugin_panel_of(plugin, id);
    if (!v || (!strcmp(v->state, "starting") && !v->nodes)) {
        kit_skeleton(ui, "panel-wait", 6, 34, 14, KIT_AT_ONCE(r->loading_since));
        return;
    }
    if (!known || !strcmp(v->state, "gone")) {
        if (nothing(ui, TR(plugins_panel_gone), CUI_ICON_PACKAGE, TR(plugins_panel_gone_desc), TR(settings_page_plugins))) ui_settings_open(SET_PAGE_PLUGINS);
        return;
    }
    if (!v->nodes) {
        if (nothing(ui, TR(plugins_panel_failed), CUI_ICON_CIRCLE_ALERT, yc_tr_core(v->error, why, sizeof why), TR(plugins_restart))) ui_plugin_run(YC_PLUGIN_RESTART, plugin, 0);
        return;
    }
    if (v->error[0]) {   /* what it showed last stays under it */
        kit_alert(ui, yc_tr_core(v->error, why, sizeof why), NULL, KIT_TONE_WARNING);
        if (kit_button(ui, "panel-restart", TR(plugins_restart), KIT_BUTTON_NEUTRAL, true)) ui_plugin_run(YC_PLUGIN_RESTART, plugin, 0);
    }
    nseen = 0;
    if (SEEN_ON) yc_snprintf(shown_path, sizeof shown_path, "%s", path);
    frame f = { ui, path, v, r->ver, fmaxf(0, room - rest_h[place]), 0, false, false };
    cui_push_id(ui, path);
    nodes(&f, v->nodes);
    if (!yyjson_arr_size(v->nodes)) kit_empty(ui, TR(plugins_panel_empty), CUI_ICON_INBOX, NULL, NULL);
    if (v->cut) kit_text(ui, TR(plugins_panel_cut), .caption = true, .fill = true, .tone = KIT_TONE_DIM);
    cui_pop_id(ui);
    cui_scroll_info si = cui_scroll_get(ui, place ? "settings-body" : "panel-body");
    static float lists_h[2];
    if (si.content_h > 0) rest_h[place] = fmaxf(0, si.content_h - lists_h[place]);   /* (last frame's, both) */
    lists_h[place] = f.lists;
}

void ui_panel_page(cui_ctx *ui, const char *path) {
    cui_column(ui, .width = CUI_FILL, .gap = 14) { body(ui, path, 1, cui_scroll_get(ui, "settings-body").view_h); }
}

void ui_panel_tab(cui_ctx *ui) {
    const ui_tab *t = ui_tab_active();
    if (!t || !t->path) return;
    char path[160];
    yc_snprintf(path, sizeof path, "%s", t->path);   /* (a click in it may close the tab) */
    cui_scroll(ui, .id = "panel-body", .width = CUI_FILL, .height = CUI_FILL) {
        cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) {
            cui_column(ui, .width = CUI_FILL, .max_width = PAGE_W, .pad = 20, .gap = 14) { body(ui, path, 0, cui_scroll_get(ui, "panel-body").view_h); }
        }
    }
}

void ui_panel_dialogs(cui_ctx *ui) {
    if (!ASK.open) return;
    kit_dialog(ui, ASK.title, &ASK.open, .width = 420, .description = ASK.text) {
        kit_dialog_footer(ui) {
            if (kit_button(ui, "panel-no", TR(common_cancel), KIT_BUTTON_GHOST, true)) ASK.open = false;
            if (kit_button(ui, "panel-yes", ASK.button, ASK.danger ? KIT_BUTTON_DANGER : KIT_BUTTON_PRIMARY, true)) {
                run(ASK.panel, ASK.act, ASK.args);
                ASK.open = false;
            }
        }
    }
}

/* shown where its place says; one for a tab with no project open: in the settings too */
void ui_panel_open(const char *plugin, const char *id) {
    const plugin_item *it = plugin_panel_of(plugin, id);
    if (!it) return;
    char path[160];
    yc_snprintf(path, sizeof path, "%s#%s", it->plugin, it->id);
    if ((it->where & PLUGIN_IN_SETTINGS) || !ui_session_root()) ui_settings_open_panel(path);
    else { ui_settings_close(); ui_tab_open_panel(ui_session_root(), path); }
}

/* ---- self test ---- */

bool ui_panel_test_has(const char *text) {
    SEEN_ON = true;
    const ui_res *r = shown_path[0] ? ui_res_peek(key_of(shown_path)) : NULL;
    return r && r->blob && strstr(r->blob, text);
}
cui_rect ui_panel_test_rect(const char *act, int nth) {
    for (int i = 0; i < nseen; i++) if (!strcmp(SEEN[i].act, act) && nth-- == 0) return SEEN[i].r;
    return (cui_rect){ 0 };
}
void ui_panel_test_answer(void) { if (ASK.open) { run(ASK.panel, ASK.act, ASK.args); ASK.open = false; } }
