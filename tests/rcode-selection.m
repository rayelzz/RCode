/* 隔离的辅助功能树。覆盖网页标记、嵌套控件、多选区和切换窗口，不碰系统剪贴板。 */
#include "os/tool_selection.h"
#import <ApplicationServices/ApplicationServices.h>
#include <assert.h>
#include <stdio.h>

static NSDictionary *tree;
static NSString *probeHit;
static BOOL moved;
static int windowReads;
static AXError readAttribute(AXUIElementRef node,CFStringRef key,CFTypeRef *out) {
    NSString *name=(__bridge NSString *)key;
    id v=tree[(__bridge NSString *)node][name];
    if ([name isEqual:@"AXFocusedWindow"] && moved && windowReads++) v=@"other";
    if (!v) return kAXErrorNoValue;
    *out=CFBridgingRetain(v);
    return kAXErrorSuccess;
}
static AXError readFragment(AXUIElementRef node,CFStringRef key,CFTypeRef parameter,CFTypeRef *result) {
    if (!CFEqual(key,kAXStringForTextMarkerRangeParameterizedAttribute) || !CFEqual(parameter,CFSTR("mark")))
        return kAXErrorNoValue;
    return readAttribute(node,key,result);
}
#define AXIsProcessTrusted() true
#define AXUIElementGetTypeID() CFStringGetTypeID()
#define AXUIElementCreateApplication(pid) CFBridgingRetain(@"app")
#define AXUIElementSetMessagingTimeout(...) ((void)0)
#define AXUIElementGetPid(field,owner) (*(owner)=42,kAXErrorSuccess)
#define AXUIElementCopyAttributeValue readAttribute
#define AXUIElementCopyElementAtPosition(app,x,y,out) (*(out)=(AXUIElementRef)CFBridgingRetain(probeHit))
#define AXUIElementCopyAttributeValues(node,key,start,count,out) readAttribute(node,key,(CFTypeRef *)out)
#define AXUIElementCopyParameterizedAttributeValue readFragment
#import "../src/os/tool_selection_mac.m"

static id range(CFIndex start,CFIndex count) {
    CFRange r=CFRangeMake(start,count);
    return CFBridgingRelease(AXValueCreate(kAXValueCFRangeType,&r));
}
static NSString *readTest(NSDictionary *field) {
    windowReads=0;
    tree=@{@"app":@{@"AXFocusedUIElement":@"focus",@"AXFocusedWindow":@"window"},
           @"focus":@{@"AXChildren":@[@"focus"]},@"window":@{@"AXChildren":@[@"wrapper"]},
           @"wrapper":@{@"AXChildren":@[@"editor"]},@"leaf":@{@"AXParent":@"editor"},@"editor":field};
    id target=nil;
    NSString *s=yc_selection_read(42,CGPointZero,YES,&target);
    assert(!s || [target isEqual:@"editor"]);
    return s;
}
int main(void) {
    @autoreleasepool {
        assert([readTest(@{@"AXSelectedText":[[NSAttributedString alloc] initWithString:@"蓝色"]}) isEqual:@"蓝色"]);
        assert([readTest(@{@"AXValue":@"☁️ blue notebook",@"AXSelectedTextRanges":@[range(3,4),range(8,8)]}) isEqual:@"blue\nnotebook"]);
        probeHit=@"leaf";
        assert([readTest(@{@"AXSelectedTextMarkerRange":@"mark",@"AXStringForTextMarkerRange":@"网页选词"}) isEqual:@"网页选词"]);
        assert(!readTest(@{@"AXSelectedText":@"保密",@"AXSubrole":@"AXSecureTextField"}));
        assert(!readTest(@{@"AXValue":@"未选中的正文"}));
        assert(!readTest(@{@"AXSelectedText":@"空光标",@"AXSelectedTextRange":range(3,0)}));
        assert(!readTest(@{@"AXValue":@"越界",@"AXSelectedTextRange":range(0,20)}));
        assert(!readTest(@{@"AXSelectedText":@"其他窗口",@"AXWindow":@"other"}));
        moved=YES;
        assert(!readTest(@{@"AXSelectedText":@"读取中切换窗口"}));
        puts("嵌套控件、网页、多个选区、空光标、密码框、越界和失焦测试通过");
    }
    return 0;
}
