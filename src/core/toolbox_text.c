/* 工具箱共用文本任务。任务编号由后台分配，取消后迟到的结果无效。 */
#include "core/core_internal.h"
#include "core/agent/acp.h"
#include "core/sched.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <yyjson.h>

#ifdef __APPLE__
#define TOOL_JOBS 18
typedef struct { uint64_t job, api; int64_t id; } tool_job;
static struct { tool_job jobs[TOOL_JOBS]; uint64_t serial; } T;

static void text_result(void *u, int what, const char *text, size_t n, bool cut) {
    tool_job *slot = u;
    if (what == YC_TEXTJOB_DELTA) return;
    char *result = text ? yc_strndup(text, n) : NULL;
    yc_tool_reply(slot->id, result, what == YC_TEXTJOB_DONE && result && !cut ? NULL : "文本处理失败，请检查所选模型和账号。");
    free(result);
    slot->job = 0;
}

static void api_finished(uint64_t serial,int64_t id,const char *reply) {
    for (int i=0;i<TOOL_JOBS;i++) if (T.jobs[i].api==serial) {
        T.jobs[i].api=0;
        yc_tool_reply(id, reply, reply ? NULL : "供应商请求失败，请检查接口类型、模型和授权。");
        break;
    }
}

void yc_tool_text(int64_t id, const char *task, const char *sys, const char *prompt) {
    if (!prompt || !*prompt || strlen(prompt) > (128u<<10) || !sys || strlen(sys) > (64u<<10))
        return yc_tool_reply(id, NULL, "输入无效或内容太长。");
    tool_job *slot = NULL;
    for (int i = 0; i < TOOL_JOBS; i++) if (!T.jobs[i].job && !T.jobs[i].api) { slot = &T.jobs[i]; break; }
    if (!slot) return yc_tool_reply(id, NULL, "任务较多，请稍后重试。");
    char who[128], model[256];
    char *a = NULL, *m = NULL, *e = NULL;
    const char *ak = "toolbox.agent", *mk = "toolbox.model";
    static const char *const kinds[] = {"translate","polish","selection"};
    char custom_agent[64], custom_model[64];
    for (size_t i = 0; task && i < sizeof kinds / sizeof kinds[0]; i++) if (!strcmp(task, kinds[i])) {
        yc_snprintf(custom_agent, sizeof custom_agent, "toolbox.%sAgent", task);
        if (yc_setting_str(custom_agent, who, sizeof who)) {
            yc_snprintf(custom_model, sizeof custom_model, "toolbox.%sModel", task);
            ak = custom_agent;
            mk = custom_model;
        }
    }
#ifdef RCODE_C99_TOOLS
    if (yc_setting_bool("toolbox.ollama",false)) {
        if (!yc_setting_str("toolbox.localText",model,sizeof model)) yc_snprintf(model,sizeof model,"qwen3.5:7b");
        slot->id=id;
        slot->api=++T.serial;
        if (!yc_toolbox_api(NULL,model,sys,prompt,id,slot->api,api_finished)) {
            slot->api=0;
            yc_tool_reply(id,NULL,"请检查本机 Ollama 服务。");
        }
        return;
    }
#endif
    bool chosen = yc_setting_str(ak, who, sizeof who);
    if (chosen) {
        const yc_agent *agent = yc_textjob_agent(who);
        if (agent && !strcmp(agent->id, who)) {
            a = yc_strdup(who);
            m = yc_setting_str(mk, model, sizeof model) ? yc_strdup(model) : agent->url ? yc_agent_default_model(agent) : yc_textjob_default_model(agent);
            e = yc_textjob_default_effort(agent, m);
        }
    } else yc_translate_pick(&a, &m, &e);
    if (!a) return yc_tool_reply(id, NULL, "请在 RCode 设置的工具箱中选择可用的文本模型。");
    slot->id = id;
    const yc_agent *profile=yc_agent_find(a);
    if (profile && profile->url && *profile->url) {
        if (!chosen &&
            !yc_setting_str("translation.model", model, sizeof model)) {
            free(m);
            m = yc_agent_default_model(profile);
        }
        slot->api=++T.serial;
        if (!yc_toolbox_api(profile,m,sys,prompt,id,slot->api,api_finished)) {
            slot->api=0;
            yc_tool_reply(id,NULL,"模型或账号已变更，请在工具箱重新选择。");
        }
        free(a); free(m); free(e);
        return;
    }
    slot->job = yc_textjob_start(&(yc_textjob_req){ .agent = a, .model = m, .effort = e,
        .system = sys, .prompt = prompt, .folder = "toolbox" }, text_result, slot);
    if (!slot->job) yc_tool_reply(id, NULL, "无法启动所选模型，请检查账号或稍后再试。");
    free(a); free(m); free(e);
}

void yc_tool_cancel(int64_t id) {
    for (int i=0;i<TOOL_JOBS;i++) if (T.jobs[i].api && (!id || T.jobs[i].id==id)) {
        char key[64];
        yc_snprintf(key,sizeof key,"tool-api-%llu",(unsigned long long)T.jobs[i].api);
        T.jobs[i].api=0;
        yc_sched_cancel_key(key);
    }
    for (int i = 0; i < TOOL_JOBS; i++) if (T.jobs[i].job && (!id || T.jobs[i].id == id)) {
        yc_textjob_cancel(T.jobs[i].job);
        T.jobs[i].job = 0;
    }
}

#endif
