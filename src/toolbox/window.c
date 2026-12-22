/* 一个工具窗口的进程：连上工具箱（windows.c），用 RCode 的控件画自己的界面。工具箱结束时它也结束，录屏先收尾。 */
#include "toolbox/window.h"
#include "toolbox/languages.h"
#include "toolbox/toolbox.h"
#include "media/image.h"
#include "proto/link.h"
#include "os/daemon.h"
#include "os/tool_host.h"
#include "os/tools.h"
#include "os/tool_record.h"
#include "os/tool_player.h"
#include "os/wake.h"
#include <cui/cui_app.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

ui_tool_state TP;

/* ---- RCode 的界面库要的几样，工具窗口里只有最简单的一种 ---- */

void yc_core_send(yc_msg *m) { YC_LINK_SOCKET.send(m); }
const char *model_agent_brand(const char *id) { return id; }
const char *ui_keys(int k) { (void)k; return NULL; }
const char *ui_tip(const char *label,int k) { (void)k; return label; }
bool ui_settings_shown(void) { return false; }

/* 语言和深浅跟着 RCode */
static int theme=2,theme_shown=-1;       /* 0 浅，1 深，2 跟随系统 */
static void look_received(const char *json) {
    yyjson_doc *d=yyjson_read(json,strlen(json),0);
    const char *language=yc_jstr(yyjson_doc_get_root(d),"ui.language"),*look=yc_jstr(yyjson_doc_get_root(d),"ui.theme");
    int locale=language ? yc_tr_match(language) : -1;
    yc_tr_set_locale(locale<0 ? YC_TR_EN_US : locale);
    theme=look && !strcmp(look,"light") ? 0 : look && !strcmp(look,"dark") ? 1 : 2;
    yyjson_doc_free(d);
}
static void look_frame(cui_ctx *ui) {
    if (theme_shown==theme || getenv("RCODE_SELFTEST")) return;
    theme_shown=theme;
    cui_app_follow_system_theme(NULL,theme==2);
    if (theme<2) cui_set_theme(ui,theme ? CUI_THEME_DARK : CUI_THEME_LIGHT);
}

/* 自测的截图（RCODE_SHOT_DIR） */
static char shot_name[40];
void tool_shot(const char *name) { yc_snprintf(shot_name,sizeof shot_name,"%s",name); }
static void save_shot(cui_ctx *ui,cui_app *app) {
    const char *dir=getenv("RCODE_SHOT_DIR");
    const cui_draw_data *dd=cui_get_draw_data(ui);
    unsigned char *px=*shot_name && dir && *dir ? malloc((size_t)dd->width_px*(size_t)dd->height_px*4) : NULL;
    if (px && cui_app_screenshot(app,px,dd->width_px,dd->height_px)) {
        size_t n=0;
        char *path=yc_printf("%s/%s.png",dir,shot_name);
        unsigned char *png=yc_png_encode(px,dd->width_px,dd->height_px,&n);
        if (png && yc_write_atomic(path,(char *)png,n)) fprintf(stderr,"toolbox: wrote %s\n",path);
        free(png); free(path);
    }
    free(px);
    *shot_name=0;
}

void tool_notice(const char *text) {
    TP.permissionNotice=false;
    yc_snprintf(TP.notice,sizeof TP.notice,"%s",text ? yc_tr_core_rot(text) : "");
}
static void permission_notice(const char *text) {
    tool_notice(text);
    TP.permissionNotice=true;
}
yc_msg *tool_cmd(const char *op,const char *a,const char *b) {
    yc_msg *m=yc_msg_new(CMD_TOOLBOX);
    m->s1=yc_strdup(op); m->s2=yc_strdup(a); m->s3=yc_strdup(b);
    return m;
}

static const char *panel_title(void) {
    if (tool_is("translate")) return TR(toolbox_translate);
    if (tool_is("record")) return TR(toolbox_record);
    if (tool_is("voice")) return TR(toolbox_voice);
    if (tool_is("notes")) return TR(toolbox_notes);
    if (tool_is("clipboard")) return TR(toolbox_clipboard);
    if (tool_is("history")) return TR(toolbox_history);
    return TR(toolbox_shot);
}
void tool_cancel(void) {
    for (int i=0;i<2;i++) { free(TP.other[i]); TP.other[i]=NULL; }
    memset(TP.failed,0,sizeof TP.failed);
    memset(TP.pending,0,sizeof TP.pending);
    if (TP.waiting || tool_is("translate")) yc_core_send(tool_cmd("cancel",NULL,NULL));
    TP.waiting=false;
    if (TP.streaming) { yc_online_stop(); TP.streaming=TP.recording=TP.holdStarted=false; }
    ++TP.seq;
}
static void process(const char *op,int retry) {
    yc_msg *m=tool_cmd("process",TP.source,op);
    if (*TP.target) m->s4=yc_strdup(TP.target);
    m->seq=TP.seq; m->i1=retry; m->i2=TP.sourceLanguage;
    yc_core_send(m);
}
void tool_process(const char *op) {
    if (!*TP.source) return;
    tool_cancel();
    if (op!=TP.lastAction) yc_snprintf(TP.lastAction,sizeof TP.lastAction,"%s",op);
    TP.showOriginal=TP.showAlternates=false;
    TP.waiting=TP.pending[0]=true;
    TP.delivered=false;
    TP.answer[0]=TP.notice[0]=0;
    if (!strcmp(op,"translate")) {
        TP.detect=yc_tools_detect(TP.source);
        int origin=TP.sourceLanguage ? TP.sourceLanguage-1 : TP.detect;
        if (!TP.manualTarget && *TP.primary) {
            const char *to=TP.autoDirection && origin==yc_language_index(TP.primary) ? TP.second : TP.primary;
            yc_snprintf(TP.target,sizeof TP.target,"%s",to);
        }
        TP.pending[1]=!strcmp(TP.modeName,"both");
        TP.pending[2]=TP.compare && strcmp(TP.modeName,"provider");
    }
    process(op,0);
}
void tool_retry(int index) {
    if (strcmp(TP.lastAction,"translate")) { tool_process(TP.lastAction); return; }
    if (!*TP.source || TP.pending[index]) return;
    TP.pending[index]=true; TP.failed[index]=false;
    if (!index) { TP.waiting=true; TP.answer[0]=TP.notice[0]=0; TP.delivered=false; }
    else { free(TP.other[index-1]); TP.other[index-1]=NULL; }
    process(TP.lastAction,index+1);
}

void tool_draft(const char *text,const char *file) {
    if (TP.delivered) return;
    yc_msg *m=tool_cmd("draft",text,file);
    m->ver=++TP.delivery;
    m->project=TP.project; m->thread=TP.thread;
    TP.delivered=true;
    yc_core_send(m);
}

static void decode(void);
static void stream_audio(const void *pcm,size_t n) {
    if (!TP.streaming) return;
    const int16_t *samples=pcm;
    for (size_t i=0;i<n/sizeof(int16_t);i++) TP.sample=fmaxf(TP.sample,sqrtf(fabsf(samples[i]/32768.f)));
    yc_msg *m=tool_cmd("cloudChunk",NULL,NULL);
    m->blob=yc_strndup(pcm,n); m->nblob=n; m->seq=TP.seq;
    yc_core_send(m);
}
static void stop_voice(void) {
    if (TP.streaming) {
        yc_online_stop();
        TP.recording=TP.holdStarted=false;
        TP.waiting=true;
        yc_msg *m=tool_cmd("cloudEnd",NULL,NULL); m->seq=TP.seq;
        yc_core_send(m);
        return;
    }
    char *path=yc_mic_finish();
    TP.recording=TP.holdStarted=false;
    if (path) { yc_snprintf(TP.file,sizeof TP.file,"%s",path); free(path); decode(); }
    else tool_notice(TR(core_tools_audio));
}
static void start_voice(void) {
    TP.delivered=false;
    TP.voiceStart=yc_now();
    memset(TP.levels,0,sizeof TP.levels);
    TP.sample=0;
    TP.record_version=TP.voice_version;
    TP.autoInsert=(TP.hold || TP.autoVoice) && TP.canInsert && !TP.intoDraft;
    TP.recorded_for_upload=TP.upload;
    TP.editingSelection=TP.autoInsert && TP.editSelection && yc_tools_selection();
    if (TP.apple && !yc_apple_speech_allowed()) { permission_notice(TR(tools_speech_permission)); return; }
    if (TP.realtime) {
        if (!yc_online_start(TP.micDevice,stream_audio)) { permission_notice(TR(tools_no_mic)); return; }
        TP.source[0]=TP.notice[0]=TP.answer[0]=0;
        TP.streaming=TP.recording=true;
        yc_msg *m=tool_cmd("cloudBegin",NULL,NULL); m->seq=++TP.seq; m->ver=TP.record_version;
        yc_core_send(m);
        return;
    }
    char *root=yc_data_dir();
    TP.recording=yc_mic_start(root,TP.micDevice);
    if (TP.recording) TP.source[0]=TP.answer[0]=0;
    free(root);
    if (TP.recording) tool_notice(NULL); else permission_notice(TR(tools_no_mic));
}

static void insert_voice(const char *text) {
    if (TP.record_version!=TP.voice_version) return;
    if (TP.intoDraft && *text) { TP.intoDraft=false; tool_draft(text,NULL); return; }
    if (!TP.autoInsert) return;
    TP.autoInsert=false;
    if (yc_tools_insert(text)) { tool_notice(TR(tools_inserted)); TP.canInsert=false; }
    else tool_notice(TR(core_tools_focus));
}

static void clear_previews(cui_ctx *ui) {
    for (int i=0;i<80;i++) if (TP.thumbs[i].texture) cui_image_destroy(ui,TP.thumbs[i].texture);
    memset(TP.thumbs,0,sizeof TP.thumbs);
}

/* 只跳过独立的模型提示行，原文自带的标题要保留。 */
static const char *translation_body(const char *value) {
    const char *prefixes[]={"Translation of the user's text:","Translation of the user’s text:","Here is the translation:","Translation:","以下是译文：","译文："};
    for (size_t i=0;i<sizeof prefixes/sizeof *prefixes;i++) {
        size_t n=strlen(prefixes[i]);
        if (strncmp(value,prefixes[i],n) || !strncmp(TP.source,prefixes[i],n)) continue;
        const char *rest=value+n;
        rest+=strspn(rest," \t");
        if (*rest!='\r' && *rest!='\n') continue;
        rest+=strspn(rest,"\r\n");
        if (*rest) return rest;
    }
    return value;
}
static void dismiss_card(void) {
    TP.visible=false;
    tool_cancel();
}
static void apply(cui_app *app,const yc_msg *m) {
    if (m->kind==EV_BYE || (m->kind==EV_LINK && m->i1==YC_LINK_DOWN)) {
        if (tool_is("record")) { TP.closing=true; yc_movie_stop(); }
        else cui_app_quit(app);
        return;
    }
    if (m->kind!=EV_TOOLBOX || !m->s1) return;
    const char *op=m->s1,*value=m->s2 ? m->s2 : "";
    if (!strcmp(op,"prefs")) {
        if (tool_is("translate")) {
            yyjson_doc *d=yyjson_read(value,strlen(value),0);
            yyjson_val *o=yyjson_doc_get_root(d);
            const char *target=tool_field(o,"toolbox.target");
            const char *second=tool_field(o,"toolbox.second");
            const char *mode=tool_field(o,"toolbox.translate");
            if (TP.visible && !strcmp(TP.lastAction,"translate") && (strcmp(TP.modeName,mode) ||
                TP.compare!=yyjson_get_bool(yyjson_obj_get(o,"toolbox.compare")))) {
                bool waiting=TP.waiting;
                tool_cancel();
                TP.showAlternates=false;
                if (waiting || !*TP.answer) { TP.failed[0]=true; tool_notice(TR(quick_mode_changed)); }
            }
            TP.compare=yyjson_get_bool(yyjson_obj_get(o,"toolbox.compare"));
            TP.ocrCopy=yyjson_get_bool(yyjson_obj_get(o,"toolbox.ocrCopy"));
            TP.autoCopy=yyjson_get_bool(yyjson_obj_get(o,"toolbox.autoCopy"));
            TP.autoDirection=yyjson_get_bool(yyjson_obj_get(o,"toolbox.autoDirection"));
            yc_snprintf(TP.modeName,sizeof TP.modeName,"%s",mode);
            yc_snprintf(TP.service,sizeof TP.service,"%s",tool_field(o,"toolbox.serviceName"));
            strcpy(TP.order,tool_order(tool_field(o,"toolbox.selectionOrder")));
            yc_snprintf(TP.primary,sizeof TP.primary,"%s",*target ? target : "zh-Hans");
            yc_snprintf(TP.second,sizeof TP.second,"%s",*second && strcmp(second,TP.primary) ? second : !strcmp(TP.primary,"en") ? "zh-Hans" : "en");
            if (!TP.manualTarget && !*TP.lastAction) yc_snprintf(TP.target,sizeof TP.target,"%s",TP.primary);
            yyjson_doc_free(d);
        }
        if (tool_is("voice") || tool_is("clipboard") || tool_is("translate")) {
            yyjson_doc *d=yyjson_read(value,strlen(value),0);
            yyjson_val *o=yyjson_doc_get_root(d);
            TP.clipList=yyjson_get_bool(yyjson_obj_get(o,"toolbox.clipList"));
            TP.clipPaused=yyjson_is_false(yyjson_obj_get(o,"toolbox.clipboard"));
            TP.paste=yyjson_get_bool(yyjson_obj_get(o,"toolbox.paste"));
            yc_snprintf(TP.exclude,sizeof TP.exclude,"%s",tool_field(o,"toolbox.exclude"));
            yyjson_doc_free(d);
        }
        if (tool_is("record") && !TP.visible) {
            yyjson_doc *d=yyjson_read(value,strlen(value),0);
            yyjson_val *o=yyjson_doc_get_root(d);
            TP.mic=yyjson_get_bool(yyjson_obj_get(o,"toolbox.recordMic"));
            TP.sound=yyjson_get_bool(yyjson_obj_get(o,"toolbox.recordAudio"));
            TP.cursor=yyjson_get_bool(yyjson_obj_get(o,"toolbox.recordCursor"));
            TP.gif=!strcmp(tool_field(o,"toolbox.recordFormat"),"gif");
            yyjson_doc_free(d);
        }
        look_received(value);
        char title[192];
        yc_snprintf(title,sizeof title,"%s · %s",yc_host_name(),panel_title());
        cui_app_set_title(app,title);
        if (tool_is("voice")) {
            yyjson_doc *prefs=yyjson_read(value,strlen(value),0);
            yc_snprintf(TP.speech,sizeof TP.speech,"%s",tool_field(yyjson_doc_get_root(prefs),"toolbox.speech"));
            const char *remote=tool_field(yyjson_doc_get_root(prefs),"toolbox.realtime");
            bool realtime=*remote!=0;
            TP.chatAudio=yyjson_get_bool(yyjson_obj_get(yyjson_doc_get_root(prefs),"toolbox.audioChat"));
            yc_snprintf(TP.remote,sizeof TP.remote,"%s",!strcmp(remote,"soniox") ? "Soniox" : !strcmp(remote,"aliCloud") ? "Aliyun ASR" :
                !strcmp(remote,"doubaoRealtime") ? "Doubao ASR" : "Google Cloud Speech");
            TP.apple=!strcmp(TP.speech,"apple");
            TP.upload=yyjson_get_bool(yyjson_obj_get(yyjson_doc_get_root(prefs),"toolbox.whisperAPI"));
            TP.rewrite=yyjson_get_bool(yyjson_obj_get(yyjson_doc_get_root(prefs),"toolbox.rewrite"));
            TP.editSelection=yyjson_get_bool(yyjson_obj_get(yyjson_doc_get_root(prefs),"toolbox.editSelection"));
            yc_snprintf(TP.micDevice,sizeof TP.micDevice,"%s",tool_field(yyjson_doc_get_root(prefs),"toolbox.micDevice"));
            yc_snprintf(TP.script,sizeof TP.script,"%s",tool_field(yyjson_doc_get_root(prefs),"toolbox.script"));
            TP.voice_version=m->ver;
            if (TP.streaming && (!realtime || TP.record_version!=TP.voice_version)) {
                yc_online_stop(); yc_core_send(tool_cmd("cancel",NULL,NULL));
                TP.recording=TP.waiting=TP.streaming=TP.holdStarted=false;
            }
            TP.realtime=realtime;
            yyjson_doc_free(prefs);
        }
    } else if (!strcmp(op,"status") && tool_is("voice")) {
        yyjson_doc *doc=yyjson_read(value,strlen(value),0);
        TP.ready=yyjson_get_bool(yyjson_obj_get(yyjson_doc_get_root(doc),"local"));
        TP.busy=yyjson_get_bool(yyjson_obj_get(yyjson_doc_get_root(doc),"busy"));
        if ((TP.hold || TP.autoVoice) && (TP.ready || TP.realtime || TP.apple || TP.upload) && !TP.waiting && !TP.recording) {
            start_voice();
            TP.holdStarted=TP.hold && TP.recording;
        }
        TP.autoVoice=false;
        yyjson_doc_free(doc);
    } else if (!strcmp(op,"partial") && m->seq==TP.seq && TP.streaming) {
        yc_snprintf(TP.source,sizeof TP.source,"%s",value);
    } else if (!strcmp(op,"transcript") && m->seq==TP.seq) {
        if (TP.streaming) { yc_online_stop(); TP.recording=TP.holdStarted=TP.streaming=false; }
        TP.waiting=TP.delivered=false;
        TP.notice[0]=TP.answer[0]=0;
        char *converted=yc_tools_convert(value,TP.script);
        yc_snprintf(TP.source,sizeof TP.source,"%s",converted);
        free(converted);
        if ((TP.rewrite || TP.editingSelection) && *TP.source && TP.record_version==TP.voice_version) {
            const char *selected=TP.editingSelection ? yc_tools_selection() : NULL;
            if (TP.editingSelection && !selected) { TP.autoInsert=false; tool_notice(TR(core_tools_focus)); return; }
            yc_msg *polish=tool_cmd("polishVoice",TP.source,selected);
            polish->s4=yc_strdup(yc_tools_target()); polish->ver=TP.record_version;
            polish->seq=++TP.seq; TP.waiting=true;
            yc_core_send(polish);
        } else insert_voice(TP.source);
    }
    else if (!strcmp(op,"close")) cui_app_quit(app);
    else if (!strcmp(op,"pause") && tool_is("record")) yc_movie_toggle();
    else if (!strcmp(op,"stop") && tool_is("record")) yc_movie_stop();
    else if (!strcmp(op,"voiceRelease") && tool_is("voice")) {
        TP.hold=false;
        if (TP.holdStarted && TP.recording) stop_voice();
    }
    else if (!strcmp(op,"show")) {
        if (tool_is("clipboard")) ui_double_click(cui_app_ui(app),NULL);
        /* 连续按下截图快捷键时保留正在框选的内容与原来的草稿目标。 */
        if (tool_is("capture") && TP.frozen && !m->s4 && !strcmp(value,"shot")) return;
        if (tool_is("translate")) {
            TP.project=m->project; TP.thread=m->thread;
            const char *beside=(!strcmp(value,"ocr") || !strcmp(value,"translate")) ? m->s4 : NULL;
            tool_card_open(app,value,m->s3,m->i1,m->i2,m->i3,beside);
            return;
        }
        if (!getenv("RCODE_SELFTEST")) {
            if (tool_is("clipboard")) TP.canInsert=yc_tools_shelf(cui_app_native_window(app),TP.exclude);
            else if (tool_is("voice")) {
                if (!TP.recording && !TP.waiting) TP.canInsert=yc_tools_remember(TP.exclude);
                yc_tools_position(cui_app_native_window(app),"auto");
            } else if (!tool_is("capture") || m->s4) cui_app_activate(app);
        }
        if (tool_is("capture") || (tool_is("voice") && !TP.recording && !TP.waiting)) {
            TP.project=m->project; TP.thread=m->thread;
        }
        TP.visible=true;
        TP.notice[0]=0;
        if (tool_is("record")) { return; }
        else if (tool_is("voice")) {
            if (TP.recording && !strcmp(value,"voice")) { TP.hold=false; stop_voice(); return; }
            if (TP.recording || TP.waiting) return;
            if (!strcmp(value,"reviewAudio") && m->s4) {
                TP.editingSelection=TP.hold=TP.autoInsert=TP.intoDraft=TP.autoVoice=TP.delivered=false;
                TP.record_version=TP.voice_version;
                TP.recorded_for_upload=TP.upload;
                yc_snprintf(TP.file,sizeof TP.file,"%s",m->s4);
                yc_snprintf(TP.source,sizeof TP.source,"%s",m->s3 ? m->s3 : "");
                TP.answer[0]=0;
                tool_notice(TR(desk_retry_audio));
                yc_core_send(tool_cmd("status",NULL,NULL));
                return;
            }
            TP.autoVoice=!getenv("RCODE_SELFTEST") && !strcmp(value,"voice");
            TP.intoDraft=m->project>0;
            TP.hold=!strcmp(value,"voiceHold");
            yc_core_send(tool_cmd("status",NULL,NULL));
        } else if (tool_is("capture")) {
            if (TP.frozen) tool_thaw(cui_app_ui(app));
            if (TP.texture) cui_image_destroy(cui_app_ui(app),TP.texture);
            tool_capture_reset();
            TP.texture=0; TP.shape=YC_BOX; TP.stroke=3; TP.drawing=TP.delivered=TP.waiting=false;
            yc_snprintf(TP.file,sizeof TP.file,"%s",m->s4 ? m->s4 : "");
            if (!m->s4) {
                if (!tool_freeze(app,value)) {
                    permission_notice(TR(tools_denied));
                    cui_app_activate(app);
                }
                return;
            }
            yc_msg *request=tool_cmd("preview",TP.file,NULL);
            request->seq=++TP.seq; yc_core_send(request);
        } else if (!strcmp(value,"newNote")) tool_new_note(m->s3,m->s4);
        else if (!TP.edit) tool_list();
    } else if (!strcmp(op,"clipPreview") && m->seq==TP.seq && m->i3>=0 && m->i3<80 &&
               m->i1>0 && m->i2>0 && m->nblob==(size_t)m->i1*m->i2*4 && m->blob) {
        ui_clip_image *pic=&TP.thumbs[m->i3];
        if (!pic->texture) pic->texture=cui_image_create(cui_app_ui(app),m->i1,m->i2,m->blob);
        pic->w=m->i1; pic->h=m->i2;
    } else if (!strcmp(op,"preview") && m->seq==TP.seq && m->i1>0 && m->i2>0 && m->blob &&
               m->nblob==(size_t)m->i1*m->i2*4) {
        TP.w=m->i1; TP.h=m->i2; TP.originalWidth=m->i3;
        free(TP.original);
        TP.original=(unsigned char *)yc_strndup(m->blob,m->nblob);
        TP.texture=cui_image_create(cui_app_ui(app),TP.w,TP.h,m->blob);
    } else if (!strcmp(op,"rendered") && m->seq==TP.seq && m->s3) {
        TP.waiting=false;
        if (!strcmp(m->s3,"copy")) {
            /* 隔离窗口自测也可能触发回车复制，不能写入系统剪贴板。 */
            if (!getenv("RCODE_SELFTEST") && !yc_tools_copy_image(value)) { tool_notice(TR(desk_write_error)); return; }
            tool_notice(TR(common_copied));
        }
        else if (!strcmp(m->s3,"draft")) tool_draft(NULL,value);
        else if (!strcmp(m->s3,"reveal")) yc_tools_reveal(value);
        else if (!strcmp(m->s3,"save")) {
            int saved=yc_tools_save_image(cui_app_native_window(app),value);
            if (saved<0) tool_notice(TR(desk_write_error));
            if (saved<=0) return;
        }
        else if (!strcmp(m->s3,"pin")) tool_notice(TR(desk_pinned));
        else if (!strcmp(m->s3,"ocr") || !strcmp(m->s3,"translate")) {
            if (!m->s4 || !*m->s4) { tool_notice(TR(quick_failure)); return; }
            yc_msg *card=tool_cmd("ocrText",m->s4,m->s3);
            card->s4=tool_capture_review(app);
            yc_core_send(card);
            return;
        }
        if (!strcmp(m->s3,"save") || !strcmp(m->s3,"copy")) yc_core_send(tool_cmd("captureHistory",value,NULL));
        if (TP.frozen && strcmp(m->s3,"draft")) cui_app_quit(app);
    } else if ((!strcmp(op,"comparison") || !strcmp(op,"localResult")) && m->seq==TP.seq) {
        int index=!strcmp(op,"localResult") ? 1 : 2;
        TP.pending[index]=false; TP.failed[index]=m->i1!=0;
        yc_replace(&TP.other[index-1],TP.failed[index] ? yc_tr_core_rot(value) : value);
    } else if (!strcmp(op,"result") && m->seq==TP.seq) {
        TP.waiting=TP.pending[0]=TP.failed[0]=false;
        bool translation=tool_is("translate") && !strcmp(TP.lastAction,"translate");
        yc_snprintf(TP.answer,sizeof TP.answer,"%s",translation ? translation_body(value) : value);
        if (translation && TP.autoCopy && !getenv("RCODE_SELFTEST"))
            yc_tools_copy(TP.answer);
        if (tool_is("voice")) {
            char *converted=yc_tools_convert(TP.answer,TP.script);
            yc_snprintf(TP.answer,sizeof TP.answer,"%s",converted); free(converted);
            insert_voice(TP.answer);
        }
    } else if (!strcmp(op,"queued")) {
        if (TP.frozen) free(tool_capture_review(app));
        tool_notice(TR(tools_delivered));
    } else if (!strcmp(op,"error") && (!m->seq || m->seq==TP.seq)) {
        if (TP.streaming) { yc_online_stop(); TP.recording=TP.holdStarted=TP.streaming=false; }
        if (tool_is("notes") && TP.waiting && TP.edit) {
            TP.dirty=true; TP.autosaving=TP.closeOnSave=false; TP.saveAfter=0;
        }
        TP.waiting=TP.delivered=false;
        if (TP.pending[0]) { TP.failed[0]=true; TP.pending[0]=false; }
        tool_notice(value);
    } else if (!strcmp(op,"exported")) {
        TP.waiting=false;
        if (!getenv("RCODE_SELFTEST")) yc_tools_reveal(value);
    } else if (!strcmp(op,"saved")) {
        if (!strcmp(value,"importMarkdown")) {
            yc_snprintf(TP.notice,sizeof TP.notice,yc_tr_locale()==YC_TR_ZH_CN ? "已导入 %d 篇，跳过 %d 篇" : "Imported %d, skipped %d",m->i1,m->i2);
            TP.page=0; TP.filter=false; TP.query[0]=TP.scope[0]=TP.category[0]=TP.id[0]=0;
        } else tool_notice(TR(tools_saved));
        TP.waiting=false;
        if (!strcmp(value,"saveNote") && tool_is("notes")) {
            bool fresh=!*TP.id;
            yc_snprintf(TP.id,sizeof TP.id,"%s",m->s3 ? m->s3 : "");
            TP.version=m->ver;
            if (!TP.dirty) TP.tagEdit=false;
            if (fresh) { TP.page=0; TP.query[0]=TP.scope[0]=TP.category[0]=0; TP.filter=false; }
            if (TP.autosaving) tool_notice(TP.dirty ? NULL : TR(desk_autosaved));
            else { TP.mode=0; TP.edit=TP.versions=false; }
            TP.autosaving=false;
            if (TP.closeOnSave) {
                if (TP.dirty && *TP.note) tool_save_note(false);
                else if (!TP.dirty) cui_app_quit(app);
                else TP.closeOnSave=false;
                return;
            }
        }
        tool_list();
    } else if (!strcmp(op,"entries") && m->seq==TP.seq) {
        TP.more=m->i1!=0;
        if (m->s4) {
            yyjson_doc_free(TP.counts);
            TP.counts=yyjson_read(m->s4,strlen(m->s4),0);
        }
        clear_previews(cui_app_ui(app));
        yyjson_doc_free(TP.entries);
        TP.entries=yyjson_read(value,strlen(value),0);
    }
}

static void copy(cui_ctx *ui,const char *text) {
    if (kit_button(ui,"copy",TR(tools_copy),KIT_BUTTON_NEUTRAL,*text!=0)) {
        yc_tools_copy(text); tool_notice(TR(common_copied));
    }
}

static void decode(void) {
    if (!*TP.file) return;
    yc_msg *m=tool_cmd("transcribe",TP.file,TP.recorded_for_upload ? "whisperAPI" : NULL);
    m->ver=TP.record_version;
    TP.waiting=true;
    m->seq=++TP.seq;
    TP.notice[0]=0;
    yc_core_send(m);
}

static void voice(cui_ctx *ui) {
    if (TP.realtime) kit_text(ui,TP.remote,.medium=true);
    kit_text(ui,TP.realtime ? TR(tools_cloud_note) : TP.chatAudio ? TR(desk_chat_audio) : TP.upload ? TR(tools_upload_note) : TP.speech,.tone=KIT_TONE_MUTED,.fill=true);
    if (TP.waiting || TP.busy) {
        kit_text(ui,TR(tools_busy),.tone=KIT_TONE_MUTED);
        if (kit_button(ui,"cancel",TR(common_cancel),KIT_BUTTON_NEUTRAL,true)) {
            if (TP.busy) yc_core_send(tool_cmd("cancelDownload",NULL,NULL)); else tool_cancel();
        }
    } else if (!TP.ready && !TP.realtime && !TP.upload && !TP.apple) {
        bool whisper=!strcmp(TP.speech,"whisperLocal") || !strcmp(TP.speech,"whisperLocalLarge");
        if (!whisper && strcmp(TP.speech,"funASR") && strcmp(TP.speech,"senseVoiceSmall") && strcmp(TP.speech,"qwen3ASR"))
            kit_text(ui,TR(core_tools_engine),.fill=true,.tone=KIT_TONE_MUTED);
        else {
            kit_text(ui,whisper ? TR(desk_whisper_note) : TR(toolbox_runtime_note),.fill=true,.tone=KIT_TONE_MUTED);
            if (kit_button(ui,"prepare",TR(toolbox_download),KIT_BUTTON_PRIMARY,true))
                yc_core_send(tool_cmd("download",NULL,NULL));
        }
    } else {
        cui_row(ui,.gap=8,.align=CUI_ALIGN_CENTER) {
            if (kit_button(ui,"record",TR(tools_listen),KIT_BUTTON_PRIMARY,true)) {
                start_voice();
            }
            if (!TP.realtime && TP.recorded_for_upload==TP.upload && *TP.file && kit_button(ui,"retry",TR(tools_retry),KIT_BUTTON_GHOST,true)) decode();
        }
    }
    if (*TP.file && kit_link(ui,"reveal",TR(tools_reveal))) yc_tools_reveal(TP.file);
    if (kit_textarea(ui,"transcript",TP.source,sizeof TP.source,.framed=true,.height=168,.disabled=TP.streaming || TP.waiting)&CUI_CHANGED) {
        TP.delivered=false; TP.answer[0]=0;
    }
    if (*TP.answer) {
        kit_text(ui,TR(toolbox_voice_rewrite),.tone=KIT_TONE_MUTED);
        if (kit_textarea(ui,"polished",TP.answer,sizeof TP.answer,.framed=true,.height=110)&CUI_CHANGED) TP.delivered=false;
    }
    const char *output=*TP.answer ? TP.answer : TP.source;
    cui_row(ui,.gap=8) {
        copy(ui,output);
        if (TP.canInsert && kit_button(ui,"paste",TR(tools_paste),KIT_BUTTON_NEUTRAL,*output && !TP.recording && !TP.waiting)) {
            if (yc_tools_insert(output)) { TP.canInsert=false; tool_notice(TR(tools_inserted)); }
            else tool_notice(TR(core_tools_focus));
        }
        if (kit_button(ui,"draft",TR(toolbox_insert),KIT_BUTTON_TINTED,*output && !TP.delivered)) tool_draft(output,NULL);
        if (kit_button(ui,"note",TR(toolbox_save_note),KIT_BUTTON_GHOST,*TP.source!=0))
            yc_core_send(tool_cmd("newNote",output,NULL));
    }
}

static void waveform(cui_ctx *ui,cui_rect r,void *user) {
    for (int i=0;i<36;i++) {
        float h=3+fminf(1,TP.levels[i])*21;
        cui_draw_rect(ui,(cui_rect){r.x+r.w/2-89+5*i,r.y+(r.h-h)/2,3,h},CUI_CORNERS(1.5f),
                      ui_c(i>=32 ? ui_pal()->accent : ui_pal()->text));
    }
}
void tool_permission_help(cui_ctx *ui,const char *text) {
    cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER,.gap=8) {
        kit_text(ui,text,.fill=true,.tone=KIT_TONE_WARNING,.small=true);
        if (kit_link(ui,"access",TR(toolbox_permissions))) yc_core_send(tool_cmd("permissions",NULL,NULL));
    }
}
static void speech_panel(cui_ctx *ui,cui_app *app) {
    if (TP.compact!=TP.recording) {
        TP.compact=TP.recording;
        yc_tools_compact(cui_app_native_window(app),TP.compact ? 2 : 0,370,108);
    }
    if (!TP.recording) {
        cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=16,.pad_y=12,.gap=9,.bg=ui_c(ui_pal()->popup_bg),.glass=true) {
            cui_row(ui,.height=CUI_PX(27),.width=CUI_FILL,.align=CUI_ALIGN_CENTER) {
                cui_gap(ui,76);
                kit_badge(ui,TR(toolbox_voice),CUI_ICON_MIC);
                ui_drag_area(ui,"move-voice",CUI_FILL);
                if (kit_link(ui,"history",TR(toolbox_history))) yc_core_send(tool_cmd("history",NULL,NULL));
            }
            if (*TP.notice && TP.permissionNotice) tool_permission_help(ui,TP.notice);
            else if (*TP.notice) kit_text(ui,TP.notice,.fill=true,.tone=KIT_TONE_MUTED);
            cui_scroll(ui,.id="speech-controls",.width=CUI_FILL,.height=CUI_FILL,.gap=10) { voice(ui); }
        }
        return;
    }
    cui_request_wakeup(ui,.05f);
    memmove(TP.levels,TP.levels+1,35*sizeof(float));
    TP.levels[35]=TP.streaming ? TP.sample : yc_mic_level();
    TP.sample=0;
    int elapsed=(int)fmax(0,yc_now()-TP.voiceStart);
    char *duration=cui_frame_alloc(ui,32);
    yc_snprintf(duration,32,"%02d:%02d",elapsed/60,elapsed%60);
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=16,.pad_y=9,.gap=6,.bg=ui_c(ui_pal()->popup_bg),.glass=true) {
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(25),.align=CUI_ALIGN_CENTER,.gap=8) {
            kit_text(ui,duration,.mono=true,.medium=true);
            ui_drag_area(ui,"move-voice",CUI_FILL);
            if (kit_icon_button(ui,CUI_ICON_X,TR(common_cancel))) {
                TP.hold=TP.autoInsert=false;
                if (TP.streaming) tool_cancel();
                else { free(yc_mic_finish()); TP.holdStarted=TP.recording=false; }
            }
            if (kit_icon_button(ui,CUI_ICON_CHECK,TR(desk_stop_voice)) && TP.recording) { TP.hold=false; stop_voice(); }
        }
        kit_text(ui,TP.streaming && *TP.source ? TP.source : TP.editingSelection ? TR(desk_edit_selection) : TR(desk_talk),.fill=true,.nowrap=true,.center=true);
        cui_canvas(ui,"meter",CUI_FILL,CUI_PX(28),waveform,NULL,0);
    }
}

int tb_window(const char *name) {
    TP.name=name;
    if (!tool_is("notes") && !tool_is("clipboard") && !tool_is("translate") && !tool_is("capture") && !tool_is("voice") && !tool_is("record") && !tool_is("history")) return 2;
    const yc_link_impl *link=&YC_LINK_SOCKET;
    if (!link->start(yc_wake_ui)) return 1;
    yc_msg *h=yc_msg_new(CMD_HELLO);
    h->i1=YC_PROTO_VERSION; h->i2=(int)yc_self_pid();
    h->s2=yc_printf("tool:%s",name);
    link->send(h);
    yc_msg *held=NULL;
    if (!link->settle(&held)) {
        while (held) { yc_msg *next=held->next; yc_msg_free(held); held=next; }
        return 1;
    }
    bool overlay=tool_is("translate"), notes=tool_is("notes"), clips=tool_is("clipboard");
    bool books=notes || clips || tool_is("history");
    const char *probe=getenv("RCODE_SELFTEST") ? getenv("RCODE_PANEL_PROBE") : NULL;
    bool actions=probe && !strncmp(probe,"capture",7);
    unsigned shot_at=tool_is("capture") ? (actions ? 126 : 46) : 5;
    unsigned frames=0;
    cui_app *app=cui_app_create(&(cui_app_desc){.title=yc_host_name(),.width=notes ? 1320 : clips ? 1220 : tool_is("capture") ? 990 : tool_is("record") ? 755 : tool_is("voice") ? 530 : overlay ? 390 : 700,
        .height=notes ? 800 : clips ? 356 : tool_is("capture") ? 680 : overlay ? 140 : tool_is("record") ? 81 : tool_is("voice") ? 410 : 540,
        .custom_titlebar=!tool_is("history"),.titlebar_height=48,.titlebar_buttons_left=18,
        .min_width=notes ? 910 : tool_is("capture") ? 795 : tool_is("voice") ? 455 : tool_is("record") ? 690 : overlay ? 1 : 580,.min_height=notes ? 530 : tool_is("record") ? 78 : overlay ? 1 : 280,.nonactivating_panel=overlay || tool_is("capture") || tool_is("voice") || clips,.hidden=overlay || tool_is("capture") || clips || getenv("RCODE_SELFTEST")!=NULL,
        .theme=getenv("RCODE_SELFTEST") && getenv("RCODE_DARK") ? CUI_THEME_DARK : CUI_THEME_LIGHT,.follow_system_theme=!getenv("RCODE_SELFTEST"),.renderer=CUI_RENDERER_GPU,.app_id=yc_host_id()});
    if (!app) { link->stop(); return 1; }
    yc_host_icon();
    cui_ctx *ui=cui_app_ui(app);
    ui_look_install(ui);
    ui_fonts_install(ui);
    yc_wake_init(cui_app_native_window(app));
    if ((overlay || clips) && !getenv("RCODE_SELFTEST"))
        yc_tools_dismiss_outside(cui_app_native_window(app),dismiss_card);
    if (books) tool_list();
    for (;;) {
        if (!cui_app_frame(app)) {
            if (tool_is("record")) {
                double elapsed;
                int state=yc_movie_state(TP.file,sizeof TP.file,&elapsed);
                float progress;
                if (yc_movie_progress(TP.file,sizeof TP.file,&progress)==1) {
                    TP.closing=true; cui_app_keep_running(app); continue;
                }
                if (state>YC_MOVIE_IDLE && state<YC_MOVIE_SAVED) {
                    yc_movie_stop(); TP.closing=true; cui_app_keep_running(app); continue;
                }
            }
            if (tool_is("notes") && (TP.dirty || TP.waiting) && !TP.closing) {
                if (TP.waiting || (TP.edit && TP.saveAfter>0 && *TP.note)) {
                    TP.closeOnSave=true;
                    if (!TP.waiting) tool_save_note(false);
                } else tool_notice(TR(tools_dirty));
                cui_app_keep_running(app); continue;
            }
            break;
        }
        for (yc_msg *m=link->take_events(),*next;m;m=next) {
            next=m->next; apply(app,m); yc_msg_free(m);
        }
        look_frame(ui);
        ui_fonts_frame(ui);
        if (probe && TP.visible && !TP.waiting && (!tool_is("capture") || TP.texture || TP.frozen)) {
            if (tool_is("capture")) {
                if (frames==3) tool_shot("canvas");
                if (frames==13) tool_shot("capture-ready");
                if (frames>=5) tool_capture_probe(ui,frames-5,actions ? probe : NULL);
            }
            if (++frames==shot_at) tool_shot(TP.bar ? "selection" : TP.ocr ? "ocr" : TP.name);
            if (frames>shot_at+2) cui_app_quit(app);
            else cui_request_wakeup(ui,0.05f);
        }
        if (cui_key_pressed(ui,CUI_KEY_ESCAPE) && !TP.dirty && !(clips && tool_clip_escape()) &&
            !(tool_is("capture") && tool_capture_escape(ui))) cui_app_quit(app);
        if (books) tool_library(ui);
        else if (overlay) tool_translator(ui,app);
        else if (tool_is("voice")) speech_panel(ui,app);
        else if (tool_is("record")) tool_movie(ui,app);
        else tool_capture(ui,app);
        if (actions || frames==shot_at || (tool_is("capture") && (frames==4 || frames==14))) save_shot(ui,app);
    }
    if (TP.streaming) yc_online_stop();
    else if (TP.recording) free(yc_mic_finish());
    if (tool_is("record")) yc_player_close();
    link->send(yc_msg_new(CMD_BYE));
    link->stop();
    yyjson_doc_free(TP.entries);
    yyjson_doc_free(TP.counts);
    clear_previews(ui);
    free(TP.offsets);
    free(TP.other[0]); free(TP.other[1]);
    if (TP.frozen) tool_thaw(ui);
    free(TP.original);
    if (TP.texture) cui_image_destroy(ui,TP.texture);
    cui_app_destroy(app); ui_fonts_release();
    return 0;
}
