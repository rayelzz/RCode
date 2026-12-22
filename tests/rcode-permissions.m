/* 用替身拦截弹窗、系统设置和授权。在独立进程中检查动作，不写入系统权限。 */
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>
#include <assert.h>
#include "os/tool_permissions.h"

static bool granted,allowRequest,canOpen=true;
static int asks,opens,asked;
static NSURL *target;
static int deviceState;
static bool ask(int what) {
    asked=what;
    asks++;
    return granted=allowRequest;
}
@interface PermissionProbe : NSObject
@end
@implementation PermissionProbe
+ (AVAuthorizationStatus)authorizationStatusForMediaType:(AVMediaType)media { return deviceState; }
+ (SFSpeechRecognizerAuthorizationStatus)authorizationStatus { return deviceState; }
+ (void)requestAccessForMediaType:(AVMediaType)media completionHandler:(void (^)(BOOL))reply {
    reply(ask([media isEqual:AVMediaTypeAudio] ? YC_PERM_MIC : YC_PERM_CAMERA));
}
+ (void)requestAuthorization:(void (^)(SFSpeechRecognizerAuthorizationStatus))reply {
    ask(YC_PERM_SPEECH);
    reply(SFSpeechRecognizerAuthorizationStatusDenied);
}
+ (instancetype)sharedWorkspace { return [self new]; }
- (BOOL)openURL:(NSURL *)url { target=url; opens++; return canOpen; }
- (NSImage *)iconForFile:(NSString *)path { return [[NSImage alloc] initWithSize:NSMakeSize(48,48)]; }
@end
#define AVCaptureDevice PermissionProbe
#define SFSpeechRecognizer PermissionProbe
#define NSWorkspace PermissionProbe
#define CGPreflightScreenCaptureAccess() granted
#define CGPreflightListenEventAccess() granted
#define AXIsProcessTrusted() granted
#define AXIsProcessTrustedWithOptions(...) ask(YC_PERM_AX)
#define CGRequestListenEventAccess() ask(YC_PERM_INPUT)
#define CGRequestScreenCaptureAccess() ask(YC_PERM_SCREEN)
#import "../src/os/tool_permissions_mac.m"

static bool request(int kind) {
    return yc_permission_request(kind,"测试引导","拖拽","关闭");
}

static void checkRoutes(void) {
    NSArray *urls=@[@"Privacy_Microphone",@"Privacy_SpeechRecognition",@"Privacy_Accessibility",
        @"Privacy_ScreenCapture",@"Privacy_Camera",@"Privacy_ListenEvent"];
    for (int i=0;i<YC_PERM_COUNT;i++) {
        NSString *url=[@"x-apple.systempreferences:com.apple.preference.security?" stringByAppendingString:urls[i]];
        deviceState=0; granted=false; asks=opens=0; asked=-1;
        assert(yc_permission_read(i)==YC_PERM_ASK && asks==0 && opens==0);
        assert(request(i) && asks==1 && asked==i);
        if (i==YC_PERM_MIC || i==YC_PERM_SPEECH || i==YC_PERM_CAMERA) {
            assert(!opens && yc_permission_pending()==i && !request(YC_PERM_AX));
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.03]];
            assert(yc_permission_pending()==-1);
            deviceState=i==YC_PERM_SPEECH ? SFSpeechRecognizerAuthorizationStatusDenied : AVAuthorizationStatusDenied;
            assert(yc_permission_read(i)==YC_PERM_DENIED && request(i) && asks==1);
        } else assert(yc_permission_read(i)==YC_PERM_ASK);
        assert(opens==1 && [target.absoluteString isEqual:url]);
        granted=true; deviceState=AVAuthorizationStatusAuthorized;
        assert(yc_permission_read(i)==YC_PERM_GRANTED);
        assert(request(i) && opens==2 && asks==1 && [target.absoluteString isEqual:url]);
    }
    granted=false; allowRequest=true; opens=0;
    assert(request(YC_PERM_SCREEN) && granted && !opens);
    granted=false; assert(request(YC_PERM_INPUT) && granted && !opens);
    canOpen=false;
    assert(!request(YC_PERM_MIC) && !request(-1) && !request(YC_PERM_COUNT));
    puts("六项权限的只读查询、首次申请、重复点击、拒绝后重开、已授权管理和跳转失败通过");
}

static void checkGuide(NSString *app,NSString *out,BOOL dark) {
    NSURL *url=[NSURL fileURLWithPath:app isDirectory:YES];
    NSPanel *panel=makeGuide(url,dark ? @"Enable RCode in Screen & System Audio Recording. If already on, remove the old entry and drag RCode back in." :
                             @"在「辅助功能」中开启 RCode。若开关已开却没生效，请移除旧条目，再拖入下方图标。",dark ? @"Drag" : @"拖拽",@"关闭");
    panel.appearance=[NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    RCodePermissionTile *tile=panel.contentView.subviews.lastObject;
    assert([tile isKindOfClass:RCodePermissionTile.class] && [tile.appURL isEqual:url]);
    assert([tile draggingSession:(id)[NSObject new] sourceOperationMaskForDraggingContext:NSDraggingContextOutsideApplication]==NSDragOperationCopy);
    assert([tile hitTest:NSMakePoint(65,24)]==tile);
    NSButton *button=panel.contentView.subviews[2];
    assert(button.target==panel && button.action==@selector(orderOut:));
    if (out) {
        [panel.contentView layoutSubtreeIfNeeded];
        NSRect bounds=panel.contentView.bounds;
        NSBitmapImageRep *rep=[panel.contentView bitmapImageRepForCachingDisplayInRect:bounds];
        [panel.contentView cacheDisplayInRect:bounds toBitmapImageRep:rep];
        assert([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:out atomically:YES]);
    }
    [panel close];
}

int main(int argc,char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        [NSApp finishLaunching];
        checkRoutes();
        NSString *app=argc>1 ? @(argv[1]) : @"/Applications/RCode DEV.app";
        NSImage *icon=[[NSImage alloc] initWithContentsOfFile:[app stringByAppendingPathComponent:@"Contents/Resources/AppIcon.icns"]];
        if (icon) NSApp.applicationIconImage=icon;
        checkGuide(app,argc>2 ? @(argv[2]) : nil,NO);
        checkGuide(app,argc>3 ? @(argv[3]) : nil,YES);
        puts("引导卡片、应用地址、外部拖放、关闭入口和两种外观通过");
    }
    return 0;
}
