/* 项目 Dock 和侧聊共用状态分组、计时及滚动列表。只有项目 Dock 筛选未读结果。 */
#include "ui/ui_internal.h"
#include "ui/look/bench_style.h"
#include "ui/kit/tilefx.h"
#include <math.h>
#include <time.h>
#include <stdlib.h>

enum { FAILED, WAITING, WORKING, FINISHED, STOPPED, DECLINED, IDLE, SECTIONS };
enum { VISIBLE_ROWS = 7 };
#define CARD_ROW 32.0f

typedef struct {
    ui_thread *thread;
    int kind, count;
    bool hot, current;
} card_line;

typedef struct {
    kit_tile tile;
    const ui_project *project;
} card_head;

static void paint_head(cui_ctx *ui, cui_rect r, void *user) {
    const card_head *head = user;
    const yc_palette *p = ui_pal();
    kit_tile_paint(ui, &head->tile, (cui_rect){r.x + 8, r.y + 7, 30, 30});
    ui_bench_text(ui, BENCH_NAME, head->project->name, (cui_rect){r.x + 48, r.y + 3, r.w - 56, 20}, ui_c(p->text));
    ui_bench_text(ui, BENCH_TIME, head->project->path, (cui_rect){r.x + 48, r.y + 23, r.w - 56, 17}, ui_c(p->text_muted));
}

static void paint_group(cui_ctx *ui, cui_rect r, void *user) {
    const card_line *line = user;
    const yc_palette *p = ui_pal();
    const int names[] = { TR_chat_status_error, TR_dock_waiting, TR_dock_working, TR_dock_finished,
                          TR_chat_card_end_stopped, TR_tool_perm_denied, TR_chat_status_idle };
    cui_color dim = ui_c(p->text_muted);
    cui_draw_rect(ui, (cui_rect){r.x, r.y, r.w, 1}, CUI_CORNERS(0), ui_c(p->separator));
    float x = r.x + 9;
    x += ui_bench_text(ui, BENCH_TIME, yc_tr(names[line->kind]), (cui_rect){x, r.y, r.w - 60, r.h}, dim) + 7;
    char count[16];
    yc_snprintf(count, sizeof count, "%d", line->count);
    float w = ceilf(ui_bench_width(ui, BENCH_NUMBER, count));
    cui_draw_rect(ui, (cui_rect){x, r.y + 8, w + 10, 16}, CUI_CORNERS(5), ui_c(p->hover));
    ui_bench_text(ui, BENCH_NUMBER, count, (cui_rect){x + 5, r.y, w, r.h}, dim);
}

static void paint_thread(cui_ctx *ui, cui_rect r, void *user) {
    const card_line *line = user;
    const ui_thread *t = line->thread;
    const yc_palette *p = ui_pal();
    float cy = r.y + r.h / 2, right = r.x + r.w - 10;
    if (line->hot || line->current) cui_draw_rect(ui, r, CUI_CORNERS(6), cui_alpha(ui_c(p->accent), line->current ? 0.20f : 0.13f));
    cui_rect icon = {r.x + 9, cy - 8, 16, 16};
    if (line->kind == WORKING) {
        float a = ui_motion_on() ? (float)fmod(cui_time(ui), 1.0) * 6.283185f : 0;
        cui_vec2 c = {icon.x + 8, cy};
        cui_draw_arc(ui, c, 5.7f, 0, 6.283185f, 1.6f, cui_alpha(ui_c(p->accent), 0.22f));
        cui_draw_arc(ui, c, 5.7f, a, a + 4.6f, 1.6f, ui_c(p->accent));
    } else if (line->kind == FINISHED) {
        cui_draw_icon(ui, CUI_ICON_CIRCLE_CHECK, icon, 15, ui_c(p->git[YC_GIT_ADDED]));
    } else if (line->kind >= STOPPED) {
        const char *mark = line->kind == STOPPED ? CUI_ICON_PAUSE : line->kind == DECLINED ? CUI_ICON_CIRCLE_X : CUI_ICON_CIRCLE;
        cui_draw_icon(ui, mark, icon, 15, ui_c(p->text_muted));
    } else {
        bool error = line->kind == FAILED;
        cui_draw_icon(ui, error ? CUI_ICON_CIRCLE_ALERT : CUI_ICON_MESSAGE_SQUARE, icon, 15, ui_c(error ? p->error : p->warning));
    }
    char stamp[48] = "";
    if (line->hot) {
        right -= 16;
        cui_draw_icon(ui, CUI_ICON_ARROW_RIGHT, (cui_rect){right, cy - 8, 16, 16}, 15, ui_c(p->accent));
    } else {
        if (line->kind != WORKING) ui_ago(t->updated, time(NULL), stamp, sizeof stamp);
        else if (t->started > 0) {
            int seconds = (int)fmax(0, yc_now() - t->started);
            if (seconds >= 3600) yc_snprintf(stamp, sizeof stamp, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
            else yc_snprintf(stamp, sizeof stamp, "%02d:%02d", seconds / 60, seconds % 60);
        }
        float w = ceilf(ui_bench_width(ui, BENCH_TIME, stamp));
        right -= w;
        ui_bench_text(ui, BENCH_TIME, stamp, (cui_rect){right, r.y, w, r.h}, ui_c(p->text_muted));
    }
    const char *title = t->fork.side && !t->turn_count ? TR(chat_side_new) : t->title;
    ui_bench_text(ui, BENCH_THREAD, title && *title ? title : TR(common_thread),
                  (cui_rect){r.x + 34, r.y, right - r.x - 43, r.h}, ui_c(p->text));
}

static int group_for(const ui_thread *t) {
    if (t->pending || t->sent_waiting) return WAITING;
    if (t->status == TH_ERROR || t->turn_result == YC_TURN_FAILED) return FAILED;
    if (ui_thread_busy(t) || t->nbg || t->agents_running || t->sent_running) return WORKING;
    if (t->turn_result == YC_TURN_COMPLETE) return FINISHED;
    if (t->turn_result == YC_TURN_STOPPED) return STOPPED;
    if (t->turn_result == YC_TURN_DECLINED) return DECLINED;
    return IDLE;
}

int ui_dock_session_state(const ui_thread *t) {
    static const int states[SECTIONS] = { TILE_ERROR, TILE_WAITING, TILE_RUNNING, TILE_REVIEW, TILE_IDLE, TILE_IDLE, TILE_IDLE };
    return states[group_for(t)];
}

/* M.subs 不随更新时间重排。只排本次绘制的侧聊行，不改变主列表和子代理顺序。 */
static int side_order(const void *a, const void *b) {
    const card_line *x = a, *y = b;
    int64_t tx = x->thread->updated, ty = y->thread->updated;
    if (tx == ty) { tx = x->thread->id; ty = y->thread->id; }
    int order = (tx < ty) - (tx > ty);
    return x->kind == WAITING ? -order : order;
}

ui_thread *ui_dock_sessions(cui_ctx *ui, int64_t project, const ui_thread *parent) {
    int count = parent ? M.nsubs : M.nthreads;
    card_line *lines = cui_frame_alloc(ui, ((size_t)count + SECTIONS) * sizeof *lines);
    if (!lines) return NULL;
    int n = 0;
    for (int group = 0; group < (parent ? SECTIONS : FINISHED + 1); group++) {
        int start = n;
        for (int i = 0; i < count; i++) {
            ui_thread *t = parent ? M.subs[i] : M.threads[group == WAITING ? count - 1 - i : i];
            if (parent) {
                if (!t->fork.side || t->fork.source != parent->id) continue;
            } else {
                if (t->project != project || t->id <= 0 || t->parent || t->driven || t->fork.side || t->archived || t->snooze_until) continue;
                if (group == FINISHED && !ui_thread_to_review(t)) continue;
            }
            if (group_for(t) != group) continue;
            if (n == start) lines[n++] = (card_line){.kind = group};
            lines[n++] = (card_line){.thread = t, .kind = group, .current = parent && parent->sub_view == t->id};
            lines[start].count++;
        }
        if (parent && n > start + 2) yc_qsort(lines + start + 1, n - start - 1, sizeof *lines, side_order);
    }
    if (!n) {
        if (!parent) {
            kit_separator(ui);
            cui_box(ui, .width = CUI_FILL, .pad_y = 12) {
                kit_text(ui, TR(dock_nothing), .small = true, .tone = KIT_TONE_DIM, .fill = true, .center = true);
            }
        }
        return NULL;
    }
    int first = 0, last = 0;
    const card_line *selected = NULL;
    cui_push_id_int(ui, (int)(parent ? parent->id : project));
    cui_virtual_list(ui, "sessions", n, CARD_ROW, CUI_PX(fminf(n, VISIBLE_ROWS) * CARD_ROW), &first, &last) {
        for (int i = first; i < last; i++) {
            card_line *line = &lines[i];
            if (!line->thread) {
                cui_push_id_int(ui, line->kind);
                ui_painted(ui, "section", CUI_FILL, CUI_PX(CARD_ROW), paint_group, line, sizeof *line);
                cui_pop_id(ui);
                continue;
            }
            cui_push_id_int(ui, (int)line->thread->id);
            line->hot = ui_hovering(ui, "session") || cui_focus_visible(ui, cui_make_id(ui, "session"));
            cui_canvas_result hit = ui_bench_item(ui, "session", CARD_ROW, paint_thread, line, sizeof *line);
            if (hit.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
            if (hit.clicked) selected = line;
            if (line->kind == WORKING) cui_request_wakeup(ui, ui_motion_on() && cui_window_focused(ui) ? 1.0f / 30 : 1.0f);
            cui_pop_id(ui);
        }
    }
    if (selected) cui_scroll_jump(ui, "sessions", 0);
    cui_pop_id(ui);
    cui_request_wakeup(ui, 30);
    return selected ? selected->thread : NULL;
}

bool ui_dock_card(cui_ctx *ui, const ui_project *project) {
    card_head head = {.project = project};
    ui_project_tile(ui, project, &head.tile, false, ui_c(ui_pal()->popup_bg));
    head.tile.active = false;
    head.tile.parts = head.tile.marks = 0;
    head.tile.fx = TILE_FX_NONE;
    ui_painted(ui, "heading", CUI_FILL, CUI_PX(46), paint_head, &head, sizeof head);

    ui_thread *selected = ui_dock_sessions(ui, project->id, NULL);
    if (!selected) return false;
    int group = group_for(selected);
    if ((group == WAITING || group == FINISHED) && ui_pref(PREF_WINTER) && ui_pref(PREF_WINTER_FEEDBACK))
        ui_winter_open(selected->id);
    else ui_go_to_thread(selected->id);
    return true;
}
