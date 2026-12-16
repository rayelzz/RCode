/* 工作台侧栏分区排序。空白底层只接收上层控件未命中的按下事件。 */
#include "ui/ui_internal.h"
#include "ui/look/bench_style.h"
#include <math.h>

#define HOLD_SECONDS 0.25
#define DRAG_SLOP 5.0f

static const struct { const char *area, *toggle; int title; } sections[BENCH_SECTIONS] = {
    [BENCH_BOTS] = { "bots-area", "bots-head", TR_threads_bots },
    [BENCH_THREADS] = { "threads-area", "bench-threads-toggle", TR_threads_title },
    [BENCH_FILES] = { "files-area", "bench-files-toggle", TR_view_files },
    [BENCH_OUTLINE] = { "outline-area", "outline-head", TR_files_outline },
};

static struct {
    enum { IDLE, HOLDING, MOVING, CANCELLED } phase;
    int section;
    bool bots, block_click;
    cui_vec2 down;
    double since;
} drag;

void ui_bench_section_background(cui_ctx *ui, int section) {
    ui_painted(ui, sections[section].area, CUI_FILL, CUI_FILL, NULL, NULL, 0);
}

/* 包括松手那一帧，避免把长按当成折叠，把取消排序当成拒绝审批。 */
bool ui_bench_dragging(void) { return drag.block_click; }

typedef struct {
    cui_rect area;
    cui_vec2 cursor;
    int title;
    float line;
    bool valid;
} indicator;

static void paint_move(cui_ctx *ui, cui_rect full, void *user) {
    const indicator *p = user;
    const yc_palette *pal = ui_pal();
    cui_color accent = ui_c(pal->accent);
    cui_rect src = p->area;
    cui_draw_rect(ui, (cui_rect){src.x + 4, src.y, src.w - 8, src.h}, CUI_CORNERS(8), cui_alpha(accent, 0.08f));
    if (p->valid) {
        cui_draw_rect(ui, (cui_rect){src.x + 10, p->line - 1, src.w - 20, 2}, CUI_CORNERS(1), accent);
        cui_draw_circle(ui, (cui_vec2){src.x + 10, p->line}, 3, accent);
    }
    const char *title = yc_tr(p->title);
    float w = ceilf(ui_bench_width(ui, BENCH_TITLE, title)) + 44;
    float x = fmaxf(4, fminf(full.w - w - 4, p->cursor.x + 12));
    float y = p->cursor.y > 44 ? p->cursor.y - 38 : p->cursor.y + 10;
    cui_rect box = { x, y, w, 30 };
    cui_draw_shadow(ui, box, CUI_CORNERS(10), 10, 0, (cui_vec2){0, 3}, ui_c(pal->shadow));
    cui_draw_rect_border(ui, box, CUI_CORNERS(10), ui_c(pal->popup_bg), ui_c(pal->popup_border), 1);
    for (int i = -1; i <= 1; i++)
        cui_draw_rect(ui, (cui_rect){x + 10, y + 14 + 4 * i, 10, 1.5f}, CUI_CORNERS(1), ui_c(pal->text_muted));
    ui_bench_text(ui, BENCH_TITLE, title, (cui_rect){x + 28, y, w - 32, box.h}, ui_c(pal->text));
}

/* 关闭 Bots 时只排可见分区，保留它在完整顺序中的位置。 */
static void move_section(const int *slots, int from, int to) {
    int step = to > from ? 1 : -1;
    int section = M.bench_order[slots[from]];
    for (int i = from; i != to; i += step) M.bench_order[slots[i]] = M.bench_order[slots[i + step]];
    M.bench_order[slots[to]] = section;
    ui_session_flush();
}

void ui_bench_order_frame(cui_ctx *ui) {
    bool down = cui_mouse_down(ui, CUI_MOUSE_LEFT);
    drag.block_click = false;
    if (drag.phase == IDLE && !(down && cui_mouse_clicked(ui, CUI_MOUSE_LEFT))) return;
    cui_vec2 m = cui_mouse_pos(ui);
    bool bots = ui_bots_on();
    bool ready = M.sidebar_shown && cui_window_focused(ui) && !ui_settings_shown() && !ui_picker_shown() && !ui_dock_visible();
    if (drag.phase == IDLE) {
        if (!ready) return;
        for (int s = 0; s < BENCH_SECTIONS; s++) {
            if (s == BENCH_BOTS && !bots) continue;
            if (!ui_hovering(ui, sections[s].area) && !ui_hovering(ui, sections[s].toggle)) continue;
            drag.phase = HOLDING;
            drag.down = m;
            drag.since = cui_time(ui);
            drag.section = s;
            drag.bots = bots;
            cui_request_wakeup(ui, HOLD_SECONDS);
            break;
        }
        return;
    }

    if (!ready || bots != drag.bots || cui_key_pressed(ui, CUI_KEY_ESCAPE)) drag.phase = CANCELLED;
    if (drag.phase == HOLDING) {
        double left = HOLD_SECONDS - (cui_time(ui) - drag.since);
        if (left <= 0) drag.phase = MOVING;
        else if (hypotf(m.x - drag.down.x, m.y - drag.down.y) > DRAG_SLOP) drag.phase = CANCELLED;
        else if (down) cui_request_wakeup(ui, (float)left);
    }
    drag.block_click = drag.phase != HOLDING;
    if (drag.phase == MOVING) {
        cui_rect bounds = cui_get_rect(ui, cui_make_id(ui, "bench-sections"));
        bool valid = m.x >= bounds.x && m.x < bounds.x + bounds.w && m.y >= bounds.y && m.y < bounds.y + bounds.h;
        int slots[BENCH_SECTIONS], from = -1, n = 0, to = 0;
        cui_rect areas[BENCH_SECTIONS];
        for (int i = 0; i < BENCH_SECTIONS; i++) {
            int s = M.bench_order[i];
            if (s == BENCH_BOTS && !bots) continue;
            slots[n] = i;
            areas[n] = cui_get_rect(ui, cui_make_id(ui, sections[s].area));
            if (areas[n].h <= 0) valid = false;
            if (s == drag.section) from = n;
            else if (m.y >= areas[n].y + areas[n].h / 2) to++;
            n++;
        }
        if (from >= 0 && down) {
            float line = to > from ? areas[to].y + areas[to].h : areas[to].y;
            line = fmaxf(bounds.y + 2, fminf(bounds.y + bounds.h - 2, line));
            indicator p = { areas[from], m, sections[drag.section].title, line, valid };
            cui_set_cursor(ui, valid ? CUI_CURSOR_MOVE : CUI_CURSOR_NOT_ALLOWED);
            cui_paint_overlay(ui, paint_move, &p, sizeof p);
        } else if (valid && from >= 0 && from != to) {
            move_section(slots, from, to);
        }
    }
    if (!down) drag.phase = IDLE;
}
