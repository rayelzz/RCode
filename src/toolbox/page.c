/* 设置页（panel://settings）和快捷键页（panel://keys）：内容是一份 JSON，由 RCode 用自己的控件画（docs/plugins.md）。
 * 控件用过以后 RCode 调用它的 "do"，参数是 "with"、"value" 和 "fields"。在事件循环上，设备和权限向主线程要。 */
#include "toolbox/toolbox.h"
#include "toolbox/languages.h"
#include "os/tool_permissions.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOOK_EVERY 2000          /* 毫秒。打开设置页以后这样复查权限 */
#define LOOK_FOR 600.0           /* 秒。页面还开不开着看不出来，过了这么久就停，再读一次页面又开始 */
#define LISTS_FOR 20.0           /* 麦克风和应用列表多久算旧 */
#define APPS_MAX 64              /* 单独设置语音风格的应用 */

const tb_action TB_ACTIONS[]={
    {"shot",TR_toolbox_shot,true,"tap:cmd+alt+a"},
    {"scroll",TR_toolbox_scroll,false,""},
    {"ocr",TR_toolbox_ocr,true,""},
    {"shotTranslate",TR_toolbox_shot_translate,true,""},
    {"record",TR_toolbox_record,false,""},
    {"pause",TR_toolbox_pause,false,""},
    {"stop",TR_toolbox_stop,false,""},
    {"voice",TR_toolbox_voice,true,"hold:fn"},
    {"translate",TR_toolbox_translate,false,NULL},
    {"input",TR_toolbox_input,false,""},
    {"clipboard",TR_toolbox_clipboard,false,"tap:cmd+alt+o"},
    {"notes",TR_toolbox_notes,false,""},
    {"newNote",TR_toolbox_new_note,false,""},
    {"history",TR_toolbox_history,false,NULL},
    {"saveNote",TR_toolbox_save_note,false,NULL},
    {NULL,0,false,NULL}
};

static struct { char *status,*mics,*apps; int perms,pending; bool looked; double lists_at,seen_at; } L;
static uv_timer_t timer;
static bool timer_made;

static const char *value(const char *key) {      /* 下一次调用之前有效 */
    static char out[8][8192];
    static int at;
    char *s=out[at=(at+1)%8];
    yc_setting_str(key,s,sizeof out[0]);
    return s;
}
static const char *value_or(const char *key,const char *fallback) {
    const char *s=value(key);
    return *s ? s : fallback;
}

/* ---- 快捷键 ---- */

char *tb_bindings(void) {
    const char *own=value("toolbox.bindings");
    if (*own) return yc_strdup(own);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,o);
    for (const tb_action *a=TB_ACTIONS;a->id;a++) if (a->key && *a->key) yyjson_mut_obj_add_str(d,o,a->key,a->id);
    char *json=yyjson_mut_write(d,0,NULL);
    yyjson_mut_doc_free(d);
    return json ? json : yc_strdup("{}");
}
const char *tb_binding(const char *action) {
    static char out[128];
    char *json=tb_bindings();
    yyjson_doc *d=yyjson_read(json,strlen(json),0);
    yyjson_val *k,*v;
    size_t i,n;
    *out=0;
    if (yyjson_is_obj(yyjson_doc_get_root(d))) yyjson_obj_foreach(yyjson_doc_get_root(d),i,n,k,v)
        if (!*out && yyjson_equals_str(v,action)) yc_snprintf(out,sizeof out,"%s",yyjson_get_str(k));
    yyjson_doc_free(d); free(json);
    return *out ? out : NULL;
}

/* 菜单里显示的样子："tap:cmd+alt+a" 是 "⌥⌘A"，"hold:fn" 是 "长按 Fn"。 */
void tb_key_text(const char *binding,char *out,size_t cap) {
    static const struct { const char *name,*text; } signs[]={{"ctrl","⌃"},{"alt","⌥"},{"shift","⇧"},{"cmd","⌘"}},
        words[]={{"space","Space"},{"enter","↩"},{"tab","⇥"},{"escape","⎋"},{"backspace","⌫"},{"delete","⌦"},{"up","↑"},{"down","↓"},{"left","←"},{"right","→"},{"fn","Fn"}};
    const int sides[]={TR_tools_lcmd,TR_tools_rcmd,TR_tools_lopt,TR_tools_ropt,TR_tools_lctrl,TR_tools_rctrl,TR_tools_lshift,TR_tools_rshift};
    const char *names[]={"leftCmd","rightCmd","leftOption","rightOption","leftCtrl","rightCtrl","leftShift","rightShift"};
    const char *sep=strchr(binding,':'),*keys=sep ? sep+1 : binding,*last=strrchr(keys,'+');
    const char *how=!strncmp(binding,"hold:",5) ? TR(tools_hold) : !strncmp(binding,"double:",7) ? TR(tools_double) : NULL;
    char tail[64],all[128]="";
    yc_snprintf(tail,sizeof tail,"%s",last ? last+1 : keys);
    for (int i=0;i<4;i++) {
        const char *at=strstr(keys,signs[i].name);
        size_t n=strlen(signs[i].name);
        if (!at || (at>keys && at[-1]!='+') || (at[n] && at[n]!='+')) continue;
        if (!strcmp(tail,signs[i].name)) *tail=0;
        yc_snprintf(all+strlen(all),sizeof all-strlen(all),"%s",signs[i].text);
    }
    for (size_t i=0;i<sizeof words/sizeof *words;i++) if (!strcmp(tail,words[i].name)) yc_snprintf(tail,sizeof tail,"%s",words[i].text);
    for (int i=0;i<8;i++) if (!strcmp(tail,names[i])) yc_snprintf(tail,sizeof tail,"%s",yc_tr(sides[i]));
    if (!tail[1] && tail[0]>='a' && tail[0]<='z') tail[0]-=32;
    else if (tail[0]=='f' && tail[1]>='1' && tail[1]<='9') tail[0]='F';
    yc_snprintf(out,cap,"%s%s%s%s",how ? how : "",how ? " " : "",all,tail);
}

/* 换一个动作的快捷键，空的是清除。已被别的动作用着就不改。 */
static char *bind_key(const char *action,const char *key) {
    char *json=tb_bindings();
    yyjson_doc *old=yyjson_read(json,strlen(json),0);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,o);
    const char *used=yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(old),key));
    char *why=NULL;
    for (const tb_action *a=TB_ACTIONS;a->id;a++) {
        const char *now=!strcmp(a->id,action) ? key : tb_binding(a->id);
        if (!a->key) continue;
        if (*key && used && strcmp(used,action) && !strcmp(used,a->id)) why=yc_strdup(TRS(settings_key_conflict,TS("other",yc_tr(a->title))));
        if (now && *now) yyjson_mut_obj_add(o,yyjson_mut_strcpy(d,now),yyjson_mut_str(d,a->id));
    }
    char *next=yyjson_mut_write(d,0,NULL);
    if (!why && next) tb_set_str("toolbox.bindings",next);
    free(next); free(json);
    yyjson_mut_doc_free(d); yyjson_doc_free(old);
    return why;
}

/* ---- 写页面 ---- */

typedef struct { yyjson_mut_doc *d; yyjson_mut_val *at; } page;      /* at：下一个节点放进的列表 */

static yyjson_mut_val *node(page *p,const char *type) {
    yyjson_mut_val *o=yyjson_mut_arr_add_obj(p->d,p->at);
    yyjson_mut_obj_add_str(p->d,o,"type",type);
    return o;
}
static void put(page *p,yyjson_mut_val *o,const char *key,const char *text) { if (text) yyjson_mut_obj_add_strcpy(p->d,o,key,text); }
static page inside(page *p,yyjson_mut_val *o) { return (page){p->d,yyjson_mut_obj_add_arr(p->d,o,"children")}; }
static page section(page *p,const char *title) {
    yyjson_mut_val *o=node(p,"section");
    put(p,o,"title",title);
    return inside(p,o);
}
static page row(page *p,const char *title,const char *detail) {
    yyjson_mut_val *o=node(p,"row");
    put(p,o,"title",title);
    put(p,o,"description",detail);
    return inside(p,o);
}
static void note(page *p,const char *text) { put(p,node(p,"note"),"text",text); }
/* o 用过以后做什么，和它的一个参数 */
static void acts(page *p,yyjson_mut_val *o,const char *op,const char *name,const char *v) {
    yyjson_mut_obj_add_str(p->d,o,"do",op);
    if (name) put(p,yyjson_mut_obj_add_obj(p->d,o,"with"),name,v);
}
static yyjson_mut_val *option(page *p,yyjson_mut_val *list,const char *v,const char *title) {
    yyjson_mut_val *o=yyjson_mut_arr_add_obj(p->d,list);
    put(p,o,"value",v);
    put(p,o,"title",title);
    return o;
}
static void ticked(page *p,yyjson_mut_val *o,bool on) { if (on) yyjson_mut_obj_add_bool(p->d,o,"checked",true); }
static void off(page *p,yyjson_mut_val *o,bool disabled) { if (disabled) yyjson_mut_obj_add_bool(p->d,o,"disabled",true); }

static void button(page *p,const char *title,const char *icon,const char *style,const char *op,const char *name,const char *v) {
    yyjson_mut_val *o=node(p,"button");
    put(p,o,"title",title); put(p,o,"icon",icon); put(p,o,"style",style);
    acts(p,o,op,name,v);
}
static void toggle(page *p,const char *key,const char *title,const char *detail,bool fallback) {
    page r=row(p,title,detail);
    yyjson_mut_val *o=node(&r,"switch");
    yyjson_mut_obj_add_bool(p->d,o,"value",yc_setting_bool(key,fallback));
    acts(p,o,"set","key",key);
}
/* 第一项是默认值 */
static void choice(page *p,const char *key,const char *title,const char *const *values,const char *const *labels,int n) {
    page r=row(p,title,NULL);
    yyjson_mut_val *o=node(&r,"select"),*list;
    const char *now=value(key),*shown=values[0];
    for (int i=0;i<n;i++) if (!strcmp(values[i],now)) shown=values[i];
    put(p,o,"value",shown);
    list=yyjson_mut_obj_add_arr(p->d,o,"options");
    for (int i=0;i<n;i++) option(p,list,values[i],labels[i]);
    acts(p,o,"set","key",key);
}
static void entry(page *p,const char *key,const char *title,const char *hint,const char *fallback,int lines) {
    page r=lines>1 ? *p : row(p,title,NULL);
    yyjson_mut_val *o;
    if (lines>1) note(p,title);
    o=node(&r,"input");
    put(p,o,"id",strchr(key,'.')+1);
    put(p,o,"value",value_or(key,fallback ? fallback : ""));
    put(p,o,"placeholder",hint);
    if (lines>1) yyjson_mut_obj_add_int(p->d,o,"lines",lines);
    acts(p,o,"set","key",key);
}

/* ---- 模型 ---- */

static const char *const engines[]={"senseVoiceSmall","whisperLocal","whisperLocalLarge","qwen3ASR","funASR","apple"};
static const char *const engine_names[]={"SenseVoice Small","Whisper Medium","Whisper Large v3","Qwen3-ASR","FunASR","Apple Speech"};
enum { ENGINES=sizeof engines/sizeof *engines };

/* task：空的是默认文本模型，"voice" 是语音识别，其余沿用默认文本模型时不单独保存 */
static void model(page *p,const char *task,const char *title) {
    bool base=!*task,speech=!strcmp(task,"voice"),ollama=base && yc_setting_bool("toolbox.ollama",false);
    const char *engine=value_or("toolbox.speech",engines[0]);
    char ak[64],mk[64];
    yc_snprintf(ak,sizeof ak,base ? "toolbox.agent" : "toolbox.%sAgent",task);
    yc_snprintf(mk,sizeof mk,base ? "toolbox.model" : "toolbox.%sModel",task);
    const char *who=speech && strcmp(engine,"cloud") ? "" : ollama ? "" : value(ak);
    page r=row(p,title,NULL);
    yyjson_mut_val *o=node(&r,"model"),*list=yyjson_mut_obj_add_arr(p->d,o,"options");
    put(p,o,"of",speech ? "speech" : "text");
    if (*who) { put(p,o,"provider",who); put(p,o,"model",value(mk)); }
    if (speech) for (int i=0;i<ENGINES;i++) ticked(p,option(p,list,engines[i],engine_names[i]),!*who && !strcmp(engine,engines[i]));
    else {
        ticked(p,option(p,list,"",base ? TR(toolbox_default) : TR(toolbox_inherit)),!*who && !ollama);
        if (base) ticked(p,option(p,list,"ollama",TR(toolbox_local_text)),ollama);
    }
    acts(p,o,"model","task",task);
    if (ollama) entry(p,"toolbox.localText",TR(toolbox_local_name),NULL,"qwen3.5:7b",1);
}

static void pick_model(const char *task,yyjson_val *v) {
    bool base=!*task,speech=!strcmp(task,"voice");
    const char *who=yc_jstr(v,"provider"),*name=yc_jstr(v,"model"),*word=yyjson_get_str(v);
    char ak[64],mk[64];
    if (!base && !speech && strcmp(task,"translate") && strcmp(task,"polish") && strcmp(task,"selection")) return;
    yc_snprintf(ak,sizeof ak,base ? "toolbox.agent" : "toolbox.%sAgent",task);
    yc_snprintf(mk,sizeof mk,base ? "toolbox.model" : "toolbox.%sModel",task);
    if (who) {
        tb_set_str(mk,name); tb_set_str(ak,who);
        if (speech) tb_set_str("toolbox.speech","cloud");
        if (base) tb_set("toolbox.ollama",NULL);
    } else if (speech && word) { for (int i=0;i<ENGINES;i++) if (!strcmp(engines[i],word)) tb_set_str("toolbox.speech",word); }
    else if (base && word && !strcmp(word,"ollama")) tb_set("toolbox.ollama","true");
    else if (word && !*word) {
        tb_set(mk,NULL); tb_set(ak,NULL);
        if (base) tb_set("toolbox.ollama",NULL);
    }
}

/* ---- 翻译 ---- */

typedef struct { bool ai,system,service; const char *who; } sources;
static sources sources_now(void) {
    const char *mode=value_or("toolbox.translate","ai");
    sources s={.ai=!strcmp(mode,"ai") || !strcmp(mode,"both"),.system=!strcmp(mode,"system") || !strcmp(mode,"both"),.who=value("toolbox.trProfile")};
    s.service=!strcmp(mode,"provider") || yc_setting_bool("toolbox.compare",false);
    return s;
}
static bool translates(const tb_provider *a) { return a && !strcmp(a->type,"translation"); }
static void translation_sources(page *p) {
    sources s=sources_now();
    page r=row(p,TR(toolbox_translate_source),TR(toolbox_compare_hint));
    yyjson_mut_val *o=node(&r,"select"),*list=yyjson_mut_obj_add_arr(p->d,o,"options"),*x;
    const tb_provider *a;
    yyjson_mut_obj_add_bool(p->d,o,"multiple",true);
    x=option(p,list,"ai",TR(toolbox_text_model)); ticked(p,x,s.ai); off(p,x,s.ai && !s.system && !s.service);
    x=option(p,list,"system",TR(toolbox_system)); ticked(p,x,s.system); off(p,x,s.system && !s.ai && !s.service);
    bool titled=false,known=false;
    for (int i=0;(a=tb_provider_nth(i));i++) {
        if (!translates(a)) continue;
        if (!titled) put(p,yyjson_mut_arr_add_obj(p->d,list),"label",TR(toolbox_tr_account));
        titled=true;
        char id[256];
        bool on=s.service && !strcmp(s.who,a->id);
        known|=on;
        yc_snprintf(id,sizeof id,"at:%s",a->id);
        x=option(p,list,id,a->name); ticked(p,x,on); off(p,x,on && !s.ai && !s.system);
    }
    if (s.service && !known) { x=option(p,list,"at:",TR(toolbox_invalid)); ticked(p,x,true); off(p,x,!s.ai && !s.system); }
    acts(p,o,"sources",NULL,NULL);
}
static void pick_source(const char *v) {
    sources s=sources_now();
    if (!strcmp(v,"ai")) s.ai=!s.ai;
    else if (!strcmp(v,"system")) s.system=!s.system;
    else if (!strncmp(v,"at:",3)) {
        bool same=s.service && (!v[3] || !strcmp(s.who,v+3));
        if (!same && !translates(tb_provider_find(v+3))) return;
        s.service=!same;
        if (s.service) tb_set_str("toolbox.trProfile",v+3);
    }
    if (!s.ai && !s.system && !s.service) return;
    tb_set_str("toolbox.translate",s.ai ? (s.system ? "both" : "ai") : s.system ? "system" : "provider");
    tb_set("toolbox.compare",s.service && (s.ai || s.system) ? "true" : NULL);
}

/* 左侧选自动检测就是单向翻译，选择具体语言时与右侧语言互译。 */
static void pair_now(int *to,int *from,bool *both) {
    *to=yc_language_index(value("toolbox.target"));
    if (*to<0) *to=0;
    *from=yc_language_index(value("toolbox.second"));
    if (*from<0 || *from==*to) *from=*to==1 ? 0 : 1;
    *both=yc_setting_bool("toolbox.autoDirection",true);
}
static void direction(page *p) {
    int to,from;
    bool both;
    pair_now(&to,&from,&both);
    page r=row(p,TR(toolbox_direction),NULL);
    yyjson_mut_val *o=node(&r,"select"),*list=yyjson_mut_obj_add_arr(p->d,o,"options");
    put(p,o,"value",both ? yc_languages[from] : "auto");
    option(p,list,"auto",TR(desk_auto));
    for (int i=0;i<YC_LANGUAGES;i++) off(p,option(p,list,yc_languages[i],tool_languages[i]),i==to);
    acts(p,o,"from",NULL,NULL);
    o=node(&r,"text");
    put(p,o,"text",both ? "↔" : "→"); put(p,o,"tone","muted");
    o=node(&r,"select");
    put(p,o,"value",yc_languages[to]);
    list=yyjson_mut_obj_add_arr(p->d,o,"options");
    for (int i=0;i<YC_LANGUAGES;i++) option(p,list,yc_languages[i],tool_languages[i]);
    acts(p,o,"to",NULL,NULL);
}
static void pick_language(const char *v,bool left) {
    int to,from,i=yc_language_index(v);
    bool both;
    pair_now(&to,&from,&both);
    if (left && !strcmp(v,"auto")) tb_set("toolbox.autoDirection","false");
    else if (i<0 || (left && i==to)) return;
    else if (left) { tb_set_str("toolbox.second",yc_languages[i]); tb_set("toolbox.autoDirection",NULL); }
    else {
        if (both && from==i) tb_set_str("toolbox.second",yc_languages[to]);
        tb_set_str("toolbox.target",yc_languages[i]);
    }
}

static void selection(page *p) {
    bool on=yc_setting_bool("toolbox.selection",true),background=yc_setting_bool("toolbox.enabled",true);
    bool missing=on && background && L.looked && (L.perms>>(2*YC_PERM_AX)&3)!=YC_PERM_GRANTED;
    page r=row(p,TR(tool_auto_select),!background ? TR(tool_auto_paused) : missing ? TR(tool_auto_permission) : TR(tool_auto_description));
    if (missing) button(&r,TR(tool_perm_request),NULL,"primary","permission","id","ax");
    yyjson_mut_val *o=node(&r,"switch");
    yyjson_mut_obj_add_bool(p->d,o,"value",on);
    acts(p,o,"set","key","toolbox.selection");
}
static void selection_order(page *p) {
    const char *order=tool_order(value("toolbox.selectionOrder"));
    note(p,TR(toolbox_order));
    for (int i=0;i<5;i++) {
        char id[2]={order[i],0};
        page r=row(p,yc_tr(tool_selection_titles[order[i]-'0']),NULL);
        if (i) button(&r,NULL,"chevron-up",NULL,"up","tool",id);
        if (i<4) button(&r,NULL,"chevron-down",NULL,"down","tool",id);
    }
}
static void move(const char *id,int by) {
    char order[6];
    strcpy(order,tool_order(value("toolbox.selectionOrder")));
    char *at=id && id[0] && !id[1] ? strchr(order,id[0]) : NULL;
    long i=at ? at-order : -1;
    if (i<0 || i+by<0 || i+by>4) return;
    order[i]=order[i+by]; order[i+by]=id[0];
    tb_set_str("toolbox.selectionOrder",order);
}

/* ---- 语音 ---- */

static const char *const styles[]={"clean","formal","casual","bullets"};
static const char *style_name(int i) {
    const int names[]={TR_desk_fix_text,TR_desk_voice_formal,TR_desk_voice_casual,TR_desk_voice_bullets};
    return yc_tr(names[i]);
}
static int style_of(const char *s) {
    for (int i=0;s && i<4;i++) if (!strcmp(styles[i],s)) return i;
    return -1;
}
static void voice_style(page *p) {
    page r=row(p,TR(desk_voice_style),NULL);
    yyjson_mut_val *o=node(&r,"select"),*list=yyjson_mut_obj_add_arr(p->d,o,"options");
    int now=style_of(value_or("toolbox.voiceStyle",styles[0]));
    put(p,o,"value",yc_setting_bool("toolbox.rewrite",false) ? styles[now<0 ? 0 : now] : "off");
    option(p,list,"off",TR(toolbox_off));
    for (int i=0;i<4;i++) option(p,list,styles[i],style_name(i));
    acts(p,o,"style",NULL,NULL);
}
static void local_model(page *p) {
    const char *engine=value_or("toolbox.speech",engines[0]);
    if (!strcmp(engine,"cloud") || !strcmp(engine,"apple")) return;
    yyjson_doc *d=L.status ? yyjson_read(L.status,strlen(L.status),0) : NULL;
    yyjson_val *o=yyjson_doc_get_root(d);
    bool ready=yyjson_get_bool(yyjson_obj_get(o,"local")),busy=yyjson_get_bool(yyjson_obj_get(o,"busy"));
    page r=row(p,TR(toolbox_local),busy ? TR(tools_busy) : !d ? TR(toolbox_unknown) : ready ? TR(toolbox_ready) : TR(toolbox_not_ready));
    if (busy) button(&r,TR(toolbox_cancel_action),NULL,"link","model-stop",NULL,NULL);
    else if (ready) button(&r,TR(toolbox_remove_model),NULL,"link","model-remove",NULL,NULL);
    else if (d) {
        button(&r,TR(toolbox_prepare),NULL,"link","model-get",NULL,NULL);
        button(&r,TR(toolbox_copy_model),NULL,"link","model-import",NULL,NULL);
    }
    button(&r,TR(toolbox_folder),NULL,"link","model-folder",NULL,NULL);
    note(p,strncmp(engine,"whisper",7) ? TR(toolbox_runtime_note) : TR(desk_whisper_note));
    yyjson_doc_free(d);
}
static const char *title_of(yyjson_doc *d,const char *id) {
    size_t i,n;
    yyjson_val *o;
    yyjson_arr_foreach(yyjson_doc_get_root(d),i,n,o) if (yc_jstr(o,"id") && !strcmp(yc_jstr(o,"id"),id)) return yc_jstr(o,"name");
    return id;
}
static void voice_options(page *p) {
    yyjson_doc *mics=L.mics ? yyjson_read(L.mics,strlen(L.mics),0) : NULL,*apps=L.apps ? yyjson_read(L.apps,strlen(L.apps),0) : NULL;
    const char *mic=value("toolbox.micDevice"),*rules_text=value("toolbox.voiceApps");
    yyjson_val *x,*k;
    size_t i,n;
    page r=row(p,TR(desk_voice_device),NULL);
    yyjson_mut_val *o=node(&r,"select"),*list=yyjson_mut_obj_add_arr(p->d,o,"options");
    bool listed=!*mic;
    put(p,o,"value",mic);
    option(p,list,"",TR(desk_default_device));
    yyjson_arr_foreach(yyjson_doc_get_root(mics),i,n,x) if (yc_jstr(x,"id")) {
        listed|=!strcmp(yc_jstr(x,"id"),mic);
        option(p,list,yc_jstr(x,"id"),yc_jstr(x,"name"));
    }
    if (!listed) option(p,list,mic,mic);
    acts(p,o,"set","key","toolbox.micDevice");
    button(&r,TR(common_refresh),"refresh-cw","link","devices",NULL,NULL);
    choice(p,"toolbox.script",TR(desk_script),(const char *[]){"off","simplified","traditional"},(const char *[]){TR(desk_unchanged),"简体中文","繁體中文"},3);
    toggle(p,"toolbox.editSelection",TR(desk_edit_selection),NULL,false);
    if (yc_setting_bool("toolbox.editSelection",false)) note(p,TR(desk_selection_sharing));
    if (yc_setting_bool("toolbox.rewrite",false)) {
        yyjson_doc *d=yyjson_read(rules_text,strlen(rules_text),0);
        yyjson_val *rules=yyjson_doc_get_root(d);
        r=row(p,TR(desk_voice_apps),NULL);
        o=node(&r,"select");
        put(p,o,"value","+");
        list=yyjson_mut_obj_add_arr(p->d,o,"options");
        option(p,list,"+",TR(desk_add_app));
        yyjson_arr_foreach(yyjson_doc_get_root(apps),i,n,x)
            if (yc_jstr(x,"id") && !yyjson_obj_get(rules,yc_jstr(x,"id"))) option(p,list,yc_jstr(x,"id"),yc_jstr(x,"name"));
        acts(p,o,"app",NULL,NULL);
        if (yyjson_is_obj(rules)) yyjson_obj_foreach(rules,i,n,k,x) {
            int now=style_of(yyjson_get_str(x));
            page a=row(p,title_of(apps,yyjson_get_str(k)),NULL);
            o=node(&a,"select");
            put(p,o,"value",styles[now<0 ? 0 : now]);
            list=yyjson_mut_obj_add_arr(p->d,o,"options");
            for (int j=0;j<4;j++) option(p,list,styles[j],style_name(j));
            acts(p,o,"app-style","app",yyjson_get_str(k));
            button(&a,TR(desk_delete),NULL,"link","app-drop","app",yyjson_get_str(k));
        }
        yyjson_doc_free(d);
    }
    yyjson_doc_free(mics); yyjson_doc_free(apps);
}
/* style：NULL 是去掉这个应用 */
static void app_style(const char *app,const char *style) {
    const char *now=value("toolbox.voiceApps");
    yyjson_doc *old=yyjson_read(now,strlen(now),0);
    yyjson_mut_doc *d=yyjson_is_obj(yyjson_doc_get_root(old)) ? yyjson_doc_mut_copy(old,NULL) : yyjson_mut_doc_new(NULL);
    if (!yyjson_mut_doc_get_root(d)) yyjson_mut_doc_set_root(d,yyjson_mut_obj(d));
    yyjson_mut_val *o=yyjson_mut_doc_get_root(d);
    yyjson_mut_obj_remove_key(o,app);
    if (style && yyjson_mut_obj_size(o)<APPS_MAX) yyjson_mut_obj_add_strcpy(d,o,app,style);
    char *json=yyjson_mut_write(d,0,NULL);
    if (json && strlen(json)<8000) tb_set_str("toolbox.voiceApps",yyjson_mut_obj_size(o) ? json : NULL);
    free(json);
    yyjson_mut_doc_free(d); yyjson_doc_free(old);
}

/* ---- 剪贴板 ---- */

static const char *const keeps[]={"toolbox.clipCount","toolbox.clipDays","toolbox.clipSpace"};
static const char *const presets[][3]={{"500","30","1024"},{"100","7","500"},{"1000","90","2048"}};
static void retention(page *p) {
    static const char *const ids[]={"standard","short","long"};
    const char *names[]={TR(toolbox_keep_standard),TR(toolbox_keep_short),TR(toolbox_keep_long)};
    page r=row(p,TR(toolbox_retention),NULL);
    yyjson_mut_val *o=node(&r,"select"),*list=yyjson_mut_obj_add_arr(p->d,o,"options");
    const char *now="custom";
    for (int i=0;i<3;i++) {
        int j=0;
        while (j<3 && !strcmp(value_or(keeps[j],presets[0][j]),presets[i][j])) j++;
        if (j==3) now=ids[i];
        option(p,list,ids[i],names[i]);
    }
    if (!strcmp(now,"custom")) off(p,option(p,list,"custom",TR(toolbox_custom)),true);
    put(p,o,"value",now);
    acts(p,o,"keep",NULL,NULL);
    choice(p,keeps[0],TR(desk_clip_count),(const char *[]){"500","100","1000","5000"},(const char *[]){"500","100","1000","5000"},4);
    choice(p,keeps[1],TR(desk_clip_days),(const char *[]){"30","1","7","90","365","0"},(const char *[]){"30","1","7","90","365",TR(desk_unlimited)},6);
    choice(p,keeps[2],TR(desk_clip_space),(const char *[]){"1024","500","2048","0"},(const char *[]){"1 GB","500 MB","2 GB",TR(desk_unlimited)},4);
    note(p,TR(desk_clip_limits));
}

/* ---- 权限 ---- */

static const struct { const char *id; int title,help; } perms[YC_PERM_COUNT]={
    [YC_PERM_MIC]={"mic",TR_toolbox_mic,TR_tool_perm_mic_help},
    [YC_PERM_SPEECH]={"speech",TR_tool_perm_speech,TR_tool_perm_speech_help},
    [YC_PERM_AX]={"ax",TR_toolbox_ax,TR_tool_perm_ax_help},
    [YC_PERM_SCREEN]={"screen",TR_tool_perm_screen,TR_tool_perm_screen_help},
    [YC_PERM_CAMERA]={"camera",TR_toolbox_camera,TR_tool_perm_camera_help},
    [YC_PERM_INPUT]={"input",TR_toolbox_monitor,TR_tool_perm_input_help}
};
static void permission(page *p,int i) {
    int state=L.perms>>(2*i)&3;
    bool waiting=L.pending==i+1;
    page r=row(p,yc_tr(perms[i].title),yc_tr(perms[i].help));
    yyjson_mut_val *o=node(&r,"text");
    put(p,o,"text",waiting ? TR(tool_perm_wait) : !L.looked ? TR(toolbox_unknown) : state==YC_PERM_GRANTED ? TR(toolbox_allowed) :
        state==YC_PERM_DENIED ? TR(tool_perm_denied) : state==YC_PERM_RESTRICTED ? TR(tool_perm_limited) : TR(toolbox_pending));
    put(p,o,"tone",!L.looked ? "muted" : state==YC_PERM_GRANTED ? "success" : "warning");
    if (L.looked && state!=YC_PERM_GRANTED) {
        button(&r,state==YC_PERM_ASK ? TR(tool_perm_request) : TR(tool_perm_open),NULL,state==YC_PERM_ASK ? "primary" : NULL,"permission","id",perms[i].id);
    }
}
static void permissions(page *p,bool needed) {
    bool apple=!strcmp(value("toolbox.speech"),"apple");
    for (int i=0;i<YC_PERM_COUNT;i++) if ((i==YC_PERM_MIC || i==YC_PERM_AX || (i==YC_PERM_SPEECH && apple))==needed) permission(p,i);
}

/* ---- 整页 ---- */

static void settings(page *p) {
    static const char *const ocr[]={"auto","zh-Hans","zh-Hant","en-US","ja-JP","ko-KR","fr-FR","de-DE","es-ES","it-IT","pt-BR"};
    page s=section(p,TR(settings_page_general));
    toggle(&s,"toolbox.enabled",TR(toolbox_background),TR(toolbox_enable),true);
    entry(&s,"toolbox.exclude",TR(tools_exclude),TR(toolbox_exclude_hint),NULL,1);
    model(&s,"",TR(toolbox_default_text));
    s=section(p,TR(toolbox_capture_text));
    choice(&s,"toolbox.ocrLanguage",TR(desk_ocr_language),ocr,
        (const char *[]){TR(desk_auto),"简体中文","繁體中文","English","日本語","한국어","Français","Deutsch","Español","Italiano","Português"},11);
    toggle(&s,"toolbox.ocrCopy",TR(toolbox_ocr_copy),NULL,false);
    s=section(p,TR(toolbox_voice));
    model(&s,"voice",TR(toolbox_speech));
    local_model(&s);
    voice_style(&s);
    toggle(&s,"toolbox.keepSpeech",TR(tools_keep_speech),NULL,true);
    s=section(p,TR(toolbox_selection_translate));
    selection(&s);
    direction(&s);
    translation_sources(&s);
    s=section(p,TR(toolbox_clipboard));
    toggle(&s,"toolbox.clipboard",TR(toolbox_clip_history),NULL,true);
    toggle(&s,"toolbox.plain",TR(toolbox_plain),NULL,false);
    toggle(&s,"toolbox.paste",TR(toolbox_paste),NULL,false);
    retention(&s);
    s=section(p,TR(toolbox_voice_options));
    voice_options(&s);
    entry(&s,"toolbox.vocabulary",TR(tools_vocab_note),NULL,NULL,4);
    if (!yc_setting_bool("toolbox.ollama",false)) model(&s,"polish",TR(toolbox_voice_rewrite));
    s=section(p,TR(toolbox_translation_options));
    toggle(&s,"toolbox.autoCopy",TR(desk_auto_copy),NULL,false);
    if (!yc_setting_bool("toolbox.ollama",false)) {
        model(&s,"translate",TR(toolbox_translation_model));
        model(&s,"selection",TR(toolbox_selection_text));
    }
    selection_order(&s);
    s=section(p,TR(tool_perm_required));
    permissions(&s,true);
    s=section(p,TR(tool_perm_optional));
    permissions(&s,false);
}
static void keys(page *p) {
    page s=section(p,TR(toolbox_global));
    note(&s,TR(toolbox_key_help));
    for (const tb_action *a=TB_ACTIONS;a->id;a++) if (a->key) {
        const char *now=tb_binding(a->id);
        page r=row(&s,yc_tr(a->title),NULL);
        yyjson_mut_val *o=node(&r,"shortcut");
        put(p,o,"value",now ? now : "");
        acts(p,o,"key","action",a->id);
    }
}

static void look(bool lists) {
    yc_msg *m=yc_msg_new(EV_TOOLBOX);
    m->s1=yc_strdup("look");
    m->i1=lists;
    if (lists) L.lists_at=yc_now();
    tb_desk(m);
}
static void again(uv_timer_t *h) {
    if (yc_now()-L.seen_at>LOOK_FOR) uv_timer_stop(h);
    else look(false);
}
void tb_page_looked(const yc_msg *m) {
    bool changed=!L.looked || L.perms!=m->i1 || L.pending!=m->i2;
    L.looked=true; L.perms=m->i1; L.pending=m->i2;
    if (m->s2 && (!L.mics || strcmp(L.mics,m->s2))) { yc_replace(&L.mics,m->s2); changed=true; }
    if (m->s3 && (!L.apps || strcmp(L.apps,m->s3))) { yc_replace(&L.apps,m->s3); changed=true; }
    if (changed) tb_host_page(TB_PAGE);
}
void tb_page_status(const char *json) {
    if (!json || (L.status && !strcmp(L.status,json))) return;
    yc_replace(&L.status,json);
    tb_host_page(TB_PAGE);
}

char *tb_page(const char *panel) {
    bool main=!strcmp(panel,TB_PAGE);
    if (!main && strcmp(panel,TB_KEYS)) return NULL;
    if (main) {
        L.seen_at=yc_now();
        if (!timer_made) { uv_timer_init(&TB.loop,&timer); timer_made=true; }
        if (!uv_is_active((uv_handle_t *)&timer)) uv_timer_start(&timer,again,LOOK_EVERY,LOOK_EVERY);
        if (!L.looked || L.seen_at-L.lists_at>LISTS_FOR) look(true);
        if (!L.status) tb_command(&(yc_msg){.kind=CMD_TOOLBOX,.from=TB_HOST,.s1="status"});
    }
    page p={yyjson_mut_doc_new(NULL),NULL};
    yyjson_mut_val *o=yyjson_mut_obj(p.d);
    yyjson_mut_doc_set_root(p.d,o);
    put(&p,o,"title",main ? TR(toolbox_name) : TR(toolbox_global));
    p.at=yyjson_mut_obj_add_arr(p.d,o,"children");
    if (main) settings(&p); else keys(&p);
    char *json=yyjson_mut_write(p.d,0,NULL);
    yyjson_mut_doc_free(p.d);
    return json ? json : yc_strdup("{\"children\":[]}");
}

/* ---- 控件的动作 ---- */

/* "set" 能改的：allowed 为 "b" 是开关，"" 是一段文字，否则是空格隔开的几个值 */
static const struct { const char *key,*allowed; size_t max; } settable[]={
    {"toolbox.enabled","b"},{"toolbox.ocrCopy","b"},{"toolbox.keepSpeech","b"},{"toolbox.clipboard","b"},{"toolbox.plain","b"},{"toolbox.paste","b"},
    {"toolbox.selection","b"},{"toolbox.editSelection","b"},{"toolbox.autoCopy","b"},
    {"toolbox.exclude","",1000},{"toolbox.vocabulary","",2000},{"toolbox.localText","",150},{"toolbox.micDevice","",500},
    {"toolbox.ocrLanguage"," auto zh-Hans zh-Hant en-US ja-JP ko-KR fr-FR de-DE es-ES it-IT pt-BR "},{"toolbox.script"," off simplified traditional "},
    {"toolbox.clipCount"," 500 100 1000 5000 "},{"toolbox.clipDays"," 30 1 7 90 365 0 "},{"toolbox.clipSpace"," 1024 500 2048 0 "}
};
static void set(const char *key,yyjson_val *v) {
    for (size_t i=0;key && i<sizeof settable/sizeof *settable;i++) {
        if (strcmp(settable[i].key,key)) continue;
        const char *s=yyjson_get_str(v),*allowed=settable[i].allowed;
        char word[64];
        if (*allowed=='b') { if (yyjson_is_bool(v)) tb_set(key,yyjson_get_bool(v) ? "true" : "false"); return; }
        if (!s || strlen(s)!=yyjson_get_len(v)) return;
        if (*allowed) { yc_snprintf(word,sizeof word," %s ",s); if (strlen(s)>50 || !strstr(allowed,word)) return; }
        else if (strlen(s)>settable[i].max) { tb_toast(YC_T("core-tools-text-input"),2); return; }
        tb_set_str(key,s);
        return;
    }
}

static void service(const char *op) { tb_command(&(yc_msg){.kind=CMD_TOOLBOX,.from=TB_HOST,.s1=(char *)op}); }
static void desk(const char *op,const char *a,const char *b,int i) {
    yc_msg *m=yc_msg_new(EV_TOOLBOX);
    m->s1=yc_strdup(op); m->s2=yc_strdup(a); m->s3=yc_strdup(b); m->i1=i;
    tb_desk(m);
}

bool tb_page_do(const char *name,yyjson_val *args,char **why) {
    yyjson_val *v=yyjson_obj_get(args,"value");
    const char *text=yyjson_get_str(v),*app=yc_jstr(args,"app"),*task=yc_jstr(args,"task");
    if (!strcmp(name,"set")) set(yc_jstr(args,"key"),v);
    else if (!strcmp(name,"key")) {
        const tb_action *a=TB_ACTIONS;
        const char *id=yc_jstr(args,"action");
        while (id && a->id && strcmp(a->id,id)) a++;
        if (id && a->id && a->key && text && strlen(text)<96) *why=bind_key(id,text);
    }
    else if (!strcmp(name,"model")) { if (task) pick_model(task,v); }
    else if (!strcmp(name,"sources")) { if (text) pick_source(text); }
    else if (!strcmp(name,"from") || !strcmp(name,"to")) { if (text) pick_language(text,name[0]=='f'); }
    else if (!strcmp(name,"style")) {
        if (style_of(text)>=0) tb_set_str("toolbox.voiceStyle",text);
        if (text) tb_set("toolbox.rewrite",style_of(text)>=0 ? "true" : NULL);
    }
    else if (!strcmp(name,"app")) { if (text && *text && strcmp(text,"+") && strlen(text)<256) app_style(text,styles[0]); }
    else if (!strcmp(name,"app-style")) { if (app && style_of(text)>=0) app_style(app,text); }
    else if (!strcmp(name,"app-drop")) { if (app) app_style(app,NULL); }
    else if (!strcmp(name,"up") || !strcmp(name,"down")) move(yc_jstr(args,"tool"),name[0]=='u' ? -1 : 1);
    else if (!strcmp(name,"keep")) {
        int i=!text ? -1 : !strcmp(text,"standard") ? 0 : !strcmp(text,"short") ? 1 : !strcmp(text,"long") ? 2 : -1;
        for (int j=0;i>=0 && j<3;j++) tb_set_str(keeps[j],presets[i][j]);
    }
    else if (!strcmp(name,"devices")) look(true);
    else if (!strcmp(name,"model-get")) service("download");
    else if (!strcmp(name,"model-stop")) service("cancelDownload");
    else if (!strcmp(name,"model-remove")) service("deleteModel");
    else if (!strcmp(name,"model-import")) desk("pick","importModel",NULL,0);
    else if (!strcmp(name,"model-folder")) {
        char *dir=yc_printf("%s/data/LocalModels",TB.dir);
        yc_mkdirs(dir);
        desk("reveal",dir,NULL,0);
        free(dir);
    }
    else if (!strcmp(name,"permission")) {
        const char *id=yc_jstr(args,"id");
        for (int i=0;id && i<YC_PERM_COUNT;i++) if (!strcmp(perms[i].id,id)) desk("permission",NULL,NULL,i);
    }
    else return false;
    return true;
}
