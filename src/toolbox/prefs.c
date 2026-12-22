/* 工具箱的设置：一份 JSON 对象，键名沿用它还在 RCode 里时的 "toolbox.*"。只在事件循环上用。 */
#include "toolbox/toolbox.h"
#include "core/sched.h"
#include "ui/lang/tr.h"
#include <stdlib.h>
#include <string.h>

#define PREFS_MAX (1u<<20)       /* 更大的文件不是我们写的，按空的处理 */

static yyjson_mut_doc *doc;
static char language[32]="en-US",theme[16]="system";
static bool writing,dirty;

static yyjson_mut_val *root(void) { return yyjson_mut_doc_get_root(doc); }

void tb_prefs_load(void) {
    char *path=yc_printf("%s/settings.json",TB.dir);
    size_t n=0;
    char *text=yc_read_file(path,PREFS_MAX,&n);
    yyjson_doc *read=text ? yyjson_read(text,n,0) : NULL;
    if (text && n && !yyjson_is_obj(yyjson_doc_get_root(read))) {
        /* 读不懂的留一份，不直接覆盖 */
        char *aside=yc_printf("%s.bad",path);
        yc_rename(path,aside);
        free(aside);
    }
    if (yyjson_is_obj(yyjson_doc_get_root(read))) doc=yyjson_doc_mut_copy(read,NULL);
    else { doc=yyjson_mut_doc_new(NULL); yyjson_mut_doc_set_root(doc,yyjson_mut_obj(doc)); }
    yyjson_doc_free(read);
    free(text); free(path);
}

typedef struct { char *path,*text; size_t n; } save;
static void save_run(void *u) { save *s=u; yc_write_atomic(s->path,s->text,s->n); }
static void write_out(void);
static void save_after(void *u,bool ran) {
    save *s=u;
    (void)ran;
    free(s->path); free(s->text); free(s);
    writing=false;
    if (dirty) write_out();
}
static save *snapshot(void) {
    save *s=calloc(1,sizeof *s);
    if (!s) abort();
    s->path=yc_printf("%s/settings.json",TB.dir);
    s->text=yyjson_mut_write(doc,YYJSON_WRITE_PRETTY,&s->n);
    if (!s->text) abort();
    dirty=false;
    return s;
}
static void write_out(void) {
    if (writing) return;
    writing=true;
    yc_sched(&(yc_task_opts){.lane=YC_LANE_IO,.flags=YC_TASK_KEEP,.serial="settings",.seconds=10},save_run,save_after,snapshot());
}
void tb_prefs_flush(void) {
    if (!dirty) return;
    save *s=snapshot();
    save_run(s);
    free(s->path); free(s->text); free(s);
}

bool yc_setting_bool(const char *key,bool fallback) {
    yyjson_mut_val *v=yyjson_mut_obj_get(root(),key);
    return yyjson_mut_is_bool(v) ? yyjson_mut_get_bool(v) : fallback;
}
bool yc_setting_str(const char *key,char *out,size_t cap) {
    const char *s=!strcmp(key,"ui.language") ? language : !strcmp(key,"ui.theme") ? theme : yyjson_mut_get_str(yyjson_mut_obj_get(root(),key));
    if (!s) { if (cap) *out=0; return false; }
    yc_snprintf(out,cap,"%s",s);
    return true;
}

void tb_set(const char *key,const char *json) {
    yyjson_doc *d=json ? yyjson_read(json,strlen(json),0) : NULL;
    yyjson_mut_val *old=yyjson_mut_obj_get(root(),key),*fresh=d ? yyjson_val_mut_copy(doc,yyjson_doc_get_root(d)) : NULL;
    yyjson_doc_free(d);
    if (old && fresh ? yyjson_mut_equals(old,fresh) : old==fresh) return;
    /* 删掉的值仍占着文档的内存。换一份干净的，常改的键不会让它一直长。 */
    yyjson_mut_obj_remove_key(root(),key);
    if (fresh) yyjson_mut_obj_add(root(),yyjson_mut_strcpy(doc,key),fresh);
    yyjson_mut_doc *clean=yyjson_mut_doc_mut_copy(doc,NULL);
    if (clean) { yyjson_mut_doc_free(doc); doc=clean; }
    dirty=true;
    write_out();
    /* 录屏窗口自己改的选项，下次打开才读，不打断正在进行的语音输入 */
    if (strncmp(key,"toolbox.record",14)) tb_prefs_changed();
}
void tb_set_str(const char *key,const char *value) {
    if (!value || !*value) { tb_set(key,NULL); return; }
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_doc_set_root(d,yyjson_mut_strcpy(d,value));
    char *json=yyjson_mut_write(d,0,NULL);
    tb_set(key,json);
    free(json); yyjson_mut_doc_free(d);
}

void tb_host_look(const char *lang,const char *look) {
    int locale=lang ? yc_tr_match(lang) : -1;
    yc_tr_set_locale(locale<0 ? YC_TR_EN_US : locale);
    yc_snprintf(language,sizeof language,"%s",yc_tr_tag(yc_tr_locale()));
    yc_snprintf(theme,sizeof theme,"%s",look && *look ? look : "system");
}
