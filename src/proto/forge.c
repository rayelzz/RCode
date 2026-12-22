#include "proto/forge.h"
#include <string.h>

int yc_forge_fields(int tag) {
    switch (tag) {
    case FR_REPO: return FR_REPO_FIELDS;
    case FR_ROW: return FR_ROW_FIELDS;
    case FR_MORE: return 0;
    case FR_HEAD: return FR_HEAD_FIELDS;
    case FR_BODY: return 1;
    case FR_NOTE: return FN_FIELDS;
    case FR_CHECK: return FK_FIELDS;
    case FR_FILE: return 3;
    case FR_CUT: return 2;
    default: return -1;
    }
}

int yc_forge_next(const char **p, const char *end, const char *f[YC_FORGE_FIELDS]) {
    for (int i = 0; i < YC_FORGE_FIELDS; i++) f[i] = "";
    if (!*p || *p >= end) return 0;
    int tag = (unsigned char)**p, n = yc_forge_fields(tag);
    if (n < 0) return 0;   /* (records have no length: past one that is not known nothing can be read) */
    const char *at = *p + 1;
    for (int i = 0; i < n; i++) {
        const char *nul = at < end ? memchr(at, 0, (size_t)(end - at)) : NULL;
        if (!nul) return 0;
        f[i] = at;
        at = nul + 1;
    }
    *p = at;
    return tag;
}

bool yc_forge_item(const char *path, bool *pr, int *n) {
    if (!path) return false;
    size_t head = !strncmp(path, "pr#", 3) ? 3 : !strncmp(path, "issue#", 6) ? 6 : 0;
    const char *d = path + head;
    size_t len = strspn(d, "0123456789");
    if (!head || !len || d[len] || len > 10 || *d == '0') return false;
    long long v = 0;
    for (size_t i = 0; i < len; i++) v = v * 10 + (d[i] - '0');
    if (v > 2147483647LL) return false;
    if (pr) *pr = head == 3;
    if (n) *n = (int)v;
    return true;
}
