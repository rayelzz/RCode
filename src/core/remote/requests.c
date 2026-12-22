/* 只接受已经绑定身份的连接。重连只查回执，不重试可能已交给外部进程的操作。 */
#include "core/remote/internal.h"
#include "core/mcp/html_source.h"
#include "proto/wire.h"
#include "core/sched.h"
#include "core/store.h"
#include <stdlib.h>
#include <stdio.h>

static char *guard(const yc_thread *t) {
    if (!t) return NULL;
    const char *values[] = {t->agent,t->agent_next,t->agent_next_model,t->want_config,t->config_now,t->agent_next_config};
    yc_sha256 hash;
    yc_sha256_init(&hash);
    for (size_t i=0; i<sizeof values/sizeof *values; i++) {
        const char *v = values[i] ? values[i] : "";
        yc_sha256_add(&hash,v,strlen(v)+1);
    }
    unsigned char sum[32];
    char hex[33];
    yc_sha256_done(&hash,sum);
    yc_hex(sum,16,hex);
    /* 启动和运行属于同一轮，期间写好的草稿和停止确认仍然有效。插话另外核对驱动状态。 */
    int phase=t->status==TH_STARTING ? TH_RUNNING : t->status;
    return yc_printf("%llu-%lld-%d-%d-%d-%s",(unsigned long long)yc_res_epoch(),(long long)t->turn_started_ms,
                     t->turn,phase,t->pending,hex);
}

static bool can_steer(yc_thread *t) {
    return t && t->status==TH_RUNNING && t->driver && t->drv && t->driver->can_steer && t->driver->can_steer(t);
}

void rc_state(uint32_t mask, yc_thread *t) {
    if (!mask || !t) return;
    yc_msg *e = yc_msg_new(EV_REMOTE);
    e->to = mask;
    e->thread = t->id;
    e->s1 = yc_strdup("state");
    e->s2 = guard(t);
    e->s3 = yc_strdup(t->agent_next ? t->agent_next : t->agent);
    e->s4 = t->agent_next ? yc_strdup(t->agent_next_model) : yc_want_get(t,"model");
    e->i1 = t->status;
    e->i2 = t->turn;
    e->i3 = t->nqueue;
    e->seq = can_steer(t);
    e->base = (t->worktree && yc_wt_deletable(t) ? 1 : 0) | (t->revert_turn>=0 ? 2 : 0);
    yc_emit(e);
}

static bool enabled_agent(const char *id) {
    const yc_agent *a = id && *id ? yc_agent_find(id) : NULL;
    return a && !a->disabled;
}

static bool diff_path(const char *path) {
    if (!path || !*path || strlen(path)>4096 || yc_path_absolute(path) || strpbrk(path,"\\\r\n")) return false;
    for (const char *part=path; part; ) {
        size_t n=strcspn(part,"/");
        if (!n || (n==1 && *part=='.') || (n==2 && !strncmp(part,"..",2))) return false;
        part=part[n] ? part+n+1 : NULL;
    }
    return true;
}

bool rc_resource(const rc_peer *p, const yc_msg *m) {
    if (p->kind == RC_SSH) return true;
    if (p->kind != RC_WEB) return false;
    switch (m->i1) {
    case RK_HTML: return m->i2>0 && yc_html_id(m->s1) && rc_thread(p,m->thread);
    case RK_ITEMS: case RK_PAGE:
        return m->i2 >= 0 && m->i2 < 1000000 && !m->s1 && rc_thread(p,m->thread);
    case RK_THREADSEARCH:
        return m->i2==1 && rc_project(p,m->thread) && m->s1 && *m->s1 && strlen(m->s1)<=256;
    case RK_AGENTS: return !m->thread && !m->s1;
    case RK_AGENTOPTS: {
        if (!m->s1 || (m->thread && !rc_thread(p,m->thread))) return false;
        const char *tab = strchr(m->s1,'\t');
        if (!tab) return enabled_agent(m->s1);
        /* 仅允许查询已注册执行者的模型选项，不能取内部的其他资源。 */
        if (m->thread || tab == m->s1 || tab-m->s1>160 || !tab[1] || strlen(tab+1)>256 || strpbrk(tab+1,"\t\r\n")) return false;
        char *agent = yc_strndup(m->s1,(size_t)(tab-m->s1));
        bool ok = !strchr(agent,':') && enabled_agent(agent);
        free(agent);
        return ok;
    }
    case RK_USAGE: case RK_USAGE_HEAT: {
        /* 授权范围也是缓存键的一部分，不能复用桌面或其他设备的全量结果。 */
        char prefix[40];
        yc_snprintf(prefix,sizeof prefix,"web=%lld;",(long long)p->project);
        return !m->thread && !m->i2 && m->s1 && strlen(m->s1)<=4096 &&
               !strncmp(m->s1,prefix,strlen(prefix)) && (!p->project || rc_project(p,p->project));
    }
    case RK_QUOTA: return !m->thread && !m->i2 && enabled_agent(m->s1);
    case RK_TRANSLATION:
        return m->i2>0 && m->s1 && *m->s1 && strlen(m->s1)<24 && rc_thread(p,m->thread);
    case RK_CHANGES: case RK_DIFFFILE: {
        if (!m->i2) return m->i1==RK_CHANGES && !m->s1 && rc_root(p,m->thread);
        if (m->i2<1 || !rc_thread(p,m->thread) || m->i2>yc_thread_get(m->thread)->turn) return false;
        if (m->i1==RK_CHANGES) return !m->s1;
        return diff_path(m->s1);
    }
    default: return false;
    }
}

static bool term(const rc_peer *p, const yc_msg *m) {
    return p->role == RC_OPERATE && m->i3 >= 0 && m->i3 < YC_TERMS &&
           (p->kind == RC_SSH || (p->kind == RC_WEB && rc_root(p,m->thread)));
}

static bool geometry(const yc_msg *m) {
    return m->i1 >= 2 && m->i1 <= 500 && m->i2 >= 2 && m->i2 <= 300;
}

/* to 只在进程内存在。异步加载完成后再次核对，防止复用同一个连接槽位。 */
bool yc_remote_current(const yc_msg *m) {
    return !m->to || (yc_remote_active(m->from) && m->to == rc_peers[m->from].generation && !yc_remote_expired(m->from));
}

bool yc_remote_admit(yc_msg *m) {
    if (!yc_remote_active(m->from)) return m->kind != CMD_REMOTE || rc_eq(m->s1,"recent");
    rc_peer *p = &rc_peers[m->from];
    if (yc_remote_expired(m->from)) return false;
    m->to = p->generation;
    if (p->kind == RC_TOOLS) return m->kind==CMD_HELLO || m->kind==CMD_PING ||
        (m->kind==CMD_PLUGIN && (m->i1==YC_PLUGIN_RUN || m->i1==YC_PLUGIN_RECEIVED || m->i1==YC_PLUGIN_SELECTED));
    switch (m->kind) {
    case CMD_HELLO: case CMD_PING: case CMD_REMOTE: return true;
    case CMD_HTML_THEME: return p->kind==RC_SSH;
    case CMD_SUB: case CMD_UNSUB: return rc_resource(p,m);
    /* 只刷新已知账号，由桌面共用的额度模块限频。空值会刷新所有账号，网页不可传入。 */
    case CMD_QUOTA: return p->kind==RC_WEB && enabled_agent(m->s1);
    case CMD_TERM_ACK: case CMD_TERM_DETACH:
        return term(p,m) || (p->kind==RC_WEB && p->terminal_view && m->i3>=0 && m->i3<YC_TERMS && rc_root(p,m->thread));
    case CMD_TERM_RESIZE: case CMD_TERM_INPUT:
        if (!term(p,m)) return false;
        if (m->kind == CMD_TERM_INPUT ? (!m->s1 || m->i1 < 1 || m->i1 > 65536) : !geometry(m)) return false;
        if (!yc_term_write_allowed(m)) {
            yc_msg *e = rc_event(m->from,"released");
            e->thread = m->thread;
            e->i3 = m->i3;
            yc_emit(e);
            return false;
        }
        if (m->kind == CMD_TERM_INPUT) rc_touch(p);
        return true;
    default: return false;
    }
}

static bool threaded(int kind) {
    switch (kind) {
    case CMD_PROMPT: case CMD_PERMISSION: case CMD_SET_AGENT: case CMD_SET_CONFIG: case CMD_CANCEL:
    case CMD_FORK: case CMD_QUEUE: case CMD_FORCE_STOP: case CMD_REVERT: return true;
    default: return false;
    }
}

static bool answer(yc_thread *t, const yc_msg *cmd) {
    yc_item *it = yc_item_get(t,cmd->seq);
    if (!it || it->kind != IT_PERMISSION || !it->token || it->resolved) return false;
    if (!cmd->s1) return true;
    if (it->text.len > (128u<<10)) return false;
    if (!strncmp(cmd->s1,"answers:",8)) {
        if (!it->text.p || strncmp(it->text.p,"{\"" YC_QUESTIONS_KEY "\"",strlen(YC_QUESTIONS_KEY)+3)) return false;
        yyjson_doc *answers = yc_question_answers(it,cmd->s1);
        yyjson_doc *form = yyjson_read(it->text.p,it->text.len,0);
        yyjson_val *questions = yyjson_obj_get(yyjson_doc_get_root(form),YC_QUESTIONS_KEY);
        yyjson_val *data = yyjson_doc_get_root(answers);
        size_t i,n,j,k;
        yyjson_val *q,*x;
        bool ok = answers && yyjson_arr_size(questions) && yyjson_arr_size(questions)==yyjson_obj_size(data);
        yyjson_arr_foreach(questions,i,n,q) {
            const char *key = yc_jstr(q,"id");
            yyjson_val *list = key ? yyjson_obj_get(data,key) : NULL;
            if (!yyjson_arr_size(list) || (!yyjson_get_bool(yyjson_obj_get(q,"multi")) && yyjson_arr_size(list)>1)) ok=false;
            yyjson_arr_foreach(list,j,k,x) {
                const char *s = yyjson_get_str(x);
                if (!s || strlen(s)!=yyjson_get_len(x) || !*s || strlen(s)>YC_ANSWER_TEXT) { ok=false; break; }
                yyjson_val *opts = yyjson_obj_get(q,"options");
                if (yyjson_arr_size(opts) && !yyjson_get_bool(yyjson_obj_get(q,"other"))) {
                    bool found=false;
                    size_t a,b;
                    yyjson_val *o;
                    yyjson_arr_foreach(opts,a,b,o) if (rc_eq(s,yc_jstr(o,"label"))) found=true;
                    if (!found) ok=false;
                }
            }
        }
        yyjson_doc_free(form);
        yyjson_doc_free(answers);
        return ok;
    }
    yyjson_doc *d = it->input ? yyjson_read(it->input,strlen(it->input),0) : NULL;
    size_t i,n;
    yyjson_val *option;
    bool ok = false;
    yyjson_arr_foreach(yyjson_doc_get_root(d),i,n,option)
        if (rc_eq(yc_jstr(option,"optionId"),cmd->s1)) ok = true;
    yyjson_doc_free(d);
    return ok;
}

/* 只认当前设备、本次授权版本及指定项目与会话下由上传接口生成的引用。 */
static bool attachments(const rc_peer *p, const char *files, int64_t project, int64_t thread) {
    if (!files) return true;
    yyjson_doc *d = yyjson_read(files,strlen(files),0);
    yyjson_val *arr = yyjson_doc_get_root(d);
    char *dir = yc_data_dir();
    char *prefix = yc_printf("%s/remote/files/%s/%lld/%lld/%lld/",dir,p->device,(long long)p->revision,(long long)project,(long long)thread);
    bool ok = yyjson_is_arr(arr) && yyjson_arr_size(arr) <= 12;
    size_t i,n;
    yyjson_val *v;
    yyjson_arr_foreach(arr,i,n,v) {
        const char *path = yyjson_get_str(v);
        if (!path || strlen(path) != yyjson_get_len(v) || strncmp(path,prefix,strlen(prefix))) { ok = false; break; }
        const char *file = path + strlen(prefix);
        if (strspn(file,"0123456789abcdef") != 32 || file[32] != '-' || !file[33] || strpbrk(file,"/\\\n\r")) { ok=false; break; }
    }
    free(prefix);
    free(dir);
    yyjson_doc_free(d);
    return ok;
}

static bool writable(const rc_peer *p, const yc_msg *c, yc_thread *t) {
    if (p->role != RC_OPERATE) return false;
    if (p->kind == RC_SSH) {
        switch (c->kind) {
        case CMD_AGENT_AUTH: return !c->i1 && !c->s2 && !c->s3 && c->s1;
        case CMD_QUIT: case CMD_RAISE: case CMD_TOOLBOX: case CMD_UPDATE: case CMD_REVEAL: case CMD_THEMES_REVEAL:
        case CMD_SETTINGS_SET: case CMD_AGENT_ACCOUNT: case CMD_USAGE: case CMD_QUOTA_TEST:
        case CMD_TERM_INPUT: case CMD_TERM_RESIZE: case CMD_BYE: case CMD_HELLO: case CMD_REMOTE: return false;
        case CMD_FORGE: return c->thread>0;
        case CMD_SIDEBAR: return c->i1>=SIDE_COPY && c->i1<=SIDE_PRUNE && c->thread>0;
        case CMD_SAVE_FILE: return c->s2 && rc_hex(c->s3,64);
        default: return c->kind > CMD_NONE && c->kind < CMD_REMOTE;
        }
    }
    if (p->kind != RC_WEB || c->blob || c->nblob) return false;
    if (c->kind == CMD_SETTINGS_SET) return rc_preference_allowed(c);
    if (c->kind == CMD_NEW_THREAD) {
        const yc_agent *a = yc_agent_find(c->s1);
        return !c->i1 && !c->thread && a && !a->disabled && c->s2 && *c->s2 && rc_project(p,c->project) &&
               rc_web_new_options(c->s1,c->s4) && attachments(p,c->s3,c->project,0);
    }
    if (c->kind == CMD_TERM_OPEN) return term(p,c) && c->seq > 0 && !c->s1 && !c->s2 && !c->s3 && geometry(c);
    if (!t || !rc_thread(p,t->id) || t->driven || t->revert_turn>=0) return false;
    if (c->kind == CMD_THREAD_MARK) return rc_web_conversation(c,t);
    if (t->archived) return false;
    switch (c->kind) {
    case CMD_SET_AGENT: {
        const yc_agent *a = yc_agent_find(c->s1);
        return a && !a->disabled && (!c->s2 || (strlen(c->s2) <= 256 && !strpbrk(c->s2,"\r\n")));
    }
    case CMD_FORK:
        if (c->seq > 0) return !c->s1 && !c->s2 && !c->s3 &&
            (!c->s4 || (strlen(c->s4) <= 400 && !strpbrk(c->s4,"\r\n")));
        return !c->seq && c->s1 && *c->s1 && !c->s3 && !c->s4 && attachments(p,c->s2,t->project,t->id);
    case CMD_PROMPT:
        return !c->s3 && !c->s4 && ((c->s1 && *c->s1) || c->s2) && attachments(p,c->s2,t->project,t->id);
    case CMD_RENAME_THREAD: case CMD_DELETE_THREAD: case CMD_SET_CONFIG: case CMD_QUEUE:
    case CMD_TRANSLATE: case CMD_REVERT:
        return rc_web_conversation(c,t);
    case CMD_CANCEL: return t->status == TH_RUNNING || t->status == TH_STARTING;
    case CMD_PERMISSION: return true;
    case CMD_THREAD_SEEN: return c->i1 > 0 && c->i1 <= t->turn;
    default: return false;
    }
}

static void ack(const yc_msg *m, const char *status, int64_t target) {
    yc_msg *e = rc_event(m->from,"ack");
    e->s2 = yc_strdup(m->s2);
    e->s3 = yc_strdup(status);
    e->thread = target;
    yc_emit(e);
}

static bool known(const yc_msg *m, const char *device, const char *hash) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(rc_store,"SELECT digest,result,target FROM request WHERE device=? AND id=?",-1,&q,NULL)) {
        ack(m,"unknown",0); return true;
    }
    sqlite3_bind_text(q,1,device,-1,SQLITE_STATIC);
    sqlite3_bind_text(q,2,m->s2,-1,SQLITE_STATIC);
    int got = sqlite3_step(q);
    if (got == SQLITE_ROW) {
        if (hash && !rc_eq(hash,(const char *)sqlite3_column_text(q,0))) ack(m,"conflict",0);
        else ack(m,(const char *)sqlite3_column_text(q,1),sqlite3_column_int64(q,2));
    } else if (got != SQLITE_DONE) ack(m,"unknown",0);
    sqlite3_finalize(q);
    return got != SQLITE_DONE;
}

/* 在交给驱动之前落下唯一记录。进程在外部动作之后丢失时保留 unknown，绝不再发一次。 */
static bool record(const char *device, const yc_msg *m, const char *hash, const char *status, int64_t target) {
    char *sql = hash ? sqlite3_mprintf("INSERT INTO request VALUES(%Q,%Q,%Q,'unknown',0,unixepoch())",device,m->s2,hash)
                     : sqlite3_mprintf("UPDATE request SET result=%Q,target=%lld WHERE device=%Q AND id=%Q",
                                       status,(long long)target,device,m->s2);
    bool ok = sql && !sqlite3_exec(rc_store,sql,NULL,NULL,NULL) && sqlite3_changes(rc_store) == 1;
    sqlite3_free(sql);
    return ok;
}

static void act(yc_msg *m, rc_peer peer) {
    size_t used = 0;
    yc_msg *c = NULL;
    if (!m->blob || m->nblob > (peer.kind == RC_SSH ? (32u<<20) : (512u<<10)) ||
        yc_wire_decode(m->blob,m->nblob,&c,&used) != 1 || used != m->nblob) {
        yc_msg_free(c); ack(m,"denied",0); return;
    }
    yc_sha256 sh;
    unsigned char hash[32];
    char digest[65];
    yc_sha256_init(&sh);
    yc_sha256_add(&sh,m->blob,m->nblob);
    if (m->s3) yc_sha256_add(&sh,m->s3,strlen(m->s3));
    yc_sha256_done(&sh,hash);
    yc_hex(hash,32,digest);
    if (known(m,peer.device,digest)) { yc_msg_free(c); return; }
    bool guarded = threaded(c->kind) || (peer.kind == RC_WEB && (c->kind == CMD_THREAD_MARK ||
                   c->kind == CMD_RENAME_THREAD || c->kind == CMD_DELETE_THREAD || c->kind == CMD_TRANSLATE));
    yc_thread *t = guarded || c->kind == CMD_THREAD_SEEN ? yc_thread_get(c->thread) : NULL;
    const char *status = "accepted";
    int64_t target = c->thread;
    if (!writable(&peer,c,t)) status = "denied";
    else if (guarded) {
        char *now = guard(t);
        if (!rc_eq(now,m->s3)) status = "stale";
        else if (peer.kind==RC_WEB && c->kind==CMD_PROMPT && c->i1==1 && !can_steer(t)) status="stale";
        else if (!t->loaded && (c->kind == CMD_SET_AGENT || c->kind == CMD_FORK || c->kind == CMD_PROMPT || c->kind == CMD_REVERT)) {
            yc_thread_defer(t,m);
            free(now); yc_msg_free(c); return;
        } else if (c->kind == CMD_PERMISSION && !answer(t,c)) {
            yc_item *item=yc_item_get(t,c->seq);
            status=item && item->resolved ? "resolved" : "denied";
        }
        else if (c->kind == CMD_PROMPT && t->fork.side && !t->turn) {
            yc_thread *s = yc_thread_get(t->fork.source);
            if (!s || s->archived) status = "stale";
            else if (!s->loaded) { yc_thread_defer(s,m); free(now); yc_msg_free(c); return; }
        }
        free(now);
    }
    if (!record(peer.device,m,digest,NULL,0)) { ack(m,"failed",0); yc_msg_free(c); return; }
    if (rc_eq(status,"accepted")) {
        int queued = t ? t->nqueue : 0;
        c->from = m->from;
        c->to = m->to;
        rc_touch(&peer);
        if (peer.kind == RC_WEB && c->kind == CMD_SET_AGENT && t && rc_eq(c->s1,t->agent) && c->s2) {
            /* 已启动的同一执行者要走正在运行的会话配置，和桌面模型菜单一致。 */
            yc_msg choose = *c;
            choose.s2 = NULL;
            if (t->agent_next) yc_core_handle(&choose);
            choose.kind = CMD_SET_CONFIG;
            choose.s1 = "model";
            choose.s2 = c->s2;
            yc_core_handle(&choose);
        } else yc_core_handle(c);
        if (c->kind == CMD_DELETE_THREAD) t = NULL;
        if (c->kind == CMD_FORK || c->kind == CMD_NEW_THREAD) {
            target = (int64_t)c->base;
            if (!target) status = "failed";
        }
        if (c->kind == CMD_PROMPT && t && t->nqueue > queued) status = "queued";
    }
    if (!record(peer.device,m,NULL,status,target)) status = "unknown";
    if (yc_remote_current(m)) {
        ack(m,status,target);
        if (t && (peer.kind == RC_SSH || rc_thread(&peer,c->thread))) rc_state(yc_client_bit(m->from),t);
    }
    yc_msg_free(c);
}

static void read_recent(void *u) {
    yc_msg *e=u;
    char *dir=yc_data_dir(), *file=yc_printf("%s/remote/recent.json",dir);
    e->s2=yc_read_file(file,16384,NULL);
    free(dir); free(file);
}

static void recent_ready(void *u, bool ran) {
    yc_msg *e=u;
    if (ran && !yc_remote_active(e->from)) yc_emit(e);
    else yc_msg_free(e);
}

void yc_remote_command(yc_msg *m) {
    if (!m->to && rc_eq(m->s1,"recent") && !yc_remote_active(m->from)) {
        yc_msg *e=rc_event(m->from ? m->from : 1,"recent");
        e->from=m->from;
        yc_sched(&(yc_task_opts){.lane=YC_LANE_IO, .prio=YC_PRIO_VISIBLE},read_recent,recent_ready,e);
        return;
    }
    if (!m->to || !yc_remote_current(m)) return;
    rc_peer *p = &rc_peers[m->from];
    if (p->kind == RC_ADMIN || p->kind == RC_PAIR) { rc_control(m); return; }
    if (rc_eq(m->s1,"logout") && p->kind != RC_SSH) { rc_logout(m->from); return; }
    if (rc_eq(m->s1,"touch")) { rc_touch(p); return; }
    if (rc_eq(m->s1,"message-file") && p->kind==RC_CHECK) {
        char *path=NULL;
        if (m->seq>0 && rc_hex(m->s2,32) && rc_thread(p,m->thread)) {
            yc_thread *t=yc_thread_get(m->thread);
            if (t->loaded) {
                yc_item *it=yc_item_get(t,m->seq);
                if (it) path=rc_message_files(it->kind,it->input,m->s2);
            } else {
                char *files=yc_store_user_files(t->id,m->seq);
                path=rc_message_files(IT_USER,files,m->s2);
                free(files);
            }
        }
        if (!path) { ack(m,"denied",0); return; }
        yc_msg *e=rc_event(m->from,"message-file");
        e->thread=m->thread;
        e->seq=m->seq;
        e->s2=path;
        yc_emit(e);
        return;
    }
    if (rc_eq(m->s1,"root") && p->kind == RC_CHECK && rc_root(p,m->thread)) {
        if (m->base) {
            yc_thread *t=yc_thread_get((int64_t)m->base);
            if (!t || !rc_thread(p,t->id) || yc_root_of(yc_thread_cwd(t))!=m->thread) {
                ack(m,"denied",0);
                return;
            }
        }
        yc_msg *e = rc_event(m->from,"root");
        e->s2 = yc_strdup(yc_root_path(m->thread));
        e->project = yc_root_project(m->thread);
        e->thread = m->thread;
        rc_touch(p);
        yc_emit(e);
        return;
    }
    if (p->kind==RC_WEB && p->terminal_view && (rc_eq(m->s1,"terminals") || rc_eq(m->s1,"view")) && rc_root(p,m->thread)) {
        if (rc_eq(m->s1,"terminals")) {
            yc_msg *e=rc_event(m->from,"terminals");
            e->thread=m->thread;
            for (int k=0;k<YC_TERMS;k++) {
                int state=yc_term_viewer(m->thread,k,m->from);
                if (state>=0) e->ver|=(uint64_t)(state+1)<<(k*4);
            }
            yc_emit(e);
            return;
        }
        if (m->seq>0 && geometry(m) && m->i3>=0 && m->i3<YC_TERMS) {
            /* 只附加已存在的终端，检查和附加都在同一轮主循环。 */
            if (yc_term_viewer(m->thread,m->i3,m->from)>=0)
                yc_term_open(m->thread,m->i3,m->i1,m->i2,m->seq,m->ver,NULL,NULL,NULL);
            else {
                yc_msg *e=rc_event(m->from,"terminal-gone");
                e->thread=m->thread; e->i3=m->i3; e->seq=m->seq;
                yc_emit(e);
            }
            return;
        }
    }
    if (rc_eq(m->s1,"claim") && term(p,m)) {
        uint64_t lease = 0;
        bool ok = yc_term_claim(m->thread,m->i3,m->seq,&lease);
        yc_msg *e = rc_event(m->from,ok ? "lease" : "released");
        e->thread = m->thread;
        e->i3 = m->i3;
        e->seq = m->seq;
        e->ver = lease;
        yc_emit(e);
        return;
    }
    if (rc_hex(m->s2,32) && rc_eq(m->s1,"status")) {
        if (!known(m,p->device,NULL)) ack(m,"missing",0);
        return;
    }
    if (rc_hex(m->s2,32) && rc_eq(m->s1,"act") && p->role == RC_OPERATE && p->kind != RC_CHECK) { act(m,*p); return; }
    ack(m,"denied",0);
}
