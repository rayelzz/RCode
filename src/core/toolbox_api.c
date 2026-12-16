/* 工具箱直接使用现有供应商档案。网络和密钥留在后台，不建编程会话。 */
#include "core/core_internal.h"
#include "core/sched.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

typedef struct {
    char *url, *body, *auth, *cfg, *reply;
    bool anthropic, responses;
    int64_t id;
    uint64_t serial;
    void (*done)(uint64_t,int64_t,const char *);
} tool_api;

static void messages(yyjson_mut_doc *d, yyjson_mut_val *root, const char *system, const char *text, bool anthropic) {
    yyjson_mut_val *a = yyjson_mut_obj_add_arr(d,root,"messages");
    if (anthropic) {
        yyjson_mut_obj_add_strcpy(d,root,"system",system);
        yyjson_mut_obj_add_int(d,root,"max_tokens",4096);
    }
    for (int i=anthropic ? 1 : 0;i<2;i++) {
        yyjson_mut_val *msg=yyjson_mut_obj(d);
        yyjson_mut_obj_add_str(d,msg,"role",i ? "user" : "system");
        yyjson_mut_obj_add_strcpy(d,msg,"content",i ? text : system);
        yyjson_mut_arr_append(a,msg);
    }
}

static void collect(yc_buf *b, yyjson_val *parts) {
    size_t i,n;
    yyjson_val *p;
    yyjson_arr_foreach(parts,i,n,p) {
        const char *v=yc_jstr(p,"text");
        if (v) yc_buf_puts(b,v);
    }
}

static void api_work(void *u) {
    tool_api *j=u;
    const char *headers[]={"Content-Type: application/json", j->auth, NULL};
    char *data=NULL,*err=NULL;
    size_t len=0;
    int code=yc_curl_req(j->cfg,j->url,NULL,"POST",headers,j->body,&data,&len,&err);
    if (code>=200 && code<300 && data) {
        yyjson_doc *d=yyjson_read(data,len,0);
        yyjson_val *o=yyjson_doc_get_root(d);
        yc_buf b={0};
        if (j->anthropic) collect(&b,yyjson_obj_get(o,"content"));
        else if (j->responses) {
            size_t i,n; yyjson_val *item;
            yyjson_arr_foreach(yyjson_obj_get(o,"output"),i,n,item) {
                const char *kind=yc_jstr(item,"type");
                if (kind && !strcmp(kind,"message")) collect(&b,yyjson_obj_get(item,"content"));
            }
        } else {
            yyjson_val *choice=yyjson_arr_get_first(yyjson_obj_get(o,"choices"));
            const char *text=yc_jstr(yyjson_obj_get(choice,"message"),"content");
            if (text) yc_buf_puts(&b,text);
        }
        if (b.len && b.len<=YC_TEXTJOB_OUT) j->reply=yc_buf_take(&b);
        yc_buf_free(&b);
        yyjson_doc_free(d);
    }
    free(err); free(data);
}

static void api_after(void *u, bool ran) {
    tool_api *j=u;
    j->done(j->serial,j->id,ran ? j->reply : NULL);
    free(j->reply); free(j->cfg); free(j->body); free(j->auth); free(j->url); free(j);
}

bool yc_toolbox_model_exists(const yc_agent *a, const char *model) {
    if (!a || a->disabled || !a->url || !*a->url || !a->models || !model || !*model) return false;
    yyjson_doc *d=yyjson_read(a->models,strlen(a->models),0);
    bool ok=false;
    size_t i,n; yyjson_val *item;
    yyjson_arr_foreach(yyjson_doc_get_root(d),i,n,item) {
        const char *v=yc_jstr(item,"value");
        if (v && !strcmp(model,v)) { ok=true; break; }
    }
    yyjson_doc_free(d);
    return ok;
}

bool yc_toolbox_api(const yc_agent *a, const char *model, const char *system, const char *text, int64_t id,
                    uint64_t serial, void (*done)(uint64_t,int64_t,const char *)) {
#ifdef RCODE_C99_TOOLS
    /* 本机模式仅允许回环地址，不读取任何远程凭据。 */
    const yc_agent local = { .url="http://127.0.0.1:11434/v1", .wire="chat" };
    if (!a) a=&local;
    else
#endif
    if (!yc_toolbox_model_exists(a,model) || yc_profile_type(a->wire)!=YC_MODEL_AGENT || (strncmp(a->url,"https://",8) && strncmp(a->url,"http://",7))) return false;
    char *missing=NULL;
    char *secret=yc_agent_expand(a->key ? a->key : "",&missing);
    if (missing || !secret || strpbrk(secret,"\r\n")) { free(missing); free(secret); return false; }
    tool_api *j=calloc(1,sizeof *j);
    if (!j) abort();
    j->id=id; j->serial=serial; j->done=done;
    j->anthropic=a->driver==&YC_DRIVER_CLAUDE;
    j->responses=!j->anthropic && !(a->wire && !strcmp(a->wire,"chat"));
    j->auth=yc_printf(j->anthropic ? "x-api-key: %s" : "Authorization: Bearer %s",secret);
    free(secret);
    const char *suffix=j->anthropic ? "/messages" : j->responses ? "/responses" : "/chat/completions";
    size_t n=strlen(a->url);
    while (n && a->url[n-1]=='/') n--;
    const char *path=strchr(strstr(a->url,"://")+3,'/');
    bool entire=n>=strlen(suffix) && !strncmp(a->url+n-strlen(suffix),suffix,strlen(suffix));
    bool version=n>=3 && !strncmp(a->url+n-3,"/v1",3);
    j->url=yc_printf("%.*s%s%s",(int)n,a->url, !entire && !version && (j->anthropic || !path || path>=a->url+n) ? "/v1" : "",entire ? "" : suffix);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,root);
    yyjson_mut_obj_add_strcpy(d,root,"model",model);
    if (j->responses) {
        yyjson_mut_obj_add_strcpy(d,root,"instructions",system);
        yyjson_mut_obj_add_strcpy(d,root,"input",text);
        yyjson_mut_obj_add_bool(d,root,"store",false);
    } else messages(d,root,system,text,j->anthropic);
    j->body=yyjson_mut_write(d,0,NULL);
    yyjson_mut_doc_free(d);
    if (!j->body) { api_after(j,false); return true; }
    j->cfg=yc_printf("%s/curl-%u-tool%llu.cfg",CORE.data_dir,(unsigned)uv_os_getpid(),(unsigned long long)serial);
    char key[64];
    yc_snprintf(key,sizeof key,"tool-api-%llu",(unsigned long long)serial);
    yc_sched(&(yc_task_opts){.lane=YC_LANE_NET,.key=key,.seconds=120},api_work,api_after,j);
    return true;
}
