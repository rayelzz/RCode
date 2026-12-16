/* 工作台中间的会话和右侧的文件、改动、终端面板。 */
#include "ui/ui_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define PAGE_MIN 440.0f      /* the page's content needs about this much (the composer's row of pickers) */
#define PANEL_MIN 360.0f
#define PAGE_NARROW 900.0f    /* narrower: the open panel covers the page */

bool ui_term_in_panel(void) { return ui_pref(PREF_TERM_PLACE) == 0; }

/* ---- the panel's state ---- */

bool ui_panel_has_tab(void) { return M.ntabs > 0; }

void ui_panel_toggle(void) {
    M.panel_open = !M.panel_open;
    if (!M.panel_open) M.panel_max = false;
}

void ui_panel_show_changes(ui_thread *t, int turn) {
    if (!t) return;
    ui_load_changes(t, turn);
    ui_tab_open_diff(t->id, t->root);
}

/* 并排时放在聊天标题，面板完全盖住聊天时移到面板右侧，始终只有一个入口。 */
void ui_panel_changes_button(cui_ctx *ui, ui_thread *t) {
    const ui_tab *tab = ui_tab_active();
    bool active = M.panel_open && !M.panel_term && tab && tab->kind == TAB_DIFF &&
                  tab->root == t->root && tab->thread == (t->is_draft ? 0 : t->id);
    if (ui_icon_toggle(ui, "h-git", ICON_GIT, UI_BUTTON, ui_tip(TR(common_changes), UI_K_CHANGES), active))
        ui_panel_show_changes(t, t->review.turn);
}

/* 当前项目打开文件或改动时展开面板，切换项目则保留各自的状态。 */
static void follow(void) {
    static const ui_tab *last_tab;
    static char *last_path;
    static int64_t last_root;
    ui_tab *a = ui_tab_active();
    bool tab_moved = a && (a != last_tab || (a->path && (!last_path || strcmp(a->path, last_path))));
    bool same_root = last_root == ui_session_root();   /* another root's tabs came with its own panel, open or not */
    last_root = ui_session_root();
    if (same_root && tab_moved) { M.panel_open = true; M.panel_term = false; }
    last_tab = a;
    yc_replace(&last_path, last_tab ? last_tab->path : NULL);
}

/* 面板标题栏 */
static cui_rect test_close, test_card;   /* self test: the close button and the card, as last laid out */
void ui_workspace_test_fit(cui_rect *close, cui_rect *card) { *close = test_close; *card = test_card; }
static cui_rect test_page;   /* self test: the page beside the panel, as last laid out */
cui_rect ui_workspace_test_page(void) { return test_page; }

#define PANEL_BAR_RIGHT 12   /* the bar's right padding: close clear of the window's rounded corner */

static void panel_bar(cui_ctx *ui, float w, ui_thread *covered) {
    /* what is really there, as last laid out: the bar's width (the panel may be narrower than w: revealed as it
     * grows, the card narrower than estimated) and the right end's (the preview buttons fade in at their own size) */
    cui_rect bar_was = cui_get_rect(ui, cui_make_id(ui, "panel-bar")), right_was = cui_get_rect(ui, cui_make_id(ui, "panel-bar-end"));
    if (bar_was.w > 0 && bar_was.w < w) w = bar_was.w;
    cui_row(ui, .id = "panel-bar", .width = CUI_FILL, .height = CUI_PX(UI_TOP_BAR), .glass = true, .align = CUI_ALIGN_CENTER, .pad_left = UI_TAB_INSET, .pad_right = PANEL_BAR_RIGHT, .gap = UI_TAB_GAP) {
        int leaves[YC_PANES];
        float shares[YC_PANES];
        int n = ui_panes_top_row(leaves, shares);
        bool term = ui_term_in_panel() && M.panel_term_tab;
        ui_tab *at = ui_tab_active();
        bool modes = !M.panel_term && at && at->kind == TAB_FILE && ui_file_previews(at->path);
        /* what the tabs have: the bar less its padding and every other part in it, each with its gap
         * (＋ after the tabs, the modes, maximize and close) */
        /* the tabs' box is exactly what the buttons leave (a FILL box grows to its content: a tab wider than the
         * room pushed maximize and close out of a narrow panel); inside it the tabs clip */
        float end = (modes ? 3 * (UI_BUTTON + UI_TAB_GAP) : 0) + 2 * (UI_BUTTON + UI_TAB_GAP) - UI_TAB_GAP;   /* modes, maximize, close */
        if (covered) end += UI_BUTTON + UI_TAB_GAP;
        if (right_was.w > end) end = right_was.w;
        float box = w - UI_TAB_INSET - PANEL_BAR_RIGHT - end - UI_TAB_GAP;
        if (box < 0) box = 0;
        float room = box - (UI_BUTTON + UI_TAB_GAP) - (term ? ui_tabs_pseudo_width(ui, TR(chat_terminal)) + UI_TAB_GAP : 0) - 8;
        if (room < 1) room = 1;   /* 0 would mean "no limit" to the strip */
        cui_box(ui, .dir = CUI_ROW, .width = CUI_PX(box), .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = UI_TAB_GAP, .clip = true) {
            if (term) {   /* the root's terminals: shown, or switched to; closed: hidden, the shells go on */
                int hit = ui_tabs_pseudo(ui, "pv-term", TR(chat_terminal), M.panel_term);
                if (hit == 2) ui_term_show(false);
                else if (hit == 1 && !M.panel_term) { M.panel_term = true; ui_term_panel_focus(ui_term_root()); }
            }
            for (int k = 0; k < n; k++) ui_tabs_strip(ui, leaves[k], room * shares[k]);
            if (ui_icon_button(ui, "panel-new", ICON_PLUS, UI_BUTTON, TR(panel_new_tab))) ui_picker_open(ui);
            ui_drag_area(ui, "drag-panel", CUI_FILL);   /* the rest: moves the window */
        }
        kit_toolbar(ui, "panel-bar-end", UI_TAB_GAP) {   /* measured: the tabs get the rest */
            if (!M.panel_term) ui_preview_modes(ui);   /* a Markdown file's source / split / preview */
            if (covered) ui_panel_changes_button(ui, covered);
            if (ui_icon_button(ui, "panel-max", M.panel_max ? ICON_RESTORE : ICON_MAXIMIZE, UI_BUTTON, M.panel_max ? TR(term_restore) : TR(term_maximize)))
                M.panel_max = !M.panel_max;
            if (ui_icon_button(ui, "panel-close", ICON_CLOSE, UI_BUTTON, TR(panel_close))) { M.panel_open = false; M.panel_max = false; }
            test_close = cui_last_rect(ui);
        }
    }
}

static void panel_content(cui_ctx *ui, float height) {
    ui_thread *t = model_thread(M.selected);
    if (M.panel_term && t && ui_term_in_panel()) {   /* the same terminals A shows under its content, never taller than the body */
        cui_box(ui, .width = CUI_FILL, .height = CUI_PX(height), .clip = true) { ui_term_panel(ui, ui_term_root(), height); }
        return;
    }
    if (!ui_tab_active()) { M.panel_open = false; return; }
    ui_main_panes(ui);
}

static char drew[8];   /* self test: "p" the page, "P" the panel, "M" maximized or covering */
const char *ui_workspace_test_drew(void) { return drew; }
int ui_workspace_test_squeezed(void) { return ui_split_test_squeezed("c-panel"); }
float ui_workspace_test_squeeze_span(void) { return ui_split_test_span("c-panel"); }

float ui_main_width(cui_ctx *ui) {   /* the main card's width: as laid out last frame, else from the window less the sidebar */
    float vw = cui_viewport_size(ui).x;
    float side = M.sidebar_shown ? (M.sidebar_width > 0 ? M.sidebar_width : UI_PANEL_WIDTH) : 0;
    float w = vw - side - UI_MARGIN - UI_GAP / 2;
    cui_rect laid = cui_get_rect(ui, cui_make_id(ui, "c-card"));
    return laid.w > 0 && laid.w < w + 1 ? laid.w : w;
}

/* 会话区与编辑面板 */

static ui_thread *page_thread;   /* this frame's: what the page shows (the selected thread, else the project's draft) */
static float page_card_w;        /* the card's width */
static int64_t reminder_target;

void ui_winter_open(int64_t thread) {
    ui_go_to_thread(thread);
    reminder_target = M.selected;
}

static bool page_cover;          /* the panel covers the page */
static float body_h;             /* the panel body's height, as laid out last frame */

/* which of the two the person is in (M.panel_front): a press in the panel, or in the page, as laid out last
 * frame. Not the keyboard focus: a press on the page's empty space or a scroll of its messages takes it from
 * the editor and gives it to nothing, and the status bar would flicker. A press on the divider moves neither. */
static bool press_was;
static int test_press;   /* self test: 1 the page, 2 the panel: a press at its middle on the next frame */
void ui_workspace_test_press(bool panel) { test_press = panel ? 2 : 1; }

static void front_follow_press(cui_ctx *ui) {
    bool down = cui_mouse_down(ui, CUI_MOUSE_LEFT), pressed = down && !press_was;
    press_was = down;
    cui_rect page = cui_get_rect(ui, cui_make_id(ui, "c-page")), panel = cui_get_rect(ui, cui_make_id(ui, "c-panel"));
    cui_vec2 m = cui_mouse_pos(ui);
    if (test_press) {
        cui_rect r = test_press == 2 ? panel : page;
        m = (cui_vec2){ r.x + r.w / 2, r.y + r.h / 2 };
        pressed = true;
        test_press = 0;
    }
    if (!pressed) return;
    if (panel.w > 0 && m.x >= panel.x && m.x < panel.x + panel.w && m.y >= panel.y && m.y < panel.y + panel.h) M.panel_front = true;
    else if (page.w > 0 && m.x >= page.x && m.x < page.x + page.w && m.y >= page.y && m.y < page.y + page.h) M.panel_front = false;
}

bool ui_panel_in_front(void) { return M.panel_front || page_cover; }   /* covering the page, the panel is all there is */

/* the card: the page and the panel beside it, quick open over them; what they need this frame */
void ui_workspace_card(cui_ctx *ui, cui_box *b) {
    follow();
    front_follow_press(ui);
    drew[0] = 0;
    float vw = cui_viewport_size(ui).x;
    float side = M.sidebar_shown ? (M.sidebar_width > 0 ? M.sidebar_width : UI_PANEL_WIDTH) : 0;
    float card_w = vw - side - UI_MARGIN - UI_GAP / 2;
    /* the card's width as last laid out: the estimate from the window ran past it while the window or the
     * sidebar changed width, and the panel, that much too wide, had its right end (maximize, close) cut off */
    cui_rect laid = cui_get_rect(ui, cui_make_id(ui, "c-card"));
    if (laid.w > 0) card_w = laid.w;
    test_card = laid;
    test_page = cui_get_rect(ui, cui_make_id(ui, "c-page"));
    page_thread = ui_shown_thread();
    /* 仅处理用户点过的提醒。切项目恢复完面板后，只收起遮住对话的部分。 */
    if (reminder_target && reminder_target == M.selected) {
        if (card_w < PAGE_NARROW || M.panel_max) M.panel_open = M.panel_max = false;
        if (ui_sidebar_floats(ui, ui_dock_rail_width(ui))) M.sidebar_shown = false;
        M.panel_front = false;
    }
    reminder_target = 0;
    page_card_w = card_w;
    *b = (cui_box){ .id = "c-card", .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL };
}

/* the page and the panel (ui/layout/split.c): the panel laid out at its full width and revealed as it grows (160
 * ms); a card too narrow, or the panel maximized and settled, the panel covers the page at once; maximizing and
 * restoring take 220 ms on an ease (a spring jumped most of the way in two frames and read as a hitch): the
 * panel widens to the card, the page keeps its width, clipped and fading out */
void ui_workspace_split(cui_ctx *ui, ui_split_opts *o) {
    float card_w = page_card_w;
    bool open = M.panel_open && M.nprojects && !ui_bot_page_bot(page_thread);   /* (the bot page has its own panel) */
    float k = kit_fold_progress(ui, "c-panel-fold", open);
    float kx = kit_ease_progress(ui, "c-panel-max", open && M.panel_max);
    bool cover = open && (kx >= 0.998f || card_w < PAGE_NARROW);
    float space = card_w - UI_SPLIT_GRIP;
    float page_w = M.bench_page_width > 0 ? M.bench_page_width : roundf(space / 2);
    float limit = space - PANEL_MIN;
    if (page_w > limit) page_w = limit;
    if (page_w < PAGE_MIN) page_w = PAGE_MIN;
    page_cover = cover;
    *o = (ui_split_opts){ .total = card_w, .size = space - page_w, .k = k, .kmax = kx, .whole = cover, .div = UI_DIV_GRIP,
                          .div_id = "page-split", .drag = &M.bench_page_width, .drag_from = page_w, .drag_min = PAGE_MIN,
                          .drag_max = limit, .reset_on_double_click = true, .side = { .id = "c-panel" }, .other = { .id = "c-page" } };
}

void ui_workspace_chat(cui_ctx *ui) {
    strcat(drew, "p");
    ui_conversation_of(ui, page_thread, true);
}

/* the panel's bar and the line under it */
void ui_panel_head(cui_ctx *ui) {
    const ui_split_info *i = ui_split_now();
    strcat(drew, page_cover ? "M" : "P");
    panel_bar(ui, i ? i->len : 0, page_cover ? page_thread : NULL);
    cui_box(ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = ui_c(ui_pal()->separator)) {}   /* 1 px: the body's height below counts on it */
}

/* the panel's body: its height as laid out last frame (the terminal is as high as it is given; the first frame's
 * from the window, less the card's bars) */
void ui_panel_body(cui_ctx *ui, cui_box *b) {
    body_h = cui_get_rect(ui, cui_make_id(ui, "panel-body")).h;
    if (body_h <= 0) body_h = cui_viewport_size(ui).y - UI_MARGIN - UI_STATUS - UI_TOP_BAR - 1 - (M.sidebar_shown ? 0 : UI_TOP_BAR);
    *b = (cui_box){ .id = "panel-body", .width = CUI_FILL, .height = CUI_FILL, .clip = true };
}

void ui_panel_content(cui_ctx *ui) { panel_content(ui, body_h); }
void ui_workspace_picker(cui_ctx *ui) { ui_picker(ui, page_card_w); }
