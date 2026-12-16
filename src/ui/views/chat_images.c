/* 同一条用户消息的图片只在显示时组合。每一格独立取图、命中和打开原图。 */
#include "ui/ui_internal.h"

typedef struct {
    ui_picture picture;
    cui_corners corners;
    bool hovered;
} photo_tile;

static void paint_photo(cui_ctx *ui, cui_rect r, void *data) {
    const photo_tile *tile = data;
    const ui_picture *pic = &tile->picture;
    const yc_palette *p = ui_pal();
    if (r.w <= 0 || r.h <= 0) return;
    cui_draw_rect(ui, r, tile->corners, ui_c(p->group_bg));
    if (pic->state == UI_PIC_READY && pic->w > 0 && pic->h > 0) {
        /* 居中填满格子，裁切的只有缩略图。 */
        float ratio = (pic->w * r.h) / (pic->h * r.w);
        cui_rect uv = ratio > 1 ? (cui_rect){(1-1/ratio)/2,0,1/ratio,1} : (cui_rect){0,(1-ratio)/2,1,ratio};
        cui_draw_image(ui, pic->tex, r, uv, tile->corners, CUI_RGB(0xffffff));
    } else {
        cui_draw_icon(ui, CUI_ICON_IMAGE, r, 20, ui_c(pic->state == UI_PIC_ERROR ? p->error : p->text_dim));
    }
    if (tile->hovered) cui_draw_rect(ui, r, tile->corners, CUI_RGBA(0x00000016));
}

/* 自测按实际位置点开三图中的每张原图。 */
static cui_rect test_cells[3];
cui_rect ui_chat_test_photo(int i) { return test_cells[i]; }

static void photo(cui_ctx *ui, const char *path, int index, cui_size width, cui_corners corners) {
    cui_push_id_int(ui, index);
    photo_tile tile = {
        .picture = ui_picture_use(ui, 0, path, UI_GROUP_THUMB, YC_PRIO_VISIBLE),
        .corners = corners, .hovered = ui_hovering(ui, "photo")
    };
    cui_canvas_result cell = ui_painted(ui, "photo", width, CUI_FILL, paint_photo, &tile, sizeof tile);
    if (index < 3) test_cells[index] = cell.rect;
    if (tile.hovered) {
        cui_set_cursor(ui, CUI_CURSOR_HAND);
        kit_tooltip(ui, yc_basename(path), UI_K_NONE);
    }
    if (cell.clicked) ui_show_picture(path);
    cui_pop_id(ui);
}

float ui_photo_group_height(int count) {
    if (count < 2) return 0;
    if (count <= 3) return 192;
    int rows = (count+1)/2;
    return 96*rows + rows-1;
}

void ui_photo_group(cui_ctx *ui, const char *const *paths, int count, bool caption) {
    float end = caption ? 6 : 16;
    cui_color line = ui_c(yc_alpha(ui_pal()->text, ui_pal()->dark ? .12f : .09f));
    cui_column(ui, .width = CUI_FILL, .align = CUI_ALIGN_END) {
        cui_column(ui, .width = CUI_FILL, .max_width = 320, .height = CUI_PX(ui_photo_group_height(count)),
                   .gap = 1, .radius = 16, .radius_br = end, .bg = line, .clip = true, .border = 1, .border_color = line) {
            if (count == 3) {
                cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 1) {
                    photo(ui, paths[0], 0, CUI_GROW(3), (cui_corners){16,0,0,16});
                    cui_column(ui, .width = CUI_GROW(2), .height = CUI_FILL, .gap = 1) {
                        photo(ui, paths[1], 1, CUI_FILL, (cui_corners){0,16,0,0});
                        photo(ui, paths[2], 2, CUI_FILL, (cui_corners){0,0,end,0});
                    }
                }
            } else {
                for (int i = 0; i < count; i += 2) {
                    bool last = i+2 >= count, wide = i+1 == count;
                    cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 1) {
                        photo(ui, paths[i], i, CUI_FILL, (cui_corners){i ? 0 : 16,0,wide ? end : 0,last ? 16 : 0});
                        if (!wide) photo(ui, paths[i+1], i+1, CUI_FILL, (cui_corners){0,i ? 0 : 16,last ? end : 0,0});
                    }
                }
            }
        }
    }
}
