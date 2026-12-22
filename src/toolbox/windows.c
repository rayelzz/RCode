/* 工具窗口的连接：<数据目录>/run/core.sock，帧格式和 RCode 自己的窗口一样（proto/wire.h）。先说口令和名字，之后只认
 * CMD_TOOLBOX、CMD_PING 和 CMD_BYE。全部在事件循环上。 */
#include "toolbox/toolbox.h"
#include "base/sha256.h"
#include "os/daemon.h"
#include "os/tool_host.h"
#include "proto/wire.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SEND_MAX (96u<<20)       /* 一个窗口还没收下的字节。截图预览一条有几十 MB，再多就是它卡住了，断开 */
#define WAITING 8                /* 还没说口令的连接，多出来的直接关掉 */
#define LOCK_WAIT_MS 3000        /* 升级时上一份可能正在退出 */

typedef struct conn {
    uv_pipe_t pipe;
    yc_wire_reader reader;
    uint32_t id;                 /* 0：还没说口令 */
    bool desk;                   /* 自测里代替主线程的监听 */
    size_t queued;
    bool closing;
} conn;
typedef struct { uv_write_t write; conn *to; char *data; size_t n; } parcel;

static uv_pipe_t server;
static conn *by_id[TB_CLIENTS+1];
static char token[65];
static int waiting;
static bool listening,stopping;

static void closed(uv_handle_t *h) {
    conn *c=h->data;
    yc_wire_reader_free(&c->reader);
    free(c);
}
static void drop(conn *c) {
    if (c->closing) return;
    c->closing=true;
    if (c->id) { by_id[c->id]=NULL; if (!stopping && !c->desk) tb_window_left(c->id); }
    else waiting--;
    uv_close((uv_handle_t *)&c->pipe,closed);
}

static void written(uv_write_t *w,int status) {
    parcel *p=(parcel *)w;
    p->to->queued-=p->n;
    if (status<0) drop(p->to);
    free(p->data); free(p);
}
static void post(conn *c,yc_msg *m) {
    size_t n=0;
    char *data=c && !c->closing ? yc_wire_encode(m,&n) : NULL;
    yc_msg_free(m);
    if (!data) return;
    if (c->queued>SEND_MAX) { free(data); drop(c); return; }
    parcel *p=calloc(1,sizeof *p);
    if (!p) abort();
    *p=(parcel){.to=c,.data=data,.n=n};
    c->queued+=n;
    uv_buf_t b=uv_buf_init(data,(unsigned)n);
    if (uv_write(&p->write,(uv_stream_t *)&c->pipe,&b,1,written)) { c->queued-=n; free(data); free(p); drop(c); }
}
void tb_window_send(uint32_t id,yc_msg *m) { post(id<=TB_CLIENTS ? by_id[id] : NULL,m); }

static bool same(const char *said) {     /* 全部比完，不在第一个不同处停下 */
    if (!said || strlen(said)!=strlen(token)) return false;
    unsigned diff=0;
    for (size_t i=0;token[i];i++) diff|=(unsigned)(said[i]^token[i]);
    return !diff;
}
static void joined(conn *c,const yc_msg *m) {
    /* 从上一次给出的编号往后找，刚空出来的编号最后才用到。 */
    static uint32_t last=TB_WINDOWS-1;
    uint32_t span=TB_CLIENTS-TB_WINDOWS+1;
    if (m->kind!=CMD_HELLO || !same(m->s1) || m->i1!=YC_PROTO_VERSION || !m->s2 || strncmp(m->s2,"tool:",5)) { drop(c); return; }
    for (uint32_t i=1;i<=span && !c->id;i++) {
        uint32_t id=TB_WINDOWS+(last-TB_WINDOWS+i)%span;
        if (!by_id[id]) c->id=last=id;
    }
    if (!c->id) { drop(c); return; }
    waiting--;
    by_id[c->id]=c;
    c->desk=getenv("YCODE_SELFTEST") && !strcmp(m->s2,"tool:desk");
    if (!c->desk) tb_window_joined(c->id,m->s2+5);
}
static void frame(void *u,yc_msg *m) {
    conn *c=u;
    if (!c->closing) {
        if (!c->id) joined(c,m);
        else if (m->kind==CMD_BYE) drop(c);
        else if (m->kind==CMD_PING) post(c,yc_msg_new(EV_PONG));
        else if (m->kind==CMD_TOOLBOX) { m->from=c->desk ? TB_DESK : c->id; tb_command(m); }
    }
    yc_msg_free(m);
}
static void room(uv_handle_t *h,size_t want,uv_buf_t *b) {
    static char buf[65536];
    (void)h; (void)want;
    *b=uv_buf_init(buf,sizeof buf);
}
static void readable(uv_stream_t *s,ssize_t n,const uv_buf_t *b) {
    conn *c=s->data;
    if (n<0 || (n>0 && !yc_wire_read(&c->reader,b->base,(size_t)n,frame,c))) drop(c);
}
static void connection(uv_stream_t *s,int status) {
    if (status<0) return;
    conn *c=calloc(1,sizeof *c);
    if (!c) abort();
    uv_pipe_init(s->loop,&c->pipe,0);
    c->pipe.data=c;
    waiting++;
    if (uv_accept(s,(uv_stream_t *)&c->pipe) || waiting>WAITING) { drop(c); return; }
    uv_read_start((uv_stream_t *)&c->pipe,room,readable);
}

static bool private_file(const char *name,const char *text) {
    char *path=yc_printf("%s/run/%s",TB.dir,name);
    bool ok=yc_write_atomic(path,text,strlen(text)) && !chmod(path,0600);
    free(path);
    return ok;
}

/* 一个数据目录只有一份工具箱。 */
bool tb_windows_start(void) {
    unsigned char bytes[32];
    char *run=yc_printf("%s/run",TB.dir),*lock=yc_printf("%s/core.lock",run);
    mode_t old=umask(077);
    bool ok=yc_mkdirs(run);
    chmod(run,0700);
    for (int waited=0;ok && !yc_lock_take(lock);waited+=50) {
        if (waited>=LOCK_WAIT_MS) { fprintf(stderr,"toolbox: another one has %s\n",TB.dir); ok=false; break; }
        uv_sleep(50);
    }
    free(run); free(lock);
    ok=ok && !uv_random(NULL,NULL,bytes,sizeof bytes,0,NULL);
    if (ok) yc_hex(bytes,sizeof bytes,token);
    char pid[32],*at=yc_core_endpoint(TB.dir);
    yc_snprintf(pid,sizeof pid,"%lld\n",(long long)yc_self_pid());
    ok=ok && private_file("core.token",token) && private_file("core.pid",pid);
    if (ok) {
        remove(at);
        uv_pipe_init(&TB.loop,&server,0);
        listening=true;
        ok=!uv_pipe_bind(&server,at) && !uv_listen((uv_stream_t *)&server,8,connection);
        chmod(at,0600);
    }
    umask(old);
    free(at);
    return ok;
}
void tb_windows_stop(void) {
    stopping=true;
    if (listening) uv_close((uv_handle_t *)&server,NULL);
    listening=false;
    for (uint32_t i=TB_WINDOWS;i<=TB_CLIENTS;i++) if (by_id[i]) drop(by_id[i]);
}

bool tb_window_open(const char *name) {
    /* 录屏这类窗口在工具箱退出后还要收尾，不跟着它结束。它的上级不是 RCode，名称和图标从 RCODE_HOST_APP 知道。 */
    char *exe=yc_self_exe(),*arg=yc_printf("--tool=%s",name),*log=yc_printf("%s/tools.log",TB.dir),*why=NULL;
    struct stat info;
    if (!stat(log,&info) && info.st_size>(1<<20)) remove(log);
    if (yc_host_path()) setenv("RCODE_HOST_APP",yc_host_path(),1);
    setenv("YCODE_CORE_EXE","",1);
    bool ok=exe && yc_spawn_detached(exe,arg,TB.dir,log,&why);
    if (!ok) fprintf(stderr,"toolbox: %s: %s\n",name,why ? why : "?");
    free(exe); free(arg); free(log); free(why);
    return ok;
}
