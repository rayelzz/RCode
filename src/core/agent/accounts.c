/* Accounts and providers added from the settings window (research/ycode-多账号与多供应商设计.html 2, 3): a profile of Claude Code
 * or Codex with a config folder of its own, written into <data dir>/agents.json. The person logs in there themselves
 * (the window shows the command); ycode makes the folder and links its sessions folder to the one of the agent it is
 * added from (the CLI's default, for the CLI itself), so a thread switched between accounts goes on in the same session (t3code's Codex "shadow home", for Claude the same).
 * Removing takes the entry out of agents.json and leaves the folder (its login is the person's).
 *
 * A provider (research/ycode-多账号与多供应商设计.html 7) is an entry the window writes whole: its API's URL, its key, its
 * models picked from the list the API gave. The key is kept in agents.json as written (the usual way of such apps: the
 * file is the person's, 0600); a change that leaves the key empty keeps the one there was.
 *
 * The file work runs on the IO lane, one at a time (serial "agents.json"); the catalog is loaded again after. */
#include "core/core_internal.h"
#include "core/res.h"
#include "base/sha256.h"
#include "proto/route.h"
#include "core/sched.h"
#include <uv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AGENTS_JSON_MAX (1u << 20)   /* agents.json read at most; a longer one is not rewritten (an error said) */

typedef struct {
    bool add;
    int toggle;   /* 1 开启，-1 关闭。仅修改 enabled，不重建账号。 */
    char *id, *name, *base, *home;   /* home ~ expanded */
    char *path;                      /* agents.json */
    char *link_to;                   /* add: the CLI's default sessions folder the new one links to, NULL none */
    char *link_name;                 /* "projects" / "sessions" */
    char *entry;                     /* a provider's entry, its id set: added, or in place of the one with that id */
    char *err;
    char *source, *confirm, *names;
    char fingerprint[65];
    uint32_t requester;
    bool include_keys;
} account_job;

static char *expand(const char *p) {
    if (!p || p[0] != '~') return yc_strdup(p);
    char home[1024];
    size_t n = sizeof home;
    if (uv_os_homedir(home, &n) != 0) return yc_strdup(p);
    return yc_printf("%s%s", home, p + 1);
}

static bool mkdirs(const char *path) {
    char *p = yc_strdup(path);
    bool ok = true;
    for (char *s = p + 1; ; s++) {
        if (*s == '/' || *s == '\\' || !*s) {
            char c = *s;
            *s = 0;
            uv_fs_t req;
            int r = uv_fs_mkdir(NULL, &req, p, 0700, NULL);
            uv_fs_req_cleanup(&req);
            if (r != 0 && r != UV_EEXIST) ok = false;
            *s = c;
            if (!c) break;
        }
    }
    free(p);
    return ok;
}

/* 仅导入供应商。自定义命令、运行参数、环境变量、登录目录和额度凭据均不迁移。 */
static bool import_profiles(account_job *j, yyjson_mut_doc *md, yyjson_mut_val *arr, const char *current) {
    size_t len = 0;
    char *json = yc_read_file(j->source, AGENTS_JSON_MAX, &len);
    yyjson_doc *d = json ? yyjson_read(json, len, 0) : NULL;
    yyjson_val *items = yyjson_doc_get_root(d);
    if (!yyjson_is_arr(items)) {
        j->err = yc_strdup(YC_T("core-toolbox-import-missing"));
        goto done;
    }
    /* 两个文件都与预览时相同才落盘，避免误导入后加的账号。 */
    yc_sha256 hash;
    unsigned char digest[32];
    yc_sha256_init(&hash);
    yc_sha256_add(&hash, json, len);
    yc_sha256_add(&hash, "\0", 1);
    if (current) yc_sha256_add(&hash, current, strlen(current));
    yc_sha256_done(&hash, digest);
    yc_hex(digest, sizeof digest, j->fingerprint);
    if (j->confirm && strcmp(j->confirm, j->fingerprint)) {
        j->err = yc_strdup(YC_T("core-toolbox-import-changed"));
        goto done;
    }
    yyjson_mut_val *names = yyjson_mut_arr(md);
    size_t i, n;
    yyjson_val *o;
    yyjson_arr_foreach(items, i, n, o) {
        const char *id = yc_jstr(o, "id"), *name = yc_jstr(o, "name");
        const char *base = yc_jstr(o, "base"), *url = yc_jstr(o, "url");
        if (!id || !*id || strlen(id) >= 96 || yc_agent_builtin_id(id) || !name || !*name ||
            yc_profile_type(yc_jstr(o, "wire")) == YC_MODEL_RETIRED ||
            !base || (strcmp(base, "claude-code") && strcmp(base, "codex-cli")) ||
            !url || (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) ||
            strpbrk(url, "\r\n") || yyjson_obj_get(o,"command")) continue;
        bool exists = false;
        size_t k, m;
        yyjson_mut_val *a;
        yyjson_mut_arr_foreach(arr, k, m, a) {
            const char *used = yyjson_mut_get_str(yyjson_mut_obj_get(a,"id"));
            if (used && !strcmp(id,used)) { exists = true; break; }
        }
        if (exists) continue;
        yyjson_mut_val *e = yyjson_mut_obj(md);
        static const char *const fields[] = {"id","name","base","url","wire","models","models_url","enabled","key"};
        for (size_t f = 0; f < sizeof fields / sizeof fields[0]; f++) {
            if (!strcmp(fields[f], "key") && !j->include_keys) continue;
            yyjson_val *v = yyjson_obj_get(o,fields[f]);
            if (v) yyjson_mut_obj_add(e, yyjson_mut_str(md, fields[f]), yyjson_val_mut_copy(md, v));
        }
        yyjson_mut_arr_append(arr, e);
        yyjson_mut_arr_add_strcpy(md,names,name);
    }
    if (!yyjson_mut_arr_size(names)) j->err = yc_strdup(YC_T("core-toolbox-import-none"));
    else j->names = yyjson_mut_val_write(names,0,NULL);
done:
    yyjson_doc_free(d);
    free(json);
    return j->names && j->confirm;
}

/* on the pool: agents.json rewritten (a temporary file renamed over it), the folder made and linked */
static void account_work(void *u) {
    account_job *j = u;
    size_t len = 0;
    char *json = yc_read_file(j->path, AGENTS_JSON_MAX, &len);
    yyjson_doc *d = json ? yyjson_read(json, len, 0) : NULL;
    if (!json && yc_file_exists(j->path)) { j->err = yc_strdup(YC_T("core-agents-json-not-list")); goto out; }
    if (json && !yyjson_is_arr(yyjson_doc_get_root(d))) { j->err = yc_strdup(YC_T("core-agents-json-not-list")); goto out; }
    yyjson_mut_doc *md = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *arr = yyjson_mut_arr(md);
    size_t i, n;
    yyjson_val *o, *replaced = NULL;
    yyjson_arr_foreach(yyjson_doc_get_root(d), i, n, o) {
        const char *id = yc_jstr(o, "id");
        if (j->toggle && id && !strcmp(id, j->id)) {
            replaced = o;
            yyjson_mut_val *e = yyjson_val_mut_copy(md, o);
            yyjson_mut_obj_remove_key(e, "enabled");
            if (j->toggle < 0) yyjson_mut_obj_add_bool(md, e, "enabled", false);
            if (yyjson_mut_obj_size(e) > 1 || !yc_agent_builtin_id(id)) yyjson_mut_arr_append(arr, e);
            continue;
        }
        if (j->id && !j->add && !j->entry && id && !strcmp(id, j->id)) continue;   /* the one removed */
        if (j->entry && id && !strcmp(id, j->id)) { replaced = o; continue; }   /* changed: put back below, its key kept if not given */
        yyjson_mut_arr_append(arr, yyjson_val_mut_copy(md, o));
    }
    if (j->toggle < 0 && !replaced && yc_agent_builtin_id(j->id)) {
        yyjson_mut_val *e = yyjson_mut_arr_add_obj(md, arr);
        yyjson_mut_obj_add_strcpy(md, e, "id", j->id);
        yyjson_mut_obj_add_bool(md, e, "enabled", false);
    }
    if (j->source && !import_profiles(j, md, arr, json)) { yyjson_mut_doc_free(md); goto out; }
    if (j->entry) {
        yyjson_doc *ed = yyjson_read(j->entry, strlen(j->entry), 0);
        yyjson_mut_val *e = yyjson_val_mut_copy(md, yyjson_doc_get_root(ed));
        const char *key = yc_jstr(yyjson_doc_get_root(ed), "key");
        if ((!key || !*key) && replaced && yc_jstr(replaced, "key")) {
            yyjson_mut_obj_remove_key(e, "key");
            yyjson_mut_obj_add_strcpy(md, e, "key", yc_jstr(replaced, "key"));
        }
        /* batch 13: how its quota is asked, and its other credential: kept when the window did not send them */
        /* 编辑供应商时也要保留开关。普通 Agent 的编辑框本身会提交开关。 */
        if (replaced && yc_jstr(replaced, "url") && !yyjson_mut_obj_get(e, "enabled") && yyjson_obj_get(replaced, "enabled"))
            yyjson_mut_obj_add_bool(md, e, "enabled", yyjson_get_bool(yyjson_obj_get(replaced, "enabled")));
        static const char *const KEEP[] = { "quota", "quota_cred" };
        for (size_t q = 0; q < sizeof KEEP / sizeof KEEP[0] && replaced; q++)
            if (!yyjson_mut_obj_get(e, KEEP[q]) && yyjson_obj_get(replaced, KEEP[q]))
                yyjson_mut_obj_add(e, yyjson_mut_strcpy(md, KEEP[q]), yyjson_val_mut_copy(md, yyjson_obj_get(replaced, KEEP[q])));
        /* a variable sent back as the hint the window was given (a secret's): the value it had */
        yyjson_mut_val *env = yyjson_mut_obj_get(e, "env");
        yyjson_val *old_env = replaced ? yyjson_obj_get(replaced, "env") : NULL;
        size_t ei, en;
        yyjson_mut_val *ek, *ev;
        if (yyjson_mut_is_obj(env) && yyjson_is_obj(old_env)) yyjson_mut_obj_foreach(env, ei, en, ek, ev) {
            const char *name = yyjson_mut_get_str(ek), *was = yc_jstr(old_env, name);
            char *hint = was ? yc_key_hint(was) : NULL;
            if (hint && yyjson_mut_get_str(ev) && !strcmp(hint, yyjson_mut_get_str(ev))) yyjson_mut_set_str(ev, was);   /* was lives in d, freed after the file is written */
            free(hint);
        }
        yyjson_doc_free(ed);
        if (e) yyjson_mut_arr_append(arr, e);
    }
    if (j->add) {
        if (!mkdirs(j->home)) { j->err = yc_t("core-mkdir-failed", j->home, NULL); yyjson_mut_doc_free(md); goto out; }
        if (j->link_to) {   /* its sessions in the default folder: switching accounts keeps the session */
            char *mine = yc_printf("%s/%s", j->home, j->link_name);
            uv_fs_t req;
            bool there = uv_fs_lstat(NULL, &req, mine, NULL) == 0;
            uv_fs_req_cleanup(&req);
            if (!there) {
                mkdirs(j->link_to);
                uv_fs_symlink(NULL, &req, j->link_to, mine, UV_FS_SYMLINK_DIR | UV_FS_SYMLINK_JUNCTION, NULL);
                uv_fs_req_cleanup(&req);
            }
            free(mine);
        }
        yyjson_mut_val *e = yyjson_mut_obj(md);
        yyjson_mut_obj_add_strcpy(md, e, "id", j->id);
        yyjson_mut_obj_add_strcpy(md, e, "name", j->name);
        yyjson_mut_obj_add_strcpy(md, e, "base", j->base);
        yyjson_mut_obj_add_strcpy(md, e, "home", j->home);
        yyjson_mut_arr_append(arr, e);
    }
    yyjson_mut_doc_set_root(md, arr);
    char *out = yyjson_mut_write(md, YYJSON_WRITE_PRETTY, NULL);
    yyjson_mut_doc_free(md);
    if (!out || strlen(out) > AGENTS_JSON_MAX) {
        free(out);
        j->err = yc_t("core-write-failed", j->path, NULL);
        goto out;
    }
    char *tmp = yc_printf("%s.tmp", j->path);
    uv_fs_t req;   /* only its owner reads it: it holds keys */
    int fd = uv_fs_open(NULL, &req, tmp, UV_FS_O_WRONLY | UV_FS_O_CREAT | UV_FS_O_TRUNC, 0600, NULL);
    uv_fs_req_cleanup(&req);
    bool ok = fd >= 0 && out;
    if (fd >= 0) {
        size_t on = out ? strlen(out) : 0;
        uv_buf_t buf = uv_buf_init(out ? out : "", (unsigned)on);
        ok = ok && uv_fs_write(NULL, &req, fd, &buf, 1, -1, NULL) == (int)on;
        uv_fs_req_cleanup(&req);
        uv_fs_close(NULL, &req, fd, NULL);
        uv_fs_req_cleanup(&req);
    }
    if (ok && uv_fs_rename(NULL, &req, tmp, j->path, NULL) == 0) uv_fs_req_cleanup(&req);
    else { remove(tmp); j->err = yc_t("core-write-failed", j->path, NULL); }
    free(tmp);
    free(out);
out:
    yyjson_doc_free(d);
    free(json);
}

static void account_after(void *u, bool ran) {
    account_job *j = u;
    if (ran && !j->err && j->source && !j->confirm) {
        yc_msg *m = yc_msg_new(EV_TOOLBOX);
        m->to = yc_client_bit(j->requester);
        m->s1 = yc_strdup("import");
        m->s2 = yc_strdup(j->names);
        m->s3 = yc_strdup(j->fingerprint);
        yc_emit(m);
    } else if (ran && !j->err) {
        if (j->source) yc_toast(YC_T("core-toolbox-import-done"), 0);
        yc_agents_load();
        yc_programs_providers();
        yc_res_invalidate((yc_rkey){ RK_AGENTS, 0, 0, NULL });
        yc_res_invalidate_kind(RK_AGENTOPTS);
        yc_res_invalidate_kind(RK_QUOTA);
        if (j->toggle >= 0) yc_catalog_probe_stale(false);
    } else if (j->err) yc_toast(j->err, 2);
    free(j->source); free(j->confirm); free(j->names);
    free(j->id); free(j->name); free(j->base); free(j->home); free(j->path); free(j->link_to); free(j->link_name); free(j->err); free(j->entry);
    free(j);
}

void yc_agent_toggle(const char *id, bool enabled) {
    const yc_agent *a = yc_agent_find(id);
    if (!a || yc_profile_type(a->wire) != YC_MODEL_AGENT) return;
    account_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->id = yc_strdup(id);
    j->toggle = enabled ? 1 : -1;
    j->path = yc_printf("%s/agents.json", CORE.data_dir);
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .flags = YC_TASK_KEEP, .serial = "agents.json" }, account_work, account_after, j);
}

void yc_agent_import(uint32_t client, const char *fingerprint, bool include_keys) {
    account_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->source = expand("~/.ycode/agents.json");
    j->path = yc_printf("%s/agents.json", CORE.data_dir);
    j->requester = client ? client : 1;
    j->confirm = yc_strdup(fingerprint);
    j->include_keys = include_keys && fingerprint;
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .flags = YC_TASK_KEEP, .serial = "agents.json" }, account_work, account_after, j);
}

/* CMD_AGENT_ACCOUNT: add (base the CLI's agent, name, home its folder) or remove (base: the profile's id) */
void yc_agent_account(bool add, const char *base, const char *name, const char *home) {
    const yc_agent *b = yc_agent_find(base);
    if (!b) return;
    if (!add && !b->user) return;   /* only what agents.json has */
    bool claude = b->driver == &YC_DRIVER_CLAUDE, codex = b->driver == &YC_DRIVER_CODEX;
    if (add && ((!claude && !codex) || !name || !*name || !home || !*home)) return;
    account_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->add = add;
    j->path = yc_printf("%s/agents.json", CORE.data_dir);
    if (add) {
        for (int n = 2; n < 1000 && !j->id; n++) {   /* <base>-2, -3...: the first free */
            char *id = yc_printf("%s-%d", b->id, n);
            if (!yc_agent_find(id)) j->id = id; else free(id);
        }
        if (!j->id) { free(j->path); free(j); return; }
        j->name = yc_strdup(name);
        j->base = yc_strdup(b->base ? b->base : b->id);   /* a profile of the CLI itself, not of another profile */
        j->home = expand(home);
        j->link_name = yc_strdup(claude ? "projects" : "sessions");
        /* the sessions of the agent it is added from: its own folder's (a profile's), else the CLI's default */
        char *def = b->home ? yc_strdup(b->home) : expand(claude ? "~/.claude" : "~/.codex");
        j->link_to = yc_printf("%s/%s", def, j->link_name);
        free(def);
    } else j->id = yc_strdup(b->id);
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .flags = YC_TASK_KEEP, .serial = "agents.json" }, account_work, account_after, j);
}

/* CMD_AGENT_ACCOUNT's provider: entry {id (none: new), name, base, url, key, wire, models_url, models}, checked here: a
 * base of Claude Code's or Codex's driver, a URL, a name; a new one gets an id from its name */
void yc_agent_provider_save(const char *entry_json) {
    yyjson_doc *d = entry_json ? yyjson_read(entry_json, strlen(entry_json), 0) : NULL;
    yyjson_val *e = yyjson_doc_get_root(d);
    const char *id = yc_jstr(e, "id"), *name = yc_jstr(e, "name"), *base = yc_jstr(e, "base"), *url = yc_jstr(e, "url");
    const yc_agent *b = base ? yc_agent_find(base) : NULL;
    const yc_agent *old = id && *id ? yc_agent_find(id) : NULL;
    bool ok = yyjson_is_obj(e) && name && *name && url && *url && b && (b->driver == &YC_DRIVER_CLAUDE || b->driver == &YC_DRIVER_CODEX)
              && yc_profile_type(yc_jstr(e, "wire")) != YC_MODEL_RETIRED && (!id || !*id || (old && old->user));
    if (!ok) { yyjson_doc_free(d); yc_toast(YC_T("core-provider-invalid"), 2); return; }
    account_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->path = yc_printf("%s/agents.json", CORE.data_dir);
    if (old) j->id = yc_strdup(old->id);
    else {   /* <name's letters>, then -2, -3... until free */
        char slug[48];
        size_t k = 0;
        for (const char *c = name; *c && k < sizeof slug - 1; c++)
            slug[k++] = (*c >= 'A' && *c <= 'Z') ? (char)(*c + 32) : ((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9')) ? *c : '-';
        slug[k] = 0;
        if (!k || slug[0] == '-') yc_snprintf(slug, sizeof slug, "provider");
        for (int n = 1; n < 1000 && !j->id; n++) {
            char *cand = n == 1 ? yc_strdup(slug) : yc_printf("%s-%d", slug, n);
            if (!yc_agent_find(cand)) j->id = cand; else free(cand);
        }
    }
    yyjson_mut_doc *md = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = yyjson_val_mut_copy(md, e);
    yyjson_mut_obj_remove_key(o, "id");
    yyjson_mut_val *out = yyjson_mut_obj(md);   /* id first, then the rest as given */
    yyjson_mut_obj_add_strcpy(md, out, "id", j->id ? j->id : "provider");
    size_t i, n;
    yyjson_mut_val *k, *v;
    yyjson_mut_obj_foreach(o, i, n, k, v) yyjson_mut_obj_add(out, yyjson_mut_val_mut_copy(md, k), yyjson_mut_val_mut_copy(md, v));   /* copies: o is being walked */
    yyjson_mut_doc_set_root(md, out);
    j->entry = yyjson_mut_write(md, 0, NULL);
    yyjson_mut_doc_free(md);
    yyjson_doc_free(d);
    if (!j->id || !j->entry) { account_after(j, false); return; }
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .flags = YC_TASK_KEEP, .serial = "agents.json" }, account_work, account_after, j);
    yc_meta_refresh();   /* a provider was added or changed: models.dev's table may be a week old */
}

/* CMD_AGENT_ACCOUNT's agent (i1 3): {id (a built-in's, a custom one's, none: new), name, command, driver, args [], env {},
 * enabled}. A built-in's is its override in agents.json (only what is not its default: switched off, arguments after its
 * own, variables; none of them: the override goes); a custom one is a name, a command (on PATH or a path) and its
 * protocol: "acp", or "claude" / "codex" for a Claude Code or Codex of its own (another path, another version) */
void yc_agent_entry_save(const char *entry_json) {
    yyjson_doc *d = entry_json ? yyjson_read(entry_json, strlen(entry_json), 0) : NULL;
    yyjson_val *e = yyjson_doc_get_root(d);
    const char *id = yc_jstr(e, "id"), *name = yc_jstr(e, "name"), *cmd = yc_jstr(e, "command");
    const yc_agent *old = id && *id ? yc_agent_find(id) : NULL;
    bool builtin = old && old->builtin, enabled = !yyjson_is_bool(yyjson_obj_get(e, "enabled")) || yyjson_get_bool(yyjson_obj_get(e, "enabled"));
    if (!yyjson_is_obj(e) || (!builtin && (!name || !*name || !cmd || !*cmd)) || (old && !builtin && !old->user)) {
        yyjson_doc_free(d); yc_toast(YC_T("core-agent-invalid"), 2); return;
    }
    account_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->path = yc_printf("%s/agents.json", CORE.data_dir);
    yyjson_mut_doc *md = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *out = yyjson_mut_obj(md);
    size_t nargs = yyjson_arr_size(yyjson_obj_get(e, "args")), nenv = yyjson_obj_size(yyjson_obj_get(e, "env"));
    if (builtin) {
        j->id = yc_strdup(old->id);
        if (enabled && !nargs && !nenv) {   /* its defaults: no override */
            yyjson_mut_doc_free(md); yyjson_doc_free(d);
            yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .flags = YC_TASK_KEEP, .serial = "agents.json" }, account_work, account_after, j);
            return;
        }
        yyjson_mut_obj_add_strcpy(md, out, "id", old->id);
        if (!enabled) yyjson_mut_obj_add_bool(md, out, "enabled", false);
    } else {
        if (old) j->id = yc_strdup(old->id);
        else {   /* <name's letters>, then -2, -3... until free */
            char slug[48];
            size_t k = 0;
            for (const char *c = name; *c && k < sizeof slug - 1; c++)
                slug[k++] = (*c >= 'A' && *c <= 'Z') ? (char)(*c + 32) : ((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9')) ? *c : '-';
            slug[k] = 0;
            if (!k || slug[0] == '-') yc_snprintf(slug, sizeof slug, "agent");
            for (int n = 1; n < 1000 && !j->id; n++) {
                char *cand = n == 1 ? yc_strdup(slug) : yc_printf("%s-%d", slug, n);
                if (!yc_agent_find(cand)) j->id = cand; else free(cand);
            }
        }
        if (!j->id) { yyjson_mut_doc_free(md); yyjson_doc_free(d); account_after(j, false); return; }
        yyjson_mut_obj_add_strcpy(md, out, "id", j->id);
        yyjson_mut_obj_add_strcpy(md, out, "name", name);
        yyjson_mut_obj_add_strcpy(md, out, "command", cmd);
        const char *drv = yc_jstr(e, "driver");   /* its protocol: ACP, or Claude Code's or Codex's own */
        yyjson_mut_obj_add_str(md, out, "driver", drv && (!strcmp(drv, "claude") || !strcmp(drv, "codex")) ? drv : "acp");
        if (!enabled) yyjson_mut_obj_add_bool(md, out, "enabled", false);
    }
    if (nargs) yyjson_mut_obj_add_val(md, out, "args", yyjson_val_mut_copy(md, yyjson_obj_get(e, "args")));
    if (nenv) yyjson_mut_obj_add_val(md, out, "env", yyjson_val_mut_copy(md, yyjson_obj_get(e, "env")));
    yyjson_mut_doc_set_root(md, out);
    j->entry = yyjson_mut_write(md, 0, NULL);
    yyjson_mut_doc_free(md);
    yyjson_doc_free(d);
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .flags = YC_TASK_KEEP, .serial = "agents.json" }, account_work, account_after, j);
}
