/* 仅在环境与权限页可见时复查。弹窗、系统设置和拖放引导都由当前工作台发起。 */
#include "ui/ui_internal.h"
#include "ui/views/tool_permissions.h"
#include "os/tool_permissions.h"

static const struct { int title,summary; } rows[YC_PERM_COUNT]={
    [YC_PERM_MIC]={TR_toolbox_mic,TR_tool_perm_mic_help},
    [YC_PERM_SPEECH]={TR_tool_perm_speech,TR_tool_perm_speech_help},
    [YC_PERM_AX]={TR_toolbox_ax,TR_tool_perm_ax_help},
    [YC_PERM_SCREEN]={TR_tool_perm_screen,TR_tool_perm_screen_help},
    [YC_PERM_CAMERA]={TR_toolbox_camera,TR_tool_perm_camera_help},
    [YC_PERM_INPUT]={TR_toolbox_monitor,TR_tool_perm_input_help}
};
static yc_permission_state states[YC_PERM_COUNT];
static double last,refreshed;
static bool focused,failed;
static int requesting=-1;

bool ui_tool_permission_match(const char *query,bool (*match)(const char *,const char *)) {
    if (match(TR(settings_page_permissions),query) || match(TR(toolbox_permissions),query) || match(TR(tool_perm_request),query)) return true;
    for (int i=0;i<YC_PERM_COUNT;i++) if (match(yc_tr(rows[i].title),query)) return true;
    return false;
}

static void refresh(void) {
    bool rebind=false;
    for (int i=0;i<YC_PERM_COUNT;i++) {
        yc_permission_state state=yc_permission_read(i);
        if (last && (i==YC_PERM_AX || i==YC_PERM_INPUT) && states[i]!=state && state==YC_PERM_GRANTED)
            rebind=true;
        states[i]=state;
    }
    if (rebind) ui_cmd(CMD_TOOLBOX,0,0,"permissionChanged",NULL,0,0);
    last=yc_now();
}

static const char *badge(yc_permission_state status) {
    switch (status) {
        case YC_PERM_GRANTED: return TR(toolbox_allowed);
        case YC_PERM_DENIED: return TR(tool_perm_denied);
        case YC_PERM_RESTRICTED: return TR(tool_perm_limited);
        default: return TR(toolbox_pending);
    }
}

static void request(cui_ctx *ui,int i) {
    const char *title=yc_tr(rows[i].title);
    failed=!yc_permission_request(i,TRS(tool_perm_guide,TS("name",title)),TR(tool_perm_drag),TR(desk_close));
    requesting=yc_permission_pending();
    refresh();
    cui_request_wakeup(ui,0);
}

void ui_tool_selection_row(cui_ctx *ui,bool enabled,bool background) {
    static double checked;
    static bool trusted;
    double now=yc_now();
    if (!checked || now-checked>=1 || (!focused && cui_window_focused(ui))) {
        bool was=trusted;
        trusted=yc_permission_read(YC_PERM_AX)==YC_PERM_GRANTED;
        if (checked && !was && trusted) ui_cmd(CMD_TOOLBOX,0,0,"permissionChanged",NULL,0,0);
        checked=now;
    }
    focused=cui_window_focused(ui);
    cui_request_wakeup(ui,1);
    bool missing=enabled && background && !trusted;
    const char *detail=!background ? TR(tool_auto_paused) : missing ? TR(tool_auto_permission) : TR(tool_auto_description);
    kit_setting_begin_ex(ui,"toolbox.selection",TR(tool_auto_select),&(kit_setting_opts){.description=detail});
    if (missing && cui_button(ui,TR(tool_perm_request),.icon=CUI_ICON_UNLOCK,.size=CUI_SIZE_SM,
        .variant=CUI_BUTTON_PRIMARY,.disabled=yc_permission_pending()>=0)) request(ui,YC_PERM_AX);
    if (kit_switch(ui,"switch",enabled)) ui_pref_set_json("toolbox.selection",enabled ? "false" : "true");
    kit_setting_end(ui);
    if (missing && failed) kit_section_note(ui,TR(tool_perm_failed));
}

static void permission_row(cui_ctx *ui,int i) {
    bool granted=states[i]==YC_PERM_GRANTED, waiting=requesting==i;
    bool ask=states[i]==YC_PERM_ASK;
    const char *title=yc_tr(rows[i].title);
    cui_push_id_int(ui,i);
    cui_row(ui,.width=CUI_FILL,.pad_x=14,.pad_y=11,.align=CUI_ALIGN_CENTER,.gap=11) {
        cui_icon(ui,granted ? CUI_ICON_CIRCLE_CHECK : CUI_ICON_SHIELD,18,
                 ui_c(granted ? ui_pal()->git[YC_GIT_ADDED] : ui_pal()->warning));
        cui_column(ui,.width=CUI_FILL,.gap=4) {
            cui_row(ui,.width=CUI_FILL,.gap=8,.align=CUI_ALIGN_CENTER) {
                kit_text(ui,title,.medium=true,.nowrap=true);
                cui_badge(ui,waiting ? TR(tool_perm_wait) : badge(states[i]),.size=CUI_SIZE_SM,
                    .tone=waiting ? CUI_TONE_INFO : granted ? CUI_TONE_SUCCESS : CUI_TONE_WARNING);
            }
            kit_text(ui,yc_tr(rows[i].summary),.caption = true,.fill=true);
        }
        if (cui_button(ui,ask ? TR(tool_perm_request) : TR(tool_perm_open),.size=CUI_SIZE_SM,
            .icon=ask ? CUI_ICON_UNLOCK : CUI_ICON_EXTERNAL_LINK,
            .variant=ask ? CUI_BUTTON_PRIMARY : CUI_BUTTON_SECONDARY,.loading=waiting,.disabled=requesting>=0)) {
            request(ui,i);
        }
    }
    cui_pop_id(ui);
}

void ui_tool_permissions(cui_ctx *ui,bool appleSpeech) {
    bool active=cui_window_focused(ui);
    int pending=yc_permission_pending();
    double now=yc_now();
    if (!last || now-last>=1 || (active && !focused) || pending!=requesting) refresh();
    requesting=pending; focused=active;
    cui_request_wakeup(ui,pending>=0 ? .2f : 1);
    kit_section(ui,NULL) {
        kit_setting_begin_ex(ui,"access",TR(tool_perm_status),&(kit_setting_opts){.description=TR(tool_perm_subtitle)});
        if (cui_button(ui,TR(toolbox_refresh),.icon=CUI_ICON_REFRESH_CW,.size=CUI_SIZE_SM,
                       .disabled=pending>=0,.loading=now<refreshed)) {
            failed=false;
            refresh();
            refreshed=now+.35;
            cui_request_wakeup(ui,0);
        }
        if (now<refreshed) cui_request_wakeup(ui,(float)(refreshed-now));
        kit_setting_end(ui);
    }
    if (failed) kit_alert(ui,TR(tool_perm_failed),NULL,KIT_TONE_WARNING);
    for (int group=0;group<2;group++) {
        cui_gap(ui,13);
        kit_section(ui,group ? TR(tool_perm_optional) : TR(tool_perm_required)) {
            bool first=true;
            for (int i=0;i<YC_PERM_COUNT;i++) {
                bool required=i==YC_PERM_MIC || i==YC_PERM_AX || (i==YC_PERM_SPEECH && appleSpeech);
                if (required!=(group==0)) continue;
                if (!first) cui_box(ui,.width=CUI_FILL,.pad_x=14) { cui_separator(ui); }
                first=false;
                permission_row(ui,i);
            }
        }
    }
}
