/* 用真实设置、输入框和模拟 ACP 走过审批，检查完成、拒绝及重启。 */
#include "ui/test/selftest.h"
#include "ui/ui_internal.h"
#include <stdio.h>
#include <string.h>

int ui_test_winter(cui_ctx *ui, const char *scenario) {
    static int step, rows, ask;
    static double since;
    static int64_t main_id, other;
    ui_thread *t = model_thread(M.selected);
    double now = yc_now(), elapsed = now - since;
    if (step && elapsed > 18) {
        fprintf(stderr, "selftest: winter timeout step=%d status=%d pending=%d result=%d\n", step, t ? t->status : -1, t ? t->pending : -1,
                t ? t->turn_result : -1);
        return -1;
    }
    if (!t || elapsed < .28) return 0;
    bool lifted, plowing;
    cui_rect r = ui_winter_test_shelf(&lifted, &plowing);
    switch (step) {
    case 0:
        if (!strcmp(scenario, "restart")) {
            if (ui_pref(PREF_WINTER) || ui_pref(PREF_WINTER_DECOR) != 3 || ui_pref(PREF_WINTER_FEEDBACK) != 1) return -1;
            ui_pref_set(PREF_WINTER, 1);
            break;
        }
        if (ui_pref(PREF_WINTER) || ui_pref(PREF_WINTER_DECOR) != 2 || ui_pref(PREF_WINTER_FEEDBACK) != 2 || ui_pref(PREF_WINTER_DESKTOP))
            return -1;
        ui_pref_set(PREF_LANGUAGE, 2);
        ui_set_theme_mode(ui, 1);
        ui_settings_open(SET_PAGE_APPEARANCE);
        ui_settings_test_search("企鹅");
        break;
    case 1:
        if (!strcmp(scenario, "restart")) {
            if (!ui_pref(PREF_WINTER) || ui_pref(PREF_WINTER_DECOR) != 3 || ui_pref(PREF_WINTER_FEEDBACK) != 1) return -1;
            selftest_shot("winter-effects");
            fprintf(stderr, "selftest: winter restored\n");
            return 1;
        }
        if (ui_settings_test_rows() != 1) {
            fprintf(stderr, "selftest: winter search=%d\n", ui_settings_test_rows());
            return -1;
        }
        ui_settings_test_search("");
        ui_settings_test_scroll(100000);
        break;
    case 2:
        rows = ui_settings_test_rows();
        selftest_shot("winter-off");
        break;
    case 3:
        ui_pref_set(PREF_WINTER, 1);
        break;
    case 4:
        ui_settings_test_scroll(100000);
        break;
    case 5:
        if (ui_settings_test_rows() < rows + 2) return -1;
        selftest_shot("winter-settings");
        break;
    case 6:
        ui_settings_test_close();
        if (cui_viewport_size(ui).x < 1000) M.sidebar_shown = false;
        main_id = t->id;
        yc_snprintf(ui_draft(t), UI_DRAFT_CAP, "为搜索框补一组测试 steady");
        ui_composer_test_send(t);
        break;
    case 7:
        if (!t->ask_seq) return 0;
        ask = t->ask_seq;
        yc_snprintf(ui_draft(t), UI_DRAFT_CAP, "保留草稿");
        break;
    case 8:
        selftest_shot("winter-ask");
        break;
    case 9:
        ui_pref_set(PREF_WINTER, 0);
        break;
    case 10:
        if (r.w > 0 || t->ask_seq != ask || strcmp(ui_draft(t), "保留草稿")) return -1;
        selftest_shot("winter-disabled");
        break;
    case 11:
        ui_pref_set(PREF_WINTER, 1);
        ui_ask_answer(t, "allow");
        break;
    case 12:
        if (t->ask_seq) return 0;
        selftest_shot("winter-running");
        break;
    case 13:
        if (ui_thread_busy(t)) return 0;
        if (t->turn_result != YC_TURN_COMPLETE) return -1;
        break;
    case 14:
        selftest_shot("winter-done");
        if (r.h < 40) {
            fprintf(stderr, "selftest: winter shelf %.0f, pane %.0f\n", r.h, t->pane_h);
            return -1;
        }
        cui_input_mouse_move(ui, r.x + r.w - 8 - r.h * .52f, r.y + r.h * .5f);
        break;
    case 15:
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
        break;
    case 16:
        cui_input_mouse_move(ui, r.x + r.w * .6f, r.y - 63);
        break;
    case 17:
        if (!lifted) {
            fprintf(stderr, "selftest: winter drag missed\n");
            return -1;
        }
        selftest_shot("winter-lift");
        break;
    case 18:
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
        break;
    case 19:
        cui_input_mouse_move(ui, r.x + r.w * .16f, r.y + r.h - 3);
        break;
    case 20:
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
        break;
    case 21:
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
        break;
    case 22:
        if (!plowing || lifted) {
            fprintf(stderr, "selftest: winter plow missed\n");
            return -1;
        }
        selftest_shot("winter-plow");
        break;
    case 23:
        ui_cmd(CMD_NEW_THREAD, t->project, 0, "mock", "quick rich markdown", 0, 0);
        break;
    case 24:
        for (int i = 0; i < M.nthreads; i++) {
            ui_thread *x = M.threads[i];
            if (x->id != main_id && x->project == t->project && x->turn_result == YC_TURN_COMPLETE && ui_thread_to_review(x)) other = x->id;
        }
        if (!other || !(model_project(t->project)->sum_marks & YC_PROJECT_COMPLETED)) return 0;
        selftest_shot("winter-gift");
        break;
    case 25:
        M.panel_max = M.panel_open = true;
        if (!ui_winter_pick(model_project(t->project), (cui_rect){0, 0, 36, 36}, (cui_vec2){31, 31})) return -1;
        break;
    case 26:
        if (t->id != other || M.panel_open) return -1;
        if (t->unseen || (model_project(t->project)->sum_marks & YC_PROJECT_COMPLETED)) return 0;
        ui_select_thread(main_id);
        break;
    case 27:
        ui_set_theme_mode(ui, 0);
        ui_pref_set(PREF_WINTER_DECOR, 1);
        ui_pref_set(PREF_ANIMATIONS, 0);
        break;
    case 28:
        selftest_shot("winter-static");
        break;
    case 29:
        yc_snprintf(ui_draft(t), UI_DRAFT_CAP, "再执行一次检查");
        ui_composer_test_send(t);
        break;
    case 30:
        if (!t->ask_seq) return 0;
        ui_ask_answer(t, "reject");
        break;
    case 31:
        if (t->ask_seq || ui_thread_busy(t)) return 0;
        if (t->turn_result != YC_TURN_STOPPED && t->turn_result != YC_TURN_DECLINED) return -1;
        ui_pref_set(PREF_ANIMATIONS, 1);
        ui_pref_set(PREF_WINTER_FEEDBACK, 1);
        ui_pref_set(PREF_WINTER_DECOR, 3);
        ui_pref_set(PREF_WINTER, 0);
        break;
    default:
        fprintf(stderr, "selftest: winter approval preserved, completed and stopped\n");
        return 1;
    }
    step++;
    since = now;
    return 0;
}
