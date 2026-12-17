#if defined(_WIN32) && defined(RCODE_WEBVIEW2)
#include "os/webview_win.h"
#include "os/html_preview.h"
#include "base/util.h"
#include <yyjson.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char yc_html_measure[];
static yc_webview preview;
typedef struct { yyjson_doc *measure; int captured; } result;

static void receive(yc_webview *w,const char *text) {
    result *r=w->user;
    if (!strcmp(text,"capture-ok")) r->captured=1;
    else if (!strcmp(text,"capture-failed")) r->captured=-1;
    else if (!r->measure) {
        yyjson_doc *d=yyjson_read(text,strlen(text),0);
        if (d && yyjson_is_obj(yyjson_doc_get_root(d))) r->measure=d;
        else yyjson_doc_free(d);
    }
}
static bool pump(ULONGLONG until) {
    MSG msg;
    while (PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) {
        if (msg.message==WM_QUIT) return false;
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    if (GetTickCount64()>=until) return false;
    MsgWaitForMultipleObjects(0,NULL,FALSE,12,QS_ALLINPUT);
    return true;
}
int yc_html_preview(int width,const char *appearance,const char *theme) {
    enum { max_page=24*1024*1024, max_png=24*1024*1024 };
    if (width && (width<240 || width>1600)) return 2;
    char *page=malloc(max_page+1);
    if (!page) return 2;
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
    size_t n=fread(page,1,max_page+1,stdin);
    if (!n||n>max_page||ferror(stdin)) {free(page);return 2;}
    char *encoded=yc_base64((const unsigned char *)(page),n);free(page);
    char *vars=yc_base64((const unsigned char *)(theme?theme:"{}"),theme?strlen(theme):2);
    char *doc=yc_printf("<!doctype html><meta charset=utf-8><style>body{margin:0;overflow:hidden}</style>"
        "<body><script>%s\nmeasurePage('%s',%d,'%s',JSON.parse(atob('%s')),"
        "x=>window.chrome.webview.postMessage(x))</script>",
        yc_html_measure,encoded,width,!strcmp(appearance,"dark")?"dark":"light",vars);
    free(encoded);free(vars);
    HRESULT com=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    if (FAILED(com)) {free(doc);return 3;}
    int status=3;
    HWND w=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"RCode Preview",
                           WS_POPUP,-20000,-20000,width?width:1144,800,NULL,NULL,GetModuleHandleW(NULL),NULL);
    IStream *stream=NULL;
    result r={0};
    yyjson_mut_doc *out=NULL;
    if (!w) {free(doc);goto done;}
    ShowWindow(w,SW_SHOWNOACTIVATE);
    yc_webview_bounds(&preview,(RECT){0,0,width?width:1144,800});
    char *root=yc_data_dir(),*folder=yc_printf("%s/tmp/webview2-preview",root);
    if (!yc_webview_open(&preview,w,folder,doc,receive,&r)) {free(root);free(folder); goto done;}
    free(root);free(folder);
    ULONGLONG until=GetTickCount64()+(width?18500:5500);
    while (!r.measure && !preview.failed && pump(until)) {}
    if (!r.measure) goto done;
    out=yyjson_doc_mut_copy(r.measure,NULL);
    if (!out) goto done;
    if (width) {
        status=4;
        int h=(int)yyjson_get_int(yyjson_obj_get(yyjson_doc_get_root(r.measure),"capturedHeight"));
        if (h<1 || h>4000) goto done;
        SetWindowPos(w,NULL,0,0,width,h,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        yc_webview_bounds(&preview,(RECT){0,0,width,h});
        ULONGLONG settle=GetTickCount64()+90;
        while (pump(settle)) {}
        if (FAILED(CreateStreamOnHGlobal(NULL,TRUE,&stream)) || !yc_webview_capture(&preview,stream)) goto done;
        while (!r.captured && pump(until)) {}
        STATSTG stat;
        LARGE_INTEGER zero={0};
        if (r.captured!=1 || FAILED(IStream_Stat(stream,&stat,STATFLAG_NONAME)) ||
            !stat.cbSize.QuadPart || stat.cbSize.QuadPart>max_png || FAILED(IStream_Seek(stream,zero,STREAM_SEEK_SET,NULL))) goto done;
        ULONG count=(ULONG)stat.cbSize.QuadPart, actual=0;
        char *png=malloc(count);
        if (!png) goto done;
        HRESULT read=IStream_Read(stream,png,count,&actual);
        static const unsigned char signature[]={137,80,78,71,13,10,26,10};
        if (FAILED(read)||actual!=count||count<8||memcmp(signature,png,8)) {free(png);goto done;}
        char *text=yc_base64((const unsigned char *)(png),count);free(png);
        yyjson_mut_obj_add_strcpy(out,yyjson_mut_doc_get_root(out),"png",text);
        free(text);
    }
    size_t len=0;
    char *reply=yyjson_mut_write(out,0,&len);
    status=reply && fwrite(reply,1,len,stdout)==len ? 0 : 5;
    free(reply);
done:
    yyjson_mut_doc_free(out); yyjson_doc_free(r.measure);
    if (stream) IStream_Release(stream);
    yc_webview_close(&preview);
    if (w) DestroyWindow(w);
    CoUninitialize();
    return status;
}
#endif
