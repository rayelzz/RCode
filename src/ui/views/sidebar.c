/* 工作台侧栏，项目颜色、Bots、会话和文件区。 */
#include "ui/ui_internal.h"
#include <math.h>
#include <string.h>

/* a project's badge color (Winc's badge_color and preferred_color, crates/winc-config/src/state.rs,
 * Apache-2.0): FNV-1a of the folder's name; the first YC_BADGE_COLORS projects each a different
 * one, a later one taking the next free color from its own */
static int preferred_color(const char *path) {
    const char *name = strrchr(path, '/');
    name = name && name[1] ? name + 1 : path;
    uint32_t h = 0x811c9dc5u;
    for (const unsigned char *q = (const unsigned char *)name; *q; q++) h = (h ^ *q) * 0x01000193u;
    return (int)(h % YC_BADGE_COLORS);
}

int ui_badge_color(const ui_project *pr) {
    /* the first ones by id (the order they were added in), not by their place in the list: moving a project
     * (batch 14, CMD_PROJECT_MOVE) does not change another's color */
    bool taken[YC_BADGE_COLORS] = { false };
    int64_t after = 0;
    for (int n = 0; n < YC_BADGE_COLORS; n++) {
        const ui_project *next = NULL;   /* the lowest id above the last one */
        for (int i = 0; i < M.nprojects; i++)
            if (M.projects[i].id > after && (!next || M.projects[i].id < next->id)) next = &M.projects[i];
        if (!next) break;
        after = next->id;
        int c = preferred_color(next->path ? next->path : "");
        for (int k = 0; k < YC_BADGE_COLORS && taken[c]; k++) c = (c + 1) % YC_BADGE_COLORS;
        taken[c] = true;
        if (next == pr) return c;
    }
    return preferred_color(pr && pr->path ? pr->path : "");
}

static float threads_shown_h;
float ui_sidebar_test_threads_height(void) { return threads_shown_h; }

static void bench_view(cui_ctx *ui, float height) {
    float minimum = M.sidebar_view == VIEW_GIT ? 9 * UI_TREE_ROW : M.sidebar_view == VIEW_SEARCH ? 5 * UI_TREE_ROW : 0;
    if (height < minimum) {
        cui_scroll(ui, .id = "bench-view-scroll", .width = CUI_FILL, .height = CUI_FILL) {
            cui_column(ui, .width = CUI_FILL, .height = CUI_PX(minimum)) { ui_aside_view(ui); }
        }
    } else ui_aside_view(ui);
}

/* 分隔线调整相邻展开区的高度。Bots 高度由内容决定，折叠的分区不参与分配。 */
static void divider(cui_ctx *ui, const char *id, int above, int below, float min, const float heights[]) {
    bool enabled = above >= 0 && heights[below] > 0;
    float h = enabled ? heights[above] : 0;
    float pair = h + heights[below];
    if (ui_section_divider(ui, id, enabled, h, min, pair - min, &h)) {
        M.bench_threads_height = M.bench_outline_height = 0;
    } else if (enabled && h != heights[above]) {
        /* 文件区占剩余空间。只有会话和大纲展开时，由大纲高度决定分界。 */
        if (heights[BENCH_FILES] > 0 && heights[BENCH_THREADS] > 0)
            M.bench_threads_height = above == BENCH_THREADS ? h : below == BENCH_THREADS ? pair - h : heights[BENCH_THREADS];
        if (above == BENCH_OUTLINE) M.bench_outline_height = h;
        if (below == BENCH_OUTLINE) M.bench_outline_height = pair - h;
    }
}

static void draw_section(cui_ctx *ui, int section, float turn, float height, float body) {
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_PX(height), .clip = true) {
        ui_bench_section_background(ui, section);
        cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) {
            switch (section) {
            case BENCH_BOTS:
                ui_aside_bots(ui, turn, body);
                break;
            case BENCH_THREADS:
                ui_bench_thread_header(ui, turn);
                if (body > 0.5f) cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .clip = true) { ui_thread_list(ui); }
                break;
            case BENCH_FILES:
                ui_bench_file_header(ui, turn);
                if (body > 0.5f) cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .clip = true) { bench_view(ui, body); }
                break;
            case BENCH_OUTLINE:
                ui_bench_outline_header(ui, turn);
                if (body > 0.5f) cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .clip = true) { ui_outline_rows(ui, CUI_FILL); }
                break;
            }
        }
    }
}

void ui_bench_sections(cui_ctx *ui) {
    float shown = kit_fold_progress(ui, "bots-shown", ui_bots_on());
    float bots = kit_fold_progress(ui, "bots-panel-fold", !M.bots_panel_closed);
    float bot_body = shown > 0.002f ? ui_bots_height(5) : 0;
    float bot_height = roundf(shown * (UI_BOTS_HEADER + bot_body * bots));
    float t = kit_fold_progress(ui, "bench-threads-fold", !M.bench_threads_closed);
    float f = kit_fold_progress(ui, "bench-files-fold", !M.bench_files_closed);
    const ui_tab *tab=ui_tab_active();
    bool detached=M.outline_place && tab && tab->kind==TAB_FILE;
    float o=detached?0:kit_fold_progress(ui,"bench-outline-fold",M.bench_outline_open);
    float h = cui_get_rect(ui, cui_make_id(ui, "bench-sections")).h;
    if (h <= 0) h = cui_viewport_size(ui).y - UI_TOP_INSET - UI_STATUS - UI_BENCH_TOP_H;
    float base = h - bot_height - 2 * UI_BENCH_HEADER - UI_BENCH_OUTLINE - 2 * UI_SECTION_FOOT_H;
    if (detached) base+=UI_BENCH_OUTLINE+UI_SECTION_FOOT_H;
    float file_head = ui_bench_file_header_height(ui);
    float space = fmaxf(1, base - (file_head - UI_BENCH_HEADER));
    float min = fminf(3 * UI_BENCH_ROW, space / (2 + o));
    float outline = M.bench_outline_height > 0 ? M.bench_outline_height : roundf(base / 4);
    outline = fmaxf(min, fminf(space - min * (t + f), outline));
    float rest = space - o * outline;
    /* 视图工具换行只占文件区的空间。会话与文件都展开时，保留原先的拖动值或 45% 的默认值。 */
    float threads = M.bench_threads_height > 0 ? M.bench_threads_height : roundf((base - o * outline) * 0.45f);
    threads = fmaxf(min, fminf(rest - min, threads));
    float th = t * (rest - f * (rest - threads));
    float files = f * (rest - t * threads);
    float symbols = o * (space - fmaxf(t, f) * (space - outline));
    threads_shown_h = th;

    const float turns[] = { bots, t, f, o };
    const float bodies[] = { bot_body, th, files, symbols };
    const float heights[] = { bot_height, UI_BENCH_HEADER + th, file_head + files, UI_BENCH_OUTLINE + symbols };
    cui_column(ui, .id = "bench-sections", .width = CUI_FILL, .height = CUI_FILL, .clip = true) {
        int previous = -1, flexible = 0;
        for (int i = 0; i < BENCH_SECTIONS; i++) {
            int section = M.bench_order[i];
            if (detached && section==BENCH_OUTLINE) continue;
            if (section == BENCH_BOTS) {
                if (bot_height < 1) continue;
            } else {
                if (flexible) divider(ui, flexible == 1 ? "bench-threads-grip" : "bench-outline-grip", previous, section, min, bodies);
                if (turns[section] >= 0.998f) previous = section;
                flexible++;
            }
            draw_section(ui, section, turns[section], heights[section], bodies[section]);
        }
    }
}

/* the view the sidebar shows (files, search, Git) */
void ui_aside_view(cui_ctx *ui) {
    switch (M.sidebar_view) {
    case VIEW_SEARCH: ui_search_view(ui); break;
    case VIEW_GIT: ui_git_view(ui); break;
    default: ui_files_tree(ui); break;
    }
}
