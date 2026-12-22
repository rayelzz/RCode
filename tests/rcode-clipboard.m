/* 前台应用和辅助功能树用测试替身。只写独立粘贴板，按键在本进程截获。 */
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#include <assert.h>
#include "base/channel.h"

static NSPasteboard *board;
static NSMutableDictionary *focus,*field;
static NSArray *windows;
static bool trusted=true,secure,searching;
static int events,hidden;
@interface ClipTarget : NSObject
@property(copy) NSString *bundleIdentifier;
@property pid_t processIdentifier;
@end
@implementation ClipTarget
- (BOOL)isActive { return YES; }
- (NSApplicationActivationPolicy)activationPolicy { return NSApplicationActivationPolicyRegular; }
- (BOOL)isVisible { return YES; }
- (void)orderOut:(id)sender { searching=false; hidden++; }
- (void)orderFrontRegardless { hidden--; }
@end
static ClipTarget *front;
@implementation NSWorkspace (ClipTest)
- (NSRunningApplication *)clipTestFront { return (id)front; }
@end
@implementation NSPasteboard (ClipTest)
+ (NSPasteboard *)clipTestBoard { return board; }
@end
static AXError readAttribute(AXUIElementRef node,CFStringRef key,CFTypeRef *out) {
    if (searching && CFEqual(key,kAXFocusedUIElementAttribute)) return kAXErrorNoValue;
    id v=([(__bridge id)node isEqual:@"app"] ? focus : field)[(__bridge NSString *)key];
    if (!v) return kAXErrorNoValue;
    *out=CFBridgingRetain(v);
    return kAXErrorSuccess;
}
static void receiveKey(pid_t pid,CGEventRef e) {
    assert(pid==42 && hidden==events/2+1);
    assert(CGEventGetType(e)==(events%2 ? kCGEventKeyUp : kCGEventKeyDown));
    assert(CGEventGetIntegerValueField(e,kCGKeyboardEventKeycode)==kVK_ANSI_V);
    assert(CGEventGetFlags(e)==kCGEventFlagMaskCommand);
    events++;
}
#define frontmostApplication clipTestFront
#define generalPasteboard clipTestBoard
#define CGEventPostToPid receiveKey
#define AXIsProcessTrusted() trusted
#define IsSecureEventInputEnabled() secure
#define AXUIElementCreateApplication(pid) (AXUIElementRef)CFBridgingRetain(@"app")
#define AXUIElementSetMessagingTimeout(...) ((void)0)
#define AXUIElementCopyAttributeValue readAttribute
#define CGWindowListCopyWindowInfo(...) (CFArrayRef)CFBridgingRetain(windows)
#import "../src/os/tools_mac.m"

int main(void) {
    @autoreleasepool {
        board=[NSPasteboard pasteboardWithUniqueName];
        front=[ClipTarget new];
        front.bundleIdentifier=@"local.rcode-test.editor";
        front.processIdentifier=42;
        NSWindow *shelf=(id)front;
        focus=[@{@"AXFocusedWindow":@"window",@"AXFocusedUIElement":@"editor"} mutableCopy];
        field=[NSMutableDictionary new];
        assert(!yc_tools_remember("") && rememberTarget("",shelf));
        searching=true;
        assert(yc_tools_copy("文字片段") && events==0 && yc_tools_paste());
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"文字片段"] && !yc_tools_paste());
        NSString *path=[NSFileManager.defaultManager.currentDirectoryPath stringByAppendingPathComponent:@"tests/unit/data/images/t.png"];
        assert(rememberTarget("",shelf) && yc_tools_copy_image(path.UTF8String) && yc_tools_paste());
        assert([[board dataForType:NSPasteboardTypePNG] isEqual:[NSData dataWithContentsOfFile:path]]);
        NSData *files=[NSJSONSerialization dataWithJSONObject:@[path] options:0 error:NULL];
        assert(rememberTarget("",shelf) && yc_tools_copy_files([[NSString alloc] initWithData:files encoding:NSUTF8StringEncoding].UTF8String));
        assert(yc_tools_paste() && [[board stringForType:NSPasteboardTypeFileURL] isEqual:[NSURL fileURLWithPath:path].absoluteString]);
        assert(events==6 && hidden==3);
        puts("自绘控件和搜索后回贴可粘贴文字、图片和文件，每次先收起面板且只发一次 ⌘V");

        assert(rememberTarget("",shelf));
        focus[@"AXFocusedWindow"]=@"other";
        assert(!yc_tools_paste());
        assert(rememberTarget("",shelf));
        focus[@"AXFocusedUIElement"]=@"other";
        assert(!yc_tools_paste());
        assert(rememberTarget("",shelf));
        front.processIdentifier=43;
        assert(!yc_tools_paste());
        front.processIdentifier=42;
        assert(rememberTarget("",shelf));
        field[@"AXSubrole"]=@"AXSecureTextField";
        assert(!yc_tools_paste() && !rememberTarget("",shelf));
        [field removeAllObjects];
        secure=true;
        assert(!rememberTarget("",shelf));
        secure=false;
        trusted=false;
        assert(!rememberTarget("",shelf));
        trusted=true;
        assert(rememberTarget("",shelf) && !rememberTarget("other, local.rcode-test.editor",shelf) && !yc_tools_paste());
        assert(events==6 && hidden==3);
        puts("换应用、换窗口、换控件、密码框、安全输入、缺少授权或被排除时不发送粘贴");

        front.bundleIdentifier=@RCODE_BUNDLE_ID;
        [focus removeAllObjects];
        assert(excluded((id)front) && !yc_tools_remember("") && shortcutAllowed(@"clipboard") && !shortcutAllowed(@"voice"));
        assert(!rememberTarget("",shelf));
        windows=@[@{(id)kCGWindowOwnerPID:@42,(id)kCGWindowLayer:@0,(id)kCGWindowNumber:@5}];
        assert(rememberTarget("",shelf));
        windows=@[@{(id)kCGWindowOwnerPID:@42,(id)kCGWindowLayer:@0,(id)kCGWindowNumber:@6}];
        assert(!yc_tools_paste() && events==6);
        assert(rememberTarget("",shelf) && yc_tools_paste() && events==8);
        front.bundleIdentifier=@"com.rayelzz.rcode";
        assert(!rememberTarget("",shelf) && !shortcutAllowed(@"clipboard"));
        [board releaseGlobally];
        puts("本版工作台可主动调用剪贴板，自动采集与跨版本限制保持生效");
    }
    return 0;
}
