/* Windows 版自带的工具箱在窗口里的入口。操作在 windows_tools.c，后台在 core/toolbox_win.c。
 * 其他系统上工具箱是单独安装的插件（src/toolbox），这些入口都没有。 */
#include "ui/ui_internal.h"
#ifdef _WIN32
#include "ui/tray/tool_menu.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

static yyjson_doc *settings;

bool ui_toolbox_on(void) { return ui_pref(PREF_PLUGIN_TOOLBOX) != 0; }   /* 关掉以后，入口、快捷键和后台都停用 */

const char *ui_toolbox_value(const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(settings), key));
    return s ? s : "";
}

void ui_toolbox_prefs(const char *json) {
    yyjson_doc_free(settings);
    settings = json ? yyjson_read(json, strlen(json), 0) : NULL;
    ui_win_tool_keys(ui_toolbox_on() && !strcmp(ui_toolbox_value("toolbox.windowsHotkeys"),"on"));
}

void ui_toolbox_set(const char *key, const char *v) {
    if (!v || !*v) { ui_pref_set_json(key, NULL); return; }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_doc_set_root(d, yyjson_mut_strcpy(d,v));
    char *json = yyjson_mut_write(d, 0, NULL);
    if (json) ui_pref_set_json(key, json);
    free(json); yyjson_mut_doc_free(d);
}

void ui_toolbox_run(const char *op, const char *text) { if (ui_toolbox_on()) ui_win_tool(op,text); }

void ui_toolbox_event(const yc_msg *m) { if (m->s1 && !strcmp(m->s1,"win-result")) ui_win_tool_result(m); }

void ui_toolbox_menu(cui_ctx *ui) {
    const tool_command *c;
    if (ui_remote()) { kit_menu_label(ui,SIDE_LABEL("请在本机使用","Local window only")); return; }
    bool keys=!strcmp(ui_toolbox_value("toolbox.windowsHotkeys"),"on");
    for (int i=0;(c=tool_command_at(TOOL_IN_MENU,i));i++) {
        const char *op=c->id;
        const char *shortcut=!strcmp(op,"record")?"Win+Shift+R":!strcmp(op,"voice")?"Win+H":
            !strcmp(op,"clipboard")?"Win+V":keys && !strcmp(op,"shot")?"Ctrl+Alt+A":
            keys && !strcmp(op,"ocr")?"Ctrl+Alt+O":NULL;
        if (kit_menu_item(ui,yc_tr(c->menu_title),.shortcut=shortcut)) ui_win_tool(op,NULL);
    }
    kit_menu_separator(ui);
    if (kit_menu_item(ui,TR(toolbox_setup))) ui_win_tool("keys",NULL);
}
#endif
