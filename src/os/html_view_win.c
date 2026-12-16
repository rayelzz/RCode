#if defined(_WIN32) && defined(RCODE_WEBVIEW2)
#include "os/webview_win.h"
#include "os/html_view.h"
#include "os/wake.h"
#include "base/util.h"
#include <yyjson.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern const char yc_visual_host[];
enum { max_cards=8 };

typedef struct {
    char *id;
    HWND child;
    yc_webview page;
    RECT box, clip, shown;
    uint32_t mask_key;
    double applied_zoom;
    double zoom;
    int height, offset, nesting;
    unsigned seen;
    bool ready, full;
} card;
static card slots[max_cards], *expanded;
static HWND main_hwnd;
static bool com_ready;
static char *palette;
static unsigned frame=1;

static RECT area(yc_page_box r,double dpi) {
    return (RECT){(LONG)lround(r.x*dpi),(LONG)lround(r.y*dpi),
                  (LONG)lround((r.x+r.w)*dpi),(LONG)lround((r.y+r.h)*dpi)};
}
static double base_dpi(void) {
    UINT dpi=main_hwnd?GetDpiForWindow(main_hwnd):96;
    return dpi?dpi/96.0:1.0;
}
static const char *theme(void) {
    return palette?palette:"{\"appearance\":\"light\",\"variables\":{}}";
}
static void update_theme(card *c) {
    char *s=yc_printf("window.reply?.theme(%s)",theme());
    yc_webview_script(&c->page,s);free(s);
}
static void focus_back(card *c) {
    HWND focus=GetFocus();
    if(focus && (focus==c->child || IsChild(c->child,focus))) SetFocus(main_hwnd);
}
static void discard(card *c) {
    if (expanded==c) expanded=NULL;
    if (c->child) focus_back(c);
    yc_webview_close(&c->page);
    if (c->child) DestroyWindow(c->child);
    c->child=NULL;free(c->id);c->id=NULL;c->ready=c->full=false;c->height=0;c->offset=-1;c->mask_key=0;c->applied_zoom=0;
    SetRectEmpty(&c->shown);
}
static void receive(yc_webview *w,const char *text) {
    card *c=w->user;
    if (!strcmp(text,"engine-failed")) {yc_wake_ui();return;}
    yyjson_doc *d=yyjson_read(text,strlen(text),0);
    yyjson_val *root=yyjson_doc_get_root(d);
    const char *type=yyjson_get_str(yyjson_obj_get(root,"type"));
    yyjson_val *v=yyjson_obj_get(root,"value");
    if (type && !strcmp(type,"height")) {
        int64_t h=yyjson_get_int(v);
        int n=h<80?80:h>20000?20000:(int)h;
        if (n!=c->height) {c->height=n;yc_wake_ui();}
    } else if (type && !strcmp(type,"ready")) {
        c->ready=true;yc_wake_ui();
    } else if (type && !strcmp(type,"expanded")) {
        c->full=yyjson_get_bool(v);
        if (c->full) expanded=c;
        else if (expanded==c) {expanded=NULL;focus_back(c);}
        yc_wake_ui();
    } else if (type && !strcmp(type,"innerScroll")) c->nesting=(int)yyjson_get_int(v);
    yyjson_doc_free(d);
}
void yc_html_view_start(void *window) {
    main_hwnd=(HWND)window;
    com_ready=SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED));
}
bool yc_html_view_enabled(const char *id) {
    if (!com_ready || !main_hwnd || !yc_webview_runtime()) return false;
    for(int i=0;id && i<max_cards;i++) if (slots[i].id&&!strcmp(slots[i].id,id)) return !slots[i].page.failed;
    return true;
}
void yc_html_view_stop(void) {
    for(int i=0;i<max_cards;i++) discard(&slots[i]);
    free(palette);palette=NULL;
    if (com_ready) CoUninitialize();
    com_ready=false;main_hwnd=NULL;
}
void yc_html_view_theme(bool dark,const char *vars) {
    yc_replace(&palette,NULL);
    palette=yc_printf("{\"appearance\":\"%s\",\"variables\":%s}",dark?"dark":"light",vars?vars:"{}");
    for(int i=0;i<max_cards;i++) if (slots[i].ready) update_theme(&slots[i]);
}
int yc_html_view_height(const char *id) {
    if (id) for(int i=0;i<max_cards;i++) if (slots[i].id && !strcmp(id,slots[i].id)) return slots[i].height;
    return 0;
}
static card *seen_slot(const char *id) {
    card *free_slot=NULL,*old=NULL;
    for(int i=0;i<max_cards;i++) {
        card *s=&slots[i];
        if (s->id && !strcmp(id,s->id)) return s;
        if (!s->id) free_slot=s;
        else if (s!=expanded && s->seen!=frame && (!old || s->seen<old->seen)) old=s;
    }
    if (free_slot) return free_slot;
    if (old) discard(old);
    return old;
}
void yc_html_view_place(const char *id,const char *ref,const char *source,size_t bytes,
                        yc_page_box rect,yc_page_box clip,float zoom) {
    if (!yc_html_view_enabled(id)) return;
    card *c=seen_slot(id);
    if (!c) return;
    double dpi=base_dpi()*zoom;
    c->seen=frame;c->box=area(rect,dpi);c->clip=area(clip,dpi);c->zoom=zoom;
    if (c->id) return;
    c->id=yc_strdup(id);c->height=0;c->offset=-1;c->ready=c->full=false;
    c->child=CreateWindowExW(WS_EX_NOPARENTNOTIFY,L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN,
                           0,0,1,1,main_hwnd,NULL,GetModuleHandleW(NULL),NULL);
    if (!c->child) {c->page.failed=true;return;}
    char *page=yc_base64((const unsigned char *)(source),bytes),*meta=yc_base64((const unsigned char *)(ref),strlen(ref));
    char *html=yc_printf("<!doctype html><meta charset=utf-8><style>html,body{margin:0;overflow:hidden}</style>"
        "<body><main></main><script>%s\nconst decode=s=>new TextDecoder().decode(Uint8Array.from(atob(s),c=>c.charCodeAt(0)));"
        "window.reply=RCodeVisual.mount(document.querySelector('main'),JSON.parse(decode('%s')),"
        "{html:decode('%s'),native:true,theme:%s,signal:(type,value)=>window.chrome.webview.postMessage({type,value})})"
        "</script>",yc_visual_host,meta,page,theme());
    free(page);free(meta);
    char *data=yc_data_dir(),*folder=yc_printf("%s/tmp/webview2-chat",data);
    yc_webview_open(&c->page,c->child,folder,html,receive,c);
    free(data);free(folder);
}
void yc_html_view_finish(const yc_page_box *holes,int count,bool blocked) {
    RECT main={0,0,0,0};
    if (main_hwnd) GetClientRect(main_hwnd,&main);
    if (expanded && expanded->seen!=frame) { expanded->full=false; yc_webview_script(&expanded->page,"window.reply?.close()"); expanded=NULL; }
    for(int i=0;i<max_cards;i++) {
        card *s=&slots[i];
        if (!s->child) continue;
        RECT box=s->full?main:s->box, visible;
        if (blocked || s->seen!=frame || !s->ready || s->page.failed || (expanded && expanded!=s) ||
            !IntersectRect(&visible,&box,s->full?&main:&s->clip) ||
            !IntersectRect(&visible,&visible,&main)) {
            focus_back(s);yc_webview_visibility(&s->page,false);ShowWindow(s->child,SW_HIDE);
            if (s->seen!=frame && frame-s->seen>2) discard(s);
            continue;
        }
        int w=visible.right-visible.left,h=visible.bottom-visible.top;
        uint32_t key=2166136261u;
        for(int k=0;!s->full && k<count;k++) {
            RECT r=area(holes[k],base_dpi()*s->zoom),part;
            if (!IntersectRect(&part,&r,&visible)) continue;
            key=(key^(uint32_t)r.left)*16777619u;key=(key^(uint32_t)r.top)*16777619u;
            key=(key^(uint32_t)r.right)*16777619u;key=(key^(uint32_t)r.bottom)*16777619u;
            key=(key^(uint32_t)holes[k].circle)*16777619u;
        }
        bool move=!EqualRect(&s->shown,&visible);
        if (move || key!=s->mask_key) {
            HRGN region=CreateRectRgn(0,0,w,h);
            if (!s->full) for(int k=0;region && k<count;k++) {
                RECT r=area(holes[k],base_dpi()*s->zoom),cut;
                if (!IntersectRect(&cut,&r,&visible)) continue;
                OffsetRect(&r,-visible.left,-visible.top);
                HRGN hole=holes[k].circle?CreateEllipticRgnIndirect(&r):CreateRectRgnIndirect(&r);
                if (hole) {CombineRgn(region,region,hole,RGN_DIFF);DeleteObject(hole);}
            }
            if (region && !SetWindowRgn(s->child,region,TRUE)) DeleteObject(region);
            s->mask_key=key;s->shown=visible;
        }
        yc_webview_bounds(&s->page,(RECT){box.left-visible.left,box.top-visible.top,
                    box.right-visible.left,box.bottom-visible.top});
        if(s->page.controller && s->applied_zoom!=s->zoom) {
            ICoreWebView2Controller_put_ZoomFactor(s->page.controller,s->zoom);
            s->applied_zoom=s->zoom;
        }
        if (move || !IsWindowVisible(s->child))
            SetWindowPos(s->child,HWND_TOP,visible.left,visible.top,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        yc_webview_visibility(&s->page,true);
        double dpi=base_dpi()*s->zoom;
        int offset=(int)lround((visible.top-box.top)/dpi);
        if (!s->full && s->offset!=offset) {
            s->offset=offset;
            char *js=yc_printf("window.reply?.offset(%d)",offset);
            yc_webview_script(&s->page,js);free(js);
        }
    }
    ++frame;
}
bool yc_html_view_capture(unsigned char *rgba,int width,int height) { (void)rgba;(void)width;(void)height;return false; }
bool yc_html_view_test(int step) { (void)step;return false; }
#endif
