/* 手机只接收共用的会话偏好。账号、凭证、其他主机设置都不转发。 */
#include "core/remote/internal.h"
#include "base/chat_languages.h"
#include <stdlib.h>

bool rc_preference_allowed(const yc_msg *c) {
    if (c->thread || c->project || c->s3 || c->s4 || !c->s1 || !c->s2) return false;
    const char *v = c->s2;
    if (rc_eq(c->s1,"chat.followUp")) return rc_eq(v,"\"queue\"") || rc_eq(v,"\"steer\"");
    if (rc_eq(c->s1,"chat.group")) return rc_eq(v,"\"project\"") || rc_eq(v,"\"recent\"");
    if (rc_eq(c->s1,"chat.sort")) return rc_eq(v,"\"recent\"") || rc_eq(v,"\"created\"") || rc_eq(v,"\"name\"");
    if (rc_eq(c->s1,"translation.send")) return rc_eq(v,"false") || rc_eq(v,"true");
    if (rc_eq(c->s1,"translation.language") || rc_eq(c->s1,"translation.sendLanguage")) {
        if (rc_eq(v,"\"\"")) return rc_eq(c->s1,"translation.language");
        for (size_t i=0;i<sizeof TR_LANGS/sizeof TR_LANGS[0];i++) {
            char json[32];
            yc_snprintf(json,sizeof json,"\"%s\"",TR_LANGS[i].tag);
            if (rc_eq(v,json)) return true;
        }
    }
    return false;
}

yc_msg *rc_preferences(void) {
    yc_msg *x=yc_msg_new(EV_REMOTE);
    char value[1024], lang[24], ui[24];
    x->s1=yc_strdup("preferences");
    x->s2=yc_strdup(yc_setting_str("chat.followUp",value,sizeof value) && rc_eq(value,"steer") ? "steer" : "queue");
    yc_setting_str("translation.language",lang,sizeof lang);
    yc_setting_str("ui.language",ui,sizeof ui);
    x->s3=yc_strdup(*lang ? lang : rc_eq(ui,"en-US") ? "en-US" : "zh-CN");

    yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc,o);
    yyjson_mut_obj_add_str(doc,o,"group",yc_setting_str("chat.group",value,sizeof value) && rc_eq(value,"recent") ? "recent" : "project");
    yc_setting_str("chat.sort",value,sizeof value);
    yyjson_mut_obj_add_strcpy(doc,o,"sort",rc_eq(value,"created") || rc_eq(value,"name") ? value : "recent");
    yyjson_mut_obj_add_str(doc,o,"replyLanguage",lang);
    yyjson_mut_obj_add_bool(doc,o,"translateSend",yc_setting_bool("translation.send",false));
    yyjson_mut_obj_add_strcpy(doc,o,"sendLanguage",yc_setting_str("translation.sendLanguage",value,sizeof value) ? value : "en-US");
    yyjson_mut_val *languages=yyjson_mut_obj_add_obj(doc,o,"languages");
    for (size_t i=0;i<sizeof TR_LANGS/sizeof TR_LANGS[0];i++)
        yyjson_mut_obj_add_str(doc,languages,TR_LANGS[i].tag,TR_LANGS[i].name);
    if (yc_setting_str("chat.defaultAgent",value,sizeof value)) {
        yyjson_mut_obj_add_strcpy(doc,o,"agent",value);
        if (yc_setting_str("chat.defaultModel",value,sizeof value)) yyjson_mut_obj_add_strcpy(doc,o,"model",value);
    } else {
        char *pick=yc_prefs_agent();
        if (pick) yyjson_mut_obj_add_strcpy(doc,o,"agent",pick);
        free(pick);
    }
    x->s4=yyjson_mut_write(doc,0,NULL);
    yyjson_mut_doc_free(doc);
    return x;
}

/* 沿用上次选择时，已连接的手机也要拿到最新的主机默认值。 */
void yc_remote_defaults_changed(void) {
    uint32_t to=0;
    for (int i=1;i<=YC_CLIENTS;i++) if (yc_remote_web(i)) to|=yc_client_bit(i);
    if (!to) return;
    yc_msg *m=rc_preferences();
    m->to=to;
    yc_emit(m);
}
