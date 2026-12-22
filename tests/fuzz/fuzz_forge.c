/* gh's JSON about pull requests and issues (core/git/forgeparse.c), any bytes: the first line is the key, the rest what gh
 * printed. What comes out reads back whole as records (proto/forge.c), within the limits; the same bytes read as records,
 * and as gh's words when it failed. */
#include "base/util.h"
#include "core/git/forgeparse.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const char *all = (const char *)data, *nl = size ? memchr(all, '\n', size) : NULL;
    const char *f[YC_FORGE_FIELDS], *p = all;
    size_t taken = 0;
    while (yc_forge_next(&p, all + size, f)) for (int i = 0; i < YC_FORGE_FIELDS; i++) taken += strlen(f[i]);   /* (untrusted: a core of another build) */
    if (taken > size) abort();
    char *text = yc_strndup(all, size), *why = yc_forge_why((int)(size & 7), text);
    if (!why || !*why || strlen(why) > 700) abort();
    free(why);
    free(text);
    if (!nl) return 0;
    char *key = yc_strndup(all, (size_t)(nl - all));
    yc_forge_spec s;
    if (yc_forge_spec_parse(key, &s)) {
        size_t n = 0;
        char *out = yc_forge_records(&s, nl + 1, size - (size_t)(nl + 1 - all), &n);
        int rows = 0, notes = 0;
        if (!out && n) abort();
        for (const char *q = p = out; out && p < out + n; q = p) {
            int tag = yc_forge_next(&p, out + n, f);
            if (!tag || p <= q) abort();   /* it reads back whole */
            rows += tag == FR_ROW;
            notes += tag == FR_NOTE;
            if (tag == FR_NOTE && strlen(f[FN_TEXT]) > YC_FORGE_NOTE + 3) abort();
            if (tag == FR_BODY && strlen(f[0]) > YC_FORGE_BODY + 3) abort();
        }
        if (rows > YC_FORGE_LIST || notes > YC_FORGE_NOTES) abort();
        free(out);
    }
    free(key);
    return 0;
}
