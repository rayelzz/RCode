/* 发送前为目标会话准备历史。窗口用量只跟它自己的原生会话走。 */
#include "core/core_internal.h"
#include "core/store.h"
#include "core/agent/tooldetail.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void yc_handoff_usage(yc_thread *t, const char *usage) {
    yc_replace(&t->usage, usage);
    if (t->id > 0) yc_store_set_usage(t->id, t->usage);
    yc_emit_usage(t);
}

/* 旧记录或没有上报用量的驱动，按离开前的可见对话粗估。 */
static int estimate_used(const yc_thread *t) {
    int64_t bytes = 0;
    for (int i = 0; i < t->nitems && t->items[i].seq <= t->handoff_from; i++) {
        const yc_item *it = &t->items[i];
        if (it->kind == IT_USER || it->kind == IT_TEXT || it->kind == IT_STEER) bytes += (int64_t)it->text.len;
        if (it->kind == IT_TOOL && it->output) bytes += (int64_t)strlen(it->output);
    }
    return (int)((bytes + 3) / 4);
}

static int target_window(yc_thread *t, int *used) {
    int window = 0;
    *used = 0;
    if (t->session && t->usage) sscanf(t->usage, "%d %d", used, &window);
    if (t->session && *used <= 0) *used = estimate_used(t);
    const yc_agent *agent = yc_agent_find(t->agent);
    char *model = yc_want_get(t, "model");
    if (!model) model = yc_agent_start_model(agent, t->config_json);
    int known = model && agent ? yc_meta_window(agent, model) : 0;
    if (agent && !agent->url && model && (agent->driver == &YC_DRIVER_CODEX || agent->driver == &YC_DRIVER_CLAUDE)) {
        yc_meta *meta = yc_meta_ref();
        const char *name = agent->driver == &YC_DRIVER_CODEX ? "openai" : "anthropic";
        const yc_meta_provider *provider = yc_meta_provider_of(meta, NULL, name);
        if (provider) known = yc_meta_context(meta, provider, model);
        yc_meta_unref(meta);
    }
    free(model);
    return known > 0 && (!window || known < window) ? known : window;
}

static int handoff_note(yc_thread *t, yc_handoff_opts *opt, char *from, size_t size) {
    static const char tag[] = YC_T("core-agent-switched"), again[] = YC_T("core-reverted-fresh");
    for (int i = t->nitems - 1; i >= 0; i--) {
        const char *nt = t->items[i].kind == IT_INFO ? t->items[i].text.p : NULL;
        if (!nt) continue;
        if (!strncmp(nt, again, sizeof again - 1)) { opt->restart = true; return i; }
        if (strncmp(nt, tag, sizeof tag - 1)) continue;
        const char *s = strchr(nt, '\x1f');
        if (s) {
            yc_snprintf(from, size, "%.*s", (int)strcspn(s + 1, "\x1f"), s + 1);
            opt->from = from;
        }
        return i;
    }
    return -1;
}

/* 只把来源标识随新问题保存。前一轮可能不在同一页，分叉也不会复制交接正文。 */
static void remember_handoff(yc_thread *t, int at) {
    if (at < 1 || t->items[at-1].kind != IT_INFO || !yc_is_agent_handoff(t->items[at-1].text.p)) return;
    int prev = at - 2;
    while (prev >= 0 && t->items[prev].kind != IT_USER) prev--;
    if (prev < 0) return;
    const yc_item *old = &t->items[prev];
    const char *who = old->title;
    const char *agent = who && !strncmp(who, "agent:", 6) ? who + 6 :
                        who && !strncmp(who, "role:", 5) ? yc_role_agent(who + 5) : NULL;
    if (!agent) return;
    yyjson_doc *data = old->detail ? yyjson_read(old->detail, strlen(old->detail), 0) : NULL;
    const char *model = yc_jstr(yyjson_doc_get_root(data), "workModel");
    const char *label = yc_jstr(yyjson_doc_get_root(data), "workLabel");
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_str(doc, root, "handoffAgent", agent);
    if (model) yyjson_mut_obj_add_str(doc, root, "handoffModel", model);
    if (label) yyjson_mut_obj_add_str(doc, root, "handoffLabel", label);
    yyjson_mut_obj_add_str(doc, root, "workAgent", t->agent);
    char *snapshot = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);
    yyjson_doc_free(data);
    if (snapshot) {
        yc_item *user = &t->items[at];
        char *merged = yc_detail_merge(user->detail, snapshot);
        free(snapshot);
        free(user->detail);
        user->detail = merged;
        yc_item_emit(t, user);
    }
}

char *yc_handoff_prepare(yc_thread *t, const char *message, const yc_files *files, yyjson_mut_doc *history, const char *lost) {
    int at = t->nitems - 1;
    while (at >= 0 && t->items[at].kind != IT_USER) at--;
    char *translated = NULL;
    if (!message && at >= 0) {
        const yc_item *u = &t->items[at];
        if (u->detail) yc_send_state(u->detail, strlen(u->detail), &translated);
        message = translated ? translated : u->text.p;
    }
    int used;
    int window = target_window(t, &used);
    size_t budget = yc_handoff_budget(window, used, message, files);
    /* 先核对新会话能装下，才放弃原生续接。新问题和附件始终原样发送。 */
    if (lost || (t->session && budget < YC_HANDOFF_FRAME)) {
        size_t fresh = yc_handoff_budget(window, 0, message, files);
        if (lost || fresh >= YC_HANDOFF_FRAME) {
            if (t->drv && !lost) { yc_config_keep(t); yc_agent_stop(t); }
            free(t->session);
            t->session = NULL;
            free(t->resume_at);
            t->resume_at = NULL;
            yc_save_resume(t);
            yc_handoff_usage(t, NULL);
            t->handoff_from = 0;
            t->handoff_turn = t->turn > 1 ? t->turn - 1 : 1;
            yc_store_set_handoff(t->id, t->handoff_turn);
            yc_emit_checkpoints(t);
            yc_store_set_parked(t->id, 0, t->parked);
            yc_save_thread(t);
            yc_add_note(t, IT_INFO, lost ? lost : YC_T("core-handoff-fresh"));
            budget = fresh;
        }
    }
    if (budget < YC_HANDOFF_FRAME) {
        free(translated);
        yc_ev_turn_ended(t, NULL, YC_T("core-handoff-too-large"));
        return NULL;
    }
    yc_handoff_opts opt = { .after = t->handoff_from, .message = message, .thread_id = t->id, .budget = budget, .history = history };
    char from[128];
    int note = lost ? t->nitems - 1 : handoff_note(t, &opt, from, sizeof from);
    char *text = yc_handoff_make(t->items, at < 0 ? t->nitems : at, &opt);
    free(translated);
    if (note >= 0) {
        yc_item *item = &t->items[note];
        yc_replace(&item->input, text);
        free(item->output);
        item->output = yc_printf("%d", opt.omitted);
        yc_item_emit(t, item);
    }
    remember_handoff(t, at);
    t->handoff_sent = true;
    return text;
}
