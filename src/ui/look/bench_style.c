/* 工作台侧栏的排版和行状态。字号、字重不随鼠标或选中状态改变。 */
#include "ui/ui_internal.h"
#include "ui/look/bench_style.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float size; int weight; } text_style;
static const text_style styles[BENCH_FACE_COUNT] = {
    [BENCH_THREAD] = {13, 450}, [BENCH_ENTRY] = {12.5f, 450},
    [BENCH_TITLE] = {12, 500}, [BENCH_NAME] = {12, 450},
    [BENCH_TIME] = {12, 400}, [BENCH_BRANCH] = {11.5f, 400}, [BENCH_NUMBER] = {11, 400}
};

static float face_size(ui_bench_face face) {
    return styles[face].size + (UI_FONT - UI_DEFAULT_SIZE);
}

cui_color ui_bench_ink(bool selected, bool hovered, bool focused) {
    yc_color ink = ui_pal()->text;
    if (!selected && !hovered && !focused) ink.a *= BENCH_TEXT_ALPHA;
    return ui_c(ink);
}

void ui_bench_band(cui_ctx *ui, cui_rect row, bool selected, bool hovered, bool focused) {
    if (!selected && !hovered && !focused) return;
    const yc_palette *p = ui_pal();
    yc_color bg = selected ? (hovered ? yc_mix(p->accent, p->selected, .06f) : p->selected) : p->hover;
    kit_glass_band(ui, (cui_rect){row.x + 8, row.y + 1, row.w - 16, row.h - 2}, BENCH_ROW_RADIUS, bg, selected);
}

cui_canvas_result ui_bench_item(cui_ctx *ui, const char *id, float height, cui_paint_fn paint, const void *data, size_t size) {
    return cui_canvas_ex(ui, id, CUI_FILL, CUI_PX(height), paint, data, size,
                         &(cui_canvas_opts){ .focusable = true });
}

#ifdef __APPLE__
#include <CoreText/CoreText.h>

/* CUI 的通用字体加载器只取可变字体的默认字重。这里让系统排好单行文字，
 * 按实际屏幕倍率缓存透明字形，再由 CUI 用主题颜色绘制。悬停和选中不重做排版。 */
#define LABEL_CACHE 192
typedef struct {
    char *text;
    ui_bench_face face;
    CTLineRef line;
    float width, shown, scale, limit;
    int w, h;
    cui_texture image;
    uint64_t frame;
} label;
static label labels[LABEL_CACHE];
static CTFontRef fonts[BENCH_FACE_COUNT];

static CTFontRef weighted(CTFontRef font, int weight) {
    int axis = 0x77676874;   /* OpenType wght */
    CFNumberRef key = CFNumberCreate(NULL, kCFNumberIntType, &axis);
    CTFontDescriptorRef base = CTFontCopyFontDescriptor(font);
    CTFontDescriptorRef desc = CTFontDescriptorCreateCopyWithVariation(base, key, weight);
    CTFontRef result = CTFontCreateWithFontDescriptor(desc, CTFontGetSize(font), NULL);
    CFRelease(desc);
    CFRelease(base);
    CFRelease(key);
    return result;
}

static CTLineRef make_line(ui_bench_face face, const char *text) {
    const text_style style = styles[face];
    if (!fonts[face]) {
        CTFontRef system = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, face_size(face), NULL);
        if (!system) return NULL;
        fonts[face] = weighted(system, style.weight);
        CFRelease(system);
    }
    CFStringRef str = CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
    if (!str) return NULL;
    CFMutableAttributedStringRef a = CFAttributedStringCreateMutable(NULL, 0);
    CFAttributedStringReplaceString(a, CFRangeMake(0, 0), str);
    CFRange all = CFRangeMake(0, CFStringGetLength(str));
    CFAttributedStringSetAttribute(a, all, kCTFontAttributeName, fonts[face]);
    CFAttributedStringSetAttribute(a, all, kCTForegroundColorFromContextAttributeName, kCFBooleanTrue);
    CFRelease(str);
    CTLineRef line = CTLineCreateWithAttributedString(a);
    /* 系统替中文等字符选出的后备字体可能仍是 400。只改字重，保留系统挑选的字形和语言。 */
    if (style.weight != 400) {
        bool changed = false;
        CFArrayRef runs = CTLineGetGlyphRuns(line);
        for (CFIndex i = 0; i < CFArrayGetCount(runs); i++) {
            CTRunRef run = CFArrayGetValueAtIndex(runs, i);
            CTFontRef f = CFDictionaryGetValue(CTRunGetAttributes(run), kCTFontAttributeName);
            if (!f || CFEqual(f, fonts[face])) continue;
            CTFontRef fallback = weighted(f, style.weight);
            CFAttributedStringSetAttribute(a, CTRunGetStringRange(run), kCTFontAttributeName, fallback);
            CFRelease(fallback);
            changed = true;
        }
        if (changed) {
            CFRelease(line);
            line = CTLineCreateWithAttributedString(a);
        }
    }
    CFRelease(a);
    return line;
}

static void drop_label(cui_ctx *ui, label *l) {
    if (l->image) cui_image_destroy(ui, l->image);
    if (l->line) CFRelease(l->line);
    free(l->text);
    *l = (label){0};
}

static label *find_label(cui_ctx *ui, ui_bench_face face, const char *text, float room) {
    label *free_slot = NULL;
    uint64_t frame = cui_frame_count(ui);
    for (int i = 0; i < LABEL_CACHE; i++) {
        label *l = &labels[i];
        if (!l->text) { free_slot = l; break; }
        if (l->face == face && !strcmp(l->text, text)) {
            /* 同一帧中两个不同宽度的标题不能复用正在绘制的截短版本。 */
            if (l->frame == frame && l->image && room > 0 && l->limit != fminf(room, l->width)) continue;
            l->frame = frame;
            return l;
        }
        if (l->frame != frame && (!free_slot || l->frame < free_slot->frame)) free_slot = l;
    }
    if (!free_slot) return NULL;
    CTLineRef line = make_line(face, text);
    if (!line) return NULL;
    drop_label(ui, free_slot);
    *free_slot = (label){ .text = yc_strdup(text), .face = face, .frame = frame, .line = line,
                          .width = (float)CTLineGetTypographicBounds(line, NULL, NULL, NULL) };
    return free_slot;
}

static bool rasterize(cui_ctx *ui, label *l, float room, float scale) {
    float limit = fminf(l->width, room);
    if (l->image && l->limit == limit && l->scale == scale) return true;
    CTLineRef line = l->line;
    if (limit < l->width) {
        CTLineRef dots = make_line(l->face, "…");
        line = CTLineCreateTruncatedLine(l->line, limit, kCTLineTruncationEnd, dots);
        CFRelease(dots);
        if (!line) return false;
    }
    CGFloat ascent, descent;
    float advance = (float)CTLineGetTypographicBounds(line, &ascent, &descent, NULL);
    int w = (int)ceilf(advance * scale) + 2;
    int h = (int)ceilf(face_size(l->face) * BENCH_LINE_HEIGHT * scale);
    CGContextRef ctx = CGBitmapContextCreate(NULL, w, h, 8, w, NULL, kCGImageAlphaOnly);
    if (!ctx) { if (line != l->line) CFRelease(line); return false; }
    CGContextSetShouldSmoothFonts(ctx, false);
    CGContextSetGrayFillColor(ctx, 1, 1);
    CGContextScaleCTM(ctx, scale, scale);
    CGFloat base = round((h - (ascent - descent) * scale) / 2);
    CGContextSetTextPosition(ctx, 1 / scale, base / scale);
    CTLineDraw(line, ctx);
    if (line != l->line) CFRelease(line);
    unsigned char *mask = CGBitmapContextGetData(ctx);
    uint32_t *rgba = cui_frame_alloc(ui, (size_t)w * h * sizeof *rgba);
    if (rgba) {
        for (int i = 0; i < w * h; i++) rgba[i] = 0x00ffffffu | (uint32_t)mask[i] << 24;
        if (l->image) cui_image_destroy(ui, l->image);
        l->image = cui_image_create(ui, w, h, rgba);
        l->w = w; l->h = h; l->scale = scale; l->limit = limit; l->shown = advance;
    }
    CGContextRelease(ctx);
    return rgba && l->image;
}
#endif

void ui_bench_text_release(cui_ctx *ui) {
#ifdef __APPLE__
    for (int i = 0; i < LABEL_CACHE; i++) drop_label(ui, &labels[i]);
    for (int i = 0; i < BENCH_FACE_COUNT; i++) {
        if (fonts[i]) CFRelease(fonts[i]);
        fonts[i] = NULL;
    }
#else
    (void)ui;
#endif
}

static cui_font fallback_font(ui_bench_face face) { return styles[face].weight >= 500 ? CUI_FONT_MEDIUM : CUI_FONT_BODY; }

float ui_bench_width(cui_ctx *ui, ui_bench_face face, const char *text) {
    if (!text || !*text) return 0;
#ifdef __APPLE__
    label *l = find_label(ui, face, text, 0);
    if (l) return l->width;
#endif
    return cui_measure_text(ui, fallback_font(face), face_size(face), text, -1).width;
}

float ui_bench_text(cui_ctx *ui, ui_bench_face face, const char *text, cui_rect r, cui_color ink) {
    if (r.w <= 0 || !text || !*text || !ink.a) return 0;
#ifdef __APPLE__
    float scale = cui_dpi_scale(ui);
    label *l = find_label(ui, face, text, r.w);
    if (l && scale > 0 && rasterize(ui, l, r.w, scale)) {
        float x = roundf(r.x * scale) - 1, y = roundf((r.y + r.h / 2) * scale - l->h / 2.0f);
        cui_rect dst = {x / scale, y / scale, l->w / scale, l->h / scale};
        cui_draw_image(ui, l->image, dst, (cui_rect){0, 0, 1, 1}, CUI_CORNERS(0), ink);
        return l->shown;
    }
#endif
    float size = face_size(face), lh = size * BENCH_LINE_HEIGHT;
    cui_font font = fallback_font(face);
    char fit[512];
    ui_fit_text(ui, font, size, text, r.w, false, fit, sizeof fit);
    float y0 = ui_line_top(ui, font, size, r.y + (r.h - lh) / 2, lh);
    cui_draw_text(ui, font, size, (cui_vec2){r.x, y0}, ink, fit, -1);
    return cui_measure_text(ui, font, size, fit, -1).width;
}
