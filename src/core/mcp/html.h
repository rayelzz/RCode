/* 从已认证的工具或当前 ACP 回复接收页面，只能发布到本轮。 */
#ifndef YC_MCP_HTML_H
#define YC_MCP_HTML_H
#include <stdint.h>
#include <stdbool.h>
#include <yyjson.h>
struct yc_thread;
extern const char yc_html_tools[];
extern const char yc_html_when[];
extern const char yc_html_instructions[];
void yc_html_theme(bool dark,const char *json);
bool yc_html_tool(const char *name);
bool yc_html_echo(const char *name);
bool yc_html_unpublished(const struct yc_thread *t);
const char *yc_html_start(struct yc_thread *t, yyjson_val *args, bool publish, bool local, unsigned request,const char *rpc);
void yc_html_publish_inline(struct yc_thread *t, const char *html, const char *caption);
void yc_html_drop(int64_t thread, const char *id);
void yc_html_cancel(unsigned request);
bool yc_mcp_html_pending(unsigned request);
void yc_mcp_html_reply(unsigned request, const char *json, const char *error);
#endif
