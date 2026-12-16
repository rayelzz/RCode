/* 通过鼠标事件检查分区排序。用四个标题的实际纵坐标验证布局，B、T、F、O 分别是 Bots、会话、文件、大纲。 */
#include "ui/test/selftest.h"
#include "ui/ui_internal.h"
#include <stdio.h>
#include <string.h>

static cui_rect rect(cui_ctx *ui, const char *id) { return cui_get_rect(ui, cui_make_id(ui, id)); }

static bool ordered(cui_ctx *ui, const char *order) {
    float end = 0;
    for (const char *s = order; *s; s++) {
        const char *id = *s == 'B' ? "bots-head" : *s == 'T' ? "threads-head" : *s == 'F' ? "files-head" : "outline-head";
        cui_rect r = rect(ui, id);
        if (r.h <= 0 || r.y < end - 1) return false;
        end = r.y + r.h;
    }
    return true;
}

enum { UP, DOWN, ESCAPE, OUTSIDE, WITHOUT_BOTS, CLICK, RESIZE, MENU };
static const struct { const char *start; int action; const char *order; } moves[] = {
    { "outline-head", ESCAPE, "BTFO" },
    { "outline-head", UP, "OBTF" },
    { "bots-head", OUTSIDE, "OBTF" },
    { "bots-head", DOWN, "OTFB" },
    { "bots-head", UP, "BOTF" },
    { "threads-area", DOWN, "BOFT" },
    { "files-head", WITHOUT_BOTS, "BFOT" },
    { "bots-head", DOWN, "FOTB" },
    { "outline-head", CLICK, "FOTB" },
    { "bench-outline-grip", RESIZE, "FOTB" },
    { "threads-project", MENU, "FOTB" },
};

int ui_test_sidebar_sort(cui_ctx *ui, const char *scenario) {
    static int step, i;
    static double due;
    static float previous;
    double now = yc_now();
    if (now < due) return 0;
    due = now + 0.08;
    if (step == 0) {
        if (strcmp(scenario, "restore")) {
            M.sidebar_shown = M.bots_panel_closed = true;
            M.bench_threads_closed = M.bench_files_closed = M.bench_outline_open = false;
        }
        step = 1;
        due = now + 0.6;
        return 0;
    }
    if (step == 8) { fprintf(stderr, "selftest: sidebar order %s ok\n", scenario); return 1; }
    if (!strcmp(scenario, "restore")) {
        if (!ordered(ui, "FOTB") || !M.bots_panel_closed || !M.bench_outline_open) goto fail;
        selftest_shot("sidebar-restored");
        step = 8;
        return 0;
    }
    const int action = moves[i].action;
    cui_rect r = rect(ui, moves[i].start), area = rect(ui, "bench-sections");
    switch (step) {
    case 1:
        if (action == WITHOUT_BOTS) { ui_pref_set(PREF_BOTS, 0); due = now + 0.5; }
        break;
    case 2:
        if (r.h <= 0) goto fail;
        previous = ui_sidebar_test_threads_height();
        cui_input_mouse_move(ui, r.x + (action == WITHOUT_BOTS ? 4 : r.w / 2),
                            r.y + (action == DOWN && !strcmp(moves[i].start, "threads-area") ? r.h - 12 : r.h / 2));
        break;
    case 3:
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
        if (action != CLICK && action != RESIZE) due = now + 0.4;
        break;
    case 4:
        if (ui_bench_dragging() != (action <= WITHOUT_BOTS)) goto fail;
        if (action == RESIZE) cui_input_mouse_move(ui, r.x + r.w / 2, r.y + r.h / 2 - 18);
        else if (action <= WITHOUT_BOTS)
            cui_input_mouse_move(ui, area.x + (action == OUTSIDE ? area.w + 40 : 80),
                                area.y + (action == DOWN || action == OUTSIDE ? area.h - 3 : 3));
        if (action == UP && i == 1) selftest_shot("sidebar-drag");
        if (action == ESCAPE) cui_input_key(ui, CUI_KEY_ESCAPE, true, 0);
        break;
    case 5:
        if (action == ESCAPE) cui_input_key(ui, CUI_KEY_ESCAPE, false, 0);
        cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
        due = now + 0.35;
        break;
    case 6:
        if (action == WITHOUT_BOTS) { ui_pref_set(PREF_BOTS, 1); due = now + 0.5; }
        break;
    case 7:
        if (!ordered(ui, moves[i].order) || !M.bots_panel_closed || M.bench_files_closed || M.bench_threads_closed ||
            M.bench_outline_open != (action >= CLICK)) goto fail;
        if (action == RESIZE && ui_sidebar_test_threads_height() < previous + 15) goto fail;
        if (action == MENU && !cui_popover_is_open(ui, "threads-project-menu")) goto fail;
        if (++i == (int)(sizeof moves / sizeof moves[0])) ui_session_flush();
        else step = 0;
        break;
    }
    step++;
    return 0;
fail:
    fprintf(stderr, "selftest: sidebar order failed move=%d step=%d order=%d%d%d%d moving=%d\n",
            i, step, M.bench_order[0], M.bench_order[1], M.bench_order[2], M.bench_order[3], ui_bench_dragging());
    selftest_shot("sidebar-failed");
    return -1;
}
