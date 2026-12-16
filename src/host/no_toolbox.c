/* 无界面主机与非 macOS 平台不启动桌面工具箱。 */
#include "core/core_internal.h"

void yc_toolbox_start(void) {}
void yc_toolbox_stop(void) {}
void yc_toolbox_settings(void) {}
void yc_toolbox_window(uint32_t client, bool joined) {}
void yc_toolbox_command(const yc_msg *m) { yc_toast(YC_T("core-toolbox-unavailable"), 2); }
