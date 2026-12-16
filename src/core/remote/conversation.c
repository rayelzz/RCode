/* 手机端只能操作已获授权的会话。删除主会话要明确确认，会同时删除的侧聊必须都已空闲。 */
#include "core/remote/internal.h"
#include <stdlib.h>

static bool has_choice(yyjson_val *options, const char *value) {
    size_t i,n;
    yyjson_val *o;
    yyjson_arr_foreach(options,i,n,o)
        if (rc_eq(value,yc_jstr(o,"value")) || has_choice(yyjson_obj_get(o,"options"),value)) return true;
    return false;
}

static bool has_option(yyjson_val *list, const char *key, const char *value) {
    if ((!rc_eq(key,"mode") && !rc_eq(key,"thought_level") && !rc_eq(key,"_speed")) ||
        !value || !*value || strlen(value)>128) return false;
    size_t i,n;
    yyjson_val *item;
    yyjson_arr_foreach(list,i,n,item)
        if (rc_eq(key,yc_jstr(item,"id"))) return has_choice(yyjson_obj_get(item,"options"),value);
    return false;
}

/* 草稿没有会话。按所选模型查询一次，逐个核对手机上明确选过的档位。 */
bool rc_web_new_options(const char *agent, const char *options) {
    if (!options) return true;
    yyjson_doc *d = yyjson_read(options,strlen(options),0);
    yyjson_val *root = yyjson_doc_get_root(d);
    const char *model = yc_jstr(root,"model");
    size_t fields = yyjson_obj_size(root), known = model ? 1 : 0;
    bool ok = fields && fields<=4 && (!model || (*model && strlen(model)<=256 &&
              strlen(model)==yyjson_get_len(yyjson_obj_get(root,"model")) && !strpbrk(model,"\r\n\t")));
    if (ok && fields>known) {
        char *json = yc_catalog_options(agent,model,NULL);
        yyjson_doc *catalog = json ? yyjson_read(json,strlen(json),0) : NULL;
        static const char *const keys[] = {"mode","thought_level","_speed"};
        for (size_t i=0; i<sizeof keys/sizeof *keys; i++) {
            const char *v = yc_jstr(root,keys[i]);
            if (v && strlen(v)==yyjson_get_len(yyjson_obj_get(root,keys[i])) &&
                has_option(yyjson_doc_get_root(catalog),keys[i],v)) known++;
        }
        yyjson_doc_free(catalog);
        free(json);
    }
    yyjson_doc_free(d);
    return ok && known==fields;   /* 未知字段、重复键及无效值一律不通过。 */
}

static bool offered(const yc_thread *t, const char *key, const char *value) {
    if (!yc_role_mode_allowed(t,key,value)) return false;
    const char *agent=t->agent_next ? t->agent_next : t->agent;
    char *catalog=NULL;
    const char *json=t->agent_next ? NULL : t->config_json;
    if (!json) json=catalog=yc_catalog_options(agent,NULL,t);
    if (!json) json=yc_agent_opts_of(agent);
    yyjson_doc *d=json ? yyjson_read(json,strlen(json),0) : NULL;
    bool ok=has_option(yyjson_doc_get_root(d),key,value);
    yyjson_doc_free(d);
    free(catalog);
    return ok;
}

static bool idle(const yc_thread *t) {
    return !t->turn_open && !t->pending && !t->nqueue && t->revert_turn<0 &&
           t->status!=TH_RUNNING && t->status!=TH_STARTING;
}

bool rc_web_conversation(const yc_msg *c, const yc_thread *t) {
    if (c->s3 || c->s4 || c->project) return false;
    switch (c->kind) {
    case CMD_THREAD_MARK:
        if (t->fork.side || c->s1 || c->s2) return false;
        if (t->archived) return c->i1==YC_MARK_ARCHIVE && !c->seq;
        if (c->i1==YC_MARK_SNOOZE) return !c->seq || (uint32_t)c->seq>time(NULL);
        return (c->i1==YC_MARK_PIN || c->i1==YC_MARK_ARCHIVE) && (c->seq==0 || c->seq==1);
    case CMD_RENAME_THREAD:
        return c->s1 && *c->s1 && strlen(c->s1)<=400 && !strpbrk(c->s1,"\r\n") && !c->s2;
    case CMD_DELETE_THREAD: {
        if (c->s2 || !idle(t)) return false;
        if (t->fork.side) return !c->i1 && !c->s1;
        if (!rc_eq(c->s1,"confirm") || (c->i1 && (c->i1!=1 || !yc_wt_deletable(t)))) return false;
        int sides=0;
        for (yc_thread *x=CORE.threads; x; x=x->next) {
            if (!x->fork.side || x->fork.source!=t->id) continue;
            if (!idle(x) || x->project!=t->project) return false;
            sides++;
        }
        return c->seq==sides;
    }
    case CMD_REVERT:
        return idle(t) && t->driver && !t->fork.side && !c->s1 && !c->s2 && c->i1>=0 &&
               c->i1<t->turn && c->seq>=0 && c->seq<=3;
    case CMD_TRANSLATE:
        return c->seq>0 && !c->s2 && c->s1 && *c->s1 && strlen(c->s1)<24 &&
               strspn(c->s1,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")==strlen(c->s1) &&
               (c->i1==YC_TRANSLATE_START || c->i1==YC_TRANSLATE_STOP);
    case CMD_SET_CONFIG:
        return offered(t,c->s1,c->s2);
    case CMD_QUEUE:
        if (c->s2) return false;
        if (c->i1==YC_QUEUE_RESUME) return t->queue_held && t->nqueue && !c->s1;
        for (int i=0;i<t->nqueue;i++) if (t->queue[i].id==c->seq) {
            if (c->i1==YC_QUEUE_EDIT) return c->s1 && *c->s1 && strlen(c->s1)<=64000;
            return !c->s1 && (c->i1==YC_QUEUE_REMOVE || c->i1==YC_QUEUE_SEND_NOW);
        }
        return false;
    default: return false;
    }
}
