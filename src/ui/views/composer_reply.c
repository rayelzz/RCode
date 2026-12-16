/* 回复预览和输入框分开绘制，发送时仍使用引用的完整正文。 */
#include "ui/ui_internal.h"
#include <string.h>

typedef struct {
    char text[512];
    bool hovered;
} reply_preview;

void ui_reply_summary(char *out, size_t cap, const char *text) {
    if (cap < 4) { if (cap) *out = 0; return; }
    size_t len = strnlen(text, cap);
    size_t n = yc_clean_line(out, cap, text, len, cap - 4);
    size_t w = 0;
    for (size_t i = 0; i < n; i++) {
        if (out[i] == ' ' && (!w || out[w - 1] == ' ')) continue;
        if (out[i] == '*' && out[i + 1] == '*') { i++; continue; }
        if (out[i] != '`') out[w++] = out[i];
    }
    out[w] = 0;
    if (n < len) strcpy(out + w, "…");
}

static void paint_preview(cui_ctx *ui, cui_rect r, void *data) {
    const reply_preview *preview = data;
    const yc_palette *p = ui_pal();
    cui_color ink = ui_c(preview->hovered ? p->text : p->text_muted);
    char line[sizeof preview->text + 4];
    if (r.w < 18) return;
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, preview->text, r.w - 18, false, line, sizeof line);
    /* 和同行的标题使用相同的字体行框，切换字体或屏幕倍率时基线一致。 */
    cui_text_metrics m = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, line, -1);
    float y = r.y + (r.h - m.ascent + m.descent) / 2;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){r.x, y}, ink, line, -1);
    float x = r.x + m.width + 4;
    cui_draw_icon(ui, CUI_ICON_INFO, (cui_rect){x, r.y, 14, r.h}, 13, ink);
}

bool ui_reply_banner(cui_ctx *ui, ui_thread *t) {
    const ui_quote *q = &t->quotes[0];
    const yc_palette *p = ui_pal();
    reply_preview preview = { .hovered = ui_hovering(ui, "reply-source") || cui_focus_visible(ui, cui_make_id(ui, "reply-source")) };
    ui_reply_summary(preview.text, sizeof preview.text, q->text);
    bool cancel = false;
    cui_row(ui, .width = CUI_FILL, .pad_x = t->view_w < 460 ? 10 : 22) {
        cui_row(ui, .id = "reply-banner", .width = CUI_FILL, .height = CUI_PX(34), .align = CUI_ALIGN_CENTER,
                .pad_left = 10, .pad_right = 4, .gap = 6, .radius_tl = 12, .radius_tr = 12,
                .bg = ui_c(yc_mix(p->group_bg, p->sidebar_bg, 0.68f))) {
            cui_icon(ui, CUI_ICON_MESSAGE_SQUARE, 13, ui_c(p->text_muted));
            kit_text(ui, TR(chat_replying), .small = true, .medium = true, .nowrap = true);
            cui_canvas_result source = cui_canvas_ex(ui, "reply-source", CUI_FILL, CUI_FILL, paint_preview, &preview, sizeof preview,
                                                      &(cui_canvas_opts){ .focusable = true });
            if (source.hovered) {
                cui_set_cursor(ui, CUI_CURSOR_HAND);
                kit_tooltip(ui, TR(chat_quote_jump), UI_K_NONE);
            }
            if (source.clicked) {
                t->reveal_seq = q->seq;
                t->reveal_frames = 5;
                t->want_focus = true;
            }
            cancel = kit_icon_button(ui, CUI_ICON_X, TR(chat_reply_cancel));
        }
    }
    return cancel;
}
