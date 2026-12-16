/* 外观页与手机共用预览比例和主题格式。用 CUI 绘制，继续使用桌面端的滚动、弹窗和键鼠交互。 */
#include "ui/ui_internal.h"
#include "ui/look/theme_pairs.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static struct {
    bool open, importing;
    ui_theme_pair pair;
    char pasted[1024], error[256];
} editor;

static void paint_mode(cui_ctx *ui, cui_rect r, void *data) {
    int mode = *(const int *)data;
    const yc_palette *p = ui_pal();
    bool selected = ui_theme_mode == mode;
    const char *label = mode == 2 ? TR(settings_theme_system) : mode ? TR(settings_theme_dark) : TR(settings_theme_light);
    cui_draw_glass(ui, r, 12, ui_c(p->group_bg), (cui_color){0});
    cui_draw_rect_border(ui, r, CUI_CORNERS(12), (cui_color){0}, ui_c(selected ? p->accent : p->separator), selected ? 2 : 1);
    cui_rect box = { r.x+9, r.y+9, r.w-18, r.h-42 };
    cui_draw_rect(ui, box, CUI_CORNERS(8), mode == 1 ? CUI_RGB(0x080808) : CUI_RGB(0xffffff));
    if (mode == 2) {
        cui_push_clip(ui, (cui_rect){box.x+box.w*.5f, box.y, box.w*.5f, box.h});
        cui_draw_rect(ui, box, CUI_CORNERS(8), CUI_RGB(0x080808));
        cui_pop_clip(ui);
    }
    float side = roundf(box.w*.34f);
    cui_push_clip(ui, (cui_rect){box.x, box.y, side, box.h});
    cui_draw_rect(ui, box, CUI_CORNERS(8), CUI_RGBA(0x99999911));
    cui_pop_clip(ui);
    cui_draw_rect(ui, (cui_rect){box.x+side, box.y, 1, box.h}, CUI_CORNERS(0), CUI_RGBA(0x99999933));
    cui_draw_rect_border(ui, box, CUI_CORNERS(8), (cui_color){0}, CUI_RGBA(0x88888822), 1);
    for (int i = 0; i < 3; ++i) {
        float y = box.y+8+12*i;
        cui_draw_circle(ui, (cui_vec2){box.x+9.5f,y+3.5f}, 3.5f, CUI_RGBA(0x88888822));
        cui_draw_rect(ui, (cui_rect){box.x+box.w*.26f, y, box.w*.44f, 7}, CUI_CORNERS(3.5f),
                      i ? CUI_RGBA(0x88888844) : CUI_RGBA(0x88888833));
    }
    cui_draw_rect_border(ui, (cui_rect){box.x+5,box.y+box.h-20,box.w-10,15}, CUI_CORNERS(5),
                         (cui_color){0}, CUI_RGBA(0x88888844), 1);
    cui_draw_circle(ui, (cui_vec2){box.x+box.w-12.5f,box.y+box.h-12.5f}, 3.5f, mode ? CUI_RGB(0x9bacff) : CUI_RGB(0x494cdc));
    float width = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, label, -1).width;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){r.x+(r.w-width)/2,ui_text_top(ui,CUI_FONT_BODY,UI_FONT_SMALL,r.y+r.h-27,18)},
                  ui_c(selected ? p->text : p->text_muted), label, -1);
}

/* S 形分界旋转 45°，两个半径减半的小圆分别以日月为中心。绘制和点击共用边界。 */
#define ORB_X 34.0f
#define ORB_R 20.0f
static bool dark_half(float x, float y) {
    float axis = (x - y) * .70710678f;
    return x*x + y*y < fabsf(axis) ? axis > 0 : x+y > 0;
}

/* 只缓存透明度，主题颜色在绘制时填入。深色底和深色渐变使用同一条抗锯齿边界。 */
enum { DAY_TINT, NIGHT_BASE, NIGHT_TINT };
static cui_texture orb_mask(cui_ctx *ui, int layer) {
    static cui_texture masks[3];
    if (masks[layer]) return masks[layer];
    enum { N = 96 };
    uint8_t pixels[N*N*4];
    for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) {
        float u = (x+.5f)/N, v = (y+.5f)/N;
        float alpha = 1;
        if (layer != DAY_TINT) {
            int inside = 0;
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++)
                inside += dark_half((x+(i+.5f)/4)*2/N-1, (y+(j+.5f)/4)*2/N-1);
            alpha = inside / 16.0f;
        }
        if (layer != NIGHT_BASE) {
            float center = layer == DAY_TINT ? .22f : .78f;
            alpha *= .68f*fmaxf(0, 1-hypotf(u-center,v-center)/.80f);
        }
        uint8_t *c = pixels + 4*(y*N+x);
        c[0] = c[1] = c[2] = 255;
        c[3] = (uint8_t)roundf(255*alpha);
    }
    masks[layer] = cui_image_create(ui, N, N, pixels);
    return masks[layer];
}

static void begin_edit(bool importing) {
    memset(&editor, 0, sizeof editor);
    editor.open = true;
    editor.importing = importing;
    editor.pair = (ui_theme_pair){ .colors = {0xf6f8ff,0x101222,0x425acc,0x90afff} };
    yc_snprintf(editor.pair.name, sizeof editor.pair.name, "%s", TR(settings_pair_custom));
}

void ui_theme_dialog(cui_ctx *ui) {
    if (!editor.open) return;
    const char *title = editor.importing ? TR(settings_pair_add) : TR(settings_pair_create);
    kit_dialog(ui, title, &editor.open, .width = 420) {
        int f;
        if (editor.importing) {
            kit_text(ui, TR(settings_pair_paste), .tone = KIT_TONE_MUTED);
            f = kit_input(ui, "theme-json", editor.pasted, sizeof editor.pasted, .autofocus = true, .framed = true);
        } else {
            kit_text(ui, TR(settings_pair_name), .tone = KIT_TONE_MUTED);
            f = kit_input(ui, "theme-name", editor.pair.name, sizeof editor.pair.name, .autofocus = true, .framed = true);
            const int labels[] = { TR_settings_pair_light_bg, TR_settings_pair_dark_bg,
                                   TR_settings_pair_light_accent, TR_settings_pair_dark_accent };
            for (int i = 0; i < 4; i++) {
                cui_push_id_int(ui, i);
                cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    kit_text(ui, yc_tr(labels[i]), .fill = true);
                    cui_color c = CUI_RGB(editor.pair.colors[i]);
                    if (cui_color_picker(ui, "color", &c)) editor.pair.colors[i] = (c.r<<16) | (c.g<<8) | c.b;
                }
                cui_pop_id(ui);
            }
        }
        if (editor.error[0]) kit_text(ui, editor.error, .tone = KIT_TONE_WARNING, .fill = true);
        kit_dialog_footer(ui) {
            if (kit_button(ui, "cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) editor.open = false;
            if (kit_button(ui, "save", TR(settings_pair_save), KIT_BUTTON_PRIMARY, true) || (f & CUI_SUBMITTED)) {
                const char *error = ui_pair_add(&editor.pair, editor.importing ? editor.pasted : NULL);
                if (error) yc_snprintf(editor.error, sizeof editor.error, "%s", error);
                else editor.open = false;
            }
        }
    }
}

static void mode_cards(cui_ctx *ui) {
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(28), .align = CUI_ALIGN_CENTER) {
        kit_text(ui, TR(settings_pair_scheme), .small = true, .tone = KIT_TONE_DIM, .fill = true);
        if (ui_pref_changed(PREF_THEME) && kit_link(ui, "reset-mode", TR(settings_reset))) ui_pref_reset(PREF_THEME);
    }
    cui_row(ui, .width = CUI_FILL, .gap = 12) {
        const int order[] = {2,0,1};
        for (int i = 0; i < 3; ++i) {
            cui_push_id_int(ui, i);
            cui_canvas_result card = ui_painted(ui, "mode", CUI_FILL, CUI_PX(126), paint_mode, &order[i], sizeof order[i]);
            if (card.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
            if (card.clicked) ui_pref_set(PREF_THEME, order[i]);
            cui_pop_id(ui);
        }
    }
    cui_gap(ui, 16);
}

typedef struct {
    const char *name, *id[2];
    uint32_t colors[4];
    const ui_theme_pair *pair;
} theme_card;

static int collect_cards(cui_ctx *ui, theme_card *cards) {
    int count = 0;
    for (int i = 0; i < ui_pair_count(); i++) {
        const ui_theme_pair *p = ui_pair_at(i);
        theme_card *c = &cards[count++];
        c->pair = p;
        /* 用户移除卡片会移动自定义配色数组。绘制时沿用本帧的名称和标识。 */
        c->name = cui_frame_strdup(ui, ui_pair_label(p));
        c->id[0] = c->id[1] = cui_frame_strdup(ui, p->id);
        memcpy(c->colors, p->colors, sizeof c->colors);
    }
    /* 旧预设仍可作为 JSON 主题的基色，但不再作为独立卡片列出。 */
    for (int i = 0; i < yc_theme_count(); i++) {
        const yc_theme_tokens *t = yc_theme_at(i);
        if (!yc_theme_is_file(t)) continue;
        theme_card *c = &cards[count++];
        *c = (theme_card){.name = *t->name ? t->name : t->id};
        c->id[t->dark] = t->id;
        c->colors[t->dark] = yc_argb(t->card);
        c->colors[t->dark+2] = yc_argb(t->accent);
    }
    return count;
}

#define LABEL_X 69.0f

static void orb(cui_ctx *ui, cui_vec2 center, const theme_card *c) {
    const yc_palette *p = ui_pal();
    bool light = c->id[0] && !strcmp(c->id[0], ui_pref_theme(false));
    bool dark = c->id[1] && !strcmp(c->id[1], ui_pref_theme(true));
    if (light || dark) {
        float start = dark ? -.78539816f : 2.35619449f;
        float span = !c->pair || (light && dark) ? 6.28318531f : 3.14159265f;
        cui_draw_arc(ui, center, ORB_R+3, start, start+span, 2, ui_c(p->accent));
    }
    cui_rect box = {center.x-ORB_R, center.y-ORB_R, 2*ORB_R, 2*ORB_R};
    cui_corners radius = CUI_CORNERS(ORB_R);
    cui_rect uv = {0,0,1,1};
    int first = c->id[0] ? 0 : 1;
    cui_draw_rect(ui, box, radius, CUI_RGB(c->colors[first]));
    cui_draw_image(ui, orb_mask(ui, DAY_TINT), box, uv, radius, CUI_RGB(c->colors[first+2]));
    if (c->pair) {
        cui_draw_image(ui, orb_mask(ui, NIGHT_BASE), box, uv, radius, CUI_RGB(c->colors[1]));
        cui_draw_image(ui, orb_mask(ui, NIGHT_TINT), box, uv, radius, CUI_RGB(c->colors[3]));
    }
    cui_draw_rect_border(ui, box, radius, (cui_color){0}, CUI_RGBA(0x88888845), 1);
    for (int side = 0; side < 2; side++) {
        if (!c->id[side]) continue;
        float d = c->pair ? (side ? 1 : -1)*ORB_R*.35355339f : 0;
        cui_rect glyph = {center.x+d-6.5f, center.y-d-6.5f, 13, 13};
        cui_draw_icon(ui, side ? CUI_ICON_MOON : CUI_ICON_SUN, glyph, 13,
                      side ? CUI_RGBA(0xfffffff0) : CUI_RGBA(0x172033e0));
    }
}

static void paint_card(cui_ctx *ui, cui_rect r, void *data) {
    const theme_card *c = data;
    orb(ui, (cui_vec2){r.x+ORB_X, r.y+r.h/2}, c);
    char shown[160];
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT, c->name, fmaxf(0,r.w-LABEL_X-6), false, shown, sizeof shown);
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){r.x+LABEL_X,ui_text_top(ui,CUI_FONT_BODY,UI_FONT,r.y,r.h)},
                  ui_c(ui_pal()->text), shown, -1);
}

/* 圆内按实际明暗区域选单侧，名称和留白应用整套。 */
static int hit_side(const theme_card *c, cui_canvas_result item) {
    if (!c->pair) return c->id[1] ? 1 : 0;
    float x = (item.mouse.x-ORB_X)/ORB_R, y = (item.mouse.y-item.rect.h/2)/ORB_R;
    return x*x+y*y <= 1 ? (int)dark_half(x, y) : -1;
}

/* 测试通过实际卡片位置分别点选太阳、月亮和名称。 */
static cui_rect test_card;
cui_rect ui_theme_test_card(void) { return test_card; }

static bool show_card(cui_ctx *ui, const theme_card *c) {
    const yc_palette *p = ui_pal();
    bool remove = false;
    cui_push_id(ui, c->id[0] ? c->id[0] : c->id[1]);
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(60), .align = CUI_ALIGN_CENTER, .pad_right = 6,
            .radius = 12, .glass = true, .bg = ui_c(p->group_bg), .border = 1, .border_color = ui_c(p->separator)) {
        cui_canvas_result item = ui_painted(ui, "apply", CUI_FILL, CUI_FILL, paint_card, c, sizeof *c);
        if (c->pair == ui_pair_at(1)) test_card = item.rect;
        int side = hit_side(c, item);
        if (item.hovered) {
            cui_set_cursor(ui, CUI_CURSOR_HAND);
            if (side >= 0) {
                const char *mode = side ? TR(settings_look_dark) : TR(settings_look_light);
                char tip[256];
                yc_snprintf(tip, sizeof tip, "%s · %s", mode, c->name);
                kit_tooltip_rect(ui, tip, 0, item.rect);
            } else if (cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, c->name, -1).width > item.rect.w-LABEL_X-6)
                kit_tooltip_rect(ui, c->name, 0, item.rect);
        }
        if (item.clicked) {
            for (int i = 0; i < 2; i++)
                if ((side < 0 || side == i) && c->id[i] && strcmp(c->id[i], ui_pref_theme(i))) ui_pref_set_theme(i, c->id[i]);
        }
        if (c->pair && ui_pair_custom(c->pair)) remove = kit_icon_button(ui, CUI_ICON_TRASH_2, TR(settings_pair_remove));
        if (c->pair && kit_icon_button(ui, CUI_ICON_COPY, TR(settings_pair_copy))) {
            char *text = ui_pair_copy(c->pair);
            if (text) { cui_set_clipboard_text(ui, text); kit_toast(ui, TR(common_copied), 1); }
            free(text);
        }
    }
    cui_pop_id(ui);
    return remove;
}


static void theme_notices(cui_ctx *ui) {
    for (int side = 0; side < 2; ++side) {
        const char *id = ui_pref_theme(side);
        if (!*id || ui_pair_find(id)) continue;
        const yc_theme_tokens *t = yc_theme_find(id);
        if (t && t->dark == side) continue;
        char desc[300];
        TRF(desc, sizeof desc, settings_look_gone, TS("id", id));
        cui_push_id_int(ui, side);
        cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
            kit_text(ui, desc, .small = true, .tone = KIT_TONE_WARNING, .fill = true);
            if (kit_link(ui, "reset-missing", TR(settings_reset))) ui_pref_set_theme(side, "");
        }
        cui_pop_id(ui);
    }
    const char *name, *why;
    int nbad = ui_themes_bad(-1, &name, &why);
    for (int i = 0; i < nbad; ++i) {
        ui_themes_bad(i, &name, &why);
        char line[400];
        yc_snprintf(line, sizeof line, "%s: %s", name, why);
        kit_text(ui, line, .small = true, .tone = KIT_TONE_WARNING, .fill = true);
    }
    if (ui_themes_more()) kit_text(ui, TRS(settings_look_more, TN("n", ui_themes_more())), .caption = true, .fill = true);
}

bool ui_theme_cards(cui_ctx *ui, const char *q, bool (*match)(const char *, const char *)) {
    bool all = !q || match(TR(settings_group_theme), q) || match(TR(settings_page_appearance), q);
    bool modes = all || match(TR(settings_theme), q) || match(TR(settings_pair_scheme), q) ||
                 match(TR(settings_theme_system), q) || match(TR(settings_theme_dark), q) || match(TR(settings_theme_light), q);
    if (modes) mode_cards(ui);
    bool walls = all || match(TR(settings_wall), q) || match(TR(settings_wall_pick), q) || match(TR(settings_wall_transparency), q);
    if (walls) ui_wallpaper_settings(ui);
    theme_card *cards = cui_frame_alloc(ui, (ui_pair_count()+yc_theme_count()) * sizeof *cards);
    if (!cards) return modes;
    int count = collect_cards(ui, cards);
    if (!all && !match(TR(settings_pair_create), q) && !match(TR(settings_pair_add), q) &&
        !match(TR(settings_look_files), q) && !match(TR(settings_look_files_desc), q) && !match(TR(settings_look_new), q)) {
        int visible = 0;
        for (int i = 0; i < count; i++) {
            theme_card *c = &cards[i];
            bool hit = match(c->name, q);
            for (int j = 0; j < 2; j++)
                if (c->id[j] && (match(c->id[j], q) || match(j ? TR(settings_look_dark) : TR(settings_look_light), q))) hit = true;
            if (hit) cards[visible++] = *c;
        }
        count = visible;
    }
    if (!count) return modes || walls;
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(28), .align = CUI_ALIGN_CENTER) {
        kit_text(ui, TR(settings_group_theme), .small = true, .tone = KIT_TONE_DIM, .fill = true);
        if ((*ui_pref_theme(false) || *ui_pref_theme(true)) && kit_link(ui, "reset-colors", TR(settings_reset)))
            ui_pair_apply(ui_pair_at(0));
    }
    cui_row(ui, .width = CUI_FILL, .gap = 7, .align = CUI_ALIGN_CENTER) {
        if (cui_button(ui, TR(settings_pair_create), .icon = CUI_ICON_PALETTE, .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) begin_edit(false);
        if (cui_button(ui, TR(settings_pair_add), .icon = CUI_ICON_PLUS, .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) begin_edit(true);
        cui_spacer(ui);
        if (kit_icon_button(ui, CUI_ICON_FILE_TEXT, TR(settings_look_new))) ui_cmd(CMD_THEME_NEW, 0, 0, NULL, NULL, 0, 0);
        if (kit_icon_button(ui, CUI_ICON_FOLDER_OPEN, TR(settings_look_open))) ui_cmd(CMD_THEMES_REVEAL, 0, 0, NULL, NULL, 0, 0);
    }
    theme_notices(ui);
    cui_gap(ui, 12);
    const ui_theme_pair *remove = NULL;
    int cols = cui_viewport_size(ui).x >= 840 ? 2 : 1;
    for (int i = 0; i < count; i += cols) {
        if (i) cui_gap(ui, 8);
        cui_row(ui, .width = CUI_FILL, .gap = 8) {
            for (int j = i; j < i+cols; j++) {
                if (j >= count) { cui_spacer(ui); continue; }
                if (show_card(ui, &cards[j])) remove = cards[j].pair;
            }
        }
    }
    if (remove) ui_pair_remove(remove);
    cui_gap(ui, 16);
    return true;
}
