/* 工具窗口独立运行，每个进程只有一份窗口状态。 */
#ifndef RCODE_TOOLPANEL_H
#define RCODE_TOOLPANEL_H
#include "ui/ui_internal.h"
#include "proto/link.h"
#include "os/tools.h"
#include "os/tool_markup.h"
#include <yyjson.h>
#include <cui/cui_app.h>
#include <string.h>

typedef struct { cui_texture texture; int w,h; bool requested; } ui_clip_image;
typedef struct {
    const char *name;
    char source[(128u<<10)+1], answer[(128u<<10)+1], note[1000001];
    char query[512], title[512], id[80], file[4096], notice[512];
    yyjson_doc *entries;
    uint64_t version,delivery;
    int64_t project,thread;
    int seq,page,*offsets;
    bool more,autosaving,closeOnSave;
    double saveAfter;
    bool edit,dirty,versions,filter,waiting,delivered,external,visible;
    bool ready,busy,recording,hold,holdStarted,realtime,chatAudio,streaming,upload,apple,rewrite;
    uint64_t voice_version,record_version;
    bool recorded_for_upload,canInsert,autoInsert,paste,clipList,clipPaused;
    char exclude[1024];
    char speech[64],remote[48],micDevice[512],script[24];
    bool editSelection,editingSelection;
    cui_texture texture;
    int w,h,originalWidth,shape,color,stroke;
    char label[256];
    unsigned char *original;
    bool frozen;
    bool drawing,mic,cursor,closing,sound,gif,permissionNotice;
    char *other[2];
    char modeName[24],service[128],order[6],primary[32],second[32];
    int detect,sourceLanguage,retry;
    bool holdOpen,autoCopy,compare,autoDirection,manualTarget;
    bool failed[3],pending[3];
    yyjson_doc *counts;
    char scope[24],category[256],tags[4097],target[32];
    int mode,sort,origin,clip;
    ui_clip_image thumbs[80];
    bool removing,tagEdit,preview,bar,ocr,compact,autoVoice,intoDraft;
    bool shotCard,manualInput,ocrCopy,showOriginal,showAlternates;
    char lastAction[32];
    float levels[36],sample;
    double voiceStart;
} ui_tool_state;
extern ui_tool_state TP;

static inline const char *tool_field(yyjson_val *obj,const char *key) {
    const char *s=yyjson_get_str(yyjson_obj_get(obj,key));
    return s ? s : "";
}
static inline bool tool_is(const char *name) { return !strcmp(name,TP.name); }
yc_msg *tool_cmd(const char *op,const char *a,const char *b);
void tool_notice(const char *value);
void tool_permission_help(cui_ctx *ui,const char *text);
void tool_draft(const char *text,const char *file);
void tool_cancel(void);
void tool_translator(cui_ctx *ui,cui_app *app);
void tool_card_open(cui_app *app,const char *mode,const char *source,int x,int y,int pid,const char *beside);
char *tool_capture_review(cui_app *app);
void tool_process(const char *op);
void tool_retry(int index);
void tool_list(void);
void tool_save_note(bool automatic);
void tool_new_note(const char *body,const char *origin);
void tool_library(cui_ctx *ui);
bool tool_clip_escape(void);
void tool_movie(cui_ctx *ui,cui_app *app);
void tool_capture_reset(void);
bool tool_capture_escape(cui_ctx *ui);
void tool_capture_probe(cui_ctx *ui,unsigned frame,const char *probe);
bool tool_freeze(cui_app *app,const char *action);
void tool_thaw(cui_ctx *ui);
void tool_capture(cui_ctx *ui,cui_app *app);
void tool_shot(const char *name);   /* 自测：把下一帧存成图片 */
#endif
