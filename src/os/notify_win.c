/* 用 Windows 通知区投递消息。点击只定位会话，审批始终在工作台内完成。 */
#ifdef _WIN32
#include "os/win32.h"
#include "os/notify.h"
#include "os/desktop_win.h"
#include "os/wake.h"
#include "base/util.h"
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>

#define WM_RCODE_NOTICE (WM_APP + 11)
typedef struct { UINT serial; char id[128]; } item;
static item pending[YC_NOTIFY_ANSWERS], answers[YC_NOTIFY_ANSWERS];
static unsigned first, count, serial;
static HWND listener;
static HICON icon;

static void remove_item(item *p) {
    if (!p->serial) return;
    NOTIFYICONDATAW n={0};
    n.cbSize=sizeof n; n.hWnd=listener; n.uID=p->serial;
    KillTimer(listener,n.uID);
    Shell_NotifyIconW(NIM_DELETE,&n);
    p->serial=0;
}

static LRESULT CALLBACK on_notice(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg!=WM_RCODE_NOTICE && msg!=WM_TIMER) return DefWindowProcW(w,msg,wp,lp);
    item *p=&pending[wp%YC_NOTIFY_ANSWERS];
    if (!p->serial || p->serial!=wp) return 0;
    if (msg==WM_TIMER || lp==NIN_BALLOONTIMEOUT || lp==NIN_BALLOONHIDE) remove_item(p);
    else if (lp==NIN_BALLOONUSERCLICK || lp==WM_LBUTTONUP) {
        answers[(first+count)%YC_NOTIFY_ANSWERS]=*p;
        if (count<YC_NOTIFY_ANSWERS) count++;
        else first=(first+1)%YC_NOTIFY_ANSWERS;
        remove_item(p);
        yc_desktop_raise();
        yc_wake_ui();
    }
    return 0;
}

static void cleanup(void) {
    for (int i=0;i<YC_NOTIFY_ANSWERS;i++) remove_item(&pending[i]);
    DestroyWindow(listener);
    listener=NULL;
}

bool yc_notify_init(const char *allow_label, const char *reject_label) {
    (void)allow_label; (void)reject_label;
    if (listener) return true;
    WNDCLASSW wc={0};
    wc.hInstance=GetModuleHandleW(NULL);
    wc.lpfnWndProc=on_notice;
    wc.lpszClassName=L"RCodeNotifications";
    RegisterClassW(&wc);
    icon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(1));
    if (!icon) icon=LoadIconW(NULL,MAKEINTRESOURCEW(32512));
    listener=CreateWindowExW(0,wc.lpszClassName,NULL,0,0,0,0,0,HWND_MESSAGE,NULL,wc.hInstance,NULL);
    if (listener) atexit(cleanup);
    return listener!=NULL;
}

void yc_notify_remove(const char *id) {
    for (int i=0;i<YC_NOTIFY_ANSWERS;i++)
        if (pending[i].serial && !strcmp(id,pending[i].id)) remove_item(&pending[i]);
}

static void copy_text(wchar_t *out,int cap,const char *text) {
    wchar_t *wide=yc_wide(text?text:"");
    if (wide) {
        lstrcpynW(out,wide,cap);
        if (cap>1 && IS_HIGH_SURROGATE(out[cap-2])) out[cap-2]=0;
        free(wide);
    }
}

void yc_notify_post(const char *id,const char *title,const char *body,bool ask) {
    (void)ask;
    if (!listener || !id || !*id) return;
    yc_notify_remove(id);
    if (!++serial) ++serial;
    item *p=&pending[serial%YC_NOTIFY_ANSWERS];
    remove_item(p);
    p->serial=serial;
    yc_snprintf(p->id,sizeof p->id,"%s",id);
    NOTIFYICONDATAW n={0};
    n.cbSize=sizeof n; n.hWnd=listener; n.uID=serial; n.hIcon=icon;
    n.uFlags=NIF_INFO|NIF_ICON|NIF_MESSAGE;
    n.uCallbackMessage=WM_RCODE_NOTICE;
    n.dwInfoFlags=NIIF_INFO|NIIF_RESPECT_QUIET_TIME;
    copy_text(n.szInfoTitle,ARRAYSIZE(n.szInfoTitle),title);
    copy_text(n.szInfo,ARRAYSIZE(n.szInfo),body && *body?body:title);
    if (Shell_NotifyIconW(NIM_ADD,&n)) SetTimer(listener,serial,120000,NULL);
    else p->serial=0;
}

bool yc_notify_take(char *id,size_t cap,int *action) {
    if (!count) return false;
    yc_snprintf(id,cap,"%s",answers[first].id);
    *action=YC_NOTIFY_OPEN;
    first=(first+1)%YC_NOTIFY_ANSWERS;
    count--;
    return true;
}

int yc_notify_status(void) { return listener?YC_NOTIFY_ALLOWED:YC_NOTIFY_NONE; }
void yc_notify_refresh(void) { yc_wake_ui(); }
void yc_notify_request(void) { yc_wake_ui(); }
#endif
