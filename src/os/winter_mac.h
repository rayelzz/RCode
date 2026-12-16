#ifndef RCODE_OS_WINTER_MAC_H
#define RCODE_OS_WINTER_MAC_H
#include <stdint.h>
#include <stdbool.h>

/* 只接收提示所需的名称和类型，不传命令、问题正文或审批选项。 */
typedef struct {
    int64_t thread;
    int seq;
    const char *title, *detail;
} yc_winter_reminder;
void yc_winter_panel(const yc_winter_reminder *message, const char *symbol, bool pet);
bool yc_winter_locked(bool enabled);
bool yc_winter_take(int64_t *thread, int *seq);
#endif
