#ifndef YC_WEBVIEW_WIN_H
#define YC_WEBVIEW_WIN_H
#if defined(_WIN32) && defined(RCODE_WEBVIEW2)
#define COBJMACROS
#include <WebView2.h>
#include <stdbool.h>
#include <stdint.h>

/* STA and message dispatch belong to the caller. Contexts have stable storage
 * until their containing process exits, even when a runtime callback is late. */
typedef struct yc_webview {
    HWND parent;
    ICoreWebView2Environment *env;
    ICoreWebView2Controller *controller;
    ICoreWebView2 *view;
    unsigned generation;
    wchar_t uri[96], *folder;
    char *document;
    RECT bounds;
    bool failed, loaded, served;
    void (*notify)(struct yc_webview *,const char *);
    void *user;
} yc_webview;
bool yc_webview_runtime(void);
bool yc_webview_open(yc_webview *w, HWND parent, const char *folder, char *doc,
                     void (*notify)(yc_webview *, const char *), void *user);
void yc_webview_close(yc_webview *w);
void yc_webview_bounds(yc_webview *w,RECT bounds);
void yc_webview_script(yc_webview *w,const char *js);
void yc_webview_visibility(yc_webview *w,bool visible);
bool yc_webview_capture(yc_webview *w,IStream *stream);
#endif
#endif
