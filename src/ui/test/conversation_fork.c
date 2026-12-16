/* 从真实输入框发送侧聊，点击引用和回复分叉，核对模拟 Agent 真正收到的上下文。 */
#include "ui/test/selftest.h"
#include "ui/views/chat_work.h"
#include "ui/ui_internal.h"
#include "proto/link.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static void point(cui_ctx *ui, bool side) {
    cui_rect r = kit_test_reply_action(side);
    cui_input_mouse_move(ui, r.x + r.w / 2, r.y + r.h / 2);
}

static void type(ui_thread *t, const char *text) {
    yc_snprintf(ui_draft(t), UI_DRAFT_CAP, "%s", text);
    t->want_focus = t->caret_end = true;
}

int ui_test_conversation_fork(cui_ctx *ui, const char *scenario) {
    static int step, reply;
    static int64_t source, side, forked;
    static double since;
    ui_thread *selected = model_thread(M.selected), *t = model_thread(source), *x = model_thread(side);
    double now = yc_now(), elapsed = now - since;
    if (step && elapsed > 12) {
        fprintf(stderr, "selftest: fork timeout %d selected=%lld source=%lld side=%lld\n", step, (long long)M.selected, (long long)source, (long long)side);
        selftest_shot("fork-timeout");
        return -1;
    }
    if (elapsed < 0.06) return 0;
    switch (step) {
    case 0:
        if (!selected) return 0;
        ui_set_theme_mode(ui, !strcmp(scenario, "A") ? 0 : 1);
        M.select_next_new = selected->project;
        source = -selected->id;
        ui_cmd(CMD_NEW_THREAD, selected->project, 0, "mock", "quick FIRST_ONLY", 0, 0);
        break;
    case 1:
        if (!selected || selected->id == -source || M.select_next_new) return 0;
        source = selected->id;
        ui_select_thread(source);
        break;
    case 2:
        if (!t || ui_thread_busy(t) || !t->turn_count) return 0;
        for (int i = 0; i < t->nitems; i++) if (t->items[i].kind == IT_TEXT && t->items[i].status == YC_REPLY_FINAL) reply = t->items[i].seq;
        if (!reply) return 0;
        type(t, "/side");
        break;
    case 3:
        if (!ui_composer_test_slash()) return 0;
        selftest_shot("fork-menu");
        ui_cmd(CMD_PROMPT, 0, source, "quick SECOND_ONLY FORK_BUSY", NULL, 0, 0);
        break;
    case 4:
        if (t->status != TH_RUNNING) return 0;
        if (!strcmp(scenario,"stay")) ui_pref_set(PREF_SIDE_STAY,1);
        type(t, "/btw quick SIDE_ONLY");
        break;
    case 5:
        cui_input_key(ui, CUI_KEY_ENTER, true, 0);
        cui_input_key(ui, CUI_KEY_ENTER, false, 0);
        break;
    case 6:
        if (!strcmp(scenario,"stay")) {
            if (t->fork_pending || !ui_side_count(t)) return 0;
            if (t->sub_view || selected!=t) return -1;
            ui_pref_reset(PREF_SIDE_STAY);
            fprintf(stderr,"selftest: side stay ok\n");
            return 1;
        }
        if (!t->sub_view || t->fork_pending) return 0;
        side = t->sub_view;
        break;
    case 7:
        if (!x || !x->turn_count || ui_thread_busy(x) || elapsed < 0.4) return 0;
        if (t->nqueue || t->turn_count != 2 || !ui_thread_busy(t) || !x->fork.side || !x->fork.portable ||
            ui_draft_has(t) || !selftest_acp_received("SECOND_ONLY", "/btw") || !selftest_acp_received("SIDE_ONLY", NULL)) return -1;
        if (ui_dock_mode(ui) == UI_DOCK_COMPOSER) {
            /* 侧聊的输入框最后绘制。并排时圆点应留在左边，窄窗覆盖主聊时不能挂在侧聊上。 */
            cui_rect dock = ui_dock_test_composer(), side_box = ui_composer_test_rect();
            if (t->side_overlay ? dock.w > 0 : dock.w <= 0 || dock.x + dock.w > side_box.x) {
                fprintf(stderr, "selftest: fork dock x=%.0f w=%.0f side=%.0f overlay=%d\n", dock.x, dock.w, side_box.x, t->side_overlay);
                return -1;
            }
        }
        if (!strcmp(scenario, "list")) {
            /* 隐藏测试窗口没有系统焦点。主动确认已读，再从同一入口发起一条仍在运行的侧聊。 */
            ui_cmd(CMD_THREAD_SEEN, 0, x->id, NULL, NULL, x->turn_count, 0);
            ui_side_close(t, x);
            ui_pref_set(PREF_SIDE_STAY, 1);
            ui_fork_request(t, 0, "quick FORK_BUSY");
            step = 30; since = now; return 0;
        }
        selftest_shot("fork-side");
        type(t, "main draft");
        point(ui, true);
        break;
    case 30: {
        if (elapsed < 0.4 || x->unseen || t->fork_pending || ui_side_count(t) != 2) return 0;
        ui_pref_reset(PREF_SIDE_STAY);
        cui_rect b = ui_side_test_rect(false);
        if (b.w <= UI_BUTTON * 2 || t->sub_view) return -1;
        cui_input_mouse_move(ui, b.x + 12, b.y + b.h / 2);
        break;
    }
    case 31: {
        cui_rect p = ui_side_test_rect(true);
        if (elapsed < 0.7 || p.h < 140) return 0;
        selftest_shot("side-read");
        cui_input_mouse_move(ui, p.x + 80, p.y + p.h - 20);
        break;
    }
    case 32: cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true); break;
    case 33: cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false); break;
    case 34:
        if (t->sub_view != side || ui_side_test_rect(true).h > 0 || elapsed < 0.4) return 0;
        if (ui_side_count(t) != 2 || ui_shown_thread() != t) return -1;
        selftest_shot("side-reopened");
        fprintf(stderr, "selftest: side read reopened\n");
        return 1;
    case 8: cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true); break;
    case 9: cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false); break;
    case 10:
        if (!t->nquotes || t->sub_view || elapsed < 0.35) return 0;
        if (t->quotes[0].source != side || strcmp(ui_draft(t), "main draft") || t->nqueue) return -1;
        selftest_shot("fork-quote");
        point(ui, false);
        break;
    case 11: cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true); break;
    case 12: cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false); break;
    case 13:
        if (!selected || selected == t || !selected->nitems || elapsed < 0.35) return 0;
        if (selected->turn_count || selected->fork.source != t->id || selected->fork.seq != reply ||
            selected->fork.side || selected->root != t->root || selected->nitems != 6) return -1;
        for (int i = 0; i < 5; i++) {
            const ui_item *a = &t->items[i], *b = &selected->items[i];
            if (!b->loaded) return 0;
            if (a->seq != b->seq || a->status != b->status || a->fold != b->fold || a->work != b->work) return -1;
            if (a->kind == IT_TOOL && (b->kind != IT_PAST_TOOL || b->input || b->output || b->detail || b->fold != FOLD_HIDDEN_TEST)) return -1;
        }
        if (selected->items[4].kind != IT_PAST_TEXT || selected->items[4].fold == FOLD_HIDDEN_TEST) return -1;
        forked = selected->id;
        selftest_shot("fork-thread");
        break;
    case 14:
        ui_chat_test_show_groups(selected, cui_time(ui));
        break;
    case 15:
        if (!(selected->items[0].work & WORK_OPEN) || !(selected->items[2].work & WORK_ROW)) return -1;
        ui_chat_test_toggle_group(forked);
        break;
    case 16:
        if (elapsed < 0.35) return 0;
        if (selected->items[3].fold == FOLD_HIDDEN_TEST || (t->items[0].work & WORK_OPEN)) return -1;
        selftest_shot("fork-work");
        break;
    case 17:
        ui_pref_set(PREF_TOOL_DENSITY, 2);
        break;
    case 18:
        if (!selected->items[2].gone || !selected->items[3].gone || selected->items[4].gone) return -1;
        ui_pref_reset(PREF_TOOL_DENSITY);
        break;
    case 19:
        if (ui_thread_busy(t)) return 0;
        ui_cmd(CMD_DELETE_THREAD, 0, source, NULL, NULL, 0, 0);
        break;
    case 20:
        if (t || x) return 0;
        ui_cmd(CMD_PROMPT, 0, forked, "quick THIRD_ONLY", NULL, 0, 0);
        break;
    case 21:
        if (!selected->turn_count || ui_thread_busy(selected)) return 0;
        if (selected->turn_count != 1 || !selftest_acp_received("FIRST_ONLY", "SECOND_ONLY") || !selftest_acp_received("THIRD_ONLY", "SIDE_ONLY")) return -1;
        fprintf(stderr, "selftest: fork ok\n");
        return 1;
    }
    since = now;
    step++;
    return 0;
}
