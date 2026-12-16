/* 根据底板出现的顺序，把每个像素送往唯一一层。0 为窗口，i+1 为第 i 块
 * 玻璃的前景。后出现的浮层能折射下面已经画好的内容，无需读回屏幕。 */
#ifndef CUI_GLASS_SPLIT_H
#define CUI_GLASS_SPLIT_H
#include <math.h>
#include <stdint.h>

typedef struct { int left, top, right, bottom; } cui_glass_clip;
typedef struct {
    cui_glass_clip clip;
    uint32_t first, end;
    cui_texture texture;
} cui_glass_span;
typedef void (*cui_glass_emit)(void *ctx, int layer, cui_glass_span span);

static cui_glass_clip cui__glass_rect(cui_rect r) {
    return (cui_glass_clip){ (int)roundf(r.x), (int)roundf(r.y), (int)roundf(r.x+r.w), (int)roundf(r.y+r.h) };
}

static cui_glass_clip cui__glass_intersect(cui_glass_clip a, cui_glass_clip b) {
    return (cui_glass_clip){ a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
                            a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom };
}

/* 只切被遮住的部分。完整落在一块玻璃内的字形、图标通常只需一次绘制。 */
static void cui__glass_route(const cui_glass_region *glass, int count, cui_glass_span span, cui_glass_emit emit, void *ctx) {
    cui_glass_clip c = span.clip;
    while (count > 0) {
        cui_glass_clip a = cui__glass_rect(glass[--count].visible);
        cui_glass_clip v = cui__glass_intersect(c, a);
        if (v.right <= v.left || v.bottom <= v.top) continue;
        span.clip = (cui_glass_clip){ v.left-a.left, v.top-a.top, v.right-a.left, v.bottom-a.top };
        emit(ctx, count+1, span);
        cui_glass_clip rest[] = { {c.left,c.top,c.right,v.top}, {c.left,v.bottom,c.right,c.bottom},
                                  {c.left,v.top,v.left,v.bottom}, {v.right,v.top,c.right,v.bottom} };
        for (int k=0;k<4;k++) {
            span.clip = rest[k];
            if (rest[k].left < rest[k].right && rest[k].top < rest[k].bottom)
                cui__glass_route(glass, count, span, emit, ctx);
        }
        return;
    }
    emit(ctx, 0, span);
}

/* 同一批纹理可能合并了多个控件，甚至跨过没有底色的透明工具栏。
 * 先按索引分段，再用实际顶点范围收窄裁剪，避免每个字都重复提交到所有面板。 */
static void cui__glass_split(const cui_draw_data *dd, cui_glass_emit emit, void *ctx) {
    int active = 0;
    uint32_t skip = 0;
    for (int i=0; i<dd->command_count; ++i) {
        const cui_draw_cmd *cmd = &dd->commands[i];
        uint32_t start = cmd->index_offset, end = start + cmd->index_count;
        cui_glass_clip clip = cui__glass_rect(cmd->clip);
        while (start < end) {
            if (start < skip) { start = skip; continue; }
            const cui_glass_region *next = active < dd->glass_count ? dd->glass + active : NULL;
            if (next && start >= next->first) { skip = next->end; ++active; continue; }
            uint32_t stop = next && next->first < end ? next->first : end;
            cui_glass_clip box = clip;
            if (active) {
                const cui_vertex *first = &dd->vertices[dd->indices[start]];
                float l=first->x, t=first->y, r=l, b=t;
                for (uint32_t j=start+1; j<stop; ++j) {
                    const cui_vertex *v = &dd->vertices[dd->indices[j]];
                    if (v->x < l) l = v->x;
                    if (v->x > r) r = v->x;
                    if (v->y < t) t = v->y;
                    if (v->y > b) b = v->y;
                }
                box = cui__glass_intersect(clip, (cui_glass_clip){(int)floorf(l),(int)floorf(t),(int)ceilf(r),(int)ceilf(b)});
            }
            if (box.left < box.right && box.top < box.bottom)
                cui__glass_route(dd->glass, active, (cui_glass_span){box,start,stop,cmd->texture}, emit, ctx);
            start = stop;
        }
    }
}
#endif
