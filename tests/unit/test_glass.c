/* 验证实际布局给渲染器的边界。绘制过程不得改动输入框的文本或坐标。 */
#include "ui/ui_internal.h"
#include "unit.h"
#include "../../third_party/cui/src/render/cui_glass_split.h"
#include <string.h>

static cui_glass_region composer(cui_ctx *ui, char draft[128], bool menu, bool begin) {
    cui_begin_frame(ui, 1.0f / 60);
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .pad_x = 40, .pad_top = 210) {
        cui_chat_composer(ui, "test-composer", draft, 128, .radius = UI_RADIUS_COMPOSER, .focus = !menu && begin);
        if (menu && begin) cui_popover_toggle(ui, "models");
        if (!menu) cui_popover_close(ui, "models");
        if (cui_popover_begin(ui, "models", &(cui_popover_opts){ .width = 240, .placement = CUI_PLACE_TOP_START })) {
            cui_text(ui, "Model");
            cui_popover_end(ui);
        }
    }
    cui_end_frame(ui);
    const cui_draw_data *frame = cui_get_draw_data(ui);
    return frame->glass_count ? frame->glass[frame->glass_count-1] : (cui_glass_region){0};
}

/* 两块交叠玻璃与窗口共用一批顶点。记录每段每个像素落到了哪一层。
 * 坐标为局部纹理坐标，若同一个像素提交两次则视为重影。 */
typedef struct {
    const cui_glass_region *glass;
    unsigned char hits[5][8][10];
    bool invalid;
} layers;

static void trace_span(void *ctx, int layer, cui_glass_span span) {
    layers *out = ctx;
    cui_glass_clip a = layer ? cui__glass_rect(out->glass[layer-1].visible) : (cui_glass_clip){0,0,10,8};
    cui_glass_clip c = span.clip;
    if (c.left < 0 || c.top < 0 || c.right > a.right-a.left || c.bottom > a.bottom-a.top ||
        span.end > 30 || span.first % 6 || span.end % 6) { out->invalid = true; return; }
    for (uint32_t i=span.first/6; i<span.end/6; i++)
        for (int y=c.top; y<c.bottom; y++)
            for (int x=c.left; x<c.right; x++) {
                unsigned char *v = &out->hits[i][y+a.top][x+a.left];
                if (*v) out->invalid = true;
                *v = (unsigned char)(layer+1);
            }
}

static void overlap(void) {
    cui_vertex v[] = {{.x=0,.y=0},{.x=10,.y=0},{.x=10,.y=8},{.x=0,.y=8}};
    uint32_t idx[30];
    for (int i=0; i<30; ++i) idx[i] = (uint32_t[]){0,1,2,0,2,3}[i%6];
    cui_draw_cmd cmds[] = {{.clip={0,0,10,8}, .index_count=9}, {.clip={0,0,10,8}, .index_offset=9, .index_count=21}};
    cui_glass_region glass[] = {{.visible={1,1,6,6},.first=6,.end=12}, {.visible={4,0,5,5},.first=18,.end=24}};
    cui_draw_data dd = {.vertices=v, .indices=idx, .commands=cmds, .command_count=2, .glass=glass, .glass_count=2};
    layers out = {.glass=glass};
    cui__glass_split(&dd, trace_span, &out);
    bool ok = !out.invalid;
    for (int y=0; y<8; y++) for (int x=0; x<10; x++) {
        int lower = x>=1 && x<7 && y>=1 && y<7 ? 2 : 1;
        int top = x>=4 && x<9 && y<5 ? 3 : lower;
        ok &= out.hits[0][y][x] == 1 && !out.hits[1][y][x] && out.hits[2][y][x] == lower &&
              !out.hits[3][y][x] && out.hits[4][y][x] == top;
    }
    CHECK(ok);
}

void test_glass(void) {
    overlap();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .theme = CUI_THEME_DARK });
    cui_set_viewport(ui, 720, 480, 2);
    ui_look_install(ui);
    char draft[128] = "draft";
    cui_glass_region first = composer(ui, draft, false, true);
    CHECK(first.dark && first.radius == 2 * UI_RADIUS_COMPOSER);
    CHECK(first.bounds.x == 80 && first.bounds.y == 420 && first.bounds.w == 1280);
    CHECK(first.first < first.end && first.end < (uint32_t)cui_get_draw_data(ui)->index_count);
    cui_input_preedit(ui, "输入", 2);
    cui_glass_region current = composer(ui, draft, false, false);
    CHECK(!strcmp(draft, "draft") && current.bounds.x == first.bounds.x);
    cui_input_preedit(ui, "", 0);
    bool fading = false;
    for (int i = 0; i < 40; ++i) {
        current = composer(ui, draft, true, i == 0);
        if (cui_get_draw_data(ui)->glass_count == 2 && current.opacity > 0 && current.opacity < 1) fading = true;
    }
    CHECK(fading);
    CHECK(current.bounds.w == 480 && current.bounds.y < first.bounds.y);
    const cui_draw_data *dd = cui_get_draw_data(ui);
    CHECK(dd->glass_count == 2 && dd->glass[0].bounds.y == first.bounds.y && dd->glass[0].end <= dd->glass[1].first);
    for (int i = 0; i < 40; ++i) current = composer(ui, draft, false, false);
    CHECK(current.bounds.w == first.bounds.w && current.radius == first.radius);
    cui_begin_frame(ui, 1.0f / 60);
    cui_end_frame(ui);
    CHECK(!cui_get_draw_data(ui)->glass_count);
    cui_begin_frame(ui, 1.0f/60);
    cui_column(ui, .width = CUI_PX(260), .height = CUI_PX(60), .glass = true, .clip = true) {
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(40), .glass = true) { cui_text(ui, "Header"); }
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(40), .glass = true) { cui_text(ui, "Clip"); }
    }
    cui_end_frame(ui);
    dd = cui_get_draw_data(ui);
    CHECK(dd->glass_count == 3 && dd->glass[0].first == dd->glass[0].end &&
          dd->glass[2].visible.h == 40 && dd->glass[2].bounds.h == 80);
    /* 非默认主题继续使用用户选择的底色，保留完整的命令供软件后端绘制。 */
    const char *json = "{\"id\":\"test-glass-custom\",\"base\":\"night\",\"card\":\"#183040\"}";
    yc_theme_tokens custom;
    CHECK(yc_theme_parse(json, strlen(json), &custom, NULL, 0) && yc_theme_add(&custom));
    ui_look_choose(ui, "test-glass-custom", NULL, NULL);
    current = composer(ui, draft, false, false);
    CHECK(!current.end && yc_argb(ui_pal()->editor_bg) == 0xff183040u);
    CHECK(cui_get_draw_data(ui)->index_count > 0);
    /* 换用一对主题时保留原生玻璃，并取当前模式的强调色。 */
    const uint32_t colors[] = {0xfff7fa, 0x1c0f17, 0xbe365b, 0xef82af};
    const uint32_t *pair[] = {colors, colors};
    ui_look_choose(ui, NULL, NULL, pair);
    CHECK(cui_theme_get(ui)->glass_controls && yc_argb(ui_pal()->accent) == 0xffef82af);
    cui_set_theme(ui, CUI_THEME_LIGHT);
    CHECK(cui_theme_get(ui)->glass_controls && yc_argb(ui_pal()->accent) == 0xffbe365b);
    ui_look_choose(ui, NULL, NULL, NULL);
    yc_theme_clear_added();
    cui_destroy(ui);
}
