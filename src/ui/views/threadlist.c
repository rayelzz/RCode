/* 当前项目的会话列表。待处理请求可在行内答复，更多会话通过弹层查看。 */
#include "ui/ui_internal.h"
#include "ui/views/thread_agents.h"
#include "ui/look/bench_style.h"
#include "ui/look/winter.h"
#include "base/util.h"   /* (strncasecmp under MSVC) */
#include "ui/res.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

#define THREADS_SHOWN 5         /* a project's rows before "Show N more" */
#define FLAT_ROWS_MOST 60       /* rows shown at most however high the list is dragged, then "N more" */
#define NAME_FADE 20.0f
#define SPIN_SPEED 1.25f
#define ASK_BUTTON_H 20.0f
#define MORE_ROWS 12            /* the "N more…" popover's list, in rows; past it, it scrolls */
#define MORE_WIDTH 320.0f
#define MORE_LISTED 4096        /* the popover's rows at most (a project with more: the newest; the search finds the rest from the list's own search) */

/* the list-level groups folded (kept across runs: session.c "folds"): waiting, pinned, snoozed, archived */
static bool list_closed[4] = { false, false, true, true };
#define waiting_closed list_closed[0]
int ui_thread_list_folds(bool **out, int cap) {
    int n = 0;
    for (int i = 0; i < 4 && n < cap; i++) out[n++] = &list_closed[i];
    return n;
}
static int64_t test_answer;     /* self test: the row of this thread answers as a click on its allow would */
static int64_t test_hover;      /* self test: this thread's row as hovered */
static int answered;            /* self test: requests answered from a row */
static int64_t test_open;       /* self test: this thread's row as clicked */
void ui_thread_list_test_open(int64_t thread) { test_open = thread; }

void ui_thread_list_test_answer(int64_t thread) { test_answer = thread; }
void ui_thread_list_test_hover(int64_t thread) { test_hover = thread; }
int ui_thread_list_test_answered(void) { return answered; }

static bool waiting(const ui_thread *t) { return t->pending > 0 || t->sent_waiting > 0; }   /* the core's counts (EV_SUMMARY; J18: one it drives waits too) */

/* 会话列表跟随当前项目。 */
static bool listed(const ui_thread *t) {
    if (t->driven) return false;   /* J19: a thread sent out has no row: its driver's row counts it */
    ui_project *cur = model_current_project();
    return !cur || t->project == cur->id;
}

/* out of its project's group: pinned (the pinned group shows it), archived, snoozed (their groups at the foot) */
static bool set_apart(const ui_thread *t) { return t->pinned || t->archived || t->snooze_until > 0; }

/* the last pin, archive or snooze, undone from the line over the list for UNDO_SECONDS */
#define UNDO_SECONDS 5.0
static struct { int64_t thread; int what; int64_t was; char label[200]; double at; } undo;

static void mark(ui_thread *t, int what, int64_t value, int label_id) {
    undo.thread = t->id;
    undo.what = what;
    undo.was = what == YC_MARK_PIN ? t->pinned : what == YC_MARK_ARCHIVE ? t->archived : t->snooze_until;
    yc_tr_fmt(undo.label, sizeof undo.label, label_id, 1, (const yc_targ[]){ TS("title", t->title ? t->title : TR(common_thread)) });
    undo.at = yc_now();
    ui_cmd(CMD_THREAD_MARK, 0, t->id, NULL, NULL, what, (int)value);
}

void ui_thread_list_test_mark(int64_t thread, int what, int64_t value) {   /* self test: as the menu would */
    ui_thread *t = model_thread(thread);
    if (t) mark(t, what, value, what == YC_MARK_PIN ? TR_threads_pinned_note : what == YC_MARK_ARCHIVE ? TR_threads_archived_note : TR_threads_snoozed_note);
}
void ui_thread_list_test_undo(void) { if (undo.thread) ui_cmd(CMD_THREAD_MARK, 0, undo.thread, NULL, NULL, undo.what, (int)undo.was); undo.thread = 0; }

/* tomorrow at 9 (local) */
static int64_t tomorrow_morning(void) {
    time_t now = time(NULL);
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &now);
#else
    localtime_r(&now, &lt);
#endif
    lt.tm_mday += 1;
    lt.tm_hour = 9;
    lt.tm_min = lt.tm_sec = 0;
    return (int64_t)mktime(&lt);
}

static struct { bool open; int64_t thread; int what; } confirm_mark;

static void request_mark(ui_thread *t,int what) {
    bool pin=what==YC_MARK_PIN;
    if ((pin && t->pinned && ui_pref(PREF_CONFIRM_UNPIN)) || (!pin && !t->archived && ui_pref(PREF_CONFIRM_ARCHIVE))) {
        confirm_mark.open=true;
        confirm_mark.thread=t->id;
        confirm_mark.what=what;
        return;
    }
    if (pin) mark(t,what,!t->pinned,t->pinned ? TR_threads_unpinned_note : TR_threads_pinned_note);
    else mark(t,what,!t->archived,t->archived ? TR_threads_unarchived_note : TR_threads_archived_note);
}

static void confirm_mark_dialog(cui_ctx *ui) {
    if (!confirm_mark.open) return;
    ui_thread *t=model_thread(confirm_mark.thread);
    bool pin=confirm_mark.what==YC_MARK_PIN;
    if (!t || (pin ? !t->pinned : t->archived)) { confirm_mark.open=false; return; }
    kit_dialog(ui,pin ? TR(settings_unpin_prompt) : TR(settings_archive_prompt),&confirm_mark.open,.width=400,.description=t->title) {
        kit_dialog_footer(ui) {
            if (kit_button(ui,"cancel",TR(common_cancel),KIT_BUTTON_GHOST,true)) confirm_mark.open=false;
            if (kit_button(ui,"confirm",pin ? TR(threads_unpin) : TR(threads_archive),KIT_BUTTON_PRIMARY,true)) {
                mark(t,confirm_mark.what,!pin,pin ? TR_threads_unpinned_note : TR_threads_archived_note);
                confirm_mark.open=false;
            }
        }
    }
}

static void thread_menu(cui_ctx *ui, ui_thread *t) {
    if (kit_menu_item(ui, t->pinned ? TR(threads_unpin) : TR(threads_pin), .icon = CUI_ICON_BOOKMARK))
        request_mark(t,YC_MARK_PIN);
    if (t->snooze_until) {
        if (kit_menu_item(ui, TR(threads_unsnooze), .icon = CUI_ICON_CLOCK)) mark(t, YC_MARK_SNOOZE, 0, TR_threads_unsnoozed_note);
    } else {
        if (kit_menu_item(ui, TR(threads_snooze_hour), .icon = CUI_ICON_CLOCK)) mark(t, YC_MARK_SNOOZE, (int64_t)time(NULL) + 3600, TR_threads_snoozed_note);
        if (kit_menu_item(ui, TR(threads_snooze_tomorrow), .icon = CUI_ICON_CLOCK)) mark(t, YC_MARK_SNOOZE, tomorrow_morning(), TR_threads_snoozed_note);
    }
    if (kit_menu_item(ui, t->archived ? TR(threads_unarchive) : TR(threads_archive), .icon = CUI_ICON_ARCHIVE))
        request_mark(t,YC_MARK_ARCHIVE);
    kit_menu_separator(ui);
    if (kit_menu_item(ui, TR(common_rename), .icon = CUI_ICON_SQUARE_PEN)) ui_start_rename(t);
    if (kit_menu_item(ui, TR(sidebar_delete_thread), .icon = CUI_ICON_TRASH_2, .danger = true)) ui_delete_thread(t);
}

/* ---- deleting a thread with a worktree of its own: what it takes, and whether the worktree goes too ---- */

static struct { bool open, with_wt, with_branch, stop_kids; int64_t thread; } DEL;   /* with_branch: its branch too, its own commits with it */   /* stop_kids: G44, the threads it started that work stopped too */
static int64_t test_delete_answer = -1;   /* self test: the dialog answered (1 with the worktree, 0 without) */

void ui_delete_thread(ui_thread *t) {
    bool wt = t->worktree && t->wt_state != YC_WT_PREPARING;
    if (!wt && !t->nbg && !ui_side_count(t)) { ui_cmd(CMD_DELETE_THREAD, 0, t->id, NULL, NULL, 0, 0); return; }   /* (background tasks: asked, they stop) */
    DEL.open = true;
    DEL.thread = t->id;
    DEL.with_wt = true;
    DEL.with_branch = false;
    DEL.stop_kids = true;
}

void ui_delete_test_answer(bool with_worktree) { test_delete_answer = with_worktree; }
void ui_delete_test_answer_branch(void) { test_delete_answer = 2; }   /* self test: its worktree and its branch */
bool ui_delete_test_open(void) { return DEL.open; }

void ui_delete_dialog(cui_ctx *ui) {
    confirm_mark_dialog(ui);
    if (!DEL.open) return;
    ui_thread *t = model_thread(DEL.thread);
    if (!t) { DEL.open = false; return; }
    bool wt = t->worktree && t->wt_state != YC_WT_PREPARING;   /* else asked for its background tasks only */
    static const ui_res none;
    const ui_res *r = wt ? ui_res_use((yc_rkey){ RK_WTSUMMARY, t->id, 0, NULL }, YC_PRIO_VISIBLE) : &none;
    int deletable = 0, changed = 0, ahead = 0, nig = 0;
    long long bytes = 0;
    const char *names = NULL;
    if (r->blob) {
        const char *p = r->blob;
        sscanf(p, "deletable\t%d", &deletable);
        const char *c = strstr(p, "\nchanged\t"), *a = strstr(p, "\nahead\t"), *g = strstr(p, "\nignored\t");
        if (c) changed = atoi(c + 9);
        if (a) ahead = atoi(a + 7);
        if (g) { sscanf(g + 9, "%d\t%lld", &nig, &bytes); names = strchr(g + 1, '\n'); if (names) names++; }
    }
    kit_dialog(ui, TR(threads_delete_title), &DEL.open, .width = 460, .description = TR(threads_delete_desc)) {
        int sides = ui_side_count(t);
        if (sides) {
            char note[180];
            TRF(note, sizeof note, chat_side_delete, TN("n", sides));
            kit_text(ui, note, .fill = true, .tone = KIT_TONE_WARNING);
        }
        if (!wt) {}
        else if (!r->blob && r->state != RS_ERROR) kit_skeleton(ui, "del-loading", 3, 18, 0, r->loading_since);
        else if (r->state == RS_ERROR && !r->blob) kit_text(ui, r->error ? r->error : "", .small = true, .tone = KIT_TONE_ERROR, .fill = true);
        else if (!deletable) kit_text(ui, TR(threads_delete_wt_shared), .small = true, .tone = KIT_TONE_MUTED, .fill = true);
        else {
            kit_checkbox(ui, "del-wt", TR(threads_delete_wt), &DEL.with_wt);
            if (DEL.with_wt && (changed || ahead || nig)) cui_column(ui, .width = CUI_FILL, .gap = 4, .pad_left = KIT_CHILD_INDENT) {
                char line[200];
                if (changed) { TRF(line, sizeof line, threads_delete_changed, TN("n", changed)); kit_text(ui, line, .small = true, .tone = KIT_TONE_MUTED, .fill = true); }
                if (ahead) {
                    TRF(line, sizeof line, threads_delete_ahead, TN("n", ahead), TS("branch", t->branch ? t->branch : ""));
                    kit_text(ui, line, .small = true, .tone = KIT_TONE_MUTED, .fill = true);
                    TRF(line, sizeof line, threads_delete_branch, TS("branch", t->branch ? t->branch : ""), TN("n", ahead));   /* the only -D: said plainly */
                    kit_checkbox(ui, "del-branch", line, &DEL.with_branch);
                }
                if (nig) {
                    char size[32];
                    if (bytes >= (1 << 20)) yc_snprintf(size, sizeof size, "%.1f MB", bytes / 1048576.0); else yc_snprintf(size, sizeof size, "%lld KB", (bytes + 1023) / 1024);
                    TRF(line, sizeof line, threads_delete_ignored, TN("n", nig), TS("size", size));
                    kit_text(ui, line, .small = true, .tone = KIT_TONE_WARNING, .fill = true);
                    for (const char *q = names; q && *q;) {   /* the first few, as they are */
                        const char *nl = strchr(q, '\n');
                        size_t n = nl ? (size_t)(nl - q) : strlen(q);
                        char name[160];
                        yc_snprintf(name, sizeof name, "%.*s", (int)(n < sizeof name - 1 ? n : sizeof name - 1), q);
                        kit_text(ui, name, .small = true, .mono = true, .tone = KIT_TONE_MUTED, .nowrap = true, .fill = true);
                        q = nl ? nl + 1 : q + n;
                    }
                }
            }
        }
        if (t->nbg) {   /* its agent's background tasks end with it */
            char line[160];
            TRF(line, sizeof line, threads_delete_background, TN("n", t->nbg));
            kit_text(ui, line, .small = true, .tone = KIT_TONE_WARNING, .fill = true);
        }
        if (ui_started_running(t, NULL, 0)) {   /* G44: the threads it started still working, stopped with it (ticked) */
            ui_started_list(ui, t);
            kit_checkbox(ui, "del-kids", TR(dialog_stop_children), &DEL.stop_kids);
        }
        kit_dialog_footer(ui) {
            if (kit_button(ui, "del-cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) DEL.open = false;
            bool go = kit_button(ui, "del-ok", TR(threads_delete_ok), KIT_BUTTON_DANGER, !wt || r->blob || r->state == RS_ERROR);
            if (test_delete_answer >= 0 && (r->blob || !wt)) { go = true; DEL.with_wt = test_delete_answer >= 1; DEL.with_branch = test_delete_answer == 2; test_delete_answer = -1; }
            if (go) {
                if (DEL.stop_kids) ui_stop_children(t);
                ui_cmd(CMD_DELETE_THREAD, 0, t->id, NULL, NULL, deletable && DEL.with_wt ? (DEL.with_branch && ahead ? 2 : 1) : 0, 0);
                DEL.open = false;
            }
        }
    }
}

/* its row shimmers: working, its background tasks or sub-agents still running (not while it waits for you) */
static bool row_running(const ui_thread *t) {
    return !waiting(t) && (ui_thread_busy(t) || t->nbg || t->agents_running);
}

static bool grouped_running(const ui_thread *t) {
    if (!ui_pref(PREF_RUNNING_GROUP) || set_apart(t) || t->driven || !row_running(t)) return false;
    const ui_project *p=model_project(t->project);
    return p && !p->bot;
}

static float row_height(void) {
    return UI_BENCH_ROW + (ui_pref(PREF_LIST_DENSITY)-1)*4;
}

static bool to_review(const ui_thread *t) { return ui_thread_to_review(t); }   /* 12-11: a turn ended, not looked at (EV_SUMMARY) */

void ui_thread_list_counts(int *wait, int *running, int *review) {
    *wait = *running = *review = 0;
    for (int i = 0; i < M.nthreads; i++) {
        if (!listed(M.threads[i])) continue;
        *wait += waiting(M.threads[i]);
        *running += !waiting(M.threads[i]) && ui_thread_busy(M.threads[i]);
        *review += to_review(M.threads[i]);
    }
}

void ui_ago(int64_t then, int64_t now, char *out, size_t cap) {   /* "now", "5m", "2h"... (shared: ui_internal.h) */
    long d = (long)(now - then);
    if (then <= 0) out[0] = 0;
    else if (d < 60) yc_snprintf(out, cap, "%s", TR(sidebar_ago_now));
    else if (d < 3600) TRF(out, cap, sidebar_ago_minutes, TN("n", d / 60));
    else if (d < 86400) TRF(out, cap, sidebar_ago_hours, TN("n", d / 3600));
    else if (d < 7 * 86400) TRF(out, cap, sidebar_ago_days, TN("n", d / 86400));
    else TRF(out, cap, sidebar_ago_weeks, TN("n", d / (7 * 86400)));
}

/* text from x to right, faded into `under` over its last 20 px when it does not fit */
static void faded_text(cui_ctx *ui, float x, float right, cui_rect line, float size, yc_color color, yc_color under, const char *s) {
    float room = right - x;
    if (room <= 0 || !s) return;
    float tw = cui_measure_text(ui, CUI_FONT_BODY, size, s, -1).width;
    cui_push_clip(ui, (cui_rect){ x, line.y, room, line.h });
    cui_draw_text(ui, CUI_FONT_BODY, size, (cui_vec2){ x, ui_text_top(ui, CUI_FONT_BODY, size, line.y, line.h) }, ui_c(color), s, -1);
    cui_pop_clip(ui);
    if (tw > room) kit_paint_fade_edge(ui, line, right, NAME_FADE, under);
}

/* ---- rows ---- */

typedef struct {
    char title[256], when[48], plus[16], minus[16];
    int winter;
    int mark;                /* 0 none, 2 waiting, 3 error, 4 worktree */
    bool running;            /* its title shimmers (its mark stays the agent's) */
    ui_thread_agents agents;
    bool selected, hovered, focused, chip, review, answers;
    bool review_problems;   /* lint step 3: the turn brought problems: the pill in the warning color */
    float turn;
    float ask_right;         /* hovered: where the answers start (last frame's), the request fading before it */
} row_paint;

static void paint_status(cui_ctx *ui, int mark, float mx, cui_rect line) {
    const yc_palette *p = ui_pal();
    float cy = line.y + line.h / 2;
    switch (mark) {
    case 2: cui_draw_circle(ui, (cui_vec2){ mx, cy }, 3.5f, ui_c(p->warning)); break;
    case 3: {
        cui_text_metrics m = cui_measure_text(ui, CUI_FONT_MEDIUM, UI_FONT, "!", 1);
        cui_draw_text(ui, CUI_FONT_MEDIUM, UI_FONT, (cui_vec2){ mx - m.width / 2, ui_text_top(ui, CUI_FONT_MEDIUM, UI_FONT, line.y, line.h) }, ui_c(p->error), "!", 1);
        break;
    }
    case 4: ui_icon_git(ui, mx, cy, 0.86f, ui_c(p->text_muted)); break;
    }
}

/* 绘制和冬日提醒的点击范围使用相同的时间、操作和 Agent 占位。 */
static float compact_status_right(cui_ctx *ui, const row_paint *r, float width, float *time_width) {
    float end = width - 15;
    *time_width = 0;
    if (r->hovered && !r->chip && !r->review) end -= 28;
    else if (r->when[0]) {
        float w = ceilf(ui_bench_width(ui, BENCH_TIME, r->when));
        if (end - w > 15 + 78 + r->agents.width) {
            *time_width = w;
            end -= fmaxf(w, 24) + 7;
        }
    }
    return r->agents.count ? end - r->agents.width - 7 : end;
}

/* 工作台从右往左留出时间、Agent 和状态位，标题只用剩下的空间。 */
static void paint_row(cui_ctx *ui, cui_rect row, void *user) {
    const row_paint *r = user;
    const yc_palette *p = ui_pal();
    float left = row.x + 15, right, cy = row.y + row.h / 2;
    ui_bench_band(ui, row, r->selected, r->hovered, r->focused);
    if (r->answers) {
        right = r->ask_right > left ? r->ask_right - 5 : row.x + row.w * 0.35f;
    } else {
        float w;
        right = row.x + compact_status_right(ui, r, row.w, &w);
        if (w > 0) ui_bench_text(ui, BENCH_TIME, r->when, (cui_rect){ row.x + row.w - 15 - w, row.y, w, row.h }, ui_c(p->text_muted));
        ui_paint_thread_agents(ui, &r->agents, right + 7, cy);
    }
    if (r->winter || r->mark || r->running || r->review) {
        cui_rect icon = { right - 15, cy - 7.5f, 15, 15 };
        if (r->winter) winter_mark(ui, r->winter, right - 7, cy, 15);
        else if (r->mark == 2) cui_draw_icon(ui, CUI_ICON_MESSAGE_SQUARE, icon, 14, ui_c(p->warning));
        else if (r->mark == 3) cui_draw_icon(ui, CUI_ICON_CIRCLE_ALERT, icon, 14, ui_c(p->error));
        else if (r->running) {
            float a = ui_motion_on() ? r->turn * 5 : 0;
            cui_draw_arc(ui, (cui_vec2){ right - 7, cy }, 5, a, a + 4.6f, 1.6f, ui_c(p->accent));
        } else if (r->review) {
            cui_draw_icon(ui, CUI_ICON_CIRCLE_CHECK, icon, 14, ui_c(r->review_problems ? p->warning : p->git[YC_GIT_ADDED]));
        } else paint_status(ui, r->mark, right - 7, row);
        right -= 21;
    }
    ui_bench_text(ui, BENCH_THREAD, r->title, (cui_rect){left, row.y, right - left, row.h},
                  ui_bench_ink(r->selected, r->hovered, r->focused));
}

/* a small answer button of a waiting row: the primary on accent_fill, the others on selected_inactive */
typedef struct { char label[64]; bool primary, hovered; } ask_button_paint;

static void paint_ask_button(cui_ctx *ui, cui_rect r, void *user) {
    const ask_button_paint *b = user;
    const yc_palette *p = ui_pal();
    cui_draw_rect(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(b->primary ? p->accent_fill : p->selected_inactive));
    if (b->hovered) cui_draw_rect(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    float w = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, b->label, -1).width;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ r.x + (r.w - w) / 2, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) },
                  ui_c(b->primary ? p->text_on_accent : p->text), b->label, -1);
}

static bool ask_button(cui_ctx *ui, const char *id, const char *label, bool primary, float *left) {
    ask_button_paint b;
    memset(&b, 0, sizeof b);
    yc_snprintf(b.label, sizeof b.label, "%s", label);
    b.primary = primary;
    b.hovered = ui_hovering(ui, id);
    float w = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, b.label, -1).width + 16;
    cui_canvas_result r = ui_painted(ui, id, CUI_PX(w), CUI_PX(ASK_BUTTON_H), paint_ask_button, &b, sizeof b);
    bool clicked = r.clicked;
    *left = r.rect.x;
    if (b.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    return clicked;
}

static struct { int64_t thread; float left; } ask_at, ask_next;   /* the answers' left edge, last frame */

static void answer(ui_thread *t, const char *option) {
    ui_ask_answer(t, option);
    answered++;
}

/* the agent's options for the request (as the card in the composer's place has them): allow once
 * first, a reject beside it, the rest in a menu */
static void ask_buttons(cui_ctx *ui, ui_thread *t) {
    ui_ask_option o[UI_ASK_OPTIONS];
    int n = ui_ask_options(t, o, UI_ASK_OPTIONS), shown = n < 2 ? n : o[1].role == UI_ASK_REJECT ? 2 : 1;
    float height = UI_BENCH_ROW;
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(height), .justify = CUI_JUSTIFY_END, .align = CUI_ALIGN_CENTER, .pad_right = 14, .gap = 4) {
        for (int k = 0; k < shown; k++) {
            float left;
            if (ask_button(ui, k ? "ask-reject" : "ask-allow", o[k].name, o[k].role == UI_ASK_ALLOW, &left)) answer(t, o[k].id);
            if (!ask_next.thread && left > 0) { ask_next.thread = t->id; ask_next.left = left; }
        }
        if (n > shown)
            kit_dropdown(ui, "ask-more", .icon = CUI_ICON_CHEVRON_DOWN, .tip = TR(threads_more_options), .placement = CUI_PLACE_BOTTOM_END, .width = 200) {
                for (int k = shown; k < n; k++) if (kit_menu_item(ui, o[k].name)) answer(t, o[k].id);
                kit_menu_separator(ui);
                if (kit_menu_item(ui, TR(threads_open))) ui_select_thread(t->id);
            }
    }
    if (test_answer == t->id && n && o[0].role == UI_ASK_ALLOW) { answer(t, o[0].id); test_answer = 0; }
}

/* The row under the pointer: hovered by last frame's place, so it stays hovered while the pointer is
 * on the buttons laid over it (they take the hover from the row's canvas). */
static struct { int64_t thread; int group; cui_rect r; } hot, hot_next;

static bool row_hovered(cui_ctx *ui, int64_t thread, int group) {
    if (test_hover == thread) return true;
    if (ui_hovering(ui, "row")) return true;
    cui_vec2 m = cui_mouse_pos(ui);
    return hot.thread == thread && hot.group == group && m.x >= hot.r.x && m.x < hot.r.x + hot.r.w && m.y >= hot.r.y && m.y < hot.r.y + hot.r.h;
}

/* group: 0 the waiting ones, MORE_GROUP the "N more…" popover's, else the project's (one thread is in both); true: it was opened */
#define MORE_GROUP 3
static bool thread_row(cui_ctx *ui, ui_thread *t, int group, time_t now) {
    bool opened = false;
    cui_push_id_int(ui, (int)t->id);
    cui_push_id_int(ui, group);
    bool can_answer = group == 0 || waiting(t);
    row_paint rp;
    memset(&rp, 0, sizeof rp);
    rp.focused = cui_focus_visible(ui, cui_make_id(ui, "row"));
    yc_snprintf(rp.title, sizeof rp.title, "%s", t->title ? t->title : TR(common_thread));
    if (ui_pref(PREF_TIME)==0) ui_ago(t->updated,now,rp.when,sizeof rp.when);
    else if (ui_pref(PREF_TIME)==1 && t->updated>0) {
        time_t then=(time_t)t->updated;
        struct tm local;
#ifdef _WIN32
        localtime_s(&local,&then);
#else
        localtime_r(&then,&local);
#endif
        strftime(rp.when,sizeof rp.when,"%m-%d %H:%M",&local);
    }
    if (t->sent_running) TRF(rp.when, sizeof rp.when, chat_sent_running, TN("n", t->sent_running));   /* J19: what it sent out */
    else if (t->sent_all) TRF(rp.when, sizeof rp.when, chat_sent_out, TN("n", t->sent_all));
    rp.agents = ui_thread_agent_icons(t);
    rp.running = row_running(t);
    if (ui_pref(PREF_WINTER) && ui_pref(PREF_WINTER_FEEDBACK)) {
        if (t->ask_seq) rp.winter = ui_ask_is_form(t) ? WINTER_QUESTION : WINTER_ASK;
        else if (to_review(t) && t->turn_result == YC_TURN_COMPLETE) rp.winter = WINTER_DONE;
    }
    rp.mark = waiting(t) ? 2 : rp.running ? 0 : t->status == TH_ERROR ? 3 : t->worktree ? 4 : 0;
    rp.selected = M.selected == t->id;
    rp.chip = waiting(t);
    rp.review = to_review(t);
    rp.review_problems = rp.review && t->review.problems > 0;
    if (rp.review && t->review.turn > 0) {   /* (a turn that changed nothing: the mark alone) */
        yc_snprintf(rp.plus, sizeof rp.plus, "+%d", t->review.added);
        yc_snprintf(rp.minus, sizeof rp.minus, "\xe2\x88\x92%d", t->review.removed);
    }
    bool menu_open = cui_popover_is_open(ui, "ask-more-menu") || cui_popover_is_open(ui, "More-menu");
    rp.hovered = row_hovered(ui, t->id, group) || menu_open;
    rp.turn = (float)cui_time(ui) * SPIN_SPEED;
    rp.answers = can_answer && t->ask_seq && (rp.hovered || test_answer == t->id);
    if (can_answer && ask_at.thread == t->id) rp.ask_right = ask_at.left;
    if (rp.running && ui_motion_on() && cui_window_focused(ui)) cui_request_wakeup(ui, 1.0f / 30);
    float h = row_height();
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_PX(h)) {
        cui_canvas_result r = ui_bench_item(ui, "row", h, paint_row, &rp, sizeof rp);
        if (rp.hovered && !menu_open) { hot_next.thread = t->id; hot_next.group = group; hot_next.r = r.rect; }
        if (r.clicked || test_open == t->id) {
            test_open = 0;
            opened = true;
            bool mark_clicked = rp.winter && r.clicked;
            if (mark_clicked && !t->ask_seq) {
                float w;
                mark_clicked = fabsf(r.mouse.x - (compact_status_right(ui, &rp, r.rect.w, &w) - 7)) <= 11;
            }
            if (mark_clicked) ui_winter_open(t->id);
            else ui_select_thread(t->id);
            if (!mark_clicked && rp.review && t->review.turn > 0) {   /* its turn's changes: they are what it waits on */
                int turn = t->review.turn;
                ui_panel_show_changes(t, turn);
            }
        }
        if (r.hovered && can_answer && (t->ask_title || t->ask_detail)) {   /* the whole request */
            char tip[YC_ASK_DETAIL + 300];
            const char *detail = ui_ask_is_form(t) ? NULL : t->ask_detail;   /* questions: the first one's text (the title) */
            yc_snprintf(tip, sizeof tip, "%s%s%s", t->ask_title ? yc_tr_core_rot(t->ask_title) : "", detail ? "\n" : "", detail ? detail : "");
            kit_tooltip(ui, tip, UI_K_NONE);
        } else if (r.hovered) {
            if (rp.review && rp.plus[0]) {
                char tip[336];
                yc_snprintf(tip, sizeof tip, "%s\n%s  %s  %s", rp.title, TR(threads_chip_review), rp.plus, rp.minus);
                kit_tooltip(ui, tip, UI_K_NONE);
            } else kit_tooltip(ui, rp.title, UI_K_NONE);
        }
        kit_context_menu(ui, "thread-menu") { thread_menu(ui, t); }
        if (rp.answers)
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .justify = CUI_JUSTIFY_END) { ask_buttons(ui, t); }
        else if (rp.hovered && !rp.chip && !rp.review)
            cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .justify = CUI_JUSTIFY_END, .align = CUI_ALIGN_CENTER, .pad_right = 12) {
                kit_dropdown(ui, "More", .icon = CUI_ICON_ELLIPSIS, .tip = TR(common_more), .placement = CUI_PLACE_BOTTOM_END, .width = 220) { thread_menu(ui, t); }
            }
    }
    cui_pop_id(ui);
    cui_pop_id(ui);
    return opened;
}

/* "Show N more" / "Show less" */
typedef struct { char label[200]; bool hovered; } more_paint;

static void paint_more(cui_ctx *ui, cui_rect row, void *user) {
    const more_paint *mp = user;
    const yc_palette *p = ui_pal();
    ui_bench_band(ui, row, false, mp->hovered, false);
    ui_bench_text(ui, BENCH_TIME, mp->label, (cui_rect){row.x + 15, row.y, row.w - 30, row.h}, ui_c(mp->hovered ? p->text : p->text_muted));
}

/* a bot's row (docs/design/bot/page.md P2): its avatar, its name, what waits for the owner; it opens the bot page */
typedef struct { kit_avatar av; char name[80], badge[16], note[48]; bool selected, hovered, running, paused; } bot_paint;

static void paint_bot(cui_ctx *ui, cui_rect row, void *user) {
    const bot_paint *r = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, row, r->selected, false, r->hovered);
    yc_color under = r->selected || r->hovered ? kit_item_color(r->selected, false, r->hovered) : p->sidebar_bg;
    cui_rect line = { row.x, row.y, row.w, row.h };
    float cx = row.x + 30, cy = row.y + row.h / 2;
    kit_paint_avatar(ui, &r->av, cx, cy, 18);
    if (r->running) cui_draw_circle(ui, (cui_vec2){ cx + 7, cy + 7 }, 3, ui_c(p->accent));
    float right = row.x + row.w - 14;
    if (r->badge[0]) {   /* waiting for the owner: a pill at the right */
        cui_text_metrics m = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, r->badge, -1);
        cui_rect pill = { right - m.width - 10, cy - 8, m.width + 10, 16 };
        cui_draw_rect(ui, pill, CUI_CORNERS(8), ui_c(p->warning));
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ pill.x + 5, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, pill.y, pill.h) }, ui_c(p->editor_bg), r->badge, -1);
        right = pill.x - 6;
    } else if (r->note[0]) {   /* (no home yet: "Not started") */
        float nw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, r->note, -1).width;
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ right - nw, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, row.y, row.h) }, ui_c(p->text_dim), r->note, -1);
        right -= nw + 8;
    }
    faded_text(ui, row.x + 46, right, line, UI_FONT, r->paused ? p->text_dim : p->text, under, r->name);
}

#define BOT_ROW_H (UI_TREE_ROW + 4)   /* a bot's row */
#define BOTS_CARD_H 120.0f            /* the card with no bot yet */
static int bot_rows_drawn, bot_card_drawn;   /* self test */
int ui_thread_list_test_bot_card(void) { int n = bot_card_drawn; bot_card_drawn = 0; return n; }
int ui_thread_list_test_bot_rows(void) { int n = bot_rows_drawn; bot_rows_drawn = 0; return n; }

static void bot_row(cui_ctx *ui, const ui_bot *b) {
    bot_rows_drawn++;
    cui_push_id_int(ui, (int)b->id);
    bot_paint bp;
    memset(&bp, 0, sizeof bp);
    const ui_role *r = b->role ? ui_role_find(b->role) : NULL;
    if (r) ui_role_kit_avatar(r, &bp.av);
    else { ui_role tmp; memset(&tmp, 0, sizeof tmp); yc_snprintf(tmp.id, sizeof tmp.id, "%lld", (long long)b->id); yc_snprintf(tmp.name, sizeof tmp.name, "%s", b->name ? b->name : "?"); ui_role_kit_avatar(&tmp, &bp.av); }
    yc_snprintf(bp.name, sizeof bp.name, "%s", b->name ? b->name : "");
    int wait = b->waiting + b->mem_pending;
    if (wait) yc_snprintf(bp.badge, sizeof bp.badge, "%d", wait);
    ui_thread *shown = ui_shown_thread();
    bp.selected = shown && shown->project == b->project;
    for (int i = 0; i < M.nthreads && !bp.running; i++) bp.running = M.threads[i]->project == b->project && ui_thread_busy(M.threads[i]);
    bp.paused = b->paused;
    if (!bp.note[0] && ui_bot_auto(b)) yc_snprintf(bp.note, sizeof bp.note, "%s", TR(bot_auto_badge));   /* J51: its auto mode on */
    bp.hovered = ui_hovering(ui, "bot-row");
    if (ui_painted(ui, "bot-row", CUI_FILL, CUI_PX(BOT_ROW_H), paint_bot, &bp, sizeof bp).clicked) ui_bot_page_open(b->id);
    cui_pop_id(ui);
}

/* a bot with no home yet (only its definition): dim, "Not started" at the right; it asks to make its home */
static void homeless_row(cui_ctx *ui, const ui_role *r) {
    bot_rows_drawn++;
    cui_push_id(ui, r->id);
    bot_paint bp;
    memset(&bp, 0, sizeof bp);
    ui_role_kit_avatar(r, &bp.av);
    yc_snprintf(bp.name, sizeof bp.name, "%s", r->name);
    yc_snprintf(bp.note, sizeof bp.note, "%s", TR(threads_bot_not_started));
    bp.paused = true;   /* (dim) */
    bp.hovered = ui_hovering(ui, "bot-row");
    if (ui_painted(ui, "bot-row", CUI_FILL, CUI_PX(BOT_ROW_H), paint_bot, &bp, sizeof bp).clicked) ui_bot_page_ask_home(r->id);
    cui_pop_id(ui);
}

/* docs/design/bot/page.md, as Orca's sidebar: a Bots section always there, its + making one; a row per bot (those with
 * no home yet dim, picked: "give it a home?"); with none, a card saying what a bot is and a button */
int ui_bots_count(void) {   /* the bots the section lists: with a home, or not yet */
    const ui_role *roles;
    int nr = ui_roles(&roles), n = 0;
    for (int bi = 0; bi < M.nbots; bi++) n += M.bots[bi].project > 0 && model_project(M.bots[bi].project) && ui_bot_shown(&M.bots[bi]);
    for (int i = 0; i < nr; i++) n += roles[i].enabled && ui_role_is_bot(&roles[i]) && !ui_bot_of_role(roles[i].id);   /* (12-10: a plain role not) */
    return n;
}

int ui_bots_waiting(void) {   /* what waits for the owner across them (a closed panel's header says it) */
    int n = 0;
    for (int bi = 0; bi < M.nbots; bi++) if (ui_bot_shown(&M.bots[bi])) n += M.bots[bi].waiting + M.bots[bi].mem_pending;
    return n;
}

static float bots_card_h;   /* the card's height last frame, 0 not laid out yet */

float ui_bots_height(int most_rows) {   /* what the list asks for: its rows (at most most_rows, then it scrolls), or the card */
    int n = ui_bots_count();
    if (!n) return bots_card_h > 0 ? bots_card_h : BOTS_CARD_H;   /* the card as high as it was laid out (its text wraps with the width) */
    return (float)(n < most_rows ? n : most_rows) * BOT_ROW_H + 4;
}

void ui_bots_new(void) { ui_new_bot(); }

/* docs/design/bot/page.md, as Orca's sidebar: a row per bot (those with no home yet dim, picked: "start it?"); with
 * none, a card saying what a bot is and a button. Its header is the caller's (C: above the threads; A: a panel), and
 * so is its height (h): past it, it scrolls */
void ui_bots_list(cui_ctx *ui, float h) {
    const ui_role *roles;
    int nr = ui_roles(&roles);
    if (!ui_bots_count()) {   /* none yet: what a bot is, and the way to make one */
        bot_card_drawn++;
        cui_rect cr = cui_get_rect(ui, cui_make_id(ui, "bots-card"));
        if (cr.h > 0 && cr.h != bots_card_h) { bots_card_h = cr.h; cui_request_wakeup(ui, 0); }   /* (its section takes the new height next frame) */
        cui_box(ui, .id = "bots-card", .width = CUI_FILL, .pad_x = 12, .pad_y = 4) {
            cui_column(ui, .width = CUI_FILL, .pad = 12, .gap = 8, .radius = 10, .bg = ui_c(ui_pal()->group_bg), .border = 1, .border_color = ui_c(ui_pal()->separator)) {
                kit_text(ui, TR(threads_bots_card_title), .medium = true, .fill = true);
                kit_text(ui, TR(threads_bots_card_desc), .small = true, .tone = KIT_TONE_DIM, .fill = true);
                if (kit_button(ui, "bot-card-new", TR(bot_new_title), KIT_BUTTON_PRIMARY, true)) ui_new_bot();
            }
        }
        return;
    }
    cui_scroll(ui, .id = "bots-list", .width = CUI_FILL, .height = CUI_PX(h)) {
        for (int bi = 0; bi < M.nbots; bi++)
            if (M.bots[bi].project > 0 && model_project(M.bots[bi].project) && ui_bot_shown(&M.bots[bi])) bot_row(ui, &M.bots[bi]);
        for (int i = 0; i < nr; i++)
            if (roles[i].enabled && ui_role_is_bot(&roles[i]) && !ui_bot_of_role(roles[i].id)) homeless_row(ui, &roles[i]);
    }
}

static bool icontains(const char *s, const char *q) {
    size_t n = strlen(q);
    for (; s && *s; s++) if (!strncasecmp(s, q, n)) return true;
    return false;
}

/* the rows of a project's group: its newest THREADS_SHOWN, and the selected one */
static int group_rows = THREADS_SHOWN;   /* this frame's: THREADS_SHOWN, or as many as fit */
static bool shown_in_group(int rank, const ui_thread *t) { return rank < group_rows || M.selected == t->id; }

static bool in_group(const ui_project *pr, const ui_thread *t) {
    return !ui_pref(PREF_GROUP) && t->project == pr->id && !t->driven && !set_apart(t) && !grouped_running(t) && !(!waiting_closed && waiting(t));
}

/* "N more…": a popover over the rest of a project's threads, a search over them on top (the list's
 * own search is every project's); the rows as the list's, only those in view built (cui_virtual_list:
 * a project may have hundreds), MORE_ROWS high at most, less when there are fewer or no room */
static struct { int64_t project; char query[128]; bool focus; } MORE;
static int more_built;               /* self test: the popover's rows built last frame */
static int64_t test_more_open;       /* self test: this project's "N more…" as clicked */
static int more_listed;              /* self test: the rows the popover lists (after the search) */
void ui_thread_list_test_more(int64_t project, const char *q) { test_more_open = project; if (q) yc_snprintf(MORE.query, sizeof MORE.query, "%s", q); }
int ui_thread_list_test_more_listed(void) { return MORE.project ? more_listed : -1; }
int ui_thread_list_test_more_built(void) { return more_built; }

#define MORE_FIELD_H 34.0f   /* the search field and the gap under it */
#define MORE_PAD 6.0f

/* row: the "N more…" row it opens from. It stands at the row's right, its top at the row's; where that leaves too
 * little room under it (the A layout's threads panel is at the window's foot), its bottom at the row's instead */
static void more_popover(cui_ctx *ui, ui_thread **threads, ui_project *pr, cui_rect row, time_t now) {
    static int rows[MORE_LISTED];
    more_built = 0;
    /* no search: the ones the group does not show; a search: every one of the group's that matches */
    int n = 0, rank = 0;
    for (int i = 0; i < M.nthreads && n < MORE_LISTED; i++) {
        ui_thread *t = threads[i];
        if (!in_group(pr, t)) continue;
        bool shown = shown_in_group(rank++, t);
        if (MORE.query[0] ? !icontains(t->title ? t->title : TR(common_thread), MORE.query) : shown) continue;
        rows[n++] = i;
    }
    more_listed = n;
    int nshown = n < MORE_ROWS ? n : MORE_ROWS;
    float row_h = row_height();
    float h = 2 * MORE_PAD + MORE_FIELD_H + (n ? (float)nshown * row_h : 36), vh = cui_viewport_size(ui).y;
    cui_rect anchor = row;
    if (row.y + h > vh - 8) {
        anchor.y = row.y + row.h - h;
        if (anchor.y < 8) anchor.y = 8;
        anchor.h = h;
    }
    kit_popover(ui, "more-threads", .placement = CUI_PLACE_RIGHT_START, .anchor = anchor, .width = MORE_WIDTH, .pad = MORE_PAD,
                .max_height = MORE_ROWS * row_h + MORE_FIELD_H + 2 * MORE_PAD) {
        cui_box(ui, .width = CUI_FILL, .pad_bottom = 4) {
            static char ph[160];   /* (CUI draws the placeholder after this returns: not on the stack) */
            TRF(ph, sizeof ph, threads_more_search, TS("project", pr->name ? pr->name : ""));
            kit_search_field(ui, "more-search", MORE.query, sizeof MORE.query, ph, MORE.focus, NULL);
        }
        MORE.focus = false;
        if (!n) {
            cui_box(ui, .width = CUI_FILL, .pad = 10) { kit_text(ui, TR(threads_none_found), .small = true, .tone = KIT_TONE_DIM); }
        } else {
            int first = 0, last = 0;
            cui_virtual_list(ui, "more-list", n, row_h, CUI_PX((float)nshown * row_h), &first, &last) {
                for (int k = first; k < last; k++) {
                    more_built++;
                    if (thread_row(ui, threads[rows[k]], MORE_GROUP, now)) { cui_popover_close(ui, "more-threads"); MORE.project = 0; }
                }
            }
        }
    }
    if (MORE.project == pr->id && !cui_popover_is_open(ui, "more-threads")) MORE.project = 0;
}

/* J55: a thread another project's thread drives (a bot sent it here): listed in this project under "sent by" its driver, so
 * the person working here sees it (in its driver's project its driver's row counts it, as J19's) */
static const ui_thread *sent_here_by(const ui_thread *t, int64_t project) {
    const ui_thread *d = t->project == project && t->driven ? model_thread(t->driven) : NULL;
    return d && d->project != project ? d : NULL;
}

static int sent_drawn;   /* self test: "sent by" heads drawn, so far */
int ui_thread_list_test_sent(void) { return sent_drawn; }

/* its "sent by" head: the bot whose home the driver is in, else the driver's title */
static void sent_head(cui_ctx *ui, const ui_thread *d, int n) {
    sent_drawn++;
    const ui_bot *bot = ui_bot_page_bot(d);
    more_paint mp;
    memset(&mp, 0, sizeof mp);
    TRF(mp.label, sizeof mp.label, threads_sent_by, TS("name", bot && bot->name ? bot->name : d->title ? d->title : TR(common_thread)), TN("n", n));
    cui_push_id_int(ui, (int)d->id);
    ui_painted(ui, "sent-by", CUI_FILL, CUI_PX(row_height()), paint_more, &mp, sizeof mp);
    cui_pop_id(ui);
}

static void project_group(cui_ctx *ui, ui_thread **threads, ui_project *pr, time_t now) {
    int count = 0, rows = 0, apart = 0, sent = 0;
    for (int i = 0; i < M.nthreads; i++) {
        const ui_thread *d = sent_here_by(threads[i], pr->id);
        if (d) {   /* a head for each driver: the first of its threads here */
            sent++;
        }
        if (threads[i]->project != pr->id || threads[i]->driven) continue;
        if (!in_group(pr, threads[i])) apart++;
        else rows += shown_in_group(count++, threads[i]);
    }
    if (ui_pref(PREF_GROUP) && !sent) return;
    cui_push_id_int(ui, (int)pr->id);
    bool more = count > rows;
    bool empty = !count && !apart && !sent;   /* "No threads yet": not when its threads are pinned, snoozed or archived */
    int rank = 0;
    for (int i = 0; i < M.nthreads; i++) {   /* newest first */
        ui_thread *t = threads[i];
        if (!in_group(pr, t)) continue;
        if (shown_in_group(rank++, t)) thread_row(ui, t, 1, now);
    }
    for (int i = 0; i < M.nthreads && sent; i++) {   /* J55: those sent here from another project, under their driver */
        const ui_thread *d = sent_here_by(threads[i], pr->id);
        bool first = d != NULL;
        for (int k = 0; k < i && first; k++) if (sent_here_by(threads[k], pr->id) == d) first = false;
        if (!first) continue;
        int n = 0;
        for (int k = i; k < M.nthreads; k++) n += sent_here_by(threads[k], pr->id) == d;
        sent_head(ui, d, n);
        cui_column(ui, .width = CUI_FILL, .pad_left = KIT_CHILD_INDENT) {
            for (int k = i; k < M.nthreads; k++) if (sent_here_by(threads[k], pr->id) == d) thread_row(ui, threads[k], 2, now);
        }
    }
    if (more || empty) {
        more_paint mp;
        memset(&mp, 0, sizeof mp);
        if (!count) TRF(mp.label, sizeof mp.label, sidebar_no_threads, TS("keys", ui_keys(UI_K_NEW_THREAD)));
        else TRF(mp.label, sizeof mp.label, threads_show_more, TN("n", count - rows));
        bool open = MORE.project == pr->id;
        mp.hovered = count && (ui_hovering(ui, "more") || open);
        cui_canvas_result mr = ui_painted(ui, "more", CUI_FILL, CUI_PX(row_height()), paint_more, &mp, sizeof mp);
        bool clicked = mr.clicked;
        if (count && (clicked || test_more_open == pr->id)) {
            bool by_test = test_more_open == pr->id;
            test_more_open = 0;
            if (open && !by_test) { cui_popover_close(ui, "more-threads"); MORE.project = 0; }
            else {
                if (!by_test) MORE.query[0] = 0;
                MORE.project = pr->id;
                MORE.focus = true;
                cui_popover_open(ui, "more-threads");
            }
        }
        if (test_more_open < 0 && MORE.project == pr->id) { test_more_open = 0; cui_popover_close(ui, "more-threads"); MORE.project = 0; }
        if (more && MORE.project == pr->id) more_popover(ui, threads, pr, mr.rect, now);
    }
    cui_pop_id(ui);
}

/* a group of rows at the list's level (pinned, snoozed, archived): its head, then its threads, folding */
static void side_group(cui_ctx *ui, ui_thread **threads, const char *id, const char *title, bool *closed, bool (*in)(const ui_thread *), time_t now) {
    int n = 0;
    for (int i = 0; i < M.nthreads; i++) n += in(threads[i]) && listed(threads[i]);
    if (!n) return;
    char count[16];
    yc_snprintf(count, sizeof count, "%d", n);
    float fold;
    if (kit_group(ui, id, !*closed, &fold, .title = title, .count = count, .box = KIT_NO_BOX, .chevron_x = 18) == KIT_HIT_ROW) *closed = !*closed;
    if (kit_fold_begin(ui, fold, !*closed, (float)n * (row_height()))) {
        for (int i = 0; i < M.nthreads; i++) if (in(threads[i]) && listed(threads[i])) thread_row(ui, threads[i], 1, now);
        kit_fold_end(ui);
    }
}

static bool is_pinned(const ui_thread *t) { return t->pinned && !t->archived && !t->snooze_until; }
static bool is_snoozed(const ui_thread *t) { return t->snooze_until > 0 && !t->archived; }
static bool is_archived(const ui_thread *t) { return t->archived; }

static int found_built;   /* self test */
int ui_thread_list_test_found(void) { return found_built; }

/* 正文命中排在标题下，点进去定位到那条消息。工作台按项目搜，支持一两个字的短词。 */
static int content_built;   /* self test */
int ui_thread_list_test_content(void) { return content_built; }
static int64_t test_open_hit = -1;   /* self test: the first hit opened as if clicked */
void ui_thread_list_test_open_hit(void) { test_open_hit = 0; }

typedef struct { char title[160], snip[400]; bool hovered, focused; ui_thread_agents agents; } hit_paint;

static void paint_hit(cui_ctx *ui, cui_rect r, void *user) {   /* the thread's title, the words' surroundings under it */
    const hit_paint *h = user;
    const yc_palette *p = ui_pal();
    float reserve = h->agents.count ? h->agents.width + 7 : 0;
    ui_bench_band(ui, r, false, h->hovered, h->focused);
    float x = r.x + 15;
    if (reserve) ui_paint_thread_agents(ui, &h->agents, r.x + r.w - 15 - h->agents.width, r.y + r.h / 2);
    x += ui_bench_text(ui, BENCH_THREAD, h->title, (cui_rect){x, r.y, (r.w - 38 - reserve) * 0.48f, r.h},
                       ui_bench_ink(false, h->hovered, h->focused)) + 8;
    ui_bench_text(ui, BENCH_TIME, h->snip, (cui_rect){x, r.y, r.x + r.w - 15 - reserve - x, r.h}, ui_c(p->text_muted));
}

static int content_hits(cui_ctx *ui, const char *text, const ui_project *scope) {
    content_built = 0;
    if (!scope && strlen(text) < 3) return 0;
    if (scope) {
        static char last[128];
        static double due;
        if (strcmp(last, text)) {
            yc_snprintf(last, sizeof last, "%s", text);
            due = cui_time(ui) + 0.16;
        }
        if (cui_time(ui) < due) { cui_request_wakeup(ui, (float)(due - cui_time(ui))); return -1; }
    }
    const ui_res *r = ui_res_use((yc_rkey){ RK_THREADSEARCH, scope ? scope->id : 0, scope ? 1 : 0, text }, YC_PRIO_VISIBLE);
    if (scope && r->state == RS_LOADING) return -1;
    if (!r->blob || !*r->blob) return 0;
    int k = 0;
    for (const char *line = r->blob; line && *line && k < 60; k++) {
        const char *nl = strchr(line, '\n');
        size_t n = nl ? (size_t)(nl - line) : strlen(line);
        char row[600];
        yc_snprintf(row, sizeof row, "%.*s", (int)(n < sizeof row - 1 ? n : sizeof row - 1), line);
        line = nl ? nl + 1 : NULL;
        char *t1 = strchr(row, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t2) continue;
        *t1 = *t2 = 0;
        int64_t id = strtoll(row, NULL, 10);
        int seq = atoi(t1 + 1);
        ui_thread *t = model_thread(id);
        if (!t || (scope && (t->project != scope->id || t->driven))) continue;
        if (!content_built) cui_box(ui, .width = CUI_FILL, .pad_x = 16, .pad_top = 8, .pad_bottom = 2) {
            kit_text(ui, TR(threads_in_conversations), .small = true, .tone = KIT_TONE_DIM);
        }
        cui_push_id_int(ui, k);
        hit_paint hp;
        memset(&hp, 0, sizeof hp);
        if (t->previous_agents[0]) hp.agents = ui_thread_agent_icons(t);
        yc_snprintf(hp.title, sizeof hp.title, "%s", t->title ? t->title : "");
        yc_snprintf(hp.snip, sizeof hp.snip, "%s", t2 + 1);
        hp.hovered = ui_hovering(ui, "hit");
        hp.focused = scope && cui_focus_visible(ui, cui_make_id(ui, "hit"));
        bool clicked = ui_bench_item(ui, "hit", scope ? UI_BENCH_ROW : 40, paint_hit, &hp, sizeof hp).clicked || test_open_hit == k;
        if (hp.hovered) { cui_set_cursor(ui, CUI_CURSOR_HAND); kit_tooltip(ui, t2 + 1, UI_K_NONE); }
        if (clicked) {
            test_open_hit = -1;
            ui_select_thread(id);
            t->reveal_seq = seq;
            t->reveal_frames = 4;
            if (scope) ui_bench_close_search();
        }
        cui_pop_id(ui);
        content_built++;
    }
    return content_built;
}

/* 按本地自然日划分最近会话。手动按名称、创建时间排序时保留一组。 */
static time_t today_start,yesterday_start;
static bool in_recent(const ui_thread *t) {
    const ui_project *p=model_project(t->project);
    return p && !p->bot && !set_apart(t) && !waiting(t) && !grouped_running(t);
}

static bool today_row(const ui_thread *t) { return t->updated>=today_start && in_recent(t); }
static bool yesterday_row(const ui_thread *t) { return t->updated>=yesterday_start && t->updated<today_start && in_recent(t); }
static bool earlier_row(const ui_thread *t) { return t->updated<yesterday_start && in_recent(t); }

static void recent_groups(cui_ctx *ui,ui_thread **threads,time_t now) {
    static bool closed[4];
    if (ui_pref(PREF_SORT)) {
        side_group(ui,threads,"recent",TR(settings_by_recent),closed,in_recent,now);
        return;
    }
    struct tm day;
#ifdef _WIN32
    localtime_s(&day,&now);
#else
    localtime_r(&now,&day);
#endif
    day.tm_hour=day.tm_min=day.tm_sec=0;
    day.tm_isdst=-1;
    today_start=mktime(&day);
    day.tm_mday--; day.tm_isdst=-1;
    yesterday_start=mktime(&day);
    side_group(ui,threads,"today",TR(settings_today),&closed[1],today_row,now);
    side_group(ui,threads,"yesterday",TR(settings_yesterday),&closed[2],yesterday_row,now);
    side_group(ui,threads,"earlier",TR(settings_earlier),&closed[3],earlier_row,now);
}

static int compare_threads(const void *aa,const void *bb) {
    const ui_thread *a=*(ui_thread *const *)aa, *b=*(ui_thread *const *)bb;
    int order=ui_pref(PREF_SORT);
    if (order==2) {
        int name=strcasecmp(a->title ? a->title : "",b->title ? b->title : "");
        if (name) return name;
    }
    return (b->id>a->id)-(b->id<a->id);
}

void ui_thread_list(cui_ctx *ui) {
    time_t now = time(NULL);
    /* 只排列本帧的列表，模型层的顺序仍供草稿和最近会话使用。 */
    ui_thread **threads=M.threads;
    if (M.nthreads>1 && ui_pref(PREF_SORT)) {
        threads=cui_frame_alloc(ui,(size_t)M.nthreads*sizeof *threads);
        memcpy(threads,M.threads,(size_t)M.nthreads*sizeof *threads);
        yc_qsort(threads,(size_t)M.nthreads,sizeof *threads,compare_threads);
    }
    /* 留一行显示剩余会话数。 */
    cui_scroll_info si = cui_scroll_get(ui, "threads");
    int fit = si.view_h > 0 ? (int)(si.view_h / row_height()) - 1 : THREADS_SHOWN;
    group_rows = fit < 1 ? 1 : fit > FLAT_ROWS_MOST ? FLAT_ROWS_MOST : fit;
    cui_scroll(ui, .id = "threads", .width = CUI_FILL, .height = CUI_FILL, .gap = 0) {
        const char *text = ui_bench_query();
        if (text[0]) {
            const ui_project *scope = model_current_project();
            if (!scope) continue;
            bool picked = false;
            found_built = 0;
            for (int i = 0; i < M.nthreads; i++) {
                ui_thread *t = threads[i];
                if (scope && (t->project != scope->id || t->driven)) continue;
                const ui_project *pr = scope ? NULL : model_project(t->project);
                if (icontains(t->title, text) || (pr && icontains(pr->name, text))) {
                    picked |= thread_row(ui, t, 2, now);
                    found_built++;
                }
            }
            int words = content_hits(ui, text, scope);
            if (picked) ui_bench_close_search();
            if (!found_built && !words) cui_box(ui, .width = CUI_FILL, .pad = 12) { kit_text(ui, TR(threads_none_found), .small = true, .tone = KIT_TONE_DIM); }
            continue;
        }
        if (undo.thread && yc_now() - undo.at < UNDO_SECONDS) {   /* the last pin, snooze or archive: undo */
            cui_request_wakeup(ui, (float)(UNDO_SECONDS - (yc_now() - undo.at)));
            cui_row(ui, .width = CUI_FILL, .pad_x = 16, .pad_y = 4, .gap = 8, .align = CUI_ALIGN_CENTER) {
                kit_text(ui, undo.label, .small = true, .tone = KIT_TONE_MUTED, .fill = true, .nowrap = true);
                if (kit_link(ui, "undo", TR(threads_undo))) { ui_cmd(CMD_THREAD_MARK, 0, undo.thread, NULL, NULL, undo.what, (int)undo.was); undo.thread = 0; }
            }
        }
        if (!ui_res_epoch()) {   /* the core's first list not here yet (EV_HELLO comes after it): placeholder rows */
            static double since;
            if (!since) since = cui_time(ui);
            cui_box(ui, .width = CUI_FILL, .pad_top = 4) { kit_skeleton(ui, "threads-wait", 4, UI_TREE_ROW + 4, 16, KIT_AT_ONCE(since)); }
            continue;
        }
        if (!M.nprojects) {
            cui_box(ui, .width = CUI_FILL, .pad = 12) { kit_text(ui, TR(sidebar_no_projects), .small = true, .tone = KIT_TONE_MUTED, .fill = true); }
            continue;
        }
        int nwait = 0;
        for (int i = 0; i < M.nthreads; i++) nwait += waiting(threads[i]) && listed(threads[i]);
        if (nwait) {   /* pinned on top, every project's */
            char n[16];
            yc_snprintf(n, sizeof n, "%d", nwait);
            float fold;
            if (kit_group(ui, "waiting", !waiting_closed, &fold, .title = TR(threads_waiting), .count = n, .box = KIT_NO_BOX, .chevron_x = 18) == KIT_HIT_ROW)
                waiting_closed = !waiting_closed;
            if (kit_fold_begin(ui, fold, !waiting_closed, (float)nwait * row_height())) {
                for (int i = 0; i < M.nthreads; i++) if (waiting(threads[i]) && listed(threads[i])) thread_row(ui, threads[i], 0, now);
                kit_fold_end(ui);
            }
        }
        side_group(ui, threads, "pinned", TR(threads_pinned), &list_closed[1], is_pinned, now);
        static bool running_closed;
        if (ui_pref(PREF_RUNNING_GROUP)) side_group(ui,threads,"running",TR(settings_running),&running_closed,grouped_running,now);
        if (ui_pref(PREF_GROUP)) recent_groups(ui,threads,now);
        ui_project *cur = model_current_project();
        for (int pi = 0; pi < M.nprojects; pi++) {
            if (M.projects[pi].bot) continue;   /* bots' homes: their rows below (bots_section) */
            if (!cur || &M.projects[pi] == cur) project_group(ui, threads, &M.projects[pi], now);
        }
        side_group(ui, threads, "snoozed", TR(threads_snoozed), &list_closed[2], is_snoozed, now);
        side_group(ui, threads, "archived", TR(threads_archived), &list_closed[3], is_archived, now);
    }
    hot = hot_next;
    memset(&hot_next, 0, sizeof hot_next);
    ask_at = ask_next;
    memset(&ask_next, 0, sizeof ask_next);
}
bool ui_thread_list_test_listed(const ui_thread *t) { return listed(t); }   /* self test (J19) */
