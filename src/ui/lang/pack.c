/* pack.h: a language file's messages made into tr.c's patterns (gen-i18n.py's encoding, done here at run time). */
#include "ui/lang/pack.h"
#include "ui/lang/tr.h"
#include "base/util.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

enum { PLURAL_ONE, PLURAL_OTHER, PLURAL_ZERO_ONE, PLURAL_SLAVIC };

struct yc_tr_pack {
    char tag[16];
    int base, plural;
    char *texts;                 /* the patterns, one after another, each NUL ended */
    unsigned *at;                /* per id: its place in texts plus one, 0 none */
};

/* ---- one message ---- */

typedef struct { const char *p, *end; char *out; size_t n, cap; const char *source; int depth; } comp;

static void space(comp *c) { while (c->p < c->end && (*c->p == ' ' || *c->p == '\n' || *c->p == '\t')) c->p++; }

static bool emit(comp *c, const char *s, size_t n) {
    if (n > c->cap - c->n - 1) return false;
    memcpy(c->out + c->n, s, n);
    c->n += n;
    c->out[c->n] = 0;
    return true;
}

static bool given(const comp *c, const char *name, size_t n) {   /* the interface gives this message that variable: its English pattern has it */
    if (n == 8 && !memcmp(name, "platform", 8)) return true;
    for (const char *p = c->source; *p; p++)
        if ((*p == '\x01' || *p == '\x03') && !strncmp(p + 1, name, n) && p[1 + n] == '\x02') return true;
    return false;
}

static bool word(char ch, bool first) { return (ch >= 'a' && ch <= 'z') || (!first && ((ch >= '0' && ch <= '9') || ch == '_')); }

static bool text(comp *c, bool variant);

static bool placeable(comp *c) {   /* just past its "{" */
    space(c);
    if (c->p < c->end && *c->p == '"') {
        const char *s = ++c->p;
        while (c->p < c->end && *c->p != '"') c->p++;
        if (c->p >= c->end || !emit(c, s, (size_t)(c->p - s))) return false;
        c->p++;
        space(c);
        return c->p < c->end && *c->p++ == '}';
    }
    if (c->p >= c->end || *c->p++ != '$') return false;
    const char *name = c->p;
    while (c->p < c->end && word(*c->p, c->p == name)) c->p++;
    size_t n = (size_t)(c->p - name);
    if (!n || !given(c, name, n)) return false;
    space(c);
    if (c->p < c->end && *c->p == '}') { c->p++; return emit(c, "\x01", 1) && emit(c, name, n) && emit(c, "\x02", 1); }
    if (c->end - c->p < 2 || c->p[0] != '-' || c->p[1] != '>' || c->depth >= 4) return false;
    c->p += 2;
    if (!emit(c, "\x03", 1) || !emit(c, name, n) || !emit(c, "\x02", 1)) return false;
    c->depth++;
    int stars = 0;
    for (;;) {
        space(c);
        if (c->p >= c->end) return false;
        if (*c->p == '}') { c->p++; break; }
        bool star = *c->p == '*';
        if (star) { c->p++; stars++; }
        if (c->p >= c->end || *c->p++ != '[') return false;
        while (c->p < c->end && *c->p == ' ') c->p++;
        const char *key = c->p;
        while (c->p < c->end && ((*c->p >= 'a' && *c->p <= 'z') || (*c->p >= 'A' && *c->p <= 'Z') || (*c->p >= '0' && *c->p <= '9') || *c->p == '_' || *c->p == '-')) c->p++;
        size_t k = (size_t)(c->p - key);
        while (c->p < c->end && *c->p == ' ') c->p++;
        if (!k || k > 24 || c->p >= c->end || *c->p++ != ']') return false;
        while (c->p < c->end && *c->p == ' ') c->p++;
        if (!emit(c, "\x04", 1) || (star && !emit(c, "*", 1)) || !emit(c, key, k) || !emit(c, "\x02", 1)) return false;
        if (!text(c, true) || !emit(c, "\x05", 1)) return false;
    }
    c->depth--;
    return stars == 1 && emit(c, "\x06", 1);
}

/* text up to its end; a variant's ends before the next key or the select's "}" */
static bool text(comp *c, bool variant) {
    while (c->p < c->end) {
        char ch = *c->p;
        if (ch == '{') { c->p++; if (!placeable(c)) return false; continue; }
        if (ch == '}') return variant;
        if (variant && (ch == ' ' || ch == '\n')) {   /* space before a key or the end is not the text's */
            const char *q = c->p;
            while (q < c->end && (*q == ' ' || *q == '\n')) q++;
            if (q < c->end && (*q == '}' || *q == '[' || (*q == '*' && q + 1 < c->end && q[1] == '['))) { c->p = q; if (*q != '}') return true; continue; }
        }
        if (variant && ch == '[') return true;
        if ((unsigned char)ch < 7 || !emit(c, &ch, 1)) return false;
        c->p++;
    }
    return !variant;
}

/* ---- the file ---- */

yc_tr_pack *yc_tr_pack_parse(const char *json, size_t n, int *used, int *bad, int *unknown) {
    *used = *bad = *unknown = 0;
    yyjson_doc *d = n && n <= YC_TR_PACK_MAX ? yyjson_read(json, n, 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(d), *messages = yyjson_obj_get(root, "messages"), *k, *v;
    const char *tag = yyjson_get_str(yyjson_obj_get(root, "tag")), *plural = yyjson_get_str(yyjson_obj_get(root, "plural"));
    if (!tag || !*tag || strlen(tag) >= 16 || !yyjson_is_obj(messages)) { yyjson_doc_free(d); return NULL; }
    yc_tr_pack *p = calloc(1, sizeof *p);
    if (!p || !(p->at = calloc(TR_COUNT, sizeof *p->at))) abort();
    yc_snprintf(p->tag, sizeof p->tag, "%s", tag);
    int base = yc_tr_match(yyjson_get_str(yyjson_obj_get(root, "base")));
    p->base = base < 0 ? YC_TR_EN_US : base;
    p->plural = !plural || !strcmp(plural, "one") ? PLURAL_ONE : !strcmp(plural, "zero-one") ? PLURAL_ZERO_ONE : !strcmp(plural, "slavic") ? PLURAL_SLAVIC : PLURAL_OTHER;
    yc_buf all = { 0 };
    char out[YC_TR_PACK_MESSAGE * 2], shown[YC_TR_PACK_MESSAGE];
    size_t i, max;
    yyjson_obj_foreach(messages, i, max, k, v) {
        const char *s = yyjson_get_str(v);
        int id = yc_tr_find(yyjson_get_str(k));
        if (id < 0) { ++*unknown; continue; }
        size_t len = yyjson_get_len(v);
        comp c = { s, s ? s + len : NULL, out, 0, sizeof out, yc_tr_tables[YC_TR_EN_US][id], 0 };
        out[0] = 0;
        if (!s || !len || len > YC_TR_PACK_MESSAGE || strlen(s) != len || p->at[id] || !text(&c, false)) { ++*bad; continue; }
        const char *keep = out;
        if (yc_tr_kinds[id] != 2) {   /* a message with no variable is shown as it is: what depends on the system is filled in now */
            yc_tr_pattern(shown, sizeof shown, p, out);
            keep = shown;
        }
        p->at[id] = (unsigned)all.len + 1;
        yc_buf_append(&all, keep, strlen(keep) + 1);
        ++*used;
    }
    p->texts = all.len ? yc_buf_take(&all) : yc_strdup("");
    yc_buf_free(&all);
    yyjson_doc_free(d);
    return p;
}

void yc_tr_pack_free(yc_tr_pack *p) {
    if (!p) return;
    free(p->texts); free(p->at); free(p);
}

const char *yc_tr_pack_tag(const yc_tr_pack *p) { return p->tag; }
int yc_tr_pack_base(const yc_tr_pack *p) { return p->base; }
const char *yc_tr_pack_text(const yc_tr_pack *p, int id) { return p->at[id] ? p->texts + p->at[id] - 1 : NULL; }

const char *yc_tr_pack_plural(const yc_tr_pack *p, long long n) {
    if (n < 0) n = -n;
    switch (p->plural) {
    case PLURAL_ONE: return n == 1 ? "one" : "other";
    case PLURAL_ZERO_ONE: return n < 2 ? "one" : "other";
    case PLURAL_SLAVIC:
        if (n % 10 == 1 && n % 100 != 11) return "one";
        return n % 10 >= 2 && n % 10 <= 4 && !(n % 100 >= 12 && n % 100 <= 14) ? "few" : "many";
    default: return "other";
    }
}
