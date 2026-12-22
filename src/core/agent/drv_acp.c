/* Driver: Agent Client Protocol, version 1, one agent process per thread.
 *
 * The client advertises no fs or terminal capability, so agents use their own
 * tools. Permission requests become permission items whose token is the
 * JSON-RPC request id; config options arrive in the ACP shape the core uses. */
#include "core/agent/acp.h"
#include "core/agent/acp_visual.h"
#include "core/mcp/mcp.h"
#include "core/core_internal.h"
#include "core/mcp/html.h"
#include "core/agent/tooldetail.h"
#include "os/env.h"
#include <stdlib.h>
#include <string.h>

enum { PH_NONE = 0, PH_INIT, PH_SESSION, PH_READY };

/* J59: option requests at once; one more waits in want_config for the next report (apply_wanted sets it then). Each is
 * owed an answer in ACP_CFG_SECS (G5: else the agent is ended, its turn with the reason) */
#define ACP_CFG_INFLIGHT 8
#define ACP_CFG_SECS 30

typedef struct {
    yc_thread *t;
    yc_rpc *rpc;
    int phase;
    int64_t init_id, session_req, prompt_id;
    int64_t cfg_req[ACP_CFG_INFLIGHT];   /* J59: session/set_config_option requests in flight, one id each (0 a free place) */
    int ncfg;
    char *effort_id, *model_id;  /* 协议端原始选项名 */
    char *requested_model, *current_model;
    char *pending;          /* prompt waiting for the session, then for the options asked as it opened (J59) */
    char *auth;             /* G6: the ways it says one logs in (initialize's authMethods' names), NULL none */
    yc_files *pending_files;
    yc_acp_visual visual;
    bool can_load, can_resume, replaying, images, mcp_http;   /* mcp_http: it takes HTTP MCP servers (F6) */
    bool fresh;            /* batch 8: a new session (session/new): its first message carries the role's background */
} acp_sess;

static acp_sess *sess(yc_thread *t) { return t->drv; }

/* 桌面、手机和草稿使用统一的配置名，回发时还原，例如 OMP 的 thinking。 */
static yyjson_val *config_options(acp_sess *s, yyjson_val *result) {
    yyjson_val *opts = yyjson_obj_get(result, "configOptions"), *opt;
    size_t i, n;
    yyjson_arr_foreach(opts, i, n, opt) {
        const char *cat = yc_jstr(opt, "category"), *id = yc_jstr(opt, "id");
        if (!cat || !id) continue;
        if (!strcmp(cat, "model")) {
            if (s) {
                yc_replace(&s->model_id, id);
                yc_replace(&s->current_model, yc_jstr(opt, "currentValue"));
            }
            yyjson_set_str(yyjson_obj_get(opt, "id"), "model");
        } else if (!strcmp(cat, "thought_level")) {
            if (s) yc_replace(&s->effort_id, id);
            yyjson_set_str(yyjson_obj_get(opt, "id"), "thought_level");
        }
    }
    return opts;
}

static int tool_status(const char *s) {
    if (!s) return -1;
    if (!strcmp(s, "pending")) return TS_PENDING;
    if (!strcmp(s, "in_progress")) return TS_RUNNING;
    if (!strcmp(s, "completed")) return TS_DONE;
    if (!strcmp(s, "failed")) return TS_FAILED;
    return -1;
}

/* text of a tool call's content: text blocks joined, diffs and terminals summarized */
static char *content_text(yyjson_val *content) {
    if (!yyjson_is_arr(content)) return NULL;
    yc_buf b = { 0 };
    size_t i, n;
    yyjson_val *c;
    yyjson_arr_foreach(content, i, n, c) {
        const char *type = yc_jstr(c, "type");
        const char *piece = NULL;
        char *owned = NULL;
        if (!type) piece = yc_jstr(c, "text");
        else if (!strcmp(type, "content")) piece = yc_jstr(yyjson_obj_get(c, "content"), "text");
        else if (!strcmp(type, "text")) piece = yc_jstr(c, "text");
        else if (!strcmp(type, "diff")) piece = owned = yc_printf("Edited %s", yc_jstr(c, "path") ? yc_jstr(c, "path") : "a file");
        else if (!strcmp(type, "terminal")) piece = "(terminal output)";
        if (piece) { if (b.len) yc_buf_puts(&b, "\n"); yc_buf_puts(&b, piece); }
        free(owned);
    }
    return b.p ? yc_buf_take(&b) : NULL;
}

static yc_item *current_tool(yc_thread *t, const char *id) {
    if (!id || !*id) return NULL;
    for (int i = t->nitems - 1; i >= 0 && t->items[i].kind != IT_USER; i--) {
        yc_item *it = &t->items[i];
        if (it->kind == IT_TOOL && it->tool_id && !strcmp(it->tool_id, id)) return it;
    }
    return NULL;
}

/* Cursor 先报告 MCP 来源，随后才用同一调用编号请求授权。显示标题不能单独作为依据。 */
static bool builtin_visual(yyjson_val *input, const char *title) {
    const char *tool = yc_jstr(input, "toolName");
    yyjson_val *args = yyjson_obj_get(input, "args");
    return title && !strncmp(title, "rcode: ", 7) && yc_html_tool(tool) && !strcmp(title + 7, tool) &&
           yyjson_equals_str(yyjson_obj_get(input, "providerIdentifier"), "rcode") &&
           yyjson_is_str(yyjson_obj_get(args, "html")) && !yyjson_obj_get(args, "path");
}

static void on_update(yc_thread *t, yyjson_val *params) {
    yyjson_val *u = yyjson_obj_get(params, "update");
    const char *kind = yc_jstr(u, "sessionUpdate");
    if (!kind || sess(t)->replaying) return;
    if (t->session && yc_jstr(params, "sessionId") && !yyjson_equals_str(yyjson_obj_get(params, "sessionId"), t->session)) return;
    if (!strcmp(kind, "agent_message_chunk") || !strcmp(kind, "agent_thought_chunk")) {
        const char *text = yc_jstr(yyjson_obj_get(u, "content"), "text");
        if (!text) return;
        const char *id = yc_jstr(u, "messageId");
        if (kind[6] == 't') yc_ev_text(t, true, id, text, strlen(text));
        else if (sess(t)->prompt_id) yc_acp_visual_chunk(&sess(t)->visual, t, id, text);
    } else if (!strcmp(kind, "tool_call") || !strcmp(kind, "tool_call_update")) {
        const char *title = yc_jstr(u, "title"), *id = yc_jstr(u, "toolCallId");
        yyjson_val *raw = yyjson_obj_get(u, "rawInput");
        if (yc_html_echo(title)) {
            yc_ev_tool(t, id, title, "other", tool_status(yc_jstr(u,"status")), NULL, NULL);
            yc_item *it = current_tool(t, id);
            if (it && raw) it->acp_visual = builtin_visual(raw, title) && !strcmp(it->title, title);
            return;
        }
        if (raw || title) {
            yc_item *it = current_tool(t, id);
            if (it) it->acp_visual = false;
        }
        char *input = yc_jwrite(raw);
        char *output = content_text(yyjson_obj_get(u, "content"));
        if (!output) {
            yyjson_val *raw = yyjson_obj_get(u, "rawOutput");
            output = content_text(yyjson_obj_get(raw, "content"));
            if (!output && raw) output = yc_jwrite(raw);
        }
        yc_ev_tool(t, yc_jstr(u, "toolCallId"), yc_jstr(u, "title"), yc_jstr(u, "kind"), tool_status(yc_jstr(u, "status")), input, output);
        /* G11: ACP has no turn the agent begins itself, but an agent may still report a tool after its prompt's answer
         * (one it left running): that row goes on past the turns, until its own end */
        int st = tool_status(yc_jstr(u, "status"));
        if ((st == TS_RUNNING || st == TS_PENDING) && t->status != TH_RUNNING && t->status != TH_STARTING)
            yc_ev_tool_runs_on(t, yc_jstr(u, "toolCallId"));
        char *det = yc_detail_acp(u, yc_thread_cwd(t));
        yc_ev_tool_detail(t, yc_jstr(u, "toolCallId"), det);
        free(det);
        free(input);
        free(output);
    } else if (!strcmp(kind, "plan")) {
        char *entries = yc_jwrite(yyjson_obj_get(u, "entries"));
        yc_ev_plan(t, entries);
        free(entries);
    } else if (!strcmp(kind, "config_option_update")) {
        char *c = yyjson_val_write(config_options(sess(t), u), 0, NULL);
        yc_ev_config(t, c);
        free(c);
    } else if (!strcmp(kind, "usage_update")) {
        yyjson_val *cost = yyjson_obj_get(u, "cost");
        char *ctext = cost ? yc_printf("%.2f %s", yyjson_get_num(yyjson_obj_get(cost, "amount")), yc_jstr(cost, "currency") ? yc_jstr(cost, "currency") : "") : NULL;
        yc_ev_usage(t, yc_jcount(yyjson_get_num(yyjson_obj_get(u, "used"))), yc_jcount(yyjson_get_num(yyjson_obj_get(u, "size"))), ctext);
        free(ctext);
    } else if (!strcmp(kind, "available_commands_update")) {   /* [{name, description, input: {hint}}] as yc_cmd_add's */
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *arr = yyjson_mut_arr(d);
        size_t i, n;
        yyjson_val *c;
        yyjson_arr_foreach(yyjson_obj_get(u, "availableCommands"), i, n, c)
            yc_cmd_add(d, arr, yc_jstr(c, "name"), yc_jstr(c, "description"), yc_jstr(yyjson_obj_get(c, "input"), "hint"), "builtin");
        yyjson_mut_doc_set_root(d, arr);
        char *cmds = yyjson_mut_write(d, 0, NULL);
        yyjson_mut_doc_free(d);
        yc_ev_commands(t, cmds);
        free(cmds);
    } else if (!strcmp(kind, "session_info_update")) {
        yc_ev_title(t, yc_jstr(u, "title"));
    }
}

static void answer_permission(acp_sess *s, const char *id_json, const char *option);

static const char *visual_permission(yc_thread *t, yyjson_val *params, yc_item *it) {
    if (!it || !it->acp_visual || !sess(t)->prompt_id || !sess(t)->mcp_http || !t->mcp_tok[0] ||
        t->cancel_at || !t->session || !yyjson_equals_str(yyjson_obj_get(params, "sessionId"), t->session) ||
        (it->status != TS_RUNNING && it->status != TS_PENDING)) return NULL;
    it->acp_visual = false;
    yyjson_val *call = yyjson_obj_get(params, "toolCall");
    if (!yyjson_equals_str(yyjson_obj_get(call, "kind"), "other") || yyjson_obj_get(call, "rawInput")) return NULL;
    const char *tool = it->title + strlen("rcode: ");
    char expected[80];
    yc_snprintf(expected, sizeof expected, "rcode-%s: %s", tool, tool);
    yyjson_val *title = yyjson_obj_get(call, "title");
    if (!yyjson_equals_str(title, expected) && !yyjson_equals_str(title, it->title)) return NULL;
    size_t i, count;
    yyjson_val *option;
    yyjson_arr_foreach(yyjson_obj_get(params, "options"), i, count, option) {
        if (yyjson_equals_str(yyjson_obj_get(option, "kind"), "allow_once")) return yc_jstr(option, "optionId");
    }
    return NULL;
}

static void on_permission(yc_thread *t, const char *id_json, yyjson_val *params) {
    yyjson_val *tc = yyjson_obj_get(params, "toolCall");
    yc_item *it = current_tool(t, yc_jstr(tc, "toolCallId"));
    const char *once = visual_permission(t, params, it);
    if (once) {
        answer_permission(sess(t), id_json, once);
        return;
    }
    const char *title = yc_jstr(tc, "title");
    if (!title) {
        const char *tid = yc_jstr(tc, "toolCallId");
        for (int i = t->nitems - 1; i >= 0 && tid; i--)
            if (t->items[i].kind == IT_TOOL && t->items[i].tool_id && !strcmp(t->items[i].tool_id, tid)) { title = t->items[i].title; break; }
    }
    char *options = yyjson_val_write(yyjson_obj_get(params, "options"), 0, NULL);
    char *detail = yc_html_echo(title) ? NULL : yc_jwrite(yyjson_obj_get(tc, "rawInput"));
    yc_ev_permission(t, title, detail, options, id_json);
    free(options);
    free(detail);
}

/* text, then each file: an image block when the agent takes images, else a resource link */
static void add_files(acp_sess *s, yyjson_mut_doc *d, yyjson_mut_val *arr, const yc_files *files) {
    for (int i = 0; files && i < files->n; i++) {
        const char *path = files->paths[i];
        const char *b64 = s->images ? yc_files_b64(files, i) : NULL;   /* made on the pool (C3) */
        const char *label = yc_files_label(files, i);
        if (label) {   /* its name in the text, just before it */
            yyjson_mut_val *lb = yyjson_mut_obj(d);
            yyjson_mut_obj_add_str(d, lb, "type", "text");
            yyjson_mut_obj_add_strcpy(d, lb, "text", label);
            yyjson_mut_arr_append(arr, lb);
        }
        yyjson_mut_val *blk = yyjson_mut_obj(d);
        if (b64) {
            yyjson_mut_obj_add_str(d, blk, "type", "image");
            yyjson_mut_obj_add_str(d, blk, "mimeType", yc_image_mime(path));
            yyjson_mut_obj_add_strcpy(d, blk, "data", b64);
        } else {
            char *uri = yc_file_url(path);
            yyjson_mut_obj_add_str(d, blk, "type", "resource_link");
            yyjson_mut_obj_add_strcpy(d, blk, "uri", uri);
            yyjson_mut_obj_add_strcpy(d, blk, "name", yc_basename(path));
            free(uri);
        }
        yyjson_mut_arr_append(arr, blk);
    }
}

static void send_prompt(yc_thread *t, const char *text, const yc_files *files) {
    acp_sess *s = sess(t);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p = yyjson_mut_obj(d);
    yyjson_mut_obj_add_strcpy(d, p, "sessionId", t->session);
    yyjson_mut_val *arr = yyjson_mut_arr(d);
    yyjson_mut_val *blk = yyjson_mut_obj(d);
    yyjson_mut_obj_add_str(d, blk, "type", "text");
    /* ACP has no system prompt: a role's background goes before a new session's first message (J2) */
    char *with_role = s->fresh ? yc_role_preamble(t, text) : NULL;
    s->fresh = false;
    char *prompt = yc_acp_visual_prompt(&s->visual, with_role ? with_role : text);
    yyjson_mut_obj_add_strcpy(d, blk, "text", prompt);
    free(prompt);
    free(with_role);
    if (files && files->labels) { add_files(s, d, arr, files); yyjson_mut_arr_append(arr, blk); }   /* named pictures first, then the text */
    else { yyjson_mut_arr_append(arr, blk); add_files(s, d, arr, files); }
    yyjson_mut_obj_add_val(d, p, "prompt", arr);
    s->prompt_id = yc_rpc_request(s->rpc, "session/prompt", d, p);
    yc_ev_turn_started(t);
}

static void open_session(yc_thread *t) {
    acp_sess *s = sess(t);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p = yyjson_mut_obj(d);
    yyjson_mut_obj_add_strcpy(d, p, "cwd", yc_thread_cwd(t));
    /* F6: rcode's own MCP service (core/mcp/mcp.c: other threads' tools), as an HTTP server with this thread's token, to an
     * agent that said it takes HTTP ones (agentCapabilities.mcpCapabilities.http); none to any other */
    yyjson_mut_val *servers = yyjson_mut_arr(d);
    const char *token = s->mcp_http && yc_mcp_port() ? yc_mcp_token(t->id) : NULL;
    if (token) {
        yyjson_mut_val *srv = yyjson_mut_arr_add_obj(d, servers);
        char *url = yc_printf("http://127.0.0.1:%d/mcp", yc_mcp_port()), *auth = yc_printf("Bearer %s", token);
        yyjson_mut_obj_add_str(d, srv, "type", "http");
        yyjson_mut_obj_add_str(d, srv, "name", "rcode");
        yyjson_mut_obj_add_strcpy(d, srv, "url", url);
        yyjson_mut_val *hs = yyjson_mut_arr(d), *h = yyjson_mut_arr_add_obj(d, hs);
        yyjson_mut_obj_add_str(d, h, "name", "Authorization");
        yyjson_mut_obj_add_strcpy(d, h, "value", auth);
        yyjson_mut_obj_add_val(d, srv, "headers", hs);
        free(url);
        free(auth);
    }
    yc_mcp_lib_acp(t, d, servers, s->mcp_http);   /* batch 8 J41: rcode's library (its role's whitelist) */
    yyjson_mut_obj_add_val(d, p, "mcpServers", servers);
    const char *method = "session/new";
    if (t->session && s->can_resume) method = "session/resume";
    else if (t->session && s->can_load) { method = "session/load"; s->replaying = true; }   /* history is already ours */
    if (strcmp(method, "session/new")) yyjson_mut_obj_add_strcpy(d, p, "sessionId", t->session);
    s->fresh = !strcmp(method, "session/new");
    s->phase = PH_SESSION;
    s->session_req = yc_rpc_request_by(s->rpc, method, d, p, 60);   /* G5: a session that never opens ends the agent */
}

static void take_config(yc_thread *t, yyjson_val *result) {
    yyjson_val *opts = config_options(sess(t), result);
    if (!yyjson_is_arr(opts)) return;
    char *c = yyjson_val_write(opts, 0, NULL);
    yc_ev_config(t, c);
    free(c);
}

/* J59: an option request's answer: off the list */
static bool cfg_answered(acp_sess *s, int64_t id) {
    for (int i = 0; id && i < ACP_CFG_INFLIGHT; i++)
        if (s->cfg_req[i] == id) { s->cfg_req[i] = 0; s->ncfg--; return true; }
    return false;
}

/* J59: the first message, held while the options asked as the session opened were set: sent now */
static void send_held(yc_thread *t) {
    acp_sess *s = sess(t);
    if (!s || !s->pending || s->phase != PH_READY || s->ncfg) return;
    char *p = s->pending;
    yc_files *f = s->pending_files;
    s->pending = NULL;
    s->pending_files = NULL;
    /* 列表可能已变化，切换被拒绝时不能把首问发给默认模型。 */
    if (s->requested_model && *s->requested_model &&
        (!s->current_model || strcmp(s->requested_model, s->current_model))) {
        yc_ev_turn_ended(t, NULL, YC_T("core-setting-rejected"));
    } else send_prompt(t, p, f);
    free(p);
    yc_files_free(f);
}

static void on_response(yc_thread *t, int64_t id, yyjson_val *msg) {
    acp_sess *s = sess(t);
    yyjson_val *result = yyjson_obj_get(msg, "result");
    yyjson_val *error = yyjson_obj_get(msg, "error");
    const char *emsg = error ? yc_jstr(error, "message") : NULL;
    if (id == s->init_id) {
        s->init_id = 0;
        if (error) { yc_ev_turn_ended(t, NULL, emsg ? emsg : YC_T("core-agent-init-refused")); yc_rpc_kill(s->rpc); return; }
        yyjson_val *caps = yyjson_obj_get(result, "agentCapabilities");
        s->can_load = yyjson_get_bool(yyjson_obj_get(caps, "loadSession"));
        s->can_resume = yyjson_obj_get(yyjson_obj_get(caps, "sessionCapabilities"), "resume") != NULL;
        s->images = yyjson_get_bool(yyjson_obj_get(yyjson_obj_get(caps, "promptCapabilities"), "image"));
        s->mcp_http = yyjson_get_bool(yyjson_obj_get(yyjson_obj_get(caps, "mcpCapabilities"), "http"));   /* F6 */
        yc_buf ab = { 0 };   /* G6: what it says to log in with, for when it refuses the session */
        size_t ai, an;
        yyjson_val *am;
        yyjson_arr_foreach(yyjson_obj_get(result, "authMethods"), ai, an, am) {
            const char *nm = yc_jstr(am, "name") ? yc_jstr(am, "name") : yc_jstr(am, "id");
            if (!nm || ab.len > 400) continue;
            if (ab.len) yc_buf_puts(&ab, ", ");
            yc_buf_puts(&ab, nm);
            if (yc_jstr(am, "description")) { yc_buf_puts(&ab, " ("); yc_buf_puts(&ab, yc_jstr(am, "description")); yc_buf_puts(&ab, ")"); }
        }
        free(s->auth);
        s->auth = ab.len ? yc_buf_take(&ab) : NULL;
        yc_buf_free(&ab);
        open_session(t);
    } else if (id == s->session_req) {
        s->session_req = 0;
        s->replaying = false;
        if (error) {
            if (t->session) {   /* the stored session is gone: a new one, told the conversation so far (G3) */
                char *text = yc_handoff_prepare(t, NULL, s->pending_files, NULL, YC_T("core-session-reopen-failed"));
                if (!text) { yc_rpc_kill(s->rpc); return; }
                if (s->pending) { free(s->pending); s->pending = text; } else free(text);   /* no message waiting: nothing to send */
                open_session(t);
                return;
            }
            /* G6: the agent ends with it (its next message starts it again, not waiting for a session that never comes);
             * one that wants a login first says how */
            int64_t code = yyjson_get_sint(yyjson_obj_get(error, "code"));
            char *why = code == -32000 && s->auth ? yc_t("core-acp-login-first", s->auth, NULL) : NULL;
            yc_ev_turn_ended(t, NULL, why ? why : emsg ? emsg : YC_T("core-session-failed"));
            free(why);
            yc_rpc_kill(s->rpc);
            return;
        }
        yc_ev_session(t, yc_jstr(result, "sessionId"));
        s->phase = PH_READY;   /* before the options: a draft's choices are set as they are reported (yc_ev_config) */
        s->requested_model = yc_want_get(t, "model");
        take_config(t, result);
        if (s->pending) send_held(t);
        else yc_ev_ready(t);
    } else if (id == s->prompt_id) {
        s->prompt_id = 0;
        yyjson_val *u = yyjson_obj_get(result, "usage");   /* J54: the prompt's (omp says it; ACP's draft "usage") */
        if (u) {
            yc_spent sp = YC_SPENT_NONE;
            sp.in = (int64_t)yyjson_get_num(yyjson_obj_get(u, "inputTokens"));
            sp.out = (int64_t)yyjson_get_num(yyjson_obj_get(u, "outputTokens"));
            sp.cache_read = (int64_t)yyjson_get_num(yyjson_obj_get(u, "cachedReadTokens"));
            sp.cache_write = (int64_t)yyjson_get_num(yyjson_obj_get(u, "cachedWriteTokens"));
            if (sp.in >= 0 && sp.out >= 0 && sp.cache_read >= 0 && sp.cache_write >= 0) yc_ev_spent(t, &sp);
        }
        if (error) yc_ev_turn_ended(t, NULL, emsg ? emsg : YC_T("core-prompt-failed"));
        else {
            const char *stop = yc_jstr(result, "stopReason");
            if (!yc_acp_visual_finish(&s->visual, t, stop)) yc_ev_turn_ended(t, stop, NULL);
        }
    } else if (cfg_answered(s, id)) {   /* J59: each its own; refused, said (not asked again: apply_wanted took it) */
        if (error) yc_toast(emsg ? emsg : YC_T("core-setting-rejected"), 2);
        else take_config(t, result);
        if (!s->ncfg) send_held(t);
    }
}

static void on_message(yc_rpc *r, yyjson_val *msg, void *u) {
    yc_thread *t = u;
    if (!t) return;
    yyjson_val *idv = yyjson_obj_get(msg, "id");
    const char *method = yc_jstr(msg, "method");
    if (method && idv) {   /* a request from the agent */
        char *id_json = yyjson_val_write(idv, 0, NULL);
        if (!strcmp(method, "session/request_permission")) on_permission(t, id_json, yyjson_obj_get(msg, "params"));
        else yc_rpc_respond_error(r, id_json, -32601, "Method not supported by this client");
        free(id_json);
    } else if (method) {
        if (!strcmp(method, "session/update")) on_update(t, yyjson_obj_get(msg, "params"));
    } else if (idv && yyjson_is_int(idv)) {
        on_response(t, yyjson_get_int(idv), msg);
    }
}

static void free_sess(acp_sess *s) {
    yc_buf_free(&s->visual.content);
    free(s->auth);
    free(s->effort_id);
    free(s->model_id);
    free(s->requested_model);
    free(s->current_model);
    free(s->pending);
    yc_files_free(s->pending_files);
    free(s);
}

static void on_agent_exit(yc_rpc *r, int64_t status, const char *tail, void *u) {
    yc_thread *t = u;
    if (!t) return;   /* shut down on purpose */
    acp_sess *s = sess(t);
    t->drv = NULL;
    yc_config_keep(t);   /* G7: what was in effect, for its next session */
    yc_agent_gone(t);   /* G9 */
    /* 已收到完整页面时，由后台发布任务结束本轮，客户端退出不丢弃页面。 */
    bool was_busy = !s->visual.publishing && (t->status == TH_RUNNING || t->status == TH_STARTING);
    free_sess(s);
    if (CORE.quitting || !was_busy) return;
    char code[24], *more = tail && *tail ? yc_printf("\n\n%s", tail) : NULL;
    yc_snprintf(code, sizeof code, "%lld", (long long)status);
    char *e = yc_t("core-agent-exited", code, more ? more : "");
    free(more);
    yc_ev_turn_ended(t, NULL, e);
    free(e);
}

static const yc_rpc_handlers RPC = { on_message, on_agent_exit };

static int64_t initialize(yc_rpc *r) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p = yyjson_mut_obj(d);
    yyjson_mut_obj_add_int(d, p, "protocolVersion", 1);
    yyjson_mut_val *caps = yyjson_mut_obj(d);
    yyjson_mut_val *fs = yyjson_mut_obj(d);
    yyjson_mut_obj_add_bool(d, fs, "readTextFile", false);
    yyjson_mut_obj_add_bool(d, fs, "writeTextFile", false);
    yyjson_mut_obj_add_val(d, caps, "fs", fs);
    yyjson_mut_obj_add_bool(d, caps, "terminal", false);
    yyjson_mut_obj_add_val(d, p, "clientCapabilities", caps);
    yyjson_mut_val *info = yyjson_mut_obj(d);
    yyjson_mut_obj_add_str(d, info, "name", "rcode");
    yyjson_mut_obj_add_str(d, info, "version", "0.2.0");
    yyjson_mut_obj_add_val(d, p, "clientInfo", info);
    return yc_rpc_request_by(r, "initialize", d, p, 30);   /* G5 */
}

/* 只初始化独立工作区，取回可通过 session/set_config_option 切换的真实选项。
 * 不发送提示词、不挂接项目工具，也不在 RCode 中创建会话。 */
typedef struct {
    char *agent, *cwd;
    int64_t init, session, close;
    bool can_close;
} acp_probe;

static void probe_message(yc_rpc *r, yyjson_val *msg, void *u) {
    acp_probe *p = u;
    int64_t id = yyjson_get_sint(yyjson_obj_get(msg, "id"));
    if (!id || yyjson_obj_get(msg, "method")) return;
    yyjson_val *result = yyjson_obj_get(msg, "result");
    if (!result || id == p->close) { yc_rpc_kill(r); return; }
    if (id == p->init) {
        yyjson_val *caps = yyjson_obj_get(result, "agentCapabilities");
        p->can_close = yyjson_obj_get(yyjson_obj_get(caps, "sessionCapabilities"), "close") != NULL;
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *args = yyjson_mut_obj(d);
        yyjson_mut_obj_add_str(d, args, "cwd", p->cwd);
        yyjson_mut_obj_add_val(d, args, "mcpServers", yyjson_mut_arr(d));
        p->session = yc_rpc_request_by(r, "session/new", d, args, 30);
    } else if (id == p->session) {
        yc_catalog_acp_report(p->agent, config_options(NULL, result));
        const char *sid = yc_jstr(result, "sessionId");
        if (!sid || !p->can_close) { yc_rpc_kill(r); return; }
        yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
        yyjson_mut_val *args = yyjson_mut_obj(d);
        yyjson_mut_obj_add_strcpy(d, args, "sessionId", sid);
        p->close = yc_rpc_request_by(r, "session/close", d, args, 2);
    }
}

static void probe_exit(yc_rpc *r, int64_t status, const char *tail, void *u) {
    (void)r; (void)status; (void)tail;
    acp_probe *p = u;
    free(p->agent);
    free(p->cwd);
    free(p);
    yc_catalog_probe_done(r);
}

bool yc_acp_probe(const yc_agent *a, const char *cwd) {
    static const yc_rpc_handlers handlers = { probe_message, probe_exit, NULL };
    char **argv = yc_agent_argv(a, NULL);
    if (!argv) return false;
    char *err = NULL;
    char *extra[] = { "RCODE_PROBE_RUN=1", NULL };
    char **env = yc_agent_env(a, extra, &err);
    acp_probe *p = calloc(1, sizeof *p);
    if (!p) abort();
    yc_rpc *r = env ? yc_rpc_spawn(&CORE.loop, argv, cwd, env, &handlers, p, &err) : NULL;
    yc_env_free_list(env);
    yc_argv_free(argv);
    free(err);
    if (!r) { free(p); return false; }
    p->agent = yc_strdup(a->id);
    p->cwd = yc_strdup(cwd);
    yc_catalog_probe_started(r, a->id);
    p->init = initialize(r);
    return true;
}

static bool start(yc_thread *t) {
    const yc_agent *a = yc_agent_find(t->agent);
    char *err = NULL;
    char **argv = a ? yc_agent_argv(a, &err) : NULL;
    if (!argv) { yc_ev_turn_ended(t, NULL, err ? err : YC_T("core-unknown-agent")); free(err); return false; }
    acp_sess *s = calloc(1, sizeof *s);
    s->t = t;
    t->drv = s;
    char **env = yc_agent_env(a, NULL, &err);   /* a profile's variables; NULL: one it uses is not set (err) */
    s->rpc = env ? yc_rpc_spawn(&CORE.loop, argv, yc_thread_cwd(t), env, &RPC, t, &err) : NULL;
    yc_env_free_list(env);
    yc_argv_free(argv);
    if (!s->rpc) {
        t->drv = NULL;
        free_sess(s);
        yc_ev_turn_ended(t, NULL, err ? err : YC_T("core-agent-start-failed"));
        free(err);
        return false;
    }
    s->phase = PH_INIT;
    s->init_id = initialize(s->rpc);
    return true;
}

/* ---- the driver interface ---- */

static void drv_prompt(yc_thread *t, const char *text, const yc_files *files) {
    if (t->drv && sess(t)->phase == PH_READY && !sess(t)->ncfg) { send_prompt(t, text, files); return; }
    if (!t->drv && !start(t)) return;
    yc_replace(&sess(t)->pending, text);
    yc_files_free(sess(t)->pending_files);
    sess(t)->pending_files = yc_files_copy(files);
}

static void answer_permission(acp_sess *s, const char *id_json, const char *option) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *res = yyjson_mut_obj(d);
    yyjson_mut_val *out = yyjson_mut_obj(d);
    if (option) {
        yyjson_mut_obj_add_str(d, out, "outcome", "selected");
        yyjson_mut_obj_add_strcpy(d, out, "optionId", option);
    } else {
        yyjson_mut_obj_add_str(d, out, "outcome", "cancelled");
    }
    yyjson_mut_obj_add_val(d, res, "outcome", out);
    yc_rpc_respond(s->rpc, id_json, d, res);
}

static void drv_answer(yc_thread *t, yc_item *it, const char *option) {
    if (sess(t) && it->token) answer_permission(sess(t), it->token, option);
}

static void drv_cancel(yc_thread *t) {
    acp_sess *s = sess(t);
    if (!s || !t->session) return;
    if (s->visual.publishing) {
        t->turn_gen++;
        yc_ev_turn_ended(t, "cancelled", NULL);
        return;
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p = yyjson_mut_obj(d);
    yyjson_mut_obj_add_strcpy(d, p, "sessionId", t->session);
    yc_rpc_notify(s->rpc, "session/cancel", d, p);
}

static void drv_set_config(yc_thread *t, const char *cid, const char *value) {
    acp_sess *s = sess(t);
    if (!s || s->phase != PH_READY) { yc_want_put(t, cid, value); return; }   /* set once it reports its options */
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p = yyjson_mut_obj(d);
    yyjson_mut_obj_add_strcpy(d, p, "sessionId", t->session);
    const char *wire = cid;
    if (!strcmp(cid, "thought_level") && s->effort_id) wire = s->effort_id;
    if (!strcmp(cid, "model")) {
        if (s->model_id) wire = s->model_id;
        yc_replace(&s->requested_model, value);
    }
    yyjson_mut_obj_add_strcpy(d, p, "configId", wire);
    yyjson_mut_obj_add_strcpy(d, p, "value", value);
    int k = 0;
    while (k < ACP_CFG_INFLIGHT && s->cfg_req[k]) k++;
    if (k == ACP_CFG_INFLIGHT) { yyjson_mut_doc_free(d); yc_want_put(t, cid, value); return; }   /* full: set at the next report */
    s->cfg_req[k] = yc_rpc_request_by(s->rpc, "session/set_config_option", d, p, ACP_CFG_SECS);
    if (s->cfg_req[k]) s->ncfg++;
}

static void drv_shutdown(yc_thread *t) {
    acp_sess *s = sess(t);
    if (!s) return;
    t->drv = NULL;
    yc_rpc_set_user(s->rpc, NULL);
    yc_rpc_kill(s->rpc);
    free_sess(s);
}

/* ACP v1 has no stable way to rewind a conversation */
static bool drv_can_rollback(yc_thread *t) { return false; }
static int drv_rollback(yc_thread *t, int keep) { (void)t; (void)keep; return YC_ROLLBACK_FAILED; }

const yc_driver YC_DRIVER_ACP = {
    "acp", drv_prompt, drv_cancel, drv_answer, drv_set_config, drv_shutdown, drv_can_rollback, drv_rollback,
};

/* J12: whether this thread's ACP agent takes rcode's MCP service over HTTP (F6); not known before its session: yes */
bool yc_acp_takes_mcp(const yc_thread *t) {
    const acp_sess *s = t && t->driver && !strcmp(t->driver->id, "acp") ? t->drv : NULL;
    return !s || s->phase < PH_SESSION || s->mcp_http;
}
