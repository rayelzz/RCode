/* A provider's models, as its API lists them (research/rcode-多账号与多供应商设计.html 7): the settings window's provider
 * dialog asks (CMD_PROVIDER_MODELS) with the URL and key typed in it, or an existing profile's key; the core asks the
 * API on the NET lane and answers the client that asked (EV_PROVIDER_MODELS) with the models, or why there are none.
 *
 * rcode has no HTTPS of its own (TLS is not chosen yet): curl does it, as git and gh are run for theirs (it comes with
 * macOS, Windows 10 and the Linux distributions). The URL and the key's headers go in a config file of curl's (-K),
 * 0600 in the data folder and removed after: the key is never in a command line. Both kinds of auth header are sent
 * (Bearer for OpenAI's style, x-api-key for Anthropic's), so one request suits either; where the list is is guessed
 * from the base URL (Cindy's model discovery), unless the profile says (models_url). */
#include "core/core_internal.h"
#include "core/sched.h"
#include "os/curl.h"
#include "os/env.h"
#include "os/proc.h"
#include <uv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CANDIDATES 5                 /* URLs tried, in order, until one lists models */

typedef struct {
    int64_t seq;
    char *urls[CANDIDATES];
    int nurls;
    char *key;           /* expanded */
    char *cfg;           /* curl's config file */
    char *models, *err;  /* the answer */
} fetch_job;

/* On the pool: a GET of url with curl (os/curl.h). Returns the HTTP status (0: no answer), *out the whole output (the body,
 * then a line with the status; NULL when curl could not run), *err set to a reason when there is no answer. */
int yc_curl_get(const char *cfg, const char *url, const char *key, char **out, size_t *body, char **err) {
    return yc_curl_req(cfg, url, key, NULL, NULL, NULL, out, body, err);
}

/* yc_curl_get with a method, headers of its own (instead of the key's two) and a body (docs/design/product/usage.md Q8) */
int yc_curl_req(const char *cfg, const char *url, const char *key, const char *method, const char *const *headers, const char *data,
                char **out, size_t *body, char **err) {
    int why = YC_CURL_OK, code = yc_curl_run(cfg, url, key, method, headers, data, out, body, &why);
    if (why == YC_CURL_FILE) yc_replace(err, YC_T("core-provider-tmp-failed"));
    else if (why == YC_CURL_MISSING) yc_replace(err, "curl could not be run (is it installed?).");
    else if (why == YC_CURL_SLOW) yc_replace(err, YC_T("core-provider-too-long"));
    return code;
}

/* on the pool: each URL until one lists models */
static void fetch_work(void *u) {
    fetch_job *j = u;
    for (int i = 0; i < j->nurls && !j->models; i++) {
        char *out = NULL;
        size_t body = 0;
        char *why = NULL;
        int code = yc_curl_get(j->cfg, j->urls[i], j->key, &out, &body, &why);
        if (!out && why) { free(j->err); j->err = why; break; }
        free(why);
        char *models = code == 200 ? yc_models_parse(out, body) : NULL;
        if (models && strcmp(models, "[]")) j->models = models;
        else {
            free(models);
            char *e = code ? yc_printf("%s: HTTP %d %.*s", j->urls[i], code, (int)(out ? yc_utf8_cut(out, body, 200) : 0), out ? out : "")
                           : yc_printf("%s: %.*s", j->urls[i], out ? (int)yc_utf8_cut(out, strlen(out), 200) : 9, out ? out : "no answer");
            free(j->err);
            j->err = e;   /* the last one's reason, if none answers */
            if (code == 401 || code == 403) { free(out); break; }   /* the key: other URLs will not do better */
        }
        free(out);
    }
}

static void fetch_after(void *u, bool ran) {
    fetch_job *j = u;
    yc_msg *m = yc_msg_new(EV_PROVIDER_MODELS);
    m->seq = j->seq;
    m->i1 = ran && j->models;
    m->s1 = yc_strdup(j->models ? NULL : j->err ? j->err : YC_T("core-provider-no-models"));
    m->s2 = yc_strdup(j->models);
    yc_emit(m);   /* to the client that asked (route.c) */
    for (int i = 0; i < j->nurls; i++) free(j->urls[i]);
    free(j->key); free(j->cfg); free(j->models); free(j->err);
    free(j);
}

/* CMD_PROVIDER_MODELS: url, key (empty: the stored one of agent), models_url (empty: guessed), seq the client's */
void yc_provider_models(int64_t seq, const char *url, const char *key, const char *agent, const char *models_url) {
    fetch_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->seq = seq;
    j->nurls = yc_models_urls(url, models_url, j->urls, CANDIDATES);
    const yc_agent *a = agent && *agent ? yc_agent_find(agent) : NULL;
    const char *raw = key && *key ? key : a ? a->key : NULL;
    char *missing = NULL;
    j->key = raw ? yc_agent_expand(raw, &missing) : NULL;
    if (raw && !j->key) j->err = yc_t("core-agent-env-missing", url ? url : "?", missing ? missing : "?");
    free(missing);
    static unsigned counter;
    j->cfg = yc_printf("%s/curl-%u-%u.cfg", CORE.data_dir, (unsigned)uv_os_getpid(), ++counter);
    if (!j->nurls || j->err) {
        if (!j->err) j->err = yc_strdup(YC_T("core-provider-no-url"));
        fetch_after(j, true);
        return;
    }
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_NET, .key = "provider-models", .seconds = YC_CURL_SECONDS + 5 }, fetch_work, fetch_after, j);
}

/* at start: a config file left by a core that ended mid-request (it holds a key) */
static void sweep_work(void *u) {
    char *dir = u;
    uv_fs_t req;
    if (uv_fs_scandir(NULL, &req, dir, 0, NULL) < 0) { uv_fs_req_cleanup(&req); return; }
    uv_dirent_t e;
    int seen = 0;
    while (uv_fs_scandir_next(&req, &e) != UV_EOF && seen++ < 100000) {   /* bounded, whatever is there */
        size_t len = strlen(e.name);
        if (e.type != UV_DIRENT_FILE || strncmp(e.name, "curl-", 5) || len < 9 || strcmp(e.name + len - 4, ".cfg")) continue;
        char *path = yc_printf("%s/%s", dir, e.name);
        remove(path);
        free(path);
    }
    uv_fs_req_cleanup(&req);
}

static void sweep_done(void *u, bool ran) { (void)ran; free(u); }

void yc_provider_sweep(void) {
    if (!CORE.data_dir) return;
    yc_sched(&(yc_task_opts){ .lane = YC_LANE_IO, .prio = YC_PRIO_BACKGROUND, .key = "provider-sweep" }, sweep_work, sweep_done, yc_strdup(CORE.data_dir));
}
