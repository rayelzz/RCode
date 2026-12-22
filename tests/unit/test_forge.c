/* gh's JSON made into RK_FORGE's records (core/git/forgeparse.c, proto/forge.c): lists, a page, the checks counted, what
 * is cut, why gh failed */
#include "unit.h"
#include "base/util.h"
#include "core/git/forgeparse.h"
#include "core/git/gitops.h"
#include "proto/msg.h"
#include <stdint.h>
#include <string.h>

typedef struct { char *data; size_t n; int count; struct { int tag; const char *f[YC_FORGE_FIELDS]; } r[600]; } records;

static records read_as(const char *path, const char *json) {
    records o = { 0 };
    yc_forge_spec s;
    CHECK(yc_forge_spec_parse(path, &s));
    o.data = yc_forge_records(&s, json, strlen(json), &o.n);
    const char *p = o.data;
    while (o.data && o.count < 600 && (o.r[o.count].tag = yc_forge_next(&p, o.data + o.n, o.r[o.count].f)) != 0) o.count++;
    CHECK(!o.data || p == o.data + o.n);
    return o;
}
static int count(const records *o, int tag) { int k = 0; for (int i = 0; i < o->count; i++) k += o->r[i].tag == tag; return k; }
static const char *const *nth(const records *o, int tag, int n) {
    for (int i = 0; i < o->count; i++) if (o->r[i].tag == tag && !n--) return o->r[i].f;
    static const char *const none[YC_FORGE_FIELDS] = { "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "" };
    return none;
}
#define IS(a, b) CHECK(!strcmp((a), (b)))

static bool why_is(int rc, const char *said, const char *want) {
    char *w = yc_forge_why(rc, said);
    bool ok = w && !strcmp(w, want);
    free(w);
    return ok;
}

void test_forge(void) {
    /* the keys */
    yc_forge_spec s;
    CHECK(yc_forge_spec_parse("repo", &s) && s.what == YC_FORGE_REPO);
    CHECK(yc_forge_spec_parse("pr\topen\t", &s) && s.what == YC_FORGE_ROWS && s.pr && !s.closed && !s.query[0]);
    CHECK(yc_forge_spec_parse("issue\tclosed\tis:mine a b", &s) && !s.pr && s.closed && !strcmp(s.query, "is:mine a b"));
    CHECK(yc_forge_spec_parse("pr#12", &s) && s.what == YC_FORGE_PAGE && s.pr && s.number == 12);
    CHECK(yc_forge_spec_parse("issue#3", &s) && !s.pr && s.number == 3);
    CHECK(yc_forge_spec_parse("diff#7", &s) && s.what == YC_FORGE_DIFF && s.number == 7);
    static const char *const bad[] = { "", "pr", "pr#", "pr#0", "pr#-1", "pr#1x", "pr#99999999999", "issue#2147483648", "diff#", "diff#1 --web", "pr\topen", "pr\tall\t",
                                       "pull\topen\t", "pr\topen\ta\tb", "pr\topen\ta\nb", "--help" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) CHECK(!yc_forge_spec_parse(bad[i], &s));
    CHECK(!yc_forge_spec_parse(NULL, &s));

    CHECK(yc_forge_time("2026-12-21T04:21:38Z") == 1797826898);
    CHECK(yc_forge_time("1970-01-01T00:00:00Z") == 0 && yc_forge_time("2000-02-29T12:00:00Z") == 951825600);
    CHECK(yc_forge_time("0001-01-01T00:00:00Z") == 0 && yc_forge_time("2026-13-01T00:00:00Z") == 0 && yc_forge_time("2026-12") == 0 && !yc_forge_time(NULL));

    /* the repository */
    records o = read_as("repo", "{\"nameWithOwner\":\"a/b\",\"url\":\"https://github.com/a/b\",\"mergeCommitAllowed\":false,\"squashMergeAllowed\":true,"
                                "\"rebaseMergeAllowed\":true,\"viewerPermission\":\"WRITE\",\"viewerDefaultMergeMethod\":\"MERGE\",\"hasIssuesEnabled\":true}");
    CHECK(o.count == 1 && o.r[0].tag == FR_REPO);
    IS(o.r[0].f[FR_REPO_NAME], "a/b"); IS(o.r[0].f[FR_REPO_METHODS], "sr"); IS(o.r[0].f[FR_REPO_DEFAULT], "s");   /* (its default is not allowed: the first that is) */
    IS(o.r[0].f[FR_REPO_ROLE], "WRITE"); IS(o.r[0].f[FR_REPO_ISSUES], "1");
    free(o.data);

    /* a list: states, who, the checks counted once each, labels */
    o = read_as("pr\topen\t",
        "[{\"number\":7,\"title\":\"One\\u0000 two\",\"author\":{\"login\":\"app/bot\"},\"state\":\"OPEN\",\"isDraft\":true,\"updatedAt\":\"2026-12-21T04:21:38Z\","
        "\"headRefName\":\"feat\",\"baseRefName\":\"main\",\"reviewDecision\":\"CHANGES_REQUESTED\",\"labels\":[{\"name\":\"bug\",\"color\":\"d73a4a\"},{\"name\":\"x\\u001fy\",\"color\":\"no\"}],"
        "\"statusCheckRollup\":[{\"__typename\":\"CheckRun\",\"name\":\"build\",\"workflowName\":\"CI\",\"status\":\"COMPLETED\",\"conclusion\":\"SUCCESS\"},"
        "{\"__typename\":\"CheckRun\",\"name\":\"build\",\"workflowName\":\"CI\",\"status\":\"COMPLETED\",\"conclusion\":\"SUCCESS\"},"
        "{\"__typename\":\"CheckRun\",\"name\":\"lint\",\"workflowName\":\"CI\",\"status\":\"COMPLETED\",\"conclusion\":\"TIMED_OUT\"},"
        "{\"__typename\":\"CheckRun\",\"name\":\"lint\",\"workflowName\":\"CI\",\"status\":\"COMPLETED\",\"conclusion\":\"SUCCESS\"},"
        "{\"__typename\":\"CheckRun\",\"name\":\"docs\",\"status\":\"IN_PROGRESS\",\"conclusion\":\"\"},"
        "{\"__typename\":\"StatusContext\",\"context\":\"ci/x\",\"state\":\"PENDING\"},{\"__typename\":\"StatusContext\",\"context\":\"ci/y\",\"state\":\"ERROR\"}]},"
        "{\"number\":6,\"title\":\"Gone\",\"author\":null,\"state\":\"MERGED\",\"updatedAt\":\"\"}, \"noise\", {\"title\":\"no number\"}]");
    CHECK(o.count == 2 && count(&o, FR_ROW) == 2);
    const char *const *f = nth(&o, FR_ROW, 0);
    IS(f[FR_NUMBER], "7"); IS(f[FR_STATE], "d"); IS(f[FR_TITLE], "One two"); IS(f[FR_AUTHOR], "bot"); IS(f[FR_UPDATED], "1797826898");
    IS(f[FR_HEAD_REF], "feat"); IS(f[FR_REVIEW], "x"); IS(f[FR_LABELS], "d73a4a bug\x1f" "888888 xy");
    IS(f[FR_PASSED], "2"); IS(f[FR_FAILED], "2"); IS(f[FR_WAITING], "2");
    f = nth(&o, FR_ROW, 1);
    IS(f[FR_STATE], "m"); IS(f[FR_AUTHOR], "ghost"); IS(f[FR_UPDATED], "0"); IS(f[FR_LABELS], "");
    free(o.data);
    o = read_as("issue\topen\t", "[]");
    CHECK(o.data && !o.n);   /* none: nothing, not a failure */
    free(o.data);

    /* one more than a list holds: said, and left out */
    yc_buf b = { 0 };
    for (int i = 0; i <= YC_FORGE_LIST; i++) { char t[64]; yc_snprintf(t, sizeof t, "%s{\"number\":%d,\"title\":\"t\"}", i ? "," : "[", i + 1); yc_buf_puts(&b, t); }
    yc_buf_puts(&b, "]");
    o = read_as("issue\topen\t", b.p);
    CHECK(count(&o, FR_ROW) == YC_FORGE_LIST && o.r[o.count - 1].tag == FR_MORE);
    free(o.data);
    yc_buf_free(&b);

    /* a page: what it says of merging, its checks in order, comments and reviews by time */
    o = read_as("pr#9",
        "{\"number\":9,\"title\":\"T\",\"state\":\"OPEN\",\"author\":{\"login\":\"me\"},\"createdAt\":\"2026-12-21T04:21:38Z\",\"headRefOid\":\"abc\",\"url\":\"https://github.com/a/b/pull/9\","
        "\"additions\":3,\"deletions\":-1,\"changedFiles\":2,\"mergeable\":\"MERGEABLE\",\"mergeStateStatus\":\"UNSTABLE\",\"body\":\"line\\r\\nnext\","
        "\"statusCheckRollup\":[{\"__typename\":\"CheckRun\",\"name\":\"a\",\"workflowName\":\"W\",\"status\":\"COMPLETED\",\"conclusion\":\"SUCCESS\",\"detailsUrl\":\"https://x/1\"},"
        "{\"__typename\":\"CheckRun\",\"name\":\"z\",\"status\":\"COMPLETED\",\"conclusion\":\"FAILURE\",\"detailsUrl\":\"https://x/2\"}],"
        "\"files\":[{\"path\":\"a.c\",\"additions\":3,\"deletions\":0}],"
        "\"comments\":[{\"author\":{\"login\":\"late\"},\"createdAt\":\"2026-12-21T05:00:00Z\",\"body\":\"second\"}],"
        "\"reviews\":[{\"author\":{\"login\":\"early\"},\"submittedAt\":\"2026-12-21T04:30:00Z\",\"state\":\"APPROVED\",\"body\":\"\"},"
        "{\"author\":{\"login\":\"me\"},\"submittedAt\":null,\"state\":\"PENDING\",\"body\":\"not sent\"}]}");
    f = nth(&o, FR_HEAD, 0);
    IS(f[FR_MERGE], "y"); IS(f[FR_OID], "abc"); IS(f[FR_ADDED], "3"); IS(f[FR_REMOVED], "0"); IS(f[FR_PASSED], "1"); IS(f[FR_FAILED], "1");
    IS(nth(&o, FR_BODY, 0)[0], "line\nnext");
    CHECK(count(&o, FR_CHECK) == 2 && count(&o, FR_NOTE) == 2 && count(&o, FR_FILE) == 1);
    IS(nth(&o, FR_CHECK, 0)[FK_STATE], "f"); IS(nth(&o, FR_CHECK, 0)[FK_NAME], "z"); IS(nth(&o, FR_CHECK, 1)[FK_NAME], "W / a"); IS(nth(&o, FR_CHECK, 1)[FK_URL], "https://x/1");
    IS(nth(&o, FR_NOTE, 0)[FN_AUTHOR], "early"); IS(nth(&o, FR_NOTE, 0)[FN_KIND], "a"); IS(nth(&o, FR_NOTE, 1)[FN_TEXT], "second");
    free(o.data);
    static const char *const merge[][4] = {   /* state, mergeable, mergeStateStatus, what is made of them */
        { "OPEN", "CONFLICTING", "DIRTY", "n" }, { "OPEN", "UNKNOWN", "UNKNOWN", "?" }, { "OPEN", "MERGEABLE", "BLOCKED", "b" },
        { "OPEN", "MERGEABLE", "BEHIND", "u" }, { "OPEN", "MERGEABLE", "CLEAN", "y" }, { "MERGED", "UNKNOWN", "UNKNOWN", "" }, { "CLOSED", "MERGEABLE", "CLEAN", "" } };
    for (size_t i = 0; i < sizeof merge / sizeof merge[0]; i++) {
        char json[200];
        yc_snprintf(json, sizeof json, "{\"number\":1,\"state\":\"%s\",\"mergeable\":\"%s\",\"mergeStateStatus\":\"%s\"}", merge[i][0], merge[i][1], merge[i][2]);
        o = read_as("pr#1", json);
        IS(nth(&o, FR_HEAD, 0)[FR_MERGE], merge[i][3]);
        free(o.data);
    }

    /* the limits: the newest comments kept, the others counted; a long text cut at a character */
    yc_buf_puts(&b, "{\"number\":1,\"body\":\"");
    for (size_t i = 0; i < YC_FORGE_BODY / 3 + 10; i++) yc_buf_puts(&b, "字");
    yc_buf_puts(&b, "\",\"comments\":[");
    for (int i = 0; i < YC_FORGE_NOTES + 5; i++) { char t[96]; yc_snprintf(t, sizeof t, "%s{\"createdAt\":\"2026-01-01T00:%02d:%02dZ\",\"body\":\"c%d\"}", i ? "," : "", i / 60, i % 60, i); yc_buf_puts(&b, t); }
    yc_buf_puts(&b, "]}");
    o = read_as("issue#1", b.p);
    CHECK(count(&o, FR_NOTE) == YC_FORGE_NOTES);
    IS(nth(&o, FR_CUT, 0)[0], "c"); IS(nth(&o, FR_CUT, 0)[1], "5"); IS(nth(&o, FR_NOTE, 0)[FN_TEXT], "c5");
    const char *body = nth(&o, FR_BODY, 0)[0];
    size_t n = strlen(body);
    CHECK(n <= YC_FORGE_BODY + 3 && n > YC_FORGE_BODY - 3 && !strcmp(body + n - 3, "\xe2\x80\xa6") && yc_utf8_trim(body, n) == n);
    free(o.data);
    yc_buf_free(&b);

    /* not of the shape: nothing */
    size_t out;
    yc_forge_spec_parse("pr#1", &s);
    CHECK(!yc_forge_records(&s, "[]", 2, &out) && !out && !yc_forge_records(&s, "{", 1, &out) && !yc_forge_records(&s, NULL, 0, &out));
    yc_forge_spec_parse("pr\topen\t", &s);
    CHECK(!yc_forge_records(&s, "{}", 2, &out));
    /* records cut short: read up to there */
    const char *f2[YC_FORGE_FIELDS], *p = "babc";
    CHECK(!yc_forge_next(&p, p + 4, f2) && !strcmp(f2[0], ""));

    /* why gh failed */
    CHECK(why_is(4, NULL, YC_T("core-forge-login")));
    CHECK(why_is(1, "HTTP 401: Bad credentials (https://api.github.com/graphql)", YC_T("core-forge-login")));
    CHECK(why_is(YC_FORGE_NO_GH, NULL, YC_T("core-forge-no-gh")));
    CHECK(why_is(1, "none of the git remotes configured for this repository point to a known GitHub host. To tell gh about a new GitHub host, please use `gh auth login`",
                 YC_T("core-forge-no-remote")));
    CHECK(why_is(1, "failed to run git: fatal: not a git repository (or any of the parent directories): .git", YC_T("core-forge-no-remote")));
    CHECK(why_is(1, "the 'a/b' repository has disabled issues", YC_T("core-forge-no-issues")));
    CHECK(why_is(1, "error connecting to api.github.com", YC_ERR_TRANSIENT YC_T("core-forge-offline")));
    CHECK(why_is(1, "\nGraphQL: Could not resolve to a PullRequest\n", "GraphQL: Could not resolve to a PullRequest"));
    CHECK(why_is(1, "", YC_T("core-forge-failed")));
}
