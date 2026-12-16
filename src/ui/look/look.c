/* The look: the palette of the current theme (theme.c) handed to CUI through
 * its theme builder, so CUI's own components (menus, fields, tooltips) take
 * the same colors and sizes, and the light/dark switch animates.
 *
 * 基于 Winc（Apache-2.0）的主题接口，尺寸继承桌面端的布局密度。 */
#include "ui/ui_internal.h"
#include <string.h>

float ui_body_font = UI_DEFAULT_SIZE;

static struct {
    const yc_theme_tokens *dark, *light;   /* the themes chosen for each mode */
    uint32_t pairs[2][4];               /* 保存颜色值，移除其他卡片后数组下标可能变化 */
    bool paired[2];
    yc_palette pal;                        /* the palette of the mode in use */
    bool pal_dark, native_material;
} L;

cui_color ui_c(yc_color c) {
    uint32_t v = yc_argb(c);
    return (cui_color){ (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, (uint8_t)(v >> 24) };
}

cui_color ui_over(yc_color under, yc_color c) {
    uint32_t v = yc_over(yc_argb(under), c);
    return (cui_color){ (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255 };
}

static void build_palette(bool dark) {
    const yc_theme_tokens *t = dark ? L.dark : L.light;
    if (!t) t = yc_theme_default(dark);
    /* 不改变 Night / Day 作为第三方主题继承基底时的颜色，也不覆盖语法和终端色表。 */
    L.native_material = t == yc_theme_default(dark);
    yc_theme_tokens surface = *t;
    const uint32_t *pair = L.paired[dark] ? L.pairs[dark] : NULL;
    if (L.native_material) {
        surface.frame = yc_rgb_hex(dark ? 0x101114 : 0xeff1f5);
        surface.card = yc_rgb_hex(dark ? 0x050506 : 0xfbfbfd);
        surface.popup = yc_rgb_hex(dark ? 0x222225 : 0xffffff);
        surface.text = yc_rgb_hex(dark ? 0xf5f5f7 : 0x111114);
        surface.text_muted = yc_rgb_hex(dark ? 0xb1b3be : 0x5c5c66);
        surface.text_dim = yc_rgb_hex(dark ? 0x9396a1 : 0x747784);
        surface.accent = yc_rgb_hex(dark ? 0x4391ff : 0x0a6cff);
        surface.accent_fill = yc_rgb_hex(0x0a6cff);
        if (pair) {
            surface.frame = yc_rgb_hex(pair[dark]);
            surface.card = surface.popup = yc_mix(surface.frame, yc_rgb_hex(0xffffff), dark ? .94f : .38f);
            surface.accent = yc_rgb_hex(pair[2+dark]);
            surface.accent_fill = yc_rgb_hex(pair[2]);
            surface.selection = yc_mix(surface.accent, surface.card, dark ? .32f : .18f);
        }
        surface.error = yc_rgb_hex(dark ? 0xff8787 : 0xc33536);
        surface.warning = yc_rgb_hex(dark ? 0xedbc69 : 0x986007);
        surface.git[YC_GIT_MODIFIED] = surface.accent;
        surface.git[YC_GIT_ADDED] = yc_rgb_hex(dark ? 0x65d79f : 0x168153);
        surface.git[YC_GIT_DELETED] = surface.error;
    }
    yc_palette *p = &L.pal;
    yc_palette_build(&surface, p);
    p->toolbar = p->composer = p->popup_bg;
    p->bubble = yc_mix(p->accent, p->editor_bg, dark ? .18f : .09f);
    p->rim = yc_alpha(p->text, dark ? .13f : .09f);
    if (L.native_material) {
        p->sidebar_bg = yc_rgb_hex(dark ? 0x121316 : 0xf3f4f7);
        p->toolbar = yc_rgb_hex(dark ? 0x26282d : 0xffffff);
        p->group_bg = yc_rgb_hex(dark ? 0x151619 : 0xf0f1f5);
        p->bubble = yc_rgb_hex(dark ? 0x1c2740 : 0xe9eefc);
        p->selected = p->tab_fill = yc_rgb_hex(dark ? 0x1c2e4a : 0xe0eaff);
        if (pair) {
            p->sidebar_bg = yc_mix(p->frame_bg, p->accent, .95f);
            p->toolbar = p->editor_bg;
            p->group_bg = yc_mix(p->frame_bg, p->accent, .90f);
            p->bubble = p->selected = p->tab_fill = surface.selection;
        }
        p->tab_edge = yc_mix(p->accent, p->tab_fill, .12f);
        p->border = yc_rgb_hex(dark ? 0x2b2c30 : 0xe1e3e9);
        p->separator = yc_alpha(p->text, dark ? .105f : .095f);
        p->scrim = yc_alpha(yc_rgb_hex(0x0c101f), dark ? .44f : .18f);
        p->scrim_strong = yc_alpha(yc_rgb_hex(0x060914), dark ? .54f : .23f);
        p->popup_border = p->rim;
    }
    L.pal_dark = dark;
}

const yc_palette *ui_pal(void) { return &L.pal; }

static void builder(cui_theme *t, cui_theme_mode mode, cui_accent accent, void *user) {
    (void)accent; (void)user;
    build_palette(mode == CUI_THEME_DARK);
    const yc_palette *p = &L.pal;
    cui_color *c = t->colors;
    c[CUI_TOKEN_BACKGROUND] = ui_c(p->frame_bg);
    c[CUI_TOKEN_SURFACE] = ui_c(p->editor_bg);
    c[CUI_TOKEN_SURFACE_RAISED] = ui_c(p->popup_bg);
    c[CUI_TOKEN_SURFACE_MUTED] = ui_c(p->group_bg);
    c[CUI_TOKEN_FOREGROUND] = ui_c(p->text);
    c[CUI_TOKEN_TEXT_SECONDARY] = ui_c(p->text_muted);
    c[CUI_TOKEN_TEXT_MUTED] = ui_c(p->text_dim);
    c[CUI_TOKEN_BORDER] = ui_c(p->border);
    c[CUI_TOKEN_BORDER_SUBTLE] = ui_over(p->editor_bg, p->separator);
    c[CUI_TOKEN_BORDER_STRONG] = ui_over(p->editor_bg, p->scrollbar_active);
    c[CUI_TOKEN_ACCENT] = ui_c(p->accent_fill);
    c[CUI_TOKEN_ACCENT_STRONG] = ui_c(p->accent);
    c[CUI_TOKEN_ACCENT_SUBTLE] = ui_c(p->selected);
    c[CUI_TOKEN_ACCENT_FOREGROUND] = ui_c(p->text_on_accent);
    c[CUI_TOKEN_SUCCESS] = ui_c(p->git[YC_GIT_ADDED]);
    c[CUI_TOKEN_WARNING] = ui_c(p->warning);
    c[CUI_TOKEN_DANGER] = ui_c(p->error);
    c[CUI_TOKEN_INFO] = ui_c(p->accent);
    c[CUI_TOKEN_CONTROL_ON] = ui_c(p->accent_fill);
    c[CUI_TOKEN_CONTROL_GLYPH] = ui_c(p->text_on_accent);
    c[CUI_TOKEN_CONTROL_TRACK] = ui_over(p->editor_bg, p->switch_off);
    c[CUI_TOKEN_CONTROL_TRACK_HOVER] = ui_over(p->editor_bg, p->scrollbar_active);
    c[CUI_TOKEN_CONTROL_THUMB] = ui_c(p->switch_knob);
    c[CUI_TOKEN_CONTROL_THUMB_ON] = ui_c(p->switch_knob);
    c[CUI_TOKEN_HOVER] = ui_c(p->hover);
    c[CUI_TOKEN_ACTIVE] = ui_c(p->selected);
    c[CUI_TOKEN_SCRIM] = ui_c(p->scrim);
    c[CUI_TOKEN_FOCUS_RING] = ui_c(p->accent);
    t->glass_controls = L.native_material;
    t->radius_control = UI_RADIUS_ROW;
    t->radius_panel = UI_RADIUS_POPUP;
    t->radius_surface = UI_RADIUS_CARD;
    t->shadow_raised[0] = (cui_shadow){2, 5, 0, p->dark ? .20f : .06f};
    t->shadow_raised[1] = (cui_shadow){6, 15, 0, p->dark ? .16f : .05f};
    t->shadow_floating[0] = (cui_shadow){2, 5, 0, p->dark ? .26f : .08f};
    t->shadow_floating[1] = (cui_shadow){10, 24, 0, p->dark ? .24f : .11f};
    t->control_sm = UI_BUTTON_SMALL;
    t->control_md = UI_BUTTON;
    t->control_lg = UI_BAR_HEIGHT;
    t->text_xs = UI_FONT - 2;
    t->text_sm = UI_FONT_SMALL;
    t->text_body = UI_FONT;
    /* Markdown 标题按正文和主题的比例计算，单独调界面字号时保留原比例。 */
    t->text_lg = 15 * UI_FONT / UI_DEFAULT_SIZE;
    for (int i = 0; i < 4; i++) t->heading[i] *= UI_FONT / UI_DEFAULT_SIZE;
    /* menus as Winc draws its own (winc-app view/popup_menu.rs, Apache-2.0): rows of 24, 5 above
     * and below, separators of 9; and no motion, a menu answers a click at once. The highlighted
     * item looks as a hovered row of a list does (kit_item_color: the hover tint, the text as it
     * is, the rows' corners), not Winc's accent band */
    t->menu = (cui_menu_look){ .row_h = 24, .pad = 5, .min_w = 160, .text_size = UI_FONT, .item_pad = 10, .item_radius = UI_RADIUS_ROW,
                               .separator_h = 9, .radius = UI_RADIUS_POPUP, .bg = ui_c(p->popup_bg), .highlight = ui_c(p->hover),
                               .instant = true, .check_left = true };
    ui_syntax_colors(t, p);
}

void ui_look_install(cui_ctx *ui) { cui_set_theme_builder(ui, builder, NULL); }

void ui_look_choose(cui_ctx *ui, const char *dark_id, const char *light_id, const uint32_t *pairs[2]) {
    for (int i = 0; i < 2; i++) {
        L.paired[i] = pairs && pairs[i];
        if (L.paired[i]) memcpy(L.pairs[i], pairs[i], sizeof L.pairs[i]);
    }
    const yc_theme_tokens *d = dark_id ? yc_theme_find(dark_id) : NULL, *l = light_id ? yc_theme_find(light_id) : NULL;
    L.dark = d && d->dark ? d : NULL;
    L.light = l && !l->dark ? l : NULL;
    cui_set_theme_builder(ui, builder, NULL);
}

bool ui_look_dark(void) { return L.pal_dark; }
