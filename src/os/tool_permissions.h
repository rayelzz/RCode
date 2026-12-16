#ifndef RCODE_TOOL_PERMISSIONS_H
#define RCODE_TOOL_PERMISSIONS_H
#include <stdbool.h>

typedef enum {
    YC_PERM_MIC, YC_PERM_SPEECH, YC_PERM_AX, YC_PERM_SCREEN, YC_PERM_CAMERA, YC_PERM_INPUT, YC_PERM_COUNT
} yc_permission;
typedef enum {
    YC_PERM_ASK, YC_PERM_GRANTED, YC_PERM_DENIED, YC_PERM_RESTRICTED
} yc_permission_state;

/* 读取永远不会弹窗。只有用户主动点击某一行后才能发起申请。 */
yc_permission_state yc_permission_read(yc_permission permission);
bool yc_permission_request(yc_permission permission,const char *guide,const char *drag,const char *close);
int yc_permission_pending(void);
#endif
