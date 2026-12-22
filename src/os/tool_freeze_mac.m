/* 只在截图面板内存中保留原始屏幕，导出时只传选区。 */
#import <Cocoa/Cocoa.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "os/tool_markup.h"
#include <unistd.h>

static NSArray<NSValue *> *visibleWindows;
static CGDirectDisplayID displayID;

bool yc_shot_window(float x,float y,float *rect) {
    for (NSValue *value in visibleWindows) {
        NSRect frame=value.rectValue;
        if (NSPointInRect(NSMakePoint(x,y),frame)) {
            rect[0]=frame.origin.x; rect[1]=frame.origin.y;
            rect[2]=frame.size.width; rect[3]=frame.size.height;
            return true;
        }
    }
    return false;
}

static uint8_t *bitmap(CGImageRef image,int *width,int *height) {
    size_t w=CGImageGetWidth(image),h=CGImageGetHeight(image);
    if (!w || !h || w*h>32u*1024*1024-1) return NULL;
    uint8_t *data=malloc(w*h*4);
    if (!data) return NULL;
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context=CGBitmapContextCreate(data,w,h,8,w*4,space,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!context) { free(data); return NULL; }
    CGContextDrawImage(context,CGRectMake(0,0,w,h),image);
    CGContextRelease(context);
    *width=(int)w; *height=(int)h;
    return data;
}
static void windowList(CGRect frame,NSArray<SCWindow *> *windows) {
    NSMutableDictionary *byID=[NSMutableDictionary dictionary];
    for (SCWindow *candidate in windows) {
        if (candidate.windowLayer!=0 || candidate.owningApplication.processID==getpid()) continue;
        CGRect area=CGRectIntersection(frame,candidate.frame);
        if (CGRectIsEmpty(area) || area.size.width<24 || area.size.height<24) continue;
        byID[@(candidate.windowID)]=[NSValue valueWithRect:CGRectOffset(area,-frame.origin.x,-frame.origin.y)];
    }
    CFArrayRef order=CGWindowListCreate(kCGWindowListOptionOnScreenOnly,kCGNullWindowID);
    NSMutableArray *list=[NSMutableArray array];
    for (CFIndex i=0;order && i<CFArrayGetCount(order);i++) {
        NSNumber *key=@((CGWindowID)(uintptr_t)CFArrayGetValueAtIndex(order,i));
        if (byID[key]) [list addObject:byID[key]];
    }
    if (order) CFRelease(order);
    visibleWindows=list;
}

bool yc_shot_native(void) {
    if (@available(macOS 14.0,*)) return true;
    return false;
}

static uint8_t *freezeScreen(void *window,bool next,bool primary,int *width,int *height,NSRect region) {
    @autoreleasepool {
        NSWindow *panel=(__bridge NSWindow *)window;
        if (!panel || (!CGPreflightScreenCaptureAccess() && !CGRequestScreenCaptureAccess())) return NULL;
        NSArray<NSScreen *> *screens=NSScreen.screens;
        NSScreen *screen=screens.firstObject;
        for (NSUInteger i=0;!primary && i<screens.count;i++) {
            if (next && [screens[i].deviceDescription[@"NSScreenNumber"] unsignedIntValue]==displayID) {
                screen=screens[(i+1)%screens.count]; break;
            }
            if (!next && NSPointInRect(NSEvent.mouseLocation,screens[i].frame)) screen=screens[i];
        }
        if (!screen) return NULL;
        displayID=[screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
        CGDirectDisplayID chosen=displayID;
        CGFloat scale=screen.backingScaleFactor;
        NSRect bounds=NSIsEmptyRect(region) ? screen.frame : NSIntersectionRect(screen.frame,region);
        if (NSIsEmptyRect(bounds)) return NULL;
        CGRect area=CGRectMake(NSMinX(bounds)-NSMinX(screen.frame),NSMaxY(screen.frame)-NSMaxY(bounds),NSWidth(bounds),NSHeight(bounds));
        [panel orderOut:nil];
        NSInteger number=panel.windowNumber;
        dispatch_semaphore_t ready=dispatch_semaphore_create(0);
        __block id result=nil;
        __block SCShareableContent *content=nil;
        [SCShareableContent getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:YES completionHandler:^(SCShareableContent *snapshot,NSError *error) {
            content=snapshot;
            SCDisplay *target=nil;
            for (SCDisplay *s in snapshot.displays) if (s.displayID==chosen) target=s;
            if (!target) {
                NSLog(@"截图未获取到显示器，错误码 %ld",(long)error.code);
                dispatch_semaphore_signal(ready); return;
            }
            NSMutableArray *items=[NSMutableArray array];
            SCContentFilter *filter;
            if (!NSIsEmptyRect(region)) {
                /* 区域测试只采集测试进程生成的色块，忽略其他窗口及虚拟屏的覆盖层。 */
                for (SCWindow *w in snapshot.windows) if (w.owningApplication.processID==getpid() &&
                    CGRectIntersectsRect(w.frame,target.frame)) [items addObject:w];
                filter=[[SCContentFilter alloc] initWithDisplay:target includingWindows:items];
            } else {
                for (SCWindow *w in snapshot.windows) if (w.windowID==number) [items addObject:w];
                filter=[[SCContentFilter alloc] initWithDisplay:target excludingWindows:items];
            }
            SCStreamConfiguration *cfg=[SCStreamConfiguration new];
            cfg.sourceRect=area;
            cfg.width=(size_t)round(area.size.width*scale);
            cfg.height=(size_t)round(area.size.height*scale);
            cfg.showsCursor=NO;
            if (@available(macOS 14.0,*)) {
                [SCScreenshotManager captureImageWithFilter:filter configuration:cfg completionHandler:^(CGImageRef image,NSError *failure) {
                    if (image) result=(__bridge id)image;
                    else NSLog(@"冻结画面失败，错误码 %ld",(long)failure.code);
                    dispatch_semaphore_signal(ready);
                }];
            } else {
                dispatch_semaphore_signal(ready);
            }
        }];
        if (dispatch_semaphore_wait(ready,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC)) || !result) return NULL;
        uint8_t *data=bitmap((__bridge CGImageRef)result,width,height);
        if (!data) return NULL;
        windowList(CGDisplayBounds(displayID),content.windows);
        panel.contentMinSize=NSMakeSize(1,1);
        panel.contentMaxSize=NSMakeSize(100000,100000);
        panel.styleMask=NSWindowStyleMaskTitled|NSWindowStyleMaskNonactivatingPanel|NSWindowStyleMaskFullSizeContentView;
        panel.titleVisibility=NSWindowTitleHidden;
        panel.titlebarAppearsTransparent=YES;
        panel.level=NSStatusWindowLevel+1;
        panel.hasShadow=NO;
        [panel setFrame:bounds display:NO];      /* 层级高于菜单栏，CUI 的面板才不会被挪到菜单栏下面 */
        [panel makeFirstResponder:panel.contentView];
        [panel makeKeyAndOrderFront:nil];
        /* 截图后系统的 ReplayKit 会把“可调整大小”加回来，三个按钮随之重建，逐个隐藏没有用，所以隐藏整条标题栏 */
        for (NSView *bar in panel.contentView.superview.subviews)
            if ([NSStringFromClass(bar.class) hasSuffix:@"TitlebarContainerView"]) bar.hidden=YES;
        return data;
    }
}
uint8_t *yc_shot_freeze(void *window,bool next,bool primary,int *width,int *height) {
    return freezeScreen(window,next,primary,width,height,NSZeroRect);
}
