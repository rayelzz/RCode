/* Windows 桌面工具。取字只读取用户框选的区域，划词不接管系统剪贴板。 */
#ifdef _WIN32
#define COBJMACROS
#include "os/win32.h"
#include "os/desktop_win.h"
#include "os/wake.h"
#include <windowsx.h>
#include <ole2.h>
#include <initguid.h>
#include <uiautomationclient.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static HWND main_window, listener;
static bool com_owned;
static struct { int op,width,height; char *text; } event;
static struct {
    HWND window;
    HDC dc;
    HGDIOBJ previous;
    HBITMAP image;
    int width,height,mode;
    bool dragging;
    POINT start,end;
} capture;
static struct {
    HWND window;
    DWORD pid;
    IUIAutomationTextRange *range;
    BSTR original;
} selection;

static void post(int op,char *text) {
    free(event.text);
    event.op=op; event.text=text;
    yc_wake_ui();
}
int yc_desktop_event(char **out,int *width,int *height) {
    *width=event.width; *height=event.height;
    int op=event.op;
    *out=event.text;
    event.op=0; event.text=NULL;
    return op;
}

void yc_desktop_raise(void) {
    if (!main_window) return;
    if (IsIconic(main_window)) ShowWindow(main_window,SW_RESTORE);
    ShowWindow(main_window,SW_SHOW);
    SetForegroundWindow(main_window);
}

static RECT region(void) {
    POINT p=capture.start,q=capture.end;
    return (RECT){min(p.x,q.x),min(p.y,q.y),max(p.x,q.x),max(p.y,q.y)};
}
static char *save_region(RECT r) {
    int width=r.right-r.left,height=r.bottom-r.top;
    if (width<3 || height<3 || (uint64_t)width*height>32000000) return NULL;
    BITMAPINFO bi={0};
    bi.bmiHeader.biSize=sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth=width;
    bi.bmiHeader.biHeight=-height;
    bi.bmiHeader.biPlanes=1;
    bi.bmiHeader.biBitCount=32;
    void *pixels=NULL;
    HDC dc=CreateCompatibleDC(capture.dc);
    if (!dc) return NULL;
    HBITMAP image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,NULL,0);
    char *copy=NULL;
    if (image && pixels) {
        HGDIOBJ old=SelectObject(dc,image);
        bool ok=BitBlt(dc,0,0,width,height,capture.dc,r.left,r.top,SRCCOPY);
        GdiFlush();
        SelectObject(dc,old);
        if (ok) {
            unsigned char *b=pixels;
            for (int i=0;i<width*height;i++,b+=4) {
                unsigned char red=b[2]; b[2]=b[0]; b[0]=red; b[3]=255;
            }
            size_t n=(size_t)width*height*4;
            copy=malloc(n);
            if (copy) memcpy(copy,pixels,n);
            event.width=width; event.height=height;
        }
    }
    if (image) DeleteObject(image);
    DeleteDC(dc);
    return copy;
}

static void release_capture(void) {
    if (capture.dc) {
        if (capture.previous) SelectObject(capture.dc,capture.previous);
        DeleteDC(capture.dc);
    }
    if (capture.image) DeleteObject(capture.image);
    memset(&capture,0,sizeof capture);
}
static void close_capture(HWND w) {
    if (capture.window!=w) return;
    capture.window=NULL;
    DestroyWindow(w);
}

static LRESULT CALLBACK capture_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(w,&ps);
        RECT r=region();
        BitBlt(dc,0,0,capture.width,capture.height,capture.dc,0,0,SRCCOPY);
        RECT client;
        GetClientRect(w,&client);
        HBRUSH brush=CreateSolidBrush(RGB(17,21,31));
        HDC shade=CreateCompatibleDC(dc);
        HBITMAP mask=CreateCompatibleBitmap(dc,1,1);
        HGDIOBJ old=SelectObject(shade,mask);
        RECT pixel={0,0,1,1};
        FillRect(shade,&pixel,brush);
        AlphaBlend(dc,0,0,client.right,client.bottom,shade,0,0,1,1,(BLENDFUNCTION){AC_SRC_OVER,0,105,0});
        SelectObject(shade,old); DeleteObject(mask); DeleteDC(shade); DeleteObject(brush);
        if (capture.dragging) {
            int dx=r.right-r.left,dy=r.bottom-r.top;
            BitBlt(dc,r.left,r.top,dx,dy,capture.dc,r.left,r.top,SRCCOPY);
            HBRUSH frame=CreateSolidBrush(RGB(69,152,255));
            FrameRect(dc,&r,frame); DeleteObject(frame);
        } else {
            SetBkMode(dc,TRANSPARENT); SetTextColor(dc,RGB(255,255,255));
            POINT point;
            GetCursorPos(&point); ScreenToClient(w,&point);
            const wchar_t *tip=L"RCode   ·   Esc";
            TextOutW(dc,point.x+16,point.y+12,tip,(int)wcslen(tip));
        }
        EndPaint(w,&ps); return 0;
    }
    case WM_LBUTTONDOWN:
        capture.start=capture.end=(POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        capture.dragging=true; SetCapture(w); return 0;
    case WM_MOUSEMOVE: case WM_LBUTTONUP:
        if (capture.dragging) {
            capture.end=(POINT){max(0,min(capture.width,GET_X_LPARAM(lp))),max(0,min(capture.height,GET_Y_LPARAM(lp)))};
            if (msg==WM_LBUTTONUP) {
                capture.dragging=false; ReleaseCapture();
                RECT r=region();
                if (r.right-r.left>=3 && r.bottom-r.top>=3) post(capture.mode,save_region(r));
                close_capture(w);
            } else InvalidateRect(w,NULL,FALSE);
        }
        return 0;
    case WM_KEYDOWN: if (wp==VK_ESCAPE) close_capture(w); return 0;
    case WM_RBUTTONDOWN: case WM_KILLFOCUS: close_capture(w); return 0;
    case WM_DESTROY: release_capture(); return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
bool yc_desktop_capture(int mode) {
    if (capture.window) return false;
    int x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
    int width=GetSystemMetrics(SM_CXVIRTUALSCREEN),height=GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (width<1 || height<1 || (uint64_t)width*height>96000000) return false;
    HDC dc=GetDC(NULL);
    if (!dc) return false;
    capture.width=width; capture.height=height; capture.mode=mode;
    capture.dc=CreateCompatibleDC(dc);
    capture.image=CreateCompatibleBitmap(dc,width,height);
    if (capture.image && capture.dc) capture.previous=SelectObject(capture.dc,capture.image);
    bool ok=capture.previous && BitBlt(capture.dc,0,0,width,height,dc,x,y,SRCCOPY|CAPTUREBLT);
    ReleaseDC(NULL,dc);
    if (ok) capture.window=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"RCodeCapture",L"RCode",WS_POPUP,
                x,y,width,height,NULL,NULL,GetModuleHandleW(NULL),NULL);
    if (!capture.window) { release_capture(); return false; }
    ShowWindow(capture.window,SW_SHOW);
    SetForegroundWindow(capture.window); SetFocus(capture.window);
    return true;
}

void yc_desktop_forget(void) {
    if (selection.range) IUIAutomationTextRange_Release(selection.range);
    SysFreeString(selection.original);
    memset(&selection,0,sizeof selection);
}
static IUIAutomationTextRange *focused_range(void) {
    IUIAutomation *a=NULL;
    IUIAutomationElement *el=NULL;
    IUIAutomationTextPattern *pattern=NULL;
    IUIAutomationTextRangeArray *list=NULL;
    IUIAutomationTextRange *range=NULL;
    BOOL password=TRUE;
    int count=0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_CUIAutomation,NULL,CLSCTX_INPROC_SERVER,&IID_IUIAutomation,(void **)&a)) &&
        SUCCEEDED(IUIAutomation_GetFocusedElement(a,&el)) && el &&
        SUCCEEDED(IUIAutomationElement_get_CurrentIsPassword(el,&password)) && !password &&
        SUCCEEDED(IUIAutomationElement_GetCurrentPatternAs(el,UIA_TextPatternId,&IID_IUIAutomationTextPattern,(void **)&pattern)) && pattern &&
        SUCCEEDED(IUIAutomationTextPattern_GetSelection(pattern,&list)) && list &&
        SUCCEEDED(IUIAutomationTextRangeArray_get_Length(list,&count)) && count==1)
        IUIAutomationTextRangeArray_GetElement(list,0,&range);
    if (list) IUIAutomationTextRangeArray_Release(list);
    if (pattern) IUIAutomationTextPattern_Release(pattern);
    if (el) IUIAutomationElement_Release(el);
    if (a) IUIAutomation_Release(a);
    return range;
}
static char *read_selection(void) {
    yc_desktop_forget();
    selection.window=GetForegroundWindow();
    GetWindowThreadProcessId(selection.window,&selection.pid);
    if (!selection.pid || selection.pid==GetCurrentProcessId()) return NULL;
    selection.range=focused_range();
    if (!selection.range || FAILED(IUIAutomationTextRange_GetText(selection.range,16385,&selection.original)) ||
        !selection.original || !*selection.original || SysStringLen(selection.original)>16384) {
        yc_desktop_forget(); return NULL;
    }
    return yc_utf8(selection.original);
}

bool yc_desktop_replace(const char *text) {
    DWORD pid=0;
    if (!selection.range || !text || !*text || strlen(text)>16000) return false;
    GetWindowThreadProcessId(selection.window,&pid);
    if (!pid || pid!=selection.pid || !SetForegroundWindow(selection.window) || GetForegroundWindow()!=selection.window) return false;
    IUIAutomationTextRange *now=focused_range();
    BSTR s=NULL; BOOL same=FALSE;
    VARIANT ro; VariantInit(&ro);
    bool ok=now && SUCCEEDED(IUIAutomationTextRange_Compare(selection.range,now,&same)) && same &&
        SUCCEEDED(IUIAutomationTextRange_GetAttributeValue(now,UIA_IsReadOnlyAttributeId,&ro)) &&
        ro.vt==VT_BOOL && !ro.boolVal && SUCCEEDED(IUIAutomationTextRange_GetText(now,16385,&s)) &&
        s && !wcscmp(s,selection.original);
    VariantClear(&ro); SysFreeString(s);
    if (now) IUIAutomationTextRange_Release(now);
    if (!ok) return false;
    wchar_t *wide=yc_wide(text);
    if (!wide) return false;
    UINT len=(UINT)wcslen(wide);
    INPUT *keys=calloc(2*len,sizeof *keys);
    if (!keys) { free(wide); return false; }
    for (UINT i=0;i<2*len;i++) {
        keys[i].type=INPUT_KEYBOARD; keys[i].ki.wScan=wide[i/2];
        keys[i].ki.dwFlags=KEYEVENTF_UNICODE|(i%2?KEYEVENTF_KEYUP:0);
    }
    ok=GetForegroundWindow()==selection.window && SendInput(2*len,keys,sizeof *keys)==2*len;
    free(wide); free(keys); yc_desktop_forget();
    return ok;
}

bool yc_desktop_shortcut(int op) {
    if (GetForegroundWindow()!=main_window) return false;
    WORD code[]={VK_LWIN,VK_SHIFT,'R'};
    int n=op==WIN_RECORD?3:2;
    if (n==2) code[1]=op==WIN_DICTATE?'H':'V';
    INPUT keys[6]={0};
    for (int i=0;i<2*n;i++) {
        keys[i].type=INPUT_KEYBOARD;
        keys[i].ki.wVk=code[i<n?i:2*n-i-1];
        if (i>=n) keys[i].ki.dwFlags=KEYEVENTF_KEYUP;
    }
    return SendInput(2*n,keys,sizeof *keys)==(UINT)(2*n);
}

static LRESULT CALLBACK hotkey_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    if (msg==WM_HOTKEY) {
        if (capture.window) return 0;
        if (wp==WIN_SELECTED) post(WIN_SELECTED,read_selection());
        else if (wp==WIN_SHOT || wp==WIN_OCR) yc_desktop_capture((int)wp);
        return 0;
    }
    return DefWindowProcW(w,msg,wp,lp);
}
bool yc_desktop_keys(bool enabled) {
    if (!listener) return false;
    UnregisterHotKey(listener,WIN_SHOT);
    UnregisterHotKey(listener,WIN_OCR);
    UnregisterHotKey(listener,WIN_SELECTED);
    if (!enabled) return true;
    UINT mods=MOD_CONTROL|MOD_ALT|MOD_NOREPEAT;
    if (RegisterHotKey(listener,WIN_SHOT,mods,'A') && RegisterHotKey(listener,WIN_OCR,mods,'O') &&
        RegisterHotKey(listener,WIN_SELECTED,mods,'T')) return true;
    yc_desktop_keys(false);
    return false;
}
void yc_desktop_start(void *win) {
    main_window=win;
    com_owned=SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED));
    WNDCLASSW wc={0}; wc.hInstance=GetModuleHandleW(NULL); wc.lpfnWndProc=capture_proc;
    wc.hCursor=LoadCursorW(NULL,MAKEINTRESOURCEW(32515)); wc.lpszClassName=L"RCodeCapture";
    RegisterClassW(&wc);
    wc.lpszClassName=L"RCodeHotkeys"; wc.lpfnWndProc=hotkey_proc;
    RegisterClassW(&wc);
    listener=CreateWindowExW(0,wc.lpszClassName,NULL,0,0,0,0,0,HWND_MESSAGE,NULL,wc.hInstance,NULL);
}
void yc_desktop_stop(void) {
    yc_desktop_keys(false); yc_desktop_forget();
    if (listener) DestroyWindow(listener);
    if (capture.window) close_capture(capture.window);
    free(event.text);
    if (com_owned) CoUninitialize();
}
#endif
