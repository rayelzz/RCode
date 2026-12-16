/* 真正的屏幕合成回归。只检查本进程窗口里的色块，不保存屏幕数据。
 * 开关和卡片交替占据同一个玻璃层，任一层沿用上一帧坐标或纹理都会读到错误的颜色。 */
#import <AppKit/AppKit.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <unistd.h>
#include <cui/cui.h>
#include <cui/cui_render.h>

enum { W = 720, H = 460 };
static int marker(const uint8_t *pixels, size_t pitch, int x, int y) {
    const uint8_t *p = pixels + pitch * y + 4 * x;
    return p[2] > p[1]+60 ? 1 : p[1] > p[2]+60 ? 2 : 0;
}

/* 复现前台窗口的玻璃高光与投影，测试窗口仍在后台，不抢焦点。 */
@interface GlassTestWindow : NSWindow
@end
@implementation GlassTestWindow
- (BOOL)hasKeyAppearance { return YES; }
@end

@interface GlassProbe : NSObject <SCStreamOutput>
@property int last, changes, frames, mixed, flashes;
@property int lastTheme, switches, stale, corners, cut;
@end
@implementation GlassProbe
- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type {
    if (type != SCStreamOutputTypeScreen || !CMSampleBufferIsValid(sample)) return;
    NSArray *info = (__bridge NSArray *)CMSampleBufferGetSampleAttachmentsArray(sample, false);
    if ([info.firstObject[SCStreamFrameInfoStatus] intValue] != SCFrameStatusComplete) return;
    CVPixelBufferRef im = CMSampleBufferGetImageBuffer(sample);
    if (!im || CVPixelBufferGetWidth(im) != W || CVPixelBufferGetHeight(im) != H) return;
    if (CVPixelBufferLockBaseAddress(im, kCVPixelBufferLock_ReadOnly)) return;
    const uint8_t *p = CVPixelBufferGetBaseAddress(im);
    size_t stride = CVPixelBufferGetBytesPerRow(im);
    /* 蓝标记表示主题场景。在同一张系统画面里比对窗口、卡片、胶囊与输入框。 */
    const uint8_t *tag = p + 20*stride + 20*4;
    if (tag[0] > tag[2]+100 && tag[0] > tag[1]+80) {
        int mode = p[50*stride + 22*4+1] > 128 ? 1 : 2;
        if (_lastTheme && mode != _lastTheme) _switches++;
        self.lastTheme = mode;
        const int mid[] = {110,280,365}, top[] = {80,267,338};
        for (int i = 0; i < 3; i++) {
            if ((p[mid[i]*stride + 200*4+1] > 128) != (mode == 1)) { _stale++; break; }
        }
        /* 圆角之外应与旁边底色一致，截断的矩形阴影会留下深色方块。 */
        for (int i = 0; i < 3; i++) {
            const uint8_t *row = p + (top[i]+1)*stride;
            if (abs(row[101*4+1] - row[96*4+1]) > 2) { _corners++; break; }
        }
        /* 两颗胶囊同样着色。第二颗收起上半部后，下半部不应多出圆角。 */
        const uint8_t *edge = p + 281*stride;
        if (abs(edge[104*4+1] - edge[494*4+1]) > 4) _cut++;
        CVPixelBufferUnlockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
        return;
    }
    int root = marker(p, stride, 20, 20);
    int last = root == 1 ? marker(p, stride, 228, 260) : marker(p, stride, 608, 149);
    if (!root || marker(p, stride, 71, 51) != root || marker(p, stride, 123, 106) != root ||
        marker(p, stride, 358, 290) != root || last != root) _mixed++;
    if (root && _last && root != _last) _changes++;
    self.last = root;
    _frames++;
    /* 正常开关的白色圆点只占 19×19。错位时它会被放大到几百像素。 */
    int white = 0;
    for (int y = 135; y < 415; y += 4) for (int x = 110; x < 682; x += 4) {
        const uint8_t *c = p + stride*y + 4*x;
        if (c[0] > 180 && c[1] > 180 && c[2] > 180) white++;
    }
    if (white > 100) _flashes++;
    CVPixelBufferUnlockBaseAddress(im, kCVPixelBufferLock_ReadOnly);
}
@end

static void pump(double seconds) {
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (end.timeIntervalSinceNow > 0) @autoreleasepool {
        NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:end inMode:NSDefaultRunLoopMode dequeue:YES];
        if (e) [NSApp sendEvent:e];
        [NSApp updateWindows];
    }
}

static void waitCapture(dispatch_semaphore_t signal) {
    for (int i = 0; i < 500; ++i) {
        if (!dispatch_semaphore_wait(signal, DISPATCH_TIME_NOW)) return;
        pump(.01);
    }
    fprintf(stderr, "等待系统取样超时\n");
    exit(2);
}

static void theme(cui_theme *t, cui_theme_mode mode, cui_accent accent, void *user) { t->glass_controls = true; }

static void draw(cui_ctx *ui, cui_gpu_renderer *gpu, int page, bool capture) {
    cui_color dark = {25,26,32,255}, white = {250,250,250,255}, blue = {12,104,250,255};
    cui_color stamp = page ? (cui_color){235,40,35,255} : (cui_color){32,210,74,255};
    cui_begin_frame(ui, 1./60);
    cui_draw_rect(ui, (cui_rect){0,0,W,H}, CUI_CORNERS(0), dark);
    cui_draw_rect(ui, (cui_rect){10,10,22,22}, CUI_CORNERS(0), stamp);
    cui_draw_glass(ui, (cui_rect){50,10,640,440}, 18, dark, (cui_color){0});
    cui_draw_rect(ui, (cui_rect){60,40,22,22}, CUI_CORNERS(0), stamp);
    cui_draw_glass(ui, (cui_rect){104,90,584,page ? 88 : 115}, 12, dark, (cui_color){0});
    cui_draw_rect(ui, (cui_rect){112,95,22,22}, CUI_CORNERS(0), stamp);
    if (page) {
        cui_draw_glass(ui, (cui_rect){104,190,584,230}, 12, dark, (cui_color){0});
        cui_draw_rect(ui, (cui_rect){224,256,8,8}, CUI_CORNERS(0), stamp);
        cui_draw_glass(ui, (cui_rect){310,270,160,60}, 10, dark, (cui_color){0});
    } else {
        cui_draw_glass(ui, (cui_rect){600,141,38,23}, 11, dark, blue);
        cui_draw_rect(ui, (cui_rect){616,143,19,19}, CUI_CORNERS(9), white);
        cui_draw_rect(ui, (cui_rect){604,145,8,8}, CUI_CORNERS(0), stamp);
    }
    /* 这一标记在两个页面分别落在新弹层、底层卡片上。 */
    cui_draw_rect(ui, (cui_rect){354,286,8,8}, CUI_CORNERS(0), stamp);
    cui_end_frame(ui);
    const cui_draw_data *dd = cui_get_draw_data(ui);
    if (!capture) cui_gpu_render(gpu, dd);
    else {
        void *pixels = malloc((size_t)dd->width_px * dd->height_px * 4);
        if (!pixels || !cui_gpu_render_capture(gpu, dd, pixels)) exit(3);
        free(pixels);
    }
}

static bool appearance(cui_ctx *ui, cui_gpu_renderer *gpu, bool light) {
    cui_set_theme(ui, light ? CUI_THEME_LIGHT : CUI_THEME_DARK);
    bool ready = (cui_theme_get(ui)->colors[CUI_TOKEN_BACKGROUND].g > 128) == light;
    cui_begin_frame(ui, 1./60);
    cui_color bg = light ? (cui_color){229,230,232,255} : (cui_color){19,20,22,255};
    cui_draw_rect(ui, (cui_rect){0,0,W,H}, CUI_CORNERS(0), bg);
    cui_draw_rect(ui, (cui_rect){10,10,22,22}, CUI_CORNERS(0), (cui_color){12,104,250,255});
    cui_draw_glass(ui, (cui_rect){50,24,620,410}, 22, bg, (cui_color){0});
    cui_draw_glass(ui, (cui_rect){100,80,520,152}, 20, bg, (cui_color){0});
    cui_color tint = {40,45,58,20};
    cui_draw_glass(ui, (cui_rect){100,267,345,28}, 14, bg, tint);
    cui_push_clip(ui, (cui_rect){480,281,150,40});
    cui_draw_glass(ui, (cui_rect){490,267,130,28}, 14, bg, tint);
    cui_pop_clip(ui);
    cui_draw_glass(ui, (cui_rect){100,338,520,68}, 24, bg, (cui_color){0});
    cui_end_frame(ui);
    cui_gpu_render(gpu, cui_get_draw_data(ui));
    return ready;
}

int main(void) {
    @autoreleasepool {
        if (@available(macOS 26.0, *)) {} else return 77;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        if (!CGPreflightScreenCaptureAccess() || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency) {
            fprintf(stderr, "需要已有屏幕录制权限且允许透明效果，跳过本次测试。\n");
            return 77;
        }
        NSWindow *win = [[GlassTestWindow alloc] initWithContentRect:NSMakeRect(50,50,W,H) styleMask:NSWindowStyleMaskBorderless
                                                     backing:NSBackingStoreBuffered defer:NO];
        win.ignoresMouseEvents = YES;
        win.animationBehavior = NSWindowAnimationBehaviorNone;
        cui_gpu_renderer *gpu = cui_gpu_create((__bridge void *)win, true);
        if (!gpu) return 2;
        cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_gpu_iface(gpu), .theme = CUI_THEME_DARK });
        cui_set_theme_builder(ui, theme, NULL);
        cui_set_viewport(ui, W, H, win.backingScaleFactor);
        [win orderBack:nil];
        draw(ui, gpu, 0, false);
        pump(.2);
        NSInteger windowID = win.windowNumber;
        dispatch_semaphore_t ready = dispatch_semaphore_create(0);
        __block SCWindow *item = nil;
        [SCShareableContent getShareableContentExcludingDesktopWindows:YES onScreenWindowsOnly:YES
            completionHandler:^(SCShareableContent *content, NSError *error) {
                for (SCWindow *w in content.windows)
                    if (w.windowID == windowID && w.owningApplication.processID == getpid()) item = w;
                dispatch_semaphore_signal(ready);
            }];
        waitCapture(ready);
        if (!item) return 2;
        SCContentFilter *filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:item];
        SCStreamConfiguration *cfg = [SCStreamConfiguration new];
        cfg.width = W; cfg.height = H; cfg.showsCursor = NO; cfg.ignoreShadowsSingleWindow = YES;
        cfg.minimumFrameInterval = CMTimeMake(1,120); cfg.pixelFormat = kCVPixelFormatType_32BGRA;
        SCStream *stream = [[SCStream alloc] initWithFilter:filter configuration:cfg delegate:nil];
        GlassProbe *probe = [GlassProbe new];
        dispatch_queue_t queue = dispatch_queue_create("test.glass", DISPATCH_QUEUE_SERIAL);
        if (![stream addStreamOutput:probe type:SCStreamOutputTypeScreen sampleHandlerQueue:queue error:NULL]) return 2;
        [stream startCaptureWithCompletionHandler:^(NSError *e) { if (e) exit(2); dispatch_semaphore_signal(ready); }];
        waitCapture(ready);
        int lost = 0;
        for (int i = 0; i < 172; ++i) @autoreleasepool {
            bool glass = i%13 != 7;
            cui_theme_get(ui)->glass_controls = glass;
            draw(ui, gpu, i%2, i%23 == 5);
            if (win.contentView.subviews.count != (glass ? 3 + i%2 : 0)) lost++;
            pump(.018 + (i%7)*.0021);
            /* 后台录屏可能限帧，给合成器机会取到当前帧，避免连续两次翻转被合并。 */
            for (int j = 0; j < 14 && probe.last != (i%2 ? 1 : 2); j++) pump(.008);
        }
        int late = 0;
        cui_theme_get(ui)->glass_controls = true;
        for (int i = 0; i < 10; ++i) @autoreleasepool {
            if (!appearance(ui, gpu, i%2 != 0)) late++;
            if (win.contentView.subviews.count != 5) lost++;
            for (int j = 0; j < 12; ++j) pump(.018);
            for (int j = 0; j < 20 && probe.lastTheme != (i%2 ? 1 : 2); j++) pump(.012);
        }
        [stream stopCaptureWithCompletionHandler:^(NSError *e) { dispatch_semaphore_signal(ready); }];
        waitCapture(ready);
        dispatch_sync(queue, ^{});
        [win orderOut:nil];
        cui_destroy(ui);
        cui_gpu_destroy(gpu);
        printf("有效帧 %d，切换 %d，错层 %d，闪白 %d，底板缺失 %d\n",
               probe.frames, probe.changes, probe.mixed, probe.flashes, lost);
        printf("主题切换 %d，材质滞后 %d，配色滞后 %d，圆角残影 %d，裁切异常 %d\n",
               probe.switches, probe.stale, late, probe.corners, probe.cut);
        return probe.changes < 100 || probe.mixed || probe.flashes || lost ||
               probe.switches < 7 || probe.stale || late || probe.corners || probe.cut;
    }
}
