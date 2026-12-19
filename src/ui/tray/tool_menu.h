#ifndef RCODE_TOOL_MENU_H
#define RCODE_TOOL_MENU_H

#include "ui/lang/tr_ids.h"
#include <stdbool.h>

/* 菜单栏、状态栏和输入框共用。只有从输入框打开工具时才有目标草稿。 */
static const struct { int label; const char *action; bool draft; } tool_menu[] = {
    { TR_toolbox_shot, "shot", true },
#ifdef _WIN32
    { TR_toolbox_ocr, "ocr", true },
    { TR_toolbox_shot_translate, "shotTranslate", true },
#endif
    { TR_toolbox_record, "record", false },
    { TR_toolbox_voice, "voice", true },
    { TR_tools_run, "translate", false },
    { TR_toolbox_clipboard, "clipboard", false },
    { TR_toolbox_notes, "notes", false },
};
enum { TOOL_MENU_COUNT = sizeof tool_menu / sizeof *tool_menu };

#endif
