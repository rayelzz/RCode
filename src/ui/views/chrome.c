/* The window's frame, laid out like Winc's (https://github.com/DEEIX-AI/Winc,
 * crates/winc-app/src/layout.rs, view/workspace/panel.rs, Apache-2.0): two
 * rounded cards on the window color, the sidebar and the main area, whose
 * first rows are the top bar (window buttons, sidebar toggle, view switch,
 * tabs), and the status bar under them.
 *
 *   sidebar card  x 6 .. sidebar_w - 3, y 6 .. h - 26
 *   main card     x sidebar_w + 3 .. w - 6
 *   toggle        28 x 28, 10 right of the window buttons (macOS), y 12
 */
#include "ui/ui_internal.h"
#include "ui/look/bench_style.h"
#include "ui/layout/split.h"
#include "ui/res.h"
#include <yyjson.h>
#include <cui/cui_app.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NSEG 3

static struct {
    bool drag_down;         /* the bar was pressed last frame */
    double last_press;      /* for double clicks on the bar */
} C;

static void view_icon(cui_ctx *ui, int view, float cx, float cy, cui_color c) {
    float scale = BENCH_TOOL_ICON / 15.0f;
    switch (view) {
    case VIEW_FILES: ui_icon_files(ui, cx, cy, scale, c); break;
    case VIEW_SEARCH: ui_icon_search(ui, cx, cy, scale, c); break;
    default: ui_icon_git(ui, cx, cy, scale, c); break;
    }
}
static const int view_names[NSEG] = { TR_view_files, TR_view_search, TR_view_git };
static const int view_keys[NSEG] = { UI_K_VIEW_FILES, UI_K_VIEW_SEARCH, UI_K_VIEW_GIT };

void ui_set_view(cui_ctx *ui, int view) {
    if (view < 0 || view >= NSEG) return;
    (void)ui;
    M.bench_files_closed = false;
    M.sidebar_shown = true;
    M.sidebar_view = view;
}

/* ---- the empty parts of the top bar move the window ---- */

/* the window moves only from these (CUI's view tells AppKit it never moves it, so a press on a button
 * that slips does not drag); every bar in the title bar's band marks its empty parts with them */
void ui_drag_area(cui_ctx *ui, const char *id, cui_size w) {
    cui_canvas_result r = cui_canvas(ui, id, w, CUI_FILL, NULL, NULL, 0);
    if (r.pressed && !C.drag_down) {
        double now = cui_time(ui);
        if (now - C.last_press < 0.35) { cui_app_titlebar_double_click(NULL); C.last_press = 0; C.drag_down = true; return; }
        C.last_press = now;
        cui_app_drag_window(NULL);
        C.drag_down = false;   /* native drag consumes the press until mouse-up */
        return;
    }
    C.drag_down = r.pressed;
}

#ifndef __APPLE__
static bool win_titlebar(void) { return true; }

/* Windows & Linux integrated title bar (34 pt, above the cards): app mark, sidebar toggle, back/forward on the left;
 * draggable empty strip in the middle; minimize, maximize/restore, close (46 x 34) flush right. */
#define WIN_CAP_W 46.0f

typedef struct { int kind; bool hovered, maxed; } win_cap_paint;   /* kind: 0 min, 1 max/restore, 2 close */

static void paint_win_logo(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    ui_icon_logo(ui, floorf(r.x + (r.w - 18.0f) / 2.0f), floorf(r.y + (r.h - 18.0f) / 2.0f), 18.0f);
}

static void paint_win_cap(cui_ctx *ui, cui_rect r, void *user) {
    const win_cap_paint *b = user;
    const yc_palette *p = ui_pal();
    if (b->hovered) {
        cui_color bg = b->kind == 2 ? (cui_color){ 196, 43, 28, 255 } : ui_c(p->hover);
        cui_draw_rect(ui, r, CUI_CORNERS(0), bg);
    }
    cui_color fg = b->kind == 2 && b->hovered ? (cui_color){ 255, 255, 255, 255 }
                 : ui_c(b->hovered ? p->text : p->text_muted);
    float cx = floorf(r.x + r.w / 2.0f) + 0.5f;
    float cy = floorf(r.y + r.h / 2.0f) + 0.5f;
    if (b->kind == 0) {   /* minimize: crisp 10px horizontal line */
        cui_draw_line(ui, (cui_vec2){ cx - 5.0f, cy }, (cui_vec2){ cx + 5.0f, cy }, 1.0f, fg);
    } else if (b->kind == 1 && !b->maxed) {   /* maximize: crisp 10x10 outline square */
        cui_draw_rect_border(ui, (cui_rect){ floorf(r.x + r.w / 2.0f) - 5.0f, floorf(r.y + r.h / 2.0f) - 5.0f, 10.0f, 10.0f },
                             CUI_CORNERS(1.0f), (cui_color){ 0, 0, 0, 0 }, fg, 1.0f);
    } else if (b->kind == 1) {   /* restore: overlapping double square */
        float x0 = floorf(r.x + r.w / 2.0f) - 5.0f, y0 = floorf(r.y + r.h / 2.0f) - 3.0f;
        cui_draw_rect_border(ui, (cui_rect){ x0, y0, 8.0f, 8.0f }, CUI_CORNERS(1.0f), (cui_color){ 0, 0, 0, 0 }, fg, 1.0f);
        /* back square's top and right edges, offset (+2, -2) */
        cui_draw_line(ui, (cui_vec2){ x0 + 2.5f, y0 }, (cui_vec2){ x0 + 2.5f, y0 - 1.5f }, 1.0f, fg);
        cui_draw_line(ui, (cui_vec2){ x0 + 2.0f, y0 - 1.5f }, (cui_vec2){ x0 + 9.5f, y0 - 1.5f }, 1.0f, fg);
        cui_draw_line(ui, (cui_vec2){ x0 + 9.5f, y0 - 1.5f }, (cui_vec2){ x0 + 9.5f, y0 + 5.5f }, 1.0f, fg);
        cui_draw_line(ui, (cui_vec2){ x0 + 8.0f, y0 + 5.5f }, (cui_vec2){ x0 + 9.5f, y0 + 5.5f }, 1.0f, fg);
    } else {   /* close: crisp 9x9 diagonal cross */
        cui_draw_line(ui, (cui_vec2){ cx - 4.5f, cy - 4.5f }, (cui_vec2){ cx + 4.5f, cy + 4.5f }, 1.15f, fg);
        cui_draw_line(ui, (cui_vec2){ cx + 4.5f, cy - 4.5f }, (cui_vec2){ cx - 4.5f, cy + 4.5f }, 1.15f, fg);
    }
}

static void nav_buttons(cui_ctx *ui, const char *where);

static void win_caption_bar(cui_ctx *ui) {
    bool maxed = cui_app_window_state(NULL) == CUI_WINDOW_MAXIMIZED;
    cui_row(ui, .id = "win-titlebar", .width = CUI_FILL, .height = CUI_PX(UI_WIN_TITLEBAR), .align = CUI_ALIGN_CENTER) {
        cui_row(ui, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_left = 10, .gap = 4) {
            cui_canvas(ui, "win-logo", CUI_PX(22), CUI_FILL, paint_win_logo, NULL, 0);
            cui_box(ui, .width = CUI_PX(2)) {}
            const char *sid = M.sidebar_shown ? "sidebar-hide" : "sidebar-show";
            if (ui_icon_button(ui, sid, M.sidebar_shown ? ICON_SIDEBAR : ICON_SIDEBAR_CLOSED, UI_BUTTON, TR(cmd_sidebar)))
                M.sidebar_shown = !M.sidebar_shown;
            nav_buttons(ui, "win");
        }
        ui_drag_area(ui, "win-drag", CUI_FILL);
        cui_row(ui, .height = CUI_FILL, .align = CUI_ALIGN_STRETCH) {
            static const char *const ids[3] = { "win-min", "win-max", "win-close" };
            const char *tips[3] = { TR(win_minimize), maxed ? TR(win_restore) : TR(win_maximize), TR(win_close) };
            for (int i = 0; i < 3; i++) {
                win_cap_paint cp = { i, ui_hovering(ui, ids[i]), maxed };
                cui_canvas_result r = ui_painted(ui, ids[i], CUI_PX(WIN_CAP_W), CUI_FILL, paint_win_cap, &cp, sizeof cp);
                if (r.hovered) kit_tooltip(ui, tips[i], UI_K_NONE);
                if (r.clicked) {
                    if (i == 0) cui_app_minimize(NULL);
                    else if (i == 1) { if (maxed) cui_app_restore(NULL); else cui_app_maximize(NULL); }
                    else cui_app_quit(NULL);
                }
            }
        }
    }
}
#else
static bool win_titlebar(void) { return false; }
static void win_caption_bar(cui_ctx *ui) { (void)ui; }
#endif

/* ---- small parts painted by hand ---- */

typedef struct {
    int icon;
    bool hovered, on, off;        /* off: nothing to do now, dimmed */
    bool plain;
} button_paint;

/* 工作台标题栏只用图标颜色区分状态，保留原按钮的点击范围。 */
static cui_color tool_ink(const yc_palette *p, bool on, bool hover) {
    if (on) return ui_c(hover ? yc_mix(p->text, p->accent, 0.28f) : p->accent);
    return ui_c(hover ? p->text : p->text_muted);
}

/* 与选项文字共用行中心。闪电约高 12 点，按钮的点击范围不变。 */
static void paint_speed(cui_ctx *ui, float x, float y, bool fast, cui_color ink) {
    /* 两个内角分别退到中心两侧，留出贯通的透明区域。 */
    x = roundf(x);
    y = roundf(y);
    const cui_vec2 v[] = {
        { x + 1.5f, y - 5.5f }, { x - 4.5f, y + 1.5f }, { x - 1.25f, y + 1.5f },
        { x - 1.5f, y + 5.5f }, { x + 4.5f, y - 1.5f }, { x + 1.25f, y - 1.5f }
    };
    yc_stroke lines[7];
    int n = 0;
    if (fast) {
        /* CUI 只填充凸多边形。沿内角分成两块，再封住共边的抗锯齿缝隙。 */
        cui_vec2 top[] = { v[0], v[1], v[2], v[5] };
        cui_draw_polygon(ui, top, 4, ink);
        cui_draw_polygon(ui, v + 2, 4, ink);
        lines[n++] = (yc_stroke){ YC_STROKE_LINE, { v[2].x, v[2].y, v[5].x, v[5].y } };
    }
    for (int i = 0; i < 6; i++) {
        cui_vec2 a = v[i], b = v[(i + 1) % 6];
        lines[n++] = (yc_stroke){ YC_STROKE_LINE, { a.x, a.y, b.x, b.y } };
    }
    ui_stroke(ui, lines, n, 1.1f, ink);
}

static void paint_button(cui_ctx *ui, cui_rect r, void *user) {
    const button_paint *b = user;
    const yc_palette *p = ui_pal();
    if (b->plain && b->on && (b->icon == ICON_CHANGE_LIST || b->icon == ICON_CHANGE_TREE)) {
        cui_draw_rect(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    } else if (!b->plain) {
        if (b->on && b->icon != ICON_FAST) cui_draw_rect(ui, r, CUI_CORNERS(r.h/2), ui_c(p->selected));
        if (b->hovered) cui_draw_rect(ui, r, CUI_CORNERS(r.h/2), ui_c(p->hover));
    }
    cui_color c = b->plain ? tool_ink(p, b->on, b->hovered) :
                  ui_c(b->off ? p->text_dim : b->on ? p->accent : b->hovered ? p->text : p->text_muted);
    float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (b->plain) r = (cui_rect){cx - BENCH_TOOL_ICON / 2, cy - BENCH_TOOL_ICON / 2, BENCH_TOOL_ICON, BENCH_TOOL_ICON};
    switch (b->icon) {
    case ICON_SIDEBAR: case ICON_SIDEBAR_CLOSED: ui_icon_sidebar(ui, cx, cy, b->icon == ICON_SIDEBAR, c); break;
    case ICON_PLUS: ui_icon_plus(ui, cx, cy, 10, c); break;
    case ICON_REFRESH: ui_icon_refresh(ui, cx, cy, 0, c); break;
    case ICON_CHANGE_LIST: case ICON_CHANGE_TREE:
        ui_icon_change_view(ui, cx, cy, b->icon == ICON_CHANGE_TREE, tool_ink(p, b->on, b->hovered)); break;
    case ICON_ADD_FILE: ui_icon_add_file(ui, cx, cy, c); break;
    case ICON_ADD_FOLDER: ui_icon_add_folder(ui, cx, cy, c); break;
    case ICON_COLLAPSE_ALL: ui_icon_collapse_all(ui, cx, cy, c); break;
    case ICON_CLEAR_RESULTS: ui_icon_clear_results(ui, cx, cy, c); break;
    case ICON_EXPAND_ALL: ui_icon_expand_all(ui, cx, cy, c); break;
    case ICON_LOCATE: ui_icon_locate(ui, cx, cy, c); break;
    case ICON_MORE: ui_icon_more(ui, cx, cy, c); break;
    case ICON_GEAR: ui_icon_gear(ui, cx, cy, c); break;
    case ICON_FAST: paint_speed(ui, cx, cy, b->on, c); break;
    case ICON_CLOSE: ui_icon_close(ui, cx, cy, 8, c); break;
    case ICON_NEW_THREAD:
        cui_draw_icon(ui, CUI_ICON_SQUARE_PEN, r, BENCH_TOOL_ICON, c);
        break;
    case ICON_WORKTREE: ui_icon_git(ui, cx, cy, 0.86f, c); break;
    case ICON_CODE: ui_icon_code(ui, cx, cy, c); break;
    case ICON_SPLIT: ui_icon_split(ui, cx, cy, c); break;
    case ICON_EYE: ui_icon_eye(ui, cx, cy, c); break;
    case ICON_FILTER: ui_icon_filter(ui, cx, cy, c); break;
    case ICON_TERMINAL: ui_icon_terminal(ui, cx, cy, c); break;
    case ICON_FILES: ui_icon_files(ui, cx, cy, 0.86f, c); break;
    case ICON_GIT: ui_icon_git(ui, cx, cy, 0.86f, c); break;
    case ICON_BACK: ui_icon_chevron(ui, cx, cy, 8, 3.14159265f, c); break;
    case ICON_FORWARD: ui_icon_chevron(ui, cx, cy, 8, 0, c); break;
    case ICON_SEARCH: ui_icon_search(ui, cx, cy, b->plain ? BENCH_TOOL_ICON / 15.0f : 0.86f, c); break;
    case ICON_MAXIMIZE: case ICON_RESTORE: ui_icon_maximize(ui, cx, cy, b->icon == ICON_RESTORE, c); break;
    case ICON_PANEL: case ICON_PANEL_OPEN: {   /* a window with a panel at its right, filled while open */
        yc_stroke s[5] = { { YC_STROKE_LINE, { cx - 7, cy - 6, cx + 7, cy - 6, 0 } }, { YC_STROKE_LINE, { cx + 7, cy - 6, cx + 7, cy + 6, 0 } },
                           { YC_STROKE_LINE, { cx + 7, cy + 6, cx - 7, cy + 6, 0 } }, { YC_STROKE_LINE, { cx - 7, cy + 6, cx - 7, cy - 6, 0 } },
                           { YC_STROKE_LINE, { cx + 2, cy - 6, cx + 2, cy + 6, 0 } } };
        ui_stroke(ui, s, 5, YC_STROKE_W, c);
        if (b->icon == ICON_PANEL_OPEN) cui_draw_rect(ui, (cui_rect){ cx + 2, cy - 6, 5, 12 }, CUI_CORNERS(0), c);
        break;
    }
    }
}

/* A hand-painted part's hover, known before it is submitted (its paint data is copied then):
 * the part under the pointer, hit tested by CUI against last frame's layout, so a row clipped
 * by its scroll area or under a header, menu or popup is not hovered. */
bool ui_hovering(cui_ctx *ui, const char *id) {
    cui_id hot = cui_hovered_id(ui);
    return hot && hot == cui_make_id(ui, id);
}

cui_canvas_result ui_painted(cui_ctx *ui, const char *id, cui_size w, cui_size h, cui_paint_fn paint, const void *data, size_t size) {
    return cui_canvas(ui, id, w, h, paint, data, size);
}

/* ---- a cut row, shown whole while hovered ----
 * As Winc's tree, change list and search results do (view/workspace/sidebar.rs
 * draw_overflow_band, panel/overflow.rs, Apache-2.0): a hand-painted row whose text does not fit
 * shows its whole width while the pointer is on it, its hover band reaching past the sidebar
 * over the editor, on the sidebar's color so it reads as the same row. The same paint function
 * draws it, given the wider rectangle; it is a cui_paint_overlay, so clicks still reach the row.
 * It grows in 150 ms, and when the pointer leaves it goes back the same way. One row at a time. */
#define REVEAL_GROW 0.15f
typedef struct {
    cui_paint_fn paint;
    void *data;
    cui_rect row, band;    /* the row as painted, widened; the band under it */
} reveal_paint;

static struct {
    cui_id id;
    cui_paint_fn paint;
    void *data;
    size_t size, cap;
    cui_rect row;
    float inset, to, from, w;
    ui_clock clock;
    bool touched, leaving;
    int shown;             /* frames shown (self test) */
} RV;

static void paint_reveal(cui_ctx *ui, cui_rect full, void *user) {
    (void)full;
    const reveal_paint *rp = user;
    cui_draw_rect(ui, rp->band, CUI_CORNERS(UI_RADIUS_ROW), ui_c(ui_pal()->sidebar_bg));
    cui_push_clip(ui, rp->band);
    rp->paint(ui, rp->row, rp->data);
    cui_pop_clip(ui);
}

int ui_reveal_test(float *grown) { *grown = RV.id ? RV.w - RV.row.w : 0; return RV.shown; }   /* self test */

void ui_reveal(cui_ctx *ui, const char *id, cui_rect row, float inset, float need_w, bool hovered, cui_paint_fn paint, const void *data, size_t size) {
    if (!hovered || row.w <= 0) return;
    float room = cui_viewport_size(ui).x - 8 - row.x;
    float to = need_w < room ? need_w : room;
    if (to <= row.w + 0.5f) return;   /* it fits: nothing to show */
    cui_id key = cui_make_id(ui, id);
    if (RV.id != key || RV.leaving) {   /* hovered anew: grows from where it is */
        RV.from = RV.id == key ? RV.w : row.w;
        RV.clock = ui_clock_start(ui, REVEAL_GROW);
        RV.id = key;
        RV.leaving = false;
    }
    if (size > RV.cap) {
        void *grown = realloc(RV.data, size);
        if (!grown) return;
        RV.data = grown;
        RV.cap = size;
    }
    memcpy(RV.data, data, size);
    RV.size = size;
    RV.paint = paint;
    RV.row = row;
    RV.inset = inset;
    RV.to = to;
    RV.touched = true;
}

/* once a frame, after every row: the row shown whole, growing or going back */
void ui_reveal_frame(cui_ctx *ui) {
    if (!RV.id) return;
    if (!RV.touched && !RV.leaving) { RV.leaving = true; RV.from = RV.w; RV.clock = ui_clock_start(ui, REVEAL_GROW); }
    RV.touched = false;
    float target = RV.leaving ? RV.row.w : RV.to;
    RV.w = ui_clock_between(ui, RV.clock, RV.from, target);
    if (RV.leaving && RV.w <= RV.row.w + 0.5f) { RV.id = 0; return; }
    reveal_paint rp;
    rp.paint = RV.paint;
    rp.data = cui_frame_alloc(ui, RV.size);
    if (!rp.data) return;
    memcpy(rp.data, RV.data, RV.size);
    rp.row = (cui_rect){ RV.row.x, RV.row.y, RV.w, RV.row.h };
    rp.band = (cui_rect){ RV.row.x + RV.inset, RV.row.y + 1, RV.w - 2 * RV.inset, RV.row.h - 2 };
    cui_paint_overlay(ui, paint_reveal, &rp, sizeof rp);
    RV.shown++;
}

/* A click that is the second on the same thing within 0.35 s: a double click. Call it on each click
 * with what was clicked (a path, an id); it remembers the last one. */
bool ui_double_click(cui_ctx *ui, const char *what) {
    static char last[512];
    static double at;
    double now = cui_time(ui);
    bool twice = what && !strcmp(last, what) && now - at < 0.35;
    yc_snprintf(last, sizeof last, "%s", twice || !what ? "" : what);   /* a third click starts over */
    at = now;
    return twice;
}

static bool icon_control(cui_ctx *ui, const char *id, int icon, float size, const char *tip, bool on, bool plain) {
    button_paint b = { .icon = icon, .hovered = ui_hovering(ui, id), .on = on, .plain = plain };
    cui_canvas_result r = ui_painted(ui, id, CUI_PX(plain ? BENCH_BUTTON_W : size), CUI_PX(plain ? BENCH_BUTTON_H : size),
                                     paint_button, &b, sizeof b);
    if (plain && r.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    if (tip && r.hovered) kit_tooltip(ui, tip, UI_K_NONE);
    return r.clicked;
}

bool ui_icon_toggle(cui_ctx *ui, const char *id, int icon, float size, const char *tip, bool on) {
    return icon_control(ui, id, icon, size, tip, on, false);
}

bool ui_icon_button(cui_ctx *ui, const char *id, int icon, float size, const char *tip) {
    return icon_control(ui, id, icon, size, tip, false, false);
}

bool ui_sidebar_tool(cui_ctx *ui, const char *id, int icon, const char *tip, bool on) {
    return icon_control(ui, id, icon, UI_BUTTON_SMALL, tip, on, true);
}

typedef struct {
    int hovered, view;
    bool attention[NSEG];
} switch_paint;

/* 绘制、鼠标命中和提示框都使用同一段尺寸。 */
static cui_rect view_segment(cui_rect bar, int i) {
    return (cui_rect){bar.x + i * (BENCH_BUTTON_W + BENCH_TOOL_GAP), bar.y, BENCH_BUTTON_W, BENCH_BUTTON_H};
}

static void paint_switch(cui_ctx *ui, cui_rect r, void *user) {
    const switch_paint *s = user;
    const yc_palette *p = ui_pal();
    for (int i = 0; i < NSEG; i++) {
        cui_rect seg = view_segment(r, i);
        bool hov = s->hovered == i;
        view_icon(ui, i, seg.x + seg.w / 2, seg.y + seg.h / 2, tool_ink(p, i == s->view, hov));
        if (s->attention[i]) {
            /* a small dot over the icon's top right, ringed in the segment's color (Winc's change dot) */
            float cx = seg.x + seg.w / 2 + 8.5f, cy = seg.y + seg.h / 2 - 6.5f, rr = 2.5f;
            cui_color ring = ui_c(p->sidebar_bg);
            cui_draw_circle(ui, (cui_vec2){ cx, cy }, rr + 1.5f, ring);
            cui_draw_circle(ui, (cui_vec2){ cx, cy }, rr, ui_c(p->accent));
        }
    }
}

static bool git_dot;   /* drawn last frame (self test) */
bool ui_chrome_test_git_dot(void) { return git_dot; }

/* 工作台文件区工具栏 */
void ui_view_switch(cui_ctx *ui) {
    static cui_rect last;   /* where the track was last frame, for the hovered segment */
    switch_paint s;
    memset(&s, 0, sizeof s);
    s.view = M.sidebar_view;
    cui_vec2 m = cui_mouse_pos(ui);
    s.hovered = -1;
    if (ui_hovering(ui, "view-switch"))
        for (int i = 0; i < NSEG; i++) {
            cui_rect seg = view_segment(last, i);
            if (m.x >= seg.x && m.x < seg.x + seg.w) s.hovered = i;
        }
    /* the folder's git state (the tree's letters, RK_GITSTATUS), kept subscribed while the switch shows:
     * the dot is there before the Git view is ever opened (the change list is the view's own) */
    s.attention[VIEW_GIT] = model_git_status(model_current_root(), YC_PRIO_BACKGROUND)->n > 0;
    git_dot = s.attention[VIEW_GIT];
    cui_canvas_result r = cui_canvas(ui, "view-switch", CUI_PX(BENCH_TOOLS_W(NSEG)),
                                     CUI_PX(BENCH_BUTTON_H), paint_switch, &s, sizeof s);
    if (!r.hovered) s.hovered = -1;
    if (s.hovered >= 0) cui_set_cursor(ui, CUI_CURSOR_HAND);
    if (r.hovered && s.hovered >= 0) {
        cui_rect tip = view_segment(last, s.hovered);
        tip.y = last.y;
        tip.h = last.h;
        kit_tooltip_rect(ui, ui_tip(yc_tr(view_names[s.hovered]), view_keys[s.hovered]), UI_K_NONE, tip);
    }
    if (r.clicked && s.hovered >= 0) ui_set_view(ui, s.hovered);
    last = r.rect;
}

/* back and forward (session.c), beside the sidebar's toggle; dimmed when there is nowhere to go */
/* back and forward; `where` keeps the sidebar's pair apart from the main card's while the sidebar
 * closes (both are on screen then, and one id would take one click twice) */
static void nav_buttons(cui_ctx *ui, const char *where) {
    cui_push_id(ui, where);
    static const struct { const char *id; int icon, name, keys; } b[2] = {
        { "nav-back", ICON_BACK, TR_cmd_back, UI_K_BACK }, { "nav-forward", ICON_FORWARD, TR_cmd_forward, UI_K_FORWARD } };
    kit_toolbar_begin(ui, "history-tools", 0);
    for (int i = 0; i < 2; i++) {
        bool can = i == 0 ? ui_nav_can_back() : ui_nav_can_forward();
        button_paint bp = { b[i].icon, can && ui_hovering(ui, b[i].id), false, !can };
        cui_canvas_result r = ui_painted(ui, b[i].id, CUI_PX(UI_BUTTON), CUI_PX(UI_BUTTON), paint_button, &bp, sizeof bp);
        if (r.hovered) kit_tooltip(ui, yc_tr(b[i].name), b[i].keys);
        if (r.clicked && can) { if (i == 0) ui_nav_back(); else ui_nav_forward(); }
    }
    cui_box_end(ui);
    cui_pop_id(ui);
}

/* ---- the sidebar's top bar ---- */

static float buttons_end(void) {
    float e = cui_app_titlebar_buttons_end(NULL);
    return e > 0 ? e : 0;
}

/* x of the toggle, from the window's left edge: Winc's first_button_x for a 16 wide icon */
static float toggle_x(void) {
    float end = buttons_end();
    return end > 0 ? end + 16 - (UI_BUTTON - 16) / 2 : UI_MARGIN + 8;
}

static void sidebar_top_bar(cui_ctx *ui) {
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(UI_TOP_BAR), .glass = true, .align = CUI_ALIGN_CENTER, .pad_right = 8) {
        ui_drag_area(ui, "drag-l", CUI_PX(toggle_x() - UI_MARGIN));
        /* not the id of the main card's "show" button: built in the same frame once this one is
         * clicked, at the same place, it would take the same click and open the sidebar again */
        if (ui_icon_button(ui, "sidebar-hide", ICON_SIDEBAR, UI_BUTTON, TR(cmd_sidebar))) M.sidebar_shown = false;
        /* a narrow sidebar has no room for them beside the view switch: the keys and the palette still go back */
        float sw = M.sidebar_width > 0 ? M.sidebar_width : UI_PANEL_WIDTH;
        ui_remote_button(ui);
        if (sw >= toggle_x() - UI_MARGIN + 3 * UI_BUTTON + 110) nav_buttons(ui, "side");
        ui_drag_area(ui, "drag-m", CUI_FILL);
    }
}

/* a file that previews (Markdown): source, split, preview (Winc's place_preview_button), at the right
 * of the workspace panel bar */
void ui_preview_modes(cui_ctx *ui) {
    ui_tab *at = ui_tab_active();
    bool modes = at && at->kind == TAB_FILE && ui_file_previews(at->path);
    static bool modes_were;
    static ui_clock modes_in;
    if (modes && !modes_were) modes_in = ui_clock_start(ui, 0.15f);   /* another kind of tab: its buttons fade and grow in */
    modes_were = modes;
    if (!modes) return;
    static const int icons[3] = { ICON_CODE, ICON_SPLIT, ICON_EYE };
    const char *tips[3] = { TR(md_source), TR(md_split), TR(md_preview) };
    float k = modes_in.duration > 0 ? ui_clock_progress(ui, modes_in) : 1;
    cui_row(ui, .gap = UI_TAB_GAP, .align = CUI_ALIGN_CENTER, .opacity = k < 0.02f ? 0.02f : k, .scale = 0.92f + 0.08f * k) {
        for (int m = 0; m < 3; m++) {
            char id[16];
            yc_snprintf(id, sizeof id, "mode-%d", m);
            if (ui_icon_toggle(ui, id, icons[m], UI_BUTTON, tips[m], at->mode == m)) at->mode = m;
        }
    }
}

/* ---- the status bar ---- */

/* Winc's status bar (crates/winc-app/src/view/status.rs, Apache-2.0): from the
 * right, the settings gear, the lock of a document, then its items (line:column,
 * line ending, encoding, indent, language) 15 apart, each as wide as its text with
 * every digit at the widest digit's width, so they hold still as the caret moves;
 * on the left the path, its parts 22 apart with a chevron between, the last one
 * in the text color. Small interface text, muted; hovered parts get a pill. */
#define STATUS_GAP 15.0f
#define CRUMB_GAP 22.0f
#define CRUMB_PAD 5.0f
#define STATUS_SLOT 16.0f
/* "5h 34% · W 77% · M 12%": the agent's usage limits (msg.h), "" when it said none. Short letters, one per
 * kind of window, the highest of that kind (Antigravity and omp report a 5h and a week per model group or
 * per account): the bar stays narrow however many windows the plan has; every window, by name, is in the
 * item's tooltip (limits_detail), and a click opens Usage. */
static char limits_said[96];   /* self test */
const char *ui_status_test_limits(void) { return limits_said; }
static bool limits_high;      /* the last made text has one at LIMIT_WARN or more (F11) */
bool ui_status_test_limits_high(void) { return limits_high; }
#define LIMITS_DETAIL 1024    /* the tooltip: each window a line; at the cap the rest are cut (yc_snprintf) */
static char limits_detail[LIMITS_DETAIL];
const char *ui_status_test_limits_detail(void) { return limits_detail; }

#define LIMIT_WARN 80   /* F11: a usage limit at this many percent or more: the item in the warning's color */

/* the kind of a window by its name's first word ("week Gemini Models" is a week): 0 5h, 1 day, 2 week, 3 month; -1 none */
static int limit_kind(const char *name) {
    static const char *const K[][2] = { { "5h", "5h" }, { "day", "1d" }, { "week", "7d" }, { "month", "30d" } };
    size_t n = strcspn(name, " ");
    for (int k = 0; k < 4; k++)
        for (int j = 0; j < 2; j++)
            if (strlen(K[k][j]) == n && !memcmp(name, K[k][j], n)) return k;
    return -1;
}

/* batch 13: from RK_QUOTA (a profile's plan, its sessions' report or its API's answer; a balance when it has no window) */
static void limits_text(const char *agent, char *out, size_t cap) {
    char key[96];
    yc_snprintf(key, sizeof key, "%s", agent);
    const ui_res *r = ui_res_use((yc_rkey){ RK_QUOTA, 0, 0, key }, YC_PRIO_BACKGROUND);
    /* U14: made again only when the limits, the agent or the language changed; not parsed each frame */
    static char made_key[96], made[96];
    static uint64_t made_ver;
    static int made_locale = -1;
    static bool made_ready;
    bool ready = r && r->state == RS_READY && r->blob;
    if (ready == made_ready && (!ready || r->ver == made_ver) && made_locale == yc_tr_locale() && !strcmp(made_key, key)) {
        yc_snprintf(out, cap, "%s", made);
        return;
    }
    made_ready = ready;
    made_ver = ready ? r->ver : 0;
    made_locale = yc_tr_locale();
    yc_snprintf(made_key, sizeof made_key, "%s", key);
    out[0] = 0;
    limits_detail[0] = 0;
    limits_high = false;
    yyjson_doc *d = r && r->state == RS_READY && r->blob ? yyjson_read(r->blob, r->n, 0) : NULL;
    int most[4] = { -1, -1, -1, -1 }, other = -1;   /* the highest of each kind; of the rest, for a plan with none of the four */
    size_t i, n, at = 0, dat = 0;
    yyjson_val *w;
    yyjson_arr_foreach(yyjson_obj_get(yyjson_doc_get_root(d), "windows"), i, n, w) {
        const char *name = yyjson_get_str(yyjson_obj_get(w, "name"));
        double pct = yyjson_get_num(yyjson_obj_get(w, "used_pct"));
        if (!name || pct < 0) continue;
        int used = (int)(pct + 0.5), k = limit_kind(name);
        if (k >= 0) { if (used > most[k]) most[k] = used; }
        else if (used > other) other = used;
        if (dat + 1 < sizeof limits_detail) {
            char nm[96];
            ui_quota_window_name(name, nm, sizeof nm);
            dat += (size_t)yc_snprintf(limits_detail + dat, sizeof limits_detail - dat, "%s%s  %d%%", dat ? "\n" : "", nm, used);
        }
    }
    for (int k = 0; k < 4; k++) {
        if (most[k] < 0 || at + 1 >= cap) continue;
        char part[48];
        if (k == 0) TRF(part, sizeof part, status_limit_5h, TN("n", most[k]));
        else if (k == 1) TRF(part, sizeof part, status_limit_day, TN("n", most[k]));
        else if (k == 2) TRF(part, sizeof part, status_limit_week, TN("n", most[k]));
        else TRF(part, sizeof part, status_limit_month, TN("n", most[k]));
        limits_high |= most[k] >= LIMIT_WARN;
        at += (size_t)yc_snprintf(out + at, cap - at, "%s%s", at ? " \xc2\xb7 " : "", part);
    }
    if (!at && other >= 0) {   /* none of the four (a plain quota): its highest */
        TRF(out, cap, status_limit_other, TN("n", other));
        limits_high = other >= LIMIT_WARN;
        at = strlen(out);
    }
    yyjson_val *b0 = yyjson_arr_get(yyjson_obj_get(yyjson_doc_get_root(d), "balance"), 0);
    if (!at && b0) ui_quota_money(yyjson_get_num(yyjson_obj_get(b0, "amount")), yyjson_get_str(yyjson_obj_get(b0, "currency")), out, cap);   /* a balance only */
    yyjson_doc_free(d);
    yc_snprintf(limits_said, sizeof limits_said, "%s", out);
    yc_snprintf(made, sizeof made, "%s", out);
}

#define STATUS_ITEMS 8
#define STATUS_CRUMBS 8

enum { SB_NONE = 0, SB_GEAR, SB_USAGE, SB_TOOLS, SB_LOCK, SB_TERMINAL, SB_RUNNING, SB_BRANCH, SB_LIMITS, SB_COUNT };

typedef struct {
    char items[STATUS_ITEMS][96];
    float fade[STATUS_ITEMS];     /* an item's text that just changed fades in: 0..1 */
    int nitems;
    char crumbs[STATUS_CRUMBS][128];
    int ncrumbs;
    bool lock, locked;
    bool terminal, terminal_on;   /* the terminal's switch (a thread to open it in), and whether it shows */
    int running_item;             /* the item that counts running agents, -1 none: a click lists them */
    int branch_item;              /* the branch, -1 none: drawn with its icon and a chevron, a click opens the branch card */
    bool branch_wt;               /* worktree step 3: the folder is a thread's worktree: the worktree icon instead of the branch's */
    int warn_item;                /* F11: the usage limits at LIMIT_WARN or more, -1 none: in the warning's color */
    int limits_item;              /* the usage limits, -1 none: their windows in a tooltip, a click opens Settings > Usage */
    bool branch_open;
    int hover;            /* SB_* under the pointer */
} status_paint;

static cui_rect sb_dock;
static cui_rect sb_hits[SB_COUNT];   /* where the clickable parts were drawn, for the next frame */

#define terminal_mark ui_icon_terminal

static float stable_width(cui_ctx *ui, const char *text) {
    static float widest = -1;
    if (widest < 0) {
        widest = 0;
        for (char d = '0'; d <= '9'; d++) {
            float w = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, &d, 1).width;
            if (w > widest) widest = w;
        }
    }
    float w = 0;
    for (const char *p = text; *p;) {
        if (*p >= '0' && *p <= '9') { w += widest; p++; continue; }
        const char *q = p + 1;
        while (*q && !(*q >= '0' && *q <= '9')) q++;
        w += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, p, (int)(q - p)).width;
        p = q;
    }
    return w;
}

static void paint_status(cui_ctx *ui, cui_rect bar, void *user) {
    const status_paint *s = user;
    const yc_palette *p = ui_pal();
    cui_draw_glass(ui, bar, 0, ui_c(p->sidebar_bg), (cui_color){0});
    cui_draw_rect(ui, (cui_rect){ bar.x, bar.y, bar.w, 1 }, CUI_CORNERS(0), ui_c(p->separator));
    float ty = ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, bar.y, bar.h), icy = ui_icon_center_y(ui, UI_FONT_SMALL, bar.y, bar.h);
    float right = bar.x + bar.w - 14;
    /* the gear, always at the right end */
    float slot = right - STATUS_SLOT;
    cui_rect pill = { slot - CRUMB_PAD, bar.y + 4, STATUS_SLOT + 2 * CRUMB_PAD, bar.h - 8 };
    if (s->hover == SB_GEAR) cui_draw_rect(ui, pill, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    ui_icon_gear(ui, slot + STATUS_SLOT / 2, bar.y + bar.h / 2, ui_c(s->hover == SB_GEAR ? p->text : p->text_muted));
    sb_hits[SB_GEAR] = pill;
    right -= STATUS_SLOT + STATUS_GAP;
    pill.x = right - STATUS_SLOT - CRUMB_PAD;
    if (s->hover == SB_USAGE) cui_draw_rect(ui,pill,CUI_CORNERS(UI_RADIUS_ROW),ui_c(p->hover));
    cui_draw_icon(ui,CUI_ICON_CHART_BAR,pill,15,ui_c(s->hover==SB_USAGE ? p->text : p->text_muted));
    sb_hits[SB_USAGE]=pill;
#if defined(__APPLE__) || defined(_WIN32)
    right -= STATUS_SLOT + STATUS_GAP;
    slot = right - STATUS_SLOT;
    pill.x = slot - CRUMB_PAD;
    if (s->hover == SB_TOOLS) cui_draw_rect(ui, pill, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    cui_draw_icon(ui, CUI_ICON_BRIEFCASE, pill, 15, ui_c(s->hover == SB_TOOLS ? p->text : p->text_muted));
    sb_hits[SB_TOOLS] = pill;
#endif
    right -= STATUS_SLOT + STATUS_GAP;
    sb_hits[SB_TERMINAL] = (cui_rect){ 0, 0, 0, 0 };
    if (s->terminal) {   /* the terminal's switch, by the gear */
        slot = right - STATUS_SLOT;
        pill = (cui_rect){ slot - CRUMB_PAD, bar.y + 4, STATUS_SLOT + 2 * CRUMB_PAD, bar.h - 8 };
        if (s->hover == SB_TERMINAL || s->terminal_on) cui_draw_rect(ui, pill, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
        terminal_mark(ui, slot + STATUS_SLOT / 2, bar.y + bar.h / 2, ui_c(s->hover == SB_TERMINAL || s->terminal_on ? p->text : p->text_muted));
        sb_hits[SB_TERMINAL] = pill;
        right -= STATUS_SLOT + STATUS_GAP;
    }
    sb_hits[SB_LOCK] = (cui_rect){ 0, 0, 0, 0 };
    if (s->lock) {
        slot = right - STATUS_SLOT;
        pill = (cui_rect){ slot - CRUMB_PAD, bar.y + 4, STATUS_SLOT + 2 * CRUMB_PAD, bar.h - 8 };
        if (s->hover == SB_LOCK || s->locked) cui_draw_rect(ui, pill, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
        ui_icon_status_lock(ui, slot + STATUS_SLOT / 2, bar.y + bar.h / 2, !s->locked,
                            ui_c(s->locked || s->hover == SB_LOCK ? p->text : p->text_muted));
        sb_hits[SB_LOCK] = pill;
        right -= STATUS_SLOT + STATUS_GAP;
    }
    sb_hits[SB_RUNNING] = sb_hits[SB_BRANCH] = sb_hits[SB_LIMITS] = (cui_rect){ 0, 0, 0, 0 };
    /* 状态项从右往左排，遇到底部 Dock 整项移到圆点左侧，保留按钮和实际点击区域。 */
    bool gap = sb_dock.w > 0;
    for (int i = s->nitems - 1; i >= 0; i--) {   /* right aligned in their stable width */
        float w = stable_width(ui, s->items[i]), cw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, s->items[i], -1).width;
        float bw = 14 + cw + 4 + 10;
        if (gap && right - (i == s->branch_item ? bw : w) < sb_dock.x + sb_dock.w + CRUMB_PAD) {
            right = sb_dock.x - CRUMB_PAD;
            gap = false;
        }
        if (i == s->branch_item) {   /* the branch: its icon, the name, a chevron; a pill on hover */
            right -= bw;
            cui_rect bp = { right - CRUMB_PAD, bar.y + 4, bw + 2 * CRUMB_PAD, bar.h - 8 };
            bool on = s->hover == SB_BRANCH || s->branch_open;
            if (on) cui_draw_rect(ui, bp, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
            yc_color bc = on ? p->text : p->text_muted;
            cui_color c = ui_c(yc_alpha(bc, bc.a * s->fade[i]));
            if (s->branch_wt) ui_icon_worktree(ui, right + 5, icy, c);
            else ui_icon_branch(ui, right + 5, icy, c);
            cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ right + 14, ty }, c, s->items[i], -1);
            ui_icon_chevron(ui, right + 14 + cw + 8, icy, 5, 1.57079633f, ui_c(p->text_dim));
            sb_hits[SB_BRANCH] = bp;
            right -= STATUS_GAP;
            continue;
        }
        right -= w;
        int hit = i == s->running_item ? SB_RUNNING : i == s->limits_item ? SB_LIMITS : SB_NONE;
        if (hit) {   /* the running agents (a click lists them), the usage limits: a pill on hover */
            cui_rect rp = { right + w - cw - CRUMB_PAD, bar.y + 4, cw + 2 * CRUMB_PAD, bar.h - 8 };
            if (s->hover == hit) cui_draw_rect(ui, rp, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
            sb_hits[hit] = rp;
        }
        yc_color ic = i == s->warn_item ? p->warning : hit && s->hover == hit ? p->text : p->text_muted;
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ right + w - cw, ty }, ui_c(yc_alpha(ic, ic.a * s->fade[i])), s->items[i], -1);
        right -= STATUS_GAP;
    }
    /* the path */
    float x = bar.x + 14, limit = right - 16 + STATUS_GAP;
    if (gap) limit = fminf(limit, sb_dock.x - CRUMB_PAD);
    cui_push_clip(ui, (cui_rect){ bar.x, bar.y, limit - bar.x > 0 ? limit - bar.x : 0, bar.h });
    for (int i = 0; i < s->ncrumbs; i++) {
        if (i) {
            ui_icon_chevron(ui, x + CRUMB_GAP / 2, icy, 6.5f, 0, ui_c(p->text_dim));
            x += CRUMB_GAP;
        }
        bool last = i + 1 == s->ncrumbs;
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x, ty }, ui_c(last ? p->text : p->text_muted), s->crumbs[i], -1);
        x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, s->crumbs[i], -1).width;
    }
    cui_pop_clip(ui);
}

static bool status_file;   /* self test: the file's items were in the bar last frame */
bool ui_chrome_test_status_file(void) { return status_file; }

static bool status_wt;   /* self test: the status bar's branch drawn as a worktree's last frame */
bool ui_chrome_test_status_wt(void) { return status_wt; }

static void status_bar(cui_ctx *ui) {
    ui_res_use((yc_rkey){ RK_AGENTOPTS, 0, 0, "pick:" }, YC_PRIO_BACKGROUND);   /* the person's last agent, there when a draft is made (actions.c) */
    status_file = false;
    status_paint s;
    memset(&s, 0, sizeof s);
    s.running_item = s.branch_item = s.warn_item = s.limits_item = -1;
    s.branch_open = ui_branch_card_open(ui);
    ui_tab *tab = ui_tab_active();
    /* 用户回到会话后，状态栏跟随会话，编辑面板获得焦点时跟随标签。 */
    if (!M.panel_open || M.panel_term || !ui_panel_in_front()) tab = NULL;
    int64_t sroot = tab ? tab->root : model_current_root();   /* the folder it tells of; its thread, when one is in front */
    ui_thread *t = model_thread(M.selected);
    if (t && t->root != sroot) t = NULL;
    ui_project *pr = model_root_project(sroot);
    const char *branch = model_root_branch(sroot);
    if (ui_remote()) yc_snprintf(s.crumbs[s.ncrumbs++], sizeof s.crumbs[0], "SSH · %s", ui_remote_label());
    if (pr) yc_snprintf(s.crumbs[s.ncrumbs++], sizeof s.crumbs[0], "%s", pr->name);
    ui_doc_status d;
    int busy = 0;   /* the design's first item on the right, whatever the tab: the agents running anywhere */
    for (int i = 0; i < M.nthreads; i++) {
        busy += ui_thread_busy(M.threads[i]);
        if (M.threads[i]->root == sroot && M.threads[i]->worktree) s.branch_wt = true;
    }
    status_wt = s.branch_wt;
    if (busy) {
        s.running_item = s.nitems;
        TRF(s.items[s.nitems++], sizeof s.items[0], status_running, TN("n", busy));
    }
    if (ui_term_root()) { s.terminal = true; s.terminal_on = ui_term_shown(); }   /* the terminal panel's switch */
    if (tab && tab->kind == TAB_FILE && tab->path) {
        if (branch) { s.branch_item = s.nitems; yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%s", branch); }
        /* the file's path, a part per folder */
        char path[1024];
        yc_snprintf(path, sizeof path, "%s", tab->path);
        for (char *part = strtok(path, "/"); part && s.ncrumbs < STATUS_CRUMBS; part = strtok(NULL, "/"))
            yc_snprintf(s.crumbs[s.ncrumbs++], sizeof s.crumbs[0], "%s", part);
        if (ui_editor_status(&d)) {
            status_file = true;
            if (d.selected) TRF(s.items[s.nitems++], sizeof s.items[0], status_position_selected, TN("line", d.line), TN("col", d.col), TN("n", d.selected));
            else yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%d:%d", d.line, d.col);
            yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%s", d.crlf ? "CRLF" : "LF");
            yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "UTF-8");
            if (d.tabs) TRF(s.items[s.nitems++], sizeof s.items[0], status_tab_size, TN("n", d.indent));
            else TRF(s.items[s.nitems++], sizeof s.items[0], status_spaces, TN("n", d.indent));
            yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%s", d.language);
            if ((d.errors || d.warnings) && s.nitems < STATUS_ITEMS)   /* lint: "✕ 2 ⚠ 1" */
                yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "\xe2\x9c\x95 %d  \xe2\x9a\xa0 %d", d.errors, d.warnings);
            s.lock = d.can_lock;
            s.locked = d.read_only;
        }
    } else if (t) {
        yc_snprintf(s.crumbs[s.ncrumbs++], sizeof s.crumbs[0], "%s", tab && tab->kind == TAB_DIFF ? TR(common_changes) : tab && tab->kind == TAB_FORGE ? TR(forge_title) : t->title ? t->title : TR(common_thread));
        if (t->branch) { s.branch_item = s.nitems; yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%s", t->branch); }
        /* a thread: its agent, model, how much of the context is used, and how long this turn has run */
        if (t->agent) {
            const ui_agent *a = model_agent(t->agent);
            yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%s", a ? a->name : t->agent);
        }
        for (int i = 0; i < t->nconfigs && s.nitems < STATUS_ITEMS; i++) {
            const ui_config *c = &t->configs[i];
            if (!c->category || strcmp(c->category, "model") || c->selected < 0 || c->selected >= c->nchoices) continue;
            yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%s", c->names && c->names[c->selected] ? c->names[c->selected] : c->current ? c->current : "");
            break;
        }
        if (t->size > 0 && s.nitems < STATUS_ITEMS) TRF(s.items[s.nitems++], sizeof s.items[0], status_context, TN("n", (long long)t->used * 100 / t->size));
        const ui_agent *account = t->agent ? model_agent(t->agent) : NULL;
        if (account && !account->disabled && s.nitems < STATUS_ITEMS) {
            limits_text(t->agent, s.items[s.nitems], sizeof s.items[0]);
            if (s.items[s.nitems][0]) { if (limits_high) s.warn_item = s.nitems; s.limits_item = s.nitems++; }
        }
        if (ui_thread_busy(t) && t->started > 0 && s.nitems < STATUS_ITEMS) {
            int secs = (int)(yc_now() - t->started);   /* started is on yc_now's clock (model.c) */
            if (secs < 0) secs = 0;
            if (secs >= 60) TRF(s.items[s.nitems++], sizeof s.items[0], status_elapsed, TN("m", secs / 60), TN("s", secs % 60));
            else yc_snprintf(s.items[s.nitems++], sizeof s.items[0], "%ds", secs);
            cui_request_wakeup(ui, 1);
        }
    }
    /* an item whose text changed (another tab, another file, the line moved on) fades in over 150 ms;
     * the caret's place, changing as one types, does not */
    static char was[STATUS_ITEMS][96];
    static double changed[STATUS_ITEMS];
    double now = yc_now();
    for (int i = 0; i < STATUS_ITEMS; i++) {
        const char *it = i < s.nitems ? s.items[i] : "";
        bool caret = it[0] >= '0' && it[0] <= '9' && strchr(it, ':') && !strstr(it, "context");
        if (strcmp(was[i], it)) {
            bool both_carets = caret && was[i][0] >= '0' && was[i][0] <= '9' && strchr(was[i], ':');
            if (!both_carets && it[0]) changed[i] = now;
            yc_snprintf(was[i], sizeof was[i], "%s", it);
        }
        float k = (float)((now - changed[i]) / 0.15);
        s.fade[i] = k >= 1 ? 1 : k < 0 ? 0 : k;
        if (k < 1) cui_request_wakeup(ui, 0);
    }
    cui_vec2 m = cui_mouse_pos(ui);
    for (int h = SB_GEAR; h < SB_COUNT; h++) {
        cui_rect r = sb_hits[h];
        if (r.w > 0 && m.x >= r.x && m.x < r.x + r.w && m.y >= r.y && m.y < r.y + r.h) s.hover = h;
    }
    cui_canvas_result r = ui_painted(ui, "status", CUI_FILL, CUI_PX(UI_STATUS), paint_status, &s, sizeof s);
    if (s.hover == SB_LOCK) kit_tooltip_rect(ui, s.locked ? TR(status_read_only) : TR(status_make_read_only), UI_K_NONE, sb_hits[SB_LOCK]);
    if (s.hover==SB_USAGE) {
        kit_tooltip_rect(ui,TR(settings_page_usage),UI_K_NONE,sb_hits[SB_USAGE]);
        if (r.clicked) { ui_usage_page_part(0); ui_settings_open(SET_PAGE_USAGE); }
    }
    if (s.hover == SB_GEAR) kit_tooltip_rect(ui, TR(settings_title), UI_K_SETTINGS, sb_hits[SB_GEAR]);
#if defined(__APPLE__) || defined(_WIN32)
    if (s.hover == SB_TOOLS) kit_tooltip_rect(ui, TR(toolbox_name), UI_K_NONE, sb_hits[SB_TOOLS]);
    if (r.clicked && s.hover == SB_TOOLS) cui_popover_toggle(ui,"status-tools");
    kit_menu(ui,"status-tools",.anchor=sb_hits[SB_TOOLS],.placement=CUI_PLACE_TOP_END) { ui_toolbox_menu(ui,NULL); }
#endif
    if (r.clicked && s.hover == SB_GEAR) ui_settings_open(-1);
    if (r.clicked && s.hover == SB_LOCK) ui_editor_toggle_lock();
    if (s.hover == SB_TERMINAL) kit_tooltip_rect(ui, TR(cmd_terminal), UI_K_TERMINAL, sb_hits[SB_TERMINAL]);
    if (r.clicked && s.hover == SB_TERMINAL) ui_toggle_terminal(ui_term_root());
    if (r.clicked && s.hover == SB_RUNNING) cui_popover_toggle(ui, "running");
    if (s.hover == SB_LIMITS && limits_detail[0]) kit_tooltip_rect(ui, limits_detail, UI_K_NONE, sb_hits[SB_LIMITS]);
    if (r.hovered && s.hover == SB_LIMITS) cui_set_cursor(ui, CUI_CURSOR_HAND);
    if (r.clicked && s.hover == SB_LIMITS) ui_settings_open(SET_PAGE_USAGE);
    if (r.hovered && s.hover == SB_BRANCH) cui_set_cursor(ui, CUI_CURSOR_HAND);
    ui_branch_card(ui, sroot, sb_hits[SB_BRANCH], r.clicked && s.hover == SB_BRANCH);
    if (kit_popover_begin_ex(ui, "running", &(kit_popover_opts){ .placement = CUI_PLACE_TOP_END, .width = 280, .anchor = sb_hits[SB_RUNNING] })) {   /* the running threads, over their item */
        for (int i = 0; i < M.nthreads; i++) {
            ui_thread *rt = M.threads[i];
            if (!ui_thread_busy(rt)) continue;
            const ui_project *rp = model_project(rt->project);
            cui_push_id_int(ui, (int)rt->id);
            if (kit_menu_item(ui, rt->title ? rt->title : TR(common_thread),
 .shortcut = rp ? rp->name : NULL)) {
                ui_select_thread(rt->id);
                cui_popover_close(ui, "running");
            }
            cui_pop_id(ui);
        }
        kit_popover_end(ui);
    }
}

/* ---- the frame ---- */

/* the sidebar's width within Winc's bounds (theme.rs MIN_PANEL_WIDTH, layout.rs): at least
 * UI_PANEL_MIN, and the main card keeps 320 */
static float sidebar_clamp(float w, float vw) {
    if (w > vw - 320) w = vw - 320;
    if (w < UI_PANEL_MIN) w = UI_PANEL_MIN;
    return (float)(int)(w + 0.5f);
}

/* (the gaps between the cards, dragged, are ui/layout/split.c's) */

/* self test: the middle of the gap above the terminal panel, and the panel's height now */
float ui_term_test_split_y(cui_ctx *ui, float *height) {
    float vh = cui_viewport_size(ui).y;
    float th = ui_term_panel_height(vh - UI_TOP_INSET - UI_STATUS - UI_GAP);
    *height = th;
    return vh - UI_STATUS - th - UI_GAP / 2;
}

int ui_term_test_squeezed(void) { return ui_split_test_squeezed("term-card"); }
float ui_term_test_squeeze_span(void) { return ui_split_test_span("term-card"); }

/* 工作台窗口 */

/* the sidebar's card beside the main column (ui/layout/split.c): laid out at its full width, revealed as it grows
 * (160 ms); the gap after it dragged for its width; the main column's width fixed, so content that asks for more
 * does not push the card past the window */
void ui_frame_row(cui_ctx *ui, cui_box *b) {   /* the rail (when it shows) beside the sidebar's split */
    (void)ui;
    *b = (cui_box){ .dir = CUI_ROW, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_STRETCH };
    if (ui_wallpaper_transparency() == 100) b->bg = ui_c(ui_pal()->sidebar_bg);
}

void ui_frame_sidebar_split(cui_ctx *ui, ui_split_opts *o) {
    float rail = ui_dock_rail_width(ui);
    float vw = cui_viewport_size(ui).x - rail;
    float sw = sidebar_clamp(M.sidebar_width > 0 ? M.sidebar_width : UI_PANEL_WIDTH, vw);
    float ks = kit_fold_progress(ui, "sidebar-shown", M.sidebar_shown);
    float card_w = sw - UI_MARGIN - UI_GAP / 2;
    cui_color sidebar = ui_c(ui_pal()->sidebar_bg);
    if (!ui_sidebar_floats(ui, rail)) sidebar = ui_wallpaper_surface(ui, sidebar);
    *o = (ui_split_opts){ .box = { .pad_top = win_titlebar() ? 0 : UI_MARGIN, .pad_x = UI_MARGIN }, .sized_first = true,
                          .total = vw - 2 * UI_MARGIN, .size = card_w, .k = ks, .div = UI_DIV_GAP, .gap = UI_GAP,
                          .div_id = "sidebar-split", .drag = &M.sidebar_width, .drag_from = sw, .drag_min = UI_PANEL_MIN,
                          .drag_max = vw - 320, .drag_round = true,
                          .side = { .id = "sidebar-card", .glass = true, .bg = sidebar, .radius = UI_RADIUS_CARD }, .other_px = true,
                          /* 窄窗口的分支菜单会伸到侧栏外，点菜单时要保留侧栏。 */
                          .float_below = UI_SIDEBAR_FLOAT_BELOW, .float_open = ui_bench_branch_open(ui, NULL) ? NULL : &M.sidebar_shown };
}

/* 非 macOS 的导航按钮在窗体标题栏。侧栏顶部仅为独立的视图切换器留高。 */
void ui_frame_sidebar_top(cui_ctx *ui) {
    if (win_titlebar()) cui_gap(ui, UI_MARGIN);
    else sidebar_top_bar(ui);
}

/* the terminal's card under the content's, the gap above it dragged for its height. Maximized, the terminal takes
 * the content's place; maximizing and restoring take 220 ms on an ease (kit_ease_progress): the terminal's card
 * grows to the column's height (its rows follow, as when the gap is dragged), the content's card above shrinks to
 * nothing, laid out at its own height, clipped and fading out, so it does not reflow */
static int64_t term_shown;   /* the root whose terminals the split shows this frame, 0 none */
void ui_frame_term_split(cui_ctx *ui, ui_split_opts *o) {
    float kt = kit_fold_progress(ui, "terminal-shown", M.term_open);
    int64_t tt = (M.term_open || kt > 0.002f) && !ui_term_in_panel() ? ui_term_root() : 0;
    float column_h = cui_viewport_size(ui).y - UI_TOP_INSET - UI_STATUS;
    float km = tt ? kit_ease_progress(ui, "terminal-max", M.term_open && ui_term_panel_maximized()) : 0;
    float th_user = tt ? ui_term_panel_height(column_h - UI_GAP) : 0;
    term_shown = tt;
    *o = (ui_split_opts){ .vertical = true, .total = column_h, .size = th_user, .k = tt ? kt : 0, .kmax = km,
                          .whole = tt && km >= 0.998f, .div = UI_DIV_GAP, .gap = UI_GAP, .div_id = "term-split",
                          .drag = &M.term_height, .drag_from = roundf(th_user), .drag_min = 96,
                          .drag_max = column_h - UI_GAP - 120, .drag_back = true,
                          .side = { .id = "term-card", .bg = CUI_COLOR_SURFACE, .radius = UI_RADIUS_CARD },
                          .other = { .id = "main-card", .bg = ui_wallpaper_surface(ui, CUI_COLOR_SURFACE), .radius = UI_RADIUS_CARD, .clip = true },
                          .other_fill = true };
}

void ui_frame_term(cui_ctx *ui) {
    const ui_split_info *i = ui_split_now();
    ui_term_panel(ui, term_shown, roundf(i ? i->len : 0));
}

/* 侧栏隐藏时保留导航与恢复按钮。 */
void ui_frame_main_top(cui_ctx *ui) {
    if (!M.sidebar_shown && !win_titlebar())
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(UI_TOP_BAR), .glass = true, .align = CUI_ALIGN_CENTER, .pad_right = 8, .gap = UI_TAB_GAP) {
            float x = toggle_x() - UI_MARGIN;
            if (x > 0) ui_drag_area(ui, "drag-t", CUI_PX(x));
            if (ui_icon_button(ui, "sidebar-show", ICON_SIDEBAR_CLOSED, UI_BUTTON, TR(cmd_sidebar))) M.sidebar_shown = true;
            ui_remote_button(ui);
            nav_buttons(ui, "main");
            ui_drag_area(ui, "drag-r", CUI_FILL);
        }
}

void ui_window(cui_ctx *ui) {
    float frame_border = 0;
#if !defined(__APPLE__) && !defined(_WIN32)
    /* X11 borderless windows have no DWM frame border: keep a crisp 1px edge while unmaximized */
    if (cui_app_window_state(NULL) != CUI_WINDOW_MAXIMIZED) frame_border = 1.0f;
#endif
    /* a stack: the window, and over it the bottom Dock (a layer of it, not a popover: dock.c) */
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL) {
        bool wallpaper = ui_wallpaper_begin(ui);
        cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .bg = wallpaper ? (cui_color){0} : CUI_COLOR_BACKGROUND,
                   .border = frame_border, .border_color = ui_c(ui_pal()->separator)) {
            if (win_titlebar()) win_caption_bar(ui);
            ui_workbench(ui);
            status_bar(ui);
        }
        sb_dock = ui_dock_handle(ui, cui_get_rect(ui, cui_make_id(ui, "status")));
        ui_dock_layer(ui);
    }
}
