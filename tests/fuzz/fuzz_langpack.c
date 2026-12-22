/* A plugin's language file (ui/lang/pack.c), any bytes: refused, or every message it has is written out with exactly the
 * variables the interface gives that message (tr.c asserts on one it does not have). */
#include "ui/lang/pack.h"
#include "ui/lang/tr.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    int used = 0, bad = 0, unknown = 0;
    yc_tr_pack *p = yc_tr_pack_parse((const char *)data, size, &used, &bad, &unknown);
    if (!p) return 0;
    if (!yc_tr_pack_tag(p)[0] || strlen(yc_tr_pack_tag(p)) > 15 || yc_tr_pack_base(p) < 0 || used < 0 || bad < 0 || unknown < 0) abort();
    yc_tr_set_locale(yc_tr_pack_base(p));
    int have = 0;
    for (int id = 0; id < TR_COUNT; id++) {
        if (!yc_tr_pack_text(p, id)) continue;
        have++;
        yc_tr_use(NULL);
        static char names[16][64];
        yc_targ args[16];
        int n = 0;
        yc_tr_set_locale(YC_TR_EN_US);
        for (const char *s = yc_tr_tables[YC_TR_EN_US][id]; *s && n < 16; s++) {
            if (*s != '\x01' && *s != '\x03') continue;
            size_t len = strcspn(s + 1, "\x02");
            if (len >= sizeof names[0]) continue;
            memcpy(names[n], s + 1, len);
            names[n][len] = 0;
            args[n] = (yc_targ){ names[n], *s == '\x03' ? NULL : "x", (long long)(size % 23) };
            n++;
        }
        yc_tr_set_locale(yc_tr_pack_base(p));
        yc_tr_use(p);
        char out[300], small[7];
        yc_tr_fmt(out, sizeof out, id, n, args);
        yc_tr_fmt(small, sizeof small, id, n, args);
        if (strlen(out) >= sizeof out || strlen(small) >= sizeof small) abort();
        for (const char *s = out; *s; s++) if (*s >= 1 && *s <= 6) abort();   /* (tr.c's own marks never show) */
        if (yc_tr_kinds[id] != 2 && !yc_tr(id)) abort();
    }
    if (have != used) abort();
    yc_tr_use(NULL);
    yc_tr_pack_free(p);
    return 0;
}
