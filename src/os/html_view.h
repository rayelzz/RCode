/* 会话负责排版，平台负责网页视图的生命周期和系统事件。所有调用都在 UI 线程。 */
#ifndef YC_HTML_VIEW_H
#define YC_HTML_VIEW_H
#include <stdbool.h>
#include <stddef.h>
typedef struct { float x,y,w,h; bool circle; } yc_page_box;
#if defined(__APPLE__) || defined(RCODE_WEBVIEW2)
void yc_html_view_start(void *window);
void yc_html_view_stop(void);
void yc_html_view_theme(bool dark,const char *variables);
#ifdef RCODE_WEBVIEW2
bool yc_html_view_enabled(const char *id);
#endif
int yc_html_view_height(const char *id);
void yc_html_view_place(const char *id,const char *ref,const char *source,size_t bytes,
                        yc_page_box rect,yc_page_box clip,float zoom);
void yc_html_view_finish(const yc_page_box *holes,int count,bool blocked);
bool yc_html_view_capture(unsigned char *rgba,int width,int height);
bool yc_html_view_test(int step);
#endif
#endif
