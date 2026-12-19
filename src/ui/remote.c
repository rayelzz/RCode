/* 远端窗口通过独立助手接入，工作台只保留入口、身份和本地草稿。 */
#include "ui/ui_internal.h"
#include "proto/link.h"
#include "os/daemon.h"
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

bool ui_remote(void) { return getenv("RCODE_REMOTE_ENV") != NULL; }

const char *ui_remote_label(void) {
    const char *s = getenv("RCODE_REMOTE_LABEL");
    return s && *s ? s : ui_remote() ? "SSH" : TR(remote_local);
}

static char *local_dir(void) {
    const char *local = getenv("RCODE_LOCAL_DATA");
    return local && *local ? yc_strdup(local) : yc_data_dir();
}

void ui_remote_open(const char *mode) {
    char *data = local_dir(), *app = yc_self_exe(), *path = NULL;
    const char *helper = NULL;
#ifdef _WIN32
    if (app) {
        yc_path_fwd(app);
        char *slash = strrchr(app,'/');
        if (slash) {
            *slash=0;
            path=yc_printf("%s/rcode-remote.exe",app);
            helper=path;
        }
    }
#else
    if (app) {
        char *p = strstr(app, "/" RCODE_APP_NAME ".app/Contents/MacOS/");
        if (p) {
            *p = 0;
            path = yc_printf("%s/" RCODE_COMPONENTS "/rcode-remote",app);
            helper = path;
        }
    }
#endif
    bool ok = helper && yc_spawn_detached(helper,mode,data,NULL,NULL);
#ifndef _WIN32
    if (!ok) {
        char *bin = yc_printf("%s/remote/bin/rcode-remote",data);
        ok = yc_spawn_detached(bin,mode,data,NULL,NULL);
        free(bin);
    }
#endif
    if (!ok) { yc_replace(&M.toast_text,TR(remote_missing)); M.toast_tone = 2; }
    free(app);
    free(path);
    free(data);
}

static char *json;

static void recent(cui_ctx *ui) {
    static double checked;
    if (!checked || yc_now()-checked > 2) {
        yc_msg *m = yc_msg_new(CMD_REMOTE);
        m->s1 = yc_strdup("recent");
        yc_core_send(m);
        checked = yc_now();
    }
    if (!json) return;
    yyjson_doc *d = yyjson_read(json,strlen(json),0);
    size_t i,n;
    yyjson_val *v;
    yyjson_arr_foreach(yyjson_doc_get_root(d), i,n,v) {
        const char *id = yyjson_get_str(yyjson_obj_get(v,"env")), *label = yyjson_get_str(yyjson_obj_get(v,"label"));
        if (!id || !label || strlen(id)!=32 || strspn(id,"abcdef0123456789")!=32) continue;
        bool here = ui_remote() && !strcmp(getenv("RCODE_REMOTE_ENV"),id);
        char row[168];
        yc_snprintf(row,sizeof row,"SSH · %s",label);
        if (kit_menu_item(ui,row,.checked = here) && !here) {
            char cmd[48];
            yc_snprintf(cmd,sizeof cmd,"open:%s",id);
            ui_remote_open(cmd);
        }
    }
    yyjson_doc_free(d);
}

void ui_remote_button(cui_ctx *ui) {
#if defined(__APPLE__) || defined(_WIN32)
    bool remote = ui_remote();
    const char *name = ui_remote_label();
    const char *short_name = strlen(name)>12 ? "SSH" : name;
    kit_dropdown(ui,"work-host",.label = short_name,.width = 248,.tip = name) {
        if (kit_menu_item(ui,TR(remote_local),.checked = !remote) && remote) ui_remote_open("local");
        recent(ui);
        kit_menu_separator(ui);
        if (kit_menu_item(ui,TR(remote_add))) ui_remote_open("add");
        if (kit_menu_item(ui,TR(cmd_remote))) ui_remote_open("manage");
        if (remote) {
            if (kit_menu_item(ui,TR(remote_folder))) ui_remote_open("folders");
            if (yc_link_state()!=YC_LINK_UP && kit_menu_item(ui,TR(remote_retry))) ui_remote_open("retry");
            if (kit_menu_item(ui,TR(remote_disconnect))) M.quit_all = true;
        }
    }
#else
    (void)ui;
#endif
}

void ui_remote_event(const yc_msg *m) {
    if (m->s1 && !strcmp(m->s1,"recent")) { yc_replace(&json,m->s2); return; }
    if (!ui_remote() || !m->s1 || !m->s2) return;
    if (!strcmp(m->s1,"trust") && yc_path_absolute(m->s2)) {
        ui_trust_then_import(m->s2,NULL,NULL,NULL);
        M.front=true;
    } else if (!strcmp(m->s1,"draft")) {
        ui_thread *t = m->thread ? model_thread(m->thread) : model_draft(m->project,true);
        if (!t) return;
        char *text = ui_draft(t);
        size_t n = strlen(text);
        if (!strcmp(text,m->s2)) return;
        if (n + strlen(m->s2) + 2 <= UI_DRAFT_CAP) {
            if (n) text[n++] = '\n';
            memcpy(text+n,m->s2,strlen(m->s2)+1);
            if (m->s3) ui_composer_attach_json(t,m->s3);
        }
        t->caret_end=t->want_focus=true;
    }
}
