/* 工作台固定分三层。窄窗侧栏浮在内容之上，要最后绘制。 */
#include "ui/ui_internal.h"

static void split(cui_ctx *ui, ui_split_opts *opts, void (*first)(cui_ctx *), void (*second)(cui_ctx *)) {
    ui_split_info info;
    ui_split_begin(ui, opts, &info);
    for (int i = 0; i < 2; i++) {
        int part = info.floating ? 1 - i : i;
        if (ui_split_part(ui, part)) {
            if (part) second(ui);
            else first(ui);
            ui_split_part_end(ui);
        }
    }
    ui_split_end(ui);
}

static void sidebar(cui_ctx *ui) {
    ui_frame_sidebar_top(ui);
    ui_bench_sections(ui);
}

static void panel(cui_ctx *ui) {
    ui_panel_head(ui);
    cui_box body;
    ui_panel_body(ui, &body);
    cui_box_begin(ui, &body);
    ui_panel_content(ui);
    cui_box_end(ui);
}

static void workspace(cui_ctx *ui) {
    ui_frame_main_top(ui);
    cui_box card;
    ui_workspace_card(ui, &card);
    cui_box_begin(ui, &card);
    ui_split_opts opts;
    ui_workspace_split(ui, &opts);
    split(ui, &opts, ui_workspace_chat, panel);
    ui_workspace_picker(ui);
    cui_box_end(ui);
}

static void column(cui_ctx *ui) {
    ui_split_opts opts;
    ui_frame_term_split(ui, &opts);
    split(ui, &opts, workspace, ui_frame_term);
}

void ui_workbench(cui_ctx *ui) {
    ui_bench_order_frame(ui);
    cui_box row;
    ui_frame_row(ui, &row);
    cui_box_begin(ui, &row);
    ui_dock_rail(ui);
    ui_split_opts opts;
    ui_frame_sidebar_split(ui, &opts);
    split(ui, &opts, sidebar, column);
    cui_box_end(ui);
}
