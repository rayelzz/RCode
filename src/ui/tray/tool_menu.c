#include "ui/tray/tool_menu.h"
#ifdef _WIN32
#include "base/util.h"
#include <stdbool.h>
#include <yyjson.h>

extern const unsigned char yc_toolbox_plugin[];
extern const size_t yc_toolbox_plugin_size;

static tool_command commands[TOOL_COMMANDS];
static int count;

static void load(void) {
    static bool done;
    if (done) return;
    done = true;
    yyjson_doc *d = yyjson_read((const char *)yc_toolbox_plugin, yc_toolbox_plugin_size, 0);
    yyjson_val *list = yyjson_obj_get(yyjson_obj_get(yyjson_doc_get_root(d), "contributes"), "commands"), *o;
    size_t i, n;
    yyjson_arr_foreach(list, i, n, o) {
        const char *id = yyjson_get_str(yyjson_obj_get(o, "id")), *title = yyjson_get_str(yyjson_obj_get(o, "title"));
        const char *in_menu = yyjson_get_str(yyjson_obj_get(o, "menuTitle"));
        int tr = title ? yc_tr_find(title) : -1, menu_tr = in_menu ? yc_tr_find(in_menu) : tr;
        int where = (yyjson_is_true(yyjson_obj_get(o, "menu")) ? TOOL_IN_MENU : 0) | (yyjson_is_true(yyjson_obj_get(o, "palette")) ? TOOL_IN_PALETTE : 0);
        if (!id || tr < 0 || !where || count == TOOL_COMMANDS) continue;
        tool_command *c = &commands[count++];
        yc_snprintf(c->id, sizeof c->id, "%s", id);
        c->title = tr;
        c->menu_title = menu_tr < 0 ? tr : menu_tr;
        c->where = where;
    }
    yyjson_doc_free(d);
}

const tool_command *tool_command_at(int where, int i) {
    load();
    for (int k = 0; k < count; k++) if ((commands[k].where & where) && i-- == 0) return &commands[k];
    return NULL;
}
#endif
