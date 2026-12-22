#ifndef RCODE_TOOL_MENU_H
#define RCODE_TOOL_MENU_H

/* Windows 版自带的工具箱的命令。来源是 packaging/windows/toolbox.json，编译时放进程序，首次使用时读取一次。
 * 托盘菜单、状态栏和命令面板共用这一份。其他系统上工具箱是单独安装的插件，这里一条也没有。 */
#include "ui/lang/tr.h"
#include <stddef.h>

enum { TOOL_IN_MENU = 1, TOOL_IN_PALETTE = 2 };
typedef struct { char id[24]; int title, menu_title, where; } tool_command;   /* title: TR_* */

#ifdef _WIN32
enum { TOOL_COMMANDS = 24 };                 /* 清单里最多读这么多条 */
const tool_command *tool_command_at(int where, int i);   /* 放在 where 的第 i 条，没有时为 NULL */
#else
enum { TOOL_COMMANDS = 0 };
static inline const tool_command *tool_command_at(int where, int i) { (void)where; (void)i; return NULL; }
#endif

#endif
