#if defined(_WIN32) && defined(RCODE_WEBVIEW2)
#include "os/webview_win.h"
#include "base/channel.h"
#include "base/util.h"
#include "os/win32.h"
#include <shlwapi.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef HRESULT (STDAPICALLTYPE *create_env_fn)(PCWSTR,PCWSTR,ICoreWebView2EnvironmentOptions *,
                    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
typedef HRESULT (STDAPICALLTYPE *version_fn)(PCWSTR,LPWSTR *);
static create_env_fn create_env;
static int has_runtime;

/* The loader is a checked redistributable beside this exact executable.
 * Windows search paths, the current workspace and arbitrary DLL paths do not
 * participate. A missing loader or runtime is an ordinary text fallback. */
bool yc_webview_runtime(void) {
    if (has_runtime) return has_runtime > 0;
    has_runtime=-1;
    wchar_t path[32768];
    DWORD count=GetModuleFileNameW(NULL,path,sizeof path/sizeof *path);
    if (!count || count>=sizeof path/sizeof *path) return false;
    wchar_t *name=wcsrchr(path,L'\\');
    if (!name || (size_t)(name-path)+24>=sizeof path/sizeof *path) return false;
    wcscpy(name+1,L"WebView2Loader.dll");
    HMODULE module=LoadLibraryExW(path,NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    version_fn version=(version_fn)(void *)GetProcAddress(module,"GetAvailableCoreWebView2BrowserVersionString");
    create_env=(create_env_fn)(void *)GetProcAddress(module,"CreateCoreWebView2EnvironmentWithOptions");
    LPWSTR found=NULL;
    if (version && create_env && SUCCEEDED(version(NULL,&found)) && found && *found) has_runtime=1;
    CoTaskMemFree(found);
    return has_runtime>0;
}

static const GUID unknown={0,0,0,{0xc0,0,0,0,0,0,0,0x46}};
/* The IIDs are those of the pinned Microsoft SDK callback interfaces. Each
 * callback captures the context generation, so a disposed card cannot accept
 * completion, resources or messages on behalf of a later card. */
#define HANDLER(T,P,UUID,...) \
    typedef struct { T iface; LONG count; yc_webview *w; unsigned generation; } P; \
    static const GUID P##_iid=UUID; \
    static ULONG STDMETHODCALLTYPE P##_add(T *p) { return (ULONG)InterlockedIncrement(&((P*)p)->count); } \
    static ULONG STDMETHODCALLTYPE P##_release(T *p) { LONG n=InterlockedDecrement(&((P*)p)->count); if (!n) free(p); return (ULONG)n; } \
    static HRESULT STDMETHODCALLTYPE P##_query(T *p,REFIID id,void **out) { \
        *out=NULL; if (!IsEqualIID(id,&unknown)&&!IsEqualIID(id,&P##_iid)) return E_NOINTERFACE; \
        P##_add(p); *out=p; return S_OK; } \
    static HRESULT STDMETHODCALLTYPE P##_invoke(T *p,__VA_ARGS__); \
    static T##Vtbl P##_vt={P##_query,P##_add,P##_release,P##_invoke}; \
    static T *P##_new(yc_webview *w) { P *p=calloc(1,sizeof *p); if (!p) return NULL; \
        p->iface.lpVtbl=&P##_vt; p->count=1;p->w=w;p->generation=w->generation;return &p->iface; }

#define IID7(a,b,c,d,e,f,g,h,i,j,k) {a,b,c,{d,e,f,g,h,i,j,k}}
#define LIVE(P) ((P*)p)->generation==((P*)p)->w->generation
HANDLER(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,env_cb,
        IID7(0x4e8a3389,0xc9d8,0x4bd2,0xb6,0xb5,0x12,0x4f,0xee,0x6c,0xc1,0x4d),
        HRESULT result,ICoreWebView2Environment *env)
HANDLER(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,view_cb,
        IID7(0x6c4819f3,0xc9b7,0x4260,0x81,0x27,0xc9,0xf5,0xbd,0xe7,0xf6,0x8c),
        HRESULT result,ICoreWebView2Controller *view)
HANDLER(ICoreWebView2WebResourceRequestedEventHandler,resource_cb,
        IID7(0xab00b74c,0x15f1,0x4646,0x80,0xe8,0xe7,0x63,0x41,0xd2,0x5d,0x71),
        ICoreWebView2 *view,ICoreWebView2WebResourceRequestedEventArgs *args)
HANDLER(ICoreWebView2NavigationStartingEventHandler,nav_cb,
        IID7(0x9adbe429,0xf36d,0x432b,0x9d,0xdc,0xf8,0x88,0x1f,0xbd,0x76,0xe3),
        ICoreWebView2 *view,ICoreWebView2NavigationStartingEventArgs *args)
HANDLER(ICoreWebView2NewWindowRequestedEventHandler,window_cb,
        IID7(0xd4c185fe,0xc81c,0x4989,0x97,0xaf,0x2d,0x3f,0xa7,0xab,0x56,0x51),
        ICoreWebView2 *view,ICoreWebView2NewWindowRequestedEventArgs *args)
HANDLER(ICoreWebView2WebMessageReceivedEventHandler,message_cb,
        IID7(0x57213f19,0x00e6,0x49fa,0x8e,0x07,0x89,0x8e,0xa0,0x1e,0xcb,0xd2),
        ICoreWebView2 *view,ICoreWebView2WebMessageReceivedEventArgs *args)
HANDLER(ICoreWebView2CapturePreviewCompletedHandler,capture_cb,
        IID7(0x697e05e9,0x3d8f,0x45fa,0x96,0xf4,0x8f,0xfe,0x1e,0xde,0xda,0xf5),
        HRESULT result)

static HRESULT STDMETHODCALLTYPE resource_cb_invoke(ICoreWebView2WebResourceRequestedEventHandler *p,ICoreWebView2 *view,
                                                     ICoreWebView2WebResourceRequestedEventArgs *args) {
    (void)view;
    yc_webview *w=((resource_cb*)p)->w;
    if (!(LIVE(resource_cb))) return S_OK;
    ICoreWebView2WebResourceRequest *request=NULL;
    LPWSTR uri=NULL,method=NULL;
    HRESULT ok=ICoreWebView2WebResourceRequestedEventArgs_get_Request(args,&request);
    if (SUCCEEDED(ok) && request) {
        ICoreWebView2WebResourceRequest_get_Uri(request,&uri);
        ICoreWebView2WebResourceRequest_get_Method(request,&method);
    }
    bool host=!w->served && uri && method && !wcscmp(uri,w->uri) && !wcscmp(method,L"GET") && w->document;
    IStream *stream=host ? SHCreateMemStream((const BYTE*)w->document,(UINT)strlen(w->document)) : NULL;
    ICoreWebView2WebResourceResponse *response=NULL;
    host=host && stream;
    static const wchar_t policy[]= L"Content-Type: text/html; charset=utf-8\r\n"
         L"Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\n"
         L"Content-Security-Policy: default-src 'none'; frame-src about:; script-src 'unsafe-inline'; "
         L"style-src 'unsafe-inline'; img-src data: blob:; media-src data: blob:; font-src data:; "
         L"form-action 'none'; base-uri 'none'\r\n";
    ok=ICoreWebView2Environment_CreateWebResourceResponse(w->env,stream,host?200:403,
         host?L"OK":L"Blocked",policy,&response);
    if (SUCCEEDED(ok) && response) {
        ok=ICoreWebView2WebResourceRequestedEventArgs_put_Response(args,response);
        ICoreWebView2WebResourceResponse_Release(response);
        if (host && SUCCEEDED(ok)) w->served=true;
    }
    if (stream) IStream_Release(stream);
    if (request) ICoreWebView2WebResourceRequest_Release(request);
    CoTaskMemFree(uri); CoTaskMemFree(method);
    return ok;
}
static HRESULT STDMETHODCALLTYPE nav_cb_invoke(ICoreWebView2NavigationStartingEventHandler *p,ICoreWebView2 *view,
                                               ICoreWebView2NavigationStartingEventArgs *args) {
    (void)view;
    yc_webview *w=((nav_cb*)p)->w;
    LPWSTR uri=NULL;
    ICoreWebView2NavigationStartingEventArgs_get_Uri(args,&uri);
    bool allowed=(LIVE(nav_cb)) && uri && (!wcscmp(uri,w->uri) || !wcscmp(uri,L"about:blank") ||
        !wcscmp(uri,L"about:srcdoc") || !wcsncmp(uri,L"about:srcdoc#",13));
    CoTaskMemFree(uri);
    return ICoreWebView2NavigationStartingEventArgs_put_Cancel(args,!allowed);
}
static HRESULT STDMETHODCALLTYPE window_cb_invoke(ICoreWebView2NewWindowRequestedEventHandler *p,ICoreWebView2 *view,
                                                   ICoreWebView2NewWindowRequestedEventArgs *args) {
    (void)p;(void)view;
    return ICoreWebView2NewWindowRequestedEventArgs_put_Handled(args,TRUE);
}
static HRESULT STDMETHODCALLTYPE message_cb_invoke(ICoreWebView2WebMessageReceivedEventHandler *p,ICoreWebView2 *view,
                                                ICoreWebView2WebMessageReceivedEventArgs *args) {
    yc_webview *w=((message_cb*)p)->w;
    if (!(LIVE(message_cb)) || !w->notify || w->view!=view) return S_OK;
    LPWSTR source=NULL,data=NULL;
    ICoreWebView2WebMessageReceivedEventArgs_get_Source(args,&source);
    if (source && !wcscmp(source,w->uri) &&
        SUCCEEDED(ICoreWebView2WebMessageReceivedEventArgs_get_WebMessageAsJson(args,&data)) && data && wcslen(data)<32768) {
        char *msg=yc_utf8(data);
        if (msg) { w->notify(w,msg);free(msg); }
    }
    CoTaskMemFree(source); CoTaskMemFree(data);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE capture_cb_invoke(ICoreWebView2CapturePreviewCompletedHandler *p,HRESULT result) {
    yc_webview *w=((capture_cb*)p)->w;
    if ((LIVE(capture_cb)) && w->notify) w->notify(w,SUCCEEDED(result)?"capture-ok":"capture-failed");
    return S_OK;
}

static bool configure(yc_webview *w) {
    ICoreWebView2Settings *s=NULL;
    if (FAILED(ICoreWebView2_get_Settings(w->view,&s)) || !s) return false;
    ICoreWebView2Settings_put_AreHostObjectsAllowed(s,FALSE);
    ICoreWebView2Settings_put_AreDevToolsEnabled(s,FALSE);
    ICoreWebView2Settings_put_AreDefaultContextMenusEnabled(s,FALSE);
    ICoreWebView2Settings_put_AreDefaultScriptDialogsEnabled(s,FALSE);
    ICoreWebView2Settings_put_IsStatusBarEnabled(s,FALSE);
    ICoreWebView2Settings_put_IsZoomControlEnabled(s,FALSE);
    ICoreWebView2Settings_Release(s);
    EventRegistrationToken token;
    HRESULT rc;
#define ADD(I,CB,E) do { \
        I *h=CB##_new(w); if (!h) return false; \
        rc=ICoreWebView2_add_##E(w->view,h,&token); h->lpVtbl->Release(h); \
        if (FAILED(rc)) return false; \
    } while(0)
    ADD(ICoreWebView2NavigationStartingEventHandler,nav_cb,NavigationStarting);
    ADD(ICoreWebView2NavigationStartingEventHandler,nav_cb,FrameNavigationStarting);
    ADD(ICoreWebView2WebResourceRequestedEventHandler,resource_cb,WebResourceRequested);
    ADD(ICoreWebView2WebMessageReceivedEventHandler,message_cb,WebMessageReceived);
    ADD(ICoreWebView2NewWindowRequestedEventHandler,window_cb,NewWindowRequested);
#undef ADD
    return SUCCEEDED(ICoreWebView2_AddWebResourceRequestedFilter(w->view,L"*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL));
}
static void fail_web(yc_webview *w) {
    w->failed=true;
    if (w->notify) w->notify(w,"engine-failed");
}
static HRESULT STDMETHODCALLTYPE view_cb_invoke(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *p,HRESULT result,
                                                ICoreWebView2Controller *controller) {
    yc_webview *w=((view_cb*)p)->w;
    if (!(LIVE(view_cb))) { if(controller) ICoreWebView2Controller_Close(controller); return S_OK; }
    if (FAILED(result) || !controller) { fail_web(w); return S_OK; }
    w->controller=controller;
    ICoreWebView2Controller_AddRef(controller);
    ICoreWebView2Controller_put_Bounds(controller,w->bounds);
    if (FAILED(ICoreWebView2Controller_get_CoreWebView2(controller,&w->view)) || !w->view || !configure(w)) {
        fail_web(w); ICoreWebView2Controller_Close(controller); return S_OK;
    }
    w->loaded=true;
    if (FAILED(ICoreWebView2_Navigate(w->view,w->uri))) fail_web(w);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE env_cb_invoke(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *p,HRESULT result,
                                               ICoreWebView2Environment *env) {
    yc_webview *w=((env_cb*)p)->w;
    if (!(LIVE(env_cb))) return S_OK;
    if (FAILED(result) || !env) { fail_web(w); return S_OK; }
    w->env=env; ICoreWebView2Environment_AddRef(env);
    ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *h=view_cb_new(w);
    if (!h) { fail_web(w); return S_OK; }
    result=ICoreWebView2Environment_CreateCoreWebView2Controller(env,w->parent,h);
    h->lpVtbl->Release(h);
    if (FAILED(result)) fail_web(w);
    return S_OK;
}

bool yc_webview_open(yc_webview *w,HWND parent,const char *folder,char *doc,
                     void (*notify)(yc_webview*,const char*),void *user) {
    static unsigned serial;
    ++w->generation;
    w->document=doc;w->parent=parent;w->notify=notify;w->user=user;
    w->folder=yc_wide(folder);
    if (!doc || !w->folder || !yc_windows_channel_path(folder) || !yc_webview_runtime()) { w->failed=true; return false; }
    swprintf(w->uri,sizeof w->uri/sizeof *w->uri,L"https://rcode-visual.invalid/p/%lu-%u",
             (unsigned long)GetCurrentProcessId(),++serial);
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *h=env_cb_new(w);
    if (!h) { w->failed=true; return false; }
    HRESULT rc=create_env(NULL,w->folder,NULL,h);
    h->lpVtbl->Release(h);
    if (FAILED(rc)) w->failed=true;
    return !w->failed;
}
void yc_webview_close(yc_webview *w) {
    unsigned next=w->generation+1;
    w->generation=next;
    if (w->controller) ICoreWebView2Controller_Close(w->controller);
    if (w->view) ICoreWebView2_Release(w->view);
    if (w->controller) ICoreWebView2Controller_Release(w->controller);
    if (w->env) ICoreWebView2Environment_Release(w->env);
    free(w->folder);free(w->document);
    memset(w,0,sizeof *w);
    w->generation=next;
}
void yc_webview_bounds(yc_webview *w,RECT b) {
    if (EqualRect(&w->bounds,&b)) return;
    w->bounds=b;
    if (w->controller) ICoreWebView2Controller_put_Bounds(w->controller,b);
}
void yc_webview_visibility(yc_webview *w,bool visible) {
    if (w->controller) ICoreWebView2Controller_put_IsVisible(w->controller,visible);
}
void yc_webview_script(yc_webview *w,const char *js) {
    if (!w->view || w->failed) return;
    wchar_t *script=yc_wide(js);
    if (script) { ICoreWebView2_ExecuteScript(w->view,script,NULL); free(script); }
}
bool yc_webview_capture(yc_webview *w,IStream *stream) {
    if (!w->view) return false;
    ICoreWebView2CapturePreviewCompletedHandler *h=capture_cb_new(w);
    if (!h) return false;
    HRESULT rc=ICoreWebView2_CapturePreview(w->view,COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,stream,h);
    h->lpVtbl->Release(h);
    return SUCCEEDED(rc);
}
#endif
