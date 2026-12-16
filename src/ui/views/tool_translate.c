/* 划词、图片和手动输入共用结果卡。只有手动输入或校对取字时才显示输入框。 */
#include "ui/views/toolpanel.h"
#include "ui/views/tool_languages.h"
#include <stdlib.h>

static bool zh(void) { return yc_tr_locale()==YC_TR_ZH_CN; }
static bool is_action(const char *name) { return !strcmp(TP.lastAction,name); }
static bool alternatives(void) {
    return TP.other[0] || TP.other[1] || TP.pending[1] || TP.pending[2];
}
static double copiedUntil;
static void copy(const char *s) {
    if (!s || !*s) return;
    yc_tools_copy(s);
    copiedUntil=yc_now()+1.3;
}
static void clear_result(void) {
    copiedUntil=0;
    tool_cancel();
    TP.lastAction[0]=TP.answer[0]=TP.notice[0]=0;
    TP.showOriginal=TP.showAlternates=TP.delivered=false;
}
void tool_card_open(cui_app *app,const char *mode,const char *source,int x,int y,int pid,const char *beside) {
    if (!yc_tools_card_begin(cui_app_native_window(app),"auto",x,y,pid,beside)) return;
    clear_result();
    /* 截图窗口与结果卡可以分别操作。单独划词时恢复原来的失焦收起行为。 */
    if (!TP.visible || TP.shotCard || beside) TP.holdOpen=beside!=NULL;
    TP.visible=true;
    TP.shotCard=beside!=NULL;
    TP.bar=!strcmp(mode,"selected");
    TP.ocr=!strcmp(mode,"ocr");
    TP.manualInput=!strcmp(mode,"input");
    TP.external=TP.canInsert=TP.manualTarget=false;
    TP.sourceLanguage=0; TP.detect=-1;
    yc_snprintf(TP.source,sizeof TP.source,"%s",source ? source : "");
    yc_snprintf(TP.target,sizeof TP.target,"%s",TP.primary);
    yc_tools_hold(TP.holdOpen && !TP.bar);
    if (TP.ocr && !getenv("YCODE_SELFTEST")) {
        TP.canInsert=yc_tools_remember(TP.exclude) && yc_tools_editable();
        if (TP.ocrCopy) yc_tools_copy(TP.source);
    }
    if (!strcmp(mode,"translate") && *TP.source) tool_process("translate");
}
static bool action(cui_ctx *ui,const char *label,const char *icon,bool enabled) {
    return cui_button(ui,label,.icon=icon,.size=CUI_SIZE_SM,.variant=CUI_BUTTON_GHOST,.disabled=!enabled);
}
static void bar(cui_ctx *ui,cui_app *app) {
    const char *actions[]={"translate","explain","polish","summary","copy"};
    const char *icons[]={CUI_ICON_GLOBE,CUI_ICON_MESSAGE_SQUARE,CUI_ICON_SPARKLES,CUI_ICON_ALIGN_LEFT,CUI_ICON_COPY};
    cui_row(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=6,.gap=2,.align=CUI_ALIGN_CENTER,.bg=ui_c(ui_pal()->popup_bg),.glass=true) {
        const char *order=tool_order(TP.order);
        for (int k=0;k<5;k++) {
            int i=order[k]-'0';
            if (!action(ui,yc_tr(tool_selection_titles[i]),icons[i],true)) continue;
            if (i==4) { copy(TP.source); cui_app_quit(app); }
            else {
                TP.bar=false;
                yc_tools_hold(TP.holdOpen);
                if (i==2 && !getenv("YCODE_SELFTEST") && yc_tools_remember(TP.exclude)) {
                    const char *selected=yc_tools_selection();
                    TP.external=selected && !strcmp(selected,TP.source) && yc_tools_editable();
                }
                tool_process(actions[i]);
                cui_request_wakeup(ui,0);
            }
        }
    }
}
static const char *language(int i) {
    static const char *const names[]={"简体中文","英语","日语","韩语","法语","德语","西班牙语","繁体中文","俄语","葡萄牙语","意大利语"};
    if (i<0 || i>=YC_LANGUAGES) return TR(desk_auto);
    return zh() ? names[i] : tool_languages[i];
}
static void direction(cui_ctx *ui,bool editing) {
    int from=TP.sourceLanguage ? TP.sourceLanguage-1 : TP.detect;
    int to=yc_language_index(TP.target);
    const char *labels[YC_LANGUAGES+1]={TR(desk_auto)};
    for (int i=0;i<YC_LANGUAGES;i++) labels[i+1]=language(i);
    if (cui_button(ui,language(from),.variant=CUI_BUTTON_GHOST,.size=CUI_SIZE_SM,.color=ui_c(ui_pal()->text_muted))) {
        int k=yc_tools_popup(labels,YC_LANGUAGES+1,TP.sourceLanguage);
        if (k>=0 && k!=TP.sourceLanguage) {
            TP.sourceLanguage=k;
            if (!editing) tool_process("translate");
        }
    }
    cui_icon(ui,CUI_ICON_ARROW_RIGHT,14,ui_c(ui_pal()->text_muted));
    int choice=-1;
    if (cui_button(ui,language(to),.icon_right=CUI_ICON_CHEVRON_DOWN,.size=CUI_SIZE_SM,.variant=CUI_BUTTON_GHOST))
        choice=yc_tools_popup(labels+1,YC_LANGUAGES,to);
    if (!cui_wants_keyboard(ui) && cui_shortcut(ui,0,CUI_KEY_TAB))
        choice=(to+1)%YC_LANGUAGES;
    if (choice>=0 && choice!=to) {
        TP.manualTarget=true;
        yc_snprintf(TP.target,sizeof TP.target,"%s",yc_languages[choice]);
        if (!editing) tool_process("translate");
    }
}
static void header(cui_ctx *ui,cui_app *app,bool editing) {
    bool backText=!editing && (TP.ocr || TP.manualInput);
    cui_row(ui,.width=CUI_FILL,.height=CUI_PX(27),.align=CUI_ALIGN_CENTER,.gap=2) {
        if (backText && kit_icon_button(ui,CUI_ICON_CHEVRON_LEFT,TR(quick_back))) clear_result();
        if (is_action("translate") || (editing && TP.manualInput)) direction(ui,editing);
        else {
            cui_gap(ui,7);
            const char *title=editing ? TR(quick_ocr) : is_action("explain") ? TR(tools_explain) :
                is_action("polish") ? TR(tools_polish) : is_action("tidy") ? TR(desk_ocr_tidy) : TR(tools_summary);
            kit_text(ui,title,.tone=KIT_TONE_MUTED);
        }
        ui_drag_area(ui,"card-move",CUI_FILL);
        if (TP.holdOpen && kit_icon_button(ui,CUI_ICON_BOOKMARK,TR(quick_unpin))) { TP.holdOpen=false; yc_tools_hold(false); }
        if (kit_icon_button(ui,CUI_ICON_X,TR(desk_close))) cui_app_quit(app);
    }
}
static void ask_ai(void) {
    char *s=*TP.answer ? yc_printf("%s\n\n%s",TP.source,TP.answer) : yc_strdup(TP.source);
    tool_draft(s,NULL);
    free(s);
}
static void menu(cui_app *app,bool editing,const char *value) {
    enum { ORIGINAL, COMPARE, SPEAK, NOTE, HOLD, TIDY, AGAIN, INSERT, COUNT };
    const char *items[COUNT]={
        !editing ? (TP.showOriginal ? TR(quick_hide_source) : TR(quick_show_source)) : NULL,
        alternatives() ? (TP.showAlternates ? TR(quick_hide_others) : TR(quick_show_others)) : NULL,
        *value ? TR(tools_speak) : NULL,*value ? TR(toolbox_save_note) : NULL,
        TP.holdOpen ? TR(quick_unpin) : TR(quick_pin),
        editing && TP.ocr && *value ? TR(desk_ocr_tidy) : NULL,
        TP.ocr ? TR(desk_ocr_again) : NULL,
        TP.ocr && TP.canInsert && *value && yc_tools_editable() ? TR(tools_paste) : NULL
    };
    switch (yc_tools_popup(items,COUNT,-1)) {
        case ORIGINAL: TP.showOriginal=!TP.showOriginal; break;
        case COMPARE: TP.showAlternates=!TP.showAlternates; break;
        case SPEAK: yc_tools_speak(value); break;
        case NOTE: yc_core_send(tool_cmd("newNote",value,TP.ocr ? "ocr" : NULL)); break;
        case HOLD: TP.holdOpen=!TP.holdOpen; yc_tools_hold(TP.holdOpen); break;
        case TIDY: tool_process("tidy"); break;
        case AGAIN:
            yc_core_send(tool_cmd("ocr",NULL,NULL));
            cui_app_quit(app);
            break;
        case INSERT:
            if (yc_tools_insert(value)) cui_app_quit(app);
            else { TP.canInsert=false; tool_notice(TR(core_tools_focus)); }
            break;
    }
}

/* 正文独立滚动，长文不把按钮挤到屏幕外。 */
static int body_height(const char *s) {
    int lines=1,units=0;
    for (const unsigned char *p=(const unsigned char *)s;*p && lines<11;p++) {
        if (*p=='\n') { ++lines; units=0; continue; }
        if ((*p&0xc0)==0x80) continue;
        units+=*p>=0xe0 ? 2 : 1;
        if (units>42) { lines++; units=1; }
    }
    return (lines<2 ? 2 : lines)*24;
}
static void comparison(cui_ctx *ui,int index) {
    const char *text=TP.other[index-1];
    if (!text && !TP.pending[index]) return;
    cui_push_id_int(ui,index);
    kit_separator(ui);
    cui_row(ui,.width=CUI_FILL,.height=CUI_PX(25),.align=CUI_ALIGN_CENTER,.gap=3) {
        kit_text(ui,index==1 ? TR(desk_local_result) : *TP.service ? TP.service : TR(toolbox_tr_account),.small=true,.tone=KIT_TONE_MUTED,.fill=true);
        if (!TP.pending[index] && kit_icon_button(ui,CUI_ICON_REFRESH_CW,TR(quick_retry))) TP.retry=index+1;
        if (!TP.pending[index] && !TP.failed[index] && kit_icon_button(ui,CUI_ICON_COPY,TR(tools_copy))) copy(text);
    }
    kit_text(ui,TP.pending[index] ? TR(tools_busy) : text,.fill=true,.anywhere=true,.tone=TP.failed[index] ? KIT_TONE_WARNING : KIT_TONE_TEXT);
    cui_pop_id(ui);
}
static void body(cui_ctx *ui,bool editing,int height) {
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=7) {
        if (editing) {
            if (cui_textarea(ui,"card-input",TP.source,sizeof TP.source,.width=CUI_FILL,.height=(float)height,.bare=true,
                .size=CUI_SIZE_LG,.placeholder=TR(tools_entry),.autofocus=TP.manualInput)&CUI_CHANGED) {
                TP.notice[0]=0; TP.delivered=false;
            }
        } else {
            cui_scroll(ui,.id="card-scroll",.width=CUI_FILL,.height=CUI_FILL,.gap=7) {
                if (TP.showOriginal) {
                    kit_text(ui,TP.source,.fill=true,.anywhere=true,.tone=KIT_TONE_MUTED);
                    kit_separator(ui);
                }
                if (TP.waiting) kit_text(ui,TR(tools_busy),.fill=true,.tone=KIT_TONE_MUTED);
                else if (TP.failed[0]) kit_text(ui,TP.notice,.tone=KIT_TONE_WARNING,.fill=true,.anywhere=true);
                else cui_text(ui,TP.answer,.size=16,.line_height=1.48f,.width=CUI_FILL,.break_anywhere=true);
                if (TP.showAlternates) { comparison(ui,1); comparison(ui,2); }
            }
        }
    }
}
static void footer(cui_ctx *ui,cui_app *app,bool editing) {
    const char *value=editing ? TP.source : TP.answer;
    cui_row(ui,.width=CUI_FILL,.height=CUI_PX(29),.gap=3,.align=CUI_ALIGN_CENTER) {
        if (TP.waiting) {
            cui_box(ui,.width=CUI_FILL) {}
            if (kit_link(ui,"cancel",TR(common_cancel))) {
                if (TP.ocr || TP.manualInput) clear_result();
                else cui_app_quit(app);
            }
        } else {
            bool ready=*value && !TP.failed[0];
            bool copied=copiedUntil>yc_now();
            if (copied) cui_request_wakeup(ui,(float)(copiedUntil-yc_now()));
            if (action(ui,TR(tools_copy),copied ? CUI_ICON_CHECK : CUI_ICON_COPY,ready) || (ready && !cui_wants_keyboard(ui) &&
                (cui_shortcut(ui,0,CUI_KEY_ENTER) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_1)))) {
                copy(value);
                cui_request_wakeup(ui,0);
            }
            if (editing) {
                if (action(ui,TR(tools_run),CUI_ICON_GLOBE,ready) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_ENTER) ||
                    (TP.ocr && !cui_wants_keyboard(ui) && cui_shortcut(ui,0,CUI_KEY_TAB))) tool_process("translate");
            } else if (ready && TP.external && is_action("polish")) {
                if (action(ui,TR(quick_replace),CUI_ICON_ARROW_LEFT,true)) {
                    if (yc_tools_editable()) yc_core_send(tool_cmd("replace",TP.answer,TP.source));
                    else tool_notice(TR(core_tools_focus));
                    TP.external=false;
                }
            } else if (action(ui,TP.failed[0] ? TR(tools_retry) : is_action("translate") ? TR(quick_retry) : TR(desk_regenerate),CUI_ICON_REFRESH_CW,true)) TP.retry=1;
            cui_box(ui,.width=CUI_FILL) {}
            if (cui_button(ui,TR(desk_ask_ai),.icon=CUI_ICON_ARROW_UP_RIGHT,.size=CUI_SIZE_SM,.variant=CUI_BUTTON_GHOST,
                .color=ui_c(ui_pal()->accent),.disabled=!ready || TP.delivered)) ask_ai();
            if (kit_icon_button(ui,CUI_ICON_ELLIPSIS,TR(common_more))) menu(app,editing,ready ? value : "");
        }
    }
}
void tool_translator(cui_ctx *ui,cui_app *app) {
    if (!TP.visible) return;
    bool editing=!*TP.lastAction && (TP.ocr || TP.manualInput);
    int h=body_height(editing ? TP.source : TP.failed[0] ? TP.notice : TP.answer)+92;
    if (TP.showOriginal) h+=body_height(TP.source)+12;
    if (TP.showAlternates) h+=128;
    if (*TP.notice && !TP.failed[0]) h+=24;
    if (h>388) h=388;
    yc_tools_card_resize(cui_app_native_window(app),TP.bar,TP.bar ? (zh()?352:460) : (zh()?390:428),TP.bar ? 40 : h);
    if (TP.bar) { bar(ui,app); return; }
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=9,.pad_y=10,.gap=7,.bg=ui_c(ui_pal()->popup_bg),.glass=true) {
        header(ui,app,editing);
        body(ui,editing,h-92-(*TP.notice && !TP.failed[0] ? 24 : 0));
        if (*TP.notice && !TP.failed[0]) cui_row(ui,.pad_x=7,.width=CUI_FILL) {
            kit_text(ui,TP.notice,.tone=KIT_TONE_MUTED,.small=true,.fill=true,.nowrap=true);
        }
        footer(ui,app,editing);
    }
    if (TP.retry) { copiedUntil=0; tool_retry(TP.retry-1); TP.retry=0; }
}

