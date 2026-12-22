/* rcode's MCP service for the agents it runs (mcp.c): start once the loop runs, stop at quit. The drivers
 * pass yc_mcp_claude_config / the port and token to the agents they start.
 * 关闭跨会话工具后只提供本会话的页面预览和发布。 */
#ifndef YC_MCP_H
#define YC_MCP_H
#include <stdint.h>
#include <yyjson.h>

void yc_mcp_start(void);
void yc_mcp_stop(void);
int yc_mcp_port(void);                     /* 0: not listening */
const char *yc_mcp_token(int64_t thread);  /* this run's token for the thread's agent; NULL none */
char *yc_mcp_claude_config(int64_t thread);   /* the --mcp-config file for it (malloc'd path), NULL none */
struct yc_thread;
/* Claude 的内置可视化服务走当前子进程的控制通道，兼容与主机不共享网络的会话。 */
typedef void (*yc_mcp_answer)(struct yc_thread *,const char *request,const char *body);
void yc_mcp_visual(struct yc_thread *t,const char *request,yyjson_val *message,yc_mcp_answer answer);
void yc_mcp_visual_cancel(struct yc_thread *t,const char *request);
void yc_mcp_turn_ended(struct yc_thread *t);  /* a wait for it answered */
void yc_mcp_forget(struct yc_thread *t);      /* J58: a thread going: its report held for its git facts dropped */

#endif
