#ifndef YC_REMOTE_INTERNAL_H
#define YC_REMOTE_INTERNAL_H
#include "core/core_internal.h"
#include "core/remote/access.h"

yc_msg *rc_preferences(void);
bool rc_preference_allowed(const yc_msg *cmd);
#include "proto/route.h"
#include "core/res.h"
#include "base/sha256.h"
#include <sqlite3.h>
#include <string.h>
#include <time.h>

enum { RC_LOCAL, RC_ADMIN, RC_PAIR, RC_CHECK, RC_WEB, RC_SSH, RC_TOOLS };
enum { RC_READ = 1, RC_OPERATE = 2 };
typedef struct {
    int kind, role;
    bool terminal_view;
    uint32_t generation;
    char device[33], label[129];
    int64_t project, last, revision;
} rc_peer;
extern rc_peer rc_peers[YC_CLIENTS + 1];
extern sqlite3 *rc_store;

static inline bool rc_eq(const char *a, const char *b) { return a && b && !strcmp(a,b); }
static inline bool rc_hex(const char *a, size_t n) { return a && strlen(a) == n && strspn(a, "abcdef0123456789") == n; }
static inline void rc_hash(const char *s, char out[65]) {
    unsigned char hash[32];
    yc_sha256_of(s, strlen(s), hash);
    yc_hex(hash, sizeof hash, out);
}
static inline yc_msg *rc_event(uint32_t id, const char *name) {
    yc_msg *e = yc_msg_new(EV_REMOTE);
    e->to = yc_client_bit(id);
    e->s1 = yc_strdup(name);
    return e;
}
bool rc_project(const rc_peer *p, int64_t project);
bool rc_thread(const rc_peer *p, int64_t thread);
char *rc_message_files(int kind, const char *input, const char *wanted);
bool rc_root(const rc_peer *p, int64_t root);
bool rc_resource(const rc_peer *p, const yc_msg *m);
bool rc_web_conversation(const yc_msg *cmd, const yc_thread *t);
bool rc_web_new_options(const char *agent, const char *options);
void rc_control(yc_msg *m);
void rc_touch(rc_peer *p);
void rc_logout(uint32_t id);
void rc_state(uint32_t mask, yc_thread *t);
#endif
