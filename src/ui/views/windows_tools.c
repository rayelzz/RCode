/* 桌面入口只交给本地工作台。模型操作需要显式点击，结果永远先显示或进草稿。 */
#ifdef _WIN32
#include "ui/ui_internal.h"
#include "os/desktop_win.h"
#include "proto/link.h"
#include "media/image.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define L SIDE_LABEL
enum { TEXT, CAPTURE, NOTES, SHORTCUTS };
typedef struct { cui_texture texture; int width,height; } preview;
static struct {
    int mode, delayed;
    bool show, waiting, selection, english, keys, reading, focus;
    int64_t project, thread;
    double after, started;
    uint64_t seq;
    char input[65536], output[65536], status[384], note[65536];
    bool loaded;
    unsigned char *png;
    size_t bytes;
    preview image;
} T;

static void notice(const char *s) { yc_replace(&M.toast_text,s); M.toast_tone=0; }

static void append_note(const char *text) {
    if (!text || !*text) return;
    size_t n=strlen(T.note);
    if (n+strlen(text)+3<sizeof T.note) yc_snprintf(T.note+n,sizeof T.note-n,"%s%s",n?"\n\n":"",text);
    else notice(L("便签空间不足","Note is full"));
}

static void stop_task(void) {
    if (!T.waiting) return;
    T.waiting=false; T.seq++;
    ui_cmd(CMD_TOOLBOX,0,0,"win-cancel",NULL,0,0);
}
static void task(const char *op,const char *value) {
    if (ui_remote()) { notice(L("请在本机窗口使用工具箱","Open tools in the local window")); return; }
    stop_task();
    yc_msg *m=yc_msg_new(CMD_TOOLBOX);
    m->s1=yc_strdup(op); m->s2=yc_strdup(value); m->ver=++T.seq;
    m->i1=T.english;
    T.reading=!strcmp(op,"win-ocr");
    if (T.reading) {
        m->blob=yc_strndup((const char *)T.png,T.bytes);
        m->nblob=T.bytes;
    }
    T.waiting=true; T.started=yc_now();
    T.status[0]=T.output[0]=0;
    yc_core_send(m);
}
void ui_win_tool_result(const yc_msg *m) {
    if (!T.waiting || T.seq!=m->ver) return;
    T.waiting=false;
    if (T.mode==NOTES) {
        if (!m->i1) notice(L("无法读取或保存便签","Cannot open or save this note"));
        else if (!T.loaded) {
            T.loaded=true;
            yc_snprintf(T.note,sizeof T.note,"%s",m->s2?m->s2:"");
            append_note(T.input);
            T.focus=true;
        } else notice(L("已保存便签","Note saved"));
        return;
    }
    if (m->i1 && m->s2 && *m->s2 && strlen(m->s2)<sizeof T.input) {
        yc_snprintf(T.reading?T.input:T.output,sizeof T.input,"%s",m->s2);
        T.focus=T.reading;
    } else if (T.reading)
        yc_snprintf(T.status,sizeof T.status,"%s",L("未识别出文字，请检查 Windows 语言包或重新框选。","No text found. Check Windows OCR languages and try again."));
    else if (m->s2 && *m->s2)
        yc_snprintf(T.status,sizeof T.status,"%s",yc_tr_core_rot(m->s2));
    else yc_snprintf(T.status,sizeof T.status,"%s",L("请检查翻译模型、登录状态和文本长度。","Check the translation model, sign-in and input length."));
}
static void show(int mode) {
    stop_task();
    T.mode=mode; T.show=true; T.selection=false; T.focus=true;
    T.status[0]=T.output[0]=T.input[0]=0;
    ui_thread *t=ui_shown_thread();
    T.thread=t?t->id:0; T.project=t?t->project:0;
}
static void queue_shortcut(int which) {
    T.after=yc_now()+.20; T.delayed=which;
}
void ui_win_tool(const char *op,const char *text) {
    if (!ui_toolbox_on()) return;
    if (ui_remote()) { notice(L("请在本机窗口使用工具箱","Open tools in the local window")); return; }
    if (!strcmp(op,"shot")) queue_shortcut(WIN_SHOT);
    else if (!strcmp(op,"ocr")) queue_shortcut(WIN_OCR);
    else if (!strcmp(op,"shotTranslate")) queue_shortcut(WIN_TRANSLATE_SHOT);
    else if (!strcmp(op,"record")) queue_shortcut(WIN_RECORD);
    else if (!strcmp(op,"clipboard")) queue_shortcut(WIN_HISTORY);
    else if (!strcmp(op,"voice")) {
        ui_thread *t=ui_shown_thread();
        if (!t) { notice(TR(toolbox_target)); return; }
        t->want_focus=true;
        T.thread=t->id; T.project=t->project;
        queue_shortcut(WIN_DICTATE);
    } else if (!strcmp(op,"notes")) {
        show(NOTES);
        if (!T.loaded) {
            if (text) yc_snprintf(T.input,sizeof T.input,"%s",text);
            task("win-note-load",NULL);
        } else append_note(text);
    } else if (!strcmp(op,"keys")) show(SHORTCUTS);
    else if (!strcmp(op,"translate")) {
        show(TEXT);
        if (text) yc_snprintf(T.input,sizeof T.input,"%s",text);
    }
}
static bool ready;
void ui_win_tool_init(void) {
    ready=true;
    ui_win_tool_keys(!strcmp(ui_toolbox_value("toolbox.windowsHotkeys"),"on"));
}
void ui_win_tool_keys(bool on) {
    if (!ready || ui_remote() || getenv("RCODE_SELFTEST")) return;
    if (on==T.keys) return;
    T.keys=yc_desktop_keys(on) && on;
    if (on && !T.keys) notice(L("快捷键被占用，未启用","These hotkeys are already in use"));
}

static void capture_result(cui_ctx *ui,int mode,char *value,int width,int height) {
    if (!value) { notice(mode==WIN_SELECTED?L("当前应用没有可读取的选区","No accessible selection"):L("截图失败","Capture failed")); return; }
    yc_desktop_raise();
    show(mode==WIN_SELECTED?TEXT:CAPTURE);
    if (mode==WIN_SELECTED) {
        T.selection=true;
        yc_snprintf(T.input,sizeof T.input,"%s",value);
    } else {
        T.png=yc_png_encode((const uint8_t *)value,width,height,&T.bytes);
        if (!T.png || T.bytes>YC_ATTACH_MAX) {
            free(T.png); T.png=NULL; T.show=false;
            notice(L("截图过大，请缩小范围重试","Capture too large. Select a smaller area.")); return;
        }
        T.image=(preview){cui_image_create(ui,width,height,(const unsigned char *)value),width,height};
        if (mode!=WIN_SHOT) task("win-ocr",NULL);
    }
}

static bool insert(const char *text,bool image) {
    ui_thread *t=ui_shown_thread();
    if (!t || !T.project || t->id!=T.thread || t->project!=T.project) {
        notice(L("目标会话已切换，内容保留在工具箱中","The target changed. Content kept in tools.")); return false;
    }
    if (image) {
        if (!ui_win_attach_png(t,T.png,T.bytes)) { notice(TR(toolbox_target)); return false; }
        T.png=NULL;
    } else if (!ui_draft_insert(t,text,NULL,0)) { notice(TR(toolbox_target)); return false; }
    T.show=false;
    return true;
}
static void draw_preview(cui_ctx *ui,cui_rect r,void *data) {
    const preview *p=data;
    float scale=fminf(r.w/p->width,r.h/p->height), w=p->width*scale,h=p->height*scale;
    cui_draw_image(ui,p->texture,(cui_rect){r.x+(r.w-w)/2,r.y+(r.h-h)/2,w,h},
                   (cui_rect){0,0,1,1},CUI_CORNERS(5),(cui_color){255,255,255,255});
}
static void tool_panel(cui_ctx *ui) {
    float h=fminf(152,cui_viewport_size(ui).y*.19f);
    bool notes=T.mode==NOTES;
    if (T.png) {
        if (T.image.texture) cui_canvas(ui,"shot-preview",CUI_FILL,CUI_PX(h*.75f),draw_preview,&T.image,sizeof T.image);
        cui_row(ui,.width=CUI_FILL,.gap=8,.align=CUI_ALIGN_CENTER) {
            char size[48];
            yc_snprintf(size,sizeof size,"%d × %d",T.image.width,T.image.height);
            kit_text(ui,size,.small=true,.tone=KIT_TONE_MUTED,.fill=true);
            if (kit_button(ui,"ocr",TR(toolbox_ocr),KIT_BUTTON_NEUTRAL,!T.waiting)) task("win-ocr",NULL);
            if (kit_button(ui,"image",L("截图加入草稿","Attach screenshot"),KIT_BUTTON_TINTED,!T.waiting)) insert(NULL,true);
        }
    }
    kit_textarea(ui,"win-input",notes?T.note:T.input,sizeof T.input,.height=notes?2*h:h,
        .placeholder=notes?TR(toolbox_notes):L("输入、粘贴或识别文字","Enter, paste or capture text"),.autofocus=T.focus,.disabled=T.waiting);
    T.focus=false;
    if (!notes) {
        cui_row(ui,.width=CUI_FILL,.gap=8,.align=CUI_ALIGN_CENTER) {
            if (kit_button(ui,"language",T.english?"English":"简体中文",KIT_BUTTON_NEUTRAL,!T.waiting)) T.english=!T.english;
            if (kit_button(ui,"translate",TR(tools_run),KIT_BUTTON_TINTED,*T.input && !T.waiting)) task("win-translate",T.input);
            if (kit_button(ui,"explain",L("解释","Explain"),KIT_BUTTON_NEUTRAL,*T.input && !T.waiting)) task("win-explain",T.input);
            if (T.waiting) {
                kit_loader(ui,KIT_LOADER_DOTS,12);
                if (kit_link(ui,"stop",TR(common_cancel))) stop_task();
            }
        }
        if (*T.output) kit_textarea(ui,"win-output",T.output,sizeof T.output,.height=h);
        if (*T.status) kit_text(ui,T.status,.small=true,.tone=KIT_TONE_WARNING,.fill=true);
    }
    const char *content=notes?T.note:*T.output?T.output:T.input;
    kit_dialog_footer(ui) {
        if (kit_button(ui,"close",L("关闭","Close"),KIT_BUTTON_GHOST,true)) T.show=false;
        if (notes && kit_button(ui,"save",L("保存便签","Save note"),KIT_BUTTON_PRIMARY,T.loaded && !T.waiting)) task("win-note-save",T.note);
        if (kit_button(ui,"copy",L("复制","Copy"),KIT_BUTTON_NEUTRAL,*content)) cui_set_clipboard_text(ui,content);
        if (T.selection && kit_button(ui,"replace",L("替换原选区","Replace selection"),KIT_BUTTON_NEUTRAL,*content && !T.waiting)) {
            if (yc_desktop_replace(content)) T.show=false;
            else { yc_desktop_raise(); notice(L("选区已变化或只读，请手动复制","Selection changed or read-only. Copy manually.")); }
        }
        if (kit_button(ui,"insert",L("加入会话草稿","Add to draft"),KIT_BUTTON_TINTED,*content && !T.waiting)) insert(content,false);
    }
}
void ui_win_tool_settings(cui_ctx *ui) {
    bool enabled=T.keys;
    kit_checkbox(ui,"win-keys",L("工作台打开时启用全局快捷键","Enable shortcuts while the workbench is open"),&enabled);
    if (enabled!=T.keys) {
        ui_win_tool_keys(enabled);
        ui_toolbox_set("toolbox.windowsHotkeys",T.keys?"on":"off");
    }
    kit_text(ui,L("Ctrl + Alt + A　区域截图\nCtrl + Alt + O　截图取字\nCtrl + Alt + T　读取其他应用中选中的文字",
        "Ctrl + Alt + A    Screenshot\nCtrl + Alt + O    OCR\nCtrl + Alt + T    Selected text"),.fill=true);
    kit_text(ui,L("截图取字在本机运行。翻译与解释使用设置中的翻译模型。听写、剪贴板历史和录屏使用 Windows 系统工具。",
        "OCR runs on this device. Translation and explanation use the configured translation model. Dictation, history and recording use Windows tools."),.fill=true,.tone=KIT_TONE_MUTED);
}
void ui_win_tools_frame(cui_ctx *ui) {
    if (T.delayed && (ui_remote() || T.show)) T.delayed=0;
    if (T.delayed) {
        if (yc_now()<T.after) cui_request_wakeup(ui,.03f);
        else {
            int op=T.delayed; T.delayed=0;
            ui_thread *t=ui_shown_thread();
            if (op==WIN_DICTATE && (!t || t->id!=T.thread || t->project!=T.project)) return;
            if (!(op<=WIN_TRANSLATE_SHOT ? yc_desktop_capture(op) : yc_desktop_shortcut(op)))
                notice(L("请确认 RCode 窗口位于前台","Bring RCode to the foreground"));
        }
    }
    char *value=NULL;
    int width,height;
    int action=yc_desktop_event(&value,&width,&height);
    if (!T.show || action || T.mode!=CAPTURE) {
        if (T.image.texture) cui_image_destroy(ui,T.image.texture);
        T.image.texture=0;
        free(T.png); T.png=NULL;
    }
    if (action) { capture_result(ui,action,value,width,height); free(value); }
    if (!T.show) return;
    if (T.waiting) cui_request_wakeup(ui,1.0f);
    if (T.waiting && yc_now()-T.started>130) { stop_task(); notice(L("操作超时","Timed out")); }
    const char *title=T.mode==NOTES?TR(toolbox_notes):T.mode==SHORTCUTS?TR(toolbox_name):T.mode==CAPTURE?TR(toolbox_shot):TR(toolbox_translate);
    kit_dialog(ui,title,&T.show,.width=600) {
        if (T.mode==SHORTCUTS) ui_win_tool_settings(ui);
        else tool_panel(ui);
    }
    if (!T.show) {
        stop_task();
        yc_desktop_forget();
        if (T.image.texture || T.png) cui_request_redraw(ui);
    }
}
#endif
