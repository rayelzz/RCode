/* The plugins here: which there are, on or off, and what each brings to the parts that use it.
 *
 *   <data>/plugins/state.json        every plugin: its description, version, where it is from, what was agreed to. The one
 *                                    file read at start (no plugin's folder is), written whole each time (a temporary, renamed)
 *   <data>/plugins/store/<owner>.<name>/<version>-<n>   an installed version's files, never changed once there: another
 *                                    version is another folder, and state.json says which one counts, so an update takes
 *                                    effect whole or not at all. The one before is kept to go back to
 *   <data>/plugins/mine/<name>       plugins made here (CMD_PLUGIN NEW), used where they are and watched
 *   <data>/plugins/data/<owner>.<name>   what a plugin's program keeps: its own folder, there over updates; at its removal the
 *                                    person says whether it goes too
 *   <data>/plugins/agent             the enabled plugins' skills, linked together: what a session of an agent is given
 *   <data>/plugins/tmp, market.txt   an install under way (install.c), the marketplace's index (market.c)
 *
 * What they bring goes to the readers that were there already, after the person's own files: themes (fs/themes.c), syntaxes
 * (fs/syntaxes.c), interface languages (RK_LANGPACKS), skills (agent/skillsoff.c), MCP servers (mcp/mcpstate.c). Those
 * read on the pool: what they need of this state is one text a kind under `lock`, the only state shared here. */
#include "core/core_internal.h"
#include "core/plugin/plugins.h"
#include "core/res.h"
#include "core/sched.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>
#include <yyjson.h>

#define STATE_MAX (4u << 20)       /* state.json: a larger one is not ours */
#define WATCH_MS 300               /* a folder's changes gathered this long, then read again */
#define WATCHES 16                 /* folders used where they are that are watched; past it: not seen until the next start */
#define PACK_MAX (512u << 10)      /* an interface language's file */

const char *const YC_PLUGIN_FROM[YC_PLUGIN_FROMS] = { "market", "github", "file", "folder" };

static yc_plugin *P[YC_PLUGINS_MAX];
static int np;

static uv_mutex_t lock;            /* guards files[]: the loop writes them, the pool's readers copy them */
static bool lock_made;
static char *files[YC_PLUG_KINDS]; /* "whole path \t owner/name: file" lines, in the plugins' order */

static yc_mcp_server servers[YC_MCP_INJECT_MAX];   /* the enabled plugins', ready to hand over */
static int nservers;
static bool have_skills, links_ready;
static char *skill_list;            /* them as lines, for agents that are told of them (ACP) */

int yc_plugins_n(void) { return np; }
yc_plugin *yc_plugin_nth(int i) { return i >= 0 && i < np ? P[i] : NULL; }
yc_plugin *yc_plugin_find(const char *id) {
    for (int i = 0; id && i < np; i++) if (!strcmp(P[i]->def.id, id)) return P[i];
    return NULL;
}

char *yc_plugins_path(const char *sub) { return yc_printf("%s/plugins/%s", CORE.data_dir, sub); }

char *yc_plugin_dir(const yc_plugin *p) {
    if (!p->folder) return yc_strdup(p->where);
    return yc_printf("%s/plugins/store/%s", CORE.data_dir, p->folder);
}

void yc_plugin_free(yc_plugin *p) {
    if (!p) return;
    yc_plug_free(&p->def);
    free(p->where); free(p->folder); free(p->rights); free(p->prev_folder); free(p->prev_version); free(p->hold); free(p->bad);
    free(p);
}

static int by_id(const void *a, const void *b) { return strcmp((*(yc_plugin *const *)a)->def.id, (*(yc_plugin *const *)b)->def.id); }

void yc_plugin_put(yc_plugin *fresh) {
    for (int i = 0; i < np; i++) if (!strcmp(P[i]->def.id, fresh->def.id)) { yc_plugin_free(P[i]); P[i] = fresh; return; }
    if (np == YC_PLUGINS_MAX) { yc_plugin_free(fresh); return; }   /* (asked before: install.c) */
    P[np++] = fresh;
    yc_qsort(P, (size_t)np, sizeof P[0], by_id);
}

void yc_plugin_drop(yc_plugin *p) {
    for (int i = 0; i < np; i++) if (P[i] == p) { memmove(P + i, P + i + 1, (size_t)(--np - i) * sizeof P[0]); yc_plugin_free(p); return; }
}

/* ---- state.json ---- */

static char *text_of(yyjson_val *o, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(o, key));
    return s && *s ? yc_strdup(s) : NULL;
}

static bool folder_ok(const char *s) { return s && yc_plug_path_ok(s); }

static yc_plugin *read_one(yyjson_val *o) {
    size_t n = 0;
    char *json = yyjson_val_write(yyjson_obj_get(o, "def"), 0, &n);
    yc_plugin *p = calloc(1, sizeof *p);
    if (!p) abort();
    const char *why = NULL, *from = yyjson_get_str(yyjson_obj_get(o, "from"));
    char at[80];
    bool ok = json && yc_plug_parse(json, n, NULL, &p->def, &why, at);
    free(json);
    p->from = YC_PLUGIN_FROMS;
    for (int i = 0; from && i < YC_PLUGIN_FROMS; i++) if (!strcmp(from, YC_PLUGIN_FROM[i])) p->from = i;
    p->where = yc_strdup(yyjson_get_str(yyjson_obj_get(o, "where")) ? yyjson_get_str(yyjson_obj_get(o, "where")) : "");
    p->folder = text_of(o, "folder");
    p->rights = yc_strdup(yyjson_get_str(yyjson_obj_get(o, "rights")) ? yyjson_get_str(yyjson_obj_get(o, "rights")) : "");
    p->prev_folder = text_of(o, "prev_folder");
    p->prev_version = text_of(o, "prev_version");
    p->hold = text_of(o, "hold");
    p->enabled = !yyjson_is_false(yyjson_obj_get(o, "enabled"));
    yyjson_val *c;
    size_t i, max;
    yyjson_arr_foreach(yyjson_obj_get(o, "colors"), i, max, c)
        if (i < 3 && yyjson_get_len(c) == 7) yc_snprintf(p->colors[i], sizeof p->colors[i], "%s", yyjson_get_str(c));
    if (p->from == YC_PLUGIN_FROMS || (p->from == YC_PLUGIN_FOLDER ? !yc_path_absolute(p->where) || p->folder : !folder_ok(p->folder))) ok = false;
    if (p->prev_folder && !folder_ok(p->prev_folder)) ok = false;
    if (ok) return p;
    yc_plugin_free(p);
    return NULL;
}

typedef struct { char *path, *text; size_t n; bool ok; } save_job;
static void save_work(void *u) {
    save_job *j = u;
    char *dir = yc_strndup(j->path, strlen(j->path) - strlen("/state.json"));
    j->ok = yc_mkdirs(dir) && yc_write_atomic(j->path, j->text, j->n);
    free(dir);
}
static void save_after(void *u, bool ran) {
    save_job *j = u;
    if (!ran || !j->ok) yc_toast(YC_T("core-plugin-save-failed"), 2);
    free(j->path); free(j->text); free(j);
}

static void save(void) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(d), *arr = yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d, root);
    for (int i = 0; i < np; i++) {
        const yc_plugin *p = P[i];
        yyjson_mut_val *o = yyjson_mut_arr_add_obj(d, arr);
        yyjson_doc *def = yyjson_read(p->def.json, strlen(p->def.json), 0);
        yyjson_mut_obj_add_val(d, o, "def", yyjson_val_mut_copy(d, yyjson_doc_get_root(def)));
        yyjson_doc_free(def);
        yyjson_mut_obj_add_str(d, o, "from", YC_PLUGIN_FROM[p->from]);
        yyjson_mut_obj_add_str(d, o, "where", p->where);
        yyjson_mut_obj_add_bool(d, o, "enabled", p->enabled);
        yyjson_mut_obj_add_str(d, o, "rights", p->rights);
        const struct { const char *key, *v; } more[] = { { "folder", p->folder }, { "prev_folder", p->prev_folder }, { "prev_version", p->prev_version }, { "hold", p->hold } };
        for (size_t k = 0; k < sizeof more / sizeof more[0]; k++) if (more[k].v) yyjson_mut_obj_add_str(d, o, more[k].key, more[k].v);
        if (p->colors[0][0]) {
            yyjson_mut_val *c = yyjson_mut_obj_add_arr(d, o, "colors");
            for (int k = 0; k < 3; k++) yyjson_mut_arr_add_str(d, c, p->colors[k]);
        }
    }
    yyjson_mut_obj_add_val(d, root, "plugins", arr);
    save_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->text = yyjson_mut_write(d, YYJSON_WRITE_PRETTY, &j->n);
    j->path = yc_plugins_path("state.json");
    yyjson_mut_doc_free(d);
    if (!j->text) { free(j->path); free(j); return; }
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_VISIBLE, .flags = YC_TASK_KEEP, .serial = "plugins:state" }, save_work, save_after, j);
}

/* ---- what they bring ---- */

char *yc_plugins_files(int kind) {   /* any thread */
    if (!lock_made || kind < 0 || kind >= YC_PLUG_KINDS) return yc_strdup("");
    uv_mutex_lock(&lock);
    char *s = yc_strdup(files[kind] ? files[kind] : "");
    uv_mutex_unlock(&lock);
    return s;
}

/* its line of yc_plugins_files at *at: the path and the label into buffers; false at the end */
bool yc_plugins_file_next(const char **at, char *path, size_t npath, char *label, size_t nlabel) {
    const char *p = *at, *tab = *p ? strchr(p, '\t') : NULL, *nl = tab ? strchr(tab, '\n') : NULL;
    if (!nl) return false;
    yc_snprintf(path, npath, "%.*s", (int)(tab - p), p);
    yc_snprintf(label, nlabel, "%.*s", (int)(nl - tab - 1), tab + 1);
    *at = nl + 1;
    return true;
}

char *yc_plugin_in(const char *s, const char *dir, const char *data) {
    yc_buf b = { 0 };
    for (const char *p = s; *p;) {
        const char *v = strstr(p, "${");
        if (!v) { yc_buf_puts(&b, p); break; }
        yc_buf_append(&b, p, (size_t)(v - p));
        bool of_dir = !strncmp(v, "${pluginDir}", 12), of_data = !strncmp(v, "${dataDir}", 10);
        yc_buf_puts(&b, of_dir ? dir : of_data ? data : "${");   /* (another's, a login variable: read where it is used) */
        p = v + (of_dir ? 12 : of_data ? 10 : 2);
    }
    char *out = b.len ? yc_buf_take(&b) : yc_strdup("");
    yc_buf_free(&b);
    return out;
}

static void gather_servers(void) {
    for (int i = 0; i < nservers; i++) yc_mcp_server_free(&servers[i]);
    nservers = 0;
    for (int i = 0; i < np; i++) {
        if (!P[i]->enabled) continue;
        char *dir = yc_plugin_dir(P[i]), *data = yc_plugin_data(P[i]->def.id);
        for (int k = 0; k < P[i]->def.nmcp && nservers < YC_MCP_INJECT_MAX; k++) {
            const yc_mcp_server *s = &P[i]->def.mcp[k];
            bool taken = false;   /* (two plugins with one name: the first keeps it) */
            for (int e = 0; e < nservers && !taken; e++) taken = !strcmp(servers[e].name, s->name);
            if (taken) continue;
            yc_mcp_server *t = &servers[nservers++];
            memset(t, 0, sizeof *t);
            yc_snprintf(t->name, sizeof t->name, "%s", s->name);
            t->transport = s->transport;
            t->enabled = true;
            t->command = s->command ? yc_plugin_in(s->command, dir, data) : NULL;
            t->url = yc_strdup(s->url);
            for (int a = 0; a < s->nargs; a++) t->args[t->nargs++] = yc_plugin_in(s->args[a], dir, data);
            for (int a = 0; a < s->nenv; a++) t->env[t->nenv++] = yc_plugin_in(s->env[a], dir, data);
            for (int a = 0; a < s->nheaders; a++) t->headers[t->nheaders++] = yc_strdup(s->headers[a]);
        }
        free(dir); free(data);
    }
}

int yc_plugins_mcp(const yc_mcp_server **out, int cap) {
    int k = 0;
    for (; k < nservers && k < cap; k++) out[k] = &servers[k];
    return k;
}

/* the skills linked together in one folder: "agent/skills/<name>", the names of plugins no longer on taken away */
typedef struct { char *dir, *want, *list; int n; } link_job;   /* want: "whole path \t name" lines */

static void unlink_at(const char *at) {   /* a link to a folder: Windows' junction is a folder to unlink */
    uv_fs_t r;
    if (uv_fs_unlink(NULL, &r, at, NULL) < 0) { uv_fs_req_cleanup(&r); uv_fs_rmdir(NULL, &r, at, NULL); }
    uv_fs_req_cleanup(&r);
}

static void link_work(void *u) {
    link_job *j = u;
    char *skills = yc_printf("%s/skills", j->dir), *meta = yc_printf("%s/.claude-plugin", j->dir), *file = yc_printf("%s/plugin.json", meta);
    yc_mkdirs(skills);
    yc_mkdirs(meta);
    static const char SAID[] = "{\"name\": \"rcode\", \"version\": \"1.0.0\", \"description\": \"The skills of RCode's plugins\"}\n";
    if (!yc_file_exists(file)) yc_write_atomic(file, SAID, sizeof SAID - 1);
    uv_fs_t req;
    if (uv_fs_scandir(NULL, &req, skills, 0, NULL) >= 0) {
        uv_dirent_t e;
        while (uv_fs_scandir_next(&req, &e) != UV_EOF) {
            char *at = yc_printf("%s/%s", skills, e.name), path[2048], name[256];
            bool keep = false;
            uv_fs_t lr;
            if (uv_fs_readlink(NULL, &lr, at, NULL) == 0 && lr.ptr)
                for (const char *p = j->want; !keep && yc_plugins_file_next(&p, path, sizeof path, name, sizeof name);)
                    keep = !strcmp(name, e.name) && yc_path_same((const char *)lr.ptr, path);
            uv_fs_req_cleanup(&lr);
            if (!keep) unlink_at(at);
            free(at);
        }
    }
    uv_fs_req_cleanup(&req);
    char path[2048], name[256];
    for (const char *p = j->want; yc_plugins_file_next(&p, path, sizeof path, name, sizeof name);) {
        char *at = yc_printf("%s/%s", skills, name);
        uv_fs_t sl;
        if (uv_fs_symlink(NULL, &sl, path, at, UV_FS_SYMLINK_JUNCTION | UV_FS_SYMLINK_DIR, NULL) == 0 || sl.result == UV_EEXIST) j->n++;
        uv_fs_req_cleanup(&sl);
        free(at);
    }
    if (j->n) j->list = yc_skills_list_of(skills);
    free(skills); free(meta); free(file);
}

static void link_after(void *u, bool ran) {
    link_job *j = u;
    if (ran) {
        links_ready = j->n > 0;
        free(skill_list);
        skill_list = j->list;
        j->list = NULL;
    }
    free(j->list);
    free(j->dir); free(j->want); free(j);
}

static void gather_skills(void) {
    yc_buf b = { 0 };
    bool any = false;
    for (int i = 0; i < np; i++) {
        if (!P[i]->enabled) continue;
        char *dir = yc_plugin_dir(P[i]);
        for (int k = 0; k < P[i]->def.nfiles[YC_PLUG_SKILL]; k++) {
            const char *rel = P[i]->def.files[YC_PLUG_SKILL][k], *name = yc_basename(rel);
            char tail[300], other[300];
            yc_snprintf(tail, sizeof tail, "\t%s\n", name);
            yc_snprintf(other, sizeof other, "%s-%s", strchr(P[i]->def.id, '/') + 1, name);
            bool taken = b.p && strstr(b.p, tail);   /* another plugin's of that name: with this plugin's in front */
            char *line = yc_printf("%s/%s\t%s\n", dir, rel, taken ? other : name);
            yc_buf_puts(&b, line);
            free(line);
            any = true;
        }
        free(dir);
    }
    if (!any && !have_skills) { yc_buf_free(&b); return; }   /* none, and there were none: nothing on disk to change */
    have_skills = any;
    if (!any) links_ready = false;
    link_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->dir = yc_plugins_path("agent");
    j->want = b.len ? yc_buf_take(&b) : yc_strdup("");
    yc_buf_free(&b);
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_VISIBLE, .flags = YC_TASK_KEEP, .serial = "plugins:skills" }, link_work, link_after, j);
}

/* the folder a session gets them from (Claude's --plugin-dir; its "skills" for Codex), NULL none. A role that names the
 * skills it has gets only those */
char *yc_plugins_skills(const yc_thread *t) {
    return links_ready && !yc_role_skills_listed(t) ? yc_plugins_path("agent") : NULL;
}

const char *yc_plugins_skill_list(const yc_thread *t) { return links_ready && !yc_role_skills_listed(t) ? skill_list : NULL; }

static bool gather(bool content) {   /* true: some kind's files changed */
    bool any = false;
    for (int kind = 0; kind < YC_PLUG_KINDS; kind++) {
        yc_buf b = { 0 };
        for (int i = 0; i < np; i++) {
            if (!P[i]->enabled) continue;
            char *dir = yc_plugin_dir(P[i]);
            for (int k = 0; k < P[i]->def.nfiles[kind]; k++) {
                char *line = yc_printf("%s/%s\t%s: %s\n", dir, P[i]->def.files[kind][k], P[i]->def.id, yc_basename(P[i]->def.files[kind][k]));
                yc_buf_puts(&b, line);
                free(line);
            }
            free(dir);
        }
        char *now = b.len ? yc_buf_take(&b) : yc_strdup("");
        yc_buf_free(&b);
        uv_mutex_lock(&lock);
        char *was = files[kind];
        files[kind] = now;
        uv_mutex_unlock(&lock);
        bool changed = strcmp(was ? was : "", now) || (content && *now);
        free(was);
        if (!changed) continue;
        any = true;
        if (kind == YC_PLUG_THEME) yc_res_invalidate_kind(RK_THEMES);
        else if (kind == YC_PLUG_SYNTAX) yc_syntaxes_changed();
        else if (kind == YC_PLUG_LANGUAGE) yc_res_invalidate_kind(RK_LANGPACKS);
        else gather_skills();
    }
    gather_servers();
    yc_programs_sync();
    return any;
}

/* ---- the folders used where they are: watched, read again ---- */

typedef struct { uv_fs_event_t h; char id[YC_PLUG_ID_MAX + 1]; char *dir; } folder_watch;
static folder_watch *W[WATCHES];
static int nw;
static uv_timer_t settle;
static bool settle_on;
static char dirty[WATCHES][YC_PLUG_ID_MAX + 1];
static int ndirty;

typedef struct { char *id, *dir; yc_plug def; const char *why; char at[80]; bool ok; char colors[3][8]; } read_job;

static void read_work(void *u) {
    read_job *j = u;
    char *file = yc_printf("%s/" YC_PLUG_FILE, j->dir);
    size_t n = 0;
    char *text = yc_read_file(file, YC_PLUG_FILE_MAX, &n);
    free(file);
    if (!text) { j->why = "core-plugin-no-file"; return; }
    j->ok = yc_plug_parse(text, n, YC_PLUGIN_PLATFORM, &j->def, &j->why, j->at);
    free(text);
    if (j->ok) yc_plugin_colors(j->dir, &j->def, j->colors);
}

static void read_after(void *u, bool ran) {
    read_job *j = u;
    yc_plugin *p = yc_plugin_find(j->id);
    if (ran && p && p->from == YC_PLUGIN_FOLDER && !strcmp(p->where, j->dir)) {
        if (j->ok && strcmp(j->def.id, p->def.id)) { j->ok = false; j->why = "core-plugin-id-changed"; }
        free(p->bad);
        p->bad = NULL;
        if (j->ok) {   /* (its author's own folder: what it can do now is agreed to by writing it) */
            yc_plug_free(&p->def);
            p->def = j->def;
            memset(&j->def, 0, sizeof j->def);
            memcpy(p->colors, j->colors, sizeof p->colors);
        } else p->bad = yc_t(j->why ? j->why : "core-plugin-bad-json", j->at, NULL);
        yc_plugins_changed(true);
    }
    yc_plug_free(&j->def);
    free(j->id); free(j->dir); free(j);
}

static void read_again(const char *id) {
    yc_plugin *p = yc_plugin_find(id);
    if (!p || p->from != YC_PLUGIN_FOLDER) return;
    read_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->id = yc_strdup(id);
    j->dir = yc_strdup(p->where);
    char key[YC_PLUG_ID_MAX + 16];
    yc_snprintf(key, sizeof key, "plugin:%s", id);
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_VISIBLE, .key = key }, read_work, read_after, j);
}

static void settled(uv_timer_t *t) {
    (void)t;
    int n = ndirty;
    ndirty = 0;
    for (int i = 0; i < n; i++) read_again(dirty[i]);
}

static void on_event(uv_fs_event_t *h, const char *name, int events, int status) {
    (void)name; (void)events; (void)status;
    folder_watch *w = h->data;
    bool there = false;
    for (int i = 0; i < ndirty && !there; i++) there = !strcmp(dirty[i], w->id);
    if (!there && ndirty < WATCHES) yc_snprintf(dirty[ndirty++], sizeof dirty[0], "%s", w->id);
    if (!settle_on) { uv_timer_init(&CORE.loop, &settle); uv_unref((uv_handle_t *)&settle); settle_on = true; }
    uv_timer_start(&settle, settled, WATCH_MS, 0);
}

static void watch_closed(uv_handle_t *h) { folder_watch *w = h->data; free(w->dir); free(w); }

static void watch_folders(void) {   /* those there now watched, the others not any more */
    for (int i = 0; i < nw;) {
        const yc_plugin *p = yc_plugin_find(W[i]->id);
        if (p && p->from == YC_PLUGIN_FOLDER && !strcmp(p->where, W[i]->dir)) { i++; continue; }
        uv_close((uv_handle_t *)&W[i]->h, watch_closed);
        W[i] = W[--nw];
    }
    for (int i = 0; i < np && nw < WATCHES; i++) {
        if (P[i]->from != YC_PLUGIN_FOLDER) continue;
        bool there = false;
        for (int k = 0; k < nw && !there; k++) there = !strcmp(W[k]->id, P[i]->def.id);
        if (there) continue;
        folder_watch *w = calloc(1, sizeof *w);
        if (!w) abort();
        w->h.data = w;
        w->dir = yc_strdup(P[i]->where);
        yc_snprintf(w->id, sizeof w->id, "%s", P[i]->def.id);
        uv_fs_event_init(&CORE.loop, &w->h);
        uv_unref((uv_handle_t *)&w->h);
#ifdef __linux__
        unsigned flags = 0;   /* (only the folder itself: its description saved again reads the rest) */
#else
        unsigned flags = UV_FS_EVENT_RECURSIVE;
#endif
        if (uv_fs_event_start(&w->h, on_event, w->dir, flags) == 0) W[nw++] = w;
        else uv_close((uv_handle_t *)&w->h, watch_closed);
    }
}

/* ---- changes ---- */

void yc_plugins_told(void) { yc_res_invalidate((yc_rkey){ RK_PLUGINS, 0, 0, NULL }); }

void yc_plugins_changed(bool content) {
    save();
    gather(content);
    watch_folders();
    yc_plugins_told();
}

void yc_plugins_load(void) {   /* at start, before the loop runs: one file */
    if (!CORE.data_dir) return;
    if (!lock_made) { uv_mutex_init(&lock); lock_made = true; }
    char *path = yc_plugins_path("state.json");
    size_t n = 0;
    char *text = yc_read_file(path, STATE_MAX, &n);
    yyjson_doc *d = text ? yyjson_read(text, n, 0) : NULL;
    yyjson_val *list = yyjson_obj_get(yyjson_doc_get_root(d), "plugins"), *o;
    size_t i, max;
    yyjson_arr_foreach(list, i, max, o) {
        yc_plugin *p = np < YC_PLUGINS_MAX && yyjson_is_obj(o) ? read_one(o) : NULL;
        if (p) yc_plugin_put(p);
    }
    yyjson_doc_free(d);
    free(text);
    free(path);
    have_skills = true;   /* (what an earlier run linked: looked at once) */
    bool folders = false;
    for (int k = 0; k < np && !folders; k++) folders = P[k]->from == YC_PLUGIN_FOLDER;
    if (!np) have_skills = false;
    gather(false);
    if (folders) {
        watch_folders();
        for (int k = 0; k < np; k++) if (P[k]->from == YC_PLUGIN_FOLDER) read_again(P[k]->def.id);   /* changed while RCode was not running */
    }
    yc_plugins_sweep();
}

void yc_plugins_stop(void) {
    for (int i = 0; i < nw; i++) uv_close((uv_handle_t *)&W[i]->h, watch_closed);
    nw = 0;
    if (settle_on) { uv_close((uv_handle_t *)&settle, NULL); settle_on = false; }
    yc_market_stop();
    yc_programs_stop();
    yc_progapi_stop();
}

/* ---- RK_PLUGINS, RK_LANGPACKS ---- */

#if defined(_WIN32) && !defined(RCODE_HOST_ONLY)
/* on Windows the toolbox comes with RCode: a plugin with a description of its own (packaging/windows/toolbox.json), listed
 * first, turned off as any other (the setting "plugins.toolbox"), never removed */
extern const unsigned char yc_toolbox_plugin[];
extern const size_t yc_toolbox_plugin_size;
static void toolbox_row(yyjson_mut_doc *d, yyjson_mut_val *arr) {
    yyjson_doc *def = yyjson_read((const char *)yc_toolbox_plugin, yc_toolbox_plugin_size, 0);
    yyjson_mut_val *o = yyjson_val_mut_copy(d, yyjson_doc_get_root(def));
    yyjson_doc_free(def);
    if (!o) return;
    yyjson_mut_arr_append(arr, o);
    yyjson_mut_obj_add_str(d, o, "version", "");
    yyjson_mut_obj_add_str(d, o, "from", "builtin");
    yyjson_mut_obj_add_bool(d, o, "official", true);
    yyjson_mut_obj_add_bool(d, o, "enabled", yc_setting_bool("plugins.toolbox", true));
}
#else
static void toolbox_row(yyjson_mut_doc *d, yyjson_mut_val *arr) { (void)d; (void)arr; }
#endif

char *yc_res_plugins_now(yc_rkey key, size_t *n, char **err) {
    (void)key; (void)err;
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = yyjson_mut_obj(d), *arr = yyjson_mut_arr(d), *busy = yyjson_mut_arr(d), *market = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, root);
    toolbox_row(d, arr);
    for (int i = 0; i < np; i++) {
        const yc_plugin *p = P[i];
        yyjson_doc *def = yyjson_read(p->def.json, strlen(p->def.json), 0);
        yyjson_mut_val *o = yyjson_val_mut_copy(d, yyjson_doc_get_root(def));
        yyjson_doc_free(def);
        if (!o) continue;
        yyjson_mut_arr_append(arr, o);
        yyjson_mut_obj_add_bool(d, o, "enabled", p->enabled);
        yyjson_mut_obj_add_str(d, o, "from", YC_PLUGIN_FROM[p->from]);
        yyjson_mut_obj_add_strcpy(d, o, "where", p->where);
        char *dir = yc_plugin_dir(p);
        yyjson_mut_obj_add_strcpy(d, o, "folder", dir);
        free(dir);
        char *rights = p->from == YC_PLUGIN_FOLDER ? yc_plug_rights(&p->def, 0) : yc_strdup(p->rights);
        yyjson_mut_obj_add_strcpy(d, o, "rights", rights);
        free(rights);
        if (p->colors[0][0]) {
            yyjson_mut_val *c = yyjson_mut_obj_add_arr(d, o, "colors");
            for (int k = 0; k < 3; k++) yyjson_mut_arr_add_strcpy(d, c, p->colors[k]);
        }
        if (p->prev_version) yyjson_mut_obj_add_strcpy(d, o, "previous", p->prev_version);
        if (p->bad) yyjson_mut_obj_add_strcpy(d, o, "bad", p->bad);
        if (yc_market_newer(p)) {
            const yc_plug_offer *x = yc_market_offer(p->def.id);
            yyjson_mut_obj_add_strcpy(d, o, "update", x->version);
            yyjson_mut_obj_add_bool(d, o, "asks", yc_plug_rights_grew(p->rights, x->rights));
        }
        yyjson_mut_obj_remove_key(o, "program");   /* (what it runs is in "rights"; this is how it goes) */
        yc_program_state(d, o, p->def.id);
        yyjson_mut_obj_add_bool(d, o, "busy", yc_plugin_busy(p->def.id));
    }
    yyjson_mut_obj_add_val(d, root, "plugins", arr);
    yc_plugin_busy_list(d, busy);
    yyjson_mut_obj_add_val(d, root, "busy", busy);
    yc_market_state(d, market);
    yyjson_mut_obj_add_val(d, root, "market", market);
    char *s = yyjson_mut_write(d, 0, n);
    yyjson_mut_doc_free(d);
    if (!s) { s = yc_strdup("{}"); *n = 2; }
    return s;
}

/* a file's top-level "tag" and "name" (the pool); false not a language file */
static bool pack_head(const char *text, size_t n, char tag[16], char *name, size_t cap) {
    yyjson_doc *d = yyjson_read(text, n, 0);
    yyjson_val *o = yyjson_doc_get_root(d);
    const char *t = yyjson_get_str(yyjson_obj_get(o, "tag")), *nm = yyjson_get_str(yyjson_obj_get(o, "name"));
    bool ok = t && *t && strlen(t) < 16 && !strpbrk(t, "\t\n") && nm && *nm;
    if (ok) { yc_snprintf(tag, 16, "%s", t); yc_clean_line(name, cap, nm, strlen(nm), cap - 1); }
    yyjson_doc_free(d);
    return ok;
}

char *yc_res_langpacks(const char *root, yc_rkey key, const char *extra, size_t *n, char **err) {
    (void)root; (void)extra; (void)err;
    char *list = yc_plugins_files(YC_PLUG_LANGUAGE), path[2048], label[300], *found = NULL;
    size_t nfound = 0;
    yc_buf b = { 0 };
    for (const char *p = list; !found && yc_plugins_file_next(&p, path, sizeof path, label, sizeof label);) {
        size_t len = 0;
        char tag[16], name[128], *text = yc_read_file(path, PACK_MAX, &len);
        if (text && pack_head(text, len, tag, name, sizeof name)) {
            if (key.path && *key.path) {
                if (!strcmp(key.path, tag)) { found = text; nfound = len; text = NULL; }
            } else {
                char *line = yc_printf("%s\t%s\t%s\n", tag, name, label);
                yc_buf_puts(&b, line);
                free(line);
            }
        }
        free(text);
    }
    free(list);
    if (found) { *n = nfound; return found; }
    *n = b.len;
    return b.len ? yc_buf_take(&b) : yc_strdup("");
}

/* ---- on, off ---- */

void yc_plugin_enable(const char *id, bool on) {
    yc_plugin *p = yc_plugin_find(id);
    if (!p || p->enabled == on) return;
    p->enabled = on;
    yc_plugins_changed(false);
}
