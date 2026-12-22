/* A panel from a plugin's program (core/plugin/paneldef.c), any bytes: refused, or JSON the window can read, no deeper and
 * no larger than the limits, each node of a type it draws. */
#include "core/plugin/paneldef.h"
#include "core/plugin/plugdef.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

static int count(yyjson_val *list, int depth) {
    if (depth > YC_PANEL_DEPTH) abort();
    int n = 0;
    yyjson_val *v;
    size_t i, all;
    yyjson_arr_foreach(list, i, all, v) {
        yyjson_val *act = yyjson_obj_get(v, "do"), *with = yyjson_obj_get(v, "with");
        if (!yyjson_is_str(yyjson_obj_get(v, "type")) || (act && !yc_plug_name_ok(yyjson_get_str(act)))) abort();
        if (with && (!act || yyjson_get_len(with) > YC_PANEL_WITH || yyjson_get_str(with)[0] != '{')) abort();
        n += 1 + (int)yyjson_arr_size(yyjson_obj_get(v, "options")) + count(yyjson_obj_get(v, "children"), depth + 1);
    }
    return n;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    size_t n = 0;
    char *s = yc_panel_read((const char *)data, size, &n);
    if (!s) { if (n) abort(); return 0; }
    yyjson_doc *d = yyjson_read(s, n, 0);
    yyjson_val *list = yyjson_obj_get(yyjson_doc_get_root(d), "children");
    if (!yyjson_is_arr(list) || count(list, 1) > YC_PANEL_NODES) abort();
    yyjson_doc_free(d);
    free(s);
    return 0;
}
