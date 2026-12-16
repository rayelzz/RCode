/* 直接向按键判定逻辑输入合成事件。无需采集全局按键，不向系统发送按键。 */
#import <Cocoa/Cocoa.h>
/* 测试不依赖用户正在哪个应用里输入。 */
@interface KeyTarget : NSObject
@end
@implementation KeyTarget
- (NSString *)bundleIdentifier { return @"local.rcode-test.editor"; }
@end
@implementation NSWorkspace (ShortcutTest)
- (NSRunningApplication *)shortcutTestFront { return (id)[KeyTarget new]; }
@end
#define frontmostApplication shortcutTestFront
#import "../src/os/tools_mac.m"
#include <assert.h>
#include <stdio.h>

static NSMutableArray *events;
static void recordAction(const char *op,const char *value,const char *source) {
    [events addObject:[NSString stringWithUTF8String:op]];
}
static void waitTimers(double seconds) {
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}
static NSEvent *keyInput(NSEventType type, unsigned short code, NSEventModifierFlags mods, NSString *chars) {
    return [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:mods timestamp:0 windowNumber:0
        context:nil characters:chars charactersIgnoringModifiers:chars isARepeat:NO keyCode:code];
}
static void verifyCapture(void) {
    char chord[80];
    NSEventModifierFlags cmd=NSEventModifierFlagCommand, opt=NSEventModifierFlagOption;
    NSEvent *first=keyInput(NSEventTypeFlagsChanged,55,cmd,@"");
    NSEvent *second=keyInput(NSEventTypeFlagsChanged,58,cmd|opt,@"");
    NSEvent *down=keyInput(NSEventTypeKeyDown,0,cmd|opt,@"a");
    NSEvent *up=keyInput(NSEventTypeKeyUp,0,cmd|opt,@"a");
    NSEvent *drop=keyInput(NSEventTypeFlagsChanged,58,cmd,@"");
    NSEvent *end=keyInput(NSEventTypeFlagsChanged,55,0,@"");
    recordEvent(first);
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_WAIT && !strcmp(chord,"leftCmd"));
    recordEvent(second);
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_WAIT && !strcmp(chord,"cmd+alt"));
    recordEvent(down); recordEvent(drop); recordEvent(up); recordEvent(end);
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_DONE && !strcmp(chord,"cmd+alt+a"));
    shortcuts=@{@"tap:cmd+alt+a":@"shot",@"tap:leftCmd":@"newNote",@"tap:cmd+alt":@"notes"};
    for (NSEvent *e in @[first,second,down,drop,up,end,first,second,down,up,drop,end]) keyEvent(e);
    assert([events isEqualToArray:(@[@"shot",@"shot"])]);
    for (NSEvent *e in @[first,second,drop,end]) { recordEvent(e); keyEvent(e); }
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_DONE && !strcmp(chord,"cmd+alt"));
    assert([events.lastObject isEqual:@"notes"] && events.count==3);
    recordEvent(keyInput(NSEventTypeKeyDown,kVK_F8,NSEventModifierFlagFunction,@""));
    recordEvent(keyInput(NSEventTypeKeyUp,kVK_F8,0,@""));
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_DONE && !strcmp(chord,"f8"));
    recordEvent(keyInput(NSEventTypeKeyDown,0,0,@"a"));
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_INVALID);
    recordEvent(keyInput(NSEventTypeKeyDown,kVK_Escape,0,@""));
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_CANCEL);
    recordEvent(keyInput(NSEventTypeKeyDown,kVK_Delete,0,@""));
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_CLEAR);
    recordEvent(keyInput(NSEventTypeFlagsChanged,63,NSEventModifierFlagFunction,@""));
    recordEvent(keyInput(NSEventTypeFlagsChanged,63,0,@""));
    assert(yc_tools_read_shortcut(chord,sizeof chord)==YC_KEY_DONE && !strcmp(chord,"fn"));
    shortcuts=@{@"double:cmd+alt+a":@"ocr",@"hold:cmd+alt+a":@"voice"};
    for (NSEvent *e in @[down,up,down,up]) keyEvent(e);
    assert([events.lastObject isEqual:@"ocr"]);
    keyEvent(down); waitTimers(.46); keyEvent(drop); keyEvent(up);
    assert([events isEqualToArray:(@[@"shot",@"shot",@"notes",@"ocr",@"voiceHold",@"voiceRelease"])]);
    yc_tools_unwatch();
    puts("录制预览、快速松键、纯修饰键、Fn、取消清除、组合键单击双击和长按通过");
}

/* 隐藏窗口模拟焦点，不抢占用户的前台应用。按键只进本进程的 AppKit 事件队列。 */
@interface ShortcutWindow : NSWindow
@end
@implementation ShortcutWindow
- (BOOL)isKeyWindow { return YES; }
@end
static void localCapture(void) {
    [NSApplication sharedApplication];
    NSWindow *w=[[ShortcutWindow alloc] initWithContentRect:NSMakeRect(0,0,240,100)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    yc_tools_record_shortcut((__bridge void *)w);
    for (int i=0;i<2;i++) {
        NSEvent *e=[NSEvent keyEventWithType:i ? NSEventTypeKeyUp : NSEventTypeKeyDown location:NSZeroPoint
            modifierFlags:NSEventModifierFlagCommand|NSEventModifierFlagOption timestamp:0 windowNumber:w.windowNumber
            context:nil characters:@"k" charactersIgnoringModifiers:@"k" isARepeat:NO keyCode:kVK_ANSI_K];
        [NSApp sendEvent:e];
    }
    char key[80];
    assert(yc_tools_read_shortcut(key,sizeof key)==YC_KEY_DONE && !strcmp(key,"cmd+alt+k"));
    [NSNotificationCenter.defaultCenter postNotificationName:NSWindowDidResignKeyNotification object:w];
    assert(yc_tools_read_shortcut(key,sizeof key)==YC_KEY_CANCEL);
    yc_tools_record_shortcut(NULL);
    puts("设置窗口本地组合键录制和失焦取消通过");
}

int main(void) {
    @autoreleasepool {
        SelectionGesture gesture={0};
        NSPoint start=NSMakePoint(-320,410),end=NSMakePoint(-277,410);
        assert(!selectedGesture(&gesture,NSEventTypeLeftMouseUp,end,1));
        assert(!selectedGesture(&gesture,NSEventTypeLeftMouseDown,start,1));
        assert(!selectedGesture(&gesture,NSEventTypeLeftMouseUp,start,1));
        assert(!selectedGesture(&gesture,NSEventTypeLeftMouseDown,start,1));
        assert(!selectedGesture(&gesture,NSEventTypeLeftMouseDragged,end,1));
        assert(selectedGesture(&gesture,NSEventTypeLeftMouseUp,end,1));
        assert(!selectedGesture(&gesture,NSEventTypeLeftMouseDown,start,2));
        assert(selectedGesture(&gesture,NSEventTypeLeftMouseUp,start,2));
        assert(!selectedGesture(&gesture,NSEventTypeLeftMouseUp,start,2));
        puts("单击与孤立松手不触发，拖选和双击选词各触发一次");
        events=[NSMutableArray array];
        shortcuts=@{@"tap:rightCmd":@"notes",@"double:rightCmd":@"newNote",@"hold:rightCmd":@"voice",
            @"tap:leftCmd":@"clipboard",@"tap:cmd+shift+k":@"ocr",@"hold:rightShift":@"translate"};
        assert(!shortcut(@"hold",@"rightShift"));
        puts("旧长按 Shift 绑定不再触发划词通过");
        hotkeySend=recordAction;
        pressKey(@"leftCmd",55); releaseKey(YES);
        pressKey(@"rightCmd",54); releaseKey(YES);
        pressKey(@"rightCmd",54); releaseKey(YES);
        waitTimers(.35);
        assert([events isEqualToArray:(@[@"clipboard",@"newNote"])]);
        pressKey(@"rightCmd",54); releaseKey(NO);
        pressKey(@"cmd+shift+k",40); releaseKey(YES);
        assert([events.lastObject isEqual:@"ocr"] && events.count==3);
        pressKey(@"rightCmd",54); releaseKey(YES);
        yc_tools_unwatch();
        waitTimers(.35);
        assert(events.count==3);
        [events removeAllObjects];
        verifyCapture();
        localCapture();
        char *simplified=yc_tools_convert("語音輸入","simplified");
        char *traditional=yc_tools_convert("语音输入","traditional");
        assert(!strcmp(simplified,"语音输入") && !strcmp(traditional,"語音輸入"));
        free(simplified); free(traditional);
        puts("简繁转换通过");
        puts("左右修饰键、双击、组合键抑制和停用后取消待触发动作通过");
    }
    return 0;
}
