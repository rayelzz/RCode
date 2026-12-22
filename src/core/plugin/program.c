/* A plugin's own program: started, spoken to, ended.
 *
 *   what it is    a process of its own (never code in RCode's), given its plugin's folder and a folder to keep things in, which
 *                 speaks MCP over its input and output, a JSON message a line. RCode is the client, the program the server
 *   commands      the ones its description lists are tools it has: picked in RCode, one is called ("tools/call"). An answer
 *                 with a text is shown as a notice, an error as a warning
 *   panels        "panel://<id>" resources, their text a panel (paneldef.h). Read when someone looks, again when the program
 *                 says it changed ("notifications/resources/updated"), again after a control of the panel was used
 *   what it asks  progapi.c
 *   when it runs  "background": as long as its plugin is on. Otherwise from its first use until IDLE_SECONDS after the last
 *   when it ends  by itself: started again after a moment when it is wanted, longer each time, not any more after
 *                 FAILS_MAX times in FAILS_WINDOW (its page says so and has a button). Ended by RCode: its input closed, then
 *                 END_MS to finish, then its process group killed
 *
 * On the loop. One timer for all (arm): nothing ticks while nothing is due. */
#include "core/core_internal.h"
#include "core/agent/acp.h"
#include "core/plugin/paneldef.h"
#include "core/plugin/plugins.h"
#include "core/res.h"
#include "os/env.h"
#include "os/locale.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#ifndef RCODE_VERSION_TEXT
#define RCODE_VERSION_TEXT "0.0.0-dev"
#endif
#define RUNS 24                 /* commands waiting for a program that starts; past it one is refused */
#define CALLS 64                /* asked of it and not answered; past it one is refused */
#define INIT_SECONDS 20.0       /* its first answer; past it the program is ended */
#define CALL_SECONDS 600.0      /* a command's; past it given up on (the program told, and left running) */
#define PANEL_SECONDS 20.0      /* a panel's */
#define PANEL_GAP 0.1           /* a panel read again at most this often */
#define LOG_GAP 0.5             /* its log sent to who looks at it at most this often */
#define IDLE_SECONDS 300.0
#define END_MS 2000
#define FAILS_MAX 5
#define FAILS_WINDOW 600.0

enum { OFF, STARTING, RUNNING, FAILED };
static const char *const STATES[] = { "off", "starting", "running", "failed" };
enum { C_INIT, C_TOOLS, C_RUN, C_PANEL };

typedef struct { int64_t id; int kind, panel; double due; } call;   /* panel: C_PANEL's; C_RUN's, read again after it (-1 none) */
typedef struct { char *tree, *error; size_t n; bool asked, stale; double read_at; } panel;   /* tree: as sent to the windows; asked: a read under way */
typedef struct { char tool[YC_PLUG_NAME_MAX + 1]; char *args, *target; int panel; } run;

struct yc_prog {
    char id[YC_PLUG_ID_MAX + 1];
    char *sig;                  /* its folder and its description's program: other ones are another program */
    uint64_t serial;            /* this run's (yc_prog_run) */
    int state;
    yc_rpc *rpc;                /* NULL: no process */
    bool ending, gone;          /* ended by RCode; its plugin is off or away: this goes with its process */
    bool forget;                /* what it kept goes once it has ended */
    bool background;
    bool nudged;                /* wanted now: a panel just opened, "start again" asked for */
    unsigned uses;
    call calls[CALLS];
    int ncalls;
    run runs[RUNS];
    int nruns;
    char panels[YC_PLUG_PANELS][YC_PLUG_NAME_MAX + 1], commands[YC_PLUG_COMMANDS][YC_PLUG_NAME_MAX + 1];
    panel shown[YC_PLUG_PANELS];
    int npanels, ncommands;
    char shortcuts[YC_PLUG_COMMANDS][48];   /* as the program shows them ("tools/list"), "" none */
    char *error;                /* why it is not running, or why the last time it ended */
    double used_at, retry_at;   /* retry_at: 0 not waiting to */
    double fails[FAILS_MAX];    /* when it ended by itself, the last ones */
    char *log;
    size_t nlog;
    bool log_told;              /* the log changed since it was sent */
    double log_at;
    char said[96];              /* the language and theme it was last told */
};

static yc_prog *P[YC_PLUGINS_MAX * 2];   /* (the ones ending stay a moment beside the ones that take their place) */
static int np;
static uint64_t serial;
static uv_timer_t timer;
static bool timer_made, stopping, waiting_env, telling;
static char *announced;         /* EV_PLUGIN_COMMANDS' JSON as last sent */

static void arm(void);
static void start(yc_prog *p);

static yc_prog *find(const char *id) {
    for (int i = 0; id && i < np; i++) if (!P[i]->gone && !strcmp(P[i]->id, id)) return P[i];
    return NULL;
}
static int panel_of(const yc_prog *p, const char *id) {
    for (int i = 0; id && i < p->npanels; i++) if (!strcmp(p->panels[i], id)) return i;
    return -1;
}

const char *yc_prog_id(const yc_prog *p) { return p->id; }
unsigned yc_prog_uses(const yc_prog *p) { return p->uses; }
uint64_t yc_prog_run(const yc_prog *p) { return p->serial; }
bool yc_prog_has_panel(const yc_prog *p, const char *id) { return panel_of(p, id) >= 0; }
yc_prog *yc_prog_of_run(uint64_t s) {
    for (int i = 0; i < np; i++) if (P[i]->serial == s && P[i]->rpc && !P[i]->ending) return P[i];
    return NULL;
}
void yc_prog_answer(yc_prog *p, const char *id_json, void *doc, void *result) {
    if (p->rpc) yc_rpc_respond(p->rpc, id_json, doc, result); else yyjson_mut_doc_free(doc);
}
void yc_prog_refuse(yc_prog *p, const char *id_json, int code, const char *why) { if (p->rpc) yc_rpc_respond_error(p->rpc, id_json, code, why); }

/* ---- what the windows see ---- */

static void state_set(yc_prog *p, int state) {
    if (p->state == state) return;
    p->state = state;
    yc_plugins_told();
}

static char *panel_path(const yc_prog *p, int i) { return yc_printf("%s#%s", p->id, p->panels[i]); }

static void panel_tell(yc_prog *p, int i) {
    if (p->gone) return;
    char *path = panel_path(p, i);
    telling = true;   /* (computed in there when someone looks: not a reason to ask the program again) */
    yc_res_invalidate((yc_rkey){ RK_PANEL, 0, 0, path });
    telling = false;
    free(path);
}

typedef struct { const char *path; bool there; } look;
static void looked_at(const char *path, void *u) { look *l = u; if (!strcmp(path, l->path)) l->there = true; }
static bool panel_seen(const yc_prog *p, int i) {
    char *path = panel_path(p, i);
    look l = { path, false };
    yc_res_watched(RK_PANEL, looked_at, &l);
    free(path);
    return l.there;
}

static void panel_error(yc_prog *p, int i, const char *why) {
    yc_replace(&p->shown[i].error, why);
    panel_tell(p, i);
}

/* the names the plugins add to the menus and the command list; sent when they are not what was sent last */
static char *commands_json(void) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *arr = yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d, arr);
    for (int i = 0; i < yc_plugins_n(); i++) {
        const yc_plugin *pl = yc_plugin_nth(i);
        const yc_prog *p = find(pl->def.id);
        bool reads = (pl->def.uses & YC_PLUG_USE_SELECTION) != 0;
        if (!pl->enabled || !p || (!pl->def.ncommands && !pl->def.npanels && !reads)) continue;
        yyjson_doc *def = yyjson_read(pl->def.json, strlen(pl->def.json), 0);
        yyjson_val *root = yyjson_doc_get_root(def), *has = yyjson_obj_get(root, "contributes");
        yyjson_mut_val *o = yyjson_mut_arr_add_obj(d, arr);
        yyjson_mut_obj_add_strcpy(d, o, "id", pl->def.id);
        yyjson_mut_obj_add_val(d, o, "name", yyjson_val_mut_copy(d, yyjson_obj_get(root, "name")));
        if (reads) yyjson_mut_obj_add_bool(d, o, "selected", true);
        static const char *const LISTS[] = { "commands", "panels" };
        for (int k = 0; k < 2; k++) if (yyjson_obj_get(has, LISTS[k])) yyjson_mut_obj_add_val(d, o, LISTS[k], yyjson_val_mut_copy(d, yyjson_obj_get(has, LISTS[k])));
        yyjson_mut_val *c;
        size_t n, max;
        yyjson_mut_arr_foreach(yyjson_mut_obj_get(o, "commands"), n, max, c)
            if (n < YC_PLUG_COMMANDS && p->shortcuts[n][0]) yyjson_mut_obj_add_strcpy(d, c, "shortcut", p->shortcuts[n]);
        yyjson_doc_free(def);
    }
    char *s = yyjson_mut_write(d, 0, NULL);
    yyjson_mut_doc_free(d);
    return s ? s : yc_strdup("[]");
}

static void announce(bool all) {
    char *now = commands_json();
    if (!all && !strcmp(now, announced ? announced : "[]")) { free(now); return; }
    if (!all || !announced) { free(announced); announced = yc_strdup(now); }
    yc_msg *m = yc_msg_new(EV_PLUGIN_COMMANDS);
    m->s1 = now;
    yc_emit(m);
}
void yc_plugins_commands_emit(void) { announce(true); }

/* ---- its log ---- */

static void log_add(yc_prog *p, const char *s, size_t n) {
    if (n > YC_PROG_LOG) { s += n - YC_PROG_LOG; n = YC_PROG_LOG; }
    if (!p->log && !(p->log = malloc(YC_PROG_LOG))) abort();
    if (p->nlog + n > YC_PROG_LOG) {
        size_t drop = p->nlog + n - YC_PROG_LOG;
        memmove(p->log, p->log + drop, p->nlog - drop);
        p->nlog -= drop;
    }
    memcpy(p->log + p->nlog, s, n);
    p->nlog += n;
    p->log_told = false;
}

char *yc_res_plugin_log_now(yc_rkey key, size_t *n, char **err) {
    (void)err;
    const yc_prog *p = find(key.path);
    size_t from = 0;
    while (p && from < p->nlog && p->nlog == YC_PROG_LOG && ((unsigned char)p->log[from] & 0xC0) == 0x80) from++;   /* (cut in a character) */
    *n = p ? p->nlog - from : 0;
    return yc_strndup(p && p->log ? p->log + from : "", *n);
}

/* ---- asking it ---- */

static bool call_add(yc_prog *p, int64_t id, int kind, int panel_i, double seconds) {
    if (p->ncalls == CALLS) return false;
    p->calls[p->ncalls++] = (call){ id, kind, panel_i, yc_now() + seconds };
    return true;
}

static void panel_ask(yc_prog *p, int i) {   /* read now, or as soon as it may be */
    panel *x = &p->shown[i];
    if (p->state != RUNNING) { x->stale = true; return; }
    if (x->asked || yc_now() - x->read_at < PANEL_GAP) { x->stale = true; return; }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *params = yyjson_mut_obj(d);
    char uri[YC_PLUG_NAME_MAX + 16];
    yc_snprintf(uri, sizeof uri, "panel://%s", p->panels[i]);
    yyjson_mut_obj_add_strcpy(d, params, "uri", uri);
    if (p->ncalls == CALLS) { yyjson_mut_doc_free(d); x->stale = true; return; }
    x->asked = true;
    x->stale = false;
    x->read_at = yc_now();
    call_add(p, yc_rpc_request(p->rpc, "resources/read", d, params), C_PANEL, i, PANEL_SECONDS);
}

static void run_free(run *r) { free(r->args); free(r->target); r->args = r->target = NULL; }

static void run_now(yc_prog *p, run *r) {
    if (p->ncalls == CALLS) { yc_toast(YC_T("core-plugin-program-busy"), 2); return; }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *params = yyjson_mut_obj(d), *meta = yyjson_mut_obj(d);
    yyjson_mut_obj_add_strcpy(d, params, "name", r->tool);
    yyjson_mut_obj_add_val(d, params, "arguments", r->args ? yyjson_mut_rawcpy(d, r->args) : yyjson_mut_obj(d));
    if (r->target) yyjson_mut_obj_add_val(d, meta, "rcode/target", yyjson_mut_rawcpy(d, r->target));
    if (r->panel >= 0) yyjson_mut_obj_add_strcpy(d, meta, "rcode/panel", p->panels[r->panel]);
    yyjson_mut_obj_add_val(d, params, "_meta", meta);
    call_add(p, yc_rpc_request(p->rpc, "tools/call", d, params), C_RUN, r->panel, CALL_SECONDS);
}

void yc_program_run(const yc_msg *m) {
    yc_prog *p = find(m->s1);
    if (!p || !yc_plug_name_ok(m->s2)) return;
    int from = panel_of(p, m->s4);
    bool known = from >= 0;   /* a command of its, or what a panel of its asks for */
    for (int i = 0; i < p->ncommands && !known; i++) known = !strcmp(p->commands[i], m->s2);
    if (!known) return;
    run r = { .panel = from };
    yc_snprintf(r.tool, sizeof r.tool, "%s", m->s2);
    if (m->s3 && *m->s3) {
        size_t n = strlen(m->s3);
        yyjson_doc *a = n <= YC_PROG_ARGS ? yyjson_read(m->s3, n, 0) : NULL;
        bool ok = yyjson_is_obj(yyjson_doc_get_root(a));
        yyjson_doc_free(a);
        if (!ok) { yc_toast(YC_T("core-plugin-program-args"), 2); return; }
        r.args = yc_strdup(m->s3);
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, o);
    yc_progapi_target(d, o, m);
    r.target = yyjson_mut_write(d, 0, NULL);
    yyjson_mut_doc_free(d);
    p->used_at = yc_now();
    if (p->state == RUNNING) { run_now(p, &r); run_free(&r); }
    else if (p->nruns == RUNS) { run_free(&r); yc_toast(YC_T("core-plugin-program-busy"), 2); }
    else {
        p->runs[p->nruns++] = r;
        if (!p->rpc) start(p);   /* (asked for by a person: now, whatever it did before) */
    }
    arm();
}

/* ---- its answers ---- */

/* what a program says, as a notice or a reason shows it: its lines as one, cut with "..." where it is long */
size_t yc_prog_line(char out[YC_PROG_LINE], const char *s, size_t n) {
    size_t len = yc_clean_line(out, YC_PROG_LINE - 4, s, n, YC_PROG_LINE - 4);
    if (s && n > len && len >= YC_PROG_LINE - 8) { memcpy(out + len, "\xe2\x80\xa6", 4); len += 3; }
    return len;
}

/* the text of a tool's answer; false none */
static bool answer_text(yyjson_val *result, char out[YC_PROG_LINE]) {
    yyjson_val *c;
    size_t i, n;
    out[0] = 0;
    yyjson_arr_foreach(yyjson_obj_get(result, "content"), i, n, c) {
        yyjson_val *t = yyjson_obj_get(c, "text");
        if (!yyjson_is_str(t) || !yyjson_equals_str(yyjson_obj_get(c, "type"), "text")) continue;
        yc_prog_line(out, yyjson_get_str(t), yyjson_get_len(t));
        break;
    }
    return out[0] != 0;
}

static void ran(yc_prog *p, const call *c, yyjson_val *result, yyjson_val *error) {
    char text[YC_PROG_LINE];
    if (error) {
        yyjson_val *why = yyjson_obj_get(error, "message");
        yc_prog_line(text, yyjson_is_str(why) ? yyjson_get_str(why) : "", yyjson_get_len(why));
        yc_progapi_toast(text[0] ? text : YC_T("core-plugin-program-refused"), 2);
    } else if (answer_text(result, text)) yc_progapi_toast(text, yyjson_is_true(yyjson_obj_get(result, "isError")) ? 2 : 0);
    if (c->panel >= 0 && panel_seen(p, c->panel)) panel_ask(p, c->panel);
}

static void panel_came(yc_prog *p, int i, yyjson_val *result, yyjson_val *error) {
    panel *x = &p->shown[i];
    x->asked = false;
    const char *why = error ? yyjson_get_str(yyjson_obj_get(error, "message")) : NULL;
    yyjson_val *text = yyjson_obj_get(yyjson_arr_get_first(yyjson_obj_get(result, "contents")), "text");
    size_t n = 0;
    char *tree = yyjson_is_str(text) ? yc_panel_read(yyjson_get_str(text), yyjson_get_len(text), &n) : NULL;
    if (!tree) {
        char line[YC_PROG_LINE];
        yc_prog_line(line, why ? why : "", why ? strlen(why) : 0);
        panel_error(p, i, line[0] ? line : YC_T("core-plugin-panel-bad"));
        return;
    }
    bool same = !x->error && x->tree && x->n == n && !memcmp(x->tree, tree, n);
    free(x->tree);
    x->tree = tree;
    x->n = n;
    free(x->error);
    x->error = NULL;
    if (!same) panel_tell(p, i);
}

static void tools_came(yc_prog *p, yyjson_val *result) {   /* the shortcuts it shows beside its commands */
    memset(p->shortcuts, 0, sizeof p->shortcuts);
    yyjson_val *t;
    size_t i, n;
    yyjson_arr_foreach(yyjson_obj_get(result, "tools"), i, n, t) {
        const char *name = yyjson_get_str(yyjson_obj_get(t, "name"));
        yyjson_val *key = yyjson_obj_get(yyjson_obj_get(t, "_meta"), "rcode/shortcut");
        for (int c = 0; name && yyjson_is_str(key) && c < p->ncommands; c++)
            if (!strcmp(p->commands[c], name)) yc_clean_line(p->shortcuts[c], sizeof p->shortcuts[c], yyjson_get_str(key), yyjson_get_len(key), 40);
        if (i > 4 * YC_PLUG_COMMANDS) break;
    }
    announce(false);
}

static void tools_ask(yc_prog *p) {
    if (p->ncommands && p->ncalls < CALLS) call_add(p, yc_rpc_request(p->rpc, "tools/list", yyjson_mut_doc_new(NULL), NULL), C_TOOLS, -1, PANEL_SECONDS);
}

/* what the interface shows: its language as a tag (a plugin's when one is in use, the computer's when it follows that), its look ("system": the computer's) */
static void look_of(char *lang, size_t cap, const char **theme) {
    char s[64];
    *theme = yc_setting_str("ui.theme", s, sizeof s) ? (!strcmp(s, "light") ? "light" : !strcmp(s, "dark") ? "dark" : "system") : "system";
    if (yc_setting_str("ui.languagePack", lang, cap) && lang[0]) return;
    if (yc_setting_str("ui.language", lang, cap) && lang[0] && strcmp(lang, "auto")) return;
    if (getenv("RCODE_LANG")) { yc_snprintf(lang, cap, "%s", getenv("RCODE_LANG")); return; }   /* (a test's: the window follows it too) */
    lang[0] = 0;
    yc_os_language(lang, cap);
    lang[strcspn(lang, ".@")] = 0;   /* ("zh_CN.UTF-8") */
    for (char *c = lang; *c; c++) if (*c == '_') *c = '-';
    if (!lang[0] || !strcmp(lang, "C") || !strcmp(lang, "POSIX")) yc_snprintf(lang, cap, "en-US");
}

static void ready(yc_prog *p) {
    yc_rpc_notify(p->rpc, "notifications/initialized", yyjson_mut_doc_new(NULL), NULL);
    free(p->error);
    p->error = NULL;
    state_set(p, RUNNING);
    tools_ask(p);
    for (int i = 0; i < p->nruns; i++) { run_now(p, &p->runs[i]); run_free(&p->runs[i]); }
    p->nruns = 0;
    for (int i = 0; i < p->npanels; i++) if (panel_seen(p, i)) panel_ask(p, i);
}

static void notified(yc_prog *p, const char *method, yyjson_val *params) {
    if (!strcmp(method, "notifications/resources/updated")) {
        const char *uri = yyjson_get_str(yyjson_obj_get(params, "uri"));
        int i = uri && !strncmp(uri, "panel://", 8) ? panel_of(p, uri + 8) : -1;
        if (i >= 0 && panel_seen(p, i)) panel_ask(p, i);
    } else if (!strcmp(method, "notifications/tools/list_changed")) tools_ask(p);
    else if (!strcmp(method, "notifications/message")) {
        yyjson_val *data = yyjson_obj_get(params, "data");
        const char *level = yyjson_get_str(yyjson_obj_get(params, "level"));
        size_t n = 0;
        char *text = yyjson_is_str(data) ? yc_strndup(yyjson_get_str(data), yyjson_get_len(data)) : data ? yyjson_val_write(data, 0, &n) : NULL;
        char *line = yc_printf("[%.16s] %s\n", level ? level : "info", text ? text : "");
        log_add(p, line, strlen(line));
        free(line); free(text);
    } else if (!strcmp(method, "notifications/cancelled")) {
        char *id = yyjson_val_write(yyjson_obj_get(params, "requestId"), 0, NULL);
        if (id) yc_progapi_cancel(p, id);
        free(id);
    }
}

static void on_message(yc_rpc *r, yyjson_val *msg, void *u) {
    yc_prog *p = u;
    if (p->rpc != r || p->ending) return;
    yyjson_val *id = yyjson_obj_get(msg, "id"), *params = yyjson_obj_get(msg, "params");
    const char *method = yyjson_get_str(yyjson_obj_get(msg, "method"));
    if (method && !id) notified(p, method, params);
    else if (method) {
        char *idj = yyjson_is_str(id) || yyjson_is_int(id) ? yyjson_val_write(id, 0, NULL) : NULL;
        if (idj && strlen(idj) <= 128) yc_progapi_request(p, method, params, idj);
        free(idj);
    } else if (yyjson_is_int(id)) {
        int64_t got = yyjson_get_sint(id);
        yyjson_val *error = yyjson_obj_get(msg, "error"), *result = yyjson_obj_get(msg, "result");
        for (int i = 0; i < p->ncalls; i++) {
            if (p->calls[i].id != got) continue;
            call c = p->calls[i];
            memmove(&p->calls[i], &p->calls[i + 1], sizeof c * (size_t)(--p->ncalls - i));
            if (c.kind == C_INIT) {
                if (error || !yyjson_is_obj(result)) {
                    const char *why = yyjson_get_str(yyjson_obj_get(error, "message"));
                    char *line = yc_printf("%s\n", why ? why : "initialize: no result");
                    log_add(p, line, strlen(line));
                    free(line);
                    yc_rpc_kill(r);
                } else ready(p);
            } else if (c.kind == C_TOOLS) { if (!error) tools_came(p, result); }
            else if (c.kind == C_RUN) ran(p, &c, result, error);
            else panel_came(p, c.panel, result, error);
            break;
        }
    }
    p->used_at = yc_now();
    arm();
}

/* ---- started, ended ---- */

static void prog_free(yc_prog *p) {
    for (int i = 0; i < np; i++) if (P[i] == p) { P[i] = P[--np]; break; }
    if (p->forget && !yc_plugin_find(p->id)) yc_plugin_rm_later(yc_plugin_data(p->id));
    for (int i = 0; i < p->nruns; i++) run_free(&p->runs[i]);
    for (int i = 0; i < YC_PLUG_PANELS; i++) { free(p->shown[i].tree); free(p->shown[i].error); }
    free(p->sig); free(p->error); free(p->log); free(p);
}

static bool wanted(const yc_prog *p) {
    if (p->gone || stopping) return false;
    if (p->background || p->nudged || p->nruns || p->ncalls) return true;
    for (int i = 0; i < p->npanels; i++) if (panel_seen(p, i)) return true;
    return p->rpc && yc_now() - p->used_at < IDLE_SECONDS;
}

/* it ended by itself, or never started: again in a moment, unless it did so too often */
static void failed(yc_prog *p, const char *why) {
    double now = yc_now();
    yc_replace(&p->error, why);
    memmove(p->fails + 1, p->fails, sizeof p->fails[0] * (FAILS_MAX - 1));
    p->fails[0] = now;
    int k = 1;
    while (k < FAILS_MAX && p->fails[k] > 0 && now - p->fails[k] < FAILS_WINDOW) k++;
    if (p->nruns) yc_toast(why, 2);   /* (what was asked of it does not happen) */
    for (int i = 0; i < p->nruns; i++) run_free(&p->runs[i]);
    p->nruns = 0;
    p->retry_at = k >= FAILS_MAX ? 0 : now + (k == 1 ? 1 : k == 2 ? 5 : 30);
    state_set(p, FAILED);
    yc_plugins_told();   /* (the reason, when it was failed already) */
    for (int i = 0; i < p->npanels; i++) panel_error(p, i, why);
}

static void on_exit_cb(yc_rpc *r, int64_t status, const char *tail, void *u) {
    (void)r;
    yc_prog *p = u;
    bool ours = p->ending;
    yc_progapi_gone(p->serial);
    p->rpc = NULL;
    p->ending = false;
    p->ncalls = 0;
    memset(p->shortcuts, 0, sizeof p->shortcuts);
    for (int i = 0; i < p->npanels; i++) { p->shown[i].asked = false; p->shown[i].stale = true; }
    if (p->gone || stopping) { if (p->gone) prog_free(p); return; }
    if (ours) state_set(p, OFF);   /* (another start follows when it is wanted: on_timer) */
    else {
        char last[160] = "", code[24];
        const char *end = tail ? tail + strlen(tail) : NULL, *line;   /* the last line it wrote that says something */
        while (end && end > tail && (unsigned char)end[-1] <= 32) end--;
        for (line = end; line && line > tail && line[-1] != '\n'; line--) {}
        if (line && end > line) yc_clean_line(last, sizeof last, line, (size_t)(end - line), 140);
        yc_snprintf(code, sizeof code, "%lld", (long long)status);
        char *why = yc_t("core-plugin-program-ended", code, last);
        failed(p, why);
        free(why);
    }
    announce(false);
    arm();
}

static void on_log(yc_rpc *r, const char *data, size_t n, void *u) { (void)r; log_add(u, data, n); arm(); }

char *yc_plugin_data(const char *id) {
    if (!strcmp(id, YC_PLUGIN_TOOLBOX)) return yc_printf("%s/toolbox", CORE.data_dir);   /* where it was when it was built in (moved.c) */
    char *name = yc_strdup(id), *slash = strchr(name, '/');
    if (slash) *slash = '.';
    char *dir = yc_printf("%s/plugins/data/%s", CORE.data_dir, name);
    free(name);
    return dir;
}

static void start(yc_prog *p) {
    if (p->rpc || p->gone || stopping) return;
    const yc_plugin *pl = yc_plugin_find(p->id);
    if (!pl) return;
    p->retry_at = 0;
    p->nudged = false;
    if (!yc_env_ready()) { waiting_env = true; state_set(p, STARTING); return; }
    const yc_mcp_server *s = &pl->def.program;
    char *dir = yc_plugin_dir(pl), *data = yc_plugin_data(p->id), *cmd = yc_plugin_in(s->command, dir, data), *missing = NULL;
    yc_mkdirs(data);
    char **head = yc_env_command(cmd);
    if (!head) {
        char *why = yc_t("core-plugin-program-missing", cmd, NULL);
        failed(p, why);
        free(why); free(cmd); free(dir); free(data);
        return;
    }
    char *argv[YC_MCP_ITEMS + 4], *extra[YC_MCP_ITEMS + 4];
    int n = 0, ne = 0;
    for (int k = 0; head[k] && n < 2; k++) argv[n++] = head[k];
    for (int k = 0; k < s->nargs; k++) argv[n++] = yc_plugin_in(s->args[k], dir, data);
    argv[n] = NULL;
    for (int k = 0; k < s->nenv; k++) {
        char *in = yc_plugin_in(s->env[k], dir, data), *full = yc_agent_expand(in, &missing);
        extra[ne++] = full ? full : in;
        if (full) free(in);
        free(missing);
        missing = NULL;
    }
    extra[ne++] = yc_printf("RCODE_PLUGIN_ID=%s", p->id);
    extra[ne++] = yc_printf("RCODE_PLUGIN_DIR=%s", dir);
    extra[ne++] = yc_printf("RCODE_PLUGIN_DATA=%s", data);
    extra[ne] = NULL;
    char **env = yc_env_with(extra), *err = NULL;
    static const yc_rpc_handlers H = { .on_message = on_message, .on_exit = on_exit_cb, .on_log = on_log };
    p->serial = ++serial;
    p->used_at = yc_now();
    p->ncalls = 0;
    p->rpc = yc_rpc_spawn(&CORE.loop, argv, data, env, &H, p, &err);
    if (p->rpc) {
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *params = yyjson_mut_obj(d), *caps, *ex, *me;
        char lang[64];
        const char *theme;
        look_of(lang, sizeof lang, &theme);
        yc_snprintf(p->said, sizeof p->said, "%s %s", lang, theme);
        yyjson_mut_obj_add_str(d, params, "protocolVersion", "2025-06-18");
        caps = yyjson_mut_obj_add_obj(d, params, "capabilities");
        if (p->uses & YC_PLUG_USE_AI) yyjson_mut_obj_add_obj(d, caps, "sampling");
        ex = yyjson_mut_obj_add_obj(d, yyjson_mut_obj_add_obj(d, caps, "experimental"), "rcode");
        yyjson_mut_obj_add_strcpy(d, ex, "language", lang);
        yyjson_mut_obj_add_str(d, ex, "theme", theme);
        me = yyjson_mut_obj_add_obj(d, params, "clientInfo");
        yyjson_mut_obj_add_str(d, me, "name", "rcode");
        yyjson_mut_obj_add_str(d, me, "version", RCODE_VERSION_TEXT);
        state_set(p, STARTING);
        call_add(p, yc_rpc_request_by(p->rpc, "initialize", d, params, INIT_SECONDS), C_INIT, -1, INIT_SECONDS * 2);
    } else failed(p, err ? err : YC_T("core-plugin-program-refused"));
    free(err);
    yc_env_free_list(env);
    for (int k = 0; k < ne; k++) free(extra[k]);
    for (int k = 0; k < n; k++) free(argv[k]);
    free(head); free(cmd); free(dir); free(data);
}

static void end(yc_prog *p, int ms) {
    if (!p->rpc || p->ending) return;
    p->ending = true;
    yc_rpc_end(p->rpc, ms);
}

/* ---- what is due ---- */

static void sooner(double *at, double t) { if (t > 0 && (*at == 0 || t < *at)) *at = t; }

static void on_timer(uv_timer_t *t);
static void arm(void) {
    if (stopping) return;
    double at = 0, now = yc_now();
    for (int i = 0; i < np; i++) {
        const yc_prog *p = P[i];
        if (p->gone) continue;
        if (p->retry_at) sooner(&at, p->retry_at);
        if (!p->rpc && p->state != FAILED && !waiting_env && wanted(p)) sooner(&at, now);
        if (p->rpc && !p->ending && !p->background) sooner(&at, p->used_at + IDLE_SECONDS);
        for (int k = 0; k < p->ncalls; k++) sooner(&at, p->calls[k].due);
        for (int k = 0; k < p->npanels && p->state == RUNNING; k++) if (p->shown[k].stale && !p->shown[k].asked) sooner(&at, p->shown[k].read_at + PANEL_GAP);
        if (p->nlog && !p->log_told) sooner(&at, p->log_at + LOG_GAP);
    }
    if (!timer_made) { uv_timer_init(&CORE.loop, &timer); uv_unref((uv_handle_t *)&timer); timer_made = true; }
    if (at == 0) uv_timer_stop(&timer);
    else uv_timer_start(&timer, on_timer, at > now ? (uint64_t)ceil((at - now) * 1000) + 1 : 0, 0);
}

static void on_timer(uv_timer_t *t) {
    (void)t;
    double now = yc_now();
    for (int i = 0; i < np; i++) {
        yc_prog *p = P[i];
        if (p->gone) continue;
        if (!p->rpc && (p->retry_at ? p->retry_at <= now : p->state != FAILED)) {
            p->retry_at = 0;
            if (wanted(p)) start(p);
            else state_set(p, OFF);
        }
        if (p->rpc && !p->ending && !p->background && now - p->used_at >= IDLE_SECONDS) {
            if (wanted(p)) p->used_at = now; else end(p, END_MS);
        }
        for (int k = 0; k < p->ncalls; k++) {
            if (p->calls[k].due > now) continue;
            call c = p->calls[k];
            memmove(&p->calls[k], &p->calls[k + 1], sizeof c * (size_t)(--p->ncalls - k));
            k--;
            if (p->rpc) {
                yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
                yyjson_mut_val *params = yyjson_mut_obj(d);
                yyjson_mut_obj_add_int(d, params, "requestId", c.id);
                yc_rpc_notify(p->rpc, "notifications/cancelled", d, params);
            }
            if (c.kind == C_PANEL) { p->shown[c.panel].asked = false; panel_error(p, c.panel, YC_T("core-plugin-panel-late")); }
        }
        for (int k = 0; k < p->npanels && p->state == RUNNING; k++) if (p->shown[k].stale && !p->shown[k].asked) {
            p->shown[k].stale = false;
            if (panel_seen(p, k)) panel_ask(p, k);
        }
        if (p->nlog && !p->log_told && now - p->log_at >= LOG_GAP) {
            p->log_told = true;
            p->log_at = now;
            yc_res_invalidate((yc_rkey){ RK_PLUGIN_LOG, 0, 0, p->id });
        }
    }
    arm();
}

/* ---- the plugins as they are ---- */

void yc_programs_sync(void) {
    if (stopping) return;
    for (int i = 0; i < np; i++) {
        yc_prog *p = P[i];
        if (p->gone) continue;
        const yc_plugin *pl = yc_plugin_find(p->id);
        if (pl && pl->enabled && pl->def.program.command) continue;
        p->gone = true;
        if (p->rpc) end(p, END_MS);
        else { prog_free(p); i--; }
    }
    for (int i = 0; i < yc_plugins_n(); i++) {
        const yc_plugin *pl = yc_plugin_nth(i);
        if (!pl->enabled || !pl->def.program.command) continue;
        yc_prog *p = find(pl->def.id);
        char *dir = yc_plugin_dir(pl), *rights = yc_plug_rights(&pl->def, 0), *sig = yc_printf("%s\n%s", dir, rights);
        free(dir); free(rights);
        if (!p) {
            if (np == YC_PLUGINS_MAX * 2) { free(sig); continue; }   /* (64 of them ending at once) */
            p = calloc(1, sizeof *p);
            if (!p) abort();
            yc_snprintf(p->id, sizeof p->id, "%s", pl->def.id);
            P[np++] = p;
        }
        bool same = p->sig && !strcmp(p->sig, sig);
        free(p->sig);
        p->sig = sig;
        p->background = pl->def.background;
        p->uses = pl->def.uses;
        if (!same || p->npanels != pl->def.npanels || memcmp(p->panels, pl->def.panels, sizeof p->panels))
            for (int k = 0; k < YC_PLUG_PANELS; k++) { free(p->shown[k].tree); free(p->shown[k].error); p->shown[k] = (panel){ .stale = true }; }
        memcpy(p->panels, pl->def.panels, sizeof p->panels);
        memcpy(p->commands, pl->def.commands, sizeof p->commands);
        p->npanels = pl->def.npanels;
        p->ncommands = pl->def.ncommands;
        if (!same) {   /* another version of it: the one running ended, then this one */
            memset(p->fails, 0, sizeof p->fails);
            p->retry_at = 0;
            if (p->rpc) end(p, END_MS);
            else if (p->state == FAILED) state_set(p, OFF);
        }
    }
    announce(false);
    arm();
}

void yc_programs_env(void) {
    waiting_env = false;
    for (int i = 0; i < np; i++) if (!P[i]->rpc && P[i]->state == STARTING) P[i]->state = OFF;
    arm();
}

void yc_program_restart(const char *id) {
    yc_prog *p = find(id);
    if (!p) return;
    memset(p->fails, 0, sizeof p->fails);
    p->used_at = yc_now();
    if (p->rpc) { p->nudged = true; end(p, END_MS); }
    else start(p);
    arm();
}

void yc_program_forget(const char *id) {
    for (int i = 0; i < np; i++) if (!strcmp(P[i]->id, id) && P[i]->rpc) { P[i]->forget = true; return; }
    yc_plugin_rm_later(yc_plugin_data(id));
}

void yc_programs_settings(void) {
    char lang[64], now[96];
    const char *theme;
    look_of(lang, sizeof lang, &theme);
    yc_snprintf(now, sizeof now, "%s %s", lang, theme);
    for (int i = 0; i < np; i++) {
        yc_prog *p = P[i];
        if (p->state != RUNNING || p->ending || !strcmp(p->said, now)) continue;
        yc_snprintf(p->said, sizeof p->said, "%s", now);
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *params = yyjson_mut_obj(d);
        yyjson_mut_obj_add_strcpy(d, params, "language", lang);
        yyjson_mut_obj_add_str(d, params, "theme", theme);
        yc_rpc_notify(p->rpc, "notifications/rcode/settings", d, params);
    }
}

void yc_programs_providers(void) {
    for (int i = 0; i < np; i++)
        if (P[i]->state == RUNNING && !P[i]->ending && (P[i]->uses & YC_PLUG_USE_PROVIDERS))
            yc_rpc_notify(P[i]->rpc, "notifications/rcode/providers", yyjson_mut_doc_new(NULL), NULL);
}

void yc_program_selected(const char *text) {
    if (!text || !*text || strlen(text) > (128u << 10)) return;
    for (int i = 0; i < np; i++) {
        yc_prog *p = P[i];
        if (p->state != RUNNING || p->ending || !(p->uses & YC_PLUG_USE_SELECTION)) continue;   /* (one not running is not started for it) */
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *params = yyjson_mut_obj(d);
        yyjson_mut_obj_add_strcpy(d, params, "text", text);
        yc_rpc_notify(p->rpc, "notifications/rcode/selection", d, params);
    }
}

void yc_program_state(void *doc, void *obj, const char *id) {
    const yc_prog *p = find(id);
    if (!p) return;
    yyjson_mut_val *o = yyjson_mut_obj_add_obj(doc, obj, "program");
    yyjson_mut_obj_add_str(doc, o, "state", STATES[p->state]);
    if (p->error && p->state == FAILED) yyjson_mut_obj_add_strcpy(doc, o, "error", p->error);
    if (p->state == FAILED && !p->retry_at) yyjson_mut_obj_add_bool(doc, o, "gave_up", true);
}

/* RK_PANEL: what the program last sent; looked at now, so asked again (what is held meanwhile stays shown) */
char *yc_res_panel_now(yc_rkey key, size_t *n, char **err) {
    (void)err;
    const char *hash = key.path ? strchr(key.path, '#') : NULL;
    char *id = hash ? yc_strndup(key.path, (size_t)(hash - key.path)) : NULL;
    yc_prog *p = find(id);
    int i = p ? panel_of(p, hash + 1) : -1;
    free(id);
    if (i < 0) { *n = strlen("{\"state\":\"gone\"}"); return yc_strdup("{\"state\":\"gone\"}"); }
    panel *x = &p->shown[i];
    if (!telling) {
        p->used_at = yc_now();
        if (p->state == RUNNING && !p->ending) panel_ask(p, i);
        else { x->stale = true; p->nudged |= !p->rpc && p->state != FAILED; }
        arm();   /* (started from there: this is called while the resource is computed) */
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, o);
    yyjson_mut_obj_add_str(d, o, "state", x->error ? "failed" : x->tree ? "ready" : "starting");
    if (x->error) yyjson_mut_obj_add_strcpy(d, o, "error", x->error);
    if (x->tree) yyjson_mut_obj_add_val(d, o, "panel", yyjson_mut_rawncpy(d, x->tree, x->n));
    char *s = yyjson_mut_write(d, 0, n);
    yyjson_mut_doc_free(d);
    return s ? s : yc_strdup("{}");
}

void yc_programs_stop(void) {
    stopping = true;
    if (timer_made) { uv_close((uv_handle_t *)&timer, NULL); timer_made = false; }
    for (int i = np - 1; i >= 0; i--) if (P[i]->rpc) end(P[i], END_MS / 2);
}
