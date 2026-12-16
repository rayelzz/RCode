/* 工作台侧栏的可拖动分隔线和可折叠 Bots 区。 */
#include "ui/ui_internal.h"
#include <math.h>
#include <string.h>

#define GAP 2.0f                                    /* above and below the FOLD header's row */
#define GRIPS 4                                     /* dragged edges remembered; past it a new one is not dragged */

typedef struct { bool hovered; float turn; int waiting; } head_paint;

static void paint_head(cui_ctx *ui, cui_rect r, void *user) {
    const head_paint *h = user;
    const yc_palette *p = ui_pal();
    cui_draw_rect(ui, (cui_rect){ r.x, r.y, r.w, 1 }, CUI_CORNERS(0), ui_c(p->separator));
    cui_rect band = { r.x + 8, r.y + 1 + GAP, r.w - 16, UI_TREE_ROW };
    if (h->hovered) cui_draw_rect(ui, (cui_rect){ band.x, band.y + 1, band.w, band.h - 2 }, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    float cy = band.y + band.h / 2, ty = ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, band.y, band.h);
    float x = band.x + 20;
    ui_icon_chevron(ui, band.x + 10, cy, 6, h->turn * 1.57079633f, ui_c(p->text_dim));
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x, ty }, ui_c(p->text_muted), TR(threads_bots), -1);
    x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, TR(threads_bots), -1).width + 10;
    char n[48];
    if (h->waiting) {   /* a dot and the count in the warning color */
        cui_draw_circle(ui, (cui_vec2){ x + 3, cy }, 3, ui_c(p->warning));
        TRF(n, sizeof n, threads_waiting_count, TN("n", h->waiting));
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x + 10, ty }, ui_c(p->warning), n, -1);
    }
}

static struct { char id[32]; bool held; float y0, h0; } grips[GRIPS];

typedef struct { bool lit, enabled; } foot_paint;

static void paint_foot(cui_ctx *ui, cui_rect r, void *user) {
    const foot_paint *f = user;
    const yc_palette *p = ui_pal();
    cui_draw_rect(ui, (cui_rect){ r.x, r.y + (r.h - 1) / 2, r.w, 1 }, CUI_CORNERS(0), ui_c(p->separator));
    if (!f->enabled) return;
    cui_draw_rect(ui, (cui_rect){ roundf(r.x + (r.w - 26) / 2), r.y + (r.h - 3) / 2, 26, 3 }, CUI_CORNERS(1.5f),
                  ui_c(f->lit ? p->accent : yc_mix(p->text_dim, p->sidebar_bg, 0.52f)));
}

static int grip(const char *id) {
    for (int i = 0; i < GRIPS; i++) if (grips[i].id[0] && !strcmp(grips[i].id, id)) return i;
    for (int i = 0; i < GRIPS; i++) if (!grips[i].id[0]) { yc_snprintf(grips[i].id, sizeof grips[i].id, "%s", id); return i; }
    return -1;
}

/* 标题一直可见。只有分隔线两侧都有展开的内容时，才显示拖动提示。 */
bool ui_section_divider(cui_ctx *ui, const char *id, bool enabled, float start, float min, float max, float *saved) {
    int g = grip(id);
    if (g < 0) return false;
    if (!enabled || !cui_mouse_down(ui, CUI_MOUSE_LEFT)) grips[g].held = false;
    foot_paint fp = { enabled && (grips[g].held || ui_hovering(ui, id)), enabled };
    cui_canvas_result r = ui_painted(ui, id, CUI_FILL, CUI_PX(UI_SECTION_FOOT_H), paint_foot, &fp, sizeof fp);
    if (!enabled) return false;
    if (fp.lit) cui_set_cursor(ui, CUI_CURSOR_RESIZE_NS);
    if (r.pressed && !grips[g].held) {
        grips[g].held = true;
        grips[g].y0 = cui_mouse_pos(ui).y;
        grips[g].h0 = start;
    }
    if (grips[g].held) {
        float delta = cui_mouse_pos(ui).y - grips[g].y0;
        *saved = fmaxf(min, fminf(max, grips[g].h0 + delta));
    }
    return r.clicked && ui_double_click(ui, id);
}

/* 分区外层统一负责开合时的裁剪，Bots 内容保持自身高度。 */
void ui_aside_bots(cui_ctx *ui, float turn, float body) {
    head_paint hp = { ui_hovering(ui, "bots-head"), turn, ui_bots_waiting() };
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_PX(UI_BOTS_HEADER)) {
        if (ui_painted(ui, "bots-head", CUI_FILL, CUI_PX(UI_BOTS_HEADER), paint_head, &hp, sizeof hp).clicked && !ui_bench_dragging())
            M.bots_panel_closed = !M.bots_panel_closed;
        cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .justify = CUI_JUSTIFY_END, .align = CUI_ALIGN_CENTER, .pad_right = 10, .pad_top = 1) {
            if (ui_icon_button(ui, "new-bot", ICON_PLUS, UI_BUTTON_SMALL, TR(bot_new_title))) {
                M.bots_panel_closed = false;
                ui_bots_new();
            }
        }
    }
    if (turn > 0.002f) ui_bots_list(ui, body);
}
