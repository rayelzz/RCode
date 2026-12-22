/* shortcut.h on macOS. The names are also what a watcher of keys everywhere compares (shortcut_mac.h). */
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#include "os/shortcut.h"
#include "os/shortcut_mac.h"

static NSString *keyName(NSEvent *e) {
    switch (e.keyCode) {
        case 36: case 76: return @"enter"; case 48: return @"tab"; case 49: return @"space";
        case 53: return @"escape"; case 51: return @"backspace"; case 117: return @"delete"; case 123: return @"left"; case 124: return @"right";
        case 125: return @"down"; case 126: return @"up"; case 115: return @"home"; case 119: return @"end";
        case 116: return @"pageup"; case 121: return @"pagedown";
    }
    NSString *s=[e charactersByApplyingModifiers:0].lowercaseString;
    return s.length==1 && [s characterAtIndex:0]<0xF700 ? s : nil;
}

/* 录制和后台匹配用同一份名称和顺序。方向键、功能键自带的 Function 位不代表按下了 Fn。 */
NSEventModifierFlags yc_shortcut_mods(NSEvent *e) {
    NSEventModifierFlags mask=NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption|NSEventModifierFlagShift;
    if (e.keyCode<96) mask|=NSEventModifierFlagFunction;
    return e.modifierFlags&mask;
}

NSEventModifierFlags yc_shortcut_bit(unsigned short code) {
    switch (code) {
        case 54: case 55: return NSEventModifierFlagCommand;
        case 56: case 60: return NSEventModifierFlagShift;
        case 58: case 61: return NSEventModifierFlagOption;
        case 59: case 62: return NSEventModifierFlagControl;
        case 63: return NSEventModifierFlagFunction;
        default: return 0;
    }
}

NSString *yc_shortcut_name(NSEvent *e) {
    NSEventModifierFlags f=yc_shortcut_mods(e);
    BOOL flags=e.type==NSEventTypeFlagsChanged;
    if (flags && !(f & yc_shortcut_bit(e.keyCode))) return nil;
    if (flags && !(f&(f-1))) {
        NSDictionary *names=@{@54:@"rightCmd",@55:@"leftCmd",@56:@"leftShift",@60:@"rightShift",
            @58:@"leftOption",@61:@"rightOption",@59:@"leftCtrl",@62:@"rightCtrl",@63:@"fn"};
        return names[@(e.keyCode)];
    }
    NSString *key=nil;
    if (!flags) {
        static const unsigned short codes[]={kVK_F1,kVK_F2,kVK_F3,kVK_F4,kVK_F5,kVK_F6,kVK_F7,kVK_F8,kVK_F9,kVK_F10,kVK_F11,kVK_F12};
        for (unsigned i=0;i<sizeof codes/sizeof *codes;i++) {
            if (e.keyCode==codes[i]) { key=[NSString stringWithFormat:@"f%u",i+1]; break; }
        }
        /* 普通打字没有修饰键时，后台无需读取任何字符。 */
        if (!key && f) key=keyName(e);
        if (!key) return nil;
    }
    NSMutableArray *parts=[NSMutableArray arrayWithCapacity:6];
    if (f & NSEventModifierFlagCommand) [parts addObject:@"cmd"];
    if (f & NSEventModifierFlagControl) [parts addObject:@"ctrl"];
    if (f & NSEventModifierFlagOption) [parts addObject:@"alt"];
    if (f & NSEventModifierFlagShift) [parts addObject:@"shift"];
    if (f & NSEventModifierFlagFunction) [parts addObject:@"fn"];
    if (key) [parts addObject:key];
    return [parts componentsJoinedByString:@"+"];
}

/* ⌘ 组合可能没有主键的 keyUp。任一必要修饰键先抬起也算结束，后续松键不重复触发。 */
bool yc_shortcut_ends(NSEvent *e, unsigned short code, NSEventModifierFlags mods) {
    return (e.type==NSEventTypeKeyUp && e.keyCode==code) ||
           (e.type==NSEventTypeFlagsChanged && (e.modifierFlags&mods)!=mods);
}

static id shortcutMonitor, shortcutFocus;
static NSString *candidate;
static unsigned short candidateCode;
static NSEventModifierFlags candidateMods;
static int captureState;

static void recordEvent(NSEvent *e) {
    if (captureState!=YC_KEY_WAIT || (e.type!=NSEventTypeFlagsChanged && e.isARepeat)) return;
    if (candidate && yc_shortcut_ends(e,candidateCode,candidateMods)) { captureState=YC_KEY_DONE; return; }
    if (e.type==NSEventTypeKeyUp) return;
    if (e.type==NSEventTypeKeyDown) {
        if (e.keyCode==kVK_Escape) { captureState=YC_KEY_CANCEL; return; }
        if (e.keyCode==kVK_Delete && !yc_shortcut_mods(e)) { captureState=YC_KEY_CLEAR; return; }
    }
    if (candidate && !yc_shortcut_bit(candidateCode)) return;
    NSString *key=yc_shortcut_name(e);
    if (key) {
        candidate=key; candidateCode=e.keyCode; candidateMods=yc_shortcut_mods(e);
    } else if (e.type==NSEventTypeKeyDown) {
        candidate=nil;
        captureState=YC_KEY_INVALID;
    }
}

void yc_shortcut_record(void *window) {
    if (shortcutMonitor) [NSEvent removeMonitor:shortcutMonitor];
    if (shortcutFocus) [NSNotificationCenter.defaultCenter removeObserver:shortcutFocus];
    shortcutMonitor=shortcutFocus=candidate=nil;
    captureState=YC_KEY_WAIT;
    if (!window) return;
    __weak NSWindow *target=(__bridge NSWindow *)window;
    shortcutFocus=[NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidResignKeyNotification object:target
        queue:nil usingBlock:^(NSNotification *note) { captureState=YC_KEY_CANCEL; }];
    shortcutMonitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown|NSEventMaskKeyUp|NSEventMaskFlagsChanged
        handler:^NSEvent *(NSEvent *event) {
            if (!target || !target.isKeyWindow || event.window!=target || captureState==YC_KEY_CANCEL) return event;
            recordEvent(event);
            return event.type==NSEventTypeFlagsChanged ? event : nil;
        }];
}

int yc_shortcut_read(char *key, size_t cap) {
    if (cap && ![candidate getCString:key maxLength:cap encoding:NSUTF8StringEncoding]) key[0]=0;
    int result=captureState;
    if (result!=YC_KEY_WAIT) { captureState=YC_KEY_WAIT; candidate=nil; }
    return result;
}
