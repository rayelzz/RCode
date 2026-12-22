/* A plugin fetched, checked, agreed to and put in place (CMD_PLUGIN; plugins.h).
 *
 *   get      on the pool, into <data>/plugins/tmp/<token>: the marketplace's package (its size and SHA-256 those of the signed
 *            index), a .zip, or a GitHub repository (git clone --depth 1); a folder is used where it is. Then looked through:
 *            its description read, no links in it, not too large, every file it names there, what it can do worked out
 *   agree    one that only changes looks, or an update that can do nothing new, goes on; else EV_PLUGIN_STAGED to who asked,
 *            and CONFIRM or DISCARD (the staged ones in memory: a restart forgets them, and the sweep takes their files)
 *   put      its folder renamed to store/<owner>.<name>/<version>-<token>, then state.json says so (store.c): until that is
 *            written the version before is the one there is
 * Removing one takes it off state.json first, then its files. A folder used where it is is never deleted. */
#include "core/core_internal.h"
#include "core/plugin/plugins.h"
#include "core/res.h"
#include "core/sched.h"
#include "base/sha256.h"
#include "os/proc.h"
#ifdef _WIN32
#include "os/win32.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <uv.h>
#include <yyjson.h>

#ifndef YCODE_VERSION_TEXT
#define YCODE_VERSION_TEXT "0.0.0-dev"
#endif
#ifdef __APPLE__
#define CURL "/usr/bin/curl"
#define TAR "/usr/bin/tar"
#else
#define CURL "curl"
#define TAR "tar"
#endif

#define GETS 8                        /* fetched at once, and staged at once: past it refused (the oldest staged one goes) */
#define GET_SECONDS 150.0             /* a download or a clone */
#define PACKAGE_MAX (32LL << 20)      /* a package's bytes */
#define DEPTH_MAX 16

typedef struct {
    int from;
    char *where;                      /* the address, the path, or the marketplace's URL */
    char *id;                         /* the plugin it has to be; NULL any */
    char *url, *ref, *sub;            /* GitHub's */
    char sha256[65], *offered;        /* the marketplace's: the package's, what the index says it can do */
    int64_t size;
    bool update, on_its_own;
    char token[24];
    char *tmp, *dir;                  /* tmp NULL: a folder used where it is */
    yc_plug def;
    char *rights, colors[3][8];
    int scripts, nfiles;
    int64_t bytes;
    char *err;                        /* a message */
    char *folder;                     /* put: inside store/ */
    bool agreed;
    bool held;                        /* waits for the sweep at start to end; asker: whose it is */
    uint32_t asker;
} job;

static job *A[GETS], *S[GETS];        /* under way; waiting for an answer */
static int na, ns;
static uint32_t serial;
static bool sweeping;                 /* what is in tmp/ and store/ is looked through (at start): nothing new is made there meanwhile */

static void job_free(job *j) {
    if (!j) return;
    free(j->where); free(j->id); free(j->url); free(j->ref); free(j->sub); free(j->offered); free(j->tmp); free(j->dir);
    free(j->rights); free(j->err); free(j->folder);
    yc_plug_free(&j->def);
    free(j);
}

static const char *subject(const job *j) { return j->id ? j->id : j->def.id[0] ? j->def.id : j->where; }

bool yc_plugin_busy(const char *id) {
    for (int i = 0; i < na; i++) if (!strcmp(subject(A[i]), id)) return true;
    return false;
}

void yc_plugin_busy_list(void *doc, void *arr) {
    for (int i = 0; i < na; i++) yyjson_mut_arr_add_strcpy(doc, arr, subject(A[i]));
}

/* ---- files, on the pool ---- */

void yc_plugin_rmtree(const char *path) {
    uv_fs_t st;
    bool dir = uv_fs_lstat(NULL, &st, path, NULL) == 0 && (st.statbuf.st_mode & 0170000) == 0040000;
    uv_fs_req_cleanup(&st);
    uv_fs_t r;
    if (!dir) { uv_fs_unlink(NULL, &r, path, NULL); uv_fs_req_cleanup(&r); return; }   /* (a link: itself, not what it points at) */
    uv_fs_t req;
    if (uv_fs_scandir(NULL, &req, path, 0, NULL) >= 0) {
        uv_dirent_t e;
        while (uv_fs_scandir_next(&req, &e) != UV_EOF) {
            char *p = yc_printf("%s/%s", path, e.name);
            yc_plugin_rmtree(p);
            free(p);
        }
    }
    uv_fs_req_cleanup(&req);
    uv_fs_rmdir(NULL, &r, path, NULL);
    uv_fs_req_cleanup(&r);
}

static void rm_work(void *u) { yc_plugin_rmtree(u); }
static void rm_after(void *u, bool ran) { (void)ran; free(u); }
void yc_plugin_rm_later(char *path) {   /* taken */
    if (path) yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_BACKGROUND, .flags = YC_TASK_KEEP }, rm_work, rm_after, path);
}

static bool script_name(const char *name, uint64_t mode) {
    static const char *const ENDS[] = { ".sh", ".bash", ".zsh", ".py", ".js", ".mjs", ".ts", ".rb", ".pl", ".ps1", ".bat", ".cmd", ".exe" };
    const char *dot = strrchr(name, '.');
    for (size_t i = 0; dot && i < sizeof ENDS / sizeof ENDS[0]; i++) if (!strcasecmp(dot, ENDS[i])) return true;
    return (mode & 0111) != 0;
}

/* everything in dir counted; false (a message in j->err) on a link, a device, too much. scripts: counted when wanted */
static bool walk(job *j, const char *dir, int depth, bool scripts) {
    uv_fs_t req;
    if (depth > DEPTH_MAX) { j->err = yc_strdup(YC_T("core-plugin-too-large")); return false; }
    if (uv_fs_scandir(NULL, &req, dir, 0, NULL) < 0) { uv_fs_req_cleanup(&req); return true; }
    uv_dirent_t e;
    bool ok = true;
    while (ok && uv_fs_scandir_next(&req, &e) != UV_EOF) {
        if (!strcmp(e.name, ".git")) continue;
        char *p = yc_printf("%s/%s", dir, e.name);
        uv_fs_t st;
        if (uv_fs_lstat(NULL, &st, p, NULL) == 0) {
            uint64_t type = st.statbuf.st_mode & 0170000;
            if (type == 0040000) ok = walk(j, p, depth + 1, scripts);
            else if (type != 0100000) { j->err = yc_t("core-plugin-link", e.name, NULL); ok = false; }
            else if (scripts) j->scripts += script_name(e.name, st.statbuf.st_mode);
            else {
                j->nfiles++;
                j->bytes += (int64_t)st.statbuf.st_size;
                if (j->nfiles > YC_PLUGIN_FILES || j->bytes > (int64_t)YC_PLUGIN_BYTES) { j->err = yc_strdup(YC_T("core-plugin-too-large")); ok = false; }
            }
        }
        uv_fs_req_cleanup(&st);
        free(p);
    }
    uv_fs_req_cleanup(&req);
    return ok;
}

static bool has_file(const char *dir, const char *rel) {
    char *p = yc_printf("%s/%s", dir, rel);
    uv_fs_t st;
    bool ok = uv_fs_lstat(NULL, &st, p, NULL) == 0 && (st.statbuf.st_mode & 0170000) == 0100000;
    uv_fs_req_cleanup(&st);
    free(p);
    return ok;
}

/* its first theme's frame, accent and text, for its tile on the page */
void yc_plugin_colors(const char *dir, const yc_plug *def, char colors[3][8]) {
    static const char *const KEYS[3][2] = { { "frame", "card" }, { "accent", "accent_fill" }, { "text", "text" } };
    memset(colors, 0, 3 * 8);
    if (!def->nfiles[YC_PLUG_THEME]) return;
    char *p = yc_printf("%s/%s", dir, def->files[YC_PLUG_THEME][0]);
    size_t n = 0;
    char *text = yc_read_file(p, 64u << 10, &n);
    free(p);
    yyjson_doc *d = text ? yyjson_read_opts(text, n, YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS, NULL, NULL) : NULL;
    int got = 0;
    for (int i = 0; i < 3; i++) for (int k = 0; k < 2; k++) {
        const char *c = yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(d), KEYS[i][k]));
        if (!c || strlen(c) != 7 || c[0] != '#' || strspn(c + 1, "0123456789abcdefABCDEF") != 6) continue;
        memcpy(colors[i], c, 8);
        got++;
        break;
    }
    if (got != 3) memset(colors, 0, 3 * 8);
    yyjson_doc_free(d);
    free(text);
}

static bool sha_ok(const char *path, int64_t size, const char *want) {
#ifdef _WIN32
    wchar_t *wide = yc_wide(path);
    FILE *f = wide ? _wfopen(wide, L"rb") : NULL;
    free(wide);
#else
    FILE *f = fopen(path, "rb");
#endif
    if (!f) return false;
    yc_sha256 s;
    yc_sha256_init(&s);
    unsigned char buf[32 * 1024], h[32];
    int64_t total = 0;
    for (size_t got; total <= size && (got = fread(buf, 1, sizeof buf, f)) > 0; total += (int64_t)got) yc_sha256_add(&s, buf, got);
    fclose(f);
    char hex[65];
    yc_sha256_done(&s, h);
    yc_hex(h, 32, hex);
    return total == size && !strcmp(hex, want);
}

static bool unzip(const char *zip, const char *to) {   /* (what comes out is walked after: no links, not too large) */
    yc_mkdirs(to);
#ifdef __linux__
    char *argv[] = { "unzip", "-qq", (char *)zip, "-d", (char *)to, NULL };
#else
    char *argv[] = { TAR, "-xf", (char *)zip, "-C", (char *)to, NULL };   /* bsdtar: .zip too; it keeps what it writes inside */
#endif
    return yc_run(NULL, argv, NULL, NULL, 0) == 0;
}

/* where its description is: at the top, or in the one folder there (a repository's .zip, a folder compressed) */
static char *root_of(char *dir) {   /* taken */
    if (has_file(dir, YC_PLUG_FILE)) return dir;
    uv_fs_t req;
    char *only = NULL;
    int n = 0;
    if (uv_fs_scandir(NULL, &req, dir, 0, NULL) >= 0) {
        uv_dirent_t e;
        while (uv_fs_scandir_next(&req, &e) != UV_EOF) {
            if (e.name[0] == '.' || !strcmp(e.name, "__MACOSX")) continue;
            n++;
            free(only);
            only = yc_printf("%s/%s", dir, e.name);
        }
    }
    uv_fs_req_cleanup(&req);
    if (n == 1 && has_file(only, YC_PLUG_FILE)) { free(dir); return only; }
    free(only);
    return dir;
}

static bool fetch(job *j) {
    if (j->from == YC_PLUGIN_FOLDER) { j->dir = yc_strdup(j->where); return true; }
    char *out = yc_printf("%s/x", j->tmp), *zip = yc_printf("%s/p.zip", j->tmp);
    bool ok = false;
    if (!yc_mkdirs(j->tmp)) j->err = yc_strdup(YC_T("core-plugin-save-failed"));
    else if (j->from == YC_PLUGIN_MARKET) {
        char size[32];
        yc_snprintf(size, sizeof size, "%lld", (long long)j->size);
        const char *ca = yc_market_ca();
        char *argv[] = { CURL, "-q", "-fsSL", "--proto", "=https", "--proto-redir", "=https", "--retry", "2", "--max-time", "120",
                         "--max-filesize", size, "-A", "rcode/" YCODE_VERSION_TEXT, "-o", zip, j->where, ca ? "--cacert" : NULL, (char *)ca, NULL };
        if (yc_run(NULL, argv, NULL, NULL, 0) != 0) j->err = yc_strdup(YC_T("core-plugin-unreachable"));
        else if (!sha_ok(zip, j->size, j->sha256)) j->err = yc_strdup(YC_T("core-plugin-not-signed"));
        else if (!unzip(zip, out)) j->err = yc_strdup(YC_T("core-plugin-bad-zip"));
        else ok = true;
        remove(zip);
    } else if (j->from == YC_PLUGIN_FILE) {
        ok = unzip(j->where, out);
        if (!ok) j->err = yc_strdup(YC_T("core-plugin-bad-zip"));
    } else {
        char *argv[] = { "git", "clone", "--depth", "1", "--quiet", "--no-tags", "-c", "core.symlinks=false", j->url, out, j->ref ? "--branch" : NULL, j->ref, NULL };
        ok = yc_run(NULL, argv, NULL, NULL, 0) == 0;
        if (!ok) j->err = yc_strdup(YC_T("core-plugin-clone-failed"));
        char *git = yc_printf("%s/.git", out);
        yc_plugin_rmtree(git);
        free(git);
    }
    free(zip);
    if (!ok) { free(out); return false; }
    j->dir = j->sub ? yc_printf("%s/%s", out, j->sub) : root_of(yc_strdup(out));
    free(out);
    return true;
}

static bool new_enough(const char *needs) {   /* (a build between versions counts as the one it leads to) */
    char mine[YC_VERSION_MAX + 1];
    yc_snprintf(mine, sizeof mine, "%.*s", (int)strcspn(YCODE_VERSION_TEXT, "-+"), YCODE_VERSION_TEXT);
    return !needs[0] || yc_version_cmp_text(mine, needs) >= 0;
}

static void look(job *j) {
    char *file = yc_printf("%s/" YC_PLUG_FILE, j->dir);
    size_t n = 0;
    char *text = yc_read_file(file, YC_PLUG_FILE_MAX, &n), at[80];
    free(file);
    const char *why = NULL;
    if (!text) { j->err = yc_strdup(YC_T("core-plugin-no-file")); return; }
    bool ok = yc_plug_parse(text, n, YC_PLUGIN_PLATFORM, &j->def, &why, at);
    free(text);
    if (!ok) { j->err = yc_t(why, at, NULL); return; }
    if (!new_enough(j->def.rcode)) { j->err = yc_t("core-plugin-old-rcode", j->def.rcode, NULL); return; }
    if (j->id && strcmp(j->id, j->def.id)) { j->err = yc_t("core-plugin-other-id", j->def.id, NULL); return; }
    if (j->from != YC_PLUGIN_FOLDER && !walk(j, j->dir, 0, false)) return;
    for (int kind = 0; kind < YC_PLUG_KINDS; kind++) for (int i = 0; i < j->def.nfiles[kind]; i++) {
        const char *rel = j->def.files[kind][i];
        char *md = kind == YC_PLUG_SKILL ? yc_printf("%s/SKILL.md", rel) : NULL;
        bool there = has_file(j->dir, md ? md : rel);
        if (there && md) {
            char *skill = yc_printf("%s/%s", j->dir, rel);
            there = walk(j, skill, 0, true);
            free(skill);
        }
        if (!there && !j->err) j->err = yc_t("core-plugin-missing", md ? md : rel, NULL);
        free(md);
        if (!there) return;
    }
    j->rights = yc_plug_rights(&j->def, j->scripts);
    yc_plugin_colors(j->dir, &j->def, j->colors);
    if (j->offered && yc_plug_rights_grew(j->offered, j->rights)) j->err = yc_strdup(YC_T("core-plugin-not-signed"));   /* it can do more than the index says */
}

static void get_work(void *u) {
    job *j = u;
    if (fetch(j)) look(j);
}

/* ---- put in place ---- */

static void put_work(void *u) {
    job *j = u;
    const char *sl = strchr(j->def.id, '/');
    char *box = yc_printf("%.*s.%s", (int)(sl - j->def.id), j->def.id, sl + 1), *store = yc_plugins_path("store");
    char *parent = yc_printf("%s/%s", store, box);
    j->folder = yc_printf("%s/%s-%s", box, j->def.version, j->token);
    char *to = yc_printf("%s/%s", store, j->folder);
    if (!yc_mkdirs(parent) || !yc_rename(j->dir, to)) j->err = yc_strdup(YC_T("core-plugin-save-failed"));
    free(to); free(parent); free(store); free(box);
}

static void adopt(job *j) {   /* on the loop: its files are in place */
    yc_plugin *old = yc_plugin_find(j->def.id), *p = calloc(1, sizeof *p);
    if (!p) abort();
    if (!old && yc_plugins_n() == YC_PLUGINS_MAX) {
        yc_toast(YC_T("core-plugin-too-many"), 2);
        free(p);
        return;
    }
    p->def = j->def;
    memset(&j->def, 0, sizeof j->def);
    p->from = j->from;
    p->where = yc_strdup(j->from == YC_PLUGIN_MARKET ? "" : j->where);
    p->folder = j->folder; j->folder = NULL;
    p->rights = j->rights; j->rights = NULL;
    memcpy(p->colors, j->colors, sizeof p->colors);
    p->enabled = !old || old->enabled;
    char *gone = NULL;
    if (old && old->folder && p->folder) {
        bool same = !strcmp(old->def.version, p->def.version);   /* the same version put in again: the one before stays the one before */
        gone = same ? old->folder : old->prev_folder;
        p->prev_folder = same ? old->prev_folder : old->folder;
        p->prev_version = same ? old->prev_version : yc_strdup(old->def.version);
        if (same) old->prev_version = NULL;
        old->folder = old->prev_folder = NULL;
    }
    yc_plugin_put(p);
    yc_plugins_changed(true);
    yc_moved_settled(p->def.id);
    if (gone) { char *rel = yc_printf("store/%s", gone); yc_plugin_rm_later(yc_plugins_path(rel)); free(rel); free(gone); }
}

static void active_drop(job *j) {
    for (int i = 0; i < na; i++) if (A[i] == j) { A[i] = A[--na]; return; }
}

static void put_after(void *u, bool ran) {
    job *j = u;
    active_drop(j);
    if (ran && !j->err) adopt(j);
    else yc_toast(j->err ? j->err : YC_T("core-plugin-save-failed"), 2);
    yc_plugin_rm_later(j->tmp);
    j->tmp = NULL;
    job_free(j);
    yc_plugins_told();
}

static void put(job *j) {
    if (!j->tmp) { active_drop(j); adopt(j); job_free(j); yc_plugins_told(); return; }   /* a folder used where it is */
    if (na < GETS) { active_drop(j); A[na++] = j; }
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_VISIBLE, .flags = YC_TASK_KEEP, .serial = "plugins:put" }, put_work, put_after, j);
}

/* ---- asked about ---- */

static void staged_drop(int i) {
    yc_plugin_rm_later(S[i]->tmp);
    S[i]->tmp = NULL;
    job_free(S[i]);
    S[i] = S[--ns];
}

static void stage(job *j, const yc_plugin *old, bool elsewhere) {
    if (ns == GETS) staged_drop(0);
    S[ns++] = j;
    yyjson_doc *def = yyjson_read(j->def.json, strlen(j->def.json), 0);
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = yyjson_val_mut_copy(d, yyjson_doc_get_root(def));
    yyjson_mut_doc_set_root(d, o);
    yyjson_mut_obj_add_str(d, o, "from", YC_PLUGIN_FROM[j->from]);
    yyjson_mut_obj_add_str(d, o, "where", j->from == YC_PLUGIN_MARKET ? "" : j->where);
    yyjson_mut_obj_add_str(d, o, "rights", j->rights);
    yyjson_mut_obj_add_int(d, o, "files", j->nfiles);
    yyjson_mut_obj_add_int(d, o, "bytes", j->bytes);
    if (old) { yyjson_mut_obj_add_str(d, o, "old", old->def.version); yyjson_mut_obj_add_str(d, o, "old_rights", old->rights); }
    yyjson_mut_obj_add_bool(d, o, "replaces", elsewhere);
    if (yc_moved_waiting() && !strcmp(j->def.id, YC_PLUGIN_TOOLBOX)) yyjson_mut_obj_add_str(d, o, "note", YC_T("core-toolbox-moved"));   /* (why it asks on its own) */
    yc_msg *m = yc_msg_new(EV_PLUGIN_STAGED);
    m->s1 = yc_strdup(j->token);
    m->s2 = yyjson_mut_write(d, 0, NULL);
    yyjson_mut_doc_free(d);
    yyjson_doc_free(def);
    yc_emit(m);
}

static void get_after(void *u, bool ran) {
    job *j = u;
    active_drop(j);
    const yc_plugin *old = ran && !j->err ? yc_plugin_find(j->def.id) : NULL;
    const char *said = NULL;
    int tone = 2;
    if (!ran) said = YC_T("core-plugin-unreachable");
    else if (j->err) said = j->err;
    else if (!old && yc_plugins_n() == YC_PLUGINS_MAX) said = YC_T("core-plugin-too-many");
    else if (j->update && old && yc_version_cmp_text(j->def.version, old->def.version) <= 0) { said = YC_T("core-plugin-latest"); tone = 0; }
    if (said) {
        if (!j->on_its_own) yc_toast(said, tone);
        else fprintf(stderr, "ycode plugins: %s: %s\n", subject(j), said[0] == '\x01' ? said + 1 : said);
        if (j->id) yc_moved_failed(j->id);
        yc_plugin_rm_later(j->tmp);
        j->tmp = NULL;
        job_free(j);
        yc_plugins_told();
        return;
    }
    /* asked: it can do something that was not agreed to, or it takes the place of one that came from elsewhere */
    bool elsewhere = old && (old->from != j->from || (j->from != YC_PLUGIN_MARKET && strcmp(old->where, j->where)));
    if (yc_plug_rights_grew(old && !elsewhere ? old->rights : "", j->rights) || elsewhere) {
        if (!j->on_its_own) stage(j, old, elsewhere);
        else { yc_plugin_rm_later(j->tmp); j->tmp = NULL; job_free(j); }   /* (the page says there is one, and asks) */
        yc_plugins_told();
        return;
    }
    put(j);
}

/* ---- the commands ---- */

static job *begin(int from, const char *where) {
    if (na >= GETS) { yc_toast(YC_T("core-plugin-busy"), 2); return NULL; }
    job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->from = from;
    j->where = yc_strdup(where);
    yc_snprintf(j->token, sizeof j->token, "%llx%x", (unsigned long long)((uint64_t)(yc_now() * 1000.0) & 0xffffffffffull), (unsigned)(++serial & 0xff));
    if (from != YC_PLUGIN_FOLDER) { char *rel = yc_printf("tmp/%s", j->token); j->tmp = yc_plugins_path(rel); free(rel); }
    A[na++] = j;
    return j;
}

static void go(job *j) {
    if (sweeping && j->tmp) { j->held = true; j->asker = yc_requester; yc_plugins_told(); return; }   /* (sweep_after) */
    int lane = j->from == YC_PLUGIN_MARKET || j->from == YC_PLUGIN_GITHUB ? YC_LANE_NET : YC_LANE_IO;
    yc_sched(&(yc_task_opts){ .lane = lane, .prio = j->on_its_own ? YC_PRIO_BACKGROUND : YC_PRIO_VISIBLE, .seconds = GET_SECONDS }, get_work, get_after, j);
    yc_plugins_told();
}

void yc_plugin_get(const char *id, bool on_its_own) {
    const yc_plug_offer *x = yc_market_offer(id);
    if (!x || !x->fits || x->size > PACKAGE_MAX) { if (!on_its_own) yc_toast(x && !x->fits ? YC_T("core-plugin-not-here") : YC_T("core-plugin-unreachable"), 2); return; }
    if (yc_plugin_busy(id)) return;
    job *j = begin(YC_PLUGIN_MARKET, x->url);
    if (!j) return;
    j->id = yc_strdup(id);
    j->size = x->size;
    yc_snprintf(j->sha256, sizeof j->sha256, "%s", x->sha256);
    j->offered = yc_strdup(x->rights);
    j->on_its_own = on_its_own;
    go(j);
}

static void add_github(const char *where, const char *id) {
    char url[300], ref[200], sub[YC_PLUG_PATH_MAX + 1];
    if (!yc_plug_github(where, url, sizeof url, ref, sizeof ref, sub, sizeof sub)) { yc_toast(YC_T("core-plugin-bad-source"), 2); return; }
    job *j = begin(YC_PLUGIN_GITHUB, where);
    if (!j) return;
    j->url = yc_strdup(url);
    j->ref = ref[0] ? yc_strdup(ref) : NULL;
    j->sub = sub[0] ? yc_strdup(sub) : NULL;
    j->id = yc_strdup(id);
    j->update = id != NULL;
    go(j);
}

static void add(const char *where, bool in_place) {
    if (!where || !*where) return;
    char *path = yc_path_fwd_dup(where);
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/') path[--n] = 0;
    bool zip = n > 4 && !strcasecmp(path + n - 4, ".zip");
    if (!yc_path_absolute(path)) add_github(where, NULL);
    else if (!zip && !in_place) yc_toast(YC_T("core-plugin-bad-source"), 2);
    else {
        job *j = begin(zip ? YC_PLUGIN_FILE : YC_PLUGIN_FOLDER, path);
        if (j) go(j);
    }
    free(path);
}

static void remove_one(const char *id, bool data) {
    yc_plugin *p = yc_plugin_find(id);
    if (!p || yc_plugin_busy(id)) return;
    char *box = NULL, *gone = yc_strdup(id);
    if (p->folder) box = yc_printf("store/%.*s", (int)strcspn(p->folder, "/"), p->folder);
    yc_plugin_drop(p);
    yc_plugins_changed(false);   /* (its program told to end) */
    if (data) yc_program_forget(gone);
    free(gone);
    if (box) yc_plugin_rm_later(yc_plugins_path(box));   /* (one used where it is: its folder is its author's) */
    free(box);
}

/* back to the version before: its description read from its folder, then the two change places */
typedef struct { char *id, *folder, *dir; yc_plug def; char colors[3][8], *rights; bool ok; } back_job;

static void back_work(void *u) {
    back_job *j = u;
    job look_at = { .from = YC_PLUGIN_MARKET, .dir = j->dir, .id = j->id };   /* looked through as when it came */
    look(&look_at);
    j->ok = !look_at.err;
    j->def = look_at.def;
    j->rights = look_at.rights;
    memcpy(j->colors, look_at.colors, sizeof j->colors);
    free(look_at.err);
}

static void back_after(void *u, bool ran) {
    back_job *j = u;
    yc_plugin *old = yc_plugin_find(j->id);
    if (ran && j->ok && old && old->prev_folder && !strcmp(old->prev_folder, j->folder)) {
        yc_plugin *p = calloc(1, sizeof *p);
        if (!p) abort();
        p->def = j->def;
        memset(&j->def, 0, sizeof j->def);
        p->from = old->from;
        p->where = yc_strdup(old->where);
        p->folder = old->prev_folder; old->prev_folder = NULL;
        p->rights = j->rights; j->rights = NULL;
        p->prev_folder = old->folder; old->folder = NULL;
        p->prev_version = yc_strdup(old->def.version);
        p->hold = yc_strdup(old->def.version);
        p->enabled = old->enabled;
        memcpy(p->colors, j->colors, sizeof p->colors);
        yc_plugin_put(p);
        yc_plugins_changed(true);
    } else yc_toast(YC_T("core-plugin-no-previous"), 2);
    yc_plug_free(&j->def);
    free(j->rights); free(j->id); free(j->folder); free(j->dir); free(j);
}

static void back(const char *id) {
    const yc_plugin *p = yc_plugin_find(id);
    if (!p || !p->prev_folder || yc_plugin_busy(id)) return;
    back_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->id = yc_strdup(id);
    j->folder = yc_strdup(p->prev_folder);
    char *rel = yc_printf("store/%s", p->prev_folder);
    j->dir = yc_plugins_path(rel);
    free(rel);
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_VISIBLE, .flags = YC_TASK_KEEP, .serial = "plugins:put" }, back_work, back_after, j);
}

static void update(const char *id) {
    for (int i = 0; i < yc_plugins_n(); i++) {
        const yc_plugin *p = yc_plugin_nth(i);
        if (id && *id && strcmp(p->def.id, id)) continue;
        if (yc_market_newer(p)) yc_plugin_get(p->def.id, false);
        else if (id && *id && p->from == YC_PLUGIN_GITHUB && !yc_plugin_busy(id)) add_github(p->where, id);
    }
}

/* ---- one of the person's own: a theme to start from, and how plugins are written, for an agent to read ---- */

static const char MANIFEST[] =
    "{\n"
    "  \"schema\": 1,\n"
    "  \"id\": \"local/%s\",\n"
    "  \"version\": \"0.1.0\",\n"
    "  \"name\": \"%s\",\n"
    "  \"description\": \"\",\n"
    "  \"contributes\": {\n"
    "    \"themes\": [\"themes/%s.json\"]\n"
    "  }\n"
    "}\n";
static const char THEME[] =
    "{\n"
    "  \"id\": \"%s\",\n"
    "  \"name\": \"%s\",\n"
    "  \"dark\": true,\n"
    "  \"base\": \"night\",\n"
    "  \"accent\": \"#7AA2F7\",\n"
    "  \"accent_fill\": \"#3D6FC4\",\n"
    "  \"frame\": \"#15171C\",\n"
    "  \"card\": \"#1B1E24\",\n"
    "  \"text\": \"#D4D8DF\"\n"
    "}\n";
static const char GUIDE[] =
    "# RCode plugin\n\n"
    "This folder is an RCode plugin. RCode uses it where it is: a saved change takes effect at once.\n\n"
    "`rcode-plugin.json` says what it is and what it brings, each path inside this folder:\n\n"
    "- `themes`: `.json` files. `id`, `name`, `dark`, `base` (`night` or `day`), then colors to change (`frame`, `card`, `popup`,\n"
    "  `text`, `accent`, `accent_fill`), `syntax`, `tokens` and `git`.\n"
    "- `syntaxes`: `.json` files, a language's highlighting: `id`, `name`, `base`, `extensions`, `keywords`, `line_comments`...\n"
    "- `languages`: `.json` files, the interface in another language: `tag` (`ja-JP`), `name`, `messages` (id: text).\n"
    "- `skills`: folders with a `SKILL.md`, given to every agent RCode runs.\n"
    "- `mcpServers`: tools for the agents: `{\"name\", \"command\", \"args\", \"env\"}` or `{\"name\", \"url\", \"headers\"}`.\n"
    "  `${pluginDir}` is this folder, `${NAME}` a variable of the login shell.\n"
    "- `commands` and `panels`: `{\"id\", \"title\", \"icon\"}`, done and shown by the plugin's own `program` (beside\n"
    "  `contributes`: `{\"command\", \"args\"}`), an MCP server over stdin and stdout.\n\n"
    "The whole format, and how to publish it: https://github.com/rayelzz/rcode-plugins\n";

typedef struct { char *name, *dir; } new_job;

static void new_work(void *u) {
    new_job *j = u;
    char slug[41] = "";
    size_t n = 0;
    for (const char *p = j->name; *p && n < 40; p++) {   /* its folder and id: what is left of the name in a-z, 0-9, "-" */
        char c = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) slug[n++] = c;
        else if (n && slug[n - 1] != '-') slug[n++] = '-';
    }
    while (n && slug[n - 1] == '-') n--;
    slug[n] = 0;
    if (!n) strcpy(slug, "my-plugin");
    char *mine = yc_plugins_path("mine");
    for (int k = 1; k < 100 && !j->dir; k++) {
        char id[48];
        yc_snprintf(id, sizeof id, k == 1 ? "%s" : "%s-%d", slug, k);
        char *dir = yc_printf("%s/%s", mine, id), *themes = yc_printf("%s/themes", dir);
        if (!yc_file_exists(dir) && yc_mkdirs(themes)) {
            yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);   /* the name as JSON has it */
            char shown[200];
            yc_clean_line(shown, sizeof shown, *j->name ? j->name : id, strlen(*j->name ? j->name : id), 160);
            yyjson_mut_doc_set_root(d, yyjson_mut_strcpy(d, shown));
            char *quoted = yyjson_mut_write(d, 0, NULL);
            yyjson_mut_doc_free(d);
            size_t ql = quoted ? strlen(quoted) : 0;
            char *bare = ql > 2 ? yc_strndup(quoted + 1, ql - 2) : yc_strdup(id);
            char *file = yc_printf("%s/" YC_PLUG_FILE, dir), *text = yc_printf(MANIFEST, id, bare, id);
            char *tfile = yc_printf("%s/%s.json", themes, id), *ttext = yc_printf(THEME, id, bare), *guide = yc_printf("%s/AGENTS.md", dir);
            if (yc_write_atomic(tfile, ttext, strlen(ttext)) && yc_write_atomic(guide, GUIDE, sizeof GUIDE - 1) && yc_write_atomic(file, text, strlen(text))) j->dir = yc_strdup(dir);
            free(quoted); free(bare); free(file); free(text); free(tfile); free(ttext); free(guide);
            if (!j->dir) k = 100;
        }
        free(dir); free(themes);
    }
    free(mine);
}

static void new_after(void *u, bool ran) {
    new_job *j = u;
    if (ran && j->dir) add(j->dir, true);
    else yc_toast(YC_T("core-plugin-save-failed"), 2);
    free(j->name); free(j->dir); free(j);
}

void yc_plugin_cmd(const yc_msg *m) {
    const char *s = m->s1 ? m->s1 : "";
    switch (m->i1) {
    case YC_PLUGIN_ADD: add(s, m->i2 != 0); break;
    case YC_PLUGIN_INSTALL: yc_plugin_get(s, false); break;
    case YC_PLUGIN_CONFIRM: case YC_PLUGIN_DISCARD:
        for (int i = 0; i < ns; i++) {
            if (strcmp(S[i]->token, s)) continue;
            if (m->i1 == YC_PLUGIN_DISCARD) { yc_moved_settled(S[i]->def.id); staged_drop(i); break; }
            job *j = S[i];
            S[i] = S[--ns];
            put(j);
            yc_plugins_told();
            break;
        }
        break;
    case YC_PLUGIN_ENABLE:
#ifdef _WIN32
        if (!strcmp(s, YC_PLUGIN_TOOLBOX)) { yc_settings_set("plugins.toolbox", m->i2 ? "true" : "false", 0); break; }
#endif
        yc_plugin_enable(s, m->i2 != 0);
        break;
    case YC_PLUGIN_REMOVE: remove_one(s, m->i2 != 0); break;
    case YC_PLUGIN_UPDATE: update(s); break;
    case YC_PLUGIN_ROLLBACK: back(s); break;
    case YC_PLUGIN_REFRESH: yc_market_refresh(true); break;
    case YC_PLUGIN_RUN: yc_program_run(m); break;
    case YC_PLUGIN_RESTART: yc_program_restart(s); break;
    case YC_PLUGIN_RECEIVED: yc_progapi_received(m->from, m->ver); break;
    case YC_PLUGIN_SELECTED: yc_program_selected(m->s2); break;
    case YC_PLUGIN_NEW: {
        new_job *j = calloc(1, sizeof *j);
        if (!j) abort();
        j->name = yc_strdup(s);
        yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_VISIBLE, .flags = YC_TASK_KEEP }, new_work, new_after, j);
        break;
    }
    default: break;
    }
}

/* ---- at start ---- */

typedef struct { char *root, *used; } sweep_job;   /* used: "\n<folder>\n" of each version state.json names */

static void sweep_work(void *u) {
    sweep_job *j = u;
    char *tmp = yc_printf("%s/tmp", j->root), *store = yc_printf("%s/store", j->root);
    yc_plugin_rmtree(tmp);
    uv_fs_t req;
    if (uv_fs_scandir(NULL, &req, store, 0, NULL) >= 0) {
        uv_dirent_t e, v;
        while (uv_fs_scandir_next(&req, &e) != UV_EOF) {
            char *box = yc_printf("%s/%s", store, e.name);
            uv_fs_t in;
            if (uv_fs_scandir(NULL, &in, box, 0, NULL) >= 0)
                while (uv_fs_scandir_next(&in, &v) != UV_EOF) {
                    char *line = yc_printf("\n%s/%s\n", e.name, v.name), *path = yc_printf("%s/%s", box, v.name);
                    if (!strstr(j->used, line)) yc_plugin_rmtree(path);
                    free(line); free(path);
                }
            uv_fs_req_cleanup(&in);
            yc_rmdir_empty(box);
            free(box);
        }
    }
    uv_fs_req_cleanup(&req);
    free(tmp); free(store);
}
static void sweep_after(void *u, bool ran) {
    (void)ran;
    sweep_job *j = u;
    free(j->root); free(j->used); free(j);
    sweeping = false;
    for (int i = 0; i < na;) {   /* what was asked for meanwhile, as its client's */
        job *w = A[i];
        if (!w->held) { i++; continue; }
        uint32_t was = yc_requester;
        yc_requester = w->asker;
        w->held = false;
        go(w);                   /* (quitting: it is gone from A at once) */
        yc_requester = was;
        i = 0;
    }
}

void yc_plugins_sweep(void) {
    yc_buf b = { 0 };
    for (int i = 0; i < yc_plugins_n(); i++) {
        const yc_plugin *p = yc_plugin_nth(i);
        const char *of[] = { p->folder, p->prev_folder };
        for (int k = 0; k < 2; k++) if (of[k]) { yc_buf_puts(&b, "\n"); yc_buf_puts(&b, of[k]); yc_buf_puts(&b, "\n"); }
    }
    sweep_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->root = yc_printf("%s/plugins", CORE.data_dir);
    j->used = b.len ? yc_buf_take(&b) : yc_strdup("");
    yc_buf_free(&b);
    sweeping = true;
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_VISIBLE }, sweep_work, sweep_after, j);
}
