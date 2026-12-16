/* CMake 从 packaging/channels.conf 传入版本身份。单文件检查与测试默认使用 DEV。 */
#ifndef RCODE_CHANNEL_H
#define RCODE_CHANNEL_H
#include <stdbool.h>
#ifndef RCODE_APP_NAME
#define RCODE_APP_NAME "RCode DEV"
#define RCODE_BUNDLE_ID "com.rayelzz.rcode.dev"
#define RCODE_HOME_NAME ".rcode-dev"
#endif
#define RCODE_COMPONENTS RCODE_APP_NAME " 组件"
#define RCODE_WT_BRANCH_PREFIX "rcode/"
bool yc_channel_init(void);
#endif
