/* 工作台的分区标题。项目图标、项目菜单和切换顺序都由 Dock 提供。 */
#include "ui/ui_internal.h"
#include "ui/look/bench_style.h"
#include "ui/layout/split.h"
#include <math.h>
#include <string.h>

#define GUTTER 8.0f
#define PREFIX_START (4 + BENCH_CHEVRON + BENCH_ICON_GAP)
#define HEADING_PAD 5.0f
#define TOOLBAR_H 28.0f
#define WRAP_H (TOOLBAR_H + 2)
#define HEADER_GAP 4.0f
#define PROJECT_MIN 74.0f
#define BRANCH_MIN 24.0f

/* 三个标题的箭头、文字和后续图标共用相同的起点。 */
typedef struct { const char *title; float turn; bool hover; char file[256]; } fold_label;

static float prefix_width(cui_ctx *ui) {
    float a = ui_bench_width(ui, BENCH_TITLE, TR(threads_title));
    float b = ui_bench_width(ui, BENCH_TITLE, TR(view_files));
    float c = ui_bench_width(ui, BENCH_TITLE, TR(files_outline));
    return PREFIX_START + ceilf(fmaxf(c, fmaxf(a, b))) + HEADING_PAD;
}

static void paint_prefix(cui_ctx *ui, cui_rect r, void *user) {
    const fold_label *f = user;
    const yc_palette *p = ui_pal();
    const float cy = r.y + r.h / 2;
    float width = prefix_width(ui);
    /* 大纲标题右侧给树形收放按钮留位，悬停底色只包住箭头和标题。 */
    if (f->hover) {
        cui_rect label = { r.x, r.y, fminf(width, r.w), r.h };
        cui_draw_rect(ui, label, CUI_CORNERS(BENCH_ROW_RADIUS), cui_alpha(ui_c(p->hover), 0.45f));
    }
    ui_icon_chevron(ui, r.x + 4 + BENCH_CHEVRON / 2, cy, BENCH_CHEVRON * 0.56f, f->turn * 1.57079633f, ui_c(p->text_muted));
    ui_bench_text(ui, BENCH_TITLE, f->title, (cui_rect){r.x + PREFIX_START, r.y, width - PREFIX_START - HEADING_PAD, r.h}, ui_c(p->text_muted));
    if (f->file[0]) {
        float x = r.x + width + HEADER_GAP + HEADING_PAD;
        ui_icon_file_faded(ui, x, cy, f->file, p->dark, 1, BENCH_ICON);
        x += BENCH_ICON + BENCH_ICON_GAP;
        ui_bench_text(ui, BENCH_NAME, f->file, (cui_rect){x, r.y, r.x + r.w - x - HEADING_PAD, r.h}, ui_c(p->text_muted));
    }
}

static bool fold_button(cui_ctx *ui, const char *id, const char *title, float turn, bool outline) {
    fold_label f = { .title = title, .turn = turn, .hover = ui_hovering(ui, id) };
    if (outline) {
        const ui_tab *tab = ui_tab_active();
        if (tab && tab->kind == TAB_FILE && tab->path && tab->root == model_current_root()) {
            const char *slash = strrchr(tab->path, '/');
            yc_snprintf(f.file, sizeof f.file, "%s", slash ? slash + 1 : tab->path);
        }
    }
    if (f.hover) cui_set_cursor(ui, CUI_CURSOR_HAND);
    return ui_painted(ui, id, outline ? CUI_FILL : CUI_PX(prefix_width(ui)), CUI_PX(26), paint_prefix, &f, sizeof f).clicked && !ui_bench_dragging();
}

typedef struct {
    kit_tile tile;
    char name[160];
    bool lit;
} heading;

static void paint_heading(cui_ctx *ui, cui_rect r, void *user) {
    const heading *h = user;
    const yc_palette *p = ui_pal();
    if (h->lit) cui_draw_rect(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    float x = r.x + HEADING_PAD, cy = r.y + r.h / 2;
    if (h->tile.key) {
        kit_tile_paint(ui, &h->tile, (cui_rect){x, cy - BENCH_ICON / 2, BENCH_ICON, BENCH_ICON});
        x += BENCH_ICON + BENCH_ICON_GAP;
    }
    float room = r.x + r.w - x - 20;
    x += ui_bench_text(ui, BENCH_NAME, h->name, (cui_rect){x, r.y, room, r.h}, ui_c(p->text));
    ui_icon_chevron(ui, x + 10, cy, 6, 1.57079633f, ui_c(p->text_muted));
}

static void project_button(cui_ctx *ui, const ui_project *cur, bool files) {
    const char *id = files ? "files-project" : "threads-project";
    const char *menu = files ? "files-project-menu" : "threads-project-menu";
    heading h = { 0 };
    h.lit = ui_hovering(ui, id) || cui_popover_is_open(ui, menu);
    yc_snprintf(h.name, sizeof h.name, "%s", cur ? cur->name : TR(sidebar_no_project));
    if (cur) {
        ui_project_tile(ui, cur, &h.tile, false, ui_c(ui_pal()->sidebar_bg));
        h.tile.active = false;
    }
    cui_canvas_result b = ui_painted(ui, id, CUI_FILL, CUI_PX(TOOLBAR_H), paint_heading, &h, sizeof h);
    if (b.hovered) {
        cui_set_cursor(ui, CUI_CURSOR_HAND);
        if (cur && !cui_popover_is_open(ui, menu)) {
            char tip[768];
            const char *path = files ? model_root_path(model_current_root()) : cur->path;
            yc_snprintf(tip, sizeof tip, "%s\n%s", cur->name, path ? path : "");
            kit_tooltip(ui, tip, UI_K_NONE);
        }
    }
    if (b.clicked) cui_popover_toggle(ui, menu);
    kit_menu(ui, menu, .placement = CUI_PLACE_BOTTOM_START, .width = 268) { ui_dock_project_items(ui, cur); }
}

typedef struct { char name[256]; bool lit, worktree; } branch_label;

static void paint_branch_label(cui_ctx *ui, cui_rect r, void *user) {
    const branch_label *b = user;
    const yc_palette *p = ui_pal();
    if (b->lit) cui_draw_rect(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    cui_color ink = ui_c(b->lit ? p->text : p->text_muted);
    float cy = r.y + r.h / 2;
    /* 空间紧时优先留下分支名。工作树标记始终可见。 */
    bool icon = b->worktree || r.w >= 56 || r.w < 40;
    if (icon) {
        float x = r.x + (r.w < 32 ? r.w / 2 : 9);
        if (b->worktree) ui_icon_worktree(ui, x, cy, ink);
        else ui_icon_branch(ui, x, cy, ink);
        if (r.w < 32) return;
    }
    float inset = icon ? 19 : 3;
    if (r.w - inset >= 28)
        ui_bench_text(ui, BENCH_BRANCH, b->name, (cui_rect){r.x + inset, r.y, r.w - inset - 16, r.h}, ink);
    ui_icon_chevron(ui, r.x + r.w - 9, cy, 5, 1.57079633f, ink);
}

static void project_heading(cui_ctx *ui, int64_t root, bool files) {
    const char *id = files ? "files-branch" : "threads-branch";
    const ui_project *cur = model_current_project();
    const char *branch = model_root_branch(root);
    static int64_t seen;
    if (cur && !cur->bot && seen!=cur->id) {
        seen=cur->id;
        int i=0;
        while (i<11 && M.recent_projects[i]!=seen) i++;
        memmove(M.recent_projects+1,M.recent_projects,(size_t)i*sizeof *M.recent_projects);
        M.recent_projects[0]=seen;
    }
    /* 项目入口只占图标、文字和箭头的宽度，没有分支时也给空白处留出拖动区域。 */
    float icon = cur ? BENCH_ICON + BENCH_ICON_GAP : 0;
    float pw = ceilf(HEADING_PAD + icon + 20 + ui_bench_width(ui, BENCH_NAME, cur ? cur->name : TR(sidebar_no_project)));
    cui_box(ui, .width = CUI_GROW(5), .min_width = fminf(pw, PROJECT_MIN), .max_width = pw) {
        project_button(ui, cur, files);
    }
    if (!cur || !branch || !*branch) return;
    float bw = ceilf(36 + ui_bench_width(ui, BENCH_BRANCH, branch));
    cui_box(ui, .width = CUI_GROW(4), .min_width = BRANCH_MIN, .max_width = bw) {
        const ui_thread *t = model_thread(M.selected);
        branch_label label = { .lit = ui_hovering(ui, id) || ui_bench_branch_open(ui, id),
                               .worktree = t && t->root == root && t->worktree };
        yc_snprintf(label.name, sizeof label.name, "%s", branch);
        cui_canvas_result b = ui_painted(ui, id, CUI_FILL, CUI_PX(TOOLBAR_H), paint_branch_label, &label, sizeof label);
        if (b.hovered) {
            cui_set_cursor(ui, CUI_CURSOR_HAND);
            if (!ui_bench_branch_open(ui, id)) kit_tooltip(ui, branch, UI_K_NONE);
        }
        ui_bench_branch_trigger(ui, root, id, b);
    }
}

static struct { int64_t project; char text[128]; bool focus; uint64_t escaped; } search;

bool ui_bench_search_key(cui_ctx *ui) {
    return search.escaped && search.escaped == cui_frame_count(ui);
}

void ui_thread_list_test_search(const char *q) {
    const ui_project *cur = model_current_project();
    search.project = q && q[0] && cur ? cur->id : 0;
    yc_snprintf(search.text, sizeof search.text, "%s", q ? q : "");
}

const char *ui_bench_query(void) {
    return search.project ? search.text : "";
}

void ui_bench_close_search(void) {
    search.project = 0;
    search.text[0] = 0;
    search.focus = false;
}

void ui_bench_thread_header(cui_ctx *ui, float turn) {
    const ui_project *cur = model_current_project();
    if (!cur || cur->id != search.project) ui_bench_close_search();
    cui_row(ui, .id = "threads-head", .width = CUI_FILL, .height = CUI_PX(UI_BENCH_HEADER), .pad_x = GUTTER, .gap = HEADER_GAP, .align = CUI_ALIGN_CENTER) {
        if (fold_button(ui, "bench-threads-toggle", TR(threads_title), turn, false)) {
            M.bench_threads_closed = !M.bench_threads_closed;
            ui_bench_close_search();
        }
        if (search.project) {
            bool focused;
            kit_search_field(ui, "bench-thread-search", search.text, sizeof search.text, TR(threads_search_project), search.focus, &focused);
            search.focus = false;
            if (focused && cui_key_pressed(ui, CUI_KEY_ESCAPE) && !ui_dock_visible()) {
                search.escaped = cui_frame_count(ui);
                ui_bench_close_search();
            }
        } else cui_row(ui, .width = CUI_FILL, .height = CUI_PX(TOOLBAR_H)) { project_heading(ui, model_current_root(), false); }
        if (cur) cui_row(ui, .height = CUI_PX(TOOLBAR_H), .pad_x = 2, .align = CUI_ALIGN_CENTER, .gap = BENCH_TOOL_GAP) {
            if (ui_sidebar_tool(ui, "search-threads", ICON_SEARCH, TR(threads_search), search.project != 0)) {
                if (search.project) ui_bench_close_search();
                else { M.bench_threads_closed = false; search.project = cur->id; search.focus = true; }
            }
            if (ui_sidebar_tool(ui, "new-thread", ICON_NEW_THREAD, ui_tip(TR(cmd_new_thread), UI_K_NEW_THREAD), false)) {
                ui_bench_close_search();
                M.bench_threads_closed = false;
                ui_new_thread(cur->id, false);
            }
        }
    }
}

/* 新建、刷新等始终与视图入口成组。搜索和 Git 的附加工具单独保留。 */
static void file_tools(cui_ctx *ui, int64_t root) {
    cui_row(ui, .id = "bench-file-tools", .height = CUI_PX(TOOLBAR_H), .align = CUI_ALIGN_CENTER,
            .pad_right = 2, .gap = BENCH_TOOL_GAP) {
        ui_view_switch(ui);
        if (root) {
            cui_gap(ui, 1);
            cui_box(ui, .width = CUI_PX(1), .height = CUI_PX(14), .bg = ui_c(ui_pal()->separator)) {}
            cui_gap(ui, 1);
            ui_tree_tools(ui, root);
        }
    }
}

typedef struct { bool files, view; } tool_rows;

/* 主工具组换行时，优先把搜索或 Git 的工具放回首行。文字较宽时让专属工具独占一行。 */
static tool_rows wrapped_tools(cui_ctx *ui) {
    const ui_split_info *side = ui_split_now();
    float width = side ? side->len : UI_PANEL_WIDTH;
    float tools = cui_get_rect(ui, cui_make_id(ui, "bench-file-tools")).w;
    if (tools <= 0) tools = BENCH_TOOLS_W(8) + 3 * BENCH_TOOL_GAP + 5;
    float room = width - 2 * (GUTTER + HEADER_GAP) - prefix_width(ui);
    bool files = room < 172 + tools;
    float extra = BENCH_TOOLS_W(4) + 4;
    bool view = M.sidebar_view != VIEW_FILES && (!files || room < PROJECT_MIN + BRANCH_MIN + extra);
    return (tool_rows){ files, view };
}

float ui_bench_file_header_height(cui_ctx *ui) {
    tool_rows wrap = wrapped_tools(ui);
    return UI_BENCH_HEADER + (M.bench_files_closed ? 0 : (wrap.files + wrap.view) * WRAP_H);
}

static void view_tools(cui_ctx *ui, int64_t root) {
    if (!root || M.sidebar_view == VIEW_FILES) return;
    cui_row(ui, .height = CUI_PX(TOOLBAR_H), .align = CUI_ALIGN_CENTER, .gap = BENCH_TOOL_GAP, .pad_x = 2) {
        if (M.sidebar_view == VIEW_SEARCH) ui_search_tools(ui, root);
        else ui_git_tools(ui, root);
    }
}

void ui_bench_file_header(cui_ctx *ui, float turn) {
    int64_t root = model_current_root();
    tool_rows wrap = wrapped_tools(ui);
    cui_row(ui, .id = "files-head", .width = CUI_FILL, .height = CUI_PX(UI_BENCH_HEADER), .pad_x = GUTTER, .gap = HEADER_GAP, .align = CUI_ALIGN_CENTER) {
        if (fold_button(ui, "bench-files-toggle", TR(view_files), turn, false)) M.bench_files_closed = !M.bench_files_closed;
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(TOOLBAR_H)) { project_heading(ui, root, true); }
        if (!wrap.files) file_tools(ui, root);
        else if (!wrap.view && !M.bench_files_closed) view_tools(ui, root);
    }
    if (M.bench_files_closed) return;
    if (wrap.files) cui_row(ui, .width = CUI_FILL, .height = CUI_PX(WRAP_H), .pad_x = GUTTER, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_END) {
        file_tools(ui, root);
    }
    if (wrap.view) cui_row(ui, .width = CUI_FILL, .height = CUI_PX(WRAP_H), .pad_x = GUTTER, .align = CUI_ALIGN_CENTER) {
        kit_text(ui, M.sidebar_view == VIEW_SEARCH ? TR(view_search) : TR(view_git), .small = true, .tone = KIT_TONE_MUTED, .fill = true);
        view_tools(ui, root);
    }
}

void ui_bench_outline_header(cui_ctx *ui, float turn) {
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(UI_BENCH_OUTLINE), .pad_x = GUTTER, .align = CUI_ALIGN_CENTER) {
        if (fold_button(ui, "outline-head", TR(files_outline), turn, true)) M.bench_outline_open = !M.bench_outline_open;
        if (M.bench_outline_open) ui_outline_tools(ui);
        if (ui_sidebar_tool(ui,"outline-position",ICON_MORE,TR(common_more),false)) cui_popover_toggle(ui,"outline-place");
        kit_menu(ui,"outline-place",.width=185) {
            const char *names[]={SIDE_LABEL("文件树下方","Below files"),SIDE_LABEL("编辑区下方","Below editor"),SIDE_LABEL("编辑区右侧","Right of editor")};
            for (int i=0;i<3;i++) if (kit_menu_item(ui,names[i],.checked=M.outline_place==i)) {
                M.outline_place=i; M.bench_outline_open=true;
            }
        }
    }
}
