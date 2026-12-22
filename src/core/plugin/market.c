/* The marketplace: one signed file (source.h) that lists its plugins, kept in <data>/plugins/market.txt so the page shows at
 * once and without a network. Asked for again when the page is looked at and the copy is over an hour old, and every six
 * hours while a plugin from it is installed ("plugins.autoUpdate" on), when newer versions that can do nothing new are put in on their
 * own. The signature is checked each time, the kept copy's too; an index older than the one had (its serial) is not taken. */
#include "core/core_internal.h"
#include "core/plugin/plugins.h"
#include "core/plugin/source.h"
#include "core/res.h"
#include "core/sched.h"
#include "core/update/manifest.h"
#include "os/proc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>
#include <yyjson.h>

#ifndef YCODE_VERSION_TEXT
#define YCODE_VERSION_TEXT "0.0.0-dev"
#endif
#ifdef __APPLE__
#define CURL "/usr/bin/curl"
#else
#define CURL "curl"
#endif

#define FIRST_MS (20 * 1000)
#define EVERY_MS (6 * 3600 * 1000)
#define STALE_S 3600                   /* looked at with a copy older than this: asked for again */
#define RETRY_S 60                     /* after a failure, at most this often on its own */
#define FILE_MAX (YC_PLUG_INDEX_MAX + YC_UPD_SIG_MAX)

enum { IDLE, CHECKING, OK, FAILED };
static const char *const STATES[] = { "idle", "checking", "ok", "failed" };

static struct {
    yc_plug_index idx;
    bool have, loaded;                 /* an index held; the kept copy was looked at */
    int state;
    int64_t at, tried;                 /* when the index held came, when one was last asked for */
    char *error;                       /* a message */
    bool busy, asked, again;           /* again: asked for while the copy was being read */
    uv_timer_t timer;
    bool timer_on;
} M;

const char *yc_market_ca(void) {
    const char *ca = getenv("YCODE_UPDATE_CACERT");
    return ca && *ca ? ca : NULL;
}

/* the address and the key; NULL none (a self test without a marketplace of its own never asks the real one) */
static const char *source(const char **key) {
    *key = RCODE_MARKET_KEY;
#ifndef RCODE_RELEASE
    if (getenv("RCODE_MARKET_URL")) { *key = getenv("RCODE_MARKET_PUBKEY"); return *key ? getenv("RCODE_MARKET_URL") : NULL; }
#endif
    if (getenv("YCODE_SELFTEST")) return NULL;
    return **key ? RCODE_MARKET_URL : NULL;
}

const yc_plug_offer *yc_market_offer(const char *id) { return M.have ? yc_plug_offer_of(&M.idx, id) : NULL; }

bool yc_market_newer(const yc_plugin *p) {
    const yc_plug_offer *x = p->from == YC_PLUGIN_MARKET ? yc_market_offer(p->def.id) : NULL;
    return x && x->fits && yc_version_cmp_text(x->version, p->def.version) > 0;
}

/* ---- getting it ---- */

typedef struct {
    char *url, *key, *path;
    bool fetch;                        /* else the kept copy */
    int64_t have;                      /* the serial held, -1 none */
    yc_plug_index idx;
    int64_t at;
    bool ok, same;                     /* same: not newer than what is held */
    const char *why;
} market_job;

static void market_work(void *u) {
    market_job *j = u;
    unsigned char keyid[8], pk[32];
    char *text = NULL;
    size_t n = 0, nsig = 0;
    j->why = YC_T("core-plugin-market-unreachable");
    if (j->fetch) {
        const char *ca = yc_market_ca();
        char *argv[] = { CURL, "-q", "-fsSL", "--proto", "=https", "--proto-redir", "=https", "--max-time", "20", "-A", "rcode/" YCODE_VERSION_TEXT,
                         j->url, ca ? "--cacert" : NULL, (char *)ca, NULL };
        bool cut = false;
        if (yc_run_bytes_head(NULL, argv, &text, &n, FILE_MAX, &cut) != 0 || cut) { free(text); return; }
        j->at = (int64_t)yc_now();
    } else {
        text = yc_read_file(j->path, FILE_MAX, &n);
        uv_fs_t st;
        if (uv_fs_stat(NULL, &st, j->path, NULL) == 0) j->at = (int64_t)st.statbuf.st_mtim.tv_sec;
        uv_fs_req_cleanup(&st);
    }
    if (!text) return;
    const char *why = NULL;
    j->why = YC_T("core-plugin-market-bad");
    if (yc_upd_pubkey(j->key, strlen(j->key), keyid, pk) && yc_plug_signed_split(text, n, &nsig) &&
        yc_upd_verify(keyid, pk, text + nsig, n - nsig, text, nsig, &why)) {   /* (nothing of it is read before this) */
        char mine[YC_VERSION_MAX + 1];
        yc_snprintf(mine, sizeof mine, "%.*s", (int)strcspn(YCODE_VERSION_TEXT, "-+"), YCODE_VERSION_TEXT);
        j->ok = yc_plug_index_parse(text + nsig, n - nsig, YC_PLUGIN_PLATFORM, mine, &j->idx);
        j->same = j->ok && j->idx.serial <= j->have;
        if (j->ok && !j->same && j->fetch) {
            char *dir = yc_plugins_path("");
            if (yc_mkdirs(dir)) yc_write_atomic(j->path, text, n);
            free(dir);
        }
    } else fprintf(stderr, "ycode plugins: the marketplace's index: %s\n", why ? why : "not signed");
    free(text);
}

static void start(bool fetch);

static void update_on_their_own(void) {
    if (!yc_setting_bool("plugins.autoUpdate", true)) return;
    for (int i = 0; i < yc_plugins_n(); i++) {
        const yc_plugin *p = yc_plugin_nth(i);
        if (!yc_market_newer(p)) continue;
        const yc_plug_offer *x = yc_market_offer(p->def.id);
        if (yc_plug_rights_grew(p->rights, x->rights) || (p->hold && !strcmp(p->hold, x->version))) continue;
        yc_plugin_get(p->def.id, true);
    }
}

static void market_after(void *u, bool ran) {
    market_job *j = u;
    M.busy = false;
    bool fetched = j->fetch, asked = M.asked;
    if (!fetched) M.loaded = true;
    if (ran && j->ok) {
        if (!j->same) {
            yc_plug_index_free(&M.idx);
            M.idx = j->idx;
            memset(&j->idx, 0, sizeof j->idx);
            M.have = true;
            yc_res_invalidate((yc_rkey){ RK_MARKET, 0, 0, NULL });
        }
        M.at = j->at;
        M.state = OK;
        yc_replace(&M.error, NULL);
        if (fetched) update_on_their_own();
    } else if (fetched) {
        M.state = FAILED;
        yc_replace(&M.error, j->why);
        if (asked && M.have) yc_toast(j->why, 2);   /* (with nothing to show, the page itself says why) */
        yc_res_invalidate((yc_rkey){ RK_MARKET, 0, 0, NULL });
    } else M.state = IDLE;
    if (fetched) M.asked = false;
    free(j->url); free(j->key); free(j->path);
    yc_plug_index_free(&j->idx);
    free(j);
    if (M.again) { M.again = false; start(true); }
    yc_plugins_told();
    yc_moved_market(fetched);
}

static void start(bool fetch) {
    const char *key, *url = source(&key);
    if (!CORE.data_dir) return;
    if (M.busy) { M.again |= fetch; return; }
    if (!url || strncmp(url, "https://", 8)) {
        M.loaded = true;
        M.state = FAILED;
        yc_replace(&M.error, YC_T("core-plugin-market-off"));
        return;
    }
    market_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    j->url = yc_strdup(url);
    j->key = yc_strdup(key);
    j->path = yc_plugins_path("market.txt");
    j->fetch = fetch;
    j->have = M.have ? M.idx.serial : -1;
    M.busy = true;
    if (fetch) { M.state = CHECKING; M.tried = (int64_t)yc_now(); }
    yc_sched(&(yc_task_opts){ .lane = fetch ? YC_LANE_NET : YC_LANE_IO, .prio = YC_PRIO_VISIBLE, .key = "plugins:market", .seconds = 30 }, market_work, market_after, j);
}

void yc_market_refresh(bool asked) {
    if (!M.loaded) start(false);   /* the kept copy first: its serial is what a new one has to pass */
    M.asked |= asked;
    start(true);
    yc_plugins_told();
}

/* ---- RK_MARKET, and what RK_PLUGINS says of it ---- */

char *yc_res_market_now(yc_rkey key, size_t *n, char **err) {
    (void)key;
    int64_t now = (int64_t)yc_now();
    bool old = !M.have || now - M.at > STALE_S;
    if (!M.loaded || (old && !M.busy && now - M.tried > RETRY_S)) {
        if (!M.loaded && !M.busy) start(false);
        if (!M.loaded || old) start(true);
        yc_plugins_told();
    }
    if (M.have) { *n = strlen(M.idx.json); return yc_strdup(M.idx.json); }
    if (M.state == FAILED && !M.busy) { *err = yc_strdup(M.error ? M.error : ""); return NULL; }
    return NULL;   /* (market_after says when there is one) */
}

void yc_market_state(void *doc, void *obj) {
    yyjson_mut_obj_add_str(doc, obj, "state", STATES[M.state]);
    yyjson_mut_obj_add_int(doc, obj, "at", M.at);
    if (M.error) yyjson_mut_obj_add_strcpy(doc, obj, "error", M.error);
}

/* ---- the timer ---- */

static void on_timer(uv_timer_t *t) {
    bool any = yc_moved_waiting();
    for (int i = 0; i < yc_plugins_n() && !any; i++) any = yc_plugin_nth(i)->from == YC_PLUGIN_MARKET;
    if (any && yc_setting_bool("plugins.autoUpdate", true)) yc_market_refresh(false);
    uv_timer_start(t, on_timer, EVERY_MS, 0);
}

void yc_market_start(void) {
    if (M.timer_on || !CORE.data_dir) return;
    uv_timer_init(&CORE.loop, &M.timer);
    uv_unref((uv_handle_t *)&M.timer);
    M.timer_on = true;
    const char *first = getenv("RCODE_MARKET_FIRST_MS");   /* (tests: sooner) */
    uv_timer_start(&M.timer, on_timer, first && *first ? (uint64_t)atoll(first) : FIRST_MS, 0);
}

void yc_market_stop(void) {
    if (M.timer_on) { uv_close((uv_handle_t *)&M.timer, NULL); M.timer_on = false; }
}
