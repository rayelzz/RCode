/* 设置侧栏按用户任务分组。页面编号仍供快捷入口、搜索和测试使用。 */
#include "ui/ui_internal.h"
#include "ui/tray/plugin_menu.h"
#include "proto/link.h"
#include "base/chat_languages.h"
#include "syntax/syntax.h"
#include "ui/res.h"
#include "os/autostart.h"
#include "os/daemon.h"
#include <cui/cui_app.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>
#include <ctype.h>
#include <math.h>

#ifndef YCODE_VERSION_TEXT   /* CMake sets it from the project's version */
#define YCODE_VERSION_TEXT "dev"
#endif

#define CARD_W 1040.0f
#define CARD_H 800.0f
#define NAV_W 240.0f            /* SETTINGS_NAV_W */
#define HEADER_H 52.0f          /* SETTINGS_HEADER */
#define BODY_PAD 20.0f          /* SETTINGS_PAD */
#define GROUP_GAP 16.0f         /* SETTINGS_GROUP_GAP */

enum { CTL_SWITCH, CTL_STEPPER, CTL_SEGMENTED, CTL_SELECT, CTL_FONT, CTL_LOGIN, CTL_THEME_CARDS, CTL_TEXT, CTL_SHELL, CTL_SYNTAX_FILES, CTL_TRANSLATE };   /* CTL_TRANSLATE: the reply translation's (a PREF_TEXT_TR_*) */   /* CTL_SYNTAX_FILES: the user's language files (Y4) */   /* CTL_SHELL: the terminal's shell (PREF_TEXT_TERM_SHELL) */   /* CTL_TEXT: pref is a PREF_TEXT_* */   /* CTL_LOGIN: the system's (os/autostart.h), no PREF */

typedef struct {
    int page, section;          /* SET_PAGE_*, the section's title (TR_*) */
    int label, desc;            /* TR_*; desc -1 none */
    int pref, control;          /* PREF_*, CTL_* */
} row_def;

static void text_row(cui_ctx *ui, const row_def *r);
static void shell_row(cui_ctx *ui, const row_def *r);
static void tr_row(cui_ctx *ui, const row_def *r);

static const row_def ROWS[] = {
    { SET_PAGE_GENERAL, TR_settings_group_language, TR_settings_language, -1, PREF_LANGUAGE, CTL_SELECT },
    { SET_PAGE_CHAT, TR_settings_group_chat, TR_settings_followup, TR_settings_followup_desc, PREF_FOLLOWUP, CTL_SEGMENTED },
    { SET_PAGE_NOTIFY, TR_settings_group_events, TR_settings_notify, TR_settings_notify_desc, PREF_NOTIFY, CTL_SWITCH },
    { SET_PAGE_NOTIFY, TR_settings_group_events, TR_settings_notify_failed, TR_settings_notify_failed_desc, PREF_NOTIFY_FAILED, CTL_SWITCH },
    { SET_PAGE_NOTIFY, TR_settings_group_events, TR_settings_notify_waiting, TR_settings_notify_waiting_desc, PREF_NOTIFY_WAITING, CTL_SWITCH },
    { SET_PAGE_CHAT, TR_settings_group_chat, TR_settings_density, TR_settings_density_desc, PREF_TOOL_DENSITY, CTL_SEGMENTED },
    { SET_PAGE_LIST, TR_settings_group_order, TR_settings_group_by, TR_settings_sync, PREF_GROUP, CTL_SEGMENTED },
    { SET_PAGE_LIST, TR_settings_group_order, TR_settings_sort_by, TR_settings_sync, PREF_SORT, CTL_SEGMENTED },
    { SET_PAGE_LIST, TR_settings_group_list_display, TR_settings_time, -1, PREF_TIME, CTL_SEGMENTED },
    { SET_PAGE_LIST, TR_settings_group_list_display, TR_settings_spacing, -1, PREF_LIST_DENSITY, CTL_SEGMENTED },
    { SET_PAGE_LIST, TR_settings_group_list_display, TR_settings_running_group, -1, PREF_RUNNING_GROUP, CTL_SWITCH },
    { SET_PAGE_LIST, TR_settings_confirm, TR_settings_archive_confirm, -1, PREF_CONFIRM_ARCHIVE, CTL_SWITCH },
    { SET_PAGE_GENERAL, TR_settings_group_startup, TR_settings_tray_icon, TR_settings_tray_icon_desc, PREF_TRAY_ICON, CTL_SWITCH },
    { SET_PAGE_GENERAL, TR_settings_group_startup, TR_settings_login, TR_settings_login_desc, -1, CTL_LOGIN },
    { SET_PAGE_ABOUT, TR_settings_group_updates, TR_settings_update_check, TR_settings_update_check_desc, PREF_UPDATE_CHECK, CTL_SWITCH },
    { SET_PAGE_ABOUT, TR_settings_group_updates, TR_settings_update_auto, TR_settings_update_auto_desc, PREF_UPDATE_AUTO, CTL_SWITCH },

    { SET_PAGE_TRANSLATION, TR_settings_group_tr_service, TR_settings_tr_agent, TR_settings_tr_agent_desc, PREF_TEXT_TR_AGENT, CTL_TRANSLATE },
    { SET_PAGE_TRANSLATION, TR_settings_group_tr_service, TR_settings_tr_model, TR_settings_tr_model_desc, PREF_TEXT_TR_MODEL, CTL_TRANSLATE },
    { SET_PAGE_TRANSLATION, TR_settings_group_tr_service, TR_settings_tr_effort, -1, PREF_TEXT_TR_EFFORT, CTL_TRANSLATE },
    { SET_PAGE_TRANSLATION, TR_settings_group_tr_language, TR_settings_tr_lang, TR_settings_tr_lang_desc, PREF_TEXT_TR_LANG, CTL_TRANSLATE },
    { SET_PAGE_TRANSLATION, TR_settings_group_tr_language, TR_settings_tr_send, TR_settings_tr_send_desc, PREF_TRANSLATE_SEND, CTL_SWITCH },
    { SET_PAGE_TRANSLATION, TR_settings_group_tr_language, TR_settings_tr_send_lang, TR_settings_tr_send_lang_desc, PREF_TEXT_TR_SEND_LANG, CTL_TRANSLATE },
    { SET_PAGE_ROLES, TR_settings_group_bots, TR_settings_bots, TR_settings_bots_desc, PREF_BOTS, CTL_SWITCH },   /* (12-10; above the roles) */
    { SET_PAGE_COLLAB, TR_settings_group_agent_tools, TR_settings_agent_tools, TR_settings_agent_tools_desc, PREF_AGENT_TOOLS, CTL_SWITCH },
    { SET_PAGE_COLLAB, TR_settings_group_agent_tools, TR_settings_named_no_ask, TR_settings_named_no_ask_desc, PREF_NAMED_NO_ASK, CTL_SWITCH },
    { SET_PAGE_COLLAB, TR_settings_group_agent_tools, TR_settings_started_at_once, TR_settings_started_at_once_desc, PREF_STARTED_AT_ONCE, CTL_STEPPER },
    { SET_PAGE_COLLAB, TR_settings_group_agent_tools, TR_settings_unattended_ask, TR_settings_unattended_ask_desc, PREF_UNATTENDED_ASK, CTL_STEPPER },
    { SET_PAGE_COLLAB, TR_settings_limits, TR_settings_run_turns, TR_settings_run_turns_desc, PREF_RUN_TURNS, CTL_STEPPER },
    { SET_PAGE_COLLAB, TR_settings_limits, TR_settings_run_minutes, TR_settings_run_minutes_desc, PREF_RUN_MINUTES, CTL_STEPPER },
    { SET_PAGE_COLLAB, TR_settings_limits, TR_settings_run_tokens, TR_settings_run_tokens_desc, PREF_RUN_TOKENS_K, CTL_STEPPER },
    { SET_PAGE_APPEARANCE, TR_settings_group_theme, TR_settings_theme, -1, PREF_THEME, CTL_THEME_CARDS },
    { SET_PAGE_APPEARANCE, TR_settings_group_typography, TR_settings_ui_size, -1, PREF_UI_SIZE, CTL_STEPPER },
    { SET_PAGE_APPEARANCE, TR_settings_group_typography, TR_settings_message_size, -1, PREF_MESSAGE_SIZE, CTL_STEPPER },
    { SET_PAGE_APPEARANCE, TR_settings_group_typography, TR_settings_editor_size, -1, PREF_CODE_SIZE, CTL_STEPPER },
    { SET_PAGE_APPEARANCE, TR_settings_group_typography, TR_settings_terminal_size, -1, PREF_TERM_SIZE, CTL_STEPPER },
    { SET_PAGE_APPEARANCE, TR_settings_group_typography, TR_settings_editor_font, TR_settings_editor_font_desc, PREF_CODE_FONT, CTL_FONT },
    { SET_PAGE_APPEARANCE, TR_settings_group_layout, TR_settings_dock, TR_settings_dock_desc, PREF_DOCK_POSITION, CTL_SEGMENTED },
    { SET_PAGE_APPEARANCE, TR_settings_group_layout, TR_settings_dock_tiles, TR_settings_dock_tiles_desc, PREF_DOCK_TILES, CTL_SEGMENTED },
    { SET_PAGE_APPEARANCE, TR_settings_group_interface, TR_settings_zoom, TR_settings_zoom_desc, PREF_UI_ZOOM, CTL_SELECT },
    { SET_PAGE_APPEARANCE, TR_settings_group_interface, TR_settings_visual_width, TR_settings_visual_width_desc, PREF_HTML_WIDTH, CTL_SEGMENTED },
    { SET_PAGE_APPEARANCE, TR_settings_group_interface, TR_settings_animations, TR_settings_animations_desc, PREF_ANIMATIONS, CTL_SWITCH },
    { SET_PAGE_APPEARANCE, TR_settings_group_interface, TR_settings_winter, TR_settings_winter_desc, PREF_WINTER, CTL_SWITCH },
    { SET_PAGE_APPEARANCE, TR_settings_group_interface, TR_settings_winter_decor, -1, PREF_WINTER_DECOR, CTL_SEGMENTED },
    { SET_PAGE_APPEARANCE, TR_settings_group_interface, TR_settings_winter_feedback, -1, PREF_WINTER_FEEDBACK, CTL_SEGMENTED },
#ifdef __APPLE__
    { SET_PAGE_APPEARANCE, TR_settings_group_interface, TR_settings_winter_desktop, TR_settings_winter_desktop_desc, PREF_WINTER_DESKTOP, CTL_SWITCH },
#endif
    { SET_PAGE_EDITOR, TR_settings_group_display, TR_settings_sticky_scroll, TR_settings_sticky_scroll_desc, PREF_STICKY, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_display, TR_settings_inline_blame, TR_settings_inline_blame_desc, PREF_INLINE_BLAME, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_typing, TR_settings_suggest, TR_settings_suggest_desc, PREF_SUGGEST, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_typing, TR_settings_word_complete, TR_settings_word_complete_desc, PREF_WORD_COMPLETE, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_typing, TR_settings_auto_close, TR_settings_auto_close_desc, PREF_AUTO_CLOSE, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_typing, TR_settings_continue_comments, TR_settings_continue_comments_desc, PREF_CONTINUE_COMMENTS, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_problems, TR_settings_problems, TR_settings_problems_desc, PREF_PROBLEMS, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_problems, TR_settings_problem_tools, TR_settings_problem_tools_desc, PREF_PROBLEM_TOOLS, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_problems, TR_settings_problem_hints, TR_settings_problem_hints_desc, PREF_PROBLEM_HINTS, CTL_SWITCH },
    { SET_PAGE_EDITOR, TR_settings_group_syntax, TR_settings_syntax_files, TR_settings_syntax_files_desc, -1, CTL_SYNTAX_FILES },
    { SET_PAGE_FILES, TR_settings_group_opening, TR_settings_preview_tabs, TR_settings_preview_tabs_desc, PREF_PREVIEW_TABS, CTL_SWITCH },
    { SET_PAGE_FILES, TR_settings_group_opening, TR_settings_md_mode, TR_settings_md_mode_desc, PREF_MD_MODE, CTL_SEGMENTED },
    { SET_PAGE_FILES, TR_settings_group_opening, TR_settings_net_images, TR_settings_net_images_desc, PREF_NET_IMAGES, CTL_SWITCH },
    { SET_PAGE_TERMINAL, TR_settings_group_font, TR_settings_terminal_font, TR_settings_terminal_font_desc, PREF_TERM_FONT, CTL_FONT },
    { SET_PAGE_TERMINAL, TR_settings_group_shell, TR_settings_term_shell, TR_settings_term_shell_desc, PREF_TEXT_TERM_SHELL, CTL_SHELL },
    { SET_PAGE_TERMINAL, TR_settings_group_layout, TR_settings_term_place, TR_settings_term_place_desc, PREF_TERM_PLACE, CTL_SEGMENTED },
    { SET_PAGE_TERMINAL, TR_settings_group_programs, TR_settings_term_notify, TR_settings_term_notify_desc, PREF_TERM_NOTIFY, CTL_SWITCH },
    { SET_PAGE_GIT, TR_settings_group_diff, TR_settings_diff_view, -1, PREF_DIFF_INLINE, CTL_SEGMENTED },
    { SET_PAGE_GIT, TR_settings_group_worktrees, TR_settings_wt_start, TR_settings_wt_start_desc, PREF_WT_START, CTL_SEGMENTED },
    { SET_PAGE_GIT, TR_settings_group_worktrees, TR_settings_wt_clean, TR_settings_wt_clean_desc, PREF_WT_CLEAN_DAYS, CTL_STEPPER },
    { SET_PAGE_GIT, TR_settings_group_worktrees, TR_settings_wt_location, TR_settings_wt_location_desc, PREF_TEXT_WT_LOCATION, CTL_TEXT },
    { SET_PAGE_GIT, TR_settings_group_worktrees, TR_settings_wt_prefix, TR_settings_wt_prefix_desc, PREF_TEXT_WT_PREFIX, CTL_TEXT },
};
#define NROWS ((int)(sizeof ROWS / sizeof ROWS[0]))

/* 分区只做标题，不参与导航。同一入口的相关内容在右侧连续显示。 */
static const struct { int group, page, title; const char *icon; int extra; } NAV[] = {
    { TR_settings_preferences, SET_PAGE_GENERAL, TR_settings_page_general, CUI_ICON_SLIDERS_HORIZONTAL, -1 },
    { TR_settings_preferences, SET_PAGE_APPEARANCE, TR_settings_page_appearance, CUI_ICON_PALETTE, -1 },
    { TR_settings_preferences, SET_PAGE_NOTIFY, TR_settings_notifications, CUI_ICON_BELL, -1 },
    { TR_settings_preferences, SET_PAGE_PLUGINS, TR_settings_page_plugins, CUI_ICON_PACKAGE, -1 },
#ifdef _WIN32
    { TR_settings_preferences, SET_PAGE_TOOLBOX, TR_toolbox_name, CUI_ICON_BRIEFCASE, -1 },
#endif
    { TR_settings_preferences, SET_PAGE_KEYS, TR_toolbox_app_keys, CUI_ICON_KEYBOARD, -1 },

    { TR_settings_chat, SET_PAGE_CHAT, TR_settings_chat_page, CUI_ICON_MESSAGE_SQUARE, -1 },
    { TR_settings_chat, SET_PAGE_LIST, TR_settings_list, CUI_ICON_LIST, -1 },
    { TR_settings_chat, SET_PAGE_TRANSLATION, TR_settings_group_translation, CUI_ICON_GLOBE, -1 },

    { TR_settings_intelligence, SET_PAGE_MODELS, TR_settings_models, CUI_ICON_SPARKLES, SET_PAGE_ACCOUNTS },
    { TR_settings_intelligence, SET_PAGE_AGENTS, TR_settings_clients, CUI_ICON_TERMINAL, -1 },
    { TR_settings_intelligence, SET_PAGE_ROLES, TR_settings_page_roles, CUI_ICON_USERS, -1 },
    { TR_settings_intelligence, SET_PAGE_SKILLS, TR_settings_page_skills, CUI_ICON_LAYERS, -1 },
    { TR_settings_intelligence, SET_PAGE_MCP, TR_settings_page_mcp, CUI_ICON_SERVER, -1 },
    { TR_settings_intelligence, SET_PAGE_COLLAB, TR_settings_group_agent_tools, CUI_ICON_LIST_CHECKS, -1 },

    { TR_settings_development, SET_PAGE_EDITOR, TR_settings_page_editor, CUI_ICON_CODE, -1 },
    { TR_settings_development, SET_PAGE_FILES, TR_settings_page_files, CUI_ICON_FOLDER, -1 },
    { TR_settings_development, SET_PAGE_GIT, TR_settings_git_worktrees, CUI_ICON_GIT_BRANCH, SET_PAGE_STORAGE },
    { TR_settings_development, SET_PAGE_TERMINAL, TR_settings_page_terminal, CUI_ICON_SQUARE_TERMINAL, -1 },

    { TR_settings_system, SET_PAGE_ENV, TR_settings_environment, CUI_ICON_SHIELD, SET_PAGE_PERMISSIONS },
    { TR_settings_system, SET_PAGE_ABOUT, TR_settings_updates_about, CUI_ICON_INFO, -1 },
};
#define NNAV ((int)(sizeof NAV / sizeof NAV[0]))

static int nav_of(int page) {
    for (int n=0;n<NNAV;n++) if (NAV[n].page==page || NAV[n].extra==page) return n;
    return 0;
}

static bool nav_off(int n) { return NAV[n].page==SET_PAGE_TOOLBOX && !ui_toolbox_on(); }

static const char *nav_title(int n) {
    return yc_tr(NAV[n].page==SET_PAGE_ROLES && !ui_bots_on() ? TR_settings_page_roles_plain : NAV[n].title);
}

static struct {
    bool open;
    int page;
    char panel[160];            /* SET_PAGE_PANEL: whose it is ("owner/name#panel") */
    bool reveal;
    char query[128];
    bool focus_search;          /* the search field takes the keyboard next frame */
    int rows_built;             /* self test */
    float jump, overflow;       /* self test: the body to scroll to (<0 none), its content wider than its view by */
} V;

void ui_settings_open(int page) {
    if (page == SET_PAGE_USAGE || page == SET_PAGE_PANEL) { V.page=page; V.query[0]=0; }
    else if (page >= 0 && page < SET_PAGES) {
        V.query[0]=0;
        V.page = NAV[nav_off(nav_of(page)) ? nav_of(SET_PAGE_PLUGINS) : nav_of(page)].page;
    }
    else if (V.page==SET_PAGE_USAGE) V.page=SET_PAGE_GENERAL;
    if (!V.open) { V.query[0] = 0; V.focus_search = true; }
    V.reveal = true;
    V.open = true;
}

void ui_settings_open_panel(const char *path) {
    yc_snprintf(V.panel, sizeof V.panel, "%s", path);
    ui_settings_open(SET_PAGE_PANEL);
}

bool ui_settings_shown(void) { return V.open; }
int ui_settings_test_rows(void) { return V.rows_built; }
void ui_settings_test_scroll(float y) { V.jump = y; }
float ui_settings_test_overflow(void) { return V.overflow; }
void ui_settings_test_search(const char *q) { yc_snprintf(V.query, sizeof V.query, "%s", q ? q : ""); }
void ui_settings_close(void) {
    V.open=false;
}
void ui_settings_test_close(void) { ui_settings_close(); }

/* ---- the choices' labels, in the current language ---- */

static int choice_labels(int pref, const char **out) {
    switch (pref) {
    case PREF_GROUP:
        out[0]=TR(settings_by_project); out[1]=TR(settings_by_recent); return 2;
    case PREF_SORT:
        out[0]=TR(settings_activity); out[1]=TR(settings_created); out[2]=TR(settings_by_name); return 3;
    case PREF_TIME:
        out[0]=TR(settings_relative); out[1]=TR(settings_exact); out[2]=TR(settings_hidden); return 3;
    case PREF_LIST_DENSITY:
        out[0]=TR(settings_tight); out[1]=TR(settings_normal); out[2]=TR(settings_loose); return 3;
    case PREF_DIFF_INLINE:
        out[0]=TR(settings_split); out[1]=TR(settings_unified); return 2;
    case PREF_LANGUAGE:
        out[0] = TR(settings_language_auto);
        out[1] = yc_tr_native_name(YC_TR_EN_US);
        out[2] = yc_tr_native_name(YC_TR_ZH_CN);
        return 3;
    case PREF_HTML_WIDTH:
        out[0] = TR(settings_visual_chat);
        out[1] = TR(settings_visual_wide);
        out[2] = TR(settings_visual_full);
        return 3;
    case PREF_TOOL_DENSITY:
        out[0] = TR(settings_density_all);
        out[1] = TR(settings_density_failed);
        out[2] = TR(settings_density_none);
        return 3;
    case PREF_MD_MODE:
        out[0] = TR(settings_md_mode_source);
        out[1] = TR(settings_md_mode_split);
        out[2] = TR(settings_md_mode_preview);
        return 3;
    case PREF_UI_ZOOM: {   /* "110%": numbers, the same in every language */
        static char pct[UI_ZOOMS][8];
        for (int i = 0; i < UI_ZOOMS; i++) { yc_snprintf(pct[i], sizeof pct[i], "%d%%", ui_zoom_percent(i)); out[i] = pct[i]; }
        return UI_ZOOMS;
    }
    case PREF_WT_START:
        out[0] = TR(settings_wt_start_head);
        out[1] = TR(settings_wt_start_remote);
        return 2;
    case PREF_FOLLOWUP:
        out[0] = TR(settings_followup_queue);
        out[1] = TR(settings_followup_steer);
        return 2;
    case PREF_TERM_PLACE:
        out[0] = TR(settings_term_place_panel);
        out[1] = TR(settings_term_place_bottom);
        return 2;
    case PREF_DOCK_POSITION:
        out[0] = TR(settings_dock_side);
        out[1] = TR(settings_dock_bottom);
        out[2] = TR(settings_dock_composer);
        out[3] = TR(settings_dock_top);
        return 4;
    case PREF_WINTER_DECOR:
        out[0] = TR(settings_dock_off);
        out[1] = TR(settings_winter_still);
        out[2] = TR(settings_winter_light);
        out[3] = TR(settings_winter_heavy);
        return 4;
    case PREF_WINTER_FEEDBACK:
        out[0] = TR(settings_dock_off);
        out[1] = TR(settings_winter_effects);
        out[2] = TR(settings_winter_penguin);
        return 3;
    case PREF_DOCK_TILES:
        out[0] = TR(settings_dock_tiles_solid);
        out[1] = TR(settings_dock_tiles_plain);
        out[2] = TR(settings_dock_tiles_gradient);
        out[3] = TR(settings_dock_tiles_glass);
        return 4;
    }
    return 0;
}

/* ---- a font: picked from the families installed here (fontlist.c), searched by name ---- */

#define FONT_FIELD_W 260.0f
#define FONT_ROWS 12         /* the list's height in rows; more scroll */
#define FONT_MENU_ROW 24.0f  /* the menu look's row (look.c) */

static struct { char query[64]; int open_pref; double since; } FP = { "", -1, 0 };
static struct { int pref; char family[128]; bool pick; int menu_pref; int menu; char query[64]; int rows; } font_test = { .menu_pref = -1 };   /* self test */

/* self test: that font's menu opened (query NULL: closed), the query typed once it is; rows built last frame */
void ui_settings_test_font_menu(int pref, const char *query) {
    font_test.menu_pref = pref;
    font_test.menu = query ? 1 : 2;
    yc_snprintf(font_test.query, sizeof font_test.query, "%s", query ? query : "");
}
int ui_settings_test_font_rows(void) { return font_test.rows; }

void ui_settings_test_font(int pref, const char *family) {
    font_test.pref = pref;
    yc_snprintf(font_test.family, sizeof font_test.family, "%s", family ? family : "");
    font_test.pick = true;
}

static bool font_matches(const char *s, const char *q) {
    if (!q[0]) return true;
    for (; *s; s++) {
        size_t i = 0;
        while (q[i] && s[i] && tolower((unsigned char)s[i]) == tolower((unsigned char)q[i])) i++;
        if (!q[i]) return true;
    }
    return false;
}

/* what the field says: the family, or the default, and why it is not in use when it is not */
static void font_label(int pref, char *out, size_t cap) {
    const ui_font_pref *f = ui_pref_font(pref);
    int slot = pref == PREF_TERM_FONT ? UI_FONT_TERM : UI_FONT_CODE;
    if (!f->family[0]) {
        const char *def = ui_fonts_default_family();
        if (slot == UI_FONT_TERM) yc_snprintf(out, cap, "%s", TR(settings_font_follow_editor));
        else if (def[0]) TRF(out, cap, settings_font_default, TS("name", def));
        else yc_snprintf(out, cap, "%s", TR(settings_font_default_plain));
        return;
    }
    switch (ui_fonts_status(slot)) {
    case UI_FONT_MISSING: TRF(out, cap, settings_font_missing, TS("name", f->family)); break;
    case UI_FONT_FULL: TRF(out, cap, settings_font_later, TS("name", f->family)); break;
    case UI_FONT_PENDING: TRF(out, cap, settings_font_finding, TS("name", f->family)); break;
    default: yc_snprintf(out, cap, "%s", f->family);
    }
}

/* the menu: a search field, the default, then the monospaced families and the others, each under its
 * label; only the rows in view are built (a Mac has several hundred families) */
static void font_menu(cui_ctx *ui, int pref, bool opened) {
    const ui_font_pref *cur = ui_pref_font(pref);
    if (opened) { FP.query[0] = 0; FP.since = cui_time(ui); ui_font_families_scan(); }
    else if (font_test.query[0]) { yc_snprintf(FP.query, sizeof FP.query, "%s", font_test.query); font_test.query[0] = 0; }
    cui_box(ui, .width = CUI_FILL, .pad_left = 4, .pad_right = 4, .pad_bottom = 4) {
        kit_search_field(ui, "font-search", FP.query, sizeof FP.query, TR(settings_font_search), true, NULL);
    }
    int n = 0;
    bool busy = false;
    const ui_font_family *fam = ui_font_families(&n, &busy);
    if (!fam) {   /* the first scan: rows of skeleton, the default still there to pick */
        if (kit_menu_item(ui, pref == PREF_TERM_FONT ? TR(settings_font_follow_editor) : TR(settings_font_default_plain), .checked = !cur->family[0]))
            ui_pref_set_font(pref, NULL, NULL, 0);
        kit_skeleton(ui, "font-skeleton", 6, FONT_MENU_ROW, 8, FP.since);
        cui_request_wakeup(ui, 0.1f);
        return;
    }
    /* the rows: -1 the default, -2 the monospaced label, -3 the others' label, i >= 0 family i */
    int *rows = cui_frame_alloc(ui, sizeof *rows * (size_t)(n + 3));
    int nr = 0, at = -1, nmono = 0, nother = 0;
    if (!FP.query[0]) rows[nr++] = -1;
    for (int i = 0; i < n; i++) if (fam[i].mono && font_matches(fam[i].name, FP.query)) nmono++;
    for (int i = 0; i < n; i++) if (!fam[i].mono && font_matches(fam[i].name, FP.query)) nother++;
    for (int pass = 0; pass < 2; pass++) {
        if (!(pass ? nother : nmono)) continue;
        rows[nr++] = pass ? -3 : -2;
        for (int i = 0; i < n; i++) {
            if (fam[i].mono == (pass != 0) || !font_matches(fam[i].name, FP.query)) continue;
            if (!strcmp(fam[i].name, cur->family)) at = nr;
            rows[nr++] = i;
        }
    }
    if (!cur->family[0] && !FP.query[0]) at = 0;
    if (nr == 0) { kit_menu_item(ui, TR(settings_font_none), .disabled = true); return; }
    int shown = nr < FONT_ROWS ? nr : FONT_ROWS, first = 0, last = 0;
    if (opened && at >= shown) cui_scroll_jump(ui, "font-list", (float)(at - shown / 2) * FONT_MENU_ROW);   /* the chosen one in view */
    kit_menu_keep_check_column(ui);
    cui_virtual_list(ui, "font-list", nr, FONT_MENU_ROW, CUI_PX((float)shown * FONT_MENU_ROW), &first, &last) {
        font_test.rows = last - first;
        for (int r = first; r < last; r++) {
            int k = rows[r];
            cui_push_id_int(ui, r);
            cui_box(ui, .width = CUI_FILL, .height = CUI_PX(FONT_MENU_ROW)) {
                if (k == -1) {
                    char label[192];
                    yc_snprintf(label, sizeof label, "%s", "");
                    if (pref == PREF_TERM_FONT) yc_snprintf(label, sizeof label, "%s", TR(settings_font_follow_editor));
                    else if (ui_fonts_default_family()[0]) TRF(label, sizeof label, settings_font_default, TS("name", ui_fonts_default_family()));
                    else yc_snprintf(label, sizeof label, "%s", TR(settings_font_default_plain));
                    if (kit_menu_item(ui, label, .checked = !cur->family[0])) ui_pref_set_font(pref, NULL, NULL, 0);
                } else if (k == -2) kit_menu_label(ui, TR(settings_font_mono));
                else if (k == -3) kit_menu_label(ui, TR(settings_font_other));
                else if (kit_menu_item(ui, fam[k].name, .checked = !strcmp(fam[k].name, cur->family)))
                    ui_pref_set_font(pref, fam[k].name, fam[k].path, fam[k].face);
            }
            cui_pop_id(ui);
        }
    }
}

static void font_control(cui_ctx *ui, int pref) {
    if (font_test.pick && font_test.pref == pref) {   /* self test */
        const ui_font_family *f = ui_font_family_find(font_test.family);
        if (!font_test.family[0]) ui_pref_set_font(pref, NULL, NULL, 0);
        else if (f) ui_pref_set_font(pref, f->name, f->path, f->face);
        font_test.pick = false;
    }
    char label[192];
    font_label(pref, label, sizeof label);
    char id[24];
    yc_snprintf(id, sizeof id, "font-%d", pref);
    cui_box(ui, .width = CUI_PX(FONT_FIELD_W)) {
        if (font_test.menu && font_test.menu_pref == pref) {   /* self test */
            char mid[40];
            yc_snprintf(mid, sizeof mid, "%s-menu", id);
            if (font_test.menu == 1) cui_popover_open(ui, mid);
            else cui_popover_close(ui, mid);
            font_test.menu = 0;
        }
        bool open = false;
        kit_select_field(ui, id, label) {
            open = true;
            font_menu(ui, pref, FP.open_pref != pref);
            FP.open_pref = pref;
        }
        if (!open && FP.open_pref == pref) FP.open_pref = -1;
    }
}

/* ---- a row ---- */

/* start at login: the system's state is the truth, read when the settings come into view (a file under HOME: not each
 * frame), set at once when switched (docs/design/product/tray-resident.md) */
static void login_row(cui_ctx *ui, const row_def *r) {
    static bool on;
    static unsigned long seen;
    unsigned long f = cui_frame_count(ui);
    if (f - seen > 2) on = yc_autostart_get(NULL);
    seen = f;
    kit_setting_begin_ex(ui, "set-login", yc_tr(r->label), &(kit_setting_opts){ .description = yc_tr(r->desc) });
    if (kit_switch(ui, "switch", on)) {
        char *self = yc_self_exe();   /* `ycode --core`: the core and its tray, no window */
        if (self && yc_autostart_set(!on, self)) on = !on;
        free(self);
    }
    kit_setting_end(ui);
}

/* Y4: what became of a language file, in the person's language */
static void syntax_file_says(const yc_syn_file_result *f, char *out, size_t cap) {
    yc_targ id = TS("id", f->id), field = TS("field", f->field), value = TS("value", f->value);
    switch (f->code) {
    case YC_SYNF_OK: if (f->changed_builtin) TRF(out, cap, syntax_ok_builtin, id); else TRF(out, cap, syntax_ok, id); break;
    case YC_SYNF_TOO_LARGE: TRF(out, cap, syntax_too_large); break;
    case YC_SYNF_JSON: TRF(out, cap, syntax_json, TN("line", f->line), value); break;
    case YC_SYNF_ID: TRF(out, cap, syntax_id); break;
    case YC_SYNF_UNKNOWN_KEY: if (f->field[0]) TRF(out, cap, syntax_unknown_key_in, field, value); else TRF(out, cap, syntax_unknown_key, value); break;
    case YC_SYNF_TYPE: TRF(out, cap, syntax_type, field); break;
    case YC_SYNF_LOCKED: TRF(out, cap, syntax_locked, field); break;
    case YC_SYNF_TOO_MANY: TRF(out, cap, syntax_too_many, field); break;
    case YC_SYNF_TOO_LONG: TRF(out, cap, syntax_too_long, field, value); break;
    case YC_SYNF_EMPTY: TRF(out, cap, syntax_empty, field); break;
    case YC_SYNF_WORD: TRF(out, cap, syntax_word, field, value); break;
    case YC_SYNF_BASE: TRF(out, cap, syntax_base, value); break;
    case YC_SYNF_CLASH: TRF(out, cap, syntax_clash, value); break;
    case YC_SYNF_MERGE: TRF(out, cap, syntax_merge, value); break;
    case YC_SYNF_DUP: TRF(out, cap, syntax_dup, id); break;
    case YC_SYNF_FULL: TRF(out, cap, syntax_full); break;
    default: TRF(out, cap, syntax_value, field, value); break;
    }
}

static void syntax_files_row(cui_ctx *ui, const row_def *r) {
    kit_setting_begin_ex(ui, "set-syntax-files", yc_tr(r->label), &(kit_setting_opts){ .description = yc_tr(r->desc) });
    cui_row(ui, .gap = 12, .align = CUI_ALIGN_CENTER) {
        if (kit_link(ui, "syntax-open", TR(settings_look_open))) ui_cmd(CMD_SYNTAX, 0, 0, NULL, NULL, YC_SYNTAX_REVEAL, 0);
        if (kit_link(ui, "syntax-new", TR(settings_syntax_new))) ui_cmd(CMD_SYNTAX, 0, 0, NULL, NULL, YC_SYNTAX_NEW, 0);
    }
    kit_setting_end(ui);
    const yc_syn_file_result *files;
    int n = ui_syntax_files(&files);
    for (int i = 0; i < n; i++) {   /* each file: the language it made, or why not */
        cui_push_id_int(ui, i);
        cui_box(ui, .width = CUI_FILL, .pad_x = 16, .pad_y = 2) {
            char says[300], line[420];
            syntax_file_says(&files[i], says, sizeof says);
            yc_snprintf(line, sizeof line, "%s: %s", files[i].file, says);
            kit_text(ui, line, .small = true, .tone = files[i].code == YC_SYNF_OK ? KIT_TONE_DIM : KIT_TONE_WARNING, .fill = true);
        }
        cui_pop_id(ui);
    }
    if (ui_syntax_more()) cui_box(ui, .width = CUI_FILL, .pad_x = 16, .pad_y = 2) { kit_text(ui, TRS(settings_syntax_more, TN("n", ui_syntax_more())), .caption = true, .fill = true); }
}

/* the built-in languages, then those plugins bring (userlang.c) */
static void language_select(cui_ctx *ui) {
    const char *labels[3 + 32], *tags[32], *want = ui_pref_text(PREF_TEXT_LANGUAGE_PACK);
    int n = choice_labels(PREF_LANGUAGE, labels), own = n, v = ui_pref(PREF_LANGUAGE), packs = ui_langs(-1, NULL, NULL);
    for (int i = 0; i < packs && i < 32; i++) {
        ui_langs(i, &tags[i], &labels[own + i]);
        if (!strcmp(tags[i], want)) v = own + i;
        n++;
    }
    if (!kit_select(ui, "select", labels, n, &v, 160)) return;
    ui_pref_set_text(PREF_TEXT_LANGUAGE_PACK, v < own ? NULL : tags[v - own]);
    if (v < own) ui_pref_set(PREF_LANGUAGE, v);
}

static void build_row(cui_ctx *ui, int i) {
    const row_def *r = &ROWS[i];
    if (r->control == CTL_LOGIN) { login_row(ui, r); return; }
    if (r->control == CTL_SYNTAX_FILES) { syntax_files_row(ui, r); V.rows_built++; return; }
    if (r->control == CTL_TEXT) { text_row(ui, r); V.rows_built++; return; }
    if (r->control == CTL_SHELL) { shell_row(ui, r); V.rows_built++; return; }
    if (r->control == CTL_TRANSLATE) { tr_row(ui, r); V.rows_built++; return; }
    const ui_pref_def *d = ui_pref_info(r->pref);
    char id[32];
    yc_snprintf(id, sizeof id, "set-%s", d->key);
    int v = ui_pref(r->pref);
    bool child = r->pref >= PREF_WINTER_DECOR && r->pref <= PREF_WINTER_DESKTOP;
    float available = child ? cui_viewport_size(ui).x - NAV_W - 2 * BODY_PAD - KIT_CHILD_INDENT - 74 : 0;
    bool stacked = child && r->control == CTL_SEGMENTED && available < 510;
    if (child) cui_column_begin(ui, &(cui_box){ .width = CUI_FILL, .pad_left = KIT_CHILD_INDENT });
    kit_setting_begin_ex(ui, id, yc_tr(r->label), &(kit_setting_opts){ .description = r->desc >= 0 ? yc_tr(r->desc) : NULL,
                         .reset = ui_pref_changed(r->pref) || (r->pref == PREF_LANGUAGE && ui_pref_text(PREF_TEXT_LANGUAGE_PACK)[0]), .stacked = stacked });
    switch (r->control) {
    case CTL_SWITCH:
        if (kit_switch(ui, "switch", v != 0)) ui_pref_set(r->pref, !v);
        break;
    case CTL_STEPPER:
        if (kit_stepper(ui, "stepper", &v, d->min, d->max, 1)) ui_pref_set(r->pref, v);
        break;
    case CTL_SEGMENTED: {
        const char *labels[8];
        int n = choice_labels(r->pref, labels), slot = v;
        if (kit_segmented_in(ui, "segments", labels, n, &slot, stacked ? fmaxf(150, available) : 0)) ui_pref_set(r->pref, slot);
        break;
    }
    case CTL_SELECT: {
        if (r->pref == PREF_LANGUAGE) { language_select(ui); break; }
        const char *labels[8];
        int n = choice_labels(r->pref, labels);
        if (kit_select(ui, "select", labels, n, &v, 160)) ui_pref_set(r->pref, v);
        break;
    }
    case CTL_FONT:
        font_control(ui, r->pref);
        break;
    }
    if (kit_setting_end(ui)) { ui_pref_reset(r->pref); if (r->pref == PREF_LANGUAGE) ui_pref_set_text(PREF_TEXT_LANGUAGE_PACK, NULL); }
    if (child) cui_box_end(ui);
    V.rows_built++;
}

/* a text setting (worktree step 3): typed, kept on Return or when the field is left; its reset back to the default */
static void text_row(cui_ctx *ui, const row_def *r) {
    static char buf[PREF_TEXTS][1024];
    static bool editing[PREF_TEXTS];
    int k = r->pref;
    if (!editing[k]) yc_snprintf(buf[k], sizeof buf[k], "%s", ui_pref_text(k));
    char id[32];
    yc_snprintf(id, sizeof id, "set-text-%d", k);
    kit_setting_begin_ex(ui, id, yc_tr(r->label), &(kit_setting_opts){ .description = r->desc >= 0 ? yc_tr(r->desc) : NULL, .reset = ui_pref_text(k)[0] != 0 });
    cui_column(ui, .width = CUI_PX(260)) {
        int f = kit_input(ui, "text", buf[k], sizeof buf[k], .framed = true,
                          .placeholder = k == PREF_TEXT_WT_PREFIX ? RCODE_WT_BRANCH_PREFIX : TR(settings_wt_location_default));
        if (f & CUI_FOCUSED) editing[k] = true;
        if ((f & CUI_SUBMITTED) || (f & CUI_BLURRED)) { editing[k] = false; if (strcmp(buf[k], ui_pref_text(k))) ui_pref_set_text(k, buf[k]); }
    }
    if (kit_setting_end(ui)) { ui_pref_set_text(k, NULL); editing[k] = false; }
}

/* the terminal's shell: a field with the one chosen (or the default, named), its menu the shells installed (RK_SHELLS:
 * the default first) and a field for any other (a path, or a name on the PATH; Return takes it). New terminals use it;
 * the ones open keep theirs. */
static const char *base_name(const char *path) {
    const char *b = path;
    for (const char *c = path; *c; c++) if (*c == '/' || *c == '\\') b = c + 1;
    return b;
}

static void shell_row(cui_ctx *ui, const row_def *r) {
    static char custom[1024];
    bool close = false;
    const char *cur = ui_pref_text(PREF_TEXT_TERM_SHELL);
    const ui_res *res = ui_res_use(ui_rkey(RK_SHELLS, 0), YC_PRIO_VISIBLE);
    const char *list = res && res->blob ? res->blob : "";
    char def[512] = "";
    size_t dl = strcspn(list, "\n");
    if (dl < sizeof def) { memcpy(def, list, dl); def[dl] = 0; }
    char label[600];
    if (cur[0]) yc_snprintf(label, sizeof label, "%s", cur);
    else if (def[0]) TRF(label, sizeof label, settings_term_shell_default, TS("name", base_name(def)));
    else yc_snprintf(label, sizeof label, "%s", TR(settings_term_shell_default_plain));
    kit_setting_begin_ex(ui, "set-term-shell", yc_tr(r->label), &(kit_setting_opts){ .description = yc_tr(r->desc), .reset = cur[0] != 0 });
    cui_box(ui, .width = CUI_PX(FONT_FIELD_W)) {
        kit_select_field(ui, "shell", label) {
            cui_box(ui, .width = CUI_FILL, .pad_left = 4, .pad_right = 4, .pad_bottom = 4) {
                int f = kit_input(ui, "shell-custom", custom, sizeof custom, .framed = true, .placeholder = TR(settings_term_shell_custom));
                if ((f & CUI_SUBMITTED) && custom[0]) { ui_pref_set_text(PREF_TEXT_TERM_SHELL, custom); custom[0] = 0; close = true; }
            }
            if (kit_menu_item(ui, label[0] && !cur[0] ? label : TR(settings_term_shell_default_plain), .checked = !cur[0])) ui_pref_set_text(PREF_TEXT_TERM_SHELL, NULL);
            bool cur_listed = !cur[0];
            int i = 0;
            for (const char *p = list + dl + (list[dl] == '\n'); *p && i < 24; i++) {   /* the others (the default is above) */
                size_t n = strcspn(p, "\n");
                char path[512];
                if (n < sizeof path) {
                    memcpy(path, p, n);
                    path[n] = 0;
                    bool on = !strcmp(path, cur);
                    cur_listed |= on;
                    cui_push_id_int(ui, i);
                    if (kit_menu_item(ui, path, .checked = on)) ui_pref_set_text(PREF_TEXT_TERM_SHELL, path);
                    cui_pop_id(ui);
                }
                p += n + (p[n] == '\n');
            }
            if (!cur_listed) kit_menu_item(ui, cur, .checked = true);   /* typed: shown as the one in use */
        }
        if (close) cui_popover_close(ui, "shell-menu");   /* (kit_select_field's menu: its id and "-menu") */
    }
    if (kit_setting_end(ui)) ui_pref_set_text(PREF_TEXT_TERM_SHELL, NULL);
}

/* ---- the reply translation (docs/design/agent/translation.md TR8) ----
 * The agent: "" automatic (the core's: Claude, else the first Claude or Codex one installed), or one of those (a profile
 * too); the model and level go with it (RK_AGENTOPTS, as the composer's), "" the cheapest and the lowest; the language ""
 * the interface's. Changing the agent clears the model and level. */
#define TR_CHOICES 128   /* an option's choices listed; more are left out */
typedef struct { char path[256]; uint64_t ver; int n; char *value[TR_CHOICES], *name[TR_CHOICES]; } tr_options;
static tr_options tr_opt[3];   /* the models, the levels */

static void tr_options_clear(tr_options *o) {
    for (int k = 0; k < o->n; k++) { free(o->value[k]); free(o->name[k]); }
    o->n = 0;
}

/* the choices of the option of this category in RK_AGENTOPTS at path, decoded when its version changes */
static const tr_options *tr_choices(int which, const char *path, const char *category) {
    tr_options *o = &tr_opt[which];
    const ui_res *r = ui_res_use((yc_rkey){ RK_AGENTOPTS, 0, 0, path }, YC_PRIO_VISIBLE);
    if (strcmp(o->path, path)) { tr_options_clear(o); yc_snprintf(o->path, sizeof o->path, "%s", path); o->ver = 0; }
    if (!r || r->state != RS_READY || !r->blob || r->ver == o->ver) return o;
    o->ver = r->ver;
    tr_options_clear(o);
    yyjson_doc *d = yyjson_read(r->blob, strlen(r->blob), 0);
    size_t i, n, j, m;
    yyjson_val *opt, *x;
    yyjson_arr_foreach(yyjson_doc_get_root(d), i, n, opt) {
        const char *cat = yyjson_get_str(yyjson_obj_get(opt, "category"));
        if (!cat || strcmp(cat, category)) continue;
        yyjson_arr_foreach(yyjson_obj_get(opt, "options"), j, m, x) {
            const char *v = yyjson_get_str(yyjson_obj_get(x, "value")), *nm = yyjson_get_str(yyjson_obj_get(x, "name"));
            if (!v || o->n == TR_CHOICES) continue;
            o->value[o->n] = yc_strdup(v);
            o->name[o->n] = yc_strdup(nm ? nm : v);
            o->n++;
        }
        break;
    }
    yyjson_doc_free(d);
    return o;
}

/* 新会话的固定选择只作用于普通项目。留空时沿用上一次已确认的选择。 */
static void default_models(cui_ctx *ui) {
    const char *id=ui_pref_text(PREF_TEXT_DEFAULT_AGENT);
    const char *model=ui_pref_text(PREF_TEXT_DEFAULT_MODEL);
    const ui_agent *a=*id ? model_agent(id) : NULL;
    kit_section(ui,TR(settings_group_new_chat)) {
        kit_setting_begin_ex(ui,"agent-default",TR(settings_default_agent),&(kit_setting_opts){.reset=*id!=0});
        cui_box(ui,.width=CUI_PX(224)) {
            kit_select_field(ui,"default-agent",a && a->available ? a->name : *id ? TR(settings_tr_unavailable) : TR(settings_last_pick)) {
                if (kit_menu_item(ui,TR(settings_last_pick),.checked=!*id)) {
                    ui_pref_set_text(PREF_TEXT_DEFAULT_AGENT,NULL);
                    ui_pref_set_text(PREF_TEXT_DEFAULT_MODEL,NULL);
                }
                for (int i=0;i<M.nagents;i++) {
                    const ui_agent *next=&M.agents[i];
                    if (!next->available || next->disabled) continue;
                    cui_push_id_int(ui,i);
                    if (kit_menu_item(ui,next->name,.brand=next->id,.checked=!strcmp(next->id,id)) && strcmp(next->id,id)) {
                        ui_pref_set_text(PREF_TEXT_DEFAULT_MODEL,NULL);
                        ui_pref_set_text(PREF_TEXT_DEFAULT_AGENT,next->id);
                    }
                    cui_pop_id(ui);
                }
            }
        }
        if (kit_setting_end(ui)) {
            ui_pref_set_text(PREF_TEXT_DEFAULT_AGENT,NULL);
            ui_pref_set_text(PREF_TEXT_DEFAULT_MODEL,NULL);
        }
        if (*id && a && a->available && !strcmp(id,a->id)) {
            const tr_options *opts=tr_choices(2,id,"model");
            const char *label=*model ? model : TR(settings_last_pick);
            for (int k=0;k<opts->n;k++) if (!strcmp(opts->value[k],model)) label=yc_tr_core_rot(opts->name[k]);
            kit_setting_begin_ex(ui,"model-default",TR(settings_default_model),&(kit_setting_opts){.reset=*model!=0});
            cui_box(ui,.width=CUI_PX(224)) {
                kit_select_field(ui,"default-model",label) {
                    if (kit_menu_item(ui,TR(settings_last_pick),.checked=!*model)) ui_pref_set_text(PREF_TEXT_DEFAULT_MODEL,NULL);
                    for (int k=0;k<opts->n;k++) {
                        cui_push_id_int(ui,k);
                        if (kit_menu_item(ui,yc_tr_core_rot(opts->name[k]),.checked=!strcmp(model,opts->value[k])))
                            ui_pref_set_text(PREF_TEXT_DEFAULT_MODEL,opts->value[k]);
                        cui_pop_id(ui);
                    }
                }
            }
            if (kit_setting_end(ui)) ui_pref_set_text(PREF_TEXT_DEFAULT_MODEL,NULL);
        }
        kit_section_note(ui,TR(settings_default_model_desc));
    }
}

static bool tr_agent_ok(const ui_agent *a) {
    return a && yc_profile_type(a->wire)==YC_MODEL_AGENT && a->driver && (!strcmp(a->driver, "claude") || !strcmp(a->driver, "codex")) && !a->disabled;
}

static void tr_row(cui_ctx *ui, const row_def *r) {
    int k = r->pref;
    const char *cur = ui_pref_text(k), *agent = ui_pref_text(PREF_TEXT_TR_AGENT);
    char id[32], label[300];
    yc_snprintf(id, sizeof id, "set-tr-%d", k);
    kit_setting_begin_ex(ui, id, yc_tr(r->label), &(kit_setting_opts){ .description = r->desc >= 0 ? yc_tr(r->desc) : NULL, .reset = cur[0] != 0 });
    cui_box(ui, .width = CUI_PX(FONT_FIELD_W)) {
        if (k == PREF_TEXT_TR_AGENT) {
            const ui_agent *a = cur[0] ? model_agent(cur) : NULL;
            yc_snprintf(label, sizeof label, "%s", cur[0] ? (a && a->name ? a->name : cur) : TR(settings_tr_auto_agent));
            kit_select_field(ui, "tr-agent", label) {
                if (kit_menu_item(ui, TR(settings_tr_auto_agent), .checked = !cur[0])) {
                    ui_pref_set_text(PREF_TEXT_TR_AGENT, NULL); ui_pref_set_text(PREF_TEXT_TR_MODEL, NULL); ui_pref_set_text(PREF_TEXT_TR_EFFORT, NULL);
                }
                for (int i = 0; i < M.nagents; i++) {
                    const ui_agent *x = &M.agents[i];
                    if (!tr_agent_ok(x)) continue;
                    cui_push_id_int(ui, i);
                    if (kit_menu_item(ui, x->name ? x->name : x->id, .checked = !strcmp(x->id, cur), .disabled = !x->available, .brand = x->id,
                                      .shortcut = x->available ? NULL : TR(settings_tr_unavailable)) && strcmp(x->id, cur)) {
                        ui_pref_set_text(PREF_TEXT_TR_AGENT, x->id); ui_pref_set_text(PREF_TEXT_TR_MODEL, NULL); ui_pref_set_text(PREF_TEXT_TR_EFFORT, NULL);
                    }
                    cui_pop_id(ui);
                }
            }
        } else if (k == PREF_TEXT_TR_MODEL || k == PREF_TEXT_TR_EFFORT) {
            bool model = k == PREF_TEXT_TR_MODEL;
            const tr_options *o = NULL;
            if (agent[0]) {   /* the agent's models; a model's levels (its own, once one is chosen) */
                char path[256];
                const char *m = ui_pref_text(PREF_TEXT_TR_MODEL);
                yc_snprintf(path, sizeof path, "%s%s%s", agent, !model && m[0] ? "\t" : "", !model && m[0] ? m : "");
                o = tr_choices(model ? 0 : 1, path, model ? "model" : "thought_level");
            }
            const char *shown = NULL;
            for (int i = 0; o && cur[0] && i < o->n; i++) if (!strcmp(o->value[i], cur)) shown = o->name[i];
            const char *dflt = model ? TR(settings_tr_cheapest) : TR(settings_tr_lowest);
            yc_snprintf(label, sizeof label, "%s", cur[0] ? (shown ? shown : cur) : dflt);
            kit_select_field(ui, model ? "tr-model" : "tr-effort", label) {
                if (kit_menu_item(ui, dflt, .checked = !cur[0])) ui_pref_set_text(k, NULL);
                if (!agent[0]) kit_menu_item(ui, TR(settings_tr_pick_agent), .disabled = true);
                for (int i = 0; o && i < o->n; i++) {
                    cui_push_id_int(ui, i);
                    if (kit_menu_item(ui, o->name[i], .checked = !strcmp(o->value[i], cur))) {
                        ui_pref_set_text(k, o->value[i]);
                        if (model) ui_pref_set_text(PREF_TEXT_TR_EFFORT, NULL);   /* (a level of another model's) */
                    }
                    cui_pop_id(ui);
                }
            }
        } else {   /* a language: the replies' ("" the interface's), or the one the person's messages are sent in ("" English) */
            bool send = k == PREF_TEXT_TR_SEND_LANG;
            const char *want = cur[0] ? cur : send ? "en-US" : NULL;   /* (the core's default "en": the same) */
            const char *shown = NULL;
            for (size_t i = 0; i < sizeof TR_LANGS / sizeof TR_LANGS[0]; i++) if (want && !strcmp(TR_LANGS[i].tag, want)) shown = TR_LANGS[i].name;
            if (want) yc_snprintf(label, sizeof label, "%s", shown ? shown : want);
            else TRF(label, sizeof label, settings_tr_lang_ui, TS("name", ui_language_name()));
            kit_select_field(ui, send ? "tr-send-lang" : "tr-lang", label) {
                if (!send) {
                    char auto_label[160];
                    TRF(auto_label, sizeof auto_label, settings_tr_lang_ui, TS("name", ui_language_name()));
                    if (kit_menu_item(ui, auto_label, .checked = !cur[0])) ui_pref_set_text(k, NULL);
                }
                for (size_t i = 0; i < sizeof TR_LANGS / sizeof TR_LANGS[0]; i++) {
                    cui_push_id_int(ui, (int)i);
                    if (kit_menu_item(ui, TR_LANGS[i].name, .checked = want && !strcmp(TR_LANGS[i].tag, want)))
                        ui_pref_set_text(k, send && !strcmp(TR_LANGS[i].tag, "en-US") ? NULL : TR_LANGS[i].tag);   /* (English: the default) */
                    cui_pop_id(ui);
                }
            }
        }
    }
    if (kit_setting_end(ui)) {
        ui_pref_set_text(k, NULL);
        if (k == PREF_TEXT_TR_AGENT) { ui_pref_set_text(PREF_TEXT_TR_MODEL, NULL); ui_pref_set_text(PREF_TEXT_TR_EFFORT, NULL); }
    }
}

/* 随总开关变化的设置。 */
static bool row_hidden(int i) {
    int p = ROWS[i].pref;
    if (ROWS[i].control==CTL_TRANSLATE) return p==PREF_TEXT_TR_SEND_LANG && !ui_pref(PREF_TRANSLATE_SEND);
    if (p >= PREF_WINTER_DECOR && p <= PREF_WINTER_DESKTOP) return !ui_pref(PREF_WINTER);
    return false;
}

/* the table's rows of `page`, a section for each run of one section title */
static void table_rows(cui_ctx *ui, int page) {
    int section = -1;
    bool open = false;
    for (int i = 0; i < NROWS; i++) {
        if (ROWS[i].page != page || row_hidden(i)) continue;
        if (ROWS[i].control == CTL_THEME_CARDS) {
            ui_theme_cards(ui, NULL, NULL);
            V.rows_built++;
            continue;
        }
        if (ROWS[i].section != section) {
            if (open) { kit_section_end(ui); cui_gap(ui, GROUP_GAP); }
            section = ROWS[i].section;
            kit_section_begin(ui, yc_tr(section));
            open = true;
        }
        build_row(ui, i);
        if (ROWS[i].pref == PREF_WINTER) {
            bool on = ui_pref(PREF_WINTER);
            float k = kit_fold_progress(ui, "winter-fold", on);
            bool draw = kit_fold_begin(ui, k, on, 154);
            while (i + 1 < NROWS && ROWS[i+1].pref >= PREF_WINTER_DECOR && ROWS[i+1].pref <= PREF_WINTER_DESKTOP) {
                i++;
                if (draw) build_row(ui, i);
            }
            if (draw) kit_fold_end(ui);
        }
    }
    if (open) { kit_section_end(ui); cui_gap(ui, GROUP_GAP); }
}

/* ---- the pages that are more than rows ---- */

/* the command that logs a profile of Claude Code or Codex in, in its own folder; false for others */
static bool login_command(const ui_agent *a, char *out, size_t cap) {
    const ui_agent *b = a->base ? model_agent(a->base) : NULL;
    const char *driver = b && b->detail ? b->detail : "";
    if (!a->home) return false;
    if (!strncmp(driver, "claude", 6)) yc_snprintf(out, cap, "CLAUDE_CONFIG_DIR=%s claude", a->home);
    else if (!strncmp(driver, "codex", 5)) yc_snprintf(out, cap, "CODEX_HOME=%s codex login", a->home);
    else return false;
    return true;
}

/* "Add an account" (research/ycode-多账号与多供应商设计.html 2): Claude Code or Codex, a name, a folder; the core
 * writes it into agents.json and links the folder's sessions to the CLI's default ones (core/agent/accounts.c) */
static struct { bool open; int cli, how; char name[64], folder[256], key[300]; } ACC;
static const char *const ACC_CLI[] = { "claude-code", "codex-cli" };

/* an account just added, logged in once it is in the catalog (its login started on its row: views/providerview.c) */
static struct { char name[64], base[96]; char how[32], key[300]; double until; } PENDING;
static const char *const HOW[2][3] = { { "claudeai", "console", "sso" }, { "chatgpt", "chatgptDeviceCode", "apiKey" } };

/* self test: an account added as the dialog adds it, of any base (a mock's), logged in once listed */
void ui_account_test_add(cui_ctx *ui, const char *base, const char *name, const char *folder, const char *how) {
    ui_agent_account_add(base, name, folder);
    yc_snprintf(PENDING.name, sizeof PENDING.name, "%s", name);
    yc_snprintf(PENDING.base, sizeof PENDING.base, "%s", base);
    yc_snprintf(PENDING.how, sizeof PENDING.how, "%s", how);
    PENDING.key[0] = 0;
    PENDING.until = cui_time(ui) + 15;
}

/* the account added a moment ago, once the catalog has it: its login started (the key, if any, handed over and dropped) */
void ui_account_pending_login(double now) {
    if (!PENDING.name[0]) return;
    if (now > PENDING.until) { memset(&PENDING, 0, sizeof PENDING); return; }
    for (int i = 0; i < M.nagents; i++) {
        const ui_agent *a = &M.agents[i];
        if (!a->user || !a->home || !a->name || strcmp(a->name, PENDING.name) || !a->base || strcmp(a->base, PENDING.base)) continue;
        ui_agent_auth(a->id, 1, PENDING.how, PENDING.key[0] ? PENDING.key : NULL);
        memset(&PENDING, 0, sizeof PENDING);
        return;
    }
}

static void account_folder_default(void) {   /* ~/.claude-<name>: lower case, a dash for a space */
    yc_snprintf(ACC.folder, sizeof ACC.folder, ACC.cli ? "~/.codex-%s" : "~/.claude-%s", ACC.name[0] ? ACC.name : "2");
    for (char *c = ACC.folder; *c; c++) *c = *c == ' ' ? '-' : (char)tolower((unsigned char)*c);
}

static void copy_button(cui_ctx *ui, const char *text) {   /* a command to copy */
    if (kit_icon_button(ui, CUI_ICON_COPY, TR(settings_agent_copy_login))) cui_set_clipboard_text(ui, text);
}

void ui_settings_test_account(bool open) {   /* self test: the dialog as "Add Account…" opens it */
    ACC.open = open;
    yc_snprintf(ACC.name, sizeof ACC.name, "Work");
    account_folder_default();
}

static void account_dialog(cui_ctx *ui) {
    kit_dialog(ui, TR(settings_account_title), &ACC.open, .width = 480, .description = TR(settings_account_desc)) {
        const char *names[2] = { model_agent(ACC_CLI[0]) ? model_agent(ACC_CLI[0])->name : "Claude Code",
                                 model_agent(ACC_CLI[1]) ? model_agent(ACC_CLI[1])->name : "Codex" };
        if (kit_segmented(ui, "account-cli", names, 2, &ACC.cli)) { account_folder_default(); ACC.how = 0; }
        int f = 0, g = 0;
        cui_column(ui, .width = CUI_FILL, .gap = 4) {   /* each label with its field */
            kit_text(ui, TR(settings_account_name), .small = true, .tone = KIT_TONE_DIM);
            char was[64];
            yc_snprintf(was, sizeof was, "%s", ACC.name);
            f = kit_input(ui, "account-name", ACC.name, sizeof ACC.name, .framed = true, .autofocus = true);
            if (strcmp(was, ACC.name)) account_folder_default();   /* the folder follows the name until it is typed in */
        }
        cui_column(ui, .width = CUI_FILL, .gap = 4) {
            kit_text(ui, TR(settings_account_folder), .small = true, .tone = KIT_TONE_DIM);
            g = kit_input(ui, "account-folder", ACC.folder, sizeof ACC.folder, .framed = true);
        }
        /* how it logs in (the CLI's own ways: core/agent/login.c), started as soon as it is added */
        cui_column(ui, .width = CUI_FILL, .gap = 4) {
            kit_text(ui, TR(settings_account_how), .small = true, .tone = KIT_TONE_DIM);
            const char *hows[2][3] = { { TR(settings_account_how_claudeai), TR(settings_account_how_console), TR(settings_account_how_sso) },
                                       { TR(settings_account_how_chatgpt), TR(settings_account_how_device), TR(settings_account_how_apikey) } };
            kit_segmented(ui, "account-how", hows[ACC.cli], 3, &ACC.how);
        }
        bool by_key = ACC.cli == 1 && ACC.how == 2;
        if (by_key) kit_input(ui, "account-key", ACC.key, sizeof ACC.key, .framed = true, .password = true, .placeholder = TR(accounts_apikey));
        kit_text(ui, by_key ? TR(settings_account_after_key) : TR(settings_account_after), .caption = true);
        kit_dialog_footer(ui) {
            if (kit_button(ui, "account-cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) ACC.open = false;
            bool ok = ACC.name[0] && ACC.folder[0] && (!by_key || ACC.key[0]);
            if ((kit_button(ui, "account-add", TR(settings_account_add), KIT_BUTTON_PRIMARY, ok) || ((f | g) & CUI_SUBMITTED)) && ok) {
                ui_agent_account_add(ACC_CLI[ACC.cli], ACC.name, ACC.folder);
                yc_snprintf(PENDING.name, sizeof PENDING.name, "%s", ACC.name);   /* logged in when the catalog has it */
                yc_snprintf(PENDING.base, sizeof PENDING.base, "%s", ACC_CLI[ACC.cli]);
                yc_snprintf(PENDING.how, sizeof PENDING.how, "%s", HOW[ACC.cli][ACC.how]);
                yc_snprintf(PENDING.key, sizeof PENDING.key, "%s", by_key ? ACC.key : "");
                PENDING.until = cui_time(ui) + 15;
                ACC.open = false;
            }
        }
    }
    if (!ACC.open) memset(ACC.key, 0, sizeof ACC.key);   /* not kept in the window */
    ui_account_pending_login(cui_time(ui));
}

/* ---- an agent's settings: a built-in's switch, arguments added after its own and variables (agents.json's override);
 * a custom agent's name, command and protocol as well (accounts.c yc_agent_entry_save): an ACP CLI, or Claude Code or
 * Codex at a path of their own (another version, one not on PATH) on their own drivers ---- */

#define AGENT_ICON_W 28   /* kit_icon_button's width (CUI_SIZE_SM): a native row's empty settings column */

static struct { bool open, builtin, enabled; int proto; char id[96], name[64], command[256], args[512], env[2048]; } AG;

/* the protocols a custom agent can speak (yc_agent's driver), what its command and arguments look like */
static const char *const PROTO_DRIVER[] = { "acp", "claude", "codex" };
static const char *const PROTO_CMD[] = { "kimi", "~/bin/claude", "/opt/codex/bin/codex" };
static const char *const PROTO_ARGS_HINT[] = { "acp", "", "app-server" };
static const char *const PROTO_ARGS[] = { "", "", "app-server" };   /* filled in: Codex's driver talks to its app-server */

static int proto_of(const char *driver) {
    for (int i = 0; i < 3; i++) if (driver && !strcmp(driver, PROTO_DRIVER[i])) return i;
    return 0;
}

/* what each one can be given (their own documentation's variables): a hint in the empty field */
static const struct { const char *id, *env; } AGENT_HINTS[] = {
    { "antigravity", "GEMINI_API_KEY=${GEMINI_API_KEY}" },
    { "omp", "OPENAI_API_KEY=${OPENAI_API_KEY}" },
    { "opencode", "OPENCODE_CONFIG=~/.config/opencode/opencode.json" },
    { "cursor", "CURSOR_API_KEY=${CURSOR_API_KEY}" },
    { "copilot", "GH_TOKEN=${GH_TOKEN}" },
    { "qwen", "OPENAI_API_KEY=${OPENAI_API_KEY}\nOPENAI_BASE_URL=https://…\nOPENAI_MODEL=qwen3-coder-plus" },
    { "goose", "GOOSE_PROVIDER=anthropic\nGOOSE_MODEL=claude-sonnet-4-5" },
};

static const char *env_hint(const char *id) {
    for (size_t i = 0; i < sizeof AGENT_HINTS / sizeof AGENT_HINTS[0]; i++) if (!strcmp(AGENT_HINTS[i].id, id)) return AGENT_HINTS[i].env;
    return "NAME=value\nKEY=${KEY}";
}

static void agent_edit(const ui_agent *a) {   /* NULL: a new one (ACP until another protocol is picked) */
    memset(&AG, 0, sizeof AG);
    AG.open = true;
    AG.enabled = !a || !a->disabled;
    if (!a) return;
    AG.builtin = a->builtin;
    AG.proto = proto_of(a->driver);
    yc_snprintf(AG.id, sizeof AG.id, "%s", a->id);
    yc_snprintf(AG.name, sizeof AG.name, "%s", a->name);
    yc_snprintf(AG.command, sizeof AG.command, "%s", a->cmd ? a->cmd : "");
    yc_snprintf(AG.args, sizeof AG.args, "%s", a->args_text ? a->args_text : "");
    yc_snprintf(AG.env, sizeof AG.env, "%s", a->env_text ? a->env_text : "");
}

/* the dialog's fields (or a row's: its switch flipped) to agents.json: arguments split at spaces ("…" keeps one),
 * variables a NAME=value a line */
static void agent_send(const char *id, bool builtin, bool enabled, const char *name, const char *command, const char *driver,
                       const char *args, const char *env) {
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o = yyjson_mut_obj(d);
    if (id && *id) yyjson_mut_obj_add_strcpy(d, o, "id", id);
    if (!builtin) {
        yyjson_mut_obj_add_strcpy(d, o, "name", name);
        yyjson_mut_obj_add_strcpy(d, o, "command", command);
        yyjson_mut_obj_add_strcpy(d, o, "driver", driver && *driver ? driver : "acp");
    }
    yyjson_mut_obj_add_bool(d, o, "enabled", enabled);
    yyjson_mut_val *av = yyjson_mut_arr(d);
    for (const char *c = args ? args : ""; *c; ) {
        while (*c == ' ' || *c == '\t' || *c == '\n') c++;
        if (!*c) break;
        char one[512];
        size_t n = 0;
        bool quoted = *c == '"';
        if (quoted) c++;
        while (*c && (quoted ? *c != '"' : (*c != ' ' && *c != '\t' && *c != '\n')) && n < sizeof one - 1) one[n++] = *c++;
        if (quoted && *c == '"') c++;
        one[n] = 0;
        if (n) yyjson_mut_arr_add_strcpy(d, av, one);
    }
    yyjson_mut_obj_add_val(d, o, "args", av);
    yyjson_mut_val *ev = yyjson_mut_obj(d);
    for (const char *c = env ? env : ""; *c; ) {
        size_t n = strcspn(c, "\n");
        const char *eq = memchr(c, '=', n);
        if (eq && eq > c) {
            char key[128], val[1024];
            yc_snprintf(key, sizeof key, "%.*s", (int)(eq - c), c);
            yc_snprintf(val, sizeof val, "%.*s", (int)(n - (size_t)(eq - c) - 1), eq + 1);
            char *k = key;
            while (*k == ' ') k++;
            for (char *e = k + strlen(k); e > k && e[-1] == ' '; ) *--e = 0;
            if (*k) yyjson_mut_obj_add(ev, yyjson_mut_strcpy(d, k), yyjson_mut_strcpy(d, val));
        }
        c += n;
        if (*c) c++;
    }
    yyjson_mut_obj_add_val(d, o, "env", ev);
    yyjson_mut_doc_set_root(d, o);
    char *json = yyjson_mut_write(d, 0, NULL);
    yyjson_mut_doc_free(d);
    if (json) ui_cmd(CMD_AGENT_ACCOUNT, 0, 0, json, NULL, 3, 0);
    free(json);
}

static void agent_dialog(cui_ctx *ui) {
    if (!AG.open) return;
    const char *title = !AG.id[0] ? TR(settings_agent_add_title) : AG.name;
    kit_dialog(ui, title, &AG.open, .width = 520, .description = !AG.id[0] ? TR(settings_agent_add_desc) : AG.builtin ? TR(settings_agent_edit_builtin) : TR(settings_agent_edit_custom)) {
        int f = 0;
        if (!AG.builtin) {
            cui_column(ui, .width = CUI_FILL, .gap = 4) {
                kit_text(ui, TR(settings_account_name), .small = true, .tone = KIT_TONE_DIM);
                f |= kit_input(ui, "agent-name", AG.name, sizeof AG.name, .framed = true, .autofocus = !AG.id[0], .placeholder = "Kimi CLI");
            }
            cui_column(ui, .width = CUI_FILL, .gap = 4) {
                kit_text(ui, TR(settings_agent_protocol), .small = true, .tone = KIT_TONE_DIM);
                const char *protos[] = { TR(settings_agent_proto_acp), TR(settings_agent_proto_claude), TR(settings_agent_proto_codex) };
                int was = AG.proto;
                if (kit_segmented(ui, "agent-proto", protos, 3, &AG.proto) && AG.proto != was && !strcmp(AG.args, PROTO_ARGS[was]))
                    yc_snprintf(AG.args, sizeof AG.args, "%s", PROTO_ARGS[AG.proto]);   /* the arguments it needs, unless changed */
            }
            cui_column(ui, .width = CUI_FILL, .gap = 4) {
                kit_text(ui, TR(settings_agent_command), .small = true, .tone = KIT_TONE_DIM);
                cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
                    f |= kit_input(ui, "agent-command", AG.command, sizeof AG.command, .framed = true, .placeholder = PROTO_CMD[AG.proto]);
                    if (kit_button(ui, "agent-browse", TR(settings_agent_browse), KIT_BUTTON_NEUTRAL, true)) {
                        char path[sizeof AG.command];
                        if (cui_app_file_dialog(NULL, &(cui_file_dialog_opts){ .kind = CUI_FILE_OPEN, .title = TR(settings_agent_command) }, path, sizeof path))
                            yc_snprintf(AG.command, sizeof AG.command, "%s", path);
                    }
                }
                kit_text(ui, TR(settings_agent_command_desc), .caption = true);
            }
        } else {
            cui_column(ui, .width = CUI_FILL, .gap = 4) {
                kit_text(ui, TR(settings_agent_command), .small = true, .tone = KIT_TONE_DIM);
                const ui_agent *a = model_agent(AG.id);
                kit_text(ui, a && a->detail ? a->detail : AG.command, .mono = true, .nowrap = true);
            }
        }
        cui_column(ui, .width = CUI_FILL, .gap = 4) {
            kit_text(ui, AG.builtin ? TR(settings_agent_args_more) : TR(settings_agent_args), .small = true, .tone = KIT_TONE_DIM);
            f |= kit_input(ui, "agent-args", AG.args, sizeof AG.args, .framed = true, .placeholder = AG.builtin ? "--model …" : PROTO_ARGS_HINT[AG.proto]);
        }
        cui_column(ui, .width = CUI_FILL, .gap = 4) {
            kit_text(ui, TR(settings_agent_env), .small = true, .tone = KIT_TONE_DIM);
            kit_textarea(ui, "agent-env", AG.env, sizeof AG.env, .framed = true, .height = 96, .placeholder = env_hint(AG.id));
            kit_text(ui, TR(settings_agent_env_desc), .caption = true);
        }
        kit_dialog_footer(ui) {
            if (AG.builtin && kit_button(ui, "agent-reset", TR(settings_agent_reset), KIT_BUTTON_GHOST, AG.args[0] || AG.env[0])) AG.args[0] = AG.env[0] = 0;
            cui_spacer(ui);
            if (kit_button(ui, "agent-cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) AG.open = false;
            bool ok = AG.builtin || (AG.name[0] && AG.command[0]);
            if ((kit_button(ui, "agent-save", TR(provider_save), KIT_BUTTON_PRIMARY, ok) || (f & CUI_SUBMITTED)) && ok) {
                agent_send(AG.id, AG.builtin, AG.enabled, AG.name, AG.command, PROTO_DRIVER[AG.proto], AG.args, AG.env);
                AG.open = false;
            }
        }
    }
    if (!AG.open) memset(AG.env, 0, sizeof AG.env);
}

void ui_agent_test_edit(const char *id) { agent_edit(id ? model_agent(id) : NULL); }
void ui_agent_test_new(const char *name, const char *command, const char *driver, const char *args) {
    agent_send(NULL, false, true, name, command, driver, args, NULL);
}
static void toggle_agent(const ui_agent *a) {
    yc_msg *m = yc_msg_new(CMD_AGENT_ACCOUNT);
    m->s1 = yc_strdup(a->id);
    m->i1 = 5;
    m->i2 = a->disabled;
    yc_core_send(m);
}

void ui_agent_switch(cui_ctx *ui, const ui_agent *a) {
    if (kit_switch(ui, "agent-on", !a->disabled)) toggle_agent(a);
}

void ui_agent_test_switch(const char *id) {
    const ui_agent *a = model_agent(id);
    if (a) toggle_agent(a);
}

/* one of the catalog's rows: its name, what it is, copy its login, its settings, remove it (a custom one), whether it
 * can run, its switch */
static void agent_row(cui_ctx *ui, int i) {
    const ui_agent *a = &M.agents[i];
    char desc[400];
    yc_snprintf(desc, sizeof desc, "%s", a->detail ? a->detail : "");
    cui_push_id_int(ui, i);
    kit_setting_begin_ex(ui, "agent", a->name, &(kit_setting_opts){ .description = desc });
    char login[400];
    if (!a->disabled && login_command(a, login, sizeof login)) copy_button(ui, login);
    bool native = a->builtin && a->driver && (!strcmp(a->driver, "claude") || !strcmp(a->driver, "codex"));   /* (one you added on their protocol: its own settings) */
    if (a->user && !a->builtin && kit_icon_button(ui, CUI_ICON_TRASH_2, TR(settings_agent_delete))) ui_cmd(CMD_AGENT_ACCOUNT, 0, 0, a->id, NULL, 0, 0);
    const char *state = a->disabled ? TR(settings_agent_off) : a->available ? TR(settings_agent_available)
                      : a->missing ? TRS(settings_agent_needs, TS("name", a->missing)) : TR(settings_agent_missing);
    kit_text(ui, state, .small = true, .tone = !a->disabled && a->available ? KIT_TONE_ADDED : KIT_TONE_DIM, .nowrap = true);
    /* the settings in a column of their own (the same place on every row; the native ones have theirs on the Accounts page) */
    if (native) cui_box(ui, .width = CUI_PX(AGENT_ICON_W), .height = CUI_PX(1)) {}
    else if (kit_icon_button(ui, CUI_ICON_SLIDERS_HORIZONTAL, TR(settings_agent_settings))) agent_edit(a);
    ui_agent_switch(ui, a);
    kit_setting_end(ui);
    cui_pop_id(ui);
}

/* the CLIs ycode knows, each once (accounts and providers have a page of their own: providerview.c), and the ACP
 * agents a person added */
static void agents_page(cui_ctx *ui) {
    kit_section(ui, TR(settings_group_agents)) {
        if (!M.nagents)
            kit_setting_begin_ex(ui, "agents-none", TR(settings_agents_none), &(kit_setting_opts){ 0 }), kit_setting_end(ui);
        for (int i = 0; i < M.nagents; i++) if (!M.agents[i].home && !M.agents[i].url && !M.agents[i].base && (M.agents[i].builtin || !M.agents[i].user)) agent_row(ui, i);
    }
    bool custom = false;
    for (int i = 0; i < M.nagents; i++) if (M.agents[i].user && !M.agents[i].builtin && !M.agents[i].base && !M.agents[i].url) custom = true;
    if (custom) kit_section(ui, TR(settings_group_custom_agents)) {
        for (int i = 0; i < M.nagents; i++) if (M.agents[i].user && !M.agents[i].builtin && !M.agents[i].base && !M.agents[i].url) agent_row(ui, i);
    }
    cui_gap(ui, 8);
    cui_row(ui, .width = CUI_FILL, .gap = 8) {
        if (kit_button(ui, "agents-add-acp", TR(settings_agent_add), KIT_BUTTON_NEUTRAL, true)) agent_edit(NULL);
        if (kit_button(ui, "agents-scan", TR(settings_agents_scan), KIT_BUTTON_GHOST, true)) ui_cmd(CMD_REFRESH_AGENTS, 0, 0, NULL, NULL, 0, 0);
    }
    cui_gap(ui, 6);
    kit_text(ui, TR(settings_agents_native_note), .caption = true);
    agent_dialog(ui);
}

/* "Add an account" for the CLI (0 Claude Code, 1 Codex): opened from its card on the Accounts page */
void ui_account_open(int cli) {
    ACC.open = true;
    ACC.cli = cli;
    ACC.name[0] = 0;
    account_folder_default();
}

/* the Accounts page (views/providerview.c) and its two dialogs */
static void accounts_page(cui_ctx *ui) {
    ui_accounts_page(ui);
    account_dialog(ui);
    ui_provider_dialog(ui);
}

static bool has_query(const char *text, const char *q);

/* F4: each command's binding (keys.c), recorded again by a click on "Change" and the keys pressed (Escape cancels,
 * Backspace leaves it with none), back to its default by "Reset" (the row's reset); two of one scope on one
 * combination both say so, in the warning's tone */
static int recording_k;   /* the row recording, UI_K_NONE none */
int ui_settings_test_conflicts(void) {   /* self test */
    int n = 0;
    for (int k = UI_K_NONE + 1; k < UI_K_COUNT; k++) n += ui_key_conflict(k) != UI_K_NONE;
    return n;
}

static void keys_page(cui_ctx *ui, const char *q) {
    bool any = false;
    if (recording_k) {
        cui_key_combo c;
        bool cancel;
        if (ui_key_capture(ui, &c, &cancel)) { ui_key_set(recording_k, c, false); recording_k = UI_K_NONE; }
        else if (cancel) recording_k = UI_K_NONE;
    }
    ui_keys_recording(recording_k != UI_K_NONE);
    for (int k = UI_K_NONE + 1; k < UI_K_COUNT; k++) {
        const char *name = ui_key_name(k), *keys = ui_keys(k);
        if (!name || (q && !has_query(name, q) && !(keys && has_query(keys, q)))) continue;
        if (!any) { kit_section_begin(ui, q ? TR(settings_page_keys) : TR(settings_group_keys)); any = true; }
        cui_push_id_int(ui, k);
        int other = ui_key_conflict(k);
        char also[200] = "";
        if (other) TRF(also, sizeof also, settings_key_conflict, TS("other", ui_key_name(other)));
        bool reset = kit_setting_begin_ex(ui, "key", name, &(kit_setting_opts){ .description = other ? also : NULL, .reset = ui_key_is_own(k) });
        (void)reset;
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            if (recording_k == k) kit_text(ui, TR(settings_key_press), .small = true, .tone = KIT_TONE_ACCENT, .nowrap = true);
            else if (keys) kit_keycap(ui, keys);
            else kit_text(ui, TR(settings_key_none), .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
            if (other) kit_text(ui, "\xe2\x9a\xa0", .small = true, .tone = KIT_TONE_WARNING);
            if (kit_link(ui, "change", recording_k == k ? TR(common_cancel) : TR(settings_key_change)))
                recording_k = recording_k == k ? UI_K_NONE : k;
        }
        if (kit_setting_end(ui)) { ui_key_set(k, (cui_key_combo){ 0, CUI_KEY_NONE }, true); if (recording_k == k) recording_k = UI_K_NONE; }
        cui_pop_id(ui);
        V.rows_built++;
    }
    if (any) { kit_section_end(ui); cui_gap(ui, GROUP_GAP); }
    /* the mouse's fixed ones (not bound to keys, not changed here): shown so they are found */
    static const struct { int name, desc; } MOUSE_ROWS[] = { { TR_settings_mouse_sideways, TR_settings_mouse_sideways_desc } };
    char wheel[64];
#ifdef __APPLE__
    yc_snprintf(wheel, sizeof wheel, "\xe2\x87\xa7 %s", TR(settings_mouse_wheel));   /* (as a binding reads here: ⇧ first) */
#else
    yc_snprintf(wheel, sizeof wheel, "Shift+%s", TR(settings_mouse_wheel));
#endif
    any = false;
    for (int i = 0; i < (int)(sizeof MOUSE_ROWS / sizeof MOUSE_ROWS[0]); i++) {
        const char *name = yc_tr(MOUSE_ROWS[i].name);
        if (q && !has_query(name, q) && !has_query(wheel, q)) continue;
        if (!any) { kit_section_begin(ui, TR(settings_group_mouse)); any = true; }
        cui_push_id_int(ui, 1000 + i);
        kit_setting_begin_ex(ui, "mouse", name, &(kit_setting_opts){ .description = yc_tr(MOUSE_ROWS[i].desc) });
        kit_keycap(ui, wheel);
        kit_setting_end(ui);
        cui_pop_id(ui);
        V.rows_built++;
    }
    if (any) { kit_section_end(ui); cui_gap(ui, GROUP_GAP); }
}

static void paint_logo(cui_ctx *ui, cui_rect r, void *user) { (void)user; ui_icon_logo(ui, r.x, r.y, r.w); }

static void about_page(cui_ctx *ui) {
    cui_column(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 6, .pad_top = 24, .pad_bottom = 24) {
        ui_painted(ui, "about-logo", CUI_PX(72), CUI_PX(72), paint_logo, NULL, 0);
        cui_box(ui, .height = CUI_PX(6)) {}
        kit_title(ui, RCODE_APP_NAME);
        kit_text(ui, TR(settings_about_tagline), .tone = KIT_TONE_MUTED);
        kit_text(ui, TR(settings_about_author), .tone = KIT_TONE_MUTED);
        if (kit_link(ui, "about-version", TRS(settings_version, TS("version", YCODE_VERSION_TEXT)))) {
            cui_set_clipboard_text(ui, YCODE_VERSION_TEXT);
            kit_toast(ui, TR(settings_version_copied), 0);
        }
    }
    table_rows(ui, SET_PAGE_ABOUT);
    ui_update_about(ui);
    static const char *const parts[][2] = {
        { "CUI", "MIT" }, { "libuv", "MIT" }, { "yyjson", "MIT" }, { "SQLite", "Public Domain" },
        { "libghostty-vt", "MIT" }, { "Wuffs", "Apache-2.0" }, { "Monocypher", "BSD-2-Clause" }, { "Winc", "Apache-2.0" },
    };
    kit_section(ui, TR(settings_group_built_with)) {
        for (int i = 0; i < (int)(sizeof parts / sizeof parts[0]); i++) {
            cui_push_id_int(ui, i);
            kit_setting_begin_ex(ui, "part", parts[i][0], &(kit_setting_opts){ 0 });
            kit_text(ui, parts[i][1], .small = true, .tone = KIT_TONE_MUTED, .nowrap = true);
            kit_setting_end(ui);
            cui_pop_id(ui);
        }
    }
}

/* ---- search ---- */

/* the query in the text, ignoring ASCII case */
static bool has_query(const char *text, const char *q) {
    size_t nq = strlen(q);
    for (const char *t = text; *t; t++) {
        size_t i = 0;
        while (i < nq && t[i] && tolower((unsigned char)t[i]) == tolower((unsigned char)q[i])) i++;
        if (i == nq) return true;
    }
    return false;
}

static bool nav_matches(int n,const char *q) {
    if (has_query(nav_title(n),q) || has_query(yc_tr(NAV[n].group),q)) return true;
    switch (NAV[n].page) {
    case SET_PAGE_ENV: return has_query(TR(cmd_remote),q) || has_query(TR(settings_remote_desc),q) || has_query(TR(settings_page_permissions),q);
    case SET_PAGE_MODELS: return has_query(TR(settings_group_new_chat),q) || has_query(TR(settings_default_agent),q) ||
                                 has_query(TR(settings_default_model),q) || has_query(TR(settings_page_accounts),q);
    case SET_PAGE_AGENTS: return has_query(TR(settings_page_agents),q) || has_query("CLI",q);
    case SET_PAGE_GIT: return has_query(TR(settings_worktree_storage),q) || has_query(TR(settings_page_storage),q);
    case SET_PAGE_CHAT: return has_query(TR(settings_messages),q);
    case SET_PAGE_ROLES: return has_query(TR(settings_page_roles_plain),q);
    default: return false;
    }
}

static bool row_matches(int i, const char *q) {
    const row_def *r = &ROWS[i];
    return has_query(yc_tr(r->label), q) || (r->desc >= 0 && has_query(yc_tr(r->desc), q)) ||
           has_query(yc_tr(r->section), q) || has_query(nav_title(nav_of(r->page)),q);
}

/* a plugin's page: by its name, its plugin's, or what the plugin does (its commands) */
static bool plugin_matches(const plugin_item *page, const char *q) {
    if (has_query(plugin_text(page->title), q) || has_query(plugin_text(page->name), q)) return true;
    const plugin_item *c;
    for (int i = 0, n = plugin_commands(&c); i < n; i++)
        if (!strcmp(c[i].plugin, page->plugin) && has_query(plugin_text(c[i].title), q)) return true;
    return false;
}

static bool page_results(cui_ctx *ui, const char *q) {
    bool open = false;
    const plugin_item *pages;
    for (int i=0,n=plugin_panels(&pages);i<n;i++) {
        if (!(pages[i].where & PLUGIN_IN_SETTINGS) || !plugin_matches(&pages[i],q)) continue;
        if (!open) { kit_section_begin(ui, TR(settings_search_pages)); open = true; }
        cui_push_id_int(ui,SET_PAGES+i);
        kit_setting_begin_ex(ui,"page-hit",plugin_text(pages[i].title),&(kit_setting_opts){.description=plugin_text(pages[i].name)});
        if (kit_link(ui,"go",TR(settings_search_go))) ui_panel_open(pages[i].plugin,pages[i].id);
        kit_setting_end(ui);
        cui_pop_id(ui);
    }
    for (int n=0;n<NNAV;n++) {
        if (nav_off(n) || !nav_matches(n,q)) continue;
        if (!open) { kit_section_begin(ui, TR(settings_search_pages)); open = true; }
        cui_push_id_int(ui,NAV[n].page);
        kit_setting_begin_ex(ui,"page-hit",nav_title(n),&(kit_setting_opts){0});
        if (kit_link(ui,"go",TR(settings_search_go))) ui_settings_open(NAV[n].page);
        kit_setting_end(ui);
        cui_pop_id(ui);
    }
    if (open) { kit_section_end(ui); cui_gap(ui, GROUP_GAP); }
    return open;
}

static void search_results(cui_ctx *ui, const char *q) {
    bool any = page_results(ui, q);
    if (ui_theme_cards(ui, q, has_query)) { V.rows_built++; any = true; }
    for (int n = 0; n < NNAV; n++) {
        bool open = false;
        for (int i = 0; i < NROWS; i++) {
            if (ROWS[i].page != NAV[n].page || ROWS[i].control == CTL_THEME_CARDS || !row_matches(i, q) || row_hidden(i)) continue;
            if (!open) { kit_section_begin(ui, nav_title(n)); open = true; }
            build_row(ui, i);
        }
        if (open) { kit_section_end(ui); cui_gap(ui, GROUP_GAP); any = true; }
    }
    int before = V.rows_built;
    keys_page(ui, q);
    any |= V.rows_built > before;
    if (!any) kit_text(ui, TR(settings_search_empty), .tone = KIT_TONE_MUTED);
}

/* ---- the card ---- */

static void page_body(cui_ctx *ui, int page) {
#ifdef _WIN32
    if (page == SET_PAGE_TOOLBOX) { ui_win_tool_settings(ui); return; }
#endif
    if (page == SET_PAGE_ABOUT) { about_page(ui); return; }
    table_rows(ui, page);
    if (page == SET_PAGE_MODELS) { default_models(ui); cui_gap(ui,GROUP_GAP); }
    else if (page == SET_PAGE_ENV) {
        kit_section(ui,NULL) {
            kit_setting_begin_ex(ui,"remote",TR(cmd_remote),&(kit_setting_opts){ .description=TR(settings_remote_desc) });
            if (kit_link(ui,"open",TR(settings_search_go))) ui_remote_open("manage");
            kit_setting_end(ui);
        }
        cui_gap(ui,GROUP_GAP);
    }
    else if (page == SET_PAGE_AGENTS) agents_page(ui);
    else if (page == SET_PAGE_ACCOUNTS) {
        kit_text(ui,TR(settings_page_accounts),.small=true,.tone=KIT_TONE_DIM,.medium=true);
        cui_gap(ui,8);
        accounts_page(ui);
    }
    else if (page == SET_PAGE_PERMISSIONS) {
        ui_permissions_page(ui);
    }
    else if (page == SET_PAGE_KEYS) keys_page(ui, NULL);
    else if (page == SET_PAGE_STORAGE) {
        kit_text(ui,TR(settings_worktree_storage),.small=true,.tone=KIT_TONE_DIM,.medium=true);
        cui_gap(ui,8);
        ui_storage_page(ui);
    }
    else if (page == SET_PAGE_ROLES) ui_roles_page(ui);
    else if (page == SET_PAGE_SKILLS) ui_skills_page(ui);
    else if (page == SET_PAGE_PLUGINS) ui_plugins_page(ui);
    else if (page == SET_PAGE_MCP) ui_mcp_page(ui);
}

static void nav(cui_ctx *ui) {
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(HEADER_H), .align = CUI_ALIGN_CENTER) {
        bool focused = false;
        kit_search_field(ui, "settings-search", V.query, sizeof V.query, TR(settings_search_placeholder), V.focus_search, &focused);
        V.focus_search = false;
    }
    const plugin_item *pages;
    int npages=plugin_panels(&pages);
    size_t rows=NNAV+(size_t)npages;
    bool *selected=cui_frame_alloc(ui,rows*sizeof *selected);
    if (!selected) return;
    memset(selected,0,rows*sizeof *selected);
    cui_rect viewport=cui_get_rect(ui,cui_make_id(ui,"settings-nav")), active={0};
    cui_scroll(ui,.id="settings-nav",.width=CUI_FILL,.height=CUI_FILL,.fade_edges=true) {
        for (int n=0;n<NNAV;n++) {
            if (nav_off(n)) continue;
            if (!n || NAV[n].group!=NAV[n-1].group) {
                if (n) cui_gap(ui,7);
                cui_row(ui,.width=CUI_FILL,.height=CUI_PX(23),.pad_left=10,.align=CUI_ALIGN_CENTER) {
                    kit_text(ui,yc_tr(NAV[n].group),.tone=KIT_TONE_DIM,.small=true,.medium=true);
                }
            }
            cui_push_id_int(ui,NAV[n].page);
            if (kit_nav_item(ui,"page",nav_title(n),NAV[n].icon,&selected[n])) {
                V.page=NAV[n].page;
                V.query[0]=0;
            }
            if (NAV[n].page==V.page) active=cui_last_rect(ui);
            cui_pop_id(ui);
        }
        bool any=false;
        for (int i=0;i<npages;i++) {   /* the plugins' pages, under one heading */
            if (!(pages[i].where & PLUGIN_IN_SETTINGS)) continue;
            if (!any) {
                any=true;
                cui_gap(ui,7);
                cui_row(ui,.width=CUI_FILL,.height=CUI_PX(23),.pad_left=10,.align=CUI_ALIGN_CENTER) {
                    kit_text(ui,TR(settings_page_plugins),.tone=KIT_TONE_DIM,.small=true,.medium=true);
                }
            }
            char path[160];
            yc_snprintf(path,sizeof path,"%s#%s",pages[i].plugin,pages[i].id);
            bool shown=V.page==SET_PAGE_PANEL && !strcmp(path,V.panel);
            cui_push_id(ui,path);
            if (kit_nav_item(ui,"page",plugin_text(pages[i].title),ui_panel_icon(path),&selected[NNAV+i])) { ui_settings_open_panel(path); V.reveal=false; }
            if (shown) { active=cui_last_rect(ui); if (!V.query[strspn(V.query," ")]) selected[NNAV+i]=true; }
            cui_pop_id(ui);
        }
        cui_gap(ui,8);
    }
    if (V.page!=SET_PAGE_PANEL && !V.query[strspn(V.query," ")]) selected[nav_of(V.page)]=true;
    /* 快捷入口或搜索跳转时让对应项可见，用户手动滚动时不抢位置。 */
    if (V.reveal && viewport.h>0 && active.h>0) {
        cui_scroll_info si=cui_scroll_get(ui,"settings-nav");
        float y=active.y-viewport.y;
        if (y<0 || y+active.h>viewport.h)
            cui_scroll_jump(ui,"settings-nav",fmaxf(0,si.y+y-(viewport.h-active.h)/2));
        V.reveal=false;
    }
}

void ui_settings_window(cui_ctx *ui) {
    V.rows_built = 0;
    if (V.page==SET_PAGE_USAGE) {
        kit_modal(ui,"usage",&V.open,.width=920,.height=720) {
            cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad=BODY_PAD,.gap=12) {
                cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER) {
                    kit_title(ui,TR(settings_page_usage));
                    cui_spacer(ui);
                    if (kit_tool(ui,"close",KIT_TOOL_CLOSE,false,true,0,TR(settings_close),UI_BUTTON,UI_BUTTON)) V.open=false;
                }
                cui_scroll(ui,.id="usage-body",.width=CUI_FILL,.height=CUI_FILL) { ui_usage_page(ui); }
            }
        }
        return;
    }
    char panel_title[200]="";
    if (V.page==SET_PAGE_PANEL) ui_panel_title(V.panel,panel_title,sizeof panel_title);
    if (V.page!=SET_PAGE_PANEL && nav_off(nav_of(V.page))) V.page = SET_PAGE_PLUGINS;   /* (turned off while its page was the one shown last) */
    kit_modal(ui, "settings", &V.open, .width = CARD_W, .height = CARD_H) {
        cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_STRETCH) {
            kit_side_panel(ui, NAV_W) { nav(ui); }
            const char *q = V.query + strspn(V.query, " ");
            bool searching = *q != 0;
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) {
                cui_row(ui, .width = CUI_FILL, .height = CUI_PX(HEADER_H), .align = CUI_ALIGN_CENTER, .pad_left = BODY_PAD, .pad_right = 12) {
                    kit_breadcrumb(ui, TR(settings_title), searching ? TR(settings_search_results) : V.page==SET_PAGE_PANEL ? panel_title : nav_title(nav_of(V.page)));
                    if (kit_tool(ui, "settings-close", KIT_TOOL_CLOSE, false, true, 0, TR(settings_close), UI_BUTTON, UI_BUTTON)) V.open = false;
                }
                int n = nav_of(V.page);
                static int previous = -1;
                unsigned which = 0;   /* (two panels are two pages) */
                for (const char *c = V.page==SET_PAGE_PANEL && !searching ? V.panel : ""; *c; c++) which = which * 31 + (unsigned char)*c;
                int current = searching ? SET_PAGES : V.page + (int)(which % 100000) * SET_PAGES * 2;
                if (previous != current) { cui_scroll_jump(ui,"settings-body",0); previous=current; }
                if (V.jump > 0) { cui_scroll_jump(ui, "settings-body", V.jump); V.jump = 0; }
                cui_scroll_info si = cui_scroll_get(ui, "settings-body");
                V.overflow = si.content_w > si.view_w + 0.5f ? si.content_w - si.view_w : 0;
                cui_scroll(ui, .id = "settings-body", .width = CUI_FILL, .height = CUI_FILL) {
                    cui_column(ui, .width = CUI_FILL, .pad_left = BODY_PAD, .pad_right = BODY_PAD, .pad_bottom = 24) {
                        if (searching) search_results(ui, q);
                        else if (V.page==SET_PAGE_PANEL) ui_panel_page(ui,V.panel);
                        else {
                            page_body(ui,NAV[n].page);
                            if (NAV[n].extra>=0) page_body(ui,NAV[n].extra);
                        }
                    }
                }
            }
        }
    }
    if (V.open) ui_theme_dialog(ui);
}

/* 只选择账号与模型的引用。直接读取同一份 Agent 目录和会话模型选项。 */
static bool toolbox_eligible(const ui_agent *a, int kind) {
    if (!a || a->disabled) return false;
    if (kind == YC_MODEL_AGENT) return tr_agent_ok(a);
    int type = yc_profile_type(a->wire);
    return a->url && *a->url && a->driver && !strcmp(a->driver, "codex") && (type == kind || type == YC_MODEL_AGENT);
}

/* 一个选择同时确定账号和模型。只在展开菜单时读取模型列表。agent 为 NULL 时不勾选。选中后写入 to_agent 和 to_model。 */
bool ui_model_menu(cui_ctx *ui, int kind, const char *agent, const char *model, char *to_agent, size_t acap, char *to_model, size_t mcap) {
    bool active=agent && *agent, speech=kind==YC_MODEL_SPEECH, changed=false;
    for (int i=0;i<M.nagents;i++) {
        const ui_agent *a=&M.agents[i];
        if (!toolbox_eligible(a,kind)) continue;
        bool selected=active && !strcmp(agent,a->id);
        bool available=a->available || a->url;
        cui_push_id_int(ui,i);
        const tr_options *options=available && !a->models ? tr_choices(0,a->id,"model") : NULL;
        yyjson_doc *d=a->models ? yyjson_read(a->models,strlen(a->models),0) : NULL;
        yyjson_val *models=yyjson_doc_get_root(d);
        int count=options ? options->n : (int)yyjson_arr_size(models);
        kit_menu_label(ui,a->name ? a->name : a->id);
        if (speech && !count) kit_menu_item(ui,TR(toolbox_no_models),.disabled=true);
        for (int j=speech ? 0 : -1;j<count;j++) {
            const char *v=j<0 ? "" : options ? options->value[j] :
                yyjson_get_str(yyjson_obj_get(yyjson_arr_get(models,j),"value"));
            if (!v || (j>=0 && !*v)) continue;
            const char *label=j<0 ? (a->url ? TR(toolbox_first) : TR(settings_tr_cheapest)) :
                options ? options->name[j] : v;
            cui_push_id_int(ui,j+1);
            bool checked=selected && !strcmp(model,v);
            if (kit_menu_item(ui,cui_frame_strdup(ui,label),.checked=checked,.disabled=!available,.brand=a->id) && !checked) {
                yc_snprintf(to_agent,acap,"%s",a->id);
                yc_snprintf(to_model,mcap,"%s",v);
                changed=true;
            }
            cui_pop_id(ui);
        }
        yyjson_doc_free(d);
        cui_pop_id(ui);
    }
    kit_menu_separator(ui);
    if (kit_menu_item(ui,TR(toolbox_accounts),.icon=CUI_ICON_KEY_ROUND)) ui_settings_open(SET_PAGE_ACCOUNTS);
    return changed;
}
