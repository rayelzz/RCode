/* 只供工作台左栏使用。绘制、折叠、滚动和命中测试共用同一组逻辑尺寸。 */
#ifndef RCODE_BENCH_STYLE_H
#define RCODE_BENCH_STYLE_H
#include <cui/cui.h>

#define BENCH_TREE_ROW     26.0f
#define BENCH_INDENT       15.0f
#define BENCH_LINE_HEIGHT   1.45f
#define BENCH_ROW_RADIUS    7.0f
#define BENCH_TEXT_ALPHA    0.75f
#define BENCH_ICON         18.0f
#define BENCH_CHEVRON      12.0f
#define BENCH_ICON_GAP      5.0f
#define BENCH_FILE_ICON    16.0f
#define BENCH_FILE_GAP      6.0f
#define BENCH_SYMBOL       15.0f
#define BENCH_SYMBOL_GAP    8.0f
#define BENCH_TOOL_ICON    15.0f
#define BENCH_BUTTON_W     25.0f
#define BENCH_BUTTON_H     24.0f
#define BENCH_TOOL_GAP      1.0f
#define BENCH_TOOLS_W(n)   ((n) * (BENCH_BUTTON_W + BENCH_TOOL_GAP) - BENCH_TOOL_GAP)

typedef enum {
    BENCH_THREAD, BENCH_ENTRY, BENCH_TITLE, BENCH_NAME, BENCH_TIME, BENCH_BRANCH, BENCH_NUMBER, BENCH_FACE_COUNT
} ui_bench_face;

float ui_bench_width(cui_ctx *ui, ui_bench_face face, const char *text);
/* 在这一行中垂直居中，超宽在末尾省略。返回实际绘制的文字宽度。 */
float ui_bench_text(cui_ctx *ui, ui_bench_face face, const char *text, cui_rect row, cui_color color);
void ui_bench_text_release(cui_ctx *ui);
cui_color ui_bench_ink(bool selected, bool hovered, bool focused);
void ui_bench_band(cui_ctx *ui, cui_rect row, bool selected, bool hovered, bool focused);
cui_canvas_result ui_bench_item(cui_ctx *ui, const char *id, float height, cui_paint_fn paint, const void *data, size_t size);
#endif
