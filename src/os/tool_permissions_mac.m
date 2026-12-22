/* 权限归属启动工具箱的 RCode.app。只用系统查询结果判定授权，不记录用户曾点击的按钮。 */
#import <AppKit/AppKit.h>
#include "os/tool_host.h"
#import <ApplicationServices/ApplicationServices.h>
#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>
#include "os/tool_permissions.h"
#include "os/tools.h"

static NSString *const panes[YC_PERM_COUNT]={
    @"Privacy_Microphone",@"Privacy_SpeechRecognition",@"Privacy_Accessibility",
    @"Privacy_ScreenCapture",@"Privacy_Camera",@"Privacy_ListenEvent"
};

yc_permission_state yc_permission_read(yc_permission permission) {
    switch (permission) {
        case YC_PERM_MIC: case YC_PERM_CAMERA:
            switch ([AVCaptureDevice authorizationStatusForMediaType:permission==YC_PERM_MIC ? AVMediaTypeAudio : AVMediaTypeVideo]) {
                case AVAuthorizationStatusAuthorized: return YC_PERM_GRANTED;
                case AVAuthorizationStatusNotDetermined: return YC_PERM_ASK;
                case AVAuthorizationStatusRestricted: return YC_PERM_RESTRICTED;
                default: return YC_PERM_DENIED;
            }
        case YC_PERM_SPEECH:
            switch (SFSpeechRecognizer.authorizationStatus) {
                case SFSpeechRecognizerAuthorizationStatusAuthorized: return YC_PERM_GRANTED;
                case SFSpeechRecognizerAuthorizationStatusNotDetermined: return YC_PERM_ASK;
                case SFSpeechRecognizerAuthorizationStatusRestricted: return YC_PERM_RESTRICTED;
                default: return YC_PERM_DENIED;
            }
        case YC_PERM_AX: return AXIsProcessTrusted() ? YC_PERM_GRANTED : YC_PERM_ASK;
        case YC_PERM_SCREEN: return CGPreflightScreenCaptureAccess() ? YC_PERM_GRANTED : YC_PERM_ASK;
        case YC_PERM_INPUT: return CGPreflightListenEventAccess() ? YC_PERM_GRANTED : YC_PERM_ASK;
        default: return YC_PERM_RESTRICTED;
    }
}

char *yc_tools_status(bool local,bool busy) {
    @autoreleasepool {
        NSArray *names=@[@"mic",@"speech",@"ax",@"screen",@"camera",@"input"];
        NSMutableDictionary *values=[@{@"local":@((BOOL)local),@"busy":@((BOOL)busy)} mutableCopy];
        for (int i=0;i<YC_PERM_COUNT;i++) values[names[i]]=@((BOOL)(yc_permission_read(i)==YC_PERM_GRANTED));
        NSData *d=[NSJSONSerialization dataWithJSONObject:values options:0 error:NULL];
        return strdup([[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding].UTF8String);
    }
}

static NSImage *hostIcon(void) { return yc_host_path() ? [NSWorkspace.sharedWorkspace iconForFile:@(yc_host_path())] : NSApp.applicationIconImage; }

/* 拖出的是 RCode 的文件地址，用户仍在系统设置里自行打开开关。 */
@interface RCodePermissionTile : NSView <NSDraggingSource>
@property(nonatomic,strong) NSURL *appURL;
@end
@implementation RCodePermissionTile
- (NSView *)hitTest:(NSPoint)point { return [super hitTest:point] ? self : nil; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.openHandCursor]; }
- (void)mouseDown:(NSEvent *)event {}
- (void)mouseDragged:(NSEvent *)event {
    NSDraggingItem *item=[[NSDraggingItem alloc] initWithPasteboardWriter:self.appURL];
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    [item setDraggingFrame:NSMakeRect(p.x-24,p.y-24,48,48) contents:hostIcon()];
    [self beginDraggingSessionWithItems:@[item] event:event source:self];
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    return context==NSDraggingContextOutsideApplication ? NSDragOperationCopy : NSDragOperationNone;
}
@end

static NSPanel *guide;
static NSTimer *monitor;
static int pending=-1;
int yc_permission_pending(void) { return pending; }

static void dismissGuide(void) {
    [monitor invalidate]; monitor=nil;
    [guide orderOut:nil]; guide=nil;
}

static NSTextField *label(NSView *view,NSString *text,NSRect rect,NSFont *font) {
    NSTextField *field=[NSTextField labelWithString:text];
    field.frame=rect;
    field.font=font;
    [view addSubview:field];
    return field;
}

static NSImageView *symbol(NSView *view,NSString *name,NSRect rect,NSColor *color) {
    NSImageView *icon=[NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil]];
    icon.frame=rect;
    icon.imageScaling=NSImageScaleProportionallyUpOrDown;
    icon.contentTintColor=color;
    [view addSubview:icon];
    return icon;
}

static NSPanel *makeGuide(NSURL *appURL,NSString *title,NSString *drag,NSString *close) {
    NSFont *font=[NSFont boldSystemFontOfSize:14];
    CGFloat lines=ceil([title boundingRectWithSize:NSMakeSize(390,CGFLOAT_MAX)
        options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading
        attributes:@{NSFontAttributeName:font}].size.height)+3;
    CGFloat height=MAX(100,lines+68);
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,476,height)
        styleMask:NSWindowStyleMaskBorderless|NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    panel.releasedWhenClosed=NO;
    panel.opaque=NO; panel.backgroundColor=NSColor.clearColor;
    panel.level=NSFloatingWindowLevel; panel.hidesOnDeactivate=NO; panel.hasShadow=YES;
    panel.collectionBehavior=NSWindowCollectionBehaviorCanJoinAllSpaces|NSWindowCollectionBehaviorFullScreenAuxiliary;
    NSVisualEffectView *card=[[NSVisualEffectView alloc] initWithFrame:panel.contentView.bounds];
    card.material=NSVisualEffectMaterialPopover;
    card.state=NSVisualEffectStateActive;
    card.wantsLayer=YES;
    card.layer.cornerRadius=16; card.layer.masksToBounds=YES;
    card.layer.borderWidth=1; card.layer.borderColor=NSColor.separatorColor.CGColor;
    panel.contentView=card;
    symbol(card,@"arrow.up",NSMakeRect(14,height-34,18,22),NSColor.controlAccentColor);
    NSTextField *heading=label(card,title,NSMakeRect(39,54+(height-54-lines)/2,398,lines),font);
    heading.lineBreakMode=NSLineBreakByWordWrapping;
    heading.maximumNumberOfLines=0;
    NSButton *cancel=[NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"xmark.circle.fill" accessibilityDescription:close]
                                       target:panel action:@selector(orderOut:)];
    cancel.frame=NSMakeRect(442,height-35,22,22); cancel.bordered=NO;
    cancel.contentTintColor=NSColor.secondaryLabelColor;
    cancel.toolTip=close;
    [card addSubview:cancel];
    RCodePermissionTile *tile=[[RCodePermissionTile alloc] initWithFrame:NSMakeRect(12,10,452,44)];
    tile.appURL=appURL; tile.wantsLayer=YES;
    tile.layer.cornerRadius=11; tile.layer.borderWidth=1; tile.layer.borderColor=NSColor.separatorColor.CGColor;
    tile.layer.backgroundColor=[NSColor.labelColor colorWithAlphaComponent:.045].CGColor;
    NSImageView *icon=[NSImageView imageViewWithImage:hostIcon()];
    icon.frame=NSMakeRect(9,6,32,32); icon.imageScaling=NSImageScaleProportionallyUpOrDown;
    [tile addSubview:icon];
    label(tile,@(yc_host_name()),NSMakeRect(50,11,300,22),[NSFont systemFontOfSize:17 weight:NSFontWeightMedium]);
    symbol(tile,@"hand.draw",NSMakeRect(411,20,20,19),NSColor.secondaryLabelColor);
    NSTextField *hint=label(tile,drag,NSMakeRect(393,4,56,14),[NSFont systemFontOfSize:10]);
    hint.alignment=NSTextAlignmentCenter; hint.textColor=NSColor.secondaryLabelColor;
    [card addSubview:tile];
    return panel;
}

/* 仅取系统设置的窗口位置。没有可用信息时，浮窗放在当前屏幕底部。 */
static NSPoint guideOrigin(NSSize size,pid_t pid) {
    NSScreen *screen=NSScreen.mainScreen;
    NSRect target=NSZeroRect;
    if (pid>0) {
        NSArray *list=CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));
        for (NSDictionary *w in list) {
            if ([w[(id)kCGWindowOwnerPID] intValue]!=pid || [w[(id)kCGWindowLayer] intValue]!=0) continue;
            CGRect frame;
            if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds],&frame) || frame.size.width<360) continue;
            frame.origin.y=NSMaxY(NSScreen.screens.firstObject.frame)-NSMaxY(frame);
            for (NSScreen *s in NSScreen.screens) if (NSPointInRect(NSMakePoint(NSMidX(frame),NSMidY(frame)),s.frame)) screen=s;
            target=frame;
            break;
        }
    }
    NSRect limit=screen.visibleFrame;
    CGFloat x=(NSIsEmptyRect(target) ? NSMidX(limit) : NSMidX(target))-size.width/2;
    CGFloat y=NSIsEmptyRect(target) ? NSMinY(limit)+28 : NSMinY(target)-size.height-8;
    return NSMakePoint(MAX(NSMinX(limit),MIN(x,NSMaxX(limit)-size.width)),MAX(NSMinY(limit)+8,y));
}

static void presentGuide(yc_permission permission,const char *title,const char *drag,const char *close) {
    if (!yc_host_path()) return;
    NSURL *bundle=[NSURL fileURLWithPath:@(yc_host_path())];
    guide=makeGuide(bundle,@(title),@(drag),@(close));
    [guide setFrameOrigin:guideOrigin(guide.frame.size,0)];
    [guide orderFrontRegardless];
    __block BOOL left=NO;
    __block pid_t pid=0;
    NSTimeInterval start=NSProcessInfo.processInfo.systemUptime;
    monitor=[NSTimer scheduledTimerWithTimeInterval:.8 repeats:YES block:^(NSTimer *timer) {
        NSTimeInterval elapsed=NSProcessInfo.processInfo.systemUptime-start;
        NSRunningApplication *settings=[NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.systempreferences"].firstObject;
        BOOL back=yc_host_active();
        if (!back) left=YES;
        if (!guide.visible || (left && back) || (pid && !settings) || elapsed>=300 ||
            yc_permission_read(permission)==YC_PERM_GRANTED) { dismissGuide(); return; }
        if (settings && (!pid || elapsed<3)) {
            pid=settings.processIdentifier;
            [guide setFrameOrigin:guideOrigin(guide.frame.size,pid)];
        }
    }];
}

static NSURL *settingsURL(yc_permission permission) {
    return [NSURL URLWithString:[@"x-apple.systempreferences:com.apple.preference.security?" stringByAppendingString:panes[permission]]];
}

static void finished(void) {
    dispatch_async(dispatch_get_main_queue(),^{ pending=-1; });
}

bool yc_permission_request(yc_permission permission,const char *guideText,const char *drag,const char *close) {
    if ((unsigned)permission>=YC_PERM_COUNT || pending!=-1) return false;
    dismissGuide();
    yc_permission_state state=yc_permission_read(permission);
    if (state==YC_PERM_ASK) {
        switch (permission) {
            case YC_PERM_MIC: case YC_PERM_CAMERA:
                pending=permission;
                [AVCaptureDevice requestAccessForMediaType:permission==YC_PERM_CAMERA ? AVMediaTypeVideo : AVMediaTypeAudio
                    completionHandler:^(BOOL granted) { finished(); }];
                return true;
            case YC_PERM_SPEECH:
                pending=permission;
                [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus result) { finished(); }];
                return true;
            case YC_PERM_AX:
                AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)@{(__bridge NSString *)kAXTrustedCheckOptionPrompt:@YES});
                break;
            case YC_PERM_SCREEN: if (CGRequestScreenCaptureAccess()) return true; break;
            case YC_PERM_INPUT: if (CGRequestListenEventAccess()) return true; break;
            default: return false;
        }
    }
    if (![NSWorkspace.sharedWorkspace openURL:settingsURL(permission)]) return false;
    if (state==YC_PERM_ASK && yc_permission_read(permission)!=YC_PERM_GRANTED)
        presentGuide(permission,guideText,drag,close);
    return true;
}
