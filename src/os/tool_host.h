/* 工具箱自己的进程，以及它所属的 RCode（src/toolbox）。系统把录屏、辅助功能这些授权记在 RCode 名下。 */
#ifndef RCODE_TOOL_HOST_H
#define RCODE_TOOL_HOST_H
#include <stdbool.h>

/* 没有窗口的进程的主循环。每次 yc_host_wake 之后，woken 在主线程运行一次。 */
void yc_host_run(void (*woken)(void));
void yc_host_wake(void);            /* 任意线程 */
void yc_host_stop(void);            /* 任意线程，yc_host_run 随后返回 */
void yc_host_front(void);           /* 弹出系统对话框之前 */

/* 启动工具箱的 RCode。直接运行的调试程序没有应用包，路径为 NULL，名称和标识用 DEV 的。 */
const char *yc_host_path(void);     /* "/Applications/RCode.app" */
const char *yc_host_name(void);     /* "RCode" */
const char *yc_host_id(void);       /* "com.rayelzz.rcode" */
void yc_host_icon(void);            /* 工具窗口在程序坞里用 RCode 的图标 */
bool yc_host_active(void);          /* RCode 在最前面 */
#endif
