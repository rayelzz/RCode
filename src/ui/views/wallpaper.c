/* 工作台和设置预览共用每个模式的一份纹理。 */
#include "ui/ui_internal.h"
#include "media/wallpaper.h"
#include <cui/cui_app.h>
#include <math.h>
#include <stdlib.h>

typedef struct {
    cui_texture texture;
    int w, h;
    yc_wall_job *job;
    bool tried, custom, enable;
} wallpaper;
static wallpaper walls[2];
static bool visible;
static int failed = -1;
static int preview = -1;

int ui_wallpaper_transparency(void) {
    return preview >= 0 ? preview : ui_pref(PREF_WALLPAPER);
}

static void start(cui_ctx *ui, int mode, yc_wall_action action, const char *path) {
    wallpaper *w = &walls[mode];
    if (w->job) return;
    w->tried = true;
    w->enable = action == YC_WALL_CHOOSE && ui_wallpaper_transparency() == 100;
    w->job = yc_wall_start(mode, action, path, cui_image_supports(ui, CUI_TEXTURE_ASTC_4X4));
    if (!w->job) failed = mode;
    cui_request_wakeup(ui, .016f);
}

static void upload(cui_ctx *ui, int mode) {
    wallpaper *w = &walls[mode];
    if (!w->job) return;
    yc_wall_image image;
    if (!yc_wall_finish(w->job, false, &image)) {
        cui_request_wakeup(ui, .016f);
        return;
    }
    w->job = NULL;
    cui_texture tex = image.pixels ? cui_image_create_ex(ui, image.w, image.h, image.astc ? CUI_TEXTURE_ASTC_4X4 : CUI_TEXTURE_RGBA8, image.pixels) : 0;
    yc_wall_image_free(&image);
    if (!tex) { failed = mode; return; }
    if (failed == mode) failed = -1;
    if (w->texture) cui_image_destroy(ui, w->texture);
    if (w->enable && ui_wallpaper_transparency() == 100) ui_pref_reset(PREF_WALLPAPER);
    *w = (wallpaper){ .texture = tex, .w = image.w, .h = image.h, .tried = true, .custom = image.custom };
}

static void paint(cui_ctx *ui, cui_rect r, void *user) {
    int mode = *(int *)user;
    const wallpaper *w = &walls[mode & 1];
    if (!w->texture || r.w <= 0 || r.h <= 0) return;
    float aspect = r.w * w->h / (r.h * w->w);
    float u = fminf(1, aspect), v = fminf(1, 1 / aspect);
    cui_rect crop = { (1-u)/2, (1-v)/2, u, v };
    cui_draw_image(ui, w->texture, r, crop, CUI_CORNERS(mode < 2 ? 9 : 0), (cui_color){255,255,255,255});
    if (mode < 2) {
        cui_color bg = mode ? CUI_RGB(0x101010) : CUI_RGB(0xfcfcfc);
        cui_color fg = mode ? CUI_RGB(0xf5f5f5) : CUI_RGB(0x191919);
        if (mode == ui_pal()->dark) {
            bg = cui_color_of(ui, CUI_COLOR_SURFACE);
            fg = ui_c(ui_pal()->text);
        }
        cui_draw_rect(ui, r, CUI_CORNERS(9), cui_alpha(bg, ui_wallpaper_transparency() / 100.f));
        float width = cui_measure_text(ui, CUI_FONT_BODY, 18, "Aa", -1).width;
        cui_draw_text(ui, CUI_FONT_BODY, 18, (cui_vec2){r.x+(r.w-width)/2, ui_text_top(ui,CUI_FONT_BODY,18,r.y,r.h)}, fg, "Aa", -1);
    }
}

bool ui_wallpaper_begin(cui_ctx *ui) {
    /* 拖动时只更新预览，松手后再写一次设置。 */
    if (preview >= 0 && !cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
        ui_pref_set(PREF_WALLPAPER, preview);
        preview = -1;
    }
    upload(ui, 0);
    upload(ui, 1);
    int side = ui_pal()->dark;
    if (ui_wallpaper_transparency() < 100 && !walls[side].tried) start(ui, side, YC_WALL_LOAD, NULL);
    int mode = 2 + side;
    visible = ui_wallpaper_transparency() < 100 && walls[side].texture;
    if (visible) ui_painted(ui, "wallpaper", CUI_FILL, CUI_FILL, paint, &mode, sizeof mode);
    return visible;
}

cui_color ui_wallpaper_surface(cui_ctx *ui, cui_color bg) {
    return visible ? cui_alpha(cui_color_of(ui, bg), ui_wallpaper_transparency() / 100.f) : bg;
}

void ui_wallpaper_release(cui_ctx *ui) {
    for (int i = 0; i < 2; i++) {
        if (walls[i].job) {
            yc_wall_image image;
            yc_wall_finish(walls[i].job, true, &image);
            yc_wall_image_free(&image);
        }
        if (walls[i].texture) cui_image_destroy(ui, walls[i].texture);
        walls[i] = (wallpaper){0};
    }
}

void ui_wallpaper_settings(cui_ctx *ui) {
    const char *modes[] = { TR(settings_wall_off), TR(settings_wall_soft), TR(settings_wall_normal), TR(settings_wall_bright) };
    int level = -1;
    for (int i = 0; i < 4; ++i) if (ui_wall_presets[i] == ui_wallpaper_transparency()) level = i;
    cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
        kit_text(ui, TR(settings_wall), .small = true, .tone = KIT_TONE_DIM, .fill = true);
        if (kit_segmented_in(ui, "background-strength", modes, 4, &level, 260))
            ui_pref_set(PREF_WALLPAPER, ui_wall_presets[level]);
    }
    cui_gap(ui, 8);
    cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
        kit_text(ui, TR(settings_wall_transparency), .small = true, .tone = KIT_TONE_DIM);
        float value = (float)ui_wallpaper_transparency();
        if (cui_slider(ui, "##background-transparency", &value, 0, 100, .step = 1)) {
            if (cui_mouse_down(ui, CUI_MOUSE_LEFT)) preview = (int)value;
            else ui_pref_set(PREF_WALLPAPER, (int)value);
        }
        char percent[12];
        yc_snprintf(percent, sizeof percent, "%d%%", (int)value);
        cui_box(ui, .width = CUI_PX(44)) { kit_text(ui, percent, .small = true, .fill = true, .center = true); }
    }
    cui_gap(ui, 8);
    cui_row(ui, .width = CUI_FILL, .gap = 10) {
        for (int i = 0; i < 2; ++i) {
            wallpaper *w = &walls[i];
            if (!w->tried) start(ui, i, YC_WALL_LOAD, NULL);
            cui_push_id_int(ui, i);
            cui_column(ui, .width = CUI_FILL, .gap = 5) {
                cui_canvas_result sample = ui_painted(ui, "background-preview", CUI_FILL, CUI_PX(82), paint, &i, sizeof i);
                if (sample.hovered && !w->job) cui_set_cursor(ui, CUI_CURSOR_HAND);
                cui_push_disabled(ui, w->job != NULL);
                cui_row(ui, .width = CUI_FILL, .gap = 5, .align = CUI_ALIGN_CENTER) {
                    kit_text(ui, i ? TR(settings_theme_dark) : TR(settings_theme_light), .small = true, .fill = true);
                    if (w->custom && kit_link(ui, "restore", TR(settings_reset)))
                        start(ui, i, YC_WALL_RESET, NULL);
                    if (kit_link(ui, "pick", TR(settings_wall_pick)) || sample.clicked) {
                        char path[4096];
                        if (cui_app_file_dialog(NULL, &(cui_file_dialog_opts){ .kind = CUI_FILE_OPEN,
                                .title = TR(settings_wall_pick), .filter_name = TR(dock_picture_kinds),
#ifdef __APPLE__
                                .filter = "png;jpg;jpeg;heic;webp"
#else
                                .filter = "png;jpg;jpeg"
#endif
                            }, path, sizeof path)) start(ui, i, YC_WALL_CHOOSE, path);
                    }
                }
                cui_pop_disabled(ui);
            }
            cui_pop_id(ui);
        }
    }
    if (failed >= 0) kit_text(ui, TR(settings_wall_error), .small = true, .tone = KIT_TONE_WARNING, .fill = true);
    cui_gap(ui, 14);
}

