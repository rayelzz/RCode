/* 后台唯一写者管理环境身份与授权。网关只有核对配对的能力，不能批准自己。
 * 初次启用才创建独立小库。旧版打开原会话库时看不到令牌或回执。 */
#include "core/remote/internal.h"
#include "core/sched.h"
#include "core/usage/qparse.h"
#include <monocypher.h>
#include <monocypher-ed25519.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

#define IDLE (30 * 86400)
rc_peer rc_peers[YC_CLIENTS + 1];
sqlite3 *rc_store;
static char env[33], fingerprint[65], origin[300], gateway[65];
static uint32_t generation, remotes;

static struct {
    char digest[65], ticket[65], device[33], name[129], code[7];
    int role, decision;
    bool terminal_view;
    int64_t until, project;
} invitation;

static bool random_hex(char *out, size_t n) {
    unsigned char b[32];
    if (n > sizeof b || uv_random(NULL, NULL, b, n, 0, NULL)) return false;
    yc_hex(b, n, out);
    crypto_wipe(b, sizeof b);
    return true;
}

static bool identity(const char *dir, bool first) {
    char *path = yc_printf("%s/remote.key", dir);
    size_t len = 0;
    char *data = yc_read_file(path, 48, &len);
    bool ok = data && len == 48;
    if (!data && first) {
        data = malloc(48);
        ok = data && !uv_random(NULL, NULL, data, 48, 0, NULL) && yc_write_atomic(path, data, 48);
#ifndef _WIN32
        if (ok) ok = !chmod(path, 0600);
#endif
    }
    if (ok) {
        uint8_t pk[32], sk[64], digest[32];
        yc_hex((uint8_t *)data, 16, env);
        crypto_ed25519_key_pair(sk, pk, (uint8_t *)data + 16);
        yc_sha256_of(pk, sizeof pk, digest);
        yc_hex(digest, sizeof digest, fingerprint);
        crypto_wipe(sk, sizeof sk);
    }
    if (data) crypto_wipe(data, len ? len : (ok ? 48 : 0));
    free(data);
    free(path);
    return ok;
}

static bool setup(void) {
    if (rc_store) return true;
    char *dir = yc_data_dir(), *file = yc_printf("%s/remote.sqlite", dir);
    bool ok = sqlite3_open_v2(file, &rc_store, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, NULL) == SQLITE_OK;
#ifndef _WIN32
    if (ok) ok = !chmod(file, 0600);
#endif
    if (ok) ok = !sqlite3_exec(rc_store,
        "PRAGMA trusted_schema=OFF;PRAGMA journal_mode=WAL;PRAGMA synchronous=FULL;"
        "CREATE TABLE IF NOT EXISTS host (id TEXT PRIMARY KEY, fingerprint TEXT, origin TEXT, gateway TEXT);"
        "CREATE TABLE IF NOT EXISTS device (id TEXT PRIMARY KEY, digest TEXT UNIQUE, name TEXT, role INTEGER,"
        "project INTEGER, origin TEXT, last INTEGER, revision INTEGER);"
        "CREATE TABLE IF NOT EXISTS terminal_view (device TEXT PRIMARY KEY);"
        "CREATE TRIGGER IF NOT EXISTS forget_terminal_view AFTER DELETE ON device BEGIN DELETE FROM terminal_view WHERE device=old.id; END;"
        "CREATE TABLE IF NOT EXISTS request (device TEXT, id TEXT, digest TEXT, result TEXT, target INTEGER,"
        "created INTEGER, PRIMARY KEY(device,id));"
        "DELETE FROM request WHERE result!='unknown' AND created < unixepoch()-604800;"
        "DELETE FROM device WHERE last < unixepoch()-2592000;", NULL, NULL, NULL);
    sqlite3_stmt *q = NULL;
    if (ok) ok = !sqlite3_prepare_v2(rc_store, "SELECT * FROM host", -1, &q, NULL);
    if (ok) {
        int got = sqlite3_step(q);
        ok = identity(dir, got == SQLITE_DONE);
        if (ok && got == SQLITE_ROW) {
            ok = rc_eq((const char *)sqlite3_column_text(q,0), env) && rc_eq((const char *)sqlite3_column_text(q,1), fingerprint);
            yc_snprintf(origin, sizeof origin, "%s", sqlite3_column_text(q,2));
            yc_snprintf(gateway, sizeof gateway, "%s", sqlite3_column_text(q,3));
        } else if (ok && got == SQLITE_DONE) {
            char *sql = sqlite3_mprintf("INSERT INTO host VALUES(%Q,%Q,'','')", env, fingerprint);
            ok = !sqlite3_exec(rc_store, sql, NULL, NULL, NULL);
            sqlite3_free(sql);
        } else ok = false;
    }
    sqlite3_finalize(q);
    free(file);
    free(dir);
    if (!ok) yc_remote_shutdown();
    return ok;
}

void yc_remote_shutdown(void) {
    if (rc_store) sqlite3_close(rc_store);
    rc_store = NULL;
    *origin = *gateway = 0;
    memset(&invitation, 0, sizeof invitation);
}

static bool login(rc_peer *p, const char *secret) {
    char hash[65];
    if (!rc_hex(secret,64)) return false;
    rc_hash(secret, hash);
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(rc_store, "SELECT id,role,project,last,revision,name,EXISTS(SELECT 1 FROM terminal_view WHERE device=id) FROM device WHERE digest=? AND origin=?", -1,&q,NULL)) return false;
    sqlite3_bind_text(q, 1, hash, -1, SQLITE_STATIC);
    sqlite3_bind_text(q, 2, origin, -1, SQLITE_STATIC);
    bool ok = sqlite3_step(q) == SQLITE_ROW;
    if (ok) {
        yc_snprintf(p->device, sizeof p->device, "%s", sqlite3_column_text(q,0));
        p->role = sqlite3_column_int(q,1);
        p->project = sqlite3_column_int64(q,2);
        p->last = sqlite3_column_int64(q,3);
        p->revision = sqlite3_column_int64(q,4);
        p->terminal_view = p->role==RC_OPERATE || sqlite3_column_int(q,6)!=0;
        yc_snprintf(p->label,sizeof p->label,"%s",sqlite3_column_text(q,5));
        ok = p->last > time(NULL) - IDLE && (p->role == RC_READ || p->role == RC_OPERATE);
    }
    sqlite3_finalize(q);
    return ok;
}

bool yc_remote_connect(uint32_t id, const yc_msg *h, bool owner) {
    if (!h->s2 || strncmp(h->s2,"rc:",3)) return owner;
    if (h->i3 != 1 || !setup()) return false;
    rc_peer p = {0};
    if (owner && rc_eq(h->s2,"rc:admin")) p.kind = RC_ADMIN;
#ifndef RCODE_HOST_ONLY
    else if (owner && rc_eq(h->s2,"rc:tools")) p.kind = RC_TOOLS;   /* this computer's plugins, for a window on another's (remote/desktop.go) */
#endif
    else if (owner && !strncmp(h->s2,"rc:ssh:",7) && rc_hex(h->s2+7,32) && rc_eq(env,h->s4)) {
        p.kind = RC_SSH;
        p.role = RC_OPERATE;
        memcpy(p.device, h->s2+7, 33);
    } else {
        if (!*gateway || !rc_eq(h->s4,env) || !rc_eq(h->s3,origin) || yc_clients_count() >= YC_CLIENTS - 4) return false;
        if (rc_eq(h->s2,"rc:pair") && rc_hex(h->s1,64)) {
            char hash[65];
            rc_hash(h->s1, hash);
            if (!rc_eq(hash,gateway)) return false;
            p.kind = RC_PAIR;
        } else {
            p.kind = rc_eq(h->s2,"rc:check") ? RC_CHECK : rc_eq(h->s2,"rc:web") ? RC_WEB : 0;
            if (!p.kind || !login(&p,h->s1)) return false;
        }
    }
    if (!++generation) ++generation;
    p.generation = generation;
    rc_peers[id] = p;
    remotes |= yc_client_bit(id);
    return true;
}

bool yc_remote_active(uint32_t id) { return (remotes & yc_client_bit(id)) != 0; }
bool yc_remote_web(uint32_t id) { return yc_remote_active(id) && rc_peers[id].kind == RC_WEB; }
bool yc_remote_expired(uint32_t id) {
    return yc_remote_active(id) && rc_peers[id].last && rc_peers[id].last <= time(NULL) - IDLE;
}
void yc_remote_disconnect(uint32_t id) {
    remotes &= ~yc_client_bit(id);
    rc_peers[id] = (rc_peer){0};
}

bool yc_remote_hello(uint32_t id) {
    if (!yc_remote_active(id)) return false;
    rc_peer *p = &rc_peers[id];
    yc_msg *e = rc_event(id,"ready");
    e->s2 = yc_strdup(env);
    e->s3 = yc_strdup(fingerprint);
    e->s4 = yc_strdup(p->device);
    e->i1 = p->role;
    e->seq = p->terminal_view;
    e->i2 = yc_core_work();
    e->i3 = 1;
    e->ver = yc_res_epoch();
    e->base = p->revision;
    e->project = p->project;
    e->thread = time(NULL);
    yc_emit(e);
    if (p->kind == RC_TOOLS) {
        yc_route_only(id);
        yc_plugins_commands_emit();
        yc_route_only(0);
        yc_progapi_window(id,YC_WINDOW_GUEST);
    }
    return p->kind != RC_SSH && p->kind != RC_WEB;
}

bool rc_project(const rc_peer *p, int64_t id) {
    return id > 0 && (!p->project || p->project == id) && yc_project_get(id) && !yc_bot_of_project(id);
}
bool rc_thread(const rc_peer *p, int64_t id) {
    yc_thread *t = yc_thread_get(id);
    return t && !t->parent && rc_project(p,t->project);
}
bool rc_root(const rc_peer *p, int64_t root) {
    return root > 0 && yc_root_in_use(root) && rc_project(p,yc_root_project(root));
}

void rc_touch(rc_peer *p) {
    int64_t now = time(NULL);
    if (!p->last || now <= p->last) return;
    char *sql = sqlite3_mprintf("UPDATE device SET last=%lld WHERE id=%Q", (long long)now, p->device);
    if (!sqlite3_exec(rc_store,sql,NULL,NULL,NULL)) {
        for (int i=1; i<=YC_CLIENTS; i++) if (rc_eq(rc_peers[i].device,p->device)) rc_peers[i].last = now;
    }
    sqlite3_free(sql);
}

static void drop(const char *device) {
    for (int i=1; i<=YC_CLIENTS; i++) {
        int k = rc_peers[i].kind;
        if ((k == RC_WEB || k == RC_CHECK || k == RC_PAIR) && (!device || rc_eq(device, rc_peers[i].device)))
            yc_remote_close(i);
    }
}

static bool exec_owned(char *sql) {
    bool ok = sql && !sqlite3_exec(rc_store, sql, NULL, NULL, NULL);
    sqlite3_free(sql);
    return ok;
}

static void list_devices(uint32_t from) {
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(rc_store, "SELECT id,name,role,project,last,origin FROM device ORDER BY last DESC", -1,&q,NULL)) return;
    while (sqlite3_step(q) == SQLITE_ROW) {
        yc_msg *e = rc_event(from,"device");
        e->s2 = yc_strdup((const char *)sqlite3_column_text(q,0));
        e->s3 = yc_strdup((const char *)sqlite3_column_text(q,1));
        e->i1 = sqlite3_column_int(q,2);
        e->project = sqlite3_column_int64(q,3);
        e->ver = sqlite3_column_int64(q,4);
        e->s4 = yc_strdup((const char *)sqlite3_column_text(q,5));
        for (int i=1; i<=YC_CLIENTS; i++)
            if (rc_peers[i].kind == RC_WEB && rc_eq(rc_peers[i].device,e->s2)) e->i2++;
        yc_emit(e);
    }
    sqlite3_finalize(q);
}

static void result(uint32_t id, const char *what) { yc_emit(rc_event(id,what)); }

/* 只有原申请人持有票据。核对码只供两边显示，不能用来交换会话。 */
static void pairing(yc_msg *m, bool admin) {
    uint32_t id = m->from;
    char secret[65], digest[65];
    int64_t now = time(NULL);
    if (!*gateway) { result(id,"disabled"); return; }
    if (admin && rc_eq(m->s1,"invite")) {
        if ((m->i1 != RC_READ && m->i1 != RC_OPERATE) || (m->project && !rc_project(&rc_peers[id],m->project)) ||
            !random_hex(secret,32)) { result(id,"denied"); return; }
        memset(&invitation,0,sizeof invitation);
        rc_hash(secret,invitation.digest);
        invitation.until = now + 300;
        invitation.role = m->i1;
        /* 旧邀请只授权了文件和会话。新管理页明确告知只读设备能查看终端输出。 */
        invitation.terminal_view = rc_eq(m->s2,"terminal-view");
        invitation.project = m->project;
        yc_msg *e = rc_event(id,"invited");
        e->s2 = yc_strdup(secret);
        e->s3 = yc_strdup(origin);
        e->ver = invitation.until;
        e->i1 = invitation.role;
        e->project = invitation.project;
        yc_emit(e);
        return;
    }
    if (!invitation.until || now >= invitation.until) { result(id,"expired"); return; }
    if (!admin && rc_eq(m->s1,"claim") && rc_hex(m->s2,64) && m->s3 && *m->s3 && strlen(m->s3)<=128) {
        rc_hash(m->s2,digest);
        if (!rc_eq(invitation.digest,digest) || *invitation.ticket) { result(id,"used"); return; }
        if (!random_hex(secret,32) || !random_hex(invitation.device,16)) { result(id,"failed"); return; }
        rc_hash(secret,invitation.ticket);
        yc_snprintf(invitation.name,sizeof invitation.name,"%s",m->s3);
        /* 只截取随机票据的一段做显示码。 */
        char part[8] = {0};
        memcpy(part,secret,7);
        yc_snprintf(invitation.code,sizeof invitation.code,"%06u",(unsigned)(strtoul(part,NULL,16) % 1000000));
        yc_msg *e = rc_event(id,"claimed");
        e->s2 = yc_strdup(secret);
        e->s3 = yc_strdup(invitation.code);
        e->project = invitation.project;
        e->i1 = invitation.role;
        e->ver = invitation.until;
        yc_emit(e);
        return;
    }
    if (admin && rc_eq(m->s1,"pending")) {
        yc_msg *e = rc_event(id,*invitation.ticket ? "pending" : "waiting");
        e->s2 = yc_strdup(invitation.device);
        e->s3 = yc_strdup(invitation.name);
        e->s4 = yc_strdup(invitation.code);
        e->i1 = invitation.role;
        e->i2 = invitation.decision;
        e->project = invitation.project;
        e->ver = invitation.until;
        yc_emit(e);
        return;
    }
    if (admin && rc_eq(m->s1,"decide") && *invitation.ticket && rc_eq(m->s2,invitation.device) && !invitation.decision) {
        invitation.decision = m->i1 == 1 ? 1 : -1;
        result(id,"ok");
        return;
    }
    if (!admin && rc_eq(m->s1,"complete") && rc_hex(m->s2,64)) {
        rc_hash(m->s2,digest);
        if (!rc_eq(invitation.ticket,digest)) { result(id,"used"); return; }
        if (!invitation.decision) { result(id,"waiting"); return; }
        if (invitation.decision < 0) { result(id,"rejected"); return; }
        if (!random_hex(secret,32)) { result(id,"failed"); return; }
        rc_hash(secret,digest);
        if (!exec_owned(sqlite3_mprintf("BEGIN; INSERT INTO device VALUES(%Q,%Q,%Q,%d,%lld,%Q,%lld,1);"
                "INSERT INTO terminal_view SELECT %Q WHERE %d; COMMIT;",invitation.device,digest,
                invitation.name,invitation.role,(long long)invitation.project,origin,(long long)now,invitation.device,invitation.terminal_view))) {
            sqlite3_exec(rc_store,"ROLLBACK",NULL,NULL,NULL);
            result(id,"failed"); return;
        }
        yc_msg *e = rc_event(id,"paired");
        e->s2 = yc_strdup(secret);
        e->s3 = yc_strdup(invitation.device);
        e->i1 = invitation.role;
        memset(&invitation,0,sizeof invitation);
        yc_emit(e);
        return;
    }
    result(id,"denied");
}

void rc_control(yc_msg *m) {
    uint32_t id = m->from;
    bool admin = rc_peers[id].kind == RC_ADMIN;
    if (!admin) { pairing(m,false); return; }
#ifdef RCODE_HOST_ONLY
    if (rc_eq(m->s1,"stop")) {
        if (yc_core_work() || *gateway) { result(id,"busy"); return; }
        result(id,"ok");
        yc_msg quit = { .kind = CMD_QUIT };
        yc_core_handle(&quit);
        return;
    }
#endif
    if (rc_eq(m->s1,"enable") && m->s2 && !strncmp(m->s2,"https://",8) && strlen(m->s2) < sizeof origin && rc_hex(m->s3,64)) {
        char hash[65];
        rc_hash(m->s3, hash);
        if (!exec_owned(sqlite3_mprintf("UPDATE host SET origin=%Q,gateway=%Q",m->s2,hash))) { result(id,"failed"); return; }
        yc_snprintf(origin,sizeof origin,"%s",m->s2);
        memcpy(gateway,hash,65);
        memset(&invitation,0,sizeof invitation);
        drop(NULL);
    } else if (rc_eq(m->s1,"disable")) {
        if (!exec_owned(sqlite3_mprintf("BEGIN;UPDATE host SET gateway='',origin='';DELETE FROM device;COMMIT;"))) {
            sqlite3_exec(rc_store,"ROLLBACK",NULL,NULL,NULL);
            result(id,"failed"); return;
        }
        *gateway = *origin = 0;
        memset(&invitation,0,sizeof invitation);
        drop(NULL);
    } else if (rc_eq(m->s1,"devices")) {
        list_devices(id);
        for (yc_project *p=CORE.projects; p; p=p->next) if (rc_project(&rc_peers[id],p->id)) {
            yc_msg *e = rc_event(id,"project");
            e->project = p->id;
            e->s2 = yc_strdup(p->name);
            e->s3 = yc_strdup(p->path);
            yc_emit(e);
        }
        yc_msg *e = rc_event(id,"ok");
        e->s2 = yc_strdup(origin);
        e->i1 = yc_core_work();
        e->i2 = yc_term_hosts();
        e->i3 = yc_clients_count()-1;
        yc_emit(e);
        return;
    } else if (rc_hex(m->s2,32) && (rc_eq(m->s1,"revoke") || rc_eq(m->s1,"read"))) {
        if (!exec_owned(sqlite3_mprintf(rc_eq(m->s1,"read") ? "UPDATE device SET role=1,revision=revision+1 WHERE id=%Q"
                                                           : "DELETE FROM device WHERE id=%Q",m->s2))) { result(id,"failed"); return; }
        drop(m->s2);
    } else { pairing(m,true); return; }
    result(id,"ok");
}

void rc_logout(uint32_t id) {
    char device[33];
    memcpy(device,rc_peers[id].device,sizeof device);
    if (exec_owned(sqlite3_mprintf("DELETE FROM device WHERE id=%Q",device))) {
        result(id,"ok");
        drop(device);
    } else result(id,"failed");
}

static bool allowed_event(const rc_peer *p, const yc_msg *m) {
    if (m->kind == EV_REMOTE) return !!m->to;
    if (m->kind == EV_PONG || m->kind == EV_BYE) return true;
    if (p->kind == RC_TOOLS) return m->kind == EV_PLUGIN_COMMANDS || (m->kind == EV_PLUGIN_ASK && !!m->to);
    if (p->kind == RC_SSH)
        return m->kind != EV_RAISE && m->kind != EV_TOOLBOX && m->kind != EV_CLIENTS && m->kind != EV_SETTINGS;
    if (p->kind != RC_WEB) return false;
    switch (m->kind) {
    case EV_HELLO: case EV_SETTINGS: return true;
    case EV_PROJECT: return rc_project(p,m->project);
    case EV_PROJECT_GONE: case EV_THREAD_GONE: return !p->project || m->project == p->project;
    case EV_RES: return rc_resource(p,m);
    case EV_THREAD: case EV_STATUS: case EV_SUMMARY: case EV_AGENT_NEXT: case EV_CONFIG:
    case EV_ITEM: case EV_TRUNCATE: case EV_QUEUE: case EV_MARKS: case EV_USAGE: case EV_CHECKPOINTS:
        return rc_thread(p,m->thread);
    case EV_APPEND: {
        if (!rc_thread(p,m->thread)) return false;
        yc_item *it = yc_item_get(yc_thread_get(m->thread),m->seq);
        return it && (it->kind == IT_TEXT || it->kind == IT_PLAN);
    }
    case EV_TERM_DATA: case EV_TERM_EXIT: return p->terminal_view && rc_root(p,m->thread);
    default: return false;
    }
}

uint32_t yc_remote_filter(const yc_msg *m, uint32_t to) {
    if (!(to & remotes)) return to;
    for (int i=1; i<=YC_CLIENTS; i++) {
        uint32_t bit = yc_client_bit(i);
        if ((to & remotes & bit) && (yc_remote_expired(i) || !allowed_event(&rc_peers[i],m))) to &= ~bit;
    }
    return to;
}

static bool visible(int kind) {
    switch (kind) {
    case IT_USER: case IT_TEXT: case IT_PLAN: case IT_INFO: case IT_ERROR: case IT_STEER:
    case IT_PAST_USER: case IT_PAST_TEXT: case IT_FORK: return true;
    default: return false;
    }
}

/* 桌面编辑模型时用到的命令行、环境变量、密钥提示都不能离开后台。 */
static char *catalog(const yc_msg *m, size_t *size) {
    yyjson_doc *src = yyjson_read(m->blob,m->nblob,0);
    yyjson_mut_doc *out = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *list = yyjson_mut_arr(out);
    yyjson_mut_doc_set_root(out,list);
    size_t i,n;
    yyjson_val *a;
    yyjson_arr_foreach(yyjson_doc_get_root(src),i,n,a) {
        if (!yc_jstr(a,"id") || !yc_jstr(a,"name") || yyjson_get_bool(yyjson_obj_get(a,"disabled"))) continue;
        yyjson_mut_val *o = yyjson_mut_obj(out);
        yyjson_mut_obj_add_str(out,o,"id",yc_jstr(a,"id"));
        yyjson_mut_obj_add_str(out,o,"name",yc_jstr(a,"name"));
        if (yc_jstr(a,"brand")) yyjson_mut_obj_add_str(out,o,"brand",yc_jstr(a,"brand"));
        const char *console=yc_quota_console(yc_jstr(a,"url"));
        if (console) yyjson_mut_obj_add_str(out,o,"console",console);
        yyjson_mut_obj_add_bool(out,o,"available",yyjson_get_bool(yyjson_obj_get(a,"available")));
        yyjson_mut_arr_add_val(list,o);
    }
    char *json = yyjson_mut_write(out,0,size);
    yyjson_mut_doc_free(out);
    yyjson_doc_free(src);
    return json;
}

/* 实时和翻页只给工作树提供分类、当轮模型和完成时间。原始工具详情和发送译文留在主机。 */
static char *web_item_meta(int kind, const char *detail, const char *text, const char *output) {
    if (kind==IT_TOOL || kind==IT_PAST_TOOL) {
        if (output && strstr(output,"Started thread ")) return yc_strdup("agent");
        if (!text) return NULL;
        static const char *const types[] = {"read","edit","search","execute","fetch","list","agent","delete","move"};
        size_t len=strcspn(text,"\t\n");
        for (size_t i=0;i<sizeof types/sizeof *types;i++)
            if (strlen(types[i])==len && !strncmp(text,types[i],len)) return yc_strdup(types[i]);
        return NULL;
    }
    if ((kind!=IT_TEXT && kind!=IT_USER && kind!=IT_PAST_USER) || !detail) return NULL;
    yyjson_doc *d=yyjson_read(detail,strlen(detail),0);
    yyjson_val *root=yyjson_doc_get_root(d);
    char *meta=NULL;
    if (kind==IT_TEXT) {
        int64_t at=yyjson_get_sint(yyjson_obj_get(root,"completedAt"));
        if (at>0) meta=yc_printf("%lld",(long long)at);
    } else if (yc_jstr(root,"workModel")) {
        yyjson_mut_doc *out=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *model=yyjson_mut_obj(out);
        yyjson_mut_doc_set_root(out,model);
        yyjson_mut_obj_add_str(out,model,"id",yc_jstr(root,"workModel"));
        if (yc_jstr(root,"workLabel")) yyjson_mut_obj_add_str(out,model,"name",yc_jstr(root,"workLabel"));
        meta=yyjson_mut_write(out,0,NULL);
        yyjson_mut_doc_free(out);
    }
    yyjson_doc_free(d);
    return meta;
}

/* 首条审批仍使用摘要字段，额外的审批按顺序附带，避免把后台任务的原始数据发给网页。 */
static void extra_requests(yc_msg *e, const yc_thread *t) {
    if (!t || e->i1<2) return;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *rows=yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d,rows);
    size_t bytes=0;
    for (int i=t->nitems-1;i>=0;i--) {
        const yc_item *it=&t->items[i];
        if (it->seq<=e->seq) break;
        if (it->kind!=IT_PERMISSION || it->resolved || !it->token) continue;
        yyjson_mut_val *row=yyjson_mut_obj(d);
        yyjson_mut_obj_add_int(d,row,"seq",it->seq);
        yyjson_mut_obj_add_str(d,row,"title",it->title ? it->title : "");
        bool cut=it->text.len>(128u<<10) || bytes>(512u<<10);
        yyjson_mut_obj_add_bool(d,row,"truncated",cut);
        if (!cut) {
            yyjson_mut_obj_add_str(d,row,"detail",it->text.p ? it->text.p : "");
            yyjson_mut_obj_add_str(d,row,"options",it->input ? it->input : "[]");
            bytes+=it->text.len;
        }
        yyjson_mut_arr_prepend(rows,row);
    }
    e->blob=yyjson_mut_write(d,0,&e->nblob);
    yyjson_mut_doc_free(d);
}

static void levels_hint(yc_msg *e) {
    if (!e->s1 || !e->blob) return;
    const char *tab=strchr(e->s1,'\t');
    char *id=tab ? yc_strndup(e->s1,(size_t)(tab-e->s1)) : yc_strdup(e->s1);
    const yc_meta_provider *p=NULL;
    yc_meta *meta=yc_meta_agent(yc_agent_find(id),&p);
    free(id);
    if (!meta) return;
    yyjson_doc *d=yyjson_read(e->blob,e->nblob,0);
    size_t i,n;
    yyjson_val *opt;
    yyjson_arr_foreach(yyjson_doc_get_root(d),i,n,opt) {
        if (!rc_eq(yc_jstr(opt,"category"),"model")) continue;
        const char *model=tab ? tab+1 : yc_jstr(opt,"currentValue");
        if (model && *model) yc_replace(&e->s2,yc_meta_levels_why(meta,p,model));
        break;
    }
    yyjson_doc_free(d);
    yc_meta_unref(meta);
}

/* 网页只收附件编号、文件名和图片标记。取文件时从原消息反查，网页不能指定路径。 */
char *rc_message_files(int kind, const char *input, const char *wanted) {
    if (!input || (kind!=IT_USER && kind!=IT_STEER && kind!=IT_PAST_USER)) return NULL;
    yc_files files;
    yc_files_parse(input,&files);
    yyjson_mut_doc *doc = wanted ? NULL : yyjson_mut_doc_new(NULL);
    yyjson_mut_val *ids = doc ? yyjson_mut_arr(doc) : NULL;
    char *result = NULL;
    for (int i=0; i<files.n; i++) {
        const char *path = files.paths[i];
        if (!yc_path_absolute(path)) continue;
        char id[65];
        rc_hash(path,id);
        id[32]=0;
        if (wanted) {
            if (rc_eq(id,wanted)) { result=yc_strdup(path); break; }
            continue;
        }
        const char *name=yc_basename(path);
        if (strstr(path,"/remote/files/") && strspn(name,"0123456789abcdef")==32 && name[32]=='-') name+=33;
        yyjson_mut_val *file=yyjson_mut_arr_add_obj(doc,ids);
        yyjson_mut_obj_add_strcpy(doc,file,"id",id);
        yyjson_mut_obj_add_str(doc,file,"name",name);
        if (yc_image_mime(path)) yyjson_mut_obj_add_bool(doc,file,"image",true);
    }
    if (ids && yyjson_mut_arr_size(ids)) {
        yyjson_mut_doc_set_root(doc,ids);
        result=yyjson_mut_write(doc,0,NULL);
    }
    yyjson_mut_doc_free(doc);
    yc_files_clear(&files);
    return result;
}

/* 在编码前就去掉工具实参、内部推理和附件路径。翻页和实时事件使用同一条规则。 */
yc_msg *yc_remote_projection(const yc_msg *m, uint32_t *to, uint32_t *web) {
    if (!(*to & remotes)) return NULL;
    bool page = m->kind == EV_RES && m->i1 == RK_PAGE && m->nblob;
    bool agents = m->kind == EV_RES && m->i1 == RK_AGENTS && m->nblob;
    bool options = m->kind==EV_RES && m->i1==RK_AGENTOPTS && m->nblob;
    if (!page && !agents && !options && m->kind!=EV_SETTINGS && m->kind!=EV_ITEM && m->kind!=EV_SUMMARY) return NULL;
    for (int i=1; i<=YC_CLIENTS; i++) if (yc_remote_web(i)) *web |= *to & yc_client_bit(i);
    if (!*web) return NULL;
    *to &= ~*web;
    if (m->kind==EV_SETTINGS) return rc_preferences();
    yc_msg *e = yc_msg_clone(m);
    if (options) { levels_hint(e); return e; }
    free(e->blob);
    e->blob = NULL;
    e->nblob = 0;
    if (agents) e->blob = catalog(m,&e->nblob);
    else if (page) {
        size_t at = 0;
        yc_page_item it;
        yc_buf b = {0};
        while (yc_page_next(m->blob,m->nblob,&at,&it)) {
            bool show = visible(it.e.kind);
            const char *text = it.e.kind==IT_HTML ? it.detail : show ? it.text : NULL;
            char *meta=web_item_meta(it.e.kind,it.detail,it.text,it.output);
            char *files=rc_message_files(it.e.kind,it.input,NULL);
            yc_page_put(&b,&it.e,text,text ? strlen(text) : 0,it.title,files,NULL,meta);
            free(files);
            free(meta);
        }
        e->nblob = b.len;
        e->blob = yc_buf_take(&b);
    } else {
        free(e->s4); e->s4 = NULL;
        if (m->kind == EV_SUMMARY && m->i1 > 0) {
            yc_thread *t = yc_thread_get(m->thread);
            extra_requests(e,t);
            yc_item *ask = t ? yc_item_get(t,m->seq) : NULL;
            if (ask && ask->kind == IT_PERMISSION && !ask->resolved && ask->text.len > YC_ASK_DETAIL) {
                /* 手机没有桌面旁的详情面板。过长的请求只能回到桌面核对。 */
                if (ask->text.len <= (128u<<10)) yc_replace(&e->s3,ask->text.p);
                else e->s4 = yc_strdup("truncated");
            }
        }
        if (m->kind == EV_ITEM) {
            free(e->s3); e->s3 = rc_message_files(m->i1,m->s3,NULL);
            e->s4=web_item_meta(m->i1,m->blob,m->s1,m->s4);
            if (m->i1==IT_HTML) {
                free(e->s1);
                e->s1 = m->blob && m->nblob<=8192 ? yc_strndup(m->blob,m->nblob) : NULL;
            } else if (!visible(m->i1)) { free(e->s1); e->s1 = NULL; }
        }
    }
    return e;
}

void yc_remote_changed(const yc_msg *m, uint32_t to) {
    if (!(to & remotes)) return;
    switch (m->kind) {
    case EV_THREAD: case EV_STATUS: case EV_SUMMARY: case EV_CONFIG: case EV_AGENT_NEXT: case EV_QUEUE:
        rc_state(to & remotes, yc_thread_get(m->thread));
        break;
    }
}

/* 通知当前有权查看该会话的网页。表单只报告提交状态，绝不回送输入内容。 */
void yc_remote_decision(int64_t thread, int seq, const char *choice) {
    if (!remotes) return;
    uint32_t to=0;
    for (int i=1; i<=YC_CLIENTS; i++)
        if (yc_remote_web(i) && rc_thread(&rc_peers[i],thread)) to |= yc_client_bit(i);
    if (!to) return;
    yc_msg *e=rc_event(1,"decision");
    e->to=to;
    e->thread=thread;
    e->seq=seq;
    uint32_t source=yc_requester_now();
    e->s2=yc_strdup(yc_remote_web(source) ? rc_peers[source].label : "桌面");
    e->s3=yc_strdup(choice);
    yc_emit(e);
}

void yc_remote_steer_changed(yc_thread *t) {
    if (!remotes || !t) return;
    uint32_t to=0;
    for (int i=1; i<=YC_CLIENTS; i++) if (yc_remote_web(i) && rc_thread(&rc_peers[i],t->id)) to|=yc_client_bit(i);
    rc_state(to,t);
}
