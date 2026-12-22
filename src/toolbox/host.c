/* 与 RCode 的连接：标准输入输出上的 MCP，一行一条 JSON（docs/plugins.md）。RCode 是客户端，这里是服务端：命令是工具，设置页是
 * panel:// 资源。反过来请 RCode 放草稿、弹提示、打开设置页、列出供应商和问文本模型。标准输入关闭就是 RCode 要它结束。
 * 全部在事件循环上，收到的内容和别的外部输入一样不可信。 */
#include "toolbox/toolbox.h"
#include "ui/lang/tr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_MAX_BYTES (16u<<20)         /* 更长的一行：对方不是 RCode，结束 */
#define UNSENT_MAX (32u<<20)             /* RCode 一直不读，结束 */
#define ASKS 48                          /* 等 RCode 回答的，满了就当作没有成功 */
#define TARGETS 32                       /* 记得的会话，更早的由用户重新选 */
#define PROVIDERS 256
#define MODELS 500                       /* 一个供应商的 */
#define RESULT_MAX (1u<<20)

enum { A_PROVIDERS, A_DRAFT, A_MODEL, A_OTHER };
typedef struct { int64_t id; int kind; void (*done)(int64_t,const char *); } asked;
typedef struct { uv_write_t write; char *text; size_t n; } parcel;

static uv_pipe_t in,out;
static yc_buf line;
static size_t unsent;
static asked asks[ASKS];
static int64_t next_id;
static struct { int64_t id; char *json; } targets[TARGETS];
static int64_t next_target;
static tb_provider *providers;
static int nproviders;
static char *provider_text;              /* 上一次的回答，一样就不重来 */
static char *keys_told;
static bool started,ready,stopping,waiting_providers,ask_again;

/* ---- 发出去 ---- */

static void written(uv_write_t *w,int status) {
    parcel *p=(parcel *)w;
    unsent-=p->n;
    free(p->text); free(p);
    if (status<0 && !stopping) tb_quit();
}
static void send_doc(yyjson_mut_doc *d) {      /* d 交出去 */
    size_t n=0;
    char *text=started && !stopping ? yyjson_mut_write(d,YYJSON_WRITE_NEWLINE_AT_END,&n) : NULL;
    yyjson_mut_doc_free(d);
    if (!text) return;
    if (unsent+n>UNSENT_MAX) { free(text); tb_quit(); return; }
    parcel *p=calloc(1,sizeof *p);
    if (!p) abort();
    p->text=text; p->n=n;
    unsent+=n;
    uv_buf_t b=uv_buf_init(text,(unsigned)n);
    if (uv_write(&p->write,(uv_stream_t *)&out,&b,1,written)) { unsent-=n; free(text); free(p); tb_quit(); }
}
static yyjson_mut_val *envelope(yyjson_mut_doc *d) {
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,o);
    yyjson_mut_obj_add_str(d,o,"jsonrpc","2.0");
    return o;
}
static void notify(const char *method,yyjson_mut_doc *d,yyjson_mut_val *params) {
    yyjson_mut_val *o=envelope(d);
    yyjson_mut_obj_add_str(d,o,"method",method);
    if (params) yyjson_mut_obj_add_val(d,o,"params",params);
    send_doc(d);
}
/* 0：没有发出去 */
static int64_t request(const char *method,yyjson_mut_doc *d,yyjson_mut_val *params,int kind,void (*done)(int64_t,const char *)) {
    asked *a=NULL;
    for (int i=0;i<ASKS && !a;i++) if (!asks[i].id) a=&asks[i];
    if (!a || !ready || stopping) { yyjson_mut_doc_free(d); return 0; }
    int64_t id=++next_id;
    *a=(asked){.id=id,.kind=kind,.done=done};
    yyjson_mut_val *o=envelope(d);
    yyjson_mut_obj_add_sint(d,o,"id",id);
    yyjson_mut_obj_add_str(d,o,"method",method);
    yyjson_mut_obj_add_val(d,o,"params",params ? params : yyjson_mut_obj(d));
    send_doc(d);
    return id;
}
static void answer(yyjson_val *id,yyjson_mut_doc *d,yyjson_mut_val *result) {
    yyjson_mut_val *o=envelope(d);
    yyjson_mut_obj_add_val(d,o,"id",yyjson_val_mut_copy(d,id));
    yyjson_mut_obj_add_val(d,o,"result",result);
    send_doc(d);
}
static void refuse(yyjson_val *id,int code,const char *why) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=envelope(d),*e;
    yyjson_mut_obj_add_val(d,o,"id",yyjson_val_mut_copy(d,id));
    e=yyjson_mut_obj_add_obj(d,o,"error");
    yyjson_mut_obj_add_int(d,e,"code",code);
    yyjson_mut_obj_add_str(d,e,"message",why);
    send_doc(d);
}

void tb_toast(const char *text,int tone) {
    if (!text || !*text) return;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p=yyjson_mut_obj(d);
    yyjson_mut_obj_add_strcpy(d,p,"text",yc_tr_core_rot(text));
    yyjson_mut_obj_add_str(d,p,"tone",tone==2 ? "danger" : tone==1 ? "success" : "info");
    request("rcode/toast",d,p,A_OTHER,NULL);
}

/* ---- 放回哪个会话 ---- */

/* RCode 随命令给的目标原样留着，用编号指代。没有打开的会话就没有目标，结果由用户选。 */
static int64_t target_of(yyjson_val *target) {
    if (!yyjson_get_sint(yyjson_obj_get(target,"project"))) return 0;
    char *json=yyjson_val_write(target,0,NULL);
    if (!json) return 0;
    int at=0;
    for (int i=0;i<TARGETS;i++) {
        if (targets[i].id && !strcmp(targets[i].json,json)) { free(json); return targets[i].id; }
        if (targets[i].id<targets[at].id) at=i;
    }
    free(targets[at].json);
    targets[at].json=json;
    return targets[at].id=++next_target;
}
static yyjson_mut_val *target_json(yyjson_mut_doc *d,int64_t id) {
    for (int i=0;id && i<TARGETS;i++) if (targets[i].id==id) return yyjson_mut_rawcpy(d,targets[i].json);
    return NULL;
}

void tb_host_draft(int64_t target,const char *text,const char *file) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p=yyjson_mut_obj(d),*to=target_json(d,target);
    if (text && *text) yyjson_mut_obj_add_strcpy(d,p,"text",text);
    if (file && *file) yyjson_mut_arr_add_strcpy(d,yyjson_mut_obj_add_arr(d,p,"files"),file);
    if (to) yyjson_mut_obj_add_val(d,p,"target",to);
    if (!request("rcode/draft",d,p,A_DRAFT,NULL)) tb_toast(YC_T("core-toolbox-full"),2);
}

void tb_host_event(yc_msg *m) {
    if (!strcmp(m->s1,"status")) tb_page_status(m->s2);
    else if (!strcmp(m->s1,"error")) tb_toast(m->s2,2);
    else if (!strcmp(m->s1,"open")) {
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *p=yyjson_mut_obj(d);
        yyjson_mut_obj_add_strcpy(d,p,"panel",m->s2);
        request("rcode/open",d,p,A_OTHER,NULL);
    }
    yc_msg_free(m);       /* 其余的（保存好了、模型准备好了）由设置页自己反映 */
}

/* ---- 供应商 ---- */

static void provider_free(tb_provider *p) {
    for (int i=0;i<p->nmodels;i++) free(p->models[i]);
    free(p->models); free(p->id); free(p->name); free(p->type); free(p->url); free(p->key); free(p->wire);
}
static void providers_free(void) {
    for (int i=0;i<nproviders;i++) provider_free(&providers[i]);
    free(providers);
    providers=NULL; nproviders=0;
}
static void providers_ask(void) {
    if (waiting_providers) { ask_again=true; return; }
    waiting_providers=request("rcode/providers",yyjson_mut_doc_new(NULL),NULL,A_PROVIDERS,NULL)!=0;
}
static void providers_came(yyjson_val *result) {
    yyjson_val *list=yyjson_obj_get(result,"providers"),*x,*m;
    char *text=yyjson_val_write(list,0,NULL);
    size_t i,n,k,max;
    if (!yyjson_is_arr(list) || !text || (provider_text && !strcmp(text,provider_text))) { free(text); return; }
    free(provider_text);
    provider_text=text;
    providers_free();
    n=yyjson_arr_size(list);
    providers=calloc(n<PROVIDERS ? n+1 : PROVIDERS,sizeof *providers);
    if (!providers) abort();
    yyjson_arr_foreach(list,i,n,x) {
        const char *id=yc_jstr(x,"id"),*name=yc_jstr(x,"name"),*type=yc_jstr(x,"type"),*api=yc_jstr(x,"api");
        if (nproviders==PROVIDERS) break;
        if (!id || !type) continue;
        tb_provider *p=&providers[nproviders++];
        yyjson_val *models=yyjson_obj_get(x,"models");
        *p=(tb_provider){.id=yc_strdup(id),.name=yc_strdup(name ? name : id),.type=yc_strdup(type),.url=yc_strdup(yc_jstr(x,"url") ? yc_jstr(x,"url") : ""),
            .key=yc_strdup(yc_jstr(x,"key")),.wire=yc_strdup(yc_jstr(x,"wire")),.anthropic=api && !strcmp(api,"anthropic")};
        p->models=calloc(yyjson_arr_size(models)+1,sizeof *p->models);
        if (!p->models) abort();
        yyjson_arr_foreach(models,k,max,m) if (yyjson_is_str(m) && p->nmodels<MODELS) p->models[p->nmodels++]=yc_strdup(yyjson_get_str(m));
    }
    tb_prefs_changed();
}
const tb_provider *tb_provider_nth(int i) { return i>=0 && i<nproviders ? &providers[i] : NULL; }
const tb_provider *tb_provider_find(const char *id) {
    for (int i=0;id && i<nproviders;i++) if (!strcmp(providers[i].id,id)) return &providers[i];
    return NULL;
}
bool tb_has_model(const tb_provider *p,const char *model) {
    for (int i=0;p && model && i<p->nmodels;i++) if (!strcmp(p->models[i],model)) return true;
    return false;
}

/* ---- 文本模型 ---- */

int64_t tb_ask_model(const char *provider,const char *model,const char *system,const char *prompt,void (*done)(int64_t,const char *)) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p=yyjson_mut_obj(d),*m=yyjson_mut_arr_add_obj(d,yyjson_mut_obj_add_arr(d,p,"messages")),*c;
    yyjson_mut_obj_add_str(d,m,"role","user");
    c=yyjson_mut_obj_add_obj(d,m,"content");
    yyjson_mut_obj_add_str(d,c,"type","text");
    yyjson_mut_obj_add_strcpy(d,c,"text",prompt);
    yyjson_mut_obj_add_strcpy(d,p,"systemPrompt",system);
    yyjson_mut_obj_add_int(d,p,"maxTokens",4096);
    if (provider) {
        c=yyjson_mut_obj_add_obj(d,yyjson_mut_obj_add_obj(d,p,"_meta"),"rcode/model");
        yyjson_mut_obj_add_strcpy(d,c,"provider",provider);
        if (model) yyjson_mut_obj_add_strcpy(d,c,"model",model);
    }
    return request("sampling/createMessage",d,p,A_MODEL,done);
}
void tb_ask_cancel(int64_t id) {
    for (int i=0;i<ASKS;i++) if (id && asks[i].id==id) {
        asks[i]=(asked){0};
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *p=yyjson_mut_obj(d);
        yyjson_mut_obj_add_sint(d,p,"requestId",id);
        notify("notifications/cancelled",d,p);
    }
}

static void answered(yyjson_val *msg,int64_t id) {
    yyjson_val *result=yyjson_obj_get(msg,"result");
    for (int i=0;i<ASKS;i++) if (asks[i].id==id) {
        asked a=asks[i];
        asks[i]=(asked){0};
        if (a.kind==A_PROVIDERS) {
            waiting_providers=false;
            if (result) providers_came(result);
            if (ask_again) { ask_again=false; providers_ask(); }
        }
        else if (a.kind==A_DRAFT && !result) tb_toast(YC_T("core-toolbox-full"),2);
        else if (a.kind==A_MODEL) {
            const char *text=yc_jstr(yyjson_obj_get(result,"content"),"text");
            a.done(id,text && *text && strlen(text)<=RESULT_MAX ? text : NULL);
        }
        return;
    }
}

/* ---- RCode 问的 ---- */

static void look(yyjson_val *o) {
    tb_host_look(yc_jstr(o,"language"),yc_jstr(o,"theme"));
}

static void initialize(yyjson_val *id,yyjson_val *params) {
    static const char *const known[]={"2025-06-18","2025-03-26","2024-11-05"};
    const char *asks_for=yc_jstr(params,"protocolVersion"),*version=known[0];
    for (size_t i=0;asks_for && i<sizeof known/sizeof *known;i++) if (!strcmp(known[i],asks_for)) version=known[i];
    look(yyjson_obj_get(yyjson_obj_get(yyjson_obj_get(params,"capabilities"),"experimental"),"rcode"));
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d),*c;
    yyjson_mut_obj_add_str(d,o,"protocolVersion",version);
    c=yyjson_mut_obj_add_obj(d,o,"capabilities");
    yyjson_mut_obj_add_bool(d,yyjson_mut_obj_add_obj(d,c,"tools"),"listChanged",true);
    yyjson_mut_obj_add_obj(d,c,"resources");
    c=yyjson_mut_obj_add_obj(d,o,"serverInfo");
    yyjson_mut_obj_add_str(d,c,"name","rcode-toolbox");
    yyjson_mut_obj_add_str(d,c,"version",RCODE_TOOLBOX_VERSION);
    answer(id,d,o);
}

static void tools(yyjson_val *id) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d),*list=yyjson_mut_obj_add_arr(d,o,"tools"),*t;
    for (const tb_action *a=TB_ACTIONS;a->id;a++) {
        char key[64];
        const char *binding=tb_binding(a->id);
        t=yyjson_mut_arr_add_obj(d,list);
        yyjson_mut_obj_add_str(d,t,"name",a->id);
        yyjson_mut_obj_add_str(d,t,"title",yc_tr(a->title));
        yyjson_mut_obj_add_str(d,yyjson_mut_obj_add_obj(d,t,"inputSchema"),"type","object");
        if (!binding) continue;
        tb_key_text(binding,key,sizeof key);
        yyjson_mut_obj_add_strcpy(d,yyjson_mut_obj_add_obj(d,t,"_meta"),"rcode/shortcut",key);
    }
    yc_replace(&keys_told,NULL);
    keys_told=tb_bindings();
    answer(id,d,o);
}

static void call(yyjson_val *id,yyjson_val *params) {
    const char *name=yc_jstr(params,"name");
    const tb_action *a=TB_ACTIONS;
    char *why=NULL;
    if (!name || strlen(name)>60) { refuse(id,-32602,"no such tool"); return; }
    if (!tb_page_do(name,yyjson_obj_get(params,"arguments"),&why)) {
        while (a->id && strcmp(a->id,name)) a++;
        if (!a->id) { refuse(id,-32602,"no such tool"); return; }
        yc_msg m={.kind=CMD_TOOLBOX,.from=TB_HOST,.s1=(char *)a->id};
        /* 在 RCode 里选中文字再点的两个：文字随命令来，保存到笔记没有文字时开一条空的 */
        const char *text=yc_jstr(yyjson_obj_get(params,"arguments"),"text");
        bool save=!strcmp(a->id,"saveNote");
        if (text && *text && (save || !strcmp(a->id,"translate"))) m.s2=(char *)text;
        else if (save) m.s1="newNote";
        if (a->draft) m.project=target_of(yyjson_obj_get(yyjson_obj_get(params,"_meta"),"rcode/target"));
        tb_command(&m);
    }
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d),*content=yyjson_mut_obj_add_arr(d,o,"content");
    if (why) {
        yyjson_mut_val *c=yyjson_mut_arr_add_obj(d,content);
        yyjson_mut_obj_add_str(d,c,"type","text");
        yyjson_mut_obj_add_strcpy(d,c,"text",yc_tr_core_rot(why));
        yyjson_mut_obj_add_bool(d,o,"isError",true);
        free(why);
    }
    answer(id,d,o);
}

static void read_page(yyjson_val *id,yyjson_val *params) {
    const char *uri=yc_jstr(params,"uri");
    char *page=uri && !strncmp(uri,"panel://",8) ? tb_page(uri+8) : NULL;
    if (!page) { refuse(id,-32602,"no such panel"); return; }
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d),*c=yyjson_mut_arr_add_obj(d,yyjson_mut_obj_add_arr(d,o,"contents"));
    yyjson_mut_obj_add_strcpy(d,c,"uri",uri);
    yyjson_mut_obj_add_str(d,c,"mimeType","application/json");
    yyjson_mut_obj_add_str(d,c,"text",page);
    answer(id,d,o);
    free(page);
}

static void resources(yyjson_val *id) {
    static const char *const pages[]={TB_PAGE,TB_KEYS};
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d),*list=yyjson_mut_obj_add_arr(d,o,"resources");
    for (int i=0;i<2;i++) {
        char uri[40];
        yyjson_mut_val *r=yyjson_mut_arr_add_obj(d,list);
        yc_snprintf(uri,sizeof uri,"panel://%s",pages[i]);
        yyjson_mut_obj_add_strcpy(d,r,"uri",uri);
        yyjson_mut_obj_add_str(d,r,"name",pages[i]);
    }
    answer(id,d,o);
}

void tb_host_page(const char *panel) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *p=yyjson_mut_obj(d);
    char uri[40],*now=!strcmp(panel,TB_KEYS) ? tb_bindings() : NULL;
    if (!ready) { yyjson_mut_doc_free(d); free(now); return; }
    yc_snprintf(uri,sizeof uri,"panel://%s",panel);
    yyjson_mut_obj_add_strcpy(d,p,"uri",uri);
    notify("notifications/resources/updated",d,p);
    if (now && keys_told && strcmp(now,keys_told)) notify("notifications/tools/list_changed",yyjson_mut_doc_new(NULL),NULL);
    free(now);
}

static void notified(const char *method,yyjson_val *params) {
    if (!strcmp(method,"notifications/initialized")) {
        if (ready) return;
        ready=true;
        providers_ask();
        tb_prefs_changed();
    } else if (!strcmp(method,"notifications/rcode/settings")) { look(params); tb_prefs_changed(); }
    else if (!strcmp(method,"notifications/rcode/providers")) providers_ask();
    else if (!strcmp(method,"notifications/rcode/selection")) {
        yyjson_val *text=yyjson_obj_get(params,"text");
        if (yyjson_is_str(text) && yyjson_get_len(text)==strlen(yyjson_get_str(text)))
            tb_command(&(yc_msg){.kind=CMD_TOOLBOX,.from=TB_HOST,.s1="selected",.s2=(char *)yyjson_get_str(text)});
    }
}

static void take(const char *text,size_t n) {
    yyjson_doc *d=yyjson_read(text,n,0);
    yyjson_val *msg=yyjson_doc_get_root(d),*id=yyjson_obj_get(msg,"id"),*params=yyjson_obj_get(msg,"params");
    const char *method=yc_jstr(msg,"method");
    bool named=yyjson_is_str(id) || yyjson_is_int(id);
    if (method && !id) notified(method,params);
    else if (method && named) {
        if (!strcmp(method,"initialize")) initialize(id,params);
        else if (!strcmp(method,"tools/list")) tools(id);
        else if (!strcmp(method,"tools/call")) call(id,params);
        else if (!strcmp(method,"resources/list")) resources(id);
        else if (!strcmp(method,"resources/read")) read_page(id,params);
        else if (!strcmp(method,"ping")) { yyjson_mut_doc *r=yyjson_mut_doc_new(NULL); answer(id,r,yyjson_mut_obj(r)); }
        else refuse(id,-32601,"not something the toolbox does");
    } else if (yyjson_is_int(id)) answered(msg,yyjson_get_sint(id));
    yyjson_doc_free(d);
}

static void room(uv_handle_t *h,size_t want,uv_buf_t *b) {
    static char buf[65536];
    (void)h; (void)want;
    *b=uv_buf_init(buf,sizeof buf);
}
static void came(uv_stream_t *s,ssize_t n,const uv_buf_t *b) {
    (void)s;
    if (n<0) { tb_quit(); return; }
    const char *p=b->base,*end=p+n,*nl;
    while (!stopping && p<end && (nl=memchr(p,'\n',(size_t)(end-p)))) {
        yc_buf_append(&line,p,(size_t)(nl-p));
        if (line.len) take(line.p,line.len);
        line.len=0;
        if (line.cap>(1u<<20)) yc_buf_free(&line);
        p=nl+1;
    }
    if (p<end) yc_buf_append(&line,p,(size_t)(end-p));
    if (line.len>LINE_MAX_BYTES) { fprintf(stderr,"toolbox: a line too long\n"); tb_quit(); }
}

void tb_host_start(void) {
    uv_pipe_init(&TB.loop,&in,0);
    uv_pipe_init(&TB.loop,&out,0);
    started=!uv_pipe_open(&in,0) && !uv_pipe_open(&out,1);
    if (!started) { tb_quit(); return; }
    uv_read_start((uv_stream_t *)&in,room,came);
}
void tb_host_stop(void) {
    stopping=true;
    if (started) uv_read_stop((uv_stream_t *)&in);
}
