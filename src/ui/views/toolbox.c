/* 操作从工具菜单发给本机核心，设置页只显示偏好。 */
#include "ui/ui_internal.h"
#include "ui/tray/tool_menu.h"
#include "proto/link.h"
#ifdef RCODE_C99_TOOLS
#include "os/tools.h"
#include <cui/cui_app.h>
#include "ui/views/tool_languages.h"
#include "ui/views/tool_permissions.h"
#endif
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

static yyjson_doc *settings, *health;
static struct { char *text, *file; uint64_t ver; int64_t project; } pending[8];
static int npending;
static bool choose_target;
static int64_t target_project;

static yyjson_val *setting(const char *key) {
    return yyjson_obj_get(yyjson_doc_get_root(settings), key);
}

const char *ui_toolbox_value(const char *key) {
    const char *s = yyjson_get_str(setting(key));
    return s ? s : "";
}

enum { TASK_TRANSLATE, TASK_VOICE, TASK_SELECTION };
static const struct { int title; const char *agent, *model; } tasks[] = {
    {TR_toolbox_translation_model, "toolbox.translateAgent", "toolbox.translateModel"},
    {TR_toolbox_voice_rewrite, "toolbox.polishAgent", "toolbox.polishModel"},
    {TR_toolbox_selection_text, "toolbox.selectionAgent", "toolbox.selectionModel"}
};

int ui_toolbox_uses(const char *id, int uses[8]) {
    int count = 0;
    const char *text = ui_toolbox_value("toolbox.agent");
    if (!strcmp(id, *text ? text : ui_toolbox_value("translation.agent"))) uses[count++] = TR_toolbox_text_model;
    if (!strcmp(id, ui_toolbox_value("toolbox.voiceAgent"))) uses[count++] = TR_toolbox_voice;
    if (!strcmp(id, ui_toolbox_value("toolbox.trProfile"))) uses[count++] = TR_toolbox_tr_account;
    for (size_t i = 0; i < sizeof tasks / sizeof tasks[0]; i++)
        if (!strcmp(id, ui_toolbox_value(tasks[i].agent))) uses[count++] = tasks[i].title;
    return count;
}

void ui_toolbox_prefs(const char *json) {
    yyjson_doc_free(settings);
    settings = json ? yyjson_read(json, strlen(json), 0) : NULL;
#ifdef _WIN32
    ui_win_tool_keys(!strcmp(ui_toolbox_value("toolbox.windowsHotkeys"),"on"));
#endif
}

void ui_toolbox_set(const char *key, const char *v) {
    if (!v || !*v) { ui_pref_set_json(key, NULL); return; }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_doc_set_root(d, yyjson_mut_strcpy(d,v));
    char *json = yyjson_mut_write(d, 0, NULL);
    if (json) ui_pref_set_json(key, json);
    free(json); yyjson_mut_doc_free(d);
}

#ifdef RCODE_C99_TOOLS
/* 工作台自绘的编辑器和终端直接交接选区，不需要跨进程读取辅助功能。 */
void ui_toolbox_selected(const char *text) {
    if (!text || !*text || strlen(text)>(128u<<10) || !text[strspn(text," \n\t\r")] ||
        yyjson_is_false(setting("toolbox.enabled")) || yyjson_is_false(setting("toolbox.selection"))) return;
    ui_cmd(CMD_TOOLBOX,0,0,"selected",text,0,0);
}
#endif

void ui_toolbox_run(const char *action, ui_thread *t) {
#ifdef _WIN32
    ui_win_tool(action,NULL);
    return;
#endif
#ifdef RCODE_C99_TOOLS
    if (!strcmp(action,"importModel")) {
        char *path=yc_tools_pick(NULL);
        if (path) ui_cmd(CMD_TOOLBOX,0,0,action,path,0,0);
        free(path);
        return;
    }
    if (!strcmp(action,"openModels")) {
        char *dir=yc_data_dir(),*path=yc_printf("%s/toolbox/data/LocalModels",dir);
        yc_tools_reveal(path);
        free(dir); free(path);
        return;
    }
    if (!strcmp(action,"importNotes")) {
        char *path=yc_tools_pick("sqlite");
        if (path) ui_cmd(CMD_TOOLBOX,0,0,action,path,0,0);
        free(path);
        return;
    }
    if (!strcmp(action,"translationSettings") || !strcmp(action,"clipboardSettings")) { ui_settings_open(SET_PAGE_TOOLBOX); return; }
#endif
    ui_cmd(CMD_TOOLBOX, t ? t->project : 0, t ? t->id : 0, action, NULL, 0, 0);
}

static void acknowledge(uint64_t ver) {
    if (!ver) return;
    yc_msg *ack=yc_msg_new(CMD_TOOLBOX);
    ack->s1=yc_strdup("received");
    ack->ver=ver;
    yc_core_send(ack);
}

static void drop_pending(void) {
    if (!npending) return;
    acknowledge(pending[0].ver);
    free(pending[0].text); free(pending[0].file);
    memmove(pending,pending+1,(size_t)--npending*sizeof *pending);
    choose_target=npending!=0;
    if (npending) target_project=pending[0].project;
}

static bool insert_pending(ui_thread *t) {
    if (!npending || !t || !ui_toolbox_insert(t,pending[0].text,pending[0].file)) return false;
    if (t->id>0) ui_go_to_thread(t->id);
    else ui_show_draft(t->project);
    drop_pending();
    return true;
}

void ui_toolbox_dialog(cui_ctx *ui) {
#ifdef _WIN32
    ui_win_tools_frame(ui);
#endif
    if (!choose_target || !npending) return;
    ui_thread *t=ui_shown_thread();
    ui_project *project=model_project(target_project);
    if (!project) project=model_current_project();
    char preview[260];
    const char *text=pending[0].text;
    if ((!text || !*text) && pending[0].file) text=TR(toolbox_shot);
    yc_snprintf(preview,sizeof preview,"%s",text ? text : "");
    for (char *c=preview;*c;c++) if (*c=='\n' || *c=='\r') *c=' ';
    kit_dialog(ui,TR(toolbox_insert),&choose_target,.width=480,.description=preview) {
        if (t && t->id>0) {
            ui_project *owner=model_project(t->project);
            kit_text(ui,TR(toolbox_current),.tone=KIT_TONE_MUTED);
            kit_text(ui,owner && owner->name ? owner->name : "",.fill=true);
            kit_text(ui,t->title ? t->title : "",.fill=true);
            if (kit_button(ui,"to-thread",TR(toolbox_here),KIT_BUTTON_PRIMARY,true)) insert_pending(t);
        }
        if (project) {
            kit_text(ui,TR(toolbox_project_draft),.tone=KIT_TONE_MUTED);
            kit_select_field(ui,"project",project->name ? project->name : project->path) {
                for (int i=0;i<M.nprojects;i++) {
                    ui_project *p=&M.projects[i];
                    cui_push_id_int(ui,i);
                    if (kit_menu_item(ui,p->name ? p->name : p->path,.checked=p==project)) target_project=p->id;
                    cui_pop_id(ui);
                }
            }
            if (kit_button(ui,"to-draft",TR(toolbox_new_draft),KIT_BUTTON_NEUTRAL,true)) {
                if (!model_draft(project->id,false)) ui_new_thread(project->id,false);
                insert_pending(model_draft(project->id,false));
            }
        } else kit_text(ui,TR(toolbox_target),.fill=true);
        kit_dialog_footer(ui) {
            if (kit_button(ui,"discard",TR(toolbox_discard),KIT_BUTTON_GHOST,true)) drop_pending();
            if (kit_button(ui,"later",TR(toolbox_later),KIT_BUTTON_NEUTRAL,true)) choose_target=false;
        }
    }
}

void ui_toolbox_event(const yc_msg *m) {
    if (!m->s1) return;
#ifdef _WIN32
    if (!strcmp(m->s1,"win-result")) { ui_win_tool_result(m); return; }
#endif
    if (!strcmp(m->s1,"status")) {
        yyjson_doc_free(health);
        health = m->s2 ? yyjson_read(m->s2, strlen(m->s2), 0) : NULL;
        return;
    }
    if (!strcmp(m->s1,"prepared")) return;
    M.raise = true;
    if (!strcmp(m->s1,"settings")) {
        ui_settings_open(m->s2 && !strcmp(m->s2,"permissions") ? SET_PAGE_PERMISSIONS : SET_PAGE_TOOLBOX);
        return;
    }
    if (strcmp(m->s1,"draft")) return;
    for (int i=0;i<npending;i++) if (m->ver && m->ver==pending[i].ver) return;
    ui_thread *t = ui_shown_thread();
    if (t && m->project && t->project == m->project && t->id == m->thread && ui_toolbox_insert(t, m->s2, m->s3)) { acknowledge(m->ver); return; }
    if ((!m->s2 || !*m->s2) && !m->s3) return;
    if (npending == 8) {
        yc_replace(&M.toast_text, TR(core_toolbox_full)); M.toast_tone = 2;
        return;
    }
    pending[npending].ver=m->ver;
    pending[npending].project=m->project;
    pending[npending].text=yc_strdup(m->s2);
    pending[npending++].file=yc_strdup(m->s3);
    if (npending==1) target_project=m->project;
    ui_settings_close();
    choose_target=true;
}

void ui_toolbox_menu(cui_ctx *ui, ui_thread *target) {
#ifdef _WIN32
    if (ui_remote()) { kit_menu_label(ui,SIDE_LABEL("请在本机使用","Local window only")); return; }
    bool keys=!strcmp(ui_toolbox_value("toolbox.windowsHotkeys"),"on");
    for (int i=0;i<TOOL_MENU_COUNT;i++) {
        const char *op=tool_menu[i].action;
        const char *shortcut=!strcmp(op,"record")?"Win+Shift+R":!strcmp(op,"voice")?"Win+H":
            !strcmp(op,"clipboard")?"Win+V":keys && !strcmp(op,"shot")?"Ctrl+Alt+A":
            keys && !strcmp(op,"ocr")?"Ctrl+Alt+O":NULL;
        if (kit_menu_item(ui,yc_tr(tool_menu[i].label),.shortcut=shortcut)) ui_win_tool(op,NULL);
    }
    kit_menu_separator(ui);
    if (kit_menu_item(ui,TR(toolbox_setup))) ui_win_tool("keys",NULL);
    return;
#endif
    if (npending) {
        if (kit_menu_item(ui, TR(toolbox_insert))) choose_target=true;
        if (kit_menu_item(ui, TR(toolbox_discard))) drop_pending();
        kit_menu_separator(ui);
    }
    for (int i=0;i<TOOL_MENU_COUNT;i++)
        if (kit_menu_item(ui,yc_tr(tool_menu[i].label)))
            ui_toolbox_run(tool_menu[i].action,tool_menu[i].draft ? target : NULL);
    kit_menu_separator(ui);
    if (kit_menu_item(ui, TR(toolbox_setup))) ui_settings_open(SET_PAGE_TOOLBOX);
}

#ifndef RCODE_C99_TOOLS
static void action(cui_ctx *ui,int label,const char *name) {
    kit_setting_begin_ex(ui,name,yc_tr(label),&(kit_setting_opts){0});
    if (kit_link(ui,"go",TR(toolbox_open))) ui_toolbox_run(name,NULL);
    kit_setting_end(ui);
}
#endif

static void toggle(cui_ctx *ui, const char *name, int label, bool fallback) {
    yyjson_val *v = setting(name);
    bool on = yyjson_is_bool(v) ? yyjson_get_bool(v) : fallback;
    kit_setting_begin_ex(ui,name,yc_tr(label),&(kit_setting_opts){.description=label==TR_toolbox_background ? TR(toolbox_enable) : NULL});
    if (kit_switch(ui, "switch", on)) ui_pref_set_json(name, on ? "false" : "true");
    kit_setting_end(ui);
}

static void link_page(cui_ctx *ui, const char *id, int label, int page) {
    kit_setting_begin_ex(ui, id, yc_tr(label), &(kit_setting_opts){0});
    if (kit_link(ui, "go", TR(toolbox_open))) ui_settings_open(page);
    kit_setting_end(ui);
}

static void choice(cui_ctx *ui, const char *key, int title, const char *const *values, const char *const *labels, int n) {
    int active=0;
    for (int i=0;i<n;i++) if (!strcmp(values[i], ui_toolbox_value(key))) active=i;
    kit_setting_begin_ex(ui, key, yc_tr(title), &(kit_setting_opts){0});
    cui_box(ui, .width=CUI_PX(260)) {
        kit_select_field(ui,"pick",labels[active]) {
            for (int i=0;i<n;i++)
                if (kit_menu_item(ui,labels[i],.checked=i==active)) ui_toolbox_set(key,values[i]);
        }
    }
    kit_setting_end(ui);
}

static bool flag_enabled(const char *key) { return yyjson_is_true(setting(key)); }

static const char *value_or(const char *key,const char *fallback) {
    const char *s=ui_toolbox_value(key);
    return *s ? s : fallback;
}

static void set_flag(const char *key,bool enabled) {
    if (flag_enabled(key)!=enabled) ui_pref_set_json(key,enabled ? "true" : "false");
}

static void edit_text(cui_ctx *ui,const char *key,int title,char *buf,size_t cap,const char *fallback) {
    kit_setting_begin_ex(ui,key,yc_tr(title),&(kit_setting_opts){0});
    int edited=0;
    cui_box(ui,.width=CUI_PX(208)) { edited=kit_input(ui,"text",buf,cap,.framed=true,.placeholder=fallback ? fallback : TR(toolbox_exclude_hint)); }
    if (kit_link(ui,"save",TR(provider_save)) || (edited & CUI_SUBMITTED)) {
        ui_toolbox_set(key,buf);
        if (!*buf && fallback) yc_snprintf(buf,cap,"%s",fallback);
    }
    kit_setting_end(ui);
}

static const char *const speech_ids[]={"senseVoiceSmall","whisperLocal","whisperLocalLarge","qwen3ASR","funASR","apple"};
static const char *const speech_names[]={"SenseVoice Small","Whisper Medium","Whisper Large v3","Qwen3-ASR","FunASR","Apple Speech"};

/* 本机模型和远程账号共用同一个菜单。切换来源时不清空暂未使用的配置。 */
static void model_picker(cui_ctx *ui,int title,const char *ak,const char *mk) {
    bool speech=!strcmp(ak,"toolbox.voiceAgent"), base=!strcmp(ak,"toolbox.agent");
    bool ollama=base && flag_enabled("toolbox.ollama");
    const char *engine=value_or("toolbox.speech",speech_ids[0]);
    bool cloud=speech && !strcmp(engine,"cloud");
    const char *agent=ui_toolbox_value(ak),*model=ui_toolbox_value(mk);
    const ui_agent *a=*agent ? model_agent(agent) : NULL;
    const char *fallback=base ? TR(toolbox_default) : TR(toolbox_inherit);
    const char *local=value_or("toolbox.localText","qwen3.5:7b");
    char label[256];
    if (speech && !cloud) {
        yc_snprintf(label,sizeof label,"%s",TR(toolbox_invalid));
        for (size_t i=0;i<sizeof speech_ids/sizeof *speech_ids;i++)
            if (!strcmp(engine,speech_ids[i])) yc_snprintf(label,sizeof label,"%s",speech_names[i]);
    } else if (ollama) yc_snprintf(label,sizeof label,"Ollama · %s",local);
    else if (a && !a->disabled) yc_snprintf(label,sizeof label,"%s%s%s",a->name ? a->name : agent,*model ? " · " : "",model);
    else yc_snprintf(label,sizeof label,"%s",*agent || speech ? TR(toolbox_invalid) : fallback);
    kit_setting_begin_ex(ui,ak,yc_tr(title),&(kit_setting_opts){0});
    cui_box(ui,.width=CUI_PX(260)) {
        kit_select_field(ui,"model",label) {
            if (speech) {
                for (size_t i=0;i<sizeof speech_ids/sizeof *speech_ids;i++)
                    if (kit_menu_item(ui,speech_names[i],.checked=!strcmp(engine,speech_ids[i]))) ui_toolbox_set("toolbox.speech",speech_ids[i]);
            } else {
                if (kit_menu_item(ui,fallback,.checked=!*agent && !ollama)) {
                    if (base) set_flag("toolbox.ollama",false);
                    ui_toolbox_set(mk,NULL); ui_toolbox_set(ak,NULL);
                }
                if (base && kit_menu_item(ui,TR(toolbox_local_text),.checked=ollama)) set_flag("toolbox.ollama",true);
            }
            if (ui_toolbox_model_menu(ui,speech ? YC_MODEL_SPEECH : YC_MODEL_AGENT,ak,mk,speech ? cloud : !ollama)) {
                if (speech && !cloud) ui_toolbox_set("toolbox.speech","cloud");
                if (ollama) set_flag("toolbox.ollama",false);
            }
        }
    }
    kit_setting_end(ui);
    if (ollama) {
        static char name[160];
        if (!name[0]) yc_snprintf(name,sizeof name,"%s",local);
        edit_text(ui,"toolbox.localText",TR_toolbox_local_name,name,sizeof name,"qwen3.5:7b");
    }
}

static void task_model(cui_ctx *ui,int i) {
    if (!flag_enabled("toolbox.ollama")) model_picker(ui,tasks[i].title,tasks[i].agent,tasks[i].model);
}

static void translation_sources(cui_ctx *ui) {
    const char *mode=value_or("toolbox.translate","ai"),*profile=ui_toolbox_value("toolbox.trProfile");
    bool ai=!strcmp(mode,"ai") || !strcmp(mode,"both");
    bool system=!strcmp(mode,"system") || !strcmp(mode,"both");
    bool provider=!strcmp(mode,"provider") || flag_enabled("toolbox.compare");
    const ui_agent *a=*profile ? model_agent(profile) : NULL;
    bool valid=a && !a->disabled && yc_profile_type(a->wire)==YC_MODEL_TRANSLATION;
    const char *service=valid ? (a->name ? a->name : profile) : TR(toolbox_invalid);
    char label[256];
    yc_snprintf(label,sizeof label,"%s%s%s%s%s",ai ? TR(toolbox_text_model) : "",ai && system ? " + " : "",
        system ? TR(toolbox_system) : "",provider && (ai || system) ? " + " : "",provider ? service : "");
    kit_setting_begin_ex(ui,"toolbox.translate",TR(toolbox_translate_source),&(kit_setting_opts){0});
    cui_box(ui,.width=CUI_PX(260)) {
        kit_select_field(ui,"sources",label) {
            kit_menu_label(ui,TR(toolbox_compare_hint));
            bool changed=false;
            if (kit_menu_item(ui,TR(toolbox_text_model),.checked=ai,.disabled=ai&&!system&&!provider)) { ai=!ai; changed=true; }
            if (kit_menu_item(ui,TR(toolbox_system),.checked=system,.disabled=system&&!ai&&!provider)) { system=!system; changed=true; }
            kit_menu_label(ui,TR(toolbox_tr_account));
            for (int i=0;i<M.nagents;i++) {
                const ui_agent *x=&M.agents[i];
                if (x->disabled || yc_profile_type(x->wire)!=YC_MODEL_TRANSLATION) continue;
                bool checked=provider && x==a;
                cui_push_id_int(ui,i);
                if (kit_menu_item(ui,x->name ? x->name : x->id,.checked=checked,.disabled=checked&&!ai&&!system)) {
                    provider=!checked;
                    if (provider) ui_toolbox_set("toolbox.trProfile",x->id);
                    changed=true;
                }
                cui_pop_id(ui);
            }
            if (provider && !valid &&
                kit_menu_item(ui,TR(toolbox_invalid),.checked=true,.disabled=!ai&&!system)) { provider=false; changed=true; }
            if (changed) {
                const char *next=ai ? (system ? "both" : "ai") : system ? "system" : "provider";
                if (strcmp(mode,next)) ui_toolbox_set("toolbox.translate",next);
                set_flag("toolbox.compare",provider && (ai || system));
            }
            kit_menu_separator(ui);
            if (kit_menu_item(ui,TR(toolbox_accounts),.icon=CUI_ICON_KEY_ROUND)) ui_settings_open(SET_PAGE_ACCOUNTS);
        }
    }
    kit_setting_end(ui);
}

#ifdef RCODE_C99_TOOLS
/* 左侧选自动检测就是单向翻译，选择具体语言时与右侧语言互译。 */
static void direction(cui_ctx *ui) {
    int primary=yc_language_index(ui_toolbox_value("toolbox.target"));
    if (primary<0) primary=0;
    int second=yc_language_index(ui_toolbox_value("toolbox.second"));
    if (second<0 || second==primary) second=primary==1 ? 0 : 1;
    bool pair=!yyjson_is_false(setting("toolbox.autoDirection"));
    kit_setting_begin_ex(ui,"direction",TR(toolbox_direction),&(kit_setting_opts){0});
    cui_row(ui,.width=CUI_PX(260),.gap=6,.align=CUI_ALIGN_CENTER) {
        cui_box(ui,.width=CUI_FILL) {
            kit_select_field(ui,"from",pair ? tool_languages[second] : TR(desk_auto)) {
                if (kit_menu_item(ui,TR(desk_auto),.checked=!pair)) ui_pref_set_json("toolbox.autoDirection","false");
                for (int i=0;i<YC_LANGUAGES;i++)
                    if (kit_menu_item(ui,tool_languages[i],.checked=pair && second==i,.disabled=i==primary)) {
                        ui_toolbox_set("toolbox.second",yc_languages[i]);
                        if (!pair) ui_pref_set_json("toolbox.autoDirection","true");
                    }
            }
        }
        kit_text(ui,pair ? "↔" : "→",.tone=KIT_TONE_MUTED);
        cui_box(ui,.width=CUI_FILL) {
            kit_select_field(ui,"to",tool_languages[primary]) {
                for (int i=0;i<YC_LANGUAGES;i++)
                    if (kit_menu_item(ui,tool_languages[i],.checked=i==primary)) {
                        if (pair && second==i) ui_toolbox_set("toolbox.second",yc_languages[primary]);
                        ui_toolbox_set("toolbox.target",yc_languages[i]);
                    }
            }
        }
    }
    kit_setting_end(ui);
}

static const char *const styles[]={"clean","formal","casual","bullets"};
static void voice_style(cui_ctx *ui,const char **labels) {
    bool rewrite=flag_enabled("toolbox.rewrite");
    const char *style=value_or("toolbox.voiceStyle",styles[0]);
    int active=0;
    for (int i=0;i<4;i++) if (!strcmp(style,styles[i])) active=i;
    kit_setting_begin_ex(ui,"rewrite",TR(desk_voice_style),&(kit_setting_opts){0});
    cui_box(ui,.width=CUI_PX(260)) {
        kit_select_field(ui,"style",rewrite ? labels[active] : TR(toolbox_off)) {
            if (kit_menu_item(ui,TR(toolbox_off),.checked=!rewrite)) set_flag("toolbox.rewrite",false);
            for (int i=0;i<4;i++) if (kit_menu_item(ui,labels[i],.checked=rewrite && i==active)) {
                ui_toolbox_set("toolbox.voiceStyle",styles[i]);
                set_flag("toolbox.rewrite",true);
            }
        }
    }
    kit_setting_end(ui);
}

static void retention(cui_ctx *ui) {
    static const char *const keys[]={"toolbox.clipCount","toolbox.clipDays","toolbox.clipSpace"};
    static const char *const presets[][3]={{"500","30","1024"},{"100","7","500"},{"1000","90","2048"}};
    const char *labels[]={TR(toolbox_keep_standard),TR(toolbox_keep_short),TR(toolbox_keep_long),TR(toolbox_custom)};
    int active=3;
    for (int i=0;i<3;i++) {
        int j=0;
        while (j<3 && !strcmp(value_or(keys[j],presets[0][j]),presets[i][j])) j++;
        if (j==3) active=i;
    }
    kit_setting_begin_ex(ui,"retention",TR(toolbox_retention),&(kit_setting_opts){0});
    cui_box(ui,.width=CUI_PX(260)) {
        kit_select_field(ui,"preset",labels[active]) {
            for (int i=0;i<3;i++) if (kit_menu_item(ui,labels[i],.checked=i==active) && i!=active)
                for (int j=0;j<3;j++) ui_toolbox_set(keys[j],presets[i][j]);
        }
    }
    kit_setting_end(ui);
    choice(ui,keys[0],TR_desk_clip_count,(const char *[]){"500","100","1000","5000"},(const char *[]){"500","100","1000","5000"},4);
    choice(ui,keys[1],TR_desk_clip_days,(const char *[]){"30","1","7","90","365","0"},(const char *[]){"30","1","7","90","365",TR(desk_unlimited)},6);
    choice(ui,keys[2],TR_desk_clip_space,(const char *[]){"1024","500","2048","0"},(const char *[]){"1 GB","500 MB","2 GB",TR(desk_unlimited)},4);
    kit_section_note(ui,TR(desk_clip_limits));
}

static yyjson_doc *available_sources(bool app) {
    char *json=app ? yc_tools_apps() : yc_mic_devices();
    yyjson_doc *d=json ? yyjson_read(json,strlen(json),0) : NULL;
    free(json);
    return d;
}
static const char *source_title(yyjson_doc *doc,const char *id) {
    size_t i,n; yyjson_val *obj;
    yyjson_arr_foreach(yyjson_doc_get_root(doc),i,n,obj) {
        const char *key=yyjson_get_str(yyjson_obj_get(obj,"id"));
        if (key && !strcmp(key,id)) return yyjson_get_str(yyjson_obj_get(obj,"name"));
    }
    return id;
}
static void voice_options(cui_ctx *ui,const char **labels) {
    static yyjson_doc *devices,*apps;
    if (!devices) devices=available_sources(false);
    const char *mic=ui_toolbox_value("toolbox.micDevice");
    kit_setting_begin_ex(ui,"input-device",TR(desk_voice_device),&(kit_setting_opts){0});
    cui_box(ui,.width=CUI_PX(200)) {
        kit_select_field(ui,"devices",*mic ? source_title(devices,mic) : TR(desk_default_device)) {
            if (kit_menu_item(ui,TR(desk_default_device),.checked=!*mic)) ui_toolbox_set("toolbox.micDevice","");
            size_t i,n; yyjson_val *obj;
            yyjson_arr_foreach(yyjson_doc_get_root(devices),i,n,obj) {
                const char *key=yyjson_get_str(yyjson_obj_get(obj,"id"));
                if (kit_menu_item(ui,yyjson_get_str(yyjson_obj_get(obj,"name")),.checked=!strcmp(mic,key))) ui_toolbox_set("toolbox.micDevice",key);
            }
        }
    }
    if (kit_icon_button(ui,CUI_ICON_REFRESH_CW,TR(common_refresh))) {
        yyjson_doc_free(devices); devices=NULL;
        yyjson_doc_free(apps); apps=NULL;
    }
    kit_setting_end(ui);
    choice(ui,"toolbox.script",TR_desk_script,(const char *[]){"off","simplified","traditional"},
           (const char *[]){TR(desk_unchanged),"简体中文","繁體中文"},3);
    toggle(ui,"toolbox.editSelection",TR_desk_edit_selection,false);
    if (yyjson_get_bool(setting("toolbox.editSelection"))) kit_section_note(ui,TR(desk_selection_sharing));
    if (!yyjson_get_bool(setting("toolbox.rewrite"))) return;
    if (!apps) apps=available_sources(true);
    const char *raw=ui_toolbox_value("toolbox.voiceApps");
    yyjson_doc *doc=yyjson_read(raw,strlen(raw),0);
    yyjson_val *rules=yyjson_doc_get_root(doc),*key,*value;
    const char *change=NULL,*style=NULL;
    size_t i,n;
    kit_setting_begin_ex(ui,"styles",TR(desk_voice_apps),&(kit_setting_opts){0});
    kit_dropdown(ui,"apps",.label=TR(desk_add_app),.width=245) {
        yyjson_arr_foreach(yyjson_doc_get_root(apps),i,n,value) {
            const char *bundle=yyjson_get_str(yyjson_obj_get(value,"id"));
            if (yyjson_obj_get(rules,bundle)) continue;
            cui_push_id_int(ui,(int)i);
            if (kit_menu_item(ui,yyjson_get_str(yyjson_obj_get(value,"name")))) { change=bundle; style="clean"; }
            cui_pop_id(ui);
        }
    }
    kit_setting_end(ui);
    if (yyjson_is_obj(rules)) yyjson_obj_foreach(rules,i,n,key,value) {
        const char *id=yyjson_get_str(key);
        if (!yyjson_is_str(value)) continue;
        int active=0;
        for (int k=0;k<4;k++) if (yyjson_equals_str(value,styles[k])) active=k;
        cui_push_id_int(ui,(int)i);
        kit_setting_begin_ex(ui,"rule",cui_frame_strdup(ui,source_title(apps,id)),&(kit_setting_opts){0});
        cui_box(ui,.width=CUI_PX(160)) {
            kit_select_field(ui,"style",labels[active]) {
                for (int k=0;k<4;k++) if (kit_menu_item(ui,labels[k],.checked=k==active)) { change=id; style=styles[k]; }
            }
        }
        if (kit_icon_button(ui,CUI_ICON_X,TR(desk_delete))) { change=id; style=NULL; }
        kit_setting_end(ui);
        cui_pop_id(ui);
    }
    if (change) {
        yyjson_mut_doc *d=yyjson_is_obj(rules) ? yyjson_doc_mut_copy(doc,NULL) : yyjson_mut_doc_new(NULL);
        if (!yyjson_mut_doc_get_root(d)) yyjson_mut_doc_set_root(d,yyjson_mut_obj(d));
        yyjson_mut_val *root=yyjson_mut_doc_get_root(d);
        yyjson_mut_obj_remove_key(root,change);
        if (style) yyjson_mut_obj_add_str(d,root,change,style);
        char *json=yyjson_mut_write(d,0,NULL);
        if (json) ui_toolbox_set("toolbox.voiceApps",json);
        free(json); yyjson_mut_doc_free(d);
    }
    yyjson_doc_free(doc);
}

static void vocabulary(cui_ctx *ui) {
    static char vocab[2048];
    static bool loaded;
    if (!loaded) { yc_snprintf(vocab,sizeof vocab,"%s",ui_toolbox_value("toolbox.vocabulary")); loaded=true; }
    kit_setting_begin_ex(ui,"vocabulary",TR(tools_vocab_note),&(kit_setting_opts){.stacked=true});
    kit_textarea(ui,"vocab",vocab,sizeof vocab,.height=84,.framed=true);
    if (kit_link(ui,"save-vocab",TR(provider_save))) ui_toolbox_set("toolbox.vocabulary",vocab);
    kit_setting_end(ui);
}

static void selection_order(cui_ctx *ui) {
    kit_section_note(ui,TR(toolbox_order));
    char order[6];
    strcpy(order,tool_order(ui_toolbox_value("toolbox.selectionOrder")));
    for (int i=0;i<5;i++) {
        cui_push_id_int(ui,i);
        kit_setting_begin_ex(ui,"order",yc_tr(tool_selection_titles[order[i]-'0']),&(kit_setting_opts){0});
        int swap=-1;
        if (kit_icon_button_on(ui,CUI_ICON_CHEVRON_UP,TR(desk_move_up),i>0)) swap=i-1;
        if (kit_icon_button_on(ui,CUI_ICON_CHEVRON_DOWN,TR(desk_move_down),i<4)) swap=i+1;
        if (swap>=0) {
            char t=order[i]; order[i]=order[swap]; order[swap]=t;
            ui_toolbox_set("toolbox.selectionOrder",order);
        }
        kit_setting_end(ui);
        cui_pop_id(ui);
    }
}
#endif

static void local_model(cui_ctx *ui) {
    if (!strcmp(ui_toolbox_value("toolbox.speech"),"cloud") || !strcmp(ui_toolbox_value("toolbox.speech"),"apple")) return;
    yyjson_val *h=yyjson_doc_get_root(health);
    const char *download=yyjson_get_str(yyjson_obj_get(h,"download"));
    bool ready=yyjson_get_bool(yyjson_obj_get(h,"local"));
    const char *state=download && *download ? download : !h ? TR(toolbox_unknown) : ready ? TR(toolbox_ready) : TR(toolbox_not_ready);
    kit_setting_begin_ex(ui,"local",TR(toolbox_local),&(kit_setting_opts){.description=state});
    if (yyjson_get_bool(yyjson_obj_get(h,"busy"))) {
        if (kit_link(ui,"cancel",TR(toolbox_cancel_action))) ui_toolbox_run("cancelDownload",NULL);
    } else if (ready) {
        if (kit_link(ui,"delete",TR(toolbox_remove_model))) ui_toolbox_run("deleteModel",NULL);
    } else {
        if (kit_link(ui,"download",TR(toolbox_prepare))) ui_toolbox_run("download",NULL);
        if (kit_link(ui,"import",TR(toolbox_copy_model))) ui_toolbox_run("importModel",NULL);
    }
    if (kit_icon_button(ui,CUI_ICON_FOLDER,TR(toolbox_folder))) ui_toolbox_run("openModels",NULL);
    kit_setting_end(ui);
    if (strncmp(ui_toolbox_value("toolbox.speech"), "whisper", 7))
        kit_section_note(ui, TR(toolbox_runtime_note));
    else kit_section_note(ui,TR(desk_whisper_note));
}

/* 常用设置排在前面，语音和翻译的详细设置在同页下方。 */
enum { GENERAL, OCR, SPEECH, TRANSLATION, CLIPS, VOICE_OPTIONS, TRANSLATION_OPTIONS, GROUPS };

static void tool_group(cui_ctx *ui,int group) {
    static const int titles[]={TR_settings_page_general,TR_toolbox_capture_text,TR_toolbox_voice,TR_toolbox_selection_translate,
        TR_toolbox_clipboard,TR_toolbox_voice_options,TR_toolbox_translation_options};
    cui_push_id_int(ui,group);
    kit_section_begin(ui,yc_tr(titles[group]));
#ifdef RCODE_C99_TOOLS
    const char *styles_text[]={TR(desk_fix_text),TR(desk_voice_formal),TR(desk_voice_casual),TR(desk_voice_bullets)};
#endif
    switch (group) {
    case GENERAL: {
        static char excluded[1024];
        static bool initialized;
        if (!initialized) { yc_snprintf(excluded,sizeof excluded,"%s",ui_toolbox_value("toolbox.exclude")); initialized=true; }
        toggle(ui,"toolbox.enabled",TR_toolbox_background,true);
        edit_text(ui,"toolbox.exclude",TR_tools_exclude,excluded,sizeof excluded,NULL);
        model_picker(ui,TR_toolbox_default_text,"toolbox.agent","toolbox.model");
        break;
    }
    case OCR:
#ifdef RCODE_C99_TOOLS
        choice(ui,"toolbox.ocrLanguage",TR_desk_ocr_language,
            (const char *[]){"auto","zh-Hans","zh-Hant","en-US","ja-JP","ko-KR","fr-FR","de-DE","es-ES","it-IT","pt-BR"},
            (const char *[]){TR(desk_auto),"简体中文","繁體中文","English","日本語","한국어","Français","Deutsch","Español","Italiano","Português"},11);
#else
        action(ui,TR_toolbox_capture_settings,"captureSettings");
#endif
        toggle(ui,"toolbox.ocrCopy",TR_toolbox_ocr_copy,false);
        break;
    case SPEECH:
        model_picker(ui,TR_toolbox_speech,"toolbox.voiceAgent","toolbox.voiceModel");
#ifdef RCODE_C99_TOOLS
        voice_style(ui,styles_text);
        toggle(ui,"toolbox.keepSpeech",TR_tools_keep_speech,true);
#else
        toggle(ui,"toolbox.rewrite",TR_toolbox_rewrite,false);
#endif
        break;
    case VOICE_OPTIONS:
        local_model(ui);
#ifdef RCODE_C99_TOOLS
        voice_options(ui,styles_text);
        vocabulary(ui);
#else
        action(ui,TR_toolbox_voice_settings,"voiceSettings");
        action(ui,TR_toolbox_vocabulary,"vocabulary");
        action(ui,TR_toolbox_personas,"personas");
#endif
        task_model(ui,TASK_VOICE);
        break;
    case TRANSLATION:
#ifdef RCODE_C99_TOOLS
        ui_tool_selection_row(ui,!yyjson_is_false(setting("toolbox.selection")),!yyjson_is_false(setting("toolbox.enabled")));
        direction(ui);
#else
        toggle(ui,"toolbox.selection",TR_toolbox_selection,true);
        action(ui,TR_toolbox_translation_settings,"translationSettings");
#endif
        translation_sources(ui);
        break;
    case TRANSLATION_OPTIONS:
#ifdef RCODE_C99_TOOLS
        toggle(ui,"toolbox.autoCopy",TR_desk_auto_copy,false);
#endif
        task_model(ui,TASK_TRANSLATE);
        task_model(ui,TASK_SELECTION);
#ifdef RCODE_C99_TOOLS
        selection_order(ui);
#endif
        break;
    case CLIPS:
        toggle(ui,"toolbox.clipboard",TR_toolbox_clip_history,true);
        toggle(ui,"toolbox.plain",TR_toolbox_plain,false);
        toggle(ui,"toolbox.paste",TR_toolbox_paste,false);
#ifdef RCODE_C99_TOOLS
        retention(ui);
#else
        action(ui,TR_toolbox_options,"clipboardSettings");
#endif
        break;
    }
    kit_section_end(ui);
    cui_pop_id(ui);
}

static void features(cui_ctx *ui) {
    for (int i=0;i<GROUPS;i++) {
        if (i) cui_gap(ui,16);
        tool_group(ui,i);
    }
}

#ifdef RCODE_C99_TOOLS
static int active_key=-1,gesture;
static char conflict[240];
static const struct { const char *op; int label; } shortcuts[]={
    {"shot",TR_toolbox_shot},{"scroll",TR_toolbox_scroll},{"ocr",TR_toolbox_ocr},{"shotTranslate",TR_toolbox_shot_translate},
    {"record",TR_toolbox_record},{"pause",TR_toolbox_pause},{"stop",TR_toolbox_stop},
    {"input",TR_toolbox_input},{"voice",TR_toolbox_voice},
    {"notes",TR_toolbox_notes},{"newNote",TR_toolbox_new_note},
    {"clipboard",TR_toolbox_clipboard}
};
static const char *gestures[]={"tap","double","hold"};
static const char *modifiers[]={"leftCmd","rightCmd","leftOption","rightOption","leftCtrl","rightCtrl","leftShift","rightShift","fn"};
enum { NSHORT=sizeof shortcuts/sizeof *shortcuts };

void ui_toolbox_end_recording(void) {
    if (active_key<0) return;
    yc_tools_record_shortcut(NULL);
    ui_keys_recording(false);
    active_key=-1;
}

static const char *binding(yyjson_val *map,const char *action) {
    size_t i,n;
    yyjson_val *k,*v;
    if (yyjson_is_obj(map)) yyjson_obj_foreach(map,i,n,k,v) {
        const char *name=yyjson_get_str(v);
        if (name && !strcmp(name,action)) return yyjson_get_str(k);
    }
    return NULL;
}
static void set_binding(yyjson_val *map,int row,const char *key) {
    const char *action=shortcuts[row].op;
    char id[96];
    yc_snprintf(id,sizeof id,"%s:%s",gestures[gesture],key);
    conflict[0]=0;
    const char *used=yyjson_get_str(yyjson_obj_get(map,id));
    if (*key && used && strcmp(used,action)) {
        for (int i=0;i<NSHORT;i++) if (!strcmp(shortcuts[i].op,used)) {
            TRF(conflict,sizeof conflict,settings_key_conflict,TS("other",yc_tr(shortcuts[i].label)));
            return;
        }
    }
    if (*key) {
        for (int i=1;i<UI_K_COUNT;i++) {
            char name[80];
            ui_key_text(ui_key_combo(i),name,sizeof name);
            if (!strcmp(key,name) && ui_key_name(i)) {
                TRF(conflict,sizeof conflict,settings_key_conflict,TS("other",ui_key_name(i)));
                return;
            }
        }
        const char *reserved[]={"cmd+q","cmd+space","cmd+tab","cmd+shift+3","cmd+shift+4","cmd+shift+5",NULL};
        for (int i=0;reserved[i];i++) if (!strcmp(reserved[i],key)) {
            TRF(conflict,sizeof conflict,settings_key_conflict,TS("other","macOS"));
            return;
        }
    }
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,o);
    for (int i=0;i<NSHORT;i++) {
        const char *value=i==row ? (*key ? id : NULL) : binding(map,shortcuts[i].op);
        if (value) yyjson_mut_obj_add_strcpy(d,o,value,shortcuts[i].op);
    }
    char *json=yyjson_mut_write(d,0,NULL);
    if (json) ui_toolbox_set("toolbox.bindings",json);
    free(json); yyjson_mut_doc_free(d);
    ui_toolbox_end_recording();
}

static int binding_gesture(const char *value) {
    return value && !strncmp(value,"hold:",5) ? 2 : value && !strncmp(value,"double:",7) ? 1 : 0;
}

static void show_key(cui_ctx *ui, const char *word, const char *const *sides) {
    for (size_t j=0;j<sizeof modifiers/sizeof *modifiers;j++) {
        if (!strcmp(word,modifiers[j])) { kit_keycap(ui,sides[j]); return; }
    }
    cui_key_combo key;
    char label[64];
    if (ui_key_parse(word,&key)) {
        ui_key_display(key,label,sizeof label);
        word=label;
    } else if (key.mods) {
        /* 纯修饰键组合或 CUI 键表以外的键也沿用 macOS 符号顺序。 */
        ui_key_display(key,label,sizeof label);
        const char *tail=strrchr(word,'+');
        if (tail && strcmp(tail,"+cmd") && strcmp(tail,"+ctrl") && strcmp(tail,"+alt") && strcmp(tail,"+shift")) {
            size_t n=strlen(label);
            yc_snprintf(label+n,sizeof label-n,"%s",strstr(word,"fn+") ? strstr(word,"fn+") : tail+1);
        }
        word=label;
    }
    kit_keycap(ui,word);
}

static void global_keys(cui_ctx *ui) {
    const char *json=ui_toolbox_value("toolbox.bindings");
    if (!*json) json=YC_TOOL_DEFAULT_KEYS;
    yyjson_doc *doc=*json ? yyjson_read(json,strlen(json),0) : NULL;
    yyjson_val *map=yyjson_doc_get_root(doc);
    const char *labels[]={TR(tools_tap),TR(tools_double),TR(tools_hold)};
    const char *sides[]={TR(tools_lcmd),TR(tools_rcmd),TR(tools_lopt),TR(tools_ropt),
        TR(tools_lctrl),TR(tools_rctrl),TR(tools_lshift),TR(tools_rshift),"Fn"};
    char preview[80]="";
    if (active_key>=0) {
        int state=yc_tools_read_shortcut(preview,sizeof preview);
        if (state==YC_KEY_CANCEL) ui_toolbox_end_recording();
        else if (state==YC_KEY_CLEAR) set_binding(map,active_key,"");
        else if (state==YC_KEY_DONE) set_binding(map,active_key,preview);
        else if (state==YC_KEY_INVALID) yc_snprintf(conflict,sizeof conflict,"%s",TR(tools_mod_required));
        else if (*preview) conflict[0]=0;
    }
    for (int i=0;i<NSHORT;i++) {
        const char *value=binding(map,shortcuts[i].op);
        cui_push_id_int(ui,i);
        kit_setting_begin_ex(ui,"key",yc_tr(shortcuts[i].label),&(kit_setting_opts){.reset=value!=NULL && active_key!=i});
        if (active_key==i) {
            if (*preview) show_key(ui,preview,sides);
            else kit_text(ui,TR(settings_key_press),.small=true,.tone=KIT_TONE_ACCENT,.nowrap=true);
            cui_box(ui,.width=CUI_PX(88)) {
                kit_select_field(ui,"mode",labels[gesture]) {
                    for (int j=0;j<3;j++) if (kit_menu_item(ui,labels[j],.checked=j==gesture)) {
                        gesture=j;
                        conflict[0]=0;
                    }
                }
            }
            cui_box(ui,.width=CUI_PX(112)) {
                kit_select_field(ui,"modifier",TR(tools_side)) {
                    for (int j=0;j<9;j++) if (kit_menu_item(ui,sides[j])) set_binding(map,i,modifiers[j]);
                }
            }
        } else if (value) {
            const char *sep=strchr(value,':');
            kit_text(ui,labels[binding_gesture(value)],.small=true,.tone=KIT_TONE_MUTED);
            show_key(ui,sep ? sep+1 : value,sides);
        } else kit_text(ui,TR(settings_key_none),.small=true,.tone=KIT_TONE_DIM);
        if (kit_link(ui,"change",active_key==i ? TR(common_cancel) : TR(toolbox_bind))) {
            if (active_key==i) ui_toolbox_end_recording();
            else {
                active_key=i;
                gesture=binding_gesture(value);
                conflict[0]=0;
                ui_keys_recording(true);
                yc_tools_record_shortcut(cui_app_native_window(NULL));
            }
        }
        if (kit_setting_end(ui)) set_binding(map,i,"");
        if (active_key==i && *conflict) cui_row(ui,.width=CUI_FILL,.pad_x=14,.pad_bottom=8) {
            kit_text(ui,conflict,.tone=KIT_TONE_WARNING,.small=true,.fill=true);
        }
        cui_pop_id(ui);
    }
    yyjson_doc_free(doc);
}
#endif

void ui_toolbox_page(cui_ctx *ui, int page) {
    if (page==SET_PAGE_TOOLBOX) features(ui);
    if (page==SET_PAGE_TOOL_KEYS) {
        kit_section(ui,TR(toolbox_global)) {
            kit_section_note(ui,TR(toolbox_key_help));
#ifdef RCODE_C99_TOOLS
            global_keys(ui);
#else
            yyjson_val *keys=yyjson_obj_get(yyjson_doc_get_root(health),"keys");
            size_t i,n; yyjson_val *v;
            yyjson_arr_foreach(keys,i,n,v) {
                const char *label=yyjson_get_str(yyjson_obj_get(v,"label"));
                const char *binding=yyjson_get_str(yyjson_obj_get(v,"value"));
                if (!label || !binding) continue;
                cui_push_id_int(ui,(int)i);
                kit_setting_begin_ex(ui,"binding",label,&(kit_setting_opts){0});
                kit_text(ui,binding,.tone=KIT_TONE_MUTED);
                kit_setting_end(ui);
                cui_pop_id(ui);
            }
            action(ui,TR_toolbox_bind,"keys");
#endif
        }
    }
}

/* 搜索和设置页使用相同的分区和控件。 */
bool ui_toolbox_search(cui_ctx *ui, const char *q, bool (*match)(const char *, const char *)) {
    static const int terms[GROUPS][14]={
        {TR_toolbox_background,TR_tools_exclude,TR_toolbox_default_text,TR_toolbox_local_text,TR_toolbox_enable,TR_toolbox_exclude_hint},
        {TR_toolbox_capture_text,TR_toolbox_ocr,TR_toolbox_ocr_desc,TR_desk_ocr_language,TR_toolbox_ocr_copy},
        {TR_toolbox_voice,TR_toolbox_speech,TR_desk_voice_style,TR_tools_keep_speech,TR_toolbox_speech_model},
        {TR_toolbox_selection_translate,TR_tool_auto_select,TR_toolbox_direction,TR_toolbox_translate_source,TR_toolbox_tr_account,TR_toolbox_system},
        {TR_toolbox_clipboard,TR_toolbox_clip_history,TR_toolbox_plain,TR_toolbox_paste,TR_toolbox_retention,
         TR_desk_clip_count,TR_desk_clip_days,TR_desk_clip_space},
        {TR_toolbox_voice_options,TR_desk_voice_device,TR_desk_script,TR_desk_edit_selection,TR_desk_voice_apps,
         TR_tools_vocab_note,TR_toolbox_voice_rewrite,TR_toolbox_local},
        {TR_toolbox_translation_options,TR_desk_auto_copy,TR_toolbox_translation_model,TR_toolbox_selection_text,TR_toolbox_order,TR_toolbox_translate_desc}
    };
    bool found=false;
    for (int i=0;i<GROUPS;i++) {
        bool hit=false;
        for (int k=0;terms[i][k];k++) if (match(yc_tr(terms[i][k]),q)) { hit=true; break; }
        if (i==SPEECH) for (size_t k=0;k<sizeof speech_names/sizeof *speech_names;k++)
            if (match(speech_names[k],q)) hit=true;
        if (!hit) continue;
        tool_group(ui,i);
        cui_gap(ui,16);
        found=true;
    }
#ifdef RCODE_C99_TOOLS
    if (ui_tool_permission_match(q,match)) {
        kit_section(ui,TR(settings_environment)) { link_page(ui,"permissions",TR_settings_page_permissions,SET_PAGE_PERMISSIONS); }
        cui_gap(ui,16);
        found=true;
    }
#endif
    return found;
}
