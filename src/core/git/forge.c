/* A repository's pull requests and issues, by the person's own gh (its login; rcode holds no token): RK_FORGE's lists,
 * one page and a patch read on the network's lane, and CMD_FORGE's comment and merge. What gh prints becomes the
 * client's records in forgeparse.c.
 *
 * A merge names the commit that was looked at (--match-head-commit), so a push meanwhile stops it, and leaves branches
 * alone (--delete-branch also changes the folder's checkout). */
#include "core/core_internal.h"
#include "core/git/forgeparse.h"
#include "core/git/gitops.h"
#include "core/res.h"
#include "core/sched.h"
#include "os/env.h"
#include "os/proc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIST_BYTES (8u << 20)      /* gh's JSON, at most; past it the reading fails, said so */
#define PAGE_BYTES (24u << 20)
#define SAID_BYTES (64u << 10)
#define READ_SECONDS 60.0
#define WRITE_SECONDS 120.0

#define ROW_FIELDS "number,title,author,state,updatedAt,labels"
#define PR_ROW_FIELDS ROW_FIELDS ",isDraft,headRefName,baseRefName,reviewDecision"
#define PAGE_FIELDS ROW_FIELDS ",body,createdAt,url,comments"
#define PR_PAGE_FIELDS PAGE_FIELDS ",isDraft,headRefName,headRefOid,baseRefName,reviewDecision,additions,deletions,changedFiles," \
                                   "mergeable,mergeStateStatus,reviews,statusCheckRollup,files"
#define REPO_FIELDS "nameWithOwner,url,mergeCommitAllowed,squashMergeAllowed,rebaseMergeAllowed,viewerPermission,viewerDefaultMergeMethod,hasIssuesEnabled"

static bool has_gh(void) {
    char *at = yc_env_which("gh");
    free(at);
    return at != NULL;
}

/* gh's own words when it fails are on stderr, which yc_run leaves out: asked once more for them (reading changes nothing) */
static char *why_not(const char *root, char **argv, int rc) {
    if (rc == 4 || rc == YC_RUN_TIMEOUT || rc == YC_RUN_CANCELLED) return yc_forge_why(rc, NULL);
    char *said = NULL;
    int again = yc_run_merged(root, argv, &said, SAID_BYTES);
    char *why = again == 0 ? yc_strdup(YC_ERR_TRANSIENT YC_T("core-forge-offline")) : yc_forge_why(again, said);   /* (0: it went through this time) */
    free(said);
    return why;
}

char *yc_res_forge(const char *root, yc_rkey key, const char *extra, size_t *n, char **err) {
    (void)extra;
    yc_forge_spec s;
    if (!yc_forge_spec_parse(key.path, &s)) { *err = yc_strdup(YC_T("core-no-resource")); return NULL; }
    if (!has_gh()) { *err = yc_forge_why(YC_FORGE_NO_GH, NULL); return NULL; }
    yc_run_limits before = yc_run_limit(READ_SECONDS, yc_run_limits_now().cancel);
    char number[16], limit[16], *argv[16] = { "gh" };
    yc_snprintf(number, sizeof number, "%d", s.number);
    yc_snprintf(limit, sizeof limit, "%d", YC_FORGE_LIST + 1);   /* one more: is there more? */
    int a = 1, fields = 0;
    if (s.what == YC_FORGE_REPO) { argv[a++] = "repo"; argv[a++] = "view"; argv[a++] = "--json"; argv[a++] = REPO_FIELDS; }
    else {
        argv[a++] = s.pr ? "pr" : "issue";
        if (s.what == YC_FORGE_ROWS) {
            argv[a++] = "list";
            argv[a++] = "--state"; argv[a++] = s.closed ? "closed" : "open";   /* (gh's closed ones: the merged too) */
            argv[a++] = "--limit"; argv[a++] = limit;
            if (*s.query) { argv[a++] = "--search"; argv[a++] = s.query; }
            argv[a++] = "--json";
            fields = a;
            argv[a++] = s.pr ? PR_ROW_FIELDS ",statusCheckRollup" : ROW_FIELDS;
        } else if (s.what == YC_FORGE_PAGE) {
            argv[a++] = "view"; argv[a++] = number;
            argv[a++] = "--json"; argv[a++] = s.pr ? PR_PAGE_FIELDS : PAGE_FIELDS;
        } else { argv[a++] = "diff"; argv[a++] = number; argv[a++] = "--color"; argv[a++] = "never"; }
    }
    argv[a] = NULL;
    char *out = NULL;
    size_t len = 0;
    if (s.what == YC_FORGE_DIFF) {
        bool cut = false;
        int rc = yc_run_bytes_head(root, argv, &out, &len, YC_FORGE_PATCH, &cut);
        if (rc != 0 && !cut) { *err = why_not(root, argv, rc); free(out); out = NULL; }
        else {
            if (!out) { out = yc_strdup(""); len = 0; }
            for (size_t i = 0; i < len; i++) if (!out[i]) out[i] = ' ';   /* (shown as text) */
            len = yc_utf8_trim(out, len);
        }
        *n = len;
        yc_run_limit_restore(before);
        return out;
    }
    size_t most = s.what == YC_FORGE_PAGE ? PAGE_BYTES : LIST_BYTES;
    int rc = yc_run_bytes(root, argv, &out, &len, most);
    if (rc != 0 && rc != 4 && rc != YC_RUN_CANCELLED && fields && s.pr) {   /* GitHub gives up on 50 pull requests' checks at once: the list without them */
        argv[fields] = PR_ROW_FIELDS;
        free(out);
        out = NULL;
        rc = yc_run_bytes(root, argv, &out, &len, most);
    }
    char *made = NULL;
    if (rc != 0) *err = why_not(root, argv, rc);
    else if (!out) *err = yc_strdup(YC_T("core-forge-too-large"));
    else if (!(made = yc_forge_records(&s, out, len, n))) *err = yc_strdup(YC_T("core-forge-failed"));
    free(out);
    yc_run_limit_restore(before);
    return made;
}

/* ---- a comment, a merge ---- */

typedef struct { int64_t root; char *folder, *text, *said; int op, number, how, seq; bool ok; } job;

static char *with_number(const char *id, int number) {
    char t[16];
    yc_snprintf(t, sizeof t, "%d", number);
    return yc_t(id, t, NULL);
}

static void comment(job *j) {
    char number[16], *file = yc_printf("%s/forge-comment-%p.txt", CORE.data_dir, (void *)j), *said = NULL;
    yc_snprintf(number, sizeof number, "%d", j->number);
    if (!yc_write_atomic(file, j->text, strlen(j->text))) j->said = yc_strdup(YC_T("core-forge-comment-file"));
    else {
        char *argv[] = { "gh", j->how ? "pr" : "issue", "comment", number, "--body-file", file, NULL };
        int rc = yc_run_merged(j->folder, argv, &said, SAID_BYTES);
        j->ok = rc == 0;
        j->said = j->ok ? with_number("core-forge-commented", j->number) : rc == YC_RUN_TIMEOUT ? yc_strdup(YC_T("core-forge-no-answer")) : yc_forge_why(rc, said);
        free(said);
    }
    remove(file);
    free(file);
}

static void merge(job *j) {
    char number[16], *said = NULL, *state = NULL;
    yc_snprintf(number, sizeof number, "%d", j->number);
    char *argv[] = { "gh", "pr", "merge", number, j->how == 's' ? "--squash" : j->how == 'r' ? "--rebase" : "--merge", "--match-head-commit", j->text, NULL };
    int rc = yc_run_merged(j->folder, argv, &said, SAID_BYTES);
    j->ok = rc == 0;
    if (j->ok) {   /* a repository with a merge queue takes it and merges later: said as it is */
        char *view[] = { "gh", "pr", "view", number, "--json", "state", "--jq", ".state", NULL };
        bool merged = yc_run(j->folder, view, NULL, &state, 256) == 0 && state && !strncmp(state, "MERGED", 6);
        j->said = with_number(merged ? "core-forge-merged" : "core-forge-merge-asked", j->number);
        free(state);
    } else if (rc == YC_RUN_TIMEOUT) j->said = yc_strdup(YC_T("core-forge-no-answer"));
    else if (said && strstr(said, "Head branch was modified")) j->said = yc_strdup(YC_T("core-forge-moved"));
    else j->said = yc_forge_why(rc, said);
    free(said);
}

static void work(void *u) {
    job *j = u;
    if (!has_gh()) { j->said = yc_forge_why(YC_FORGE_NO_GH, NULL); return; }
    if (j->op == YC_FORGE_OP_COMMENT) comment(j); else merge(j);
}

static void after(void *u, bool ran) {
    job *j = u;
    yc_msg *m = yc_msg_new(EV_GIT_DONE);
    m->project = yc_root_project(j->root);
    m->thread = j->root;
    m->i1 = ran && j->ok;
    m->i2 = CMD_FORGE;
    m->i3 = j->op;
    m->seq = j->seq;
    char *said = j->said ? j->said : yc_strdup(YC_T("core-git-cancelled-op"));
    m->s1 = yc_strdup(said[0] == YC_ERR_TRANSIENT[0] ? said + 1 : said);
    free(said);
    yc_emit(m);
    if (ran && j->op == YC_FORGE_OP_COMMENT) {   /* (failed too: what is shown may be what made it fail) */
        char page[24];
        yc_snprintf(page, sizeof page, "%s#%d", j->how ? "pr" : "issue", j->number);
        yc_res_invalidate((yc_rkey){ RK_FORGE, j->root, 0, page });
    } else if (ran) yc_res_invalidate_root(RK_FORGE, j->root);
    free(j->folder); free(j->text);
    free(j);
}

void yc_forge_cmd(int64_t root, const char *folder, const yc_msg *c) {
    bool say = c->i1 == YC_FORGE_OP_COMMENT, take = c->i1 == YC_FORGE_OP_MERGE;
    const char *s = c->s1 ? c->s1 : "";
    size_t n = strlen(s);
    if ((!say && !take) || c->i2 <= 0 || !n) return;
    if (say && n > YC_FORGE_COMMENT) return;   /* (the client's box is no longer) */
    if (take && ((n != 40 && n != 64) || strspn(s, "0123456789abcdef") != n || (c->i3 != 'm' && c->i3 != 's' && c->i3 != 'r'))) return;
    job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->root = root;
    j->folder = yc_strdup(folder);
    j->text = yc_strdup(s);
    j->op = c->i1;
    j->number = c->i2;
    j->how = c->i3;
    j->seq = c->seq;
    /* kept, and in order on that folder; not CMD_GIT_CANCEL's (stopped half way nobody knows whether it went through) */
    char *serial = yc_printf("forge:%s", folder);
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_NET, .prio = YC_PRIO_VISIBLE, .flags = YC_TASK_KEEP, .serial = serial, .seconds = WRITE_SECONDS }, work, after, j);
    free(serial);
}
