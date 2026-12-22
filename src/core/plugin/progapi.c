/* What a plugin's program may ask RCode for, as requests over the connection program.c holds:
 *
 *   ping                      {}
 *   sampling/createMessage    MCP's own: a model asked once ("uses": ["ai"]), "_meta": {"rcode/model": {"provider", "model"}} one
 *                             of the person's, else the one their translations use. The keys stay here
 *   rcode/providers           the providers set up here with their addresses and keys ("uses": ["providers"])
 *   rcode/draft               {"text", "files": [whole paths], "target"}: into a conversation's composer, never sent. "target" as a
 *                             command was given it: there; else the person says where. Kept until a window took it (PENDING)
 *   rcode/open                {"panel"}: that panel of its shown
 *   rcode/toast               {"text", "tone": "info", "success", "danger"}
 *
 * On the loop. */
#include "core/core_internal.h"
#include "core/plugin/plugins.h"
#include "core/remote/access.h"
#include "core/sched.h"
#include "proto/route.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#define JOBS 24                          /* models asked at once for all the programs, for one; past either refused */
#define JOBS_ONE 18
#define PENDING 8                        /* waiting for a window to take them; past it refused */
#define FILES 16
#define DRAFT_MAX (256u << 10)
#define PROMPT_MAX (128u << 10)
#define SYSTEM_MAX (64u << 10)
#define TOASTS 6                         /* in TOASTS_IN seconds; more: left out */
#define TOASTS_IN 10.0
#define AGAIN_IN 3.0                     /* the same one again: left out */

enum { E_ASKED = -32602, E_METHOD = -32601, E_FAILED = -32000 };

/* ---- the windows ---- */

static struct { uint64_t epoch; bool there, guest; } W[YC_CLIENTS + 1];
static uint64_t epochs, asks;
static uint32_t primary;                 /* where what has no window of its own goes, 0 none */
static struct { yc_msg *msg; uint32_t with; } pending[PENDING];

static void deliver(int i, uint32_t id) {
    if (!id || !W[id].there) return;
    pending[i].with = id;
    yc_msg *m = yc_msg_clone(pending[i].msg);
    m->to = yc_client_bit(id);
    yc_emit(m);
}

static uint32_t first(void) {
    for (uint32_t i = 1; i <= YC_CLIENTS; i++) if (W[i].there && !W[i].guest) return i;
    return 0;
}

void yc_progapi_window(uint32_t id, int how) {
    if (!id || id > YC_CLIENTS || (yc_clients_inproc() && id == 1)) return;
    if (how != YC_WINDOW_GONE) {
        W[id].epoch = ++epochs;
        W[id].there = true;
        W[id].guest = how == YC_WINDOW_GUEST;
        if (!primary) primary = first();
    } else {
        W[id].there = false;
        if (primary == id) primary = first();
        for (int i = 0; i < PENDING; i++) if (pending[i].msg && pending[i].with == id) { pending[i].with = 0; pending[i].msg->project = pending[i].msg->thread = 0; }
    }
    for (int i = 0; i < PENDING; i++) if (pending[i].msg && !pending[i].with) deliver(i, primary);
}

void yc_progapi_received(uint32_t client, uint64_t ver) {
    for (int i = 0; i < PENDING; i++)
        if (pending[i].msg && pending[i].with == client && pending[i].msg->ver == ver) { yc_msg_free(pending[i].msg); pending[i].msg = NULL; pending[i].with = 0; }
}

/* m to a window: the one its target names while it is the same one, else the first; none open: one is asked for */
static bool ask(yc_prog *p, const char *op, const char *text, char *files, yyjson_val *target) {
    int at = 0;
    while (at < PENDING && pending[at].msg) at++;
    if (at == PENDING) { free(files); return false; }
    yc_msg *m = yc_msg_new(EV_PLUGIN_ASK);
    m->s1 = yc_strdup(op);
    m->s2 = yc_strdup(text);
    m->s3 = files;
    m->s4 = yc_strdup(yc_prog_id(p));
    m->ver = ++asks;
    uint32_t to = primary;
    const char *window = yyjson_get_str(yyjson_obj_get(target, "window"));
    unsigned id = 0;
    unsigned long long epoch = 0;
    if (window && sscanf(window, "%u.%llu", &id, &epoch) == 2 && id >= 1 && id <= YC_CLIENTS && W[id].there && W[id].epoch == epoch &&
        !(W[id].guest && !strcmp(op, "open"))) {   /* (that one shows another computer's: this one's panels are not in it) */
        to = id;
        m->project = yyjson_get_sint(yyjson_obj_get(target, "project"));
        m->thread = yyjson_get_sint(yyjson_obj_get(target, "thread"));
    }
    pending[at].msg = m;
    pending[at].with = 0;
    if (to) deliver(at, to);
    else if (yc_clients_inproc()) {
        yc_msg *wake = yc_msg_new(EV_PLUGIN_ASK);
        wake->s1 = yc_strdup("wake");
        wake->to = yc_client_bit(1);
        yc_emit(wake);
    }
    return true;
}

void yc_progapi_target(void *doc, void *obj, const yc_msg *m) {
    char window[48];
    if (!m->from || m->from > YC_CLIENTS || !W[m->from].there) return;
    yc_snprintf(window, sizeof window, "%u.%llu", (unsigned)m->from, (unsigned long long)W[m->from].epoch);
    yyjson_mut_obj_add_strcpy(doc, obj, "window", window);
    if (!m->project) return;
    yyjson_mut_obj_add_sint(doc, obj, "project", m->project);
    yyjson_mut_obj_add_sint(doc, obj, "thread", m->thread);
    const yc_project *pr = yc_remote_active(m->from) ? NULL : yc_project_get(m->project);
    if (pr && pr->path) yyjson_mut_obj_add_strcpy(doc, obj, "folder", pr->path);
}

/* ---- the models ---- */

typedef struct { uint64_t run, text, api; char *id, *model; } job;   /* text: a CLI's (textjob), api: a provider's; both 0 free */
static job J[JOBS];
static uint64_t calls = 1ull << 40;      /* (its own numbers: the tasks are named by them) */

static void job_done(job *j, const char *text, bool cut) {
    yc_prog *p = yc_prog_of_run(j->run);
    if (p && text) {
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *o = yyjson_mut_obj(d), *c;
        yyjson_mut_obj_add_str(d, o, "role", "assistant");
        c = yyjson_mut_obj_add_obj(d, o, "content");
        yyjson_mut_obj_add_str(d, c, "type", "text");
        yyjson_mut_obj_add_strcpy(d, c, "text", text);
        yyjson_mut_obj_add_strcpy(d, o, "model", j->model ? j->model : "");
        yyjson_mut_obj_add_str(d, o, "stopReason", cut ? "maxTokens" : "endTurn");
        yc_prog_answer(p, j->id, d, o);
    } else if (p) yc_prog_refuse(p, j->id, E_FAILED, "the model did not answer: check the provider, its key and the model");
    free(j->id); free(j->model);
    *j = (job){ 0 };
}

static void on_text(void *u, int what, const char *text, size_t n, bool cut) {
    if (what == YC_TEXTJOB_DELTA) return;
    char *s = what == YC_TEXTJOB_DONE && text ? yc_strndup(text, n) : NULL;
    job_done(u, s, cut);
    free(s);
}

static void on_reply(uint64_t call, int64_t id, const char *reply) {
    (void)id;
    for (int i = 0; i < JOBS; i++) if (J[i].api == call) { job_done(&J[i], reply, false); break; }
}

static void job_stop(job *j) {
    if (j->api) {
        char key[64];
        yc_snprintf(key, sizeof key, "tool-api-%llu", (unsigned long long)j->api);
        j->api = 0;
        yc_sched_cancel_key(key);
    }
    if (j->text) yc_textjob_cancel(j->text);
    free(j->id); free(j->model);
    *j = (job){ 0 };
}

void yc_progapi_gone(uint64_t run) { for (int i = 0; i < JOBS; i++) if (J[i].id && J[i].run == run) job_stop(&J[i]); }
void yc_progapi_cancel(yc_prog *p, const char *id) {
    for (int i = 0; i < JOBS; i++) if (J[i].id && J[i].run == yc_prog_run(p) && !strcmp(J[i].id, id)) job_stop(&J[i]);
}

/* the messages as one text: a single one as it is, several with who said each */
static char *prompt_of(yyjson_val *messages) {
    yc_buf b = { 0 };
    yyjson_val *m;
    size_t i, n, many = yyjson_arr_size(messages);
    yyjson_arr_foreach(messages, i, n, m) {
        yyjson_val *c = yyjson_obj_get(m, "content");
        if (yyjson_is_arr(c)) c = yyjson_arr_get_first(c);
        const char *text = yyjson_get_str(yyjson_obj_get(c, "text"));
        if (!text) continue;
        if (many > 1) yc_buf_puts(&b, yyjson_equals_str(yyjson_obj_get(m, "role"), "assistant") ? "Assistant:\n" : "User:\n");
        yc_buf_puts(&b, text);
        if (many > 1) yc_buf_puts(&b, "\n\n");
        if (b.len > PROMPT_MAX) break;
    }
    char *s = b.len && b.len <= PROMPT_MAX ? yc_buf_take(&b) : NULL;
    yc_buf_free(&b);
    return s;
}

static void sample(yc_prog *p, yyjson_val *params, const char *id) {
    if (!(yc_prog_uses(p) & YC_PLUG_USE_AI)) { yc_prog_refuse(p, id, E_METHOD, "the plugin does not say that it uses \"ai\""); return; }
    job *j = NULL;
    int mine = 0;
    for (int i = 0; i < JOBS; i++) { if (!J[i].id) j = j ? j : &J[i]; else mine += J[i].run == yc_prog_run(p); }
    if (!j || mine >= JOBS_ONE) { yc_prog_refuse(p, id, E_FAILED, "too many requests at once"); return; }
    yyjson_val *sys = yyjson_obj_get(params, "systemPrompt"), *want = yyjson_obj_get(yyjson_obj_get(params, "_meta"), "rcode/model");
    const char *system = yyjson_get_str(sys) ? yyjson_get_str(sys) : "Answer the user's message.", *who = yyjson_get_str(yyjson_obj_get(want, "provider"));
    char *prompt = prompt_of(yyjson_obj_get(params, "messages")), *a = NULL, *m = NULL, *e = NULL;
    if (!prompt || strlen(system) > SYSTEM_MAX) { free(prompt); yc_prog_refuse(p, id, E_ASKED, "messages: a text is needed, 128 KB at most"); return; }
    if (who && *who) {
        const char *model = yyjson_get_str(yyjson_obj_get(want, "model"));
        const yc_agent *of = yc_agent_find(who);
        if (of && !(of->url && *of->url) && (of = yc_textjob_agent(who)) && strcmp(of->id, who)) of = NULL;
        if (of && !of->disabled) {
            a = yc_strdup(who);
            m = model && *model ? yc_strdup(model) : of->url && *of->url ? yc_agent_default_model(of) : yc_textjob_default_model(of);
            e = of->url && *of->url ? NULL : yc_textjob_default_effort(of, m);
        }
    } else yc_translate_pick(&a, &m, &e);
    const yc_agent *of = a ? yc_agent_find(a) : NULL;
    j->run = yc_prog_run(p);
    j->id = yc_strdup(id);
    j->model = m ? yc_strdup(m) : NULL;
    bool ok = false;
    if (of && of->url && *of->url) {
        if (!yc_provider_has_model(of, m)) { free(m); m = yc_agent_default_model(of); yc_replace(&j->model, m); }
        j->api = ++calls;
        ok = yc_provider_ask(of, m, system, prompt, 0, j->api, on_reply);
    } else if (of) ok = (j->text = yc_textjob_start(&(yc_textjob_req){ .agent = a, .model = m, .effort = e, .system = system, .prompt = prompt, .folder = "plugins" }, on_text, j)) != 0;
    if (!ok) {
        free(j->id); free(j->model);
        *j = (job){ 0 };
        yc_prog_refuse(p, id, E_FAILED, a ? "the model could not be asked: check the provider and the model" : "no model: one is chosen in RCode's settings");
    }
    free(prompt); free(a); free(m); free(e);
}

/* ---- the rest ---- */

static void providers(yc_prog *p, const char *id) {
    if (!(yc_prog_uses(p) & YC_PLUG_USE_PROVIDERS)) { yc_prog_refuse(p, id, E_METHOD, "the plugin does not say that it uses \"providers\""); return; }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = yyjson_mut_obj(d), *arr = yyjson_mut_obj_add_arr(d, o, "providers");
    static const char *const TYPES[] = { "text", "speech", "translation" };
    const yc_agent *a;
    for (int i = 0; (a = yc_agent_nth(i)); i++) {
        int type = yc_profile_type(a->wire);
        bool at = a->url && *a->url;      /* the speech and translation services have addresses of their own */
        if ((!at && type == 0) || a->disabled || type < 0 || type > 2) continue;
        char *missing = NULL, *key = yc_agent_expand(a->key ? a->key : "", &missing);
        yyjson_mut_val *x = yyjson_mut_arr_add_obj(d, arr);
        yyjson_mut_obj_add_strcpy(d, x, "id", a->id);
        yyjson_mut_obj_add_strcpy(d, x, "name", a->name ? a->name : a->id);
        yyjson_mut_obj_add_str(d, x, "type", TYPES[type]);
        yyjson_mut_obj_add_str(d, x, "api", a->driver == &YC_DRIVER_CLAUDE ? "anthropic" : "openai");
        yyjson_mut_obj_add_strcpy(d, x, "url", at ? a->url : "");
        if (a->wire) yyjson_mut_obj_add_strcpy(d, x, "wire", a->wire);
        if (key && !missing) yyjson_mut_obj_add_strcpy(d, x, "key", key);
        yyjson_mut_val *list = yyjson_mut_obj_add_arr(d, x, "models");
        yyjson_doc *md = a->models ? yyjson_read(a->models, strlen(a->models), 0) : NULL;
        yyjson_val *m;
        size_t k, n;
        yyjson_arr_foreach(yyjson_doc_get_root(md), k, n, m) if (yc_jstr(m, "value")) yyjson_mut_arr_add_strcpy(d, list, yc_jstr(m, "value"));
        yyjson_doc_free(md);
        free(missing); free(key);
    }
    yc_prog_answer(p, id, d, o);
}

static void done(yc_prog *p, const char *id) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yc_prog_answer(p, id, d, yyjson_mut_obj(d));
}

static void draft(yc_prog *p, yyjson_val *params, const char *id) {
    yyjson_val *text = yyjson_obj_get(params, "text"), *files = yyjson_obj_get(params, "files"), *f;
    const char *s = yyjson_get_str(text);
    size_t i, n, len = yyjson_get_len(text);
    bool ok = (!text || (s && len == strlen(s) && len <= DRAFT_MAX)) && (!files || (yyjson_is_arr(files) && yyjson_arr_size(files) <= FILES)) &&
              ((s && *s) || yyjson_arr_size(files));
    yyjson_arr_foreach(files, i, n, f) ok &= yyjson_is_str(f) && yyjson_get_len(f) == strlen(yyjson_get_str(f)) && yyjson_get_len(f) < 4096 && yc_path_absolute(yyjson_get_str(f));
    if (!ok) yc_prog_refuse(p, id, E_ASKED, "a \"text\" (256 KB at most) or \"files\" (whole paths, 16 at most) is needed");
    else if (!ask(p, "draft", s, yyjson_arr_size(files) ? yyjson_val_write(files, 0, NULL) : NULL, yyjson_obj_get(params, "target")))
        yc_prog_refuse(p, id, E_FAILED, "earlier ones still wait for a window to take them");
    else done(p, id);
}

void yc_progapi_toast(const char *line, int tone) {
    static double at[TOASTS];
    static int next;
    static char last[320];
    double now = yc_now(), before = at[(next + TOASTS - 1) % TOASTS];
    if (at[next] > 0 && now - at[next] < TOASTS_IN) return;
    if (!strcmp(line, last) && now - before < AGAIN_IN) return;   /* (it is still there to be read) */
    yc_snprintf(last, sizeof last, "%s", line);
    at[next] = now;
    next = (next + 1) % TOASTS;
    yc_toast(line, tone);
}

static void toast(yc_prog *p, yyjson_val *params, const char *id) {
    char line[YC_PROG_LINE];
    yyjson_val *text = yyjson_obj_get(params, "text"), *tone = yyjson_obj_get(params, "tone");
    if (!yyjson_is_str(text) || !yc_prog_line(line, yyjson_get_str(text), yyjson_get_len(text))) { yc_prog_refuse(p, id, E_ASKED, "\"text\" is needed"); return; }
    yc_progapi_toast(line, yyjson_equals_str(tone, "danger") ? 2 : yyjson_equals_str(tone, "success") ? 1 : 0);
    done(p, id);
}

void yc_progapi_request(yc_prog *p, const char *method, void *params, const char *id) {
    if (!strcmp(method, "ping")) done(p, id);
    else if (!strcmp(method, "sampling/createMessage")) sample(p, params, id);
    else if (!strcmp(method, "rcode/providers")) providers(p, id);
    else if (!strcmp(method, "rcode/draft")) draft(p, params, id);
    else if (!strcmp(method, "rcode/toast")) toast(p, params, id);
    else if (!strcmp(method, "rcode/open")) {
        const char *panel = yyjson_get_str(yyjson_obj_get(params, "panel"));
        if (!panel || !yc_prog_has_panel(p, panel)) yc_prog_refuse(p, id, E_ASKED, "\"panel\": not one of the plugin's");
        else if (!ask(p, "open", panel, NULL, yyjson_obj_get(params, "target"))) yc_prog_refuse(p, id, E_FAILED, "earlier ones still wait for a window to take them");
        else done(p, id);
    } else yc_prog_refuse(p, id, E_METHOD, "not something RCode does");
}

void yc_progapi_stop(void) {
    for (int i = 0; i < JOBS; i++) if (J[i].id) job_stop(&J[i]);
    for (int i = 0; i < PENDING; i++) { yc_msg_free(pending[i].msg); pending[i].msg = NULL; pending[i].with = 0; }
    primary = 0;
}
