/* 文本模型：润色、翻译、解释这些任务。平时请 RCode 用用户选的供应商回答（host.c），密钥不经过这里；
 * 选了本机 Ollama 时直接请求回环地址。任务编号由 service.c 分配，取消后迟到的结果丢掉。 */
#include "toolbox/toolbox.h"
#include "core/sched.h"
#include "os/curl.h"
#include "os/daemon.h"
#include <stdlib.h>
#include <string.h>

#define JOBS 18                          /* 同时进行的，多了就请用户稍后再试 */
#define PROMPT_MAX (128u<<10)
#define SYSTEM_MAX (64u<<10)
#define OLLAMA "http://127.0.0.1:11434"

typedef struct { int64_t id,ask; uint64_t local; } job;     /* ask：RCode 的，local：Ollama 的，都是 0 就是空位 */
static job jobs[JOBS];
static uint64_t serial;

static void answered(int64_t ask,const char *text) {
    for (int i=0;i<JOBS;i++) if (jobs[i].ask==ask) {
        jobs[i].ask=0;
        yc_tool_reply(jobs[i].id,text,text ? NULL : YC_T("core-tools-text-failed"));
        return;
    }
}

typedef struct { uint64_t serial; char *cfg,*url,*body,*reply; } request;
static void local_run(void *u) {
    request *r=u;
    const char *headers[]={"Content-Type: application/json",NULL};
    char *data=NULL;
    size_t n=0;
    int why,code=yc_curl_run(r->cfg,r->url,NULL,"POST",headers,r->body,&data,&n,&why);
    if (code>=200 && code<300 && data) {
        yyjson_doc *d=yyjson_read(data,n,0);
        yyjson_val *choice=yyjson_arr_get_first(yyjson_obj_get(yyjson_doc_get_root(d),"choices"));
        const char *text=yc_jstr(yyjson_obj_get(choice,"message"),"content");
        if (text && *text) r->reply=yc_strdup(text);
        yyjson_doc_free(d);
    }
    free(data);
}
static void local_after(void *u,bool ran) {
    request *r=u;
    for (int i=0;i<JOBS;i++) if (jobs[i].local==r->serial) {
        jobs[i].local=0;
        yc_tool_reply(jobs[i].id,ran ? r->reply : NULL,ran && r->reply ? NULL : YC_T("core-tools-text-local"));
        break;
    }
    free(r->cfg); free(r->url); free(r->body); free(r->reply); free(r);
}
static void local_ask(job *j,const char *system,const char *prompt) {
    char model[256],key[64];
    if (!yc_setting_str("toolbox.localText",model,sizeof model) || !*model) yc_snprintf(model,sizeof model,"qwen3.5:7b");
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d),*messages,*m;
    yyjson_mut_doc_set_root(d,o);
    yyjson_mut_obj_add_str(d,o,"model",model);
    messages=yyjson_mut_obj_add_arr(d,o,"messages");
    for (int i=0;i<2;i++) {
        m=yyjson_mut_arr_add_obj(d,messages);
        yyjson_mut_obj_add_str(d,m,"role",i ? "user" : "system");
        yyjson_mut_obj_add_str(d,m,"content",i ? prompt : system);
    }
    request *r=calloc(1,sizeof *r);
    if (!r) abort();
    r->serial=j->local=++serial;
    r->body=yyjson_mut_write(d,0,NULL);
    yyjson_mut_doc_free(d);
    const char *test=getenv("RCODE_SELFTEST") ? getenv("RCODE_TOOLS_OLLAMA") : NULL;
    r->url=yc_printf("%s/v1/chat/completions",test ? test : OLLAMA);
    r->cfg=yc_printf("%s/curl-%u-tool%llu.cfg",TB.dir,(unsigned)yc_self_pid(),(unsigned long long)r->serial);
    if (!r->body) { local_after(r,false); return; }
    yc_snprintf(key,sizeof key,"tool-local-%llu",(unsigned long long)r->serial);
    yc_sched(&(yc_task_opts){.lane=YC_LANE_NET,.key=key,.seconds=120},local_run,local_after,r);
}

/* 这一项单独选了供应商就用它的，否则用默认文本模型的。都没选时由 RCode 决定。 */
static bool chosen(const char *task,char who[128],char model[256]) {
    static const char *const own[]={"translate","polish","selection"};
    char key[64];
    for (size_t i=0;task && i<sizeof own/sizeof *own;i++) if (!strcmp(task,own[i])) {
        yc_snprintf(key,sizeof key,"toolbox.%sAgent",task);
        if (!yc_setting_str(key,who,128) || !*who) break;
        yc_snprintf(key,sizeof key,"toolbox.%sModel",task);
        yc_setting_str(key,model,256);
        return true;
    }
    if (!yc_setting_str("toolbox.agent",who,128) || !*who) return false;
    yc_setting_str("toolbox.model",model,256);
    return true;
}

void yc_tool_text(int64_t id,const char *task,const char *system,const char *prompt) {
    char who[128]="",model[256]="";
    job *j=NULL;
    if (!prompt || !*prompt || strlen(prompt)>PROMPT_MAX || !system || strlen(system)>SYSTEM_MAX) {
        yc_tool_reply(id,NULL,YC_T("core-tools-text-input")); return;
    }
    for (int i=0;i<JOBS && !j;i++) if (!jobs[i].ask && !jobs[i].local) j=&jobs[i];
    if (!j) { yc_tool_reply(id,NULL,YC_T("core-tools-text-busy")); return; }
    j->id=id;
    if (yc_setting_bool("toolbox.ollama",false)) { local_ask(j,system,prompt); return; }
    bool own=chosen(task,who,model);
    j->ask=tb_ask_model(own ? who : NULL,own && *model ? model : NULL,system,prompt,answered);
    if (!j->ask) yc_tool_reply(id,NULL,YC_T("core-tools-text-busy"));
}

void yc_tool_cancel(int64_t id) {
    for (int i=0;i<JOBS;i++) if (!id || jobs[i].id==id) {
        if (jobs[i].ask) tb_ask_cancel(jobs[i].ask);
        if (jobs[i].local) {
            char key[64];
            yc_snprintf(key,sizeof key,"tool-local-%llu",(unsigned long long)jobs[i].local);
            jobs[i].local=0;
            yc_sched_cancel_key(key);
        }
        jobs[i]=(job){0};
    }
}
