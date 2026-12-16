/* 侧聊和正式分叉都创建自己的会话。原生定位点只在核心进程使用，和文件回退无关。 */
#include "core/core_internal.h"
#include "core/store.h"
#include <stdlib.h>
#include <string.h>

void yc_fork_clear(yc_thread *t) {
    free(t->fork_session); t->fork_session = NULL;
    free(t->fork_at); t->fork_at = NULL;
    free(t->fork_fallback); t->fork_fallback = NULL;
}

/* 流式正文在正常结束之前一律标为片段。不能把失败时留下的进度当成完整回答。 */
yc_item *yc_fork_ended(yc_thread *t, bool ok) {
    yc_fork_clear(t);
    if (!ok || t->turn_unasked || t->id <= 0) return NULL;
    for (int i = t->nitems - 1; i >= 0; i--) {
        yc_item *it = &t->items[i];
        if (it->kind == IT_USER || it->kind == IT_TOOL || it->kind == IT_HTML) return NULL;
        if (it->kind != IT_TEXT || !it->text.len) continue;
        if (t->parent) return it;   /* 子代理只记录完成时间，不生成分叉点。 */
        it->status = YC_REPLY_FINAL;
        const yc_agent *a = yc_agent_find(t->agent);
        const char *point = yc_turn_resume_point(t, t->turn);
        if (a && a->driver != &YC_DRIVER_ACP && t->session && point && *point && !strchr(point, '\x1f'))
            yc_store_point(t->id, it->seq, yc_agent_continuation(a), t->session, point);
        return it;   /* 由收尾处连同完成时间一起通知界面。 */
    }
    return NULL;
}

/* 旧版没有完成标志，只能按本地最后一段正文接续，不能拿当前会话的恢复点来猜。 */
static int boundary(yc_thread *s, int seq, int *turn) {
    int n = s->turn;
    bool last = !s->turn_open && s->status != TH_RUNNING && s->status != TH_STARTING;
    for (int i = s->nitems - 1; i >= 0; i--) {
        yc_item *it = &s->items[i];
        if (it->kind == IT_USER) { n--; last = true; }
        if (it->kind == IT_ERROR || it->kind == IT_TOOL || it->kind == IT_HTML) last = false;
        if (it->kind != IT_TEXT || !it->text.len) continue;
        if ((!seq || seq == it->seq) && (it->status == YC_REPLY_FINAL || (last && it->status == YC_REPLY_OLD))) {
            *turn = n;
            return i;
        }
        last = false;
    }
    return -1;
}

static bool native_point(yc_thread *t, yc_thread *s, char **out) {
    if (!s || t->fork.detached || !t->fork.seq || !s->session || strcmp(t->agent, s->agent) || t->driver != s->driver ||
        t->driver == &YC_DRIVER_ACP || strcmp(yc_thread_cwd(t), yc_thread_cwd(s))) return false;
    const yc_agent *a = yc_agent_find(t->agent);
    return a && yc_store_get_point(s->id, t->fork.seq, yc_agent_continuation(a), s->session, out);
}

static const char side_note[] = "这是独立侧聊。只回答用户的旁支问题，不接手、重复或打断原任务。两边共用当前文件。\n";

/* 保存一份确定截止的文字背景。原会话以后回退、删除或换账号，都不能把分叉移到别处。 */
static void snapshot(yc_thread *t, yc_thread *s, int at) {
    yc_fork_meta *f = &t->fork;
    f->seq = at >= 0 ? s->items[at].seq : 0;
    f->portable = !native_point(t, s, NULL);
    yc_item *mark = yc_item_new(t, IT_FORK);
    yc_handoff_opts opt = { .forked = true, .thread_id = f->side ? 0 : t->id, .message = "" };
    int n = at + 1;
    if (f->side) {
        n = s->nitems;
        /* 尚在翻译、等待启动或等待拍快照的消息没有送给原 Agent。 */
        if (yc_sendtr_blocked(s) || s->prompt_waiting || s->status == TH_STARTING)
            while (n > at + 1 && s->items[--n].kind != IT_USER) {}
        mark->status = 1;
        yc_handoff_opts progress = { .forked = true, .budget = 8000, .message = "" };
        if (n > at + 1) mark->detail = yc_handoff_make(s->items + (at + 1), n - at - 1, &progress);
    }
    mark->input = yc_handoff_make(s->items, n, &opt);
    mark->resolved = opt.omitted != 0;
    yc_item_save(t, mark);
}

void yc_fork_prepare_side(yc_thread *t, yc_thread *s) {
    if (t->nitems || !s) return;
    snapshot(t, s, boundary(s, 0, &t->fork.turn));
    yc_store_fork(t->id, &t->fork, 0);
    yc_emit_thread(t);
    yc_item_emit(t, &t->items[0]);
}

/* 先落库再通知窗口。重复请求只返回原 ID，不重复投递首问。 */
yc_thread *yc_fork_create(yc_thread *s, const yc_msg *m, bool *fresh) {
    *fresh = false;
    if (!s || !m->ver || m->seq < 0 || s->fork.side || s->parent || s->driven || s->archived || !s->turn ||
        (s->wt_state != YC_WT_NONE && s->wt_state != YC_WT_READY) || !yc_agent_find(s->agent)) return NULL;
    int64_t prev = yc_store_fork_request(m->ver);
    if (prev) {
        yc_thread *t = yc_thread_get(prev);
        return t && t->fork.source == s->id ? t : NULL;
    }
    int turn = 0;
    int at = m->seq ? boundary(s, m->seq, &turn) : -1;
    if (m->seq && at < 0) return NULL;
    if (m->seq && s->dirty_from >= 0) {
        for (int i = s->dirty_from; i <= at; i++) if (s->items[i].dirty) yc_item_save(s, &s->items[i]);
    }
    yc_store_begin();
    const char *title = m->seq && m->s4 && *m->s4 ? m->s4 : YC_T("core-new-thread");
    int64_t id = yc_store_add_thread(s->project, title, s->agent);
    yc_thread *t = yc_thread_alloc(id, s->project);
    t->fork = (yc_fork_meta){ s->id, m->seq, turn, !m->seq, false, yc_strdup(s->title) };
    t->agent = yc_strdup(s->agent); t->driver = s->driver;
    t->role = yc_strdup(s->role);
    t->title = yc_strdup(title);
    t->refs_ns = yc_strdup(yc_install_id());
    t->worktree = yc_strdup(s->worktree);
    t->branch = yc_strdup(s->branch);
    t->wt_id = s->wt_id; t->wt_state = s->wt_state; t->wt_base = yc_strdup(s->wt_base);
    t->want_config = yc_strdup(s->config_now ? s->config_now : s->want_config);
    yc_save_thread(t);
    yc_store_set_refs_ns(id, t->refs_ns);
    if (t->wt_id) yc_store_set_thread_wt(id, t->wt_id);
    if (t->role) yc_store_set_role(id, t->role);
    if (t->want_config) yc_store_set_want(id, t->want_config);
    bool ok = true;
    if (m->seq) {
        int count = yc_store_fork_copy(id, s->id, m->seq);
        ok = count > 0;
        t->next_seq = m->seq + 1;
        snapshot(t, s, at);
        /* 历史从数据库分页读，首问走常规异步载入。 */
        yc_thread_unload(t);
        t->total_items = count + 1;
        yc_store_update_counts(id, 0, t->total_items, t->last_seq);
    } else if (m->s1 && *m->s1) {
        snapshot(t, s, boundary(s, 0, &t->fork.turn));
    }
    if (!yc_store_fork_finish(ok && yc_store_fork(id, &t->fork, m->ver))) { yc_thread_free(t); return NULL; }
    t->next = CORE.threads; CORE.threads = t;
    yc_emit_thread(t);
    yc_emit_summary(t);
    yc_emit_checkpoints(t);
    if (t->wt_state) yc_emit_worktree(t);
    *fresh = true;
    return t;
}

char *yc_fork_fallback(yc_thread *t) {
    char *text = t->fork_fallback;
    t->fork_fallback = NULL;
    yc_fork_clear(t);
    if (!t->fork.portable) {
        t->fork.portable = true;
        yc_store_fork(t->id, &t->fork, 0);
        yc_emit_thread(t);
    }
    return text;
}

char *yc_fork_prompt(yc_thread *t, const char *text) {
    yc_item *mark = yc_item_get(t, t->fork.side ? 1 : t->fork.seq + 1);
    if (!mark || mark->kind != IT_FORK) return yc_strdup(text);
    yc_thread *s = yc_thread_get(t->fork.source);
    const char *note = t->fork.side ? side_note : "";
    t->fork_fallback = yc_printf("%s%s%s", note, mark->input ? mark->input : "", text);
    if (t->fork.portable || !native_point(t, s, &t->fork_at)) return yc_fork_fallback(t);
    t->fork_session = yc_strdup(s->session);
    return yc_printf("%s%s%s", note, mark->detail ? mark->detail : "", text);
}
