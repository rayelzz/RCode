/* The window, laid out like T3 Code: projects and threads on the left, the
 * conversation in the middle with the composer and terminal under it, and the
 * changes panel on the right. See ui_internal.h for the parts. */
#include "ui/view.h"
#include "os/wake.h"
#include "os/notify.h"
#include "ui/term/term.h"
#include "ui/ui_internal.h"
#include <string.h>
#include "proto/link.h"
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

static void shortcuts(cui_ctx *ui) {
    int64_t troot = ui_term_root();
    ui_thread *t = model_thread(M.selected);
    /* the bindings in force (keys.c: the person's, else the defaults; F4) */
    if (troot && ui_key(ui, UI_K_TERMINAL)) ui_toggle_terminal(troot);   /* also from inside the terminal */
    if (ui_key(ui, UI_K_COMMANDS)) ui_palette_open(ui);   /* the command palette */
    else if (ui_key(ui, UI_K_GO_TO_FILE)) ui_picker_open(ui);   /* also from the editor */
    if (ui_key(ui, UI_K_SETTINGS)) ui_settings_open(-1);
    /* the interface's size, from the editor and the terminal too; ⇧⌘= (⌘+) as ⌘= while that is the binding */
    if (ui_key(ui, UI_K_ZOOM_IN) || (!ui_key_is_own(UI_K_ZOOM_IN) && cui_shortcut(ui, CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_EQUAL))) ui_zoom_step(1);
    else if (ui_key(ui, UI_K_ZOOM_OUT)) ui_zoom_step(-1);
    else if (ui_key(ui, UI_K_ZOOM_RESET)) ui_zoom_step(0);
    if (ui_key(ui, UI_K_FIND_IN_FILES)) { M.sidebar_view = VIEW_SEARCH; M.sidebar_shown = true; ui_search_focus(); }
    if (ui_key(ui, UI_K_FORWARD)) ui_nav_forward();   /* back and forward (session.c), from the editor too */
    else if (ui_key(ui, UI_K_BACK)) ui_nav_back();
    if (cui_wants_keyboard(ui)) return;
    static const int views[3] = { UI_K_VIEW_FILES, UI_K_VIEW_SEARCH, UI_K_VIEW_GIT };
    for (int i = 0; i < 3; i++)
        if (ui_key(ui, views[i])) ui_set_view(ui, i);
    if (ui_key(ui, UI_K_DOCK)) ui_dock_key_open(ui);
    if (ui_key(ui, UI_K_NEXT_WAITING)) ui_dock_next_waiting();
    for (int k = 0; k < 9; k++) if (ui_key(ui, UI_K_PROJECT_1 + k)) ui_dock_project(k + 1);
    if (ui_key(ui, UI_K_THREADS)) M.sidebar_shown = !M.sidebar_shown;
    if (ui_key(ui, UI_K_NEW_THREAD)) {
        int64_t p = t ? t->project : (M.nprojects ? M.projects[0].id : 0);
        if (p) ui_new_thread(p, false);
    }
    if (t && ui_key(ui, UI_K_CHANGES)) ui_toggle_changes(t);
    if (ui_key(ui, UI_K_CLOSE_TAB) && M.active_tab >= 0) ui_tab_close(M.active_tab);
    if (ui_key(ui, UI_K_SPLIT)) ui_split_active();
    if (t && ui_key(ui, UI_K_FILES_BESIDE)) ui_set_view(ui, VIEW_FILES);
}

/* Badge = approvals waiting anywhere; bounce when one appears or a turn ends
 * while the window is in the background. */
static void attention(cui_ctx *ui) {
    static int last_pending = -1, last_busy = 0;
    int pending = 0, busy = 0;
    for (int i = 0; i < M.nthreads; i++) {
        ui_thread *t = M.threads[i];
        busy += ui_thread_busy(t);
        pending += t->pending;   /* the core's count: a thread's items may not be here */
    }
    bool away = !cui_window_focused(ui);
    if (pending != last_pending || busy < last_busy)
        yc_attention(pending, away && (pending > last_pending || busy < last_busy));
    last_pending = pending;
    last_busy = busy;
}

/* System notifications (os/notify.h; PREF_NOTIFY): a turn done, a turn failed, a request waiting, for a thread the
 * person is not looking at (the window in the background, or another thread shown). A request alone in its
 * thread, with an allow and a reject, gets those as the notification's buttons; answered there, it is answered
 * here as the card would. Ids: "ask-<thread>-<seq>", "end-<thread>". */
static void (*notify_sink)(const char *id, const char *title, const char *body, bool ask);   /* self test: posts go here */
static struct { char id[64]; int action; } test_answer;

void ui_notify_test(void (*sink)(const char *id, const char *title, const char *body, bool ask)) { notify_sink = sink; }
static int looking_test = -1;   /* self test: 1 the window counts as in front for "seen" (CMD_THREAD_SEEN), 0 as not; -1 as it is */
void ui_seen_test(int looking) { looking_test = looking; }
void ui_notify_test_answer(const char *id, int action) { yc_snprintf(test_answer.id, sizeof test_answer.id, "%s", id); test_answer.action = action; }

static void post(const char *id, const char *title, const char *body, bool ask) {
    if (notify_sink) notify_sink(id, title, body, ask);
    else yc_notify_post(id, title, body, ask);
}

/* a program in a terminal asked for one (OSC 9 / 777; term.c, which checks nobody looks at it): opened, the terminal shown */
bool ui_notify_away_test(void) { return notify_sink != NULL; }   /* self test: as if looking elsewhere (as below) */

void ui_notify_terminal(int64_t root, int slot, const char *title, const char *body) {
    char id[64];
    yc_snprintf(id, sizeof id, "term-%lld-%d", (long long)root, slot);
    post(id, title, body, false);
}

static void notify_answer(const char *id, int action) {
    long long th = 0;
    int seq = 0;
    if (sscanf(id, "ask-%lld-%d", &th, &seq) == 2) {
        ui_thread *t = model_thread(th);
        if (!t) return;
        if (action == YC_NOTIFY_OPEN || t->ask_seq != seq) { ui_go_to_thread(t->id); return; }   /* opened, or answered meanwhile: its project, it */
        ui_ask_option o[UI_ASK_OPTIONS];
        int n = ui_ask_options(t, o, UI_ASK_OPTIONS);
        for (int k = 0; k < n; k++)
            if (o[k].role == (action == YC_NOTIFY_ALLOW ? UI_ASK_ALLOW : UI_ASK_REJECT)) { ui_ask_answer(t, o[k].id); return; }
    } else if (sscanf(id, "end-%lld", &th) == 1 && model_thread(th)) ui_go_to_thread(th);   /* 12-10: its project switched to */
    else if (sscanf(id, "term-%lld-%d", &th, &seq) == 2) { ui_go_to_root(th); ui_term_show(true); term_focus(th, seq); }   /* its folder's project first */
}

static void notifications(cui_ctx *ui) {
    static bool inited;
    if (!inited) { inited = true; yc_notify_init(TR(notify_allow), TR(notify_reject)); }
    char aid[128];
    int action;
    while (yc_notify_take(aid, sizeof aid, &action)) notify_answer(aid, action);
    if (test_answer.id[0]) { notify_answer(test_answer.id, test_answer.action); test_answer.id[0] = 0; }
    /* F11: three switches: a turn finished, one failed, a request waiting */
    bool on_done = ui_pref(PREF_NOTIFY), on_failed = ui_pref(PREF_NOTIFY_FAILED), on_wait = ui_pref(PREF_NOTIFY_WAITING);
    bool winter = ui_pref(PREF_WINTER);
    bool away = !cui_window_focused(ui) || notify_sink;   /* self test: as if looking elsewhere */
    ui_thread *shown = ui_shown_thread();
    /* batch 14 D1: a turn's end looked at (the window in front, on its thread): no longer "done, not seen" in its project's
     * summary (the core keeps it: another window, and the next start, know it too) */
    if (shown && !shown->is_draft && (looking_test >= 0 ? looking_test == 1 : !away) && !ui_thread_busy(shown) && shown->turn_count > shown->seen_sent) {
        shown->seen_sent = shown->turn_count;
        ui_cmd(CMD_THREAD_SEEN, 0, shown->id, NULL, NULL, shown->turn_count, 0);
    }
    /* changes are accepted by default: a turn waiting for review is accepted once its thread is looked at (the window in front,
     * on it; the review may come after the turn's end, from the checkpoint job, so it is checked apart from "seen") */
    if (shown && !shown->is_draft && (looking_test >= 0 ? looking_test == 1 : !away) && shown->review.turn &&
        shown->review.turn != shown->reviewed_sent) {
        shown->reviewed_sent = shown->review.turn;
        ui_cmd(CMD_REVIEWED, 0, shown->id, NULL, NULL, shown->review.turn, 0);
    }
    for (int i = 0; i < M.nthreads + M.nsubs; i++) {
        ui_thread *t = i < M.nthreads ? M.threads[i] : M.subs[i-M.nthreads];
        if (t->parent || (t->fork.side && t->archived)) continue;
        bool beside = shown && t->fork.side && shown->sub_view == t->id;
        if (beside && !away && !ui_thread_busy(t) && t->turn_count > t->seen_sent) {
            t->seen_sent = t->turn_count;
            ui_cmd(CMD_THREAD_SEEN, 0, t->id, NULL, NULL, t->turn_count, 0);
        }
        if (winter) ui_winter_note(t, !away && (t == shown || beside));
        if (!t->note_seen) {   /* first seen: what it is doing now is not news (B4: kept on the thread, no table) */
            t->note_seen = true;
            t->note_status = t->status;
            t->note_turn = t->turn_count;
            t->note_ask = t->ask_seq;
            continue;
        }
        bool looking = !away && (t == shown || beside);
        char id[64], title[256];
        const char *name = t->title ? t->title : TR(common_thread);
        if (t->ask_seq && t->ask_seq != t->note_ask && on_wait && !looking) {   /* a request waiting */
            ui_ask_option o[UI_ASK_OPTIONS];
            int n = ui_ask_options(t, o, UI_ASK_OPTIONS), allow = 0, reject = 0;
            for (int j = 0; j < n; j++) { allow += o[j].role == UI_ASK_ALLOW; reject += o[j].role == UI_ASK_REJECT; }
            char body[512];
            const char *detail = ui_ask_is_form(t) ? NULL : t->ask_detail;   /* questions: the first one's text (the title) */
            yc_snprintf(body, sizeof body, "%s%s%s", t->ask_title ? yc_tr_core_rot(t->ask_title) : "", detail ? "\n" : "", detail ? detail : "");
            yc_snprintf(id, sizeof id, "ask-%lld-%d", (long long)t->id, t->ask_seq);
            TRF(title, sizeof title, notify_ask, TS("title", name));
            post(id, title, body, t->pending == 1 && allow && reject);   /* the buttons only when it is the one request */
        }
        if (t->note_ask && t->note_ask != t->ask_seq && !notify_sink) {   /* answered (here or there): its notification goes */
            yc_snprintf(id, sizeof id, "ask-%lld-%d", (long long)t->id, t->note_ask);
            yc_notify_remove(id);
        }
        bool was = t->note_status == TH_RUNNING || t->note_status == TH_STARTING, now = t->status == TH_RUNNING || t->status == TH_STARTING;
        if (was && !now && !looking && ((t->status == TH_IDLE && on_done) || (t->status == TH_ERROR && on_failed))) {   /* a turn's end */
            const ui_project *p = model_project(t->project);
            yc_snprintf(id, sizeof id, "end-%lld", (long long)t->id);
            if (t->status == TH_ERROR) TRF(title, sizeof title, notify_failed, TS("title", name));
            else TRF(title, sizeof title, notify_done, TS("title", name));
            post(id, title, p && p->name ? p->name : "", false);
        }
        t->note_status = t->status;
        t->note_turn = t->turn_count;
        t->note_ask = t->ask_seq;
    }
}

static void toasts(cui_ctx *ui) {
    if (!M.toast_text) return;
    kit_toast(ui, yc_tr_core_rot(M.toast_text), M.toast_tone);   /* the core's ids in this language */

    free(M.toast_text);
    M.toast_text = NULL;
}

/* The main card under its top bar: the conversation, and beside it the
 * changes or a file (until they become tabs of their own). */
static void main_content(cui_ctx *ui);

/* ⌘\: the active tab moves into a new pane on the right of its own (when its pane has others) */
void ui_split_active(void) {
    int a = M.active_tab;
    if (a < 0) return;
    int others = 0;
    for (int i = 0; i < M.ntabs; i++) others += i != a && M.tabs[i].pane == M.tabs[a].pane;
    if (!others) return;
    int leaf = ui_pane_split(M.tabs[a].pane, 0, a);
    if (leaf >= 0) ui_tab_activate(a);
}

/* one pane: its own row of tabs unless they are in the top bar, then its tab; the focused
 * pane's as it always was, the others' as they were last drawn */
static void pane_leaf(cui_ctx *ui, int leaf) {
    bool focused = leaf == ui_pane_focused() || ui_panes_count() == 1;
    if (!ui_pane_in_top_row(leaf)) {
        kit_separator(ui);
        char rid[24];
        yc_snprintf(rid, sizeof rid, "pane-tabs-%d", leaf);
        cui_rect last = cui_get_rect(ui, cui_make_id(ui, rid));
        cui_row(ui, .id = rid, .width = CUI_FILL, .height = CUI_PX(UI_TOP_BAR), .glass = true, .align = CUI_ALIGN_CENTER, .pad_left = UI_TAB_INSET, .gap = UI_TAB_GAP, .clip = true) {
            ui_tabs_strip(ui, leaf, last.w > 0 ? last.w - 2 * UI_TAB_INSET : 0);
        }
    }
    int ti = ui_pane_tab(leaf);
    ui_tab *tab = ti >= 0 ? &M.tabs[ti] : NULL;
    ui_editor_use(leaf);
    if (focused) main_content(ui);
    else if (tab && tab->kind == TAB_FILE) ui_editor_view_idle(ui, tab);
    else if (tab)
        cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
            char title[200];
            if (tab->kind == TAB_PANEL) ui_panel_title(tab->path, title, sizeof title);
            else yc_snprintf(title, sizeof title, "%s", tab->kind == TAB_FORGE ? TR(forge_title) : TR(common_changes));
            kit_text(ui, title, .tone = KIT_TONE_DIM);
        }
    ui_editor_use(ui_pane_focused());
}

/* 编辑面板里的分栏。 */
void ui_main_panes(cui_ctx *ui) { ui_panes_draw(ui, pane_leaf); }

static void main_content(cui_ctx *ui) {
    ui_tab *tab = ui_tab_active();
    if (tab && tab->kind==TAB_FILE && M.outline_place) {
        bool right=M.outline_place==2 && M.bench_outline_open;
        float height=M.bench_outline_open?198:UI_BENCH_OUTLINE;
        cui_box(ui,.dir=right?CUI_ROW:CUI_COLUMN,.width=CUI_FILL,.height=CUI_FILL,.clip=true) {
            cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.clip=true) { ui_file_view(ui); }
            cui_box(ui,.width=right?CUI_PX(1):CUI_FILL,.height=right?CUI_FILL:CUI_PX(1),.bg=ui_c(ui_pal()->separator)) {}
            cui_column(ui,.width=right?CUI_PX(228):CUI_FILL,.height=right?CUI_FILL:CUI_PX(height),.clip=true) {
                ui_bench_outline_header(ui,M.bench_outline_open?1:0);
                if (M.bench_outline_open) ui_outline_rows(ui,CUI_FILL);
            }
        }
    } else if (tab && tab->kind==TAB_FILE) ui_file_view(ui);
    else if (tab && tab->kind == TAB_DIFF) ui_diff_tab(ui);
    else if (tab && tab->kind == TAB_FORGE) ui_forge_tab(ui);
    else if (tab && tab->kind == TAB_PANEL) ui_panel_tab(ui);
}

/* The link to a core process down or stuck (research/rcode-core拆分设计.html 11, 14): a strip at the top of the window,
 * over the page and taking no input; what is shown stays (it is not emptied, no skeletons): the data is old meanwhile.
 * Ending a core that does not answer is in the command palette. */
typedef struct { char text[200]; bool error; } banner_paint;

static void paint_banner(cui_ctx *ui, cui_rect r, void *user) {
    const banner_paint *b = user;
    const yc_palette *p = ui_pal();
    float w = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, b->text, -1).width + 28;
    cui_rect band = { r.x + (r.w - w) / 2, r.y + 8, w, 26 };
    cui_draw_rect(ui, band, CUI_CORNERS(13), ui_c(b->error ? p->error : p->text));
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ band.x + 14, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, band.y, band.h) }, ui_c(p->frame_bg),
                  b->text, -1);
}

/* seconds the core stays silent after the link calls it stuck (15 s, ui/link_socket.c) before the banner suggests ending
 * it: a core the system throttles or a busy machine starves answers again by itself (2026-12-09), and ending it would
 * stop the agents that run in it; until then the banner only says it waits */
#define LINK_STUCK_LONG 45.0

static void link_banner(cui_ctx *ui) {
    static double stuck_since;   /* cui_time when the link was first seen stuck, 0 not stuck */
    int s = yc_link_state();
    if (s != YC_LINK_STUCK) stuck_since = 0;
    else if (!stuck_since) stuck_since = cui_time(ui);
    if (s == YC_LINK_UP || s == YC_LINK_LOCAL) return;
    if (s == YC_LINK_CONNECTING && !M.link_state && !ui_remote()) return;
    bool long_stuck = s == YC_LINK_STUCK && cui_time(ui) - stuck_since >= LINK_STUCK_LONG;
    banner_paint b;
    memset(&b, 0, sizeof b);
    yc_snprintf(b.text, sizeof b.text, "%s", ui_remote() ? TR(remote_offline) : s != YC_LINK_STUCK ? TR(app_link_down) : long_stuck ? TR(app_link_stuck) : TR(app_link_slow));
    b.error = long_stuck;
    cui_paint_overlay(ui, paint_banner, &b, sizeof b);
    cui_request_wakeup(ui, 0.25f);   /* the link's state changes without an event to the UI thread (it is read here) */
}

void view_frame(cui_ctx *ui) {
    ui_tabs_sync();
    shortcuts(ui);
    ui_winter_begin(ui);
    ui_window(ui);
    ui_reveal_frame(ui);
    ui_links_frame(ui);   /* a followed link waiting for the folder's file index */
    ui_side_dialogs(ui);
    ui_dialogs(ui);
    ui_bot_dialog(ui);
    ui_role_dialog(ui);   /* batch 8 */
    ui_role_delete_dialog(ui);
    ui_skill_dialogs(ui);   /* J31 */
    ui_plugin_dialogs(ui);
    ui_mcp_dialog(ui);      /* step 5 */
    ui_paste_drain(ui);     /* U19: pastes made PNG on their thread (whether or not a composer is on screen) */
    ui_menubar_frame(ui);   /* L7: the macOS menus kept up with the language and the shortcuts; a pick run */
    ui_bot_automations_dialog(ui);
    ui_bot_memory_dialog(ui);
    ui_bot_page_dialogs(ui);
    ui_conflicts_dialog(ui);
    ui_setup_dialog(ui);
    ui_history_dialog(ui);
    ui_import_dialog(ui);
    ui_delete_dialog(ui);
    ui_settings_window(ui);
#ifdef _WIN32
    ui_win_tools_frame(ui);
#endif
    ui_draft_dialog(ui);
    ui_panel_dialogs(ui);
    ui_shortcut_frame();
    ui_update_frame(ui);   /* a new version found, or downloaded: asked once */
    toasts(ui);
    link_banner(ui);
    attention(ui);
    notifications(ui);
    ui_winter_end(ui);
}
