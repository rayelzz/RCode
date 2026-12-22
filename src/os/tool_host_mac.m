/* 工具箱进程的主循环，以及它所属的 RCode。 */
#import <AppKit/AppKit.h>
#include "os/tool_host.h"
#include "base/channel.h"
#include <libproc.h>
#include <stdlib.h>
#include <unistd.h>

static void (*on_wake)(void);

void yc_host_run(void (*woken)(void)) {
    on_wake=woken;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    [NSApp run];
}
void yc_host_wake(void) {
    dispatch_async(dispatch_get_main_queue(),^{ if (on_wake) on_wake(); });
}
void yc_host_stop(void) {
    dispatch_async(dispatch_get_main_queue(),^{
        [NSApp stop:nil];
        [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0
                                        windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:YES];
    });
}
void yc_host_front(void) { [NSApp activateIgnoringOtherApps:YES]; }

/* 工具窗口的上级是工具箱，不是 RCode，所以由工具箱用环境变量告诉它。 */
static NSBundle *host(void) {
    static NSBundle *found;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        const char *given=getenv("RCODE_HOST_APP");
        NSString *path=given ? @(given) : nil;
        if (!path) {
            char exe[PROC_PIDPATHINFO_MAXSIZE]={0};
            if (proc_pidpath(getppid(),exe,sizeof exe)>0) path=@(exe);
            NSRange inside=[path rangeOfString:@".app/Contents/MacOS/"];
            path=inside.length ? [path substringToIndex:inside.location+4] : nil;
        }
        NSBundle *app=path.length ? [NSBundle bundleWithPath:path] : nil;
        if ([app.bundleIdentifier hasPrefix:@"com.rayelzz.rcode"]) found=app;
    });
    return found;
}
const char *yc_host_path(void) { return host().bundlePath.fileSystemRepresentation; }
const char *yc_host_name(void) {
    id name=[host() objectForInfoDictionaryKey:@"CFBundleName"];
    return [name isKindOfClass:NSString.class] ? [name UTF8String] : RCODE_APP_NAME;
}
const char *yc_host_id(void) { return host() ? host().bundleIdentifier.UTF8String : RCODE_BUNDLE_ID; }
void yc_host_icon(void) {
    if (host()) NSApp.applicationIconImage=[NSWorkspace.sharedWorkspace iconForFile:host().bundlePath];
}
bool yc_host_active(void) {
    return [NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier isEqual:@(yc_host_id())];
}
