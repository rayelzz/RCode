#ifndef YC_HTML_SOURCE_H
#define YC_HTML_SOURCE_H
#include <stdbool.h>
#include <stddef.h>
#include <yyjson.h>

#define YC_PAGE_MAX (25u << 20)
#define YC_PAGE_IMAGE_MAX (10u << 20)
#define YC_PAGE_INLINE_CHARS 512000

/* 上传的内联页面一律不替调用方读取磁盘，除非本轮具有等价权限。 */
char *yc_html_prepare(const char *html, const char *path, const char *private_dir, bool local,
                      yyjson_mut_doc *doc, yyjson_mut_val *missing, const char **error);
/* 直接回复使用独占的可写副本，仅在样式中修正依赖视口高度的长度。 */
char *yc_html_prepare_inline(char *html, const char **error);
bool yc_html_id(const char *id);
bool yc_html_chars(const char *s, size_t limit);
#endif
