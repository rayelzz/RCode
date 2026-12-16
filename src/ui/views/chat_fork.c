/* 两种分叉共用请求与确认。新会话按返回的 ID 打开，不占用项目草稿。 */
#include "ui/ui_internal.h"
#include "ui/kit/tilefx.h"
#include "ui/look/bench_style.h"
#include <math.h>
#include "proto/link.h"
#include "os/daemon.h"
#include <stdlib.h>
#include <string.h>

bool ui_fork_allowed(const ui_thread *t) {
    return t && t->id > 0 && !t->is_draft && !t->fork.side && !t->parent && !t->driven && !t->archived &&
           t->turn_count > 0 && (t->wt_state == YC_WT_NONE || t->wt_state == YC_WT_READY);
}

void ui_fork_request(ui_thread *t, int seq, const char *question) {
    int link = yc_link_state();
    const char *why = !ui_fork_allowed(t) ? TR(chat_side_off) : t->fork_pending ? TR(chat_side_busy)
                    : link != YC_LINK_UP && link != YC_LINK_LOCAL ? TR(app_link_not_sent) : NULL;
    if (why) { yc_replace(&M.toast_text, why); M.toast_tone = 2; return; }
    static uint64_t serial;
    if (!serial) serial = ((uint64_t)(yc_now() * 1000000) << 16) ^ (uint64_t)yc_self_pid();
    yc_msg *m = yc_msg_new(CMD_FORK);
    m->thread = t->id;
    m->seq = seq;
    m->ver = ++serial;
    if (seq) {
        char title[512];
        TRF(title, sizeof title, chat_fork_title, TS("title", t->title ? t->title : TR(common_thread)));
        m->s4 = yc_strdup(title);
    } else if (question) ui_fork_payload(t, m, question);
    t->fork_pending = m;
    yc_core_send(yc_msg_clone(m));
}

void ui_fork_answer(const yc_msg *m) {
    ui_thread *t = model_thread(m->thread), *x = model_thread((int64_t)m->base);
    if (!t || !t->fork_pending || t->fork_pending->ver != m->ver) return;
    if (!x || x->fork.source != t->id) {
        yc_replace(&M.toast_text, m->s1 ? yc_tr_core_rot(m->s1) : TR(core_fork_failed));
        M.toast_tone = 2;
    } else {
        if (t->fork_draft) ui_fork_consume(t, x);
        /* 空白侧聊仍需打开，已发送问题的侧聊可在后台继续。 */
        bool stay=x->fork.side && t->fork_pending->s1 && *t->fork_pending->s1 && ui_pref(PREF_SIDE_STAY);
        if (stay) {
            yc_replace(&M.toast_text,TR(settings_side_started));
            M.toast_tone=0;
        } else if (ui_shown_thread() == t) {
            if (x->fork.side) {
                ui_thread *old = model_thread(t->sub_view);
                if (old && old != x && old->fork.side) ui_side_close(t, old);
                t->want_focus = false;
                t->sub_view = x->id;
            }
            else ui_select_thread(x->id);
            x->want_focus = true;
        }
    }
    free(t->fork_draft); t->fork_draft = NULL;
    yc_msg_free(t->fork_pending); t->fork_pending = NULL;
}

int ui_side_count(const ui_thread *t) {
    int n = 0;
    for (int i = 0; i < M.nsubs; i++) if (M.subs[i]->fork.side && M.subs[i]->fork.source == t->id) n++;
    return n;
}

void ui_side_close(ui_thread *t, ui_thread *x) {
    if (!t || !x || !x->fork.side || x->fork.source != t->id) return;
    if (!x->item_count && !x->turn_count && !x->nitems && !ui_thread_busy(x) &&
        !ui_draft_has(x) && !x->nquotes && !x->nattach)
        ui_cmd(CMD_DELETE_THREAD, 0, x->id, NULL, NULL, YC_DELETE_UNUSED_SIDE, 0);
    t->sub_view = 0;
    t->want_focus = true;
}

typedef struct {
    bool hovered, open;
    int counts[TILE_STATES];
} side_button;

/* 图标旁每种状态只占一个圆点和一个数字，顺序与展开时一致。 */
static float side_counts(cui_ctx *ui, const side_button *b, const cui_rect *r) {
    static const int order[] = {TILE_ERROR, TILE_WAITING, TILE_RUNNING, TILE_REVIEW, TILE_IDLE};
    float x = UI_BUTTON;
    for (int i = 0; i < TILE_STATES; i++) {
        int state = order[i];
        if (!b->counts[state]) continue;
        char count[16];
        yc_snprintf(count, sizeof count, "%d", b->counts[state]);
        float w = ceilf(ui_bench_width(ui, BENCH_TIME, count));
        if (r) {
            ui_dock_dot(ui, (cui_vec2){r->x + x + 4, r->y + r->h / 2}, state, 1, -1);
            ui_bench_text(ui, BENCH_TIME, count, (cui_rect){r->x + x + 12, r->y, w, r->h}, ui_c(ui_pal()->text));
        }
        x += w + 19;
    }
    return x;
}

static void paint_side_button(cui_ctx *ui, cui_rect r, void *user) {
    const side_button *b = user;
    const yc_palette *p = ui_pal();
    if (b->open || b->hovered)
        cui_draw_rect(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(b->open ? p->selected_inactive : p->hover));
    float x = r.x + UI_BUTTON / 2, y = r.y + r.h / 2;
    /* 前面的气泡带两行文字，右下方的气泡只画露出的部分。 */
    const yc_stroke bubbles[] = {
        { YC_STROKE_ARC,  { x - 1.5f, y - 1.5f, 4.75f, 2.65f, 8.2f } },
        { YC_STROKE_LINE, { x - 5.7f, y + 0.75f, x - 6, y + 3.3f } },
        { YC_STROKE_LINE, { x - 6, y + 3.3f, x - 3, y + 3 } },
        { YC_STROKE_LINE, { x - 3.5f, y - 2.5f, x - 1.5f, y - 2.5f } },
        { YC_STROKE_LINE, { x - 3.5f, y - 0.5f, x + 0.5f, y - 0.5f } },
        { YC_STROKE_ARC,  { x + 2, y + 1.75f, 4.25f, -0.72f, 0.5f } },
        { YC_STROKE_LINE, { x + 5.75f, y + 3.8f, x + 6.2f, y + 6.2f } },
        { YC_STROKE_LINE, { x + 6.2f, y + 6.2f, x + 3.6f, y + 5.7f } },
        { YC_STROKE_ARC,  { x + 2, y + 1.75f, 4.25f, 1.18f, 2.32f } },
    };
    ui_stroke(ui, bubbles, sizeof bubbles / sizeof *bubbles, 1.15f, ui_c(b->hovered || b->open ? p->text : p->text_muted));
    side_counts(ui, b, &r);
}

/* 窗口自测使用实际点击区域。 */
static cui_rect test_button, test_panel;
cui_rect ui_side_test_rect(bool panel) { return panel ? test_panel : test_button; }

void ui_side_menu(cui_ctx *ui, ui_thread *t) {
    bool allowed = ui_fork_allowed(t);
    side_button b = { .hovered = ui_hovering(ui, "side-chats"), .open = cui_popover_is_open(ui, "side-list") };
    int count = 0;
    for (int i = 0; i < M.nsubs; i++) {
        ui_thread *s = M.subs[i];
        if (!s->fork.side || s->fork.source != t->id) continue;
        count++;
        b.counts[ui_dock_session_state(s)]++;
    }
    if (!allowed && !count) return;
    if (b.counts[TILE_RUNNING] && ui_motion_on() && cui_window_focused(ui)) cui_request_wakeup(ui, 1.0f / 30);
    cui_canvas_result hit = ui_painted(ui, "side-chats", CUI_PX(side_counts(ui, &b, NULL)), CUI_PX(UI_BUTTON), paint_side_button, &b, sizeof b);
    test_button = hit.rect;
    test_panel = b.open ? cui_get_rect(ui, cui_make_id(ui, "side-list")) : (cui_rect){0};
    if (hit.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    if (!count) {
        if (hit.hovered) kit_tooltip(ui, TR(chat_side_new), UI_K_NONE);
        if (hit.clicked) ui_fork_request(t, 0, NULL);
        return;
    }
    /* 沿用 Dock 的悬停延时和离开宽限。单击可直接打开，或固定悬停卡片。 */
    typedef struct { double since; bool pinned; } side_hover;
    side_hover *h = cui_state(ui, cui_make_id(ui, "side-hover"), sizeof *h);
    if (!hit.hovered) h->since = 0;
    if (!b.open) h->pinned = false;
    if (hit.clicked) {
        if (h->pinned) cui_popover_close(ui, "side-list");
        else { h->pinned = true; cui_popover_open(ui, "side-list"); }
        h->since = -1;
    } else if (hit.hovered && !b.open && h->since >= 0) {
        if (!h->since) h->since = cui_time(ui);
        double left = UI_DOCK_CARD_DELAY - (cui_time(ui) - h->since);
        if (left > 0) cui_request_wakeup(ui, (float)left);
        else { cui_popover_open(ui, "side-list"); h->since = -1; }
    }
    ui_thread *selected = NULL;
    kit_popover(ui, "side-list", .placement = CUI_PLACE_BOTTOM_END, .anchor = hit.rect,
                .hover = !h->pinned || hit.hovered, .width = fminf(352, cui_viewport_size(ui).x - 16), .pad = 6, .gap = 5) {
        if (kit_menu_item(ui, TR(chat_side_new), .icon = CUI_ICON_PLUS, .disabled = !allowed)) ui_fork_request(t, 0, NULL);
        selected = ui_dock_sessions(ui, t->project, t);
    }
    if (selected) {
        cui_popover_close(ui, "side-list");
        ui_thread *old = model_thread(t->sub_view);
        if (old && old != selected && old->fork.side) ui_side_close(t, old);
        t->want_focus = false;
        t->sub_view = selected->id;
        selected->want_focus = true;
    }
}

void ui_fork_origin(cui_ctx *ui, ui_thread *t) {
    char label[140];
    ui_thread *s = model_thread(t->fork.source);
    if (t->fork.side) yc_snprintf(label, sizeof label, "%s", TR(chat_side));
    else TRF(label, sizeof label, chat_fork_source, TN("n", t->fork.turn));
    cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8, .pad_x = 14, .pad_y = 4) {
        if (!t->fork.side && !t->fork.detached && s && s->turn_count >= t->fork.turn) {
            if (kit_link(ui, "source", label)) {
                s->reveal_seq = t->fork.seq;
                s->reveal_frames = 6;
                ui_go_to_thread(s->id);
            }
        } else kit_text(ui, label, .small = true, .tone = KIT_TONE_MUTED);
        kit_text(ui, t->fork.title ? yc_tr_core_rot(t->fork.title) : "", .fill = true, .small = true, .nowrap = true, .tone = KIT_TONE_DIM);
        kit_text(ui, TR(chat_fork_files), .small = true, .tone = KIT_TONE_MUTED);
    }
}

void ui_fork_item(cui_ctx *ui, ui_thread *t, ui_item *it) {
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        if (!t->fork.side) kit_text(ui, TR(chat_fork_point), .small = true, .tone = KIT_TONE_MUTED);
        if (t->fork.portable) kit_text(ui, it->resolved ? TR(chat_fork_partial) : TR(chat_fork_text), .small = true, .tone = KIT_TONE_DIM);
        if (t->fork.portable && it->input && *it->input && kit_link(ui, "context", TR(chat_fork_context))) it->open = !it->open;
    }
    if (it->open && it->input) kit_text(ui, it->input, .small = true, .tone = KIT_TONE_MUTED, .fill = true, .anywhere = true);
}
