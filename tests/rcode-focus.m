/* 只在新建的测试应用里写回。粘贴测试使用独立粘贴板，不读写用户剪贴板。 */
#import "../src/os/tools_mac.m"
#import <unistd.h>
#include <assert.h>
#include <stdio.h>

static NSString *directory;
static NSString *file(NSString *name) { return [directory stringByAppendingPathComponent:name]; }
static void mark(NSString *name) { [@"" writeToFile:file(name) atomically:YES encoding:NSUTF8StringEncoding error:NULL]; }
static bool exists(NSString *name) { return [NSFileManager.defaultManager fileExistsAtPath:file(name)]; }
static void tick(void) { [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.03]]; }
static int target(void) {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp finishLaunching];
    NSWindow *w=[[NSWindow alloc] initWithContentRect:NSMakeRect(90,135,320,120) styleMask:NSWindowStyleMaskTitled
        backing:NSBackingStoreBuffered defer:NO];
    w.title=@"RCode · 回贴测试";
    NSTextView *text=[[NSTextView alloc] initWithFrame:w.contentView.bounds];
    w.contentView=text;
    text.string=@"目标：blue notebook";
    text.selectedRange=NSMakeRange(3,4);
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *e) {
        if (e.keyCode==kVK_ANSI_V && (e.modifierFlags & NSEventModifierFlagCommand)) {
            NSString *name=[NSString stringWithContentsOfFile:file(@"board") encoding:NSUTF8StringEncoding error:NULL];
            if (name.length && ![name isEqual:NSPasteboardNameGeneral] &&
                [text readSelectionFromPasteboard:[NSPasteboard pasteboardWithName:name] type:NSPasteboardTypeString] &&
                [text.string isEqual:@"目回贴标：蓝色 notebook"]) mark(@"paste");
            else mark(@"wrong");
            return nil;
        }
        return e;
    }];
    [w makeFirstResponder:text];
    [w makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    BOOL moved=NO;
    NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:14];
    while (!exists(@"quit") && limit.timeIntervalSinceNow>0) {
        NSEvent *e=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.025] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (e) [NSApp sendEvent:e];
        if (w.keyWindow && !exists(@"ready")) mark(@"ready");
        if (!moved && exists(@"move")) {
            text.selectedRange=NSMakeRange(1,0);
            moved=YES; mark(@"moved");
        }
        if ([text.string isEqual:@"目标：蓝色 notebook"] && !exists(@"changed")) mark(@"changed");
        if ([text.string containsString:@"拒绝"]) mark(@"wrong");
    }
    return 0;
}
static int probe(pid_t pid) {
    if (!AXIsProcessTrusted()) return 77;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    for (int i=0;i<160 && (!exists(@"ready") || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid);i++) tick();
    NSRunningApplication *front=NSWorkspace.sharedWorkspace.frontmostApplication;
    if (front.processIdentifier!=pid || ![front.bundleIdentifier isEqual:@"local.rcode-test.target"]) return 77;
    assert(!yc_tools_remember("local.rcode-test.target"));
    assert(yc_tools_remember("") && targetPID==pid && [targetText isEqual:@"blue"]);
    assert(yc_tools_insert("蓝色"));
    for (int i=0;i<80 && !exists(@"changed");i++) tick();
    assert(exists(@"changed"));
    assert(yc_tools_remember("") && targetPID==pid);
    mark(@"move");
    for (int i=0;i<80 && !exists(@"moved");i++) tick();
    assert(exists(@"moved") && !yc_tools_insert("拒绝"));
    NSPasteboard *board=[NSPasteboard pasteboardWithUniqueName];
    [board.name writeToFile:file(@"board") atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    [board setString:@"回贴" forType:NSPasteboardTypeString];
    [board setString:@"1" forType:@"com.rayelzz.rcode.copy"];
    assert(!pasteBoard(board));
    NSPanel *shelf=[[NSPanel alloc] initWithContentRect:NSMakeRect(90,50,320,50)
        styleMask:NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    assert(rememberTarget("",shelf) && targetPID==pid);
    [shelf orderFrontRegardless];
    assert(pasteBoard(board) && !shelf.visible);
    for (int i=0;i<80 && !exists(@"paste");i++) tick();
    [board releaseGlobally];
    assert(exists(@"paste") && !exists(@"wrong"));
    puts("跨进程选区替换、排除应用、光标变化阻止误写、面板收起后文字进入原输入框");
    return 0;
}
int main(int argc,char **argv) {
    @autoreleasepool {
        directory=[NSString stringWithUTF8String:argv[1]];
        if (argc==2) return target();
        int status=probe(atoi(argv[2])); mark(@"quit"); return status;
    }
}
