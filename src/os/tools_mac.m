/* 只在常驻进程监听选区、剪贴板和快捷键。工具窗口不注册全局事件。 */
#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>
#import <AVFoundation/AVFoundation.h>
#include "os/tools.h"
#import <NaturalLanguage/NaturalLanguage.h>
#import <Carbon/Carbon.h>
#include "os/tool_selection.h"
#include "base/channel.h"
#include "base/tool_languages.h"

static id mouse, keys;
static NSTimer *pasteTimer;
static NSInteger lastChange;
static NSSet *blocked;
static NSDictionary *shortcuts;
static NSUInteger generation;
static AVSpeechSynthesizer *speaker;
static NSString *str(const char *s) { return s ? [NSString stringWithUTF8String:s] : @""; }
static bool excluded(NSRunningApplication *app) {
    NSString *name=app.bundleIdentifier;
    return !app || !name || [name hasPrefix:@"com.rayelzz.rcode"] || [blocked containsObject:name] ||
        [name containsString:@"1password"] || [name containsString:@"bitwarden"] ||
        [name isEqual:@"com.apple.Passwords"] || [name isEqual:@"com.apple.keychainaccess"];
}
/* 手动调出剪贴板可以回到本版本的工作台。自动采集、划词等仍排除 RCode。 */
static bool clipboardAllowed(NSRunningApplication *app) {
    return !excluded(app) || ([app.bundleIdentifier isEqualToString:@RCODE_BUNDLE_ID] &&
        app.activationPolicy==NSApplicationActivationPolicyRegular &&
        app.processIdentifier!=NSRunningApplication.currentApplication.processIdentifier &&
        ![blocked containsObject:app.bundleIdentifier]);
}

static id attr(AXUIElementRef e, CFStringRef name) {
    CFTypeRef v=NULL;
    if (!e || AXUIElementCopyAttributeValue(e,name,&v)!=kAXErrorSuccess) return nil;
    return CFBridgingRelease(v);
}

static AXUIElementRef appElement(pid_t pid) {
    AXUIElementRef app=AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app,0.18);
    return app;
}

static id selectedField;
static NSValue *selectedRange;
static NSValue *fieldRange(id field) {
    id value=attr((__bridge AXUIElementRef)field,kAXSelectedTextRangeAttribute);
    CFRange range={0};
    if (!value || CFGetTypeID((__bridge CFTypeRef)value)!=AXValueGetTypeID() ||
        !AXValueGetValue((__bridge AXValueRef)value,kAXValueCFRangeType,&range) || range.location<0 || range.length<0) return nil;
    return [NSValue valueWithRange:NSMakeRange((NSUInteger)range.location,(NSUInteger)range.length)];
}
static pid_t selectedPid;
static NSString *selectedText(AXUIElementRef field) {
    NSString *text=attr(field,kAXSelectedTextAttribute);
    return [text isKindOfClass:NSString.class] && [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding]<=(128u<<10) ? text : nil;
}
static NSString *selection(NSRunningApplication *app,id *target) {
    if (!AXIsProcessTrusted()) return nil;
    AXUIElementRef a=appElement(app.processIdentifier);
    id focused=attr(a,kAXFocusedUIElementAttribute);
    CFRelease(a);
    AXUIElementRef field=(__bridge AXUIElementRef)focused;
    if ([attr(field,kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) return nil;
    NSString *text=selectedText(field);
    if (text) *target=focused;
    return text;
}

static NSPoint anchor;
void yc_tools_anchor(int *x,int *y,int *pid) {
    *x=(int)lround(anchor.x); *y=(int)lround(anchor.y); *pid=selectedPid;
}

static void readSelection(bool manual,bool atMouse,NSPoint point,yc_system_action send) {
    NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
    NSUInteger version=++generation;
    selectedField=nil;
    if (excluded(app) || IsSecureEventInputEnabled() || !AXIsProcessTrusted()) {
        if (manual) send("input",NULL,NULL);
        return;
    }
    CGPoint hit=CGPointMake(point.x,NSMaxY(NSScreen.screens.firstObject.frame)-point.y);
    pid_t pid=app.processIdentifier;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,manual ? 0 : 85000000),dispatch_get_main_queue(), ^{
        if (version!=generation || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid ||
            IsSecureEventInputEnabled()) return;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
            id field=nil;
            NSString *s=yc_selection_read(pid,hit,atMouse,&field);
            NSValue *range=fieldRange(field);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (version!=generation || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid ||
                    IsSecureEventInputEnabled()) return;
                selectedField=field; selectedRange=range; selectedPid=pid; anchor=point;
                if (s.length) send(manual ? "translate" : "selected",s.UTF8String,app.bundleIdentifier.UTF8String);
                else if (manual) send("input",NULL,NULL);
            });
        });
    });
}

/* 直接替换文字必须有完整选区。剪贴板走应用自己的粘贴命令，自绘输入框可能没有选区接口。 */
static id targetField,targetWindow;
static NSValue *targetRange;
static NSString *targetText;
static pid_t targetPID;
static __weak NSWindow *shelfWindow;
static id focusedWindow(AXUIElementRef a,pid_t pid,bool clipboard) {
    id window=attr(a,kAXFocusedWindowAttribute);
    if (window || !clipboard) return window;
    /* 无辅助功能窗口时仍核对同一个前台窗口，不能只靠进程编号。 */
    NSArray *list=CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));
    for (NSDictionary *w in list)
        if ([w[(id)kCGWindowOwnerPID] intValue]==pid && [w[(id)kCGWindowLayer] intValue]==0) return w[(id)kCGWindowNumber];
    return nil;
}
static void forgetTarget(void) {
    targetPID=0; targetField=targetWindow=nil; targetRange=nil; targetText=nil; shelfWindow=nil;
}
static bool rememberTarget(const char *exclude,NSWindow *shelf) {
    forgetTarget();
    NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
    NSCharacterSet *separators=[NSCharacterSet characterSetWithCharactersInString:@", \n"];
    if ((shelf ? !clipboardAllowed(app) : excluded(app)) || !AXIsProcessTrusted() || IsSecureEventInputEnabled() ||
        [[str(exclude) componentsSeparatedByCharactersInSet:separators] containsObject:app.bundleIdentifier]) return false;
    AXUIElementRef a=appElement(app.processIdentifier);
    id window=focusedWindow(a,app.processIdentifier,shelf!=nil);
    id field=attr(a,kAXFocusedUIElementAttribute);
    CFRelease(a);
    AXUIElementRef element=(__bridge AXUIElementRef)field;
    if (!window || !app.active || [attr(element,kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) return false;
    NSString *text=selectedText(element);
    NSValue *range=fieldRange(field);
    if (!shelf && (!field || !range || !text)) return false;
    shelfWindow=shelf; targetWindow=window;
    targetField=field; targetText=text; targetRange=range; targetPID=app.processIdentifier;
    return true;
}
bool yc_tools_remember(const char *exclude) { return rememberTarget(exclude,nil); }
const char *yc_tools_target(void) {
    if (!targetField) return NULL;
    return [NSRunningApplication runningApplicationWithProcessIdentifier:targetPID].bundleIdentifier.UTF8String;
}
static bool sameTarget(void);
const char *yc_tools_selection(void) {
    return targetField && targetText.length && sameTarget() ? targetText.UTF8String : NULL;
}
char *yc_tools_apps(void) {
    NSMutableArray *items=[NSMutableArray array];
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
        if (app.activationPolicy==NSApplicationActivationPolicyRegular && app.bundleIdentifier && app.localizedName && !excluded(app))
            [items addObject:@{@"id":app.bundleIdentifier,@"name":app.localizedName}];
    }
    NSData *json=[NSJSONSerialization dataWithJSONObject:items options:0 error:NULL];
    return json ? strdup([[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding].UTF8String) : NULL;
}
char *yc_tools_convert(const char *text,const char *mode) {
    if (!text) return NULL;
    NSString *transform=[str(mode) isEqual:@"traditional"] ? @"Simplified-Traditional" :
        [str(mode) isEqual:@"simplified"] ? @"Traditional-Simplified" : nil;
    if (!transform) return strdup(text);
    NSString *value=[str(text) stringByApplyingTransform:transform reverse:NO];
    return strdup(value.UTF8String ?: text);
}
static bool sameTarget(void) {
    NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
    if (!targetWindow || !app || targetPID!=app.processIdentifier || !AXIsProcessTrusted() || IsSecureEventInputEnabled()) return false;
    AXUIElementRef a=appElement(targetPID);
    id window=focusedWindow(a,targetPID,shelfWindow!=nil);
    id field=attr(a,kAXFocusedUIElementAttribute);
    CFRelease(a);
    AXUIElementRef element=(__bridge AXUIElementRef)field;
    if (![targetWindow isEqual:window] || (targetField && ![targetField isEqual:field]) ||
        [attr(element,kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) return false;
    return (!targetRange || [targetRange isEqual:fieldRange(field)]) &&
        (!targetText || [targetText isEqual:selectedText(element)]) && app.active;
}
bool yc_tools_insert(const char *text) {
    if (!text || !*text || !targetRange || !targetText || !sameTarget()) return false;
    BOOL ok=AXUIElementSetAttributeValue((__bridge AXUIElementRef)targetField,kAXSelectedTextAttribute,
                                        (__bridge CFTypeRef)str(text))==kAXErrorSuccess;
    if (ok) forgetTarget();
    return ok;
}

/* 收起非激活面板，交还键盘。粘贴只发给原应用，不向系统广播。 */
static bool pasteBoard(NSPasteboard *pb) {
    NSInteger change=pb.changeCount;
    if (!targetPID || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=targetPID ||
        ![pb availableTypeFromArray:@[@"com.rayelzz.rcode.copy"]]) return false;
    CGEventRef down=CGEventCreateKeyboardEvent(NULL,kVK_ANSI_V,true),up=CGEventCreateKeyboardEvent(NULL,kVK_ANSI_V,false);
    bool ok=down && up;
    if (ok) {
        CGEventSetFlags(down,kCGEventFlagMaskCommand);
        CGEventSetFlags(up,kCGEventFlagMaskCommand);
        /* 在面板里搜索时它会临时持有键盘，收起后才能核对原输入框。 */
        bool visible=shelfWindow.visible;
        [shelfWindow orderOut:nil];
        ok=sameTarget() && pb.changeCount==change;
        if (ok) {
            CGEventPostToPid(targetPID,down);
            CGEventPostToPid(targetPID,up);
            forgetTarget();
        } else if (visible && NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==targetPID)
            [shelfWindow orderFrontRegardless];
    }
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    return ok;
}

bool yc_tools_paste(void) { return pasteBoard(NSPasteboard.generalPasteboard); }

/* 单个修饰键先等组合键成形。长按开始后，释放只结束原动作。 */
static NSTimer *holdTimer,*tapTimer;
static NSString *downKey,*heldAction,*previousKey;
static unsigned short downCode;
static NSEventModifierFlags downMods;
static yc_system_action hotkeySend;
static bool shortcutAllowed(NSString *action) {
    NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
    return [action isEqual:@"clipboard"] ? clipboardAllowed(app) : !excluded(app);
}
static NSString *shortcut(NSString *mode,NSString *key) {
    if (!key) return nil;
    id value=shortcuts[[NSString stringWithFormat:@"%@:%@",mode,key]];
    if (![value isKindOfClass:NSString.class]) return nil;
    return [@[@"shot",@"scroll",@"ocr",@"shotTranslate",@"record",@"pause",@"stop",@"input",
              @"voice",@"notes",@"newNote",@"clipboard"] containsObject:value] ? value : nil;
}
static void releaseKey(BOOL tap) {
    [holdTimer invalidate]; holdTimer=nil;
    NSString *key=downKey;
    downKey=nil; downMods=0;
    if (heldAction) {
        if ([heldAction isEqual:@"voice"]) hotkeySend("voiceRelease",NULL,NULL);
        heldAction=nil;
        return;
    }
    if (!tap || !key) return;
    NSString *single=shortcut(@"tap",key), *twice=shortcut(@"double",key);
    if (twice && [previousKey isEqual:key] && tapTimer.valid) {
        [tapTimer invalidate]; tapTimer=nil;
        previousKey=nil;
        if (shortcutAllowed(twice)) hotkeySend(twice.UTF8String,NULL,NULL);
    } else if (twice) {
        [tapTimer invalidate];
        previousKey=key;
        tapTimer=[NSTimer scheduledTimerWithTimeInterval:0.30 repeats:NO block:^(NSTimer *timer) {
            if (single && shortcutAllowed(single)) hotkeySend(single.UTF8String,NULL,NULL);
            previousKey=nil;
        }];
    } else if (single && shortcutAllowed(single)) hotkeySend(single.UTF8String,NULL,NULL);
}
static void pressKey(NSString *key,unsigned short code) {
    if (!key) return;
    NSString *hold=shortcut(@"hold",key);
    if (!hold && !shortcut(@"tap",key) && !shortcut(@"double",key)) return;
    downKey=key; downCode=code;
    if (hold) holdTimer=[NSTimer scheduledTimerWithTimeInterval:0.36 repeats:NO block:^(NSTimer *timer) {
        if (!downKey || !shortcutAllowed(hold)) return;
        heldAction=hold;
        [tapTimer invalidate]; previousKey=nil;
        hotkeySend([hold isEqual:@"voice"] ? "voiceHold" : hold.UTF8String,NULL,NULL);
    }];
}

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
static NSEventModifierFlags shortcutMods(NSEvent *e) {
    NSEventModifierFlags mask=NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption|NSEventModifierFlagShift;
    if (e.keyCode<96) mask|=NSEventModifierFlagFunction;
    return e.modifierFlags&mask;
}

static NSEventModifierFlags modifierBit(unsigned short code) {
    switch (code) {
        case 54: case 55: return NSEventModifierFlagCommand;
        case 56: case 60: return NSEventModifierFlagShift;
        case 58: case 61: return NSEventModifierFlagOption;
        case 59: case 62: return NSEventModifierFlagControl;
        case 63: return NSEventModifierFlagFunction;
        default: return 0;
    }
}

static NSString *shortcutName(NSEvent *e) {
    NSEventModifierFlags f=shortcutMods(e);
    BOOL flags=e.type==NSEventTypeFlagsChanged;
    if (flags && !(f & modifierBit(e.keyCode))) return nil;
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
static bool endsShortcut(NSEvent *e, unsigned short code, NSEventModifierFlags mods) {
    return (e.type==NSEventTypeKeyUp && e.keyCode==code) ||
           (e.type==NSEventTypeFlagsChanged && (e.modifierFlags&mods)!=mods);
}

static void keyEvent(NSEvent *e) {
    if (e.type!=NSEventTypeFlagsChanged && e.isARepeat) return;
    if (downKey && endsShortcut(e,downCode,downMods)) { releaseKey(YES); return; }
    if (e.type==NSEventTypeKeyUp) return;
    if (e.type==NSEventTypeFlagsChanged) {
        if (!(e.modifierFlags & modifierBit(e.keyCode))) return;
        if (downKey && !modifierBit(downCode)) return;
    }
    if (downKey) releaseKey(NO);
    if (!clipboardAllowed(NSWorkspace.sharedWorkspace.frontmostApplication)) return;
    pressKey(shortcutName(e),e.keyCode);
    if (downKey) downMods=shortcutMods(e);
}

static id shortcutMonitor, shortcutFocus;
static NSString *candidate;
static unsigned short candidateCode;
static NSEventModifierFlags candidateMods;
static int captureState;

static void recordEvent(NSEvent *e) {
    if (captureState!=YC_KEY_WAIT || (e.type!=NSEventTypeFlagsChanged && e.isARepeat)) return;
    if (candidate && endsShortcut(e,candidateCode,candidateMods)) { captureState=YC_KEY_DONE; return; }
    if (e.type==NSEventTypeKeyUp) return;
    if (e.type==NSEventTypeKeyDown) {
        if (e.keyCode==kVK_Escape) { captureState=YC_KEY_CANCEL; return; }
        if (e.keyCode==kVK_Delete && !shortcutMods(e)) { captureState=YC_KEY_CLEAR; return; }
    }
    if (candidate && !modifierBit(candidateCode)) return;
    NSString *key=shortcutName(e);
    if (key) {
        candidate=key; candidateCode=e.keyCode; candidateMods=shortcutMods(e);
    } else if (e.type==NSEventTypeKeyDown) {
        candidate=nil;
        captureState=YC_KEY_INVALID;
    }
}

void yc_tools_record_shortcut(void *window) {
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

int yc_tools_read_shortcut(char *key, size_t cap) {
    if (cap && ![candidate getCString:key maxLength:cap encoding:NSUTF8StringEncoding]) key[0]=0;
    int result=captureState;
    if (result!=YC_KEY_WAIT) { captureState=YC_KEY_WAIT; candidate=nil; }
    return result;
}

static NSArray *watchPreferences;
void yc_tools_unwatch(void) {
    releaseKey(NO);
    [tapTimer invalidate]; tapTimer=nil;
    previousKey=nil; watchPreferences=nil;
    ++generation;
    selectedField=nil;
    if (mouse) [NSEvent removeMonitor:mouse];
    if (keys) [NSEvent removeMonitor:keys];
    [pasteTimer invalidate];
    mouse=keys=pasteTimer=nil;
}

/* 快速划选时，同一轮事件循环里读取的实时鼠标位置可能已是终点。取每个事件自己的位置。 */
static NSPoint eventPoint(NSEvent *event) {
    if (!event.CGEvent) return NSEvent.mouseLocation;
    CGPoint p=CGEventGetLocation(event.CGEvent);
    return NSMakePoint(p.x,NSMaxY(NSScreen.screens.firstObject.frame)-p.y);
}
typedef struct { NSPoint down; BOOL pressed,dragged; } SelectionGesture;
static bool selectedGesture(SelectionGesture *gesture,NSEventType type,NSPoint point,NSInteger clicks) {
    if (type==NSEventTypeLeftMouseDown) {
        *gesture=(SelectionGesture){point,YES,NO};
    } else if (type==NSEventTypeLeftMouseDragged) {
        gesture->dragged=YES;
    } else if (type==NSEventTypeLeftMouseUp) {
        bool selected=gesture->pressed && (clicks>=2 || (gesture->dragged &&
            hypot(point.x-gesture->down.x,point.y-gesture->down.y)>=3));
        *gesture=(SelectionGesture){0};
        return selected;
    } else if (type!=NSEventTypeScrollWheel) *gesture=(SelectionGesture){0};
    return false;
}
static void watchSelection(void) {
    if (mouse) { [NSEvent removeMonitor:mouse]; mouse=nil; }
    ++generation;
    if (![watchPreferences.firstObject boolValue]) return;
    __block SelectionGesture gesture={0};
    NSEventMask events=NSEventMaskLeftMouseDown|NSEventMaskLeftMouseDragged|NSEventMaskLeftMouseUp|
        NSEventMaskRightMouseDown|NSEventMaskOtherMouseDown|NSEventMaskScrollWheel;
    mouse=[NSEvent addGlobalMonitorForEventsMatchingMask:events handler:^(NSEvent *event) {
        if (event.type!=NSEventTypeLeftMouseDragged && event.type!=NSEventTypeLeftMouseUp) ++generation;
        NSPoint point=(event.type==NSEventTypeLeftMouseUp || event.type==NSEventTypeLeftMouseDown) ? eventPoint(event) : NSZeroPoint;
        if (selectedGesture(&gesture,event.type,point,event.type==NSEventTypeLeftMouseUp ? event.clickCount : 0))
            readSelection(false,true,point,hotkeySend);
    }];
}

static void watchKeys(void) {
    if (keys) { [NSEvent removeMonitor:keys]; keys=nil; }
    BOOL autoSelect=[watchPreferences.firstObject boolValue];
    if (shortcuts.count || autoSelect) keys=[NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskKeyDown|NSEventMaskKeyUp|
        NSEventMaskFlagsChanged handler:^(NSEvent *event) {
            if (event.type==NSEventTypeKeyDown) ++generation;
            if (autoSelect && event.type==NSEventTypeKeyUp &&
                ((event.keyCode==kVK_ANSI_A && (event.modifierFlags&NSEventModifierFlagCommand)) ||
                 ((event.modifierFlags&NSEventModifierFlagShift) && event.keyCode>=kVK_LeftArrow && event.keyCode<=kVK_UpArrow)))
                readSelection(false,false,NSEvent.mouseLocation,hotkeySend);
            if (shortcuts.count) keyEvent(event);
        }];
}

void yc_tools_watch(bool enabled, bool clipboard, bool plain, yc_system_image image, const char *exclude, const char *bindings, yc_system_action send) {
    if (!bindings || !*bindings) bindings=YC_TOOL_DEFAULT_KEYS;
    NSArray *current=@[@(enabled),@(clipboard),@(plain),str(exclude),str(bindings)];
    if ([watchPreferences isEqual:current]) return;
    yc_tools_unwatch();
    hotkeySend=send;
    watchPreferences=current;
    blocked=[NSSet setWithArray:[str(exclude) componentsSeparatedByCharactersInSet:
        [NSCharacterSet characterSetWithCharactersInString:@", \n"]]];
    watchSelection();
    NSData *data=[str(bindings) dataUsingEncoding:NSUTF8StringEncoding];
    id obj=data.length ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
    shortcuts=[obj isKindOfClass:NSDictionary.class] ? obj : nil;
    watchKeys();
    if (clipboard) {
        lastChange=NSPasteboard.generalPasteboard.changeCount;
        pasteTimer=[NSTimer scheduledTimerWithTimeInterval:0.45 repeats:YES block:^(NSTimer *t) {
            NSPasteboard *pb=NSPasteboard.generalPasteboard;
            if (lastChange==pb.changeCount) return;
            lastChange=pb.changeCount;
            NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
            if (excluded(app) || [pb availableTypeFromArray:@[@"org.nspasteboard.ConcealedType",@"org.nspasteboard.TransientType",
                @"org.nspasteboard.AutoGeneratedType",@"com.agilebits.onepassword",@"com.rayelzz.rcode.copy"]]) return;
            if (!plain && [pb availableTypeFromArray:@[NSPasteboardTypeFileURL]]) {
                NSArray *urls=[pb readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
                NSMutableArray *paths=[NSMutableArray array];
                for (NSURL *url in urls) if (url.path.length) [paths addObject:url.path];
                NSData *data=[NSJSONSerialization dataWithJSONObject:paths options:0 error:NULL];
                if (paths.count && data.length && data.length<=(128u<<10) && pb.changeCount==lastChange)
                    send("clipFiles",[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String,app.bundleIdentifier.UTF8String);
                return;
            }
            if (!plain && image && [pb availableTypeFromArray:@[NSPasteboardTypePNG,NSPasteboardTypeTIFF]]) {
                NSData *png=[pb dataForType:NSPasteboardTypePNG];
                if (!png) {
                    NSData *tiff=[pb dataForType:NSPasteboardTypeTIFF];
                    if (!tiff.length || tiff.length>(64u<<20)) return;
                    NSBitmapImageRep *rep=[NSBitmapImageRep imageRepWithData:tiff];
                    if (rep.pixelsWide*rep.pixelsHigh>32000000) return;
                    png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                }
                if (png.length && png.length<=(24u<<20) && pb.changeCount==lastChange)
                    image(png.bytes,png.length,app.bundleIdentifier.UTF8String);
                return;
            }
            NSString *s=[pb stringForType:NSPasteboardTypeString];
            if (pb.changeCount==lastChange && s.length && [s lengthOfBytesUsingEncoding:NSUTF8StringEncoding]<=(128u<<10))
                send("clipText",s.UTF8String,app.bundleIdentifier.UTF8String);
        }];
    }
}

void yc_tools_desktop(const char *action, const char *text, const char *source, yc_system_action send) {
    NSString *op=str(action);
    if ([op isEqual:@"readSelection"]) { readSelection(true,false,NSEvent.mouseLocation,send); return; }
    if ([op isEqual:@"permissionChanged"]) {
        if (watchPreferences) { watchSelection(); watchKeys(); }
        return;
    }
    if ([op isEqual:@"replace"]) {
        NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
        id current=nil;
        if (source && !excluded(app) && selectedPid==app.processIdentifier && [selection(app,&current) isEqual:str(source)] &&
            [selectedField isEqual:current] && [selectedRange isEqual:fieldRange(current)] && app.active && !AXUIElementSetAttributeValue((__bridge AXUIElementRef)current,
            kAXSelectedTextAttribute,(__bridge CFTypeRef)str(text))) {
            selectedField=nil;
            return;
        }
        send("desktopFailed",NULL,NULL);
        return;
    }
    send("desktopFailed",NULL,NULL);
}

char *yc_tools_key(const char *text) {
    @autoreleasepool {
        NSString *value=str(text).precomposedStringWithCompatibilityMapping;
        NSArray *parts=[value.lowercaseString componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSMutableArray *words=[NSMutableArray array];
        for (NSString *s in parts) if (s.length) [words addObject:s];
        return strdup([words componentsJoinedByString:@" "].UTF8String);
    }
}

static BOOL showingBar;
static void positionNear(void *window,const char *position,NSPoint mousePos) {
    NSWindow *w=(__bridge NSWindow *)window;
    NSScreen *screen=NSScreen.mainScreen;
    for (NSScreen *s in NSScreen.screens) if (NSPointInRect(mousePos,s.frame)) screen=s;
    NSRect r=screen.visibleFrame;
    CGFloat x=MIN(NSMaxX(r)-w.frame.size.width,MAX(NSMinX(r),mousePos.x-(showingBar ? w.frame.size.width/2 : 36)));
    CGFloat y=mousePos.y-(showingBar ? 12 : 18)-w.frame.size.height;
    if ([str(position) isEqual:@"above"] || (y<NSMinY(r) && ![str(position) isEqual:@"below"]))
        y=MIN(mousePos.y+18,NSMaxY(r)-w.frame.size.height);
    [w setFrameOrigin:NSMakePoint(x,MAX(NSMinY(r),y))];
    [w orderFrontRegardless];
}
void yc_tools_position(void *window,const char *position) {
    showingBar=NO;
    positionNear(window,position,NSEvent.mouseLocation);
}
/* 退出全屏选区后，保留可继续编辑的原图。给旁边的文字窗口留出空间。 */
char *yc_tools_capture_review(void *window,float x,float y,float width,float height,int toolbar) {
    NSWindow *w=(__bridge NSWindow *)window;
    NSRect bounds=(w.screen ?: NSScreen.mainScreen).visibleFrame;
    if (width>0 && height>0) {
        /* 优先并排。窄屏先用紧凑工具栏，仍放不下时给下方的结果卡留出空间。 */
        CGFloat side=428+20,room=NSWidth(bounds)-side;
        BOOL horizontal=room>=toolbar-80;
        CGFloat ww=MIN(horizontal ? room : NSWidth(bounds),MAX(toolbar,width+24));
        CGFloat maxHeight=NSHeight(bounds)*.78;
        if (!horizontal) maxHeight=MIN(maxHeight,MAX(280,NSHeight(bounds)-400));
        CGFloat wh=MIN(maxHeight,MAX(300,height*MIN(1,(ww-24)/width)+155));
        CGFloat left=NSMinX(w.frame)+x+(width-ww)/2;
        CGFloat top=NSMaxY(w.frame)-y+40;
        if (!horizontal) top=NSMaxY(bounds);
        else if (left+ww>NSMaxX(bounds)-side && left<NSMinX(bounds)+side)
            left=NSMidX(bounds)>left+ww/2 ? NSMaxX(bounds)-side-ww : NSMinX(bounds)+side;
        NSRect frame=NSMakeRect(MAX(NSMinX(bounds),MIN(left,NSMaxX(bounds)-ww)),
                                MAX(NSMinY(bounds),MIN(top-wh,NSMaxY(bounds)-wh)),ww,wh);
        w.contentMinSize=NSMakeSize(MIN(ww,toolbar-80),MIN(wh,280));
        w.styleMask|=NSWindowStyleMaskResizable;
        w.hasShadow=YES;
        yc_tools_controls(window,false);
        [w setFrame:frame display:NO];
        if (!getenv("YCODE_SELFTEST")) [w makeKeyAndOrderFront:nil];
    }
    return strdup(NSStringFromRect(w.frame).UTF8String);
}

static BOOL cardActive,aboveCard;
static NSRect cardSource;
static NSPoint cardAnchor;
static NSString *cardPlacement;
static bool inMenu;
bool yc_tools_card_begin(void *window,const char *placement,int x,int y,int pid,const char *beside) {
    if (pid>0 && NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid) return false;
    NSWindow *w=(__bridge NSWindow *)window;
    cardActive=true;
    cardSource=beside ? NSRectFromString(str(beside)) : NSZeroRect;
    cardAnchor=!NSIsEmptyRect(cardSource) ? NSMakePoint(NSMidX(cardSource),NSMidY(cardSource)) :
               pid>0 ? NSMakePoint(x,y) : NSEvent.mouseLocation;
    cardPlacement=str(placement);
    w.contentMinSize=NSMakeSize(1,1);
    w.contentMaxSize=NSMakeSize(100000,100000);
    w.hasShadow=YES;
    yc_tools_controls(window,false);
    return true;
}

void yc_tools_card_resize(void *window,bool bar,int width,int height) {
    NSWindow *w=(__bridge NSWindow *)window;
    BOOL initial=cardPlacement!=nil;
    if (!initial && w.frame.size.width==width && w.frame.size.height==height && showingBar==bar) return;
    NSPoint point=initial ? cardAnchor : NSMakePoint(NSMidX(w.frame),NSMidY(w.frame));
    NSScreen *display=w.screen ?: NSScreen.mainScreen;
    for (NSScreen *s in NSScreen.screens) if (NSPointInRect(point,s.frame)) display=s;
    NSRect r=display.visibleFrame;
    CGFloat x=initial ? point.x-(bar ? width/2 : 36) : NSMinX(w.frame);
    BOOL above=initial ? [cardPlacement isEqual:@"above"] : aboveCard;
    CGFloat edge=initial ? point.y : above ? NSMinY(w.frame)-18 : NSMaxY(w.frame)+12;
    CGFloat y=above ? edge+18 : edge-12-height;
    if (y<NSMinY(r) && ![cardPlacement isEqual:@"below"] && edge+18+height<=NSMaxY(r)) {
        above=YES; y=edge+18;
    } else if (y+height>NSMaxY(r) && edge-12-height>=NSMinY(r)) {
        above=NO; y=edge-12-height;
    }
    if (initial && !NSIsEmptyRect(cardSource)) {
        CGFloat right=NSMaxX(r)-NSMaxX(cardSource),left=NSMinX(cardSource)-NSMinX(r);
        above=NO;
        if (MAX(right,left)>=width+10) {
            x=right>=width+10 ? NSMaxX(cardSource)+10 : NSMinX(cardSource)-width-10;
            y=NSMaxY(cardSource)-height;
        } else {
            x=NSMidX(cardSource)-width/2;
            above=NSMaxY(r)-NSMaxY(cardSource)>NSMinY(cardSource)-NSMinY(r);
            y=above ? NSMaxY(cardSource)+10 : NSMinY(cardSource)-height-10;
        }
    }
    aboveCard=above; showingBar=bar; cardPlacement=nil;
    NSRect frame=NSMakeRect(MAX(NSMinX(r),MIN(x,NSMaxX(r)-width)),
                            MAX(NSMinY(r),MIN(y,NSMaxY(r)-height)),width,height);
    [w setFrame:frame display:NO];
    if (initial && !getenv("YCODE_SELFTEST")) [w orderFrontRegardless];
}

/* 小卡片放不下完整的语言列表，菜单在系统浮层中展开。 */
@interface RCodeCardMenu : NSObject
@property NSInteger choice;
@end
@implementation RCodeCardMenu
- (void)selectItem:(NSMenuItem *)sender { self.choice=sender.tag; }
@end
int yc_tools_popup(const char *const *titles,int count,int checked) {
    RCodeCardMenu *target=[RCodeCardMenu new];
    target.choice=-1;
    NSMenu *menu=[NSMenu new];
    menu.autoenablesItems=NO;
    for (int i=0;i<count;i++) if (titles[i]) {
        NSMenuItem *item=[menu addItemWithTitle:str(titles[i]) action:@selector(selectItem:) keyEquivalent:@""];
        item.tag=i; item.target=target;
        if (i==checked) item.state=NSControlStateValueOn;
    }
    inMenu=true;
    [menu popUpMenuPositioningItem:nil atLocation:NSEvent.mouseLocation inView:nil];
    inMenu=false;
    return (int)target.choice;
}
bool yc_tools_editable(void) {
    Boolean writable=false;
    return targetField && sameTarget() &&
        AXUIElementIsAttributeSettable((__bridge AXUIElementRef)targetField,kAXSelectedTextAttribute,&writable)==kAXErrorSuccess && writable;
}

bool yc_tools_copy(const char *text) {
    NSPasteboardItem *item=[NSPasteboardItem new];
    if (![item setString:str(text) forType:NSPasteboardTypeString]) return false;
    [item setString:@"1" forType:@"com.rayelzz.rcode.copy"];
    [NSPasteboard.generalPasteboard clearContents];
    return [NSPasteboard.generalPasteboard writeObjects:@[item]];
}
void yc_tools_speak(const char *text) {
    if (!speaker) speaker=[AVSpeechSynthesizer new];
    [speaker stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
    AVSpeechUtterance *part=[AVSpeechUtterance speechUtteranceWithString:str(text)];
    [speaker speakUtterance:part];
}
void yc_tools_reveal(const char *path) {
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:str(path)]]];
}
char *yc_tools_pick(const char *ext) {
    NSOpenPanel *picker=[NSOpenPanel openPanel];
    picker.canChooseDirectories=!ext;
    picker.canChooseFiles=ext!=NULL;
    if ([picker runModal]!=NSModalResponseOK || (ext && ![picker.URL.pathExtension.lowercaseString isEqual:str(ext)])) return NULL;
    return strdup(picker.URL.path.fileSystemRepresentation);
}
/* 由语音窗口持有录音设备。只有点击录音后才申请麦克风权限。 */
static AVAudioRecorder *recorder;
bool yc_tools_listen(const char *root) {
    if (recorder) return false;
    AVAuthorizationStatus permission=[AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
    if (permission==AVAuthorizationStatusNotDetermined) {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {}];
        return false;
    }
    if (permission!=AVAuthorizationStatusAuthorized) return false;
    NSString *folder=[str(root) stringByAppendingPathComponent:@"toolbox/data/recordings"];
    if (![NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:YES
        attributes:@{NSFilePosixPermissions:@0700} error:NULL]) return false;
    NSString *file=[folder stringByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"wav"]];
    NSDictionary *fmt=@{ AVFormatIDKey:@(kAudioFormatLinearPCM), AVSampleRateKey:@16000,
        AVNumberOfChannelsKey:@1, AVLinearPCMBitDepthKey:@16, AVLinearPCMIsBigEndianKey:@NO, AVLinearPCMIsFloatKey:@NO };
    recorder=[[AVAudioRecorder alloc] initWithURL:[NSURL fileURLWithPath:file] settings:fmt error:NULL];
    recorder.meteringEnabled=YES;
    if ([recorder record]) return true;
    recorder=nil;
    return false;
}
char *yc_tools_finish_audio(void) {
    if (!recorder) return NULL;
    [recorder stop];
    char *path=strdup(recorder.url.path.fileSystemRepresentation);
    recorder=nil;
    return path;
}

bool yc_tools_copy_image(const char *path) {
    NSData *png=[NSData dataWithContentsOfFile:str(path)];
    if (!png) return false;
    NSPasteboardItem *item=[NSPasteboardItem new];
    [item setData:png forType:NSPasteboardTypePNG];
    [item setString:@"1" forType:@"com.rayelzz.rcode.copy"];
    [NSPasteboard.generalPasteboard clearContents];
    return [NSPasteboard.generalPasteboard writeObjects:@[item]];
}

bool yc_tools_export(const char *name,const char *text) {
    NSSavePanel *panel=[NSSavePanel savePanel];
    panel.nameFieldStringValue=[[str(name) stringByReplacingOccurrencesOfString:@"/" withString:@"-"] stringByAppendingPathExtension:@"md"];
    if ([panel runModal]!=NSModalResponseOK) return true;
    return [str(text) writeToURL:panel.URL atomically:YES encoding:NSUTF8StringEncoding error:NULL];
}
void yc_tools_copy_rich(const char *text) {
    if (@available(macOS 12,*)) {
        NSAttributedString *doc=[[NSAttributedString alloc] initWithMarkdownString:str(text) options:nil baseURL:nil error:NULL];
        NSData *rtf=[doc RTFFromRange:NSMakeRange(0,doc.length) documentAttributes:@{}];
        if (rtf) {
            NSPasteboardItem *item=[NSPasteboardItem new];
            [item setData:rtf forType:NSPasteboardTypeRTF];
            [item setString:doc.string forType:NSPasteboardTypeString];
            [item setString:@"1" forType:@"com.rayelzz.rcode.copy"];
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard writeObjects:@[item]];
            return;
        }
    }
    yc_tools_copy(text);
}
bool yc_tools_copy_files(const char *json) {
    NSData *data=[str(json) dataUsingEncoding:NSUTF8StringEncoding];
    id files=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
    if (![files isKindOfClass:NSArray.class] || ![files count]) return false;
    NSMutableArray *items=[NSMutableArray array];
    for (id path in files) {
        if (![path isKindOfClass:NSString.class] || ![path isAbsolutePath] || ![NSFileManager.defaultManager fileExistsAtPath:path]) return false;
        NSPasteboardItem *item=[NSPasteboardItem new];
        [item setString:[NSURL fileURLWithPath:path].absoluteString forType:NSPasteboardTypeFileURL];
        [item setString:@"1" forType:@"com.rayelzz.rcode.copy"];
        [items addObject:item];
    }
    [NSPasteboard.generalPasteboard clearContents];
    return [NSPasteboard.generalPasteboard writeObjects:items];
}

/* 折叠到语音或录制胶囊时记住原来的窗口位置，恢复时不改变录屏选区。 */
void yc_tools_controls(void *window,bool show) {
    NSWindow *w=(__bridge NSWindow *)window;
    w.level=show ? NSNormalWindowLevel : NSFloatingWindowLevel;
    for (int i=0;i<3;i++) [w standardWindowButton:i].hidden=!show;
}
void yc_tools_compact(void *window,int mode,int width,int height) {
    NSWindow *w=(__bridge NSWindow *)window;
    static NSRect saved;
    static BOOL compact;
    static NSSize minSize;
    if ((mode!=0)==compact || !w) return;
    compact=mode!=0;
    if (compact) {
        saved=w.frame;
        minSize=w.contentMinSize;
        w.contentMinSize=NSMakeSize(width,height);
        w.contentMaxSize=NSMakeSize(width,height);
        NSRect bounds=w.screen.visibleFrame;
        NSRect frame=NSMakeRect(NSMidX(saved)-width/2,NSMaxY(saved)-height,width,height);
        if (mode==2) frame.origin=NSMakePoint(NSMidX(bounds)-width/2,NSMinY(bounds)+48);
        if (mode==3) frame.origin=NSMakePoint(NSMidX(bounds)-width/2,NSMaxY(bounds)-height-12);
        frame.origin.x=MAX(NSMinX(bounds),MIN(frame.origin.x,NSMaxX(bounds)-width));
        frame.origin.y=MAX(NSMinY(bounds),MIN(frame.origin.y,NSMaxY(bounds)-height));
        w.level=NSFloatingWindowLevel;
        [w setFrame:frame display:YES];
    } else {
        w.contentMaxSize=NSMakeSize(100000,100000);
        w.contentMinSize=minSize;
        [w setFrame:saved display:YES];
    }
    yc_tools_controls(window,!compact);
}
static bool stayOpen;
void yc_tools_hold(bool hold) { stayOpen=hold; }
int yc_tools_detect(const char *text) {
    if (!text || !*text) return -1;
    @autoreleasepool {
        NSString *value=str(text);
        if (value.length>1024) value=[value substringToIndex:1024];
        return yc_language_index([NLLanguageRecognizer dominantLanguageForString:value].UTF8String);
    }
}
void yc_tools_dismiss_outside(void *window,void (*close)(void)) {
    __weak NSWindow *target=(__bridge NSWindow *)window;
    [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown|NSEventMaskRightMouseDown|NSEventMaskOtherMouseDown|
        NSEventMaskScrollWheel|NSEventMaskKeyDown handler:^(NSEvent *event) {
        NSWindow *panel=target;
        if (inMenu || !panel.isVisible) return;
        BOOL escape=event.type==NSEventTypeKeyDown && event.keyCode==kVK_Escape;
        if (stayOpen && (!escape || !NSIsEmptyRect(cardSource))) return;
        if (event.type==NSEventTypeScrollWheel || event.type==NSEventTypeKeyDown) {
            if (!showingBar && !escape) return;
        } else if (NSPointInRect(NSEvent.mouseLocation,panel.frame)) return;
        [panel orderOut:nil];
        if (cardActive && close) close();
    }];
    [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidActivateApplicationNotification
        object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *notice) {
            if (showingBar) [target orderOut:nil];
        }];
}
bool yc_tools_shelf(void *window,const char *exclude) {
    NSWindow *w=(__bridge NSWindow *)window;
    bool ready=rememberTarget(exclude,w);
    NSScreen *display=NSScreen.mainScreen;
    for (NSScreen *s in NSScreen.screens) if (NSPointInRect(NSEvent.mouseLocation,s.frame)) display=s;
    NSRect area=display.visibleFrame;
    [w setFrame:NSMakeRect(NSMinX(area)+10,NSMinY(area)+12,NSWidth(area)-20,MIN(356,NSHeight(area))) display:YES];
    [w orderFrontRegardless];
    return ready;
}
float yc_tools_meter(void) {
    if (!recorder.recording) return 0;
    [recorder updateMeters];
    return fminf(1,powf(10,[recorder peakPowerForChannel:0]/30));
}
char *yc_tools_clipboard_text(void) {
    NSString *value=[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    return value.length && [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]<=(128u<<10) ? strdup(value.UTF8String) : NULL;
}
