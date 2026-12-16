/* Linux 工作主机借用已安装的 Chromium。只开父子进程管道，调试端口不对外开放。
 * 预览进程有独立进程组，超时和取消沿用后台 yc_run_stdin 的清理。 */
#define _GNU_SOURCE
#include "os/html_preview.h"
#include "os/selfupdate.h"
#include "base/util.h"
#include <yyjson.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern const char yc_html_measure[];
typedef struct {
    int in,out,number;
    pid_t pid;
    char session[128];
    yc_buf bytes;
} browser;

static bool start(browser *b,const char *path) {
    int port=yc_html_proxy();
    if (!port) return false;
    int down[2],up[2];
    if (pipe2(down,O_CLOEXEC) || pipe2(up,O_CLOEXEC)) return false;
    char proxy[96],profile[PATH_MAX+32],home[PATH_MAX+8],temp[PATH_MAX+8];
    yc_snprintf(proxy,sizeof proxy,"--proxy-server=socks5://127.0.0.1:%d",port);
    yc_snprintf(profile,sizeof profile,"--user-data-dir=%s",path);
    yc_snprintf(home,sizeof home,"HOME=%s",path);
    yc_snprintf(temp,sizeof temp,"TMPDIR=%s",path);
    char *env[]={home,temp,"PATH=/usr/local/bin:/usr/bin:/bin","LANG=C.UTF-8",NULL};
    /* 3 用来收请求，4 发帧。只继承 Chrome 所需的两端。 */
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions,down[0],3);
    posix_spawn_file_actions_adddup2(&actions,up[1],4);
    posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
    char *names[]={"chromium","chromium-headless-shell","chromium-browser","google-chrome","google-chrome-stable",NULL};
    int result=-1;
    for (int i=0;names[i];i++) {
        char *argv[]={names[i],"--headless","--remote-debugging-pipe","--no-first-run","--no-default-browser-check",
            "--disable-background-networking","--disable-dev-shm-usage","--disable-extensions","--disable-sync","--disable-quic",
            "--force-webrtc-ip-handling-policy=disable_non_proxied_udp","--proxy-bypass-list=<-loopback>",proxy,profile,"about:blank",NULL};
        result=posix_spawnp(&b->pid,argv[0],&actions,NULL,argv,env);
        if (!result) break;
    }
    posix_spawn_file_actions_destroy(&actions);
    close(down[0]);close(up[1]);
    b->in=down[1];b->out=up[0];
    return !result;
}

static yyjson_doc *command(browser *b,const char *method,const char *params) {
    char *req=yc_printf("{\"id\":%d,\"method\":\"%s\",\"params\":%s%s%s%s}",++b->number,method,params,
                        *b->session?",\"sessionId\":\"":"",b->session,*b->session?"\"":"");
    for (size_t n=strlen(req)+1,offset=0;offset<n;) {
        ssize_t k=write(b->in,req+offset,n-offset);
        if (k<0 && errno==EINTR) continue;
        if (k<=0) {free(req);return NULL;}
        offset+=(size_t)k;
    }
    free(req);
    /* Chromium 的管道用零字节分隔 JSON。事件和响应可能出现在同一次读取。 */
    for (;;) {
        char *end=b->bytes.len?memchr(b->bytes.p,0,b->bytes.len):NULL;
        if (end) {
            size_t n=(size_t)(end-b->bytes.p);
            yyjson_doc *doc=yyjson_read(b->bytes.p,n,0);
            b->bytes.len-=n+1;
            memmove(b->bytes.p,end+1,b->bytes.len);
            yyjson_val *r=yyjson_doc_get_root(doc);
            if (yyjson_get_int(yyjson_obj_get(r,"id"))==b->number) {
                if (yyjson_obj_get(r,"result")) return doc;
                yyjson_doc_free(doc);
                return NULL;
            }
            yyjson_doc_free(doc);
            continue;
        }
        char data[32768];
        ssize_t n=read(b->out,data,sizeof data);
        if (n<0 && errno==EINTR) continue;
        if (n<=0 || b->bytes.len+(size_t)n>(36u<<20)) return NULL;
        yc_buf_append(&b->bytes,data,(size_t)n);
    }
}
static yyjson_val *result(yyjson_doc *d) { return yyjson_obj_get(yyjson_doc_get_root(d),"result"); }

static bool viewport(browser *b,int width,int height) {
    char *p=yc_printf("{\"width\":%d,\"height\":%d,\"deviceScaleFactor\":1,\"mobile\":false}",width,height);
    yyjson_doc *d=command(b,"Emulation.setDeviceMetricsOverride",p);
    free(p);
    if (!d) return false;
    yyjson_doc_free(d);
    return true;
}

static bool measure(browser *b,int width,const char *appearance,const char *vars,const char *source) {
    yyjson_doc *d=command(b,"Target.createTarget","{\"url\":\"about:blank\"}");
    const char *id=yyjson_get_str(yyjson_obj_get(result(d),"targetId"));
    if (!id) {yyjson_doc_free(d);return false;}
    char *p=yc_printf("{\"targetId\":\"%s\",\"flatten\":true}",id);
    yyjson_doc_free(d);
    d=command(b,"Target.attachToTarget",p);
    free(p);
    const char *session=yyjson_get_str(yyjson_obj_get(result(d),"sessionId"));
    if (session) yc_snprintf(b->session,sizeof b->session,"%s",session);
    yyjson_doc_free(d);
    if (!*b->session || !viewport(b,width?width:1144,800)) return false;
    const char *mode=!strcmp(appearance,"dark")?"dark":"light";
    p=yc_printf("{\"features\":[{\"name\":\"prefers-color-scheme\",\"value\":\"%s\"}]}",mode);
    d=command(b,"Emulation.setEmulatedMedia",p);
    free(p);yyjson_doc_free(d);
    char *palette=vars?yc_base64((const unsigned char *)vars,strlen(vars)):yc_strdup("e30=");
    char *script=yc_printf("document.body.style='margin:0;overflow:hidden';\n%s\nnew Promise(resolve=>measurePage('%s',%d,'%s',JSON.parse(atob('%s')),resolve))",
                            yc_html_measure,source,width,mode,palette);
    free(palette);
    yyjson_mut_doc *args=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *v=yyjson_mut_obj(args);
    yyjson_mut_obj_add_str(args,v,"expression",script);
    yyjson_mut_obj_add_bool(args,v,"awaitPromise",true);
    yyjson_mut_obj_add_bool(args,v,"returnByValue",true);
    p=yyjson_mut_val_write(v,0,NULL);
    free(script);yyjson_mut_doc_free(args);
    d=command(b,"Runtime.evaluate",p);
    free(p);
    yyjson_val *data=yyjson_obj_get(yyjson_obj_get(result(d),"result"),"value");
    if (!yyjson_is_obj(data)) {yyjson_doc_free(d);return false;}
    yyjson_mut_doc *out=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_val_mut_copy(out,data);
    int h=(int)yyjson_get_int(yyjson_obj_get(data,"capturedHeight"));
    yyjson_doc_free(d);
    bool ok=!width;
    if (width && h>0 && h<=4000 && viewport(b,width,h)) {
        d=command(b,"Page.captureScreenshot","{\"format\":\"png\",\"fromSurface\":true}");
        const char *png=yyjson_get_str(yyjson_obj_get(result(d),"data"));
        if (png) ok=yyjson_mut_obj_add_strcpy(out,o,"png",png);
        yyjson_doc_free(d);
    }
    if (ok) {
        char *reply=yyjson_mut_val_write(o,0,NULL);
        ok=reply && fputs(reply,stdout)>=0;
        free(reply);
    }
    yyjson_mut_doc_free(out);
    return ok;
}

int yc_html_preview(int width,const char *appearance,const char *theme) {
    if (width && (width<240 || width>1600)) return 2;
    yc_buf page={0};
    char bytes[32768];
    size_t n;
    while ((n=fread(bytes,1,sizeof bytes,stdin))>0) {
        if (page.len+n>(25u<<20)) return 2;
        yc_buf_append(&page,bytes,n);
    }
    if (!page.len || ferror(stdin)) return 2;
    char *source=yc_base64((const unsigned char *)page.p,page.len);
    yc_buf_free(&page);
    char tmp[]=".preview-XXXXXX",profile[PATH_MAX];
    if (!mkdtemp(tmp) || !realpath(tmp,profile)) return 6;
    browser b={0};
    bool ok=false;
    if (start(&b,profile)) {
        ok=measure(&b,width,appearance,theme,source);
        close(b.in);close(b.out);
        kill(b.pid,SIGTERM);
        while (waitpid(b.pid,NULL,0)<0 && errno==EINTR) {}
    }
    yc_buf_free(&b.bytes);
    free(source);
    yc_selfupdate_rmtree(profile);
    return ok?0:6;
}
