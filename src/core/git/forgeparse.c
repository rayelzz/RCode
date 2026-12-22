#include "core/git/forgeparse.h"
#include "base/util.h"
#include "core/git/gitops.h"   /* YC_ERR_TRANSIENT */
#include "proto/msg.h"         /* YC_T */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#define TITLE_MAX 512
#define NAME_MAX_ 120
#define LABELS_MAX 10
#define CHECKS_READ 2000   /* a pull request's checks looked at; past it not counted */

/* ---- the key ---- */

bool yc_forge_spec_parse(const char *path, yc_forge_spec *s) {
    memset(s, 0, sizeof *s);
    if (!path) return false;
    if (!strcmp(path, "repo")) { s->what = YC_FORGE_REPO; return true; }
    if (yc_forge_item(path, &s->pr, &s->number)) { s->what = YC_FORGE_PAGE; return true; }
    if (!strncmp(path, "diff#", 5)) {
        char as_pr[32];
        yc_snprintf(as_pr, sizeof as_pr, "pr#%.20s", path + 5);
        if (strlen(path) > 20 || !yc_forge_item(as_pr, &s->pr, &s->number)) return false;
        s->what = YC_FORGE_DIFF;
        return true;
    }
    const char *tab = strchr(path, '\t'), *tab2 = tab ? strchr(tab + 1, '\t') : NULL;
    if (!tab2) return false;
    size_t kind = (size_t)(tab - path), state = (size_t)(tab2 - tab - 1);
    if (kind == 2 && !strncmp(path, "pr", 2)) s->pr = true;
    else if (kind != 5 || strncmp(path, "issue", 5)) return false;
    if (state == 6 && !strncmp(tab + 1, "closed", 6)) s->closed = true;
    else if (state != 4 || strncmp(tab + 1, "open", 4)) return false;
    if (strlen(tab2 + 1) > YC_FORGE_QUERY || strpbrk(tab2 + 1, "\t\r\n")) return false;
    yc_snprintf(s->query, sizeof s->query, "%s", tab2 + 1);
    s->what = YC_FORGE_ROWS;
    return true;
}

/* ---- the fields ---- */

/* text as one field, at most max bytes of it ("…" after what was cut): the bytes no field may have taken out */
static void put(yc_buf *b, const char *s, size_t n, size_t max) {
    size_t keep = yc_utf8_cut(s, n, max), from = 0;
    for (size_t i = 0; i < keep; i++)
        if (!s[i] || s[i] == '\r' || s[i] == '\x1f') { yc_buf_append(b, s + from, i - from); from = i + 1; }
    yc_buf_append(b, s + from, keep - from);
    if (keep < n) yc_buf_puts(b, "\xe2\x80\xa6");
    yc_buf_append(b, "", 1);
}
static void put_s(yc_buf *b, const char *s) { put(b, s, strlen(s), strlen(s)); }
static void put_str(yc_buf *b, yyjson_val *v, size_t max) {
    if (yyjson_is_str(v)) put(b, yyjson_get_str(v), yyjson_get_len(v), max);
    else put_s(b, "");
}
static void put_num(yc_buf *b, long long n) {
    char t[32];
    yc_snprintf(t, sizeof t, "%lld", n);
    put_s(b, t);
}
static void put_count(yc_buf *b, yyjson_val *v) { long long n = yyjson_is_int(v) ? yyjson_get_sint(v) : 0; put_num(b, n > 0 ? n : 0); }
static void tag(yc_buf *b, char t) { yc_buf_append(b, &t, 1); }
static bool is(yyjson_val *v, const char *s) { return yyjson_equals_str(v, s); }

int64_t yc_forge_time(const char *iso) {
    static const char shape[] = "dddd-dd-ddTdd:dd:dd";
    if (!iso) return 0;
    for (int i = 0; shape[i]; i++) if (shape[i] == 'd' ? iso[i] < '0' || iso[i] > '9' : iso[i] != shape[i]) return 0;
#define TWO(at) ((iso[at] - '0') * 10 + (iso[(at) + 1] - '0'))
    int64_t y = TWO(0) * 100 + TWO(2);
    int m = TWO(5), d = TWO(8), hour = TWO(11), min = TWO(14), sec = TWO(17);
#undef TWO
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > 31 || hour > 23 || min > 59 || sec > 60) return 0;
    int64_t yy = m > 2 ? y : y - 1, era = yy / 400, yoe = yy - era * 400;   /* days since 1970-01-01, the year begun in March */
    int64_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (era * 146097 + doe - 719468) * 86400 + hour * 3600 + min * 60 + sec;
}

static int64_t time_of(yyjson_val *v) { return yyjson_is_str(v) ? yc_forge_time(yyjson_get_str(v)) : 0; }
static void put_time(yc_buf *b, yyjson_val *v) { put_num(b, time_of(v)); }

/* who: the login, an app's without its "app/"; an account that is gone "ghost" (GitHub's own name for it) */
static void put_author(yc_buf *b, yyjson_val *who) {
    yyjson_val *login = yyjson_obj_get(who, "login");
    const char *s = yyjson_get_str(login);
    if (!s || !*s) { put_s(b, "ghost"); return; }
    size_t n = yyjson_get_len(login), skip = n > 4 && !strncmp(s, "app/", 4) ? 4 : 0;
    put(b, s + skip, n - skip, NAME_MAX_);
}

static void put_labels(yc_buf *b, yyjson_val *labels) {
    size_t i, n;
    yyjson_val *l;
    int k = 0;
    if (yyjson_is_arr(labels)) yyjson_arr_foreach(labels, i, n, l) {
        const char *color = yyjson_get_str(yyjson_obj_get(l, "color"));
        yyjson_val *name = yyjson_obj_get(l, "name");
        if (!yyjson_is_str(name) || k == LABELS_MAX) continue;
        if (k++) yc_buf_puts(b, "\x1f");
        yc_buf_puts(b, color && strlen(color) == 6 && strspn(color, "0123456789abcdefABCDEF") == 6 ? color : "888888");
        yc_buf_puts(b, " ");
        put(b, yyjson_get_str(name), yyjson_get_len(name), 64);
        b->len--;   /* (put's NUL: the field goes on) */
    }
    yc_buf_append(b, "", 1);
}

/* ---- checks ---- */

typedef struct { char state; const char *group, *name, *url; int at; } check;

static int rank_of(char state) { return state == 'f' ? 0 : state == 'w' ? 1 : state == 'p' ? 2 : 3; }

static int check_order(const void *a, const void *b) {
    const check *x = a, *y = b;
    int d = rank_of(x->state) - rank_of(y->state);
    if (!d) d = strcmp(x->group, y->group);
    if (!d) d = strcmp(x->name, y->name);
    return d ? d : x->at - y->at;
}

static const char *text_of(yyjson_val *o, const char *key) { const char *s = yyjson_get_str(yyjson_obj_get(o, key)); return s ? s : ""; }

/* a rollup's entry: GitHub Actions' and apps' check runs, and the older commit statuses */
static char check_state(yyjson_val *c) {
    static const char *const bad[] = { "FAILURE", "ERROR", "CANCELLED", "TIMED_OUT", "ACTION_REQUIRED", "STARTUP_FAILURE" };
    bool status = !strcmp(text_of(c, "__typename"), "StatusContext");
    if (!status && strcmp(text_of(c, "status"), "COMPLETED")) return 'w';
    const char *end = text_of(c, status ? "state" : "conclusion");
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) if (!strcmp(end, bad[i])) return 'f';
    return !strcmp(end, "SUCCESS") ? 'p' : !strcmp(end, "SKIPPED") || !strcmp(end, "NEUTRAL") ? 's' : 'w';
}

/* The checks in order, the same one twice with the same outcome once (a workflow run for two events). Two outcomes of one
 * name both stay: which is the later one cannot be told here, and a failed one is not to be hidden. */
static check *read_checks(yyjson_val *rollup, int *count) {
    *count = 0;
    size_t total = yyjson_is_arr(rollup) ? yyjson_arr_size(rollup) : 0, i, n;
    if (!total) return NULL;
    check *all = malloc(sizeof *all * (total < CHECKS_READ ? total : CHECKS_READ));
    if (!all) abort();
    int k = 0;
    yyjson_val *c;
    yyjson_arr_foreach(rollup, i, n, c) {
        if (!yyjson_is_obj(c) || k == CHECKS_READ) continue;
        bool status = !strcmp(text_of(c, "__typename"), "StatusContext");
        all[k] = (check){ check_state(c), status ? "" : text_of(c, "workflowName"), text_of(c, status ? "context" : "name"),
                          text_of(c, status ? "targetUrl" : "detailsUrl"), k };
        k++;
    }
    yc_qsort(all, (size_t)k, sizeof *all, check_order);
    int kept = 0;
    for (int a = 0; a < k; a++) {
        const check *was = kept ? &all[kept - 1] : NULL;
        if (was && was->state == all[a].state && !strcmp(was->group, all[a].group) && !strcmp(was->name, all[a].name)) continue;
        all[kept++] = all[a];
    }
    *count = kept;
    return all;
}

/* ---- the records ---- */

/* FR_ROW's fields, FR_HEAD's first ones */
static void put_row(yc_buf *b, yyjson_val *v, const check *checks, int nchecks) {
    yyjson_val *state = yyjson_obj_get(v, "state"), *review = yyjson_obj_get(v, "reviewDecision");
    int by[4] = { 0 };
    for (int i = 0; i < nchecks; i++) by[rank_of(checks[i].state)]++;
    put_count(b, yyjson_obj_get(v, "number"));
    put_s(b, is(state, "MERGED") ? "m" : is(state, "CLOSED") ? "c" : yyjson_get_bool(yyjson_obj_get(v, "isDraft")) ? "d" : "o");
    put_str(b, yyjson_obj_get(v, "title"), TITLE_MAX);
    put_author(b, yyjson_obj_get(v, "author"));
    put_time(b, yyjson_obj_get(v, "updatedAt"));
    put_str(b, yyjson_obj_get(v, "headRefName"), 255);
    put_str(b, yyjson_obj_get(v, "baseRefName"), 255);
    put_s(b, is(review, "APPROVED") ? "a" : is(review, "CHANGES_REQUESTED") ? "x" : is(review, "REVIEW_REQUIRED") ? "r" : "");
    put_num(b, by[2]);
    put_num(b, by[0]);
    put_num(b, by[1]);
    put_labels(b, yyjson_obj_get(v, "labels"));
}

static bool rows(yc_buf *b, yyjson_val *root) {
    if (!yyjson_is_arr(root)) return false;
    size_t i, n;
    yyjson_val *v;
    int k = 0;
    yyjson_arr_foreach(root, i, n, v) {
        if (!yyjson_is_int(yyjson_obj_get(v, "number"))) continue;
        if (k == YC_FORGE_LIST) { tag(b, FR_MORE); break; }   /* (one more than a list's is asked for) */
        int nchecks;
        check *checks = read_checks(yyjson_obj_get(v, "statusCheckRollup"), &nchecks);
        tag(b, FR_ROW);
        put_row(b, v, checks, nchecks);
        free(checks);
        k++;
    }
    return true;
}

static bool repo(yc_buf *b, yyjson_val *root) {
    yyjson_val *name = yyjson_obj_get(root, "nameWithOwner");
    if (!yyjson_is_str(name)) return false;
    char methods[4] = "", *m = methods;
    if (yyjson_get_bool(yyjson_obj_get(root, "mergeCommitAllowed"))) *m++ = 'm';
    if (yyjson_get_bool(yyjson_obj_get(root, "squashMergeAllowed"))) *m++ = 's';
    if (yyjson_get_bool(yyjson_obj_get(root, "rebaseMergeAllowed"))) *m++ = 'r';
    *m = 0;
    yyjson_val *def = yyjson_obj_get(root, "viewerDefaultMergeMethod");
    char d[2] = { is(def, "SQUASH") ? 's' : is(def, "REBASE") ? 'r' : 'm', 0 };
    if (!strchr(methods, d[0])) d[0] = methods[0];
    tag(b, FR_REPO);
    put_str(b, name, 255);
    put_str(b, yyjson_obj_get(root, "url"), 1024);
    put_str(b, yyjson_obj_get(root, "viewerPermission"), 32);
    put_s(b, methods);
    put_s(b, d);
    put_s(b, yyjson_get_bool(yyjson_obj_get(root, "hasIssuesEnabled")) ? "1" : "");
    return true;
}

static const char *merge_of(yyjson_val *root) {
    yyjson_val *can = yyjson_obj_get(root, "mergeable"), *how = yyjson_obj_get(root, "mergeStateStatus");
    if (!is(yyjson_obj_get(root, "state"), "OPEN")) return "";
    if (is(can, "CONFLICTING") || is(how, "DIRTY")) return "n";
    if (!is(can, "MERGEABLE")) return "?";
    return is(how, "BLOCKED") ? "b" : is(how, "BEHIND") ? "u" : "y";
}

typedef struct { yyjson_val *v; int64_t at; bool review; int order; } note;
static int note_order(const void *a, const void *b) {
    const note *x = a, *y = b;
    return x->at < y->at ? -1 : x->at > y->at ? 1 : x->order - y->order;
}

/* the comments and the reviews in the order they were written, the newest YC_FORGE_NOTES */
static void notes(yc_buf *b, yyjson_val *comments, yyjson_val *reviews) {
    size_t nc = yyjson_is_arr(comments) ? yyjson_arr_size(comments) : 0, nr = yyjson_is_arr(reviews) ? yyjson_arr_size(reviews) : 0, i, n;
    if (!nc && !nr) return;
    note *all = malloc(sizeof *all * (nc + nr));
    if (!all) abort();
    int k = 0;
    yyjson_val *v;
    if (nc) yyjson_arr_foreach(comments, i, n, v) if (yyjson_is_obj(v)) { all[k] = (note){ v, time_of(yyjson_obj_get(v, "createdAt")), false, k }; k++; }
    if (nr) yyjson_arr_foreach(reviews, i, n, v) {
        if (!yyjson_is_obj(v) || is(yyjson_obj_get(v, "state"), "PENDING")) continue;   /* (one's own, not sent yet) */
        all[k] = (note){ v, time_of(yyjson_obj_get(v, "submittedAt")), true, k };
        k++;
    }
    yc_qsort(all, (size_t)k, sizeof *all, note_order);
    int from = k > YC_FORGE_NOTES ? k - YC_FORGE_NOTES : 0;
    if (from) { tag(b, FR_CUT); put_s(b, "c"); put_num(b, from); }
    for (int a = from; a < k; a++) {
        yyjson_val *state = yyjson_obj_get(all[a].v, "state");
        tag(b, FR_NOTE);
        put_author(b, yyjson_obj_get(all[a].v, "author"));
        put_num(b, all[a].at);
        put_s(b, !all[a].review ? "c" : is(state, "APPROVED") ? "a" : is(state, "CHANGES_REQUESTED") ? "x" : is(state, "DISMISSED") ? "d" : "r");
        put_str(b, yyjson_obj_get(all[a].v, "body"), YC_FORGE_NOTE);
    }
    free(all);
}

static bool page(yc_buf *b, yyjson_val *root) {
    if (!yyjson_is_int(yyjson_obj_get(root, "number"))) return false;
    int nchecks;
    check *checks = read_checks(yyjson_obj_get(root, "statusCheckRollup"), &nchecks);
    tag(b, FR_HEAD);
    put_row(b, root, checks, nchecks);
    put_time(b, yyjson_obj_get(root, "createdAt"));
    put_str(b, yyjson_obj_get(root, "headRefOid"), 64);
    put_str(b, yyjson_obj_get(root, "url"), 1024);
    put_count(b, yyjson_obj_get(root, "additions"));
    put_count(b, yyjson_obj_get(root, "deletions"));
    put_count(b, yyjson_obj_get(root, "changedFiles"));
    put_s(b, merge_of(root));
    tag(b, FR_BODY);
    put_str(b, yyjson_obj_get(root, "body"), YC_FORGE_BODY);
    for (int i = 0; i < nchecks && i < YC_FORGE_NOTES; i++) {
        const check *c = &checks[i];
        char name[300];
        yc_snprintf(name, sizeof name, "%s%s%s", c->group, *c->group && *c->name ? " / " : "", c->name);
        tag(b, FR_CHECK);
        put(b, &c->state, 1, 1);
        put_s(b, name);
        put(b, c->url, strlen(c->url), 1024);
    }
    if (nchecks > YC_FORGE_NOTES) { tag(b, FR_CUT); put_s(b, "k"); put_num(b, nchecks - YC_FORGE_NOTES); }
    free(checks);
    size_t i, n;
    yyjson_val *files = yyjson_obj_get(root, "files"), *v;
    if (yyjson_is_arr(files)) yyjson_arr_foreach(files, i, n, v) {
        if (i == YC_FORGE_FILES) { tag(b, FR_CUT); put_s(b, "f"); put_num(b, (long long)(n - i)); break; }
        tag(b, FR_FILE);
        put_str(b, yyjson_obj_get(v, "path"), 1024);
        put_count(b, yyjson_obj_get(v, "additions"));
        put_count(b, yyjson_obj_get(v, "deletions"));
    }
    notes(b, yyjson_obj_get(root, "comments"), yyjson_obj_get(root, "reviews"));
    return true;
}

char *yc_forge_records(const yc_forge_spec *s, const char *json, size_t n, size_t *out_n) {
    yyjson_doc *d = json ? yyjson_read(json, n, 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(d);
    yc_buf b = { 0 };
    bool ok = s->what == YC_FORGE_REPO ? repo(&b, root) : s->what == YC_FORGE_ROWS ? rows(&b, root) : s->what == YC_FORGE_PAGE && page(&b, root);
    yyjson_doc_free(d);
    *out_n = ok ? b.len : 0;
    if (!ok) { yc_buf_free(&b); return NULL; }
    return b.len ? yc_buf_take(&b) : yc_strdup("");
}

/* ---- why it failed ---- */

static bool said_any(const char *said, const char *const *words) {
    for (int i = 0; words[i]; i++) if (strstr(said, words[i])) return true;
    return false;
}

char *yc_forge_why(int rc, const char *said) {
    static const char *const login[] = { "gh auth login", "HTTP 401", "Bad credentials", NULL };
    static const char *const remote[] = { "no git remotes found", "none of the git remotes", "not a git repository", NULL };
    static const char *const offline[] = { "error connecting to", "dial tcp", "no such host", "connection reset", "i/o timeout", "TLS handshake", "HTTP 502", "HTTP 503",
                                           "HTTP 504", NULL };
    if (!said) said = "";
    if (rc == YC_FORGE_NO_GH) return yc_strdup(YC_T("core-forge-no-gh"));
    if (said_any(said, remote)) return yc_strdup(YC_T("core-forge-no-remote"));   /* (before login: its words name `gh auth login` too) */
    if (rc == 4 || said_any(said, login)) return yc_strdup(YC_T("core-forge-login"));
    if (strstr(said, "has disabled issues")) return yc_strdup(YC_T("core-forge-no-issues"));
    if (rc < 0 || said_any(said, offline)) return yc_strdup(YC_ERR_TRANSIENT YC_T("core-forge-offline"));
    while (*said == '\n' || *said == ' ') said++;
    if (!*said) return yc_strdup(YC_T("core-forge-failed"));
    size_t n = strlen(said), keep = yc_utf8_cut(said, n, 600);
    while (keep && (said[keep - 1] == '\n' || said[keep - 1] == ' ')) keep--;
    return yc_strndup(said, keep);
}
