/* 项目图标只在确认后提交。预览、取景框与导出共用同一个原图像素区域。 */
#include "ui/ui_internal.h"
#include "media/image.h"
#include "media/wallpaper.h"
#include <cui/cui_app.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define L SIDE_LABEL

static struct {
    int64_t project;
    bool open, dragging, move_frame, failed;
    yc_wall_job *job;
    yc_wall_image image;
    cui_texture tex;
    float zoom, x, y;       /* 选区中心，单位为图片像素 */
    float fraction;         /* 选框占画布短边的比例 */
    int corner_x, corner_y;
    cui_vec2 shift, last;   /* 取景框偏移和指针位置，单位为界面点 */
    cui_id wheel;
} photo;

static float limit(float x, float lo, float hi) { return fmaxf(lo, fminf(hi, x)); }

static void reset(void) {
    photo.x = photo.image.w * .5f;
    photo.y = photo.image.h * .5f;
    photo.shift = (cui_vec2){0};
    photo.fraction = .81f;
    photo.zoom = 1;
}

/* 将选区取整到像素边界，包含最右和最下的像素。 */
static cui_rect crop(void) {
    float s = fmaxf(1, roundf(fminf(photo.image.w, photo.image.h) / photo.zoom));
    return (cui_rect){limit(roundf(photo.x - s / 2), 0, photo.image.w - s),
                      limit(roundf(photo.y - s / 2), 0, photo.image.h - s), s, s};
}

static cui_rect frame(cui_rect r) {
    float side = fminf(r.w, r.h) * photo.fraction;
    float dx = (r.w - side) / 2, dy = (r.h - side) / 2;
    return (cui_rect){r.x + dx + limit(photo.shift.x, -dx+4, dx-4),
                      r.y + dy + limit(photo.shift.y, -dy+4, dy-4), side, side};
}

static void preview(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    if (!photo.tex) return;
    cui_rect c = crop();
    cui_rect uv = {c.x/photo.image.w, c.y/photo.image.h, c.w/photo.image.w, c.h/photo.image.h};
    cui_draw_image(ui, photo.tex, r, uv, CUI_CORNERS(10), CUI_RGB(0xffffff));
}

static void paint(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    if (!photo.tex) return;
    cui_wheel_region(ui, photo.wheel, r);
    cui_rect f = frame(r), c = crop();
    float scale = f.w / c.w;
    cui_rect img = { f.x - c.x*scale, f.y - c.y*scale, photo.image.w*scale, photo.image.h*scale };
    cui_draw_rect(ui, r, CUI_CORNERS(8), CUI_RGB(0x212329));
    cui_draw_image(ui, photo.tex, img, (cui_rect){0,0,1,1}, CUI_CORNERS(0), CUI_RGB(0xffffff));
    cui_color shade = CUI_RGBA(0x080b1285), white = CUI_RGB(0xffffff);
    cui_draw_rect(ui, (cui_rect){r.x,r.y,r.w,f.y-r.y}, CUI_CORNERS(0), shade);
    cui_draw_rect(ui, (cui_rect){r.x,f.y+f.h,r.w,r.y+r.h-f.y-f.h}, CUI_CORNERS(0), shade);
    cui_draw_rect(ui, (cui_rect){r.x,f.y,f.x-r.x,f.h}, CUI_CORNERS(0), shade);
    cui_draw_rect(ui, (cui_rect){f.x+f.w,f.y,r.x+r.w-f.x-f.w,f.h}, CUI_CORNERS(0), shade);
    cui_draw_rect_border(ui, f, CUI_CORNERS(0), (cui_color){0}, white, 1);
    for (int i = 0; i < 4; i++) {
        float x = f.x + (i & 1 ? f.w : 0), y = f.y + (i & 2 ? f.h : 0);
        cui_draw_line(ui, (cui_vec2){x,y}, (cui_vec2){x+(i&1 ? -13:13),y}, 3, white);
        cui_draw_line(ui, (cui_vec2){x,y}, (cui_vec2){x,y+(i&2 ? -13:13)}, 3, white);
    }
    if (photo.dragging) for (int i = 1; i <= 2; i++) {
        float x = f.x + f.w*i/3, y = f.y + f.h*i/3;
        cui_draw_line(ui, (cui_vec2){x,f.y}, (cui_vec2){x,f.y+f.h}, 1, cui_alpha(white,.45f));
        cui_draw_line(ui, (cui_vec2){f.x,y}, (cui_vec2){f.x+f.w,y}, 1, cui_alpha(white,.45f));
    }
}

/* 拖角时固定对角，照片保持静止。边界同时受原图、可见画布和缩放范围约束。 */
static void resize_frame(cui_rect r, cui_rect f, float dx, float dy) {
    int sx = photo.corner_x, sy = photo.corner_y;
    float px = fminf(photo.image.w, photo.image.h) / photo.zoom / f.w;
    float room_x = (sx > 0 ? photo.image.w - photo.x : photo.x) / px - f.w/2;
    float room_y = (sy > 0 ? photo.image.h - photo.y : photo.y) / px - f.h/2;
    float edge_x = sx > 0 ? r.x+r.w-f.x-f.w : f.x-r.x;
    float edge_y = sy > 0 ? r.y+r.h-f.y-f.h : f.y-r.y;
    float grow = fminf(fminf(room_x, room_y), fminf(edge_x, edge_y) - 5);
    float shrink = fminf(f.w - 56, f.w * (1 - photo.zoom/6));
    float d = limit((sx*dx + sy*dy)/2, -fmaxf(0, shrink), fmaxf(0, grow));
    photo.zoom *= f.w / (f.w+d);
    photo.fraction = (f.w+d) / fminf(r.w, r.h);
    photo.shift.x += sx*d/2;
    photo.shift.y += sy*d/2;
    photo.x += sx*px*d/2;
    photo.y += sy*px*d/2;
}

static void editor(cui_ctx *ui) {
    float h = limit(cui_viewport_size(ui).y - 340, 124, 310);
    photo.wheel = cui_make_id(ui, "photo-wheel");
    cui_canvas_result area = ui_painted(ui, "photo", CUI_FILL, CUI_PX(h), paint, NULL, 0);
    cui_rect f = frame(area.rect);
    cui_vec2 m = cui_mouse_pos(ui), wheel;
    int sx = fabsf(m.x-f.x) < 13 ? -1 : fabsf(m.x-f.x-f.w) < 13 ? 1 : 0;
    int sy = fabsf(m.y-f.y) < 13 ? -1 : fabsf(m.y-f.y-f.h) < 13 ? 1 : 0;
    if (area.hovered || photo.dragging) cui_set_cursor(ui, sx && sy ? CUI_CURSOR_HAND : CUI_CURSOR_MOVE);
    if (area.pressed && !photo.dragging && f.w > 0) {
        photo.dragging = true;
        photo.corner_x = sx;
        photo.corner_y = sy;
        photo.move_frame = m.x >= f.x && m.x <= f.x+f.w && m.y >= f.y && m.y <= f.y+f.h;
        photo.last = m;
    }
    if (photo.dragging && f.w > 0) {
        /* 框内移动选区，框外拖照片。框到达视口边缘后图片继续平移。 */
        float scale = crop().w / f.w * (photo.move_frame ? 1 : -1);
        float dx = m.x - photo.last.x, dy = m.y - photo.last.y;
        if (photo.corner_x && photo.corner_y) {
            resize_frame(area.rect, f, dx, dy);
        } else if (photo.move_frame) {
            float half = crop().w / 2;
            dx = limit(dx, (half-photo.x)/scale, (photo.image.w-half-photo.x)/scale);
            dy = limit(dy, (half-photo.y)/scale, (photo.image.h-half-photo.y)/scale);
            float mx = (area.rect.w - f.w)/2 - 4, my = (area.rect.h - f.h)/2 - 4;
            photo.shift.x = limit(photo.shift.x + dx, -mx, mx);
            photo.shift.y = limit(photo.shift.y + dy, -my, my);
        }
        if (!photo.corner_x || !photo.corner_y) {
            photo.x += dx * scale;
            photo.y += dy * scale;
        }
        photo.last = m;
        photo.dragging = cui_mouse_down(ui, CUI_MOUSE_LEFT);
    }
    float z = photo.zoom;
    if (cui_wheel_take(ui, photo.wheel, &wheel)) z *= powf(1.10f, wheel.y);
    cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 6) {
        if (kit_icon_button_on(ui, CUI_ICON_MINUS, L("缩小","Zoom out"), z > 1)) z -= .25f;
        cui_slider(ui, "##tile-photo-zoom", &z, 1, 6, .step = .01f);
        if (kit_icon_button_on(ui, CUI_ICON_PLUS, L("放大","Zoom in"), z < 6)) z += .25f;
        photo.zoom = limit(z, 1, 6);
        char value[12];
        yc_snprintf(value, sizeof value, "%.0f%%", photo.zoom * 100);
        cui_box(ui, .width = CUI_PX(46)) { kit_text(ui, value, .small = true, .center = true, .fill = true); }
        if (kit_icon_button(ui, CUI_ICON_ROTATE_CCW, TR(settings_reset))) reset();
    }
    float half = crop().w / 2;
    photo.x = limit(photo.x, half, photo.image.w - half);
    photo.y = limit(photo.y, half, photo.image.h - half);
}

static bool save(void) {
    cui_rect c = crop();
    unsigned s = (unsigned)c.w;
    uint8_t *square = malloc((size_t)s*s*4);
    if (!square) return false;
    for (unsigned row = 0; row < s; row++) {
        size_t at = ((unsigned)c.y + row) * photo.image.w + (unsigned)c.x;
        memcpy(square + row*s*4, photo.image.pixels + at*4, s*4);
    }
    uint32_t w = s, h = s;
    uint8_t *small = yc_image_shrink(square, s, s, 128, &w, &h);
    size_t n;
    uint8_t *png = yc_png_encode(small ? small : square, w, h, &n);
    free(small);
    free(square);
    if (!png) return false;
    ui_cmd_blob(CMD_PROJECT_ICON, photo.project, 0, 0, (char *)png, n);
    return true;
}

bool ui_tile_photo_open(void) { return photo.open; }

void ui_tile_photo_release(cui_ctx *ui) {
    if (photo.job) yc_wall_finish(photo.job, true, &photo.image);
    if (photo.tex) cui_image_destroy(ui, photo.tex);
    yc_wall_image_free(&photo.image);
    memset(&photo, 0, sizeof photo);
}

static void start(cui_ctx *ui, int64_t project, const char *path) {
    ui_tile_photo_release(ui);
    photo.project = project;
    photo.open = true;
    photo.job = yc_wall_start(false, YC_WALL_PREVIEW, path, false);
    cui_request_wakeup(ui, 0);
}

bool ui_tile_photo_pick(cui_ctx *ui, int64_t project) {
    char path[4096];
    if (!cui_app_file_dialog(NULL, &(cui_file_dialog_opts){ .kind = CUI_FILE_OPEN, .title = TR(dock_picture_choose),
            .filter_name = TR(dock_picture_kinds),
#ifdef __APPLE__
            .filter = "png;jpg;jpeg;gif;bmp;webp;heic;heif"
#else
            .filter = "png;jpg;jpeg"
#endif
        }, path, sizeof path)) return false;
    start(ui, project, path);
    return true;
}

void ui_tile_photo_dialog(cui_ctx *ui) {
    if (!photo.project) return;
    if (!model_project(photo.project)) photo.open = false;
    if (photo.job) {
        if (yc_wall_finish(photo.job, false, &photo.image)) {
            photo.job = NULL;
            if (photo.open && photo.image.pixels) {
                photo.tex = cui_image_create(ui, photo.image.w, photo.image.h, photo.image.pixels);
                reset();
            }
        } else cui_request_wakeup(ui, .016f);
    }
    if (!photo.open) {
        if (!photo.job) ui_tile_photo_release(ui);
        return;
    }
    kit_dialog(ui, L("裁剪项目图标","Crop project icon"), &photo.open, .width = 416) {
        if (photo.tex) {
            editor(ui);
            cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 10) {
                ui_painted(ui, "icon-preview", CUI_PX(40), CUI_PX(40), preview, NULL, 0);
                kit_text(ui, L("拖动选框取景，拖动四角或滚动缩放","Drag to crop. Resize at the corners or scroll to zoom."), .small = true, .tone = KIT_TONE_MUTED, .fill = true);
                if (kit_link(ui, "change", L("换一张…","Change…"))) ui_tile_photo_pick(ui, photo.project);
            }
        } else if (photo.job) {
            kit_text(ui, L("正在载入图片…","Loading image…"));
        } else {
            kit_text(ui, L("无法读取图片，请选择不超过 32 MB 的有效图片。","Choose a valid image up to 32 MB."), .tone = KIT_TONE_WARNING, .fill = true);
            if (kit_link(ui, "retry", TR(dock_picture_choose))) ui_tile_photo_pick(ui, photo.project);
        }
        if (photo.failed) kit_text(ui, L("无法生成图标，请重试。","Could not create the icon. Try again."), .tone = KIT_TONE_ERROR);
        kit_dialog_footer(ui) {
            if (kit_button(ui, "Cancel", TR(common_cancel), KIT_BUTTON_GHOST, true)) photo.open = false;
            if (kit_button(ui, "Save", L("保存","Save"), KIT_BUTTON_PRIMARY, photo.tex != 0)) {
                photo.failed = !save();
                if (!photo.failed) photo.open = false;
            }
        }
    }
}
