/* 没有自带工具箱的版本：无界面主机，以及把工具箱做成插件的 macOS（src/toolbox）。 */
#include "core/core_internal.h"

void yc_toolbox_start(void) {}
void yc_toolbox_stop(void) {}
void yc_toolbox_window(uint32_t client) { (void)client; }
void yc_toolbox_command(const yc_msg *m) { (void)m; }
