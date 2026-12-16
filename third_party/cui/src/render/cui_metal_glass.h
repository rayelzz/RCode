/* 每个可见区域由系统材质和一个透明前景组成。原窗口保留所有输入事件。
 * 使用同一条 Metal 命令缓冲，不在 CPU 上回读或复制背景。 */
#import <IOSurface/IOSurface.h>
#include "cui_glass_split.h"

@interface CUIMaterial : NSView
@property(nonatomic,strong) NSView *material;
@property(nonatomic,strong) NSView *foreground;
@property(nonatomic,strong) CALayer *ink;
@property(nonatomic,strong) NSMutableArray<id<MTLTexture>> *buffers;
@property(nonatomic,strong) id<MTLTexture> target;
@property(nonatomic,strong) NSMutableData *spans;
@property(nonatomic,assign) cui_color tint;
@end

@implementation CUIMaterial
- (NSView *)hitTest:(NSPoint)point { return nil; }
@end

static void cui__glass_trim(CUIMetalWindow *w, NSUInteger count) {
    while (w.glass.count > count) {
        [w.glass.lastObject removeFromSuperview];
        [w.glass removeLastObject];
    }
}

static void cui__glass_emit(void *ctx, int layer, cui_glass_span span) {
    CUIMetalWindow *w = (__bridge CUIMetalWindow *)ctx;
    NSMutableData *spans = layer ? w.glass[layer-1].spans : w.baseSpans;
    [spans appendBytes:&span length:sizeof span];
}

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
API_AVAILABLE(macos(26.0))
static CUIMaterial *cui__glass_new(CUIMetalWindow *w) {
    CUIMaterial *view = [[CUIMaterial alloc] initWithFrame:NSZeroRect];
    view.wantsLayer = YES;
    view.foreground = [[NSView alloc] initWithFrame:view.bounds];
    view.buffers = [NSMutableArray array];
    view.ink = [CALayer layer];
    view.ink.contentsGravity = w.layer.contentsGravity;
    NSMutableDictionary *actions = [w.layer.actions mutableCopy];
    actions[@"backgroundColor"] = actions[@"cornerRadius"] = [NSNull null];
    view.ink.actions = actions;
    view.foreground.layer = view.ink;
    view.foreground.wantsLayer = YES;
    view.spans = [NSMutableData data];
    [view addSubview:view.foreground];
    [w.glass addObject:view];
    return view;
}

/* 每个前景直接绘制到合成器可读的共享表面。已上屏或仍被系统引用的表面不能覆盖。 */
static id<MTLTexture> cui__glass_target(CUIMetalWindow *w, CUIMaterial *view, NSUInteger width, NSUInteger height) {
    id<MTLTexture> first = view.buffers.firstObject;
    if (first && (first.width != width || first.height != height)) [view.buffers removeAllObjects];
    for (id<MTLTexture> t in view.buffers) {
        if ((__bridge id)t.iosurface != view.ink.contents && !IOSurfaceIsInUse(t.iosurface)) return t;
    }
    IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{
        (id)kIOSurfaceWidth:@(width), (id)kIOSurfaceHeight:@(height),
        (id)kIOSurfaceBytesPerElement:@4, (id)kIOSurfacePixelFormat:@((uint32_t)'BGRA')
    });
    if (!surface) return nil;
    IOSurfaceSetValue(surface, kIOSurfaceColorSpace, (__bridge CFTypeRef)w.surfaceColorSpace);
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:w.layer.pixelFormat
                                                                                width:width height:height mipmapped:NO];
    d.storageMode = w.device.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
    d.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [w.device newTextureWithDescriptor:d iosurface:surface plane:0];
    CFRelease(surface);
    if (target) {
        if (view.buffers.count >= 3) [view.buffers removeObjectAtIndex:0];
        [view.buffers addObject:target];
    }
    return target;
}
#endif

/* 按绘制顺序复用视图。卷出滚动区的部分只裁切容器，圆角跟着原控件走。
 * 任意一层取不到纹理时整帧退回普通绘制，以免残留旧文字或缺掉整片内容。 */
static bool cui__glass_prepare(CUIMetalWindow *w, const cui_draw_data *dd) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        if (!w.window.contentView || w.layer.contentsScale <= 0 ||
            NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency) return false;
        for (int i=0; i<dd->glass_count; ++i) {
            const cui_glass_region *g = &dd->glass[i];
            cui_glass_clip a = cui__glass_rect(g->visible);
            int width = a.right-a.left, height = a.bottom-a.top;
            if (width <= 0 || height <= 0 || a.left < 0 || a.top < 0 || a.right > dd->width_px || a.bottom > dd->height_px) return false;
            CUIMaterial *view = (NSUInteger)i < w.glass.count ? w.glass[i] : cui__glass_new(w);
            view.target = cui__glass_target(w, view, width, height);
            if (!view.target) return false;
            view.spans.length = 0;
        }
        w.baseSpans.length = 0;
        cui__glass_split(dd, cui__glass_emit, (__bridge void *)w);
        return true;
    }
#endif
    return false;
}

/* 等到所有纹理都已就绪，才改变当前窗口中任何一层的位置和内容。 */
static void cui__glass_publish(CUIMetalWindow *w, const cui_draw_data *dd) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSView *host = w.window.contentView;
        CGFloat s = w.layer.contentsScale;
        cui__glass_trim(w, dd->glass_count);
        for (int i=0; i<dd->glass_count; ++i) {
            const cui_glass_region *g = &dd->glass[i];
            cui_glass_clip a = cui__glass_rect(g->visible), full = cui__glass_rect(g->bounds);
            int width = a.right-a.left, height = a.bottom-a.top;
            CUIMaterial *view = w.glass[i];
            NSRect frame = NSMakeRect(a.left/s, host.isFlipped ? a.top/s : NSHeight(host.bounds)-a.bottom/s, width/s, height/s);
            NSAppearanceName appearance = g->dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
            /* 系统会给已有玻璃的外观变化添加独立渐变。只换材质，保留前景、裁切和纹理池。 */
            BOOL replace = ![view.material.appearance.name isEqualToString:appearance];
            if (replace) {
                [view.material removeFromSuperview];
                view.material = [[NSGlassEffectView alloc] initWithFrame:view.bounds];
                view.material.appearance = [NSAppearance appearanceNamed:appearance];
                view.material.wantsLayer = YES;
                [view addSubview:view.material positioned:NSWindowBelow relativeTo:view.foreground];
            }
            if (!NSEqualRects(view.frame,frame)) {
                view.frame = frame;
                view.foreground.frame = view.bounds;
            }
            NSGlassEffectView *material = (NSGlassEffectView *)view.material;
            NSRect surface = NSMakeRect((full.left-a.left)/s, (a.bottom-full.bottom)/s,
                                        (full.right-full.left)/s, (full.bottom-full.top)/s);
            if (!NSEqualRects(material.frame,surface)) material.frame = surface;
            /* 相邻工具栏与列表不向其他面板投影，只有独立浮层保留外部阴影。 */
            BOOL cropped = !NSEqualRects(surface, view.bounds);
            BOOL clipped = !g->raised || cropped;
            if (view.layer.masksToBounds != clipped) view.layer.masksToBounds = clipped;
            /* 前景顶点已经带有动画透明度，只让材质和选中色跟随它，文字不二次变淡。 */
            if (material.alphaValue != g->opacity) material.alphaValue = g->opacity;
            if (material.cornerRadius != g->radius/s) material.cornerRadius = g->radius/s;
            /* 遮罩跟随原始圆角，不能把投影截在可见区域的四个直角里。 */
            if (material.layer.masksToBounds != clipped) material.layer.masksToBounds = clipped;
            if (material.layer.cornerRadius != material.cornerRadius) material.layer.cornerRadius = material.cornerRadius;
            cui_color c = g->tint, old = view.tint;
            c.a = (uint8_t)roundf(c.a * g->opacity);
            if (replace || memcmp(&old,&c,sizeof c)) {
                NSColor *color = c.a ? [NSColor colorWithSRGBRed:c.r/255.0 green:c.g/255.0 blue:c.b/255.0 alpha:c.a/255.0] : nil;
                material.tintColor = color;
                /* 系统会淡化非活动窗口的色调，仍要能辨认当前会话与选项。 */
                view.ink.backgroundColor = color.CGColor;
                view.tint = c;
            }
            /* 着色层只有可见区域那么大。滚动裁掉一半时，不能在切口再画一对圆角。 */
            BOOL partial = cropped && c.a && g->radius > 0;
            CGFloat radius = partial ? 0 : material.cornerRadius;
            if (view.ink.cornerRadius != radius) view.ink.cornerRadius = radius;
            if (partial) {
                CALayer *mask = view.ink.mask;
                if (!mask) {
                    mask = [CALayer layer];
                    mask.backgroundColor = NSColor.blackColor.CGColor;
                    view.ink.mask = mask;
                }
                mask.frame = surface;
                mask.cornerRadius = material.cornerRadius;
            } else if (view.ink.mask) view.ink.mask = nil;
            if (view.ink.contentsScale != s) view.ink.contentsScale = s;
            view.ink.contents = (__bridge id)view.target.iosurface;
            view.target = nil;
            if (!view.superview) [host addSubview:view];
        }
    }
#endif
}
