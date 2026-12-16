#ifndef RCODE_TOOL_STORE_H
#define RCODE_TOOL_STORE_H
#include "proto/msg.h"
/* 仅在串行数据库任务中使用。失败返回 NULL，读写都不接触工作台数据库。 */
typedef struct {
    char *counts;
    char id[80];
    uint64_t version;
    int more,added,skipped;
} yc_tool_page;
char *yc_tool_store(const char *root, const yc_msg *request, yc_tool_page *page);
#endif
