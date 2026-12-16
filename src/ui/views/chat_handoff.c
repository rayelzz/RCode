/* 上下文交接跟随新一轮的问题，供应商图标和模型简称沿用输入框。 */
#include "ui/views/chat_work.h"
#include "ui/views/composer_picker.h"
#include <math.h>
#include <string.h>

typedef struct {
    char name[192];
    const char *brand;
    float width;
} model_label;

typedef struct {
    model_label from, to;
    float caption;
    bool hot;
} handoff_row;

static float measure(cui_ctx *ui, const char *text) {
    return ceilf(cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, text, -1).width);
}

static void model_text(cui_ctx *ui, model_label *out, ui_turn_model m, const char *fallback) {
    const ui_agent *a = m.agent ? model_agent(m.agent) : NULL;
    const char *name = m.name && *m.name ? m.name : m.id && *m.id ? m.id :
                       a && a->name ? a->name : fallback && *fallback ? fallback : m.agent;
    ui_compact_model(out->name, sizeof out->name, name ? yc_tr_core_rot(name) : TR(common_no_agent));
    out->brand = ui_picker_brand(m.agent, NULL);
    if (!*out->brand) out->brand = ui_picker_brand(fallback, m.id);
    out->width = measure(ui, out->name);
}

static void paint_handoff(cui_ctx *ui, cui_rect r, void *data) {
    const handoff_row *row = data;
    const yc_palette *p = ui_pal();
    cui_color dim = ui_c(row->hot ? p->text : p->text_muted);
    float icon = UI_FONT_SMALL + 2, cy = r.y + r.h / 2, x = r.x;
    float y = ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h);
    cui_push_clip(ui, r);
    cui_draw_icon(ui, CUI_ICON_REPEAT, (cui_rect){x,r.y,icon,r.h}, icon, dim);
    x += icon + 6;
    if (row->caption > 0) {
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){x,y}, dim, TR(chat_handoff), -1);
        x += row->caption + 7;
    }
    /* 窄栏优先保留两端图标。短名称占不完的一半留给长名称。 */
    float room = fmaxf(0, r.x + r.w - x - 2 * (icon + 4) - 20);
    float left = fminf(row->from.width, fmaxf(room / 2, room - row->to.width));
    for (int i = 0; i < 2; i++) {
        const model_label *m = i ? &row->to : &row->from;
        float w = i ? room - left : left;
        cui_color ink = i ? ui_c(p->text) : dim;
        ui_picker_provider_icon(ui, m->brand, x, cy, icon, ink);
        x += icon + 4;
        if (w >= UI_FONT_SMALL) {
            char fit[sizeof m->name];
            ui_fit_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, m->name, w, false, fit, sizeof fit);
            cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){x,y}, ink, fit, -1);
        }
        x += w;
        if (!i) {
            cui_draw_icon(ui, CUI_ICON_CHEVRON_RIGHT, (cui_rect){x,r.y,20,r.h}, UI_FONT_SMALL, dim);
            x += 20;
        }
    }
    cui_pop_clip(ui);
}

/* 交接自测在实际排版后的文字上点击。 */
static cui_rect test_rect;
cui_rect ui_chat_test_handoff(void) { return test_rect; }

void ui_chat_handoff(cui_ctx *ui, const ui_thread *t, const ui_item *user, ui_item *note, float space) {
    ui_turn_model from = ui_work_model(t, user, true), to = ui_work_model(t, user, false);
    if (!from.agent && !(note && note->input && *note->input)) return;
    /* 旧记录没有来源快照时，读前一轮；从未记录过模型时只展示原供应商。 */
    char old[128] = "";
    const char *next = NULL;
    if (note) {
        const char *name = strchr(note->text.p, '\x1f') + 1;
        next = strchr(name, '\x1f');
        if (next) { yc_snprintf(old, sizeof old, "%.*s", (int)(next - name), name); next++; }
        if (!from.agent) {
            const ui_item *prev = note;
            while (prev > t->items && (--prev)->kind != IT_USER) {}
            if (prev->kind == IT_USER) from = ui_work_model(t, prev, false);
        }
    }
    handoff_row row = {0};
    model_text(ui, &row.from, from, old);
    model_text(ui, &row.to, to, next);
    float base = 3 * (UI_FONT_SMALL + 2) + 34;
    row.caption = measure(ui, TR(chat_handoff));
    if (space < base + row.caption + 7 + 6 * UI_FONT_SMALL) row.caption = 0;
    float width = base + row.from.width + row.to.width + (row.caption ? row.caption + 7 : 0);
    width = fminf(width, fmaxf(0, space));
    bool expandable = note && note->input && *note->input;
    row.hot = expandable && ui_hovering(ui, "handoff");
    cui_canvas_result hit = ui_painted(ui, "handoff", CUI_PX(width), CUI_PX(UI_FONT_SMALL + 6), paint_handoff, &row, sizeof row);
    if (expandable) test_rect = hit.rect;
    if (hit.hovered) {
        if (expandable) cui_set_cursor(ui, CUI_CURSOR_HAND);
        char tip[512];
        yc_snprintf(tip, sizeof tip, "%s · %s → %s%s%s", TR(chat_handoff), row.from.name, row.to.name,
                    expandable ? "\n" : "", !expandable ? "" : note->open ? TR(chat_handoff_hide) : TR(chat_handoff_show));
        kit_tooltip(ui, tip, UI_K_NONE);
    }
    if (expandable && hit.clicked) note->open = !note->open;
}
