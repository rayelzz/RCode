/* 仅在后台还有人需要处理的请求时，创建一个不抢焦点的角落按钮。 */
#import <Cocoa/Cocoa.h>
#include "os/winter_mac.h"
#include "os/wake.h"

static int64_t clicked_thread;
static int clicked_seq;

/* 角落提醒的静态小头像。只在提示内容改变时创建一次。 */
static NSImage *portrait(void) {
    return [NSImage imageWithSize:NSMakeSize(56, 56)
                          flipped:YES
                   drawingHandler:^BOOL(NSRect bounds) {
                     (void)bounds;
                     void (^pill)(unsigned, CGFloat, CGFloat, CGFloat, CGFloat) = ^(unsigned color, CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
                       [[NSColor colorWithSRGBRed:(color >> 16) / 255. green:((color >> 8) & 255) / 255. blue:(color & 255) / 255.
                                            alpha:1] setFill];
                       CGFloat r = MIN(w, h) / 2;
                       [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x, y, w, h) xRadius:r yRadius:r] fill];
                     };
                     pill(0xffb448, 11, 49, 13, 5);
                     pill(0xffb448, 31, 49, 13, 5);
                     pill(0x354c6d, 8, 13, 40, 39);
                     pill(0xf6fcff, 15, 28, 26, 23);
                     pill(0xef5045, 8, 32, 40, 6);
                     pill(0xe6473e, 36, 34, 5, 11);
                     pill(0x15243d, 9, 11, 38, 23);
                     pill(0xfffcf4, 12, 19, 19, 15);
                     pill(0xfffcf4, 25, 19, 19, 15);
                     pill(0x13253d, 20, 23, 4, 5);
                     pill(0x13253d, 32, 23, 4, 5);
                     pill(0xffb448, 25, 28, 6, 3);
                     pill(0xffae93, 15, 28, 5, 2);
                     pill(0xffae93, 36, 28, 5, 2);
                     pill(0xeb5243, 11, 5, 33, 14);
                     pill(0xffffff, 8, 14, 39, 6);
                     pill(0xfff9f2, 21, 0, 9, 9);
                     return YES;
                   }];
}

@interface RCodeWinterPanel : NSPanel
@property(nonatomic) int64_t thread;
@property(nonatomic) int seq;
@property(nonatomic, copy) NSString *caption;
@end

@implementation RCodeWinterPanel
- (BOOL)canBecomeKeyWindow {
    return NO;
}
- (BOOL)canBecomeMainWindow {
    return NO;
}
- (void)follow:(id)sender {
    (void)sender;
    clicked_thread = self.thread;
    clicked_seq = self.seq;
    [self orderOut:nil];
    yc_wake_ui();
}
@end

static RCodeWinterPanel *panel;

/* 工作台窗口在锁屏时有可能仍是 key window，单独处理锁屏与解锁。 */
bool yc_winter_locked(bool enabled) {
    static id lock, unlock;
    static bool locked;
    if (enabled == (lock != nil)) return locked;
    NSDistributedNotificationCenter *center = NSDistributedNotificationCenter.defaultCenter;
    if (!enabled) {
        [center removeObserver:lock];
        [center removeObserver:unlock];
        lock = unlock = nil;
        locked = false;
    } else {
        lock = [center addObserverForName:@"com.apple.screenIsLocked"
                                   object:nil
                                    queue:NSOperationQueue.mainQueue
                               usingBlock:^(NSNotification *n) {
                                 (void)n;
                                 locked = true;
                                 yc_winter_panel(NULL, NULL, false);
                                 yc_wake_ui();
                               }];
        unlock = [center addObserverForName:@"com.apple.screenIsUnlocked"
                                     object:nil
                                      queue:NSOperationQueue.mainQueue
                                 usingBlock:^(NSNotification *n) {
                                   (void)n;
                                   locked = false;
                                   yc_wake_ui();
                                 }];
    }
    return locked;
}

bool yc_winter_take(int64_t *thread, int *seq) {
    if (!clicked_thread) return false;
    *thread = clicked_thread;
    *seq = clicked_seq;
    clicked_thread = 0;
    return true;
}

void yc_winter_panel(const yc_winter_reminder *m, const char *symbol, bool pet) {
    if (!m || NSApp.isActive || !NSScreen.mainScreen) {
        if (panel) {
            [panel orderOut:nil];
            panel = nil;
            clicked_thread = 0;
        }
        return;
    }
    NSString *title = @(m->title ?: ""), *detail = @(m->detail ?: "");
    NSString *caption = [NSString stringWithFormat:@"%@\n%@\n%d%@", title, detail, pet, @(symbol)];
    if (panel && panel.thread == m->thread && panel.seq == m->seq && [panel.caption isEqual:caption]) return;
    if (!panel) {
        panel = [[RCodeWinterPanel alloc] initWithContentRect:NSMakeRect(0, 0, 270, 72)
                                                    styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                                      backing:NSBackingStoreBuffered
                                                        defer:NO];
        panel.opaque = NO;
        panel.backgroundColor = NSColor.clearColor;
        panel.hasShadow = YES;
        panel.hidesOnDeactivate = NO;
        panel.level = NSFloatingWindowLevel;
        panel.collectionBehavior =
            NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorTransient;
        panel.excludedFromWindowsMenu = YES;
        panel.releasedWhenClosed = NO;
    }
    panel.thread = m->thread;
    panel.seq = m->seq;
    panel.caption = caption;
    NSView *view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 270, 72)];
    view.wantsLayer = YES;
    view.layer.cornerRadius = 16;
    view.layer.backgroundColor = [NSColor colorWithSRGBRed:.08 green:.14 blue:.23 alpha:.96].CGColor;
    view.layer.borderWidth = 1;
    view.layer.borderColor = [NSColor colorWithWhite:1 alpha:.15].CGColor;
    if (pet) {
        NSImageView *bird = [NSImageView imageViewWithImage:portrait()];
        bird.frame = NSMakeRect(4, 8, 56, 56);
        [view addSubview:bird];
    }
    NSTextField *badge = [NSTextField labelWithString:@(symbol)];
    badge.font = [NSFont boldSystemFontOfSize:pet ? 18 : 28];
    badge.alignment = NSTextAlignmentCenter;
    badge.textColor = NSColor.systemYellowColor;
    badge.frame = pet ? NSMakeRect(45, 10, 24, 24) : NSMakeRect(6, 17, 60, 38);
    [view addSubview:badge];
    for (int i = 0; i < 2; i++) {
        NSTextField *label = [NSTextField labelWithString:i ? detail : title];
        label.frame = NSMakeRect(74, i ? 13 : 36, 182, 21);
        label.font = i ? [NSFont systemFontOfSize:13] : [NSFont boldSystemFontOfSize:14];
        label.textColor = i ? [NSColor colorWithSRGBRed:1 green:.83 blue:.53 alpha:1] : NSColor.whiteColor;
        label.lineBreakMode = NSLineBreakByTruncatingTail;
        label.maximumNumberOfLines = 1;
        [view addSubview:label];
    }
    NSButton *button = [NSButton buttonWithTitle:@"" target:panel action:@selector(follow:)];
    button.frame = view.bounds;
    button.bordered = NO;
    button.transparent = YES;
    button.accessibilityLabel = [NSString stringWithFormat:@"%@ · %@", title, detail];
    [view addSubview:button];
    panel.contentView = view;
    NSRect screen = NSScreen.mainScreen.visibleFrame;
    [panel setFrameOrigin:NSMakePoint(NSMaxX(screen) - 290, NSMinY(screen) + 20)];
    [panel orderFrontRegardless];
}
