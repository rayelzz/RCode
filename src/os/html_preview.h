#ifndef YC_HTML_PREVIEW_H
#define YC_HTML_PREVIEW_H
/* 宽度 0 表示只测量各档高度。普通预览向标准输出写入 JSON 与 PNG。 */
int yc_html_preview(int width, const char *appearance, const char *theme);
int yc_html_proxy(void);
#endif
