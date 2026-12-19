/* CMake 从 packaging/channels.conf 传入版本身份。单文件检查与测试默认使用 DEV。 */
#ifndef RCODE_CHANNEL_H
#define RCODE_CHANNEL_H
#include <stdbool.h>
#ifndef RCODE_APP_NAME
#define RCODE_APP_NAME "RCode DEV"
#define RCODE_BUNDLE_ID "com.rayelzz.rcode.dev"
#define RCODE_HOME_NAME ".rcode-dev"
#endif
#ifndef RCODE_WIN_STEM
#ifdef RCODE_RELEASE
#define RCODE_WIN_STEM "rcode"
#define RCODE_WIN_RUN "rcode-tray"
#else
#define RCODE_WIN_STEM "rcode-dev"
#define RCODE_WIN_RUN "rcode-dev-tray"
#endif
#endif
#define RCODE_COMPONENTS RCODE_APP_NAME " 组件"
#define RCODE_WT_BRANCH_PREFIX "rcode/"
bool yc_channel_init(void);
#ifdef _WIN32
/* A product-managed path must not resolve through a reparse point or another
 * product's profile. Empty is permitted for a missing optional override. */
bool yc_windows_channel_path(const char *path);
bool yc_windows_product_running(void);
bool yc_windows_installed(void);
int yc_windows_forget_profile(void);
#endif
#endif
