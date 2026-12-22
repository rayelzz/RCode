#ifndef RCODE_MCP_NAMES_H
#define RCODE_MCP_NAMES_H

#include <stdbool.h>
#include <string.h>

/* Claude 的页面工具已占用 rcode，跨会话服务须用不同的名字。 */
#define RCODE_CLAUDE_THREADS "rcode_threads"

static inline bool yc_mcp_builtin_name(const char *name) {
    return name && (!strcmp(name, "rcode") || !strcmp(name, RCODE_CLAUDE_THREADS) || !strcmp(name, "ycode"));
}

#endif
