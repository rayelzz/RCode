/* 工具箱的入口。不带参数是服务：事件循环在自己的线程上，主线程监听选区、剪贴板和快捷键，弹系统对话框。
 * --tool=<名字> 是一个工具窗口。其余几个只做一件事，单独一个进程，卡住时可以停掉。 */
#include "toolbox/toolbox.h"
#include "toolbox/languages.h"
#include "base/channel.h"
#include "core/sched.h"
#include "media/scroll.h"
#include "os/env.h"
#include "os/tool_host.h"
#include "os/tool_markup.h"
#include "os/tool_permissions.h"
#include "os/tool_scroll.h"
#include "os/tools.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define END_SECONDS 1.5          /* RCode 等 2 秒就会强行结束 */
#define DESK_MAX 256             /* 主线程一直不处理（系统对话框开着），多出来的丢掉 */

tb_state TB;
static yc_queue *to_desk,*to_loop;
static uv_async_t arrived;
static uv_timer_t ending;
static double end_by;
static bool quitting;            /* 只在事件循环上 */
static bool listening;           /* 只在主线程上 */

/* ---- 主线程 ---- */

static void post(yc_msg *m) { yc_queue_push(to_loop,m); uv_async_send(&arrived); }
static yc_msg *said(uint32_t from,const char *op,const char *a,const char *b) {
    yc_msg *m=yc_msg_new(CMD_TOOLBOX);
    m->from=from;
    m->s1=yc_strdup(op); m->s2=yc_strdup(a); m->s3=yc_strdup(b);
    return m;
}
static void action(const char *op,const char *text,const char *source) {
    yc_msg *m=said(TB_DESK,op,text,source);
    if (!strcmp(op,"selected")) yc_tools_anchor(&m->i1,&m->i2,&m->i3);
    post(m);
}
static void image(const void *data,size_t n,const char *source) {
    yc_msg *m=said(TB_DESK,"clipImage","image",source);
    m->blob=yc_strndup(data,n); m->nblob=n;
    post(m);
}

static bool flag(yyjson_val *o,const char *key) { return yyjson_get_bool(yyjson_obj_get(o,key)); }
static void watch(const char *json) {
    yyjson_doc *d=yyjson_read(json,strlen(json),0);
    yyjson_val *o=yyjson_doc_get_root(d);
    listening=flag(o,"on") && !getenv("YCODE_SELFTEST") && !getenv("RCODE_NO_TOOLS");
    if (listening) yc_tools_watch(flag(o,"selection"),flag(o,"clipboard"),flag(o,"plain"),image,yc_jstr(o,"exclude"),yc_jstr(o,"bindings"),action);
    else yc_tools_unwatch();
    yyjson_doc_free(d);
}
static void look(bool lists) {
    static int before=-1;
    yc_msg *m=said(TB_DESK,"looked",NULL,NULL);
    for (int i=0;i<YC_PERM_COUNT;i++) m->i1|=(int)yc_permission_read(i)<<(2*i);
    m->i2=yc_permission_pending()+1;
    if (lists) { m->s2=yc_mic_devices(); m->s3=yc_tools_apps(); }
    int keys=3<<(2*YC_PERM_AX)|3<<(2*YC_PERM_INPUT);
    if (listening && before>=0 && (before&keys)!=(m->i1&keys)) yc_tools_desktop("permissionChanged",NULL,NULL,action);   /* 授权之后才能监听 */
    before=m->i1;
    post(m);
}

static void desk(const yc_msg *m) {
    static const int titles[YC_PERM_COUNT]={TR_toolbox_mic,TR_tool_perm_speech,TR_toolbox_ax,TR_tool_perm_screen,TR_toolbox_camera,TR_toolbox_monitor};
    const char *op=m->s1;
    bool test=getenv("YCODE_SELFTEST")!=NULL;          /* 自测不弹系统对话框 */
    if (!strcmp(op,"watch")) watch(m->s2);
    else if (!strcmp(op,"look")) look(m->i1);
    else if (test) return;
    else if (!strcmp(op,"pinImage")) yc_tools_pin(m->s2);
    else if (!strcmp(op,"reveal")) yc_tools_reveal(m->s2);
    else if (!strcmp(op,"pick")) {
        yc_host_front();
        char *path=yc_tools_pick(m->s3);
        if (path) post(said(TB_HOST,m->s2,path,NULL));
        free(path);
    } else if (!strcmp(op,"permission") && m->i1>=0 && m->i1<YC_PERM_COUNT) {
        if (!yc_permission_request(m->i1,TRS(tool_perm_guide,TS("name",yc_tr(titles[m->i1]))),TR(tool_perm_drag),TR(desk_close)))
            post(said(TB_DESK,"permissionFailed",NULL,NULL));
        look(false);
    } else yc_tools_desktop(op,m->s2,m->s3,action);
}
static void woken(void) {
    for (yc_msg *m=yc_queue_take_all(to_desk),*next;m;m=next) { next=m->next; desk(m); yc_msg_free(m); }
}

/* ---- 事件循环 ---- */

static char *watching(void) {
    char exclude[1024];
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,o);
    char *keys=tb_bindings();
    yc_setting_str("toolbox.exclude",exclude,sizeof exclude);
    yyjson_mut_obj_add_bool(d,o,"on",yc_setting_bool("toolbox.enabled",true));
    yyjson_mut_obj_add_bool(d,o,"selection",yc_setting_bool("toolbox.selection",true));
    yyjson_mut_obj_add_bool(d,o,"clipboard",yc_setting_bool("toolbox.clipboard",true));
    yyjson_mut_obj_add_bool(d,o,"plain",yc_setting_bool("toolbox.plain",false));
    yyjson_mut_obj_add_str(d,o,"exclude",exclude);
    yyjson_mut_obj_add_str(d,o,"bindings",keys);
    char *json=yyjson_mut_write(d,0,NULL);
    yyjson_mut_doc_free(d);
    free(keys);
    return json ? json : yc_strdup("{}");
}
void tb_desk(yc_msg *m) {
    yc_queue_stats waiting;
    yc_queue_get_stats(to_desk,&waiting);
    if (quitting || waiting.count>=DESK_MAX) { yc_msg_free(m); return; }
    if (!strcmp(m->s1,"watch")) { free(m->s2); m->s2=watching(); }
    yc_queue_push(to_desk,m);
    yc_host_wake();
}
static void on_arrived(uv_async_t *h) {
    (void)h;
    for (yc_msg *m=yc_queue_take_all(to_loop),*next;m;m=next) {
        next=m->next;
        if (quitting) {}
        else if (!strcmp(m->s1,"looked")) tb_page_looked(m);
        else if (!strcmp(m->s1,"permissionFailed")) tb_toast(TR(tool_perm_failed),2);
        else tb_command(m);
        yc_msg_free(m);
    }
}

static void on_ending(uv_timer_t *h) {
    yc_sched_stats s;
    int left=0;
    yc_sched_get_stats(&s);
    for (int i=0;i<YC_LANES;i++) left+=s.queued[i]+s.running[i];
    if (left && yc_now()<end_by) return;
    uv_timer_stop(h);
    uv_stop(&TB.loop);
}
void tb_quit(void) {
    if (quitting) return;
    quitting=true;
    end_by=yc_now()+END_SECONDS;
    tb_stop();
    tb_host_stop();
    tb_windows_stop();
    yc_sched_shutdown();
    uv_timer_start(&ending,on_ending,0,20);
}
static void loop_main(void *u) {
    (void)u;
    yc_sched_set_loop_thread();
    tb_host_start();
    uv_run(&TB.loop,UV_RUN_DEFAULT);
    tb_prefs_flush();
    _exit(0);           /* 还有任务卡住时，正常退出会一直等它 */
}

static int serve(void) {
    const char *given=getenv("RCODE_PLUGIN_DATA");
    if (!given || !yc_path_absolute(given)) { fputs("This is RCode's toolbox. RCode starts it: Settings > Plugins.\n",stderr); return 2; }
    TB.dir=yc_strdup(given);
    char *tmp=yc_printf("%s/tmp",TB.dir);
    signal(SIGPIPE,SIG_IGN);
    if (!yc_mkdirs(tmp)) { fprintf(stderr,"toolbox: %s cannot be written\n",tmp); return 1; }
    chmod(TB.dir,0700); chmod(tmp,0700);
    setenv("RCODE_DATA_DIR",TB.dir,1);
    setenv("TMPDIR",tmp,1);
    yc_env_own();               /* 启动的命令（curl、取字这些）用这一份环境 */
    free(tmp);
    to_desk=yc_queue_new();
    to_loop=yc_queue_new();
    uv_loop_init(&TB.loop);
    uv_async_init(&TB.loop,&arrived,on_arrived);
    uv_timer_init(&TB.loop,&ending);
    yc_sched_init(&TB.loop);
    tb_prefs_load();
    tb_start();
    if (!tb_windows_start()) return 3;
    uv_thread_t loop;
    uv_thread_create(&loop,loop_main,NULL);
    yc_host_run(woken);
    uv_thread_join(&loop);
    return 0;
}

static int printed(char *text) {
    if (!text) return 1;
    fputs(text,stdout);
    free(text);
    return 0;
}

int main(int argc,char **argv) {
    const char *mode=argc>1 ? argv[1] : "";
    if (argc==1) return serve();
    if (argc==5 && !strcmp(mode,"--tool-whisper")) return printed(yc_tools_whisper(argv[2],argv[3],argv[4]));
    if (argc==3 && !strcmp(mode,"--tool-scroll")) {
        yc_scroll session={0};
        int result=yc_tools_scroll(argv[2],&session,yc_scroll_append,yc_scroll_png);
        yc_scroll_end(&session);
        return result;
    }
    if ((argc==3 || argc==5) && !strcmp(mode,"--tool-ocr"))
        return printed(yc_tools_ocr(argv[2],argc==5 ? argv[3] : "auto",argc==5 && !strcmp(argv[4],"layout")));
    if (argc==4 && !strcmp(mode,"--tool-speech")) return printed(yc_apple_speech(argv[2],argv[3]));
    if (argc==2 && !strncmp(mode,"--tool=",7)) return tb_window(mode+7);
    return 2;
}
