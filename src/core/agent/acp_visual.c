/* 有些 ACP 客户端接受 MCP 配置，却只把文字交给模型。给本轮回复一个明确的页面边界。 */
#include "core/agent/acp_visual.h"
#include "base/sha256.h"
#include "core/core_internal.h"
#include "core/mcp/html.h"
#include "core/mcp/html_source.h"
#include <stdlib.h>
#include <string.h>

static const char closing[] = "</rcode-visual>";

char *yc_acp_visual_prompt(yc_acp_visual *page, const char *text) {
    yc_buf_free(&page->content);
    page->oversized = false;
    page->publishing = false;
    page->marker[0] = 0;
    unsigned char bytes[6];
    if (*text == '/' || uv_random(NULL, NULL, bytes, sizeof bytes, 0, NULL)) return yc_strdup(text);
    char id[13];
    yc_hex(bytes, sizeof bytes, id);
    yc_snprintf(page->marker, sizeof page->marker, "<rcode-visual id=\"%s\">", id);
    return yc_printf("（RCode 回复规则）%s需要展示时，直接以 %s 开头，接内嵌样式和脚本的 HTML，"
                     "以 %s 结束，再写简短结论。页面前不要加文字或代码围栏，图片用内嵌数据。"
                     "高度由内容决定，禁用 vh、vb、vmax 和根元素百分比高度。"
                     "RCode 会自动测量并展示。已用 html_render 发布时不要重复输出。\n\n%s",
                     yc_html_when, page->marker, closing, text);
}

void yc_acp_visual_chunk(yc_acp_visual *page, yc_thread *t, const char *id, const char *text) {
    if (page->oversized) return;
    if (!*page->marker) {
        yc_ev_text(t, false, id, text, strlen(text));
        return;
    }
    /* 只在回复开头匹配这一次的标记。普通文字一旦排除前缀，就恢复流式输出。 */
    yc_buf *b = &page->content;
    size_t n = strlen(text);
    size_t marker_len = strlen(page->marker);
    if (b->len < marker_len) {
        size_t check = n < marker_len - b->len ? n : marker_len - b->len;
        if (memcmp(text, page->marker + b->len, check)) {
            page->marker[0] = 0;
            yc_ev_text(t, false, id, b->p, b->len);
            yc_buf_free(b);
            yc_ev_text(t, false, id, text, n);
            return;
        }
    }
    if (b->len + n > 4u * YC_PAGE_INLINE_CHARS + 4096) {
        page->oversized = true;
        yc_buf_free(b);
        return;
    }
    yc_buf_append(b, text, n);
}

bool yc_acp_visual_finish(yc_acp_visual *page, yc_thread *t, const char *stop) {
    if (!*page->marker) return false;
    size_t prefix = strlen(page->marker);
    page->marker[0] = 0;
    if (page->content.len < prefix && !page->oversized) {
        yc_ev_text(t, false, NULL, page->content.p, page->content.len);
        yc_buf_free(&page->content);
        return false;
    }
    if (!stop || strcmp(stop, "end_turn") || t->cancel_at || t->turn_result == YC_TURN_DECLINED) {
        yc_buf_free(&page->content);
        return false;
    }
    char *body = yc_buf_take(&page->content);
    char *end = page->oversized ? NULL : strstr(body + prefix, closing);
    if (!end || end == body + prefix) {
        free(body);
        yc_ev_turn_ended(t, NULL, page->oversized ? "交互页过大，请精简后重试" : "交互页内容不完整，请重新生成");
        return true;
    }
    *end = 0;
    char *caption = end + strlen(closing);
    caption += strspn(caption, " \t\r\n");
    /* 客户端已成功调用工具时，以正式页面为准。 */
    for (int i = t->nitems - 1; i >= 0 && t->items[i].kind != IT_USER; i--) {
        if (t->items[i].kind == IT_HTML) {
            yc_ev_text(t, false, NULL, caption, strlen(caption));
            free(body);
            return false;
        }
    }
    page->publishing = true;
    yc_html_publish_inline(t, body + prefix, caption);
    free(body);
    return true;
}
