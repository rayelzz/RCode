/* 网页、阅读器和嵌套编辑器可能只在鼠标下的子节点、父节点或选区范围上提供文字。
 * 不发送复制按键，不改剪贴板，也不把整段控件内容当作选区。 */
#include "os/tool_selection.h"
#import <ApplicationServices/ApplicationServices.h>

typedef struct { int left; double end; } Budget;
static bool take(Budget *b) {
    return b->left-- > 0 && NSProcessInfo.processInfo.systemUptime<b->end;
}
static id attribute(id node,CFStringRef key,Budget *b) {
    if (!node || !take(b)) return nil;
    CFTypeRef value=NULL;
    if (AXUIElementCopyAttributeValue((__bridge AXUIElementRef)node,key,&value)!=kAXErrorSuccess) return nil;
    return CFBridgingRelease(value);
}
static BOOL element(id value) {
    return value && CFGetTypeID((__bridge CFTypeRef)value)==AXUIElementGetTypeID();
}
static BOOL secure(id v,Budget *b) {
    return [attribute(v,kAXSubroleAttribute,b) isEqual:@"AXSecureTextField"];
}
static NSString *plain(id value) {
    if ([value isKindOfClass:NSAttributedString.class]) value=[value string];
    return [value isKindOfClass:NSString.class] ? value : nil;
}
static BOOL nonempty(NSString *s) {
    return s.length && s.length<=131072 && [s lengthOfBytesUsingEncoding:NSUTF8StringEncoding]<=131072 &&
        [s rangeOfCharacterFromSet:NSCharacterSet.whitespaceAndNewlineCharacterSet.invertedSet].location!=NSNotFound;
}
static BOOL validRange(id value,CFRange *r) {
    if (!value || CFGetTypeID((__bridge CFTypeRef)value)!=AXValueGetTypeID()) return NO;
    AXValueRef ref=(__bridge AXValueRef)value;
    return AXValueGetType(ref)==kAXValueCFRangeType && AXValueGetValue(ref,kAXValueCFRangeType,r) &&
        r->location>=0 && r->length>=0 && r->length<=131072 && r->location<=LONG_MAX-r->length;
}
static NSString *fragment(id node,CFStringRef key,id range,Budget *b) {
    if (!take(b)) return nil;
    CFTypeRef result=NULL;
    if (AXUIElementCopyParameterizedAttributeValue((__bridge AXUIElementRef)node,key,
        (__bridge CFTypeRef)range,&result)!=kAXErrorSuccess) return nil;
    return plain(CFBridgingRelease(result));
}

static NSString *selected(id node,Budget *b) {
    NSString *text=plain(attribute(node,kAXSelectedTextAttribute,b));
    id range=attribute(node,kAXSelectedTextRangeAttribute,b);
    CFRange r;
    BOOL single=validRange(range,&r);
    if (nonempty(text) && (!range || (single && r.length>0))) return text;
    /* Safari 等网页视图可能仅提供文本标记范围。 */
    if (!single || !r.length) {
        id marker=attribute(node,kAXSelectedTextMarkerRangeAttribute,b);
        if (marker) {
            NSString *web=fragment(node,kAXStringForTextMarkerRangeParameterizedAttribute,marker,b);
            if (!web) web=fragment(node,kAXAttributedStringForTextMarkerRangeParameterizedAttribute,marker,b);
            if (nonempty(web)) return web;
        }
    }
    NSArray *ranges=single && r.length ? @[range] : attribute(node,kAXSelectedTextRangesAttribute,b);
    if (![ranges isKindOfClass:NSArray.class] || !ranges.count || ranges.count>16) return nil;
    NSMutableArray *parts=[NSMutableArray array];
    NSString *value=nil;
    for (id piece in ranges) {
        if (!validRange(piece,&r) || !r.length) return nil;
        NSString *part=fragment(node,kAXStringForRangeParameterizedAttribute,piece,b);
        if (part.length!=(NSUInteger)r.length) {
            if (!value) value=plain(attribute(node,kAXValueAttribute,b));
            if ((NSUInteger)(r.location+r.length)>value.length) return nil;
            part=[value substringWithRange:NSMakeRange(r.location,r.length)];
        }
        if (!part.UTF8String) return nil;
        [parts addObject:part];
    }
    NSString *joined=[parts componentsJoinedByString:@"\n"];
    return nonempty(joined) ? joined : nil;
}

static void enqueue(NSMutableArray *queue,id node) {
    if (queue.count<80 && element(node) && ![queue containsObject:node]) [queue addObject:node];
}

NSString *yc_selection_read(pid_t pid,CGPoint point,bool atMouse,id *target) {
    *target=nil;
    if (!AXIsProcessTrusted() || pid<=0) return nil;
    id app=CFBridgingRelease(AXUIElementCreateApplication(pid));
    AXUIElementSetMessagingTimeout((__bridge AXUIElementRef)app,.08f);
    Budget budget={144,NSProcessInfo.processInfo.systemUptime+.35};
    id window=attribute(app,kAXFocusedWindowAttribute,&budget);
    id focus=attribute(app,kAXFocusedUIElementAttribute,&budget);
    if (element(focus)) {
        AXUIElementSetMessagingTimeout((__bridge AXUIElementRef)focus,.08f);
        if (secure(focus,&budget)) return nil;
    }
    NSMutableArray *queue=[NSMutableArray array];
    enqueue(queue,focus);
    if (atMouse) {
        AXUIElementRef hit=NULL;
        AXUIElementCopyElementAtPosition((__bridge AXUIElementRef)app,point.x,point.y,&hit);
        id node=CFBridgingRelease(hit);
        for (int i=0;i<6 && element(node) && ![node isEqual:window] && ![node isEqual:app];i++) {
            AXUIElementSetMessagingTimeout((__bridge AXUIElementRef)node,.08f);
            if (secure(node,&budget)) return nil;
            enqueue(queue,node);
            if ([node isEqual:focus]) break;
            node=attribute(node,kAXParentAttribute,&budget);
        }
    }
    enqueue(queue,window);
    for (NSUInteger i=0;i<queue.count && take(&budget);i++) {
        id node=queue[i];
        AXUIElementRef field=(__bridge AXUIElementRef)node;
        AXUIElementSetMessagingTimeout(field,.08f);
        if (secure(node,&budget)) continue;
        NSString *text=selected(node,&budget);
        if (text) {
            pid_t owner=0;
            if (AXUIElementGetPid(field,&owner)!=kAXErrorSuccess || owner!=pid) return nil;
            id current=attribute(app,kAXFocusedWindowAttribute,&budget);
            if (window && ![window isEqual:current]) return nil;
            id parent=attribute(node,kAXWindowAttribute,&budget);
            if (parent && window && ![parent isEqual:window]) return nil;
            *target=node;
            return text;
        }
        if (queue.count>=80 || !take(&budget)) continue;
        CFArrayRef children=NULL;
        AXUIElementCopyAttributeValues(field,kAXChildrenAttribute,0,32,&children);
        for (id child in CFBridgingRelease(children)) enqueue(queue,child);
    }
    return nil;
}
