/* 冬日模式只消费工作台已有的状态。关闭时不建画布、不申请动画帧。 */
#include "ui/ui_internal.h"
#include "ui/look/winter.h"
#include "ui/test/selftest.h"
#include "proto/link.h"
#ifdef __APPLE__
#include "os/winter_mac.h"
#endif
#include <math.h>
#include <string.h>

typedef struct {
    int64_t thread;
    int pose;
    bool pet, cap;
} shelf;

static struct {
    int decor, feedback;
    bool active, animate, connected, desk, waiting_list;
    unsigned epoch;
    double reconnect;
    bool baseline;
    bool results;
    int64_t list_project;
    int waiting, seq;
    int64_t first;
    double since;
    int64_t target;
    double now, sent, cheer, plow, release, shake;
    int64_t dragging;
    cui_vec2 start, drop;
    cui_rect shelf;
    float side;
    bool anchored;
} W;

static float age(double start) { return start ? (float)(W.now - start) : 100; }
static float clampf(float x, float low, float high) { return fminf(high, fmaxf(low, x)); }

void ui_winter_begin(cui_ctx *ui) {
    bool enabled = ui_pref(PREF_WINTER) != 0;
    int decor = enabled ? ui_pref(PREF_WINTER_DECOR) : 0;
    int feedback = enabled ? ui_pref(PREF_WINTER_FEEDBACK) : 0;
    bool desk = enabled && ui_pref(PREF_WINTER_DESKTOP) && ui_pref(PREF_NOTIFY_WAITING);
    bool active = decor || feedback || desk;
    if (!active && !W.active) return;
    int link = yc_link_state();
    bool connected = link == YC_LINK_UP || link == YC_LINK_LOCAL;
    bool motion = ui_motion_on() && cui_window_focused(ui) && !ui_settings_shown();
#ifdef __APPLE__
    if (yc_winter_locked(decor || feedback || desk)) motion = desk = false;
#endif
    W.baseline = feedback != W.feedback || connected != W.connected || W.reconnect != M.link_back_at;
    W.reconnect = M.link_back_at;
    if (W.baseline) W.epoch++;
    if (decor != W.decor || W.baseline || !connected || !motion) {
        W.dragging = 0;
        W.sent = W.cheer = W.plow = W.release = W.shake = 0;
    }
    W.active = active;
    W.now = cui_time(ui);
    W.feedback = feedback;
    W.decor = decor;
    W.animate = motion;
    W.connected = connected;
    W.desk = desk && connected;
    W.waiting = 0;
    W.anchored = false;
    if (!W.desk) {
        W.first = 0;
        W.since = 0;
    }
    if ((W.list_project ? !feedback : !W.desk) || !connected) W.waiting_list = false;
#ifdef __APPLE__
    if (!W.desk) yc_winter_panel(NULL, NULL, false);
#endif
    if (W.side > 0 && fabsf(M.sidebar_width - W.side) > 1 && motion && decor >= 2) W.shake = W.now;
    W.side = M.sidebar_width;
}

void ui_winter_sent(const ui_thread *t) {
    if (!W.feedback || !W.animate || !W.connected) return;
    W.sent = W.now;
    W.target = t->is_draft ? 0 : t->id;
    W.cheer = 0;
}

/* 与原通知共用一次遍历。只把亲眼收到的本轮完成事件用作一次性动效。 */
void ui_winter_note(ui_thread *t, bool looking) {
    if (!W.active || !W.connected) return;
    if (W.desk && t->ask_seq && !t->archived) {
        if (!W.waiting && (W.first != t->id || W.seq != t->ask_seq)) {
            W.first = t->id;
            W.seq = t->ask_seq;
            W.since = 0;
        }
        W.waiting += t->pending;
    }
    if (!W.feedback || !t->note_seen || W.baseline) return;
    /* 快速回复可能在一次取消息里开始并结束。 */
    bool ended = t->note_status == TH_STARTING || t->note_status == TH_RUNNING || t->turn_count > t->note_turn;
    if (ended && t->status == TH_IDLE && t->turn_result == YC_TURN_COMPLETE && !t->pending) {
        t->gift_epoch = W.epoch;
        t->gift_turn = t->turn_count;
    }
    if (!t->gift_turn) return;
    if (t->gift_turn != t->turn_count || t->gift_epoch != W.epoch || !t->unseen || t->turn_result != YC_TURN_COMPLETE) t->gift_turn = 0;
    if (looking && t->gift_turn && ui_thread_to_review(t)) {
        t->gift_turn = 0;
        if (W.animate) {
            W.cheer = W.now;
            W.target = t->id;
            W.sent = 0;
        }
    }
}

static void paint_shelf(cui_ctx *ui, cui_rect r, void *data) {
    const shelf *s = data;
    float x = r.x + r.w - 8 - r.h * .52f, y = r.y + r.h;
    bool selected = s->thread == W.target;
    float plow = selected ? age(W.plow) : 100, drop = selected ? age(W.release) : 100;
    float progress = clampf(plow / 1.65f, 0, 1);
    float truck = r.x - 60 + (r.w + 60) * progress;
    if (s->cap) {
        float rise = plow < 1.65f ? 1 : clampf((plow - 2.6f) / 1.5f, 0, 1);
        for (int i = 0; i < 2; i++) {
            float start = r.x + 2 + (i ? r.w * .61f : 0), end = r.x + (i ? r.w - 3 : r.w * .26f);
            if (plow < 1.65f) start = fmaxf(start, truck + 56);
            winter_snowcap(ui, start, y, end - start, 7 * rise);
        }
        if (plow < 1.65f) {
            cui_push_clip(ui, (cui_rect){r.x, y - 44, r.w, 52});
            winter_truck(ui, truck, y);
            for (int i = 0; i < 12; i++) {
                float a = fmodf(3 * plow + i * .217f, 1);
                cui_draw_circle(ui, (cui_vec2){truck + 61 + 17 * a, y - 4 - 56 * a * (1 - a)}, 1.7f, (cui_color){217, 238, 255, 225});
            }
            cui_pop_clip(ui);
        }
    }
    if (s->pet && W.dragging != s->thread && drop >= .42f) {
        float hop = 0;
        if (drop < .75f) hop = 8 * sinf((drop - .42f) * 9.52f);
        if (selected && age(W.cheer) < .55f) hop = 10 * sinf(age(W.cheer) * 5.71f);
        if (plow < 1.65f && fabsf(x - truck - 35) < 58) hop = 25 * cosf((x - truck - 35) * .027f);
        winter_penguin(ui, s->pose, x, y - hop, r.h, W.animate ? (float)fmod(W.now, 120) : 0, false);
    }
}

bool ui_winter_shelf_begin(cui_ctx *ui, ui_thread *t, bool primary) {
    if ((!W.decor && !W.feedback) || !primary || t->pane_h < 390) return false;
    int64_t anchor = t->id ? t->id : -t->project;
    if (!W.target && W.sent) W.target = anchor;
    if (W.target && W.target != anchor) {
        W.dragging = 0;
        W.sent = W.cheer = W.plow = W.release = 0;
        W.target = 0;
    }
    int pose = WINTER_REST;
    if (W.connected) {
        if (t->ask_seq) pose = ui_ask_is_form(t) ? WINTER_QUESTION : WINTER_ASK;
        else if (t->status == TH_ERROR) pose = WINTER_ERROR;
        else if (ui_thread_busy(t)) pose = t->status == TH_STARTING || (W.target == t->id && age(W.sent) < .65f) ? WINTER_THINK : WINTER_WORK;
        else if (t->turn_result == YC_TURN_COMPLETE && W.target == anchor && age(W.cheer) < 1.6f) pose = WINTER_DONE;
    }
    bool pet = W.feedback == 2 && t->pane_h >= 410;
    if (pet && t->ask_seq) {
        if (ui_ask_is_form(t)) pet = t->pane_h >= 620;
        else {
            cui_push_id_int(ui, t->ask_seq);
            float card = cui_get_rect(ui, cui_make_id(ui, "ask-card")).h;
            cui_pop_id(ui);
            if (card > t->pane_h - 190) pet = false;
        }
    }
    float h = pet ? clampf((t->pane_h - 370) * .21f, 48, 89) : W.decor ? 8 : 1;
    cui_column_begin(ui, &(cui_box){.width = CUI_FILL});
    shelf s = {anchor, pose, pet, W.decor != 0};
    bool hit = W.animate && (pet || W.decor >= 2);
    cui_canvas_result a =
        cui_canvas_ex(ui, "winter-shelf", CUI_FILL, CUI_PX(h), paint_shelf, &s, sizeof s, &(cui_canvas_opts){.no_input = !hit, .unclipped = true});
    W.shelf = a.rect;
    W.anchored = a.rect.w > 0;
    if (!W.anchored) {
        cui_request_wakeup(ui, 0);
        return true;
    }
    float x = a.rect.w - 8 - h * .52f;
    bool over = pet && fabsf(a.mouse.x - x) < h * .59f;
    bool snow = W.decor >= 2 && a.mouse.y > h - 8 && (a.mouse.x < a.rect.w * .26f || a.mouse.x > a.rect.w * .61f);
    if (hit && a.hovered && (over || snow)) cui_set_cursor(ui, CUI_CURSOR_HAND);
    if (a.pressed && !W.dragging && over) {
        W.dragging = anchor;
        W.start = cui_mouse_pos(ui);
        W.target = anchor;
        W.release = 0;
    } else if (a.clicked && !W.dragging && snow) {
        W.target = anchor;
        W.plow = W.now;
    }
    if (W.dragging && W.dragging != anchor) W.dragging = 0;
    if (W.dragging && !cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
        W.drop = cui_mouse_pos(ui);
        W.release = W.now;
        W.dragging = 0;
    }
    if (pet && W.animate && (pose == WINTER_WORK || pose == WINTER_THINK || pose == WINTER_DONE))
        cui_request_wakeup(ui, pose == WINTER_WORK ? 1.f / 18 : 1.f / 9);
    return true;
}

cui_rect ui_winter_test_shelf(bool *lifted, bool *plowing) {
    if (lifted) *lifted = W.dragging != 0;
    if (plowing) *plowing = age(W.plow) < 1.65f;
    return W.anchored ? W.shelf : (cui_rect){0};
}

static void scatter(cui_ctx *ui, float x, float y, float t, bool confetti) {
    static const cui_color colors[] = {{253, 116, 93, 255}, {255, 202, 95, 255}, {91, 216, 185, 255}, {118, 171, 255, 255}, {194, 143, 255, 255}};
    if (t < 0 || t > 1.3f) return;
    for (int i = 0; i < (confetti ? 42 : 15); i++) {
        float vx = sinf(i * 21.31f) * (confetti ? 190 : 70);
        float vy = -(.44f + .56f * fabsf(cosf(3.7f * i))) * (confetti ? 300 : 140);
        cui_vec2 a = {x + t * vx, y + vy * t + 240 * t * t};
        cui_color col = cui_alpha(confetti ? colors[i % 5] : (cui_color){210, 235, 255, 255}, clampf(1.4f - t, 0, 1));
        if (confetti) cui_draw_line(ui, a, (cui_vec2){a.x + 5 * cosf(t * 7 + i), a.y + 5 * sinf(t * 7 + i)}, 2.6f, col);
        else cui_draw_circle(ui, a, 1.9f, col);
    }
}

static void paint_window(cui_ctx *ui, cui_rect r, void *unused) {
    (void)unused;
    float time = W.animate ? (float)fmod(W.now, 3600) : 0;
    if (W.decor && r.w > 380) winter_lights(ui, r.w * .32f, 2, r.w * .40f, W.decor == 1 ? 0 : time);
    if (W.decor >= 2 && W.animate) {
        /* 只落在边沿和留白，前后两层用不同速度，不在正文上加遮罩。 */
        int count = (W.decor == 3 ? 96 : 36);
        for (int i = 0; i < count; i++) {
            float k = fabsf(sinf(i * 13.41f)), z = .65f + 1.1f * k;
            float y = fmodf(i * 73.13f + time * (16 + 12 * z), r.h - UI_STATUS);
            float d = 1.5f + 4 * k + 1.3f * sinf(time + i);
            float x = i % 2 ? d : r.w - d;
            if (i % 3 == 0 && M.sidebar_shown && M.sidebar_width > 0) x = M.sidebar_width + UI_MARGIN + d;
            if (W.anchored && i % 4 == 0) {
                cui_rect a = W.shelf;
                x = a.x + fmodf(213.71f * i, a.w) + sinf(time + i) * 3;
                y = a.y + fmodf(i * 41 + time * (14 + z * 9), a.h + 2);
            }
            cui_draw_circle(ui, (cui_vec2){x, y}, z, ui_pal()->dark ? (cui_color){224, 242, 255, 162} : (cui_color){114, 166, 217, 147});
        }
        scatter(ui, W.shelf.x, W.shelf.y, age(W.shake), false);
    }
    if (!W.anchored || !W.animate) return;
    cui_rect a = W.shelf;
    float x = a.x + a.w - 8 - a.h * .52f, y = a.y + a.h;
    if (W.dragging || age(W.release) < .42f) {
        cui_vec2 pos = W.dragging ? cui_mouse_pos(ui) : W.drop;
        float t = W.dragging ? 0 : age(W.release) / .42f;
        float dx = pos.x - W.start.x, dy = pos.y - W.start.y;
        float cx = clampf(x + dx * (1 - t), a.h / 2, r.w - a.h / 2);
        float bottom = clampf(y + dy * (1 - t * t) - 46 * t * (1 - t), a.h, r.h);
        winter_penguin(ui, WINTER_REST, cx, bottom, a.h, time, true);
    }
    if (age(W.cheer) < 1.3f || age(W.release) < 1.73f) {
        cui_push_clip(ui, (cui_rect){a.x, fmaxf(0, y - 140), a.w, fminf(y, 140)});
        if (W.decor >= 2) scatter(ui, x, y, age(W.release) - .42f, false);
        if (age(W.cheer) < 1.3f) scatter(ui, a.x + a.w * .55f, y - 6, age(W.cheer), true);
        cui_pop_clip(ui);
    }
    if (age(W.sent) < .56f) {
        float t = age(W.sent) / .56f;
        float u = a.x + a.w * (.9f - .42f * t), v = a.y + a.h - 125 * t;
        cui_color c = cui_alpha((cui_color){135, 190, 254, 255}, 1 - t * t);
        cui_draw_rect_border(ui, (cui_rect){u - 13, v - 9, 26, 18}, CUI_CORNERS(3), cui_alpha((cui_color){245, 250, 255, 255}, 1 - t * t), c, 1.5f);
        cui_vec2 path[] = {{u - 12, v - 7}, {u, v + 2}, {u + 12, v - 7}};
        cui_draw_polyline(ui, path, 3, 1.7f, c, false);
    }
}

#ifdef __APPLE__
/* 多条等待只列项目和请求种类。点进去后由原卡片处理，角落提示本身无审批能力。 */
static void desktop(cui_ctx *ui) {
    int64_t id = 0;
    int seq = 0;
    if (yc_winter_take(&id, &seq)) {
        ui_thread *t = model_thread(id);
        if (W.waiting > 1) {
            W.list_project = 0;
            W.results = false;
            W.waiting_list = true;
            M.front = true;
        } else if (t && t->ask_seq == seq && seq) ui_winter_open(id);
        cui_request_wakeup(ui, 0);
    }
    if (cui_window_focused(ui) || !W.waiting || W.waiting_list) {
        W.since = 0;
        yc_winter_panel(NULL, NULL, false);
        if (!W.waiting) W.first = 0;
        return;
    }
    if (!W.since) W.since = W.now;
    if (age(W.since) < 1.2f) {
        yc_winter_panel(NULL, NULL, false);
        cui_request_wakeup(ui, 1.21f - age(W.since));
        return;
    }
    ui_thread *t = model_thread(W.first);
    if (!t || t->ask_seq != W.seq) {
        yc_winter_panel(NULL, NULL, false);
        return;
    }
    const ui_project *p = model_project(t->project);
    char summary[128];
    TRF(summary, sizeof summary, winter_count, TN("n", W.waiting));
    yc_winter_reminder message = {t->id, t->ask_seq,
                                  W.waiting > 1 ? RCODE_APP_NAME
                                  : p           ? p->name
                                                : TR(common_thread),
                                  W.waiting > 1       ? summary
                                  : ui_ask_is_form(t) ? TR(winter_question)
                                                      : TR(winter_approval)};
    yc_winter_panel(&message, ui_ask_is_form(t) ? "?" : "🏮", W.feedback == 2);
}
#endif

static bool matches(const ui_thread *t) {
    if (t->parent || t->archived) return false;
    if (W.list_project && (t->project != W.list_project || t->fork.side || t->driven)) return false;
    return W.results ? ui_thread_to_review(t) && t->turn_result == YC_TURN_COMPLETE : t->ask_seq != 0;
}

/* 只有角落小图标有单独目的地，图块其余位置保持原来的跳转顺序。 */
bool ui_winter_pick(const ui_project *project, cui_rect r, cui_vec2 m) {
    if (!W.feedback || !W.connected || m.y < r.y + r.h * .61f || m.y > r.y + r.h + 3 || r.w <= 0) return false;
    bool gift = m.x > r.x + r.w * .61f && (project->sum_marks & YC_PROJECT_COMPLETED);
    bool ask = m.x < r.x + r.w * .39f && project->sum_waiting && !project->sum_error;
    if (!gift && !ask) return false;
    W.list_project = project->id;
    W.results = gift;
    int64_t only = 0;
    for (int i = 0; i < M.nthreads; i++)
        if (matches(M.threads[i])) {
            if (only) {
                W.waiting_list = true;
                return true;
            }
            only = M.threads[i]->id;
        }
    if (only) ui_winter_open(only);
    return only != 0;
}

static void request_list(cui_ctx *ui) {
    bool any = false;
    const char *title = W.results ? TR(threads_chip_review) : TR(threads_waiting);
    kit_dialog(ui, title, &W.waiting_list, .width = 460) {
        cui_scroll(ui, .id = "winter-list", .width = CUI_FILL, .height = CUI_PX(fminf(280, cui_viewport_size(ui).y * .45f))) {
            for (int i = 0; i < M.nthreads + M.nsubs; i++) {
                ui_thread *t = i < M.nthreads ? M.threads[i] : M.subs[i - M.nthreads];
                if (!matches(t)) continue;
                any = true;
                const ui_project *p = model_project(t->project);
                char label[256], full[512];
                yc_snprintf(full, sizeof full, "%s · %s", p && p->name ? p->name : TR(common_thread), t->title ? t->title : TR(common_thread));
                ui_fit_text(ui, CUI_FONT_BODY, UI_FONT, full, fminf(390, cui_viewport_size(ui).x - 90), true, label, sizeof label);
                cui_push_id_int(ui, i);
                if (kit_link(ui, "request", label)) {
                    ui_winter_open(t->id);
                    W.waiting_list = false;
                    cui_request_wakeup(ui, 0);
                }
                cui_pop_id(ui);
            }
        }
        if (!any) W.waiting_list = false;
    }
}

void ui_winter_end(cui_ctx *ui) {
    if (!W.active) return;
#ifdef __APPLE__
    if (W.desk) desktop(ui);
#endif
    if (W.waiting_list) request_list(ui);
    if (!W.anchored) {
        W.dragging = 0;
        W.sent = W.cheer = W.release = W.plow = 0;
    }
    bool effects = W.anchored && (W.dragging || age(W.release) < 1.73f || age(W.sent) < .56f || age(W.cheer) < 1.3f || age(W.plow) < 4.1f);
    if (!W.decor && !effects) return;
    cui_paint_overlay(ui, paint_window, NULL, 0);
    if (W.animate && (W.decor >= 2 || effects)) cui_request_wakeup(ui, effects ? 1.f / 45 : 1.f / 24);
}
