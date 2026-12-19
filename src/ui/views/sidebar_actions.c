/* 侧栏弹层统一绑定到发起它的目录和会话。异步结果只交给发起窗口。 */
#include "ui/ui_internal.h"
#include "proto/link.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#define L SIDE_LABEL

/* 两种文字共用一个静态地址，弹窗跨帧时也能保留标签。 */
const char *ui_side_label(const char *pair) {
    return yc_tr_locale()==YC_TR_ZH_CN ? pair : pair+strlen(pair)+1;
}

void ui_side_item(cui_ctx *ui,int64_t root,int op,const char *label,const char *paths,const char *arg,const char *field) {
    bool danger=op==SIDE_REMOVE_REMOTE || op==SIDE_HEAD || op==SIDE_DELETE_BRANCH || op==SIDE_DELETE_TAG || op==SIDE_ROLLBACK;
    if (kit_menu_item(ui,label,.danger=danger)) ui_side_action(root,op,label,paths,arg,field);
}

static struct {
    int64_t root, thread;
    int op, seq;
    double started;
    char *title, *detail, *paths, *arg, *branch, *result, *value;
    const char *field;
    char input[1024], second[1024];
    bool show, output, focus, waiting;
    void (*apply)(int64_t,const char *);
} A;

static struct {
    int64_t root, thread;
    cui_rect anchor;
    char *path;
    void (*items)(cui_ctx *,int64_t,const char *);
    bool start;
} child;

void ui_side_more(cui_ctx *ui, int64_t root, const char *path, void (*items)(cui_ctx *,int64_t,const char *)) {
    cui_vec2 m=cui_mouse_pos(ui);
    child.anchor=(cui_rect){m.x,m.y,1,1};
    child.root=root; child.thread=M.selected; child.items=items;
    yc_replace(&child.path,path?path:"");
    child.start=true;
}

static bool active(void) {
    return model_current_root()==A.root && M.selected==A.thread;
}

static void send_request(void) {
    if (!active()) return;
    yc_msg *m=yc_msg_new(CMD_SIDEBAR);
    m->thread=A.root; m->i1=A.op; m->seq=++A.seq;
    m->s1=yc_strdup(A.paths);
    m->s2=yc_strdup(*A.arg ? A.arg : A.input);
    m->s3=yc_strdup(A.branch);
    m->s4=yc_strdup(*A.arg ? A.input : A.second);
    yc_core_send(m);
    A.waiting=true; A.started=yc_now();
}

static bool reading(int op) {
    switch (op) {
    case SIDE_LOG: case SIDE_COMPARE: case SIDE_PROMPT: case SIDE_DETAILS: case SIDE_LOG_REPO:
    case SIDE_HEAD: case SIDE_STATUS: case SIDE_REMOTE_LIST: case SIDE_PREVIOUS: case SIDE_SIGN: case SIDE_AUTHORS:
    case SIDE_CHECK: case SIDE_COMPARE_REF: return true;
    default: return false;
    }
}

void ui_side_action(int64_t root, int op, const char *title, const char *paths, const char *arg, const char *field) {
    if (A.waiting) { yc_replace(&M.toast_text,L("上一项操作尚未结束","Another operation is running")); return; }
    if (op && !reading(op)) {
        for (int i=0;i<M.ntabs;i++) if (M.tabs[i].kind==TAB_FILE && M.tabs[i].root==root && ui_editor_dirty(root,M.tabs[i].path)) {
            yc_replace(&M.toast_text,L("请先保存正在编辑的文件","Save open edits first")); return;
        }
    }
    const char *branch=model_root_branch(root);
    A.root=root; A.op=op; A.thread=M.selected; A.field=field; A.apply=NULL;
    A.focus=true; A.output=false; A.input[0]=A.second[0]=0;
    yc_replace(&A.branch,branch?branch:"");
    yc_replace(&A.paths,paths?paths:"");
    yc_replace(&A.arg,arg?arg:"");
    yc_replace(&A.title,title);
    const char *cwd=model_root_path(root);
    free(A.detail);
    A.detail=yc_printf("%s  %s%s%s%s%s",cwd?cwd:"",A.branch,*A.arg?"\n":"",A.arg,*A.paths?"\n":"",A.paths);
    A.show=field || !reading(op);
    if (!A.show) send_request();
}

void ui_side_confirm(int64_t root, const char *title, const char *details, void (*apply)(int64_t,const char *), const char *value) {
    ui_side_action(root,0,title,details,NULL,NULL);
    if (A.waiting) return;
    A.apply=apply;
    yc_replace(&A.value,value?value:"");
}

void ui_side_result(const yc_msg *m) {
    if (!A.waiting || m->seq!=A.seq || m->thread!=A.root) return;
    A.waiting=false;
    if (!active()) return;
    bool ok=m->i2!=0;
    if (!reading(A.op)) ui_files_refresh();
    if (!ok || reading(A.op)) {
        const char *text=m->s1 && *m->s1 ? m->s1 : !ok ?
            L("操作未完成。请核对分支、路径、同名项或文件权限。","Check branch, paths, existing entries and permissions.") :
            L("没有差异或记录","No differences or entries");
        yc_replace(&A.result,text);
        if (ok && A.op==SIDE_HEAD) {
            A.result[strcspn(A.result,"\n")]=0;
            ui_side_action(A.root,SIDE_UNDO,L("撤销未推送提交并保留暂存内容","Undo unpushed commit, keep index"),NULL,A.result,NULL);
            return;
        }
        if (ok && A.op==SIDE_SIGN) {
            char *end=strrchr(A.result,'>');
            if (end) end[1]=0;
            char *line=yc_printf("%s\n\nSigned-off-by: %s",M.commit_msg,A.result);
            yc_replace(&A.result,line); free(line);
        }
        if (ok && A.op==SIDE_DETAILS) {
            char *end=strrchr(A.result,'\n');
            if (end) {
                time_t t=(time_t)atoll(end+1);
                struct tm *tm=localtime(&t);
                char date[64];
                if (tm && strftime(date,sizeof date,"%Y-%m-%d %H:%M:%S",tm)) {
                    *end=0;
                    char *line=yc_printf("%s\n%s",A.result,date);
                    yc_replace(&A.result,line); free(line);
                }
            }
        }
        if (!ok) A.op=-1;
        A.show=A.output=true;
    } else {
        yc_replace(&M.toast_text,A.op==SIDE_ROLLBACK ? L("已回滚，备份保留在储藏记录里","Rolled back with stash backup") : L("操作完成","Done"));
        M.toast_tone=1;
    }
}

void ui_side_dialogs(cui_ctx *ui) {
    if (A.waiting && yc_now()-A.started>90) {
        A.waiting=false;
        yc_replace(&M.toast_text,L("等待超时，请刷新核对结果","Timeout, refresh to verify"));
    }
    if (child.items) {
        if (child.root!=model_current_root() || child.thread!=M.selected) {
            child.items=NULL;
            cui_popover_close(ui,"side-more");
        } else {
            if (child.start) { cui_popover_open(ui,"side-more"); child.start=false; }
            kit_menu(ui,"side-more",.anchor=child.anchor,.placement=CUI_PLACE_RIGHT_START,.width=244) {
                child.items(ui,child.root,child.path);
            }
            if (!cui_popover_is_open(ui,"side-more") && !child.start) child.items=NULL;
        }
    }
    ui_search_dialog(ui);
    if (!A.show) return;
    if (!active()) { A.show=false; return; }
    kit_dialog(ui,A.title,&A.show,.width=A.output?688:510) {
        const char *text=A.output?A.result:A.detail;
        float h=fminf(300,cui_viewport_size(ui).y*.38f);
        int lines=1;
        for (const char *s=text;*s;s++) if (*s=='\n') lines++;
        cui_scroll(ui,.id="side-result",.width=CUI_FILL,.height=CUI_PX(fminf(h,32+lines*22))) {
            kit_text(ui,text,.small=true,.fill=true);
        }
        bool pair=A.op==SIDE_ADD_REMOTE || A.op==SIDE_EDIT_REMOTE || A.op==SIDE_PULL_FROM || A.op==SIDE_PUSH_TO;
        if (!A.output && A.field) {
            kit_input(ui,"side-value",A.input,sizeof A.input,.placeholder=A.field,.autofocus=A.focus,.framed=true);
            A.focus=false;
            if (pair) kit_input(ui,"side-extra",A.second,sizeof A.second,.framed=true,
                .placeholder=A.op==SIDE_PULL_FROM || A.op==SIDE_PUSH_TO?L("分支名","Branch"):L("HTTPS 或 git@ 地址","HTTPS or git@ URL"));
        }
        kit_dialog_footer(ui) {
            if (kit_button(ui,"side-cancel",A.output?L("关闭","Close"):TR(common_cancel),KIT_BUTTON_NEUTRAL,true)) A.show=false;
            if (A.output) {
                if ((A.op==SIDE_PREVIOUS || A.op==SIDE_SIGN) && kit_button(ui,"fill",L("填入提交框","Use message"),KIT_BUTTON_TINTED,strlen(A.result)<sizeof M.commit_msg)) {
                    yc_snprintf(M.commit_msg,sizeof M.commit_msg,"%s",A.result); A.show=false;
                }
                if (kit_button(ui,"copy",L("复制","Copy"),KIT_BUTTON_TINTED,true)) { cui_set_clipboard_text(ui,text); A.show=false; }
            } else if (kit_button(ui,"side-ok",L("确认","Confirm"),KIT_BUTTON_PRIMARY,
                          (!A.field || *A.input) && (!pair || *A.second))) {
                A.show=false;
                if (A.apply) A.apply(A.root,A.value);
                else send_request();
            }
        }
    }
}

void ui_side_copy(cui_ctx *ui, int64_t root, const char *paths) {
    int op=kit_menu_item(ui,TR(files_copy_path))?1:kit_menu_item(ui,TR(files_copy_relative))?2:
           kit_menu_item(ui,L("复制文件名","Copy name"))?3:0;
    if (!op) return;
    yc_buf b={0};
    const char *base=model_root_path(root);
    char *s=yc_strdup(paths);
    for (char *p=s;p && *p;) {
        char *next=strchr(p,'\n');
        if (next) *next++=0;
        if (b.len) yc_buf_puts(&b,"\n");
        if (op==1 && base) { yc_buf_puts(&b,base); if (*p) yc_buf_puts(&b,"/"); }
        yc_buf_puts(&b,op==3?yc_basename(p):p);
        p=next;
    }
    cui_set_clipboard_text(ui,*s?b.p:(base?base:""));
    yc_buf_free(&b); free(s);
}

static void ignore_menu(cui_ctx *ui, int64_t root, const char *p) {
    const char *dot=strrchr(yc_basename(p),'.');
    for (int i=0;i<2;i++) {
        const char *title=i?".git/info/exclude":".gitignore";
        kit_menu_label(ui,title);
        int op=i?SIDE_LOCAL_IGNORE:SIDE_IGNORE;
        cui_push_id_int(ui,i);
        if (kit_menu_item(ui,L("当前路径","This path"))) ui_side_action(root,op,title,p,"path",NULL);
        if (dot && dot!=yc_basename(p) && kit_menu_item(ui,L("相同扩展名","Same extension"),.shortcut=dot)) ui_side_action(root,op,title,p,"ext",NULL);
        if (strchr(p,'/') && kit_menu_item(ui,L("所在目录","Parent folder"))) ui_side_action(root,op,title,p,"parent",NULL);
        cui_pop_id(ui);
    }
}

void ui_side_git(cui_ctx *ui, int64_t root, const char *paths, bool can_ignore) {
    if (!strchr(paths,'\n')) {
        ui_side_item(ui,root,SIDE_LOG,L("文件历史","File history"),paths,NULL,NULL);
        ui_side_item(ui,root,SIDE_COMPARE_REF,L("与分支比较…","Compare with branch…"),paths,NULL,L("分支名","Branch"));
        if (can_ignore && kit_menu_item(ui,L("加入忽略规则","Ignore"),.shortcut="›")) ui_side_more(ui,root,paths,ignore_menu);
    }
    ui_side_item(ui,root,SIDE_STAGE,TR(git_stage),paths,NULL,NULL);
    ui_side_item(ui,root,SIDE_UNSTAGE,TR(git_unstage),paths,NULL,NULL);
    ui_side_item(ui,root,SIDE_STASH,L("储藏所选改动…","Stash changes…"),paths,NULL,L("储藏说明","Message"));
    if (kit_menu_item(ui,L("回滚并保留储藏…","Revert with stash…"),.danger=true))
        ui_side_action(root,SIDE_ROLLBACK,L("回滚并保留储藏","Revert with stash"),paths,NULL,NULL);
}
