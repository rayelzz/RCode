/* CUI 只排一个等高的空位，WebKit 负责实际的页面交互。可见范围在外层裁切，
 * 滚动时不改变网页视口的高度，避免页面重排和第二根滚动条。 */
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <QuartzCore/QuartzCore.h>
#include "os/html_view.h"
#include "os/wake.h"

extern const char yc_visual_host[];

@interface RCVisualSlot : NSView <WKNavigationDelegate, WKScriptMessageHandler>
@property(nonatomic,strong) WKWebView *view;
@property(nonatomic,strong) NSString *pageID;
@property(nonatomic,strong) NSString *document;
@property(nonatomic) NSRect page,clip;
@property(nonatomic) BOOL mounted,seen,expanded,failed,blocked;
@property(nonatomic) BOOL ready;
@property(nonatomic) int height,restarts,nested,offset;
@property(nonatomic) CGFloat zoom;
@property(nonatomic) NSUInteger used;
@end

static __weak NSWindow *mainWindow;
static NSMutableDictionary<NSString *,RCVisualSlot *> *views;
static __weak RCVisualSlot *active;
static NSString *theme;
static BOOL night;
static id monitor;
static NSUInteger tick;

static NSRect area(yc_page_box r,CGFloat zoom) {
    return NSMakeRect(round(r.x*zoom),round(r.y*zoom),round((r.x+r.w)*zoom)-round(r.x*zoom),
                      round((r.y+r.h)*zoom)-round(r.y*zoom));
}
static NSString *encoded(NSData *data) { return [data base64EncodedStringWithOptions:0]; }
static NSString *utf8(const char *s) { return [NSString stringWithUTF8String:s]; }

@implementation RCVisualSlot
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)point {
    if (self.blocked || self.hidden || !NSPointInRect(point,self.frame)) return nil;
    CGPathRef path=((CAShapeLayer *)self.layer.mask).path;
    if (path && !CGPathContainsPoint(path,NULL,[self convertPoint:point fromView:self.superview],false)) return nil;
    return [super hitTest:point];
}
- (void)updateTheme {
    self.view.appearance=[NSAppearance appearanceNamed:night?NSAppearanceNameDarkAqua:NSAppearanceNameAqua];
    if (self.mounted)
        [self.view evaluateJavaScript:[NSString stringWithFormat:@"window.reply?.theme(%@)",theme] completionHandler:nil];
}
- (void)attach:(NSString *)identifier ref:(const char *)ref bytes:(const char *)source length:(size_t)n {
    self.wantsLayer=YES;
    self.layer.masksToBounds=YES;
    self.pageID=identifier;
    WKWebViewConfiguration *cfg=[WKWebViewConfiguration new];
    cfg.websiteDataStore=[WKWebsiteDataStore nonPersistentDataStore];
    [cfg.userContentController addScriptMessageHandler:self name:@"viewer"];
    self.view=[[WKWebView alloc] initWithFrame:NSZeroRect configuration:cfg];
    self.view.navigationDelegate=self;
    [self addSubview:self.view];
    [self updateTheme];
    NSString *data=encoded([NSData dataWithBytes:source length:n]);
    NSString *meta=encoded([NSData dataWithBytes:ref length:strlen(ref)]);
    self.document=[NSString stringWithFormat:
        @"<!doctype html><meta charset='utf-8'><style>html,body{margin:0;overflow:hidden}</style><body><main></main>"
        "<script>%@\nconst decode=s=>new TextDecoder().decode(Uint8Array.from(atob(s),c=>c.charCodeAt(0)));"
        "window.reply=RCodeVisual.mount(document.querySelector('main'),JSON.parse(decode('%@')),"
        "{html:decode('%@'),native:true,theme:%@,signal:(type,value)=>window.webkit.messageHandlers.viewer.postMessage({type,value})})"
        "</script>",utf8(yc_visual_host),meta,data,theme];
    [self.view loadHTMLString:self.document baseURL:nil];
}
- (void)detach {
    [self.view.configuration.userContentController removeScriptMessageHandlerForName:@"viewer"];
    self.view.navigationDelegate=nil;
    [self.view stopLoading];
    [self removeFromSuperview];
    self.view=nil;
    self.document=nil;
}
- (void)webView:(WKWebView *)web decidePolicyForNavigationAction:(WKNavigationAction *)action
 decisionHandler:(void (^)(WKNavigationActionPolicy))answer {
    // 仅允许初始文档、沙箱子页面及页内锚点。外链须通过外框的用户操作。
    NSString *url=action.request.URL.absoluteString;
    BOOL ok=[url isEqual:@"about:blank"] || [url isEqual:@"about:srcdoc"] ||
            [url hasPrefix:@"about:srcdoc#"] || [url hasPrefix:@"about:blank#"];
    answer(ok?WKNavigationActionPolicyAllow:WKNavigationActionPolicyCancel);
}
- (void)webView:(WKWebView *)web didFinishNavigation:(WKNavigation *)nav {
    self.mounted=YES;
    self.offset=-1;
    [self updateTheme];
    yc_wake_ui();
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)web {
    self.expanded=NO;
    if (active==self) active=nil;
    self.mounted=self.ready=NO;
    self.nested=0;
    if (!self.restarts++) [web loadHTMLString:self.document baseURL:nil];
    else {
        self.height=90; self.failed=YES;
        [web loadHTMLString:@"<meta charset=utf-8><style>body{color-scheme:light dark;text-align:center;font:13px system-ui;color:CanvasText}</style><p>页面已停止运行</p><button onclick='window.webkit.messageHandlers.viewer.postMessage({type:\"retry\"})'>重新加载</button>" baseURL:nil];
    }
    yc_wake_ui();
}
- (void)userContentController:(WKUserContentController *)c didReceiveScriptMessage:(WKScriptMessage *)message {
    if (!message.frameInfo.mainFrame || ![message.body isKindOfClass:NSDictionary.class] || message.webView!=self.view) return;
    NSString *type=message.body[@"type"];
    id value=message.body[@"value"];
    if ([type isEqual:@"height"] && [value isKindOfClass:NSNumber.class]) {
        int h=MAX(80,MIN(20000,[value intValue]));
        if (self.height!=h) { self.height=h; yc_wake_ui(); }
    } else if ([type isEqual:@"ready"]) self.ready=YES;
    else if ([type isEqual:@"expanded"]) {
        self.expanded=[value boolValue];active=self.expanded?self:nil;
        yc_wake_ui();
    } else if ([type isEqual:@"innerScroll"]) self.nested=[value intValue];
    else if ([type isEqual:@"link"] && [value isKindOfClass:NSString.class]) {
        NSURL *url=[NSURL URLWithString:value];
        if (url.host.length && [@[@"https",@"http"] containsObject:url.scheme.lowercaseString])
            [NSWorkspace.sharedWorkspace openURL:url];
    } else if ([type isEqual:@"key"] && [value isKindOfClass:NSString.class] && [@[@"k",@"p",@"f",@","] containsObject:value]) {
        NSEvent *e=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:NSEventModifierFlagCommand
                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:mainWindow.windowNumber context:nil
                characters:value charactersIgnoringModifiers:value isARepeat:NO keyCode:0];
        [mainWindow makeFirstResponder:mainWindow.contentView];
        [mainWindow.contentView keyDown:e];
        [mainWindow.contentView keyUp:e];
        yc_wake_ui();
    } else if ([type isEqual:@"retry"] && self.failed) {
        self.restarts=0;self.mounted=self.failed=NO;
        [self.view loadHTMLString:self.document baseURL:nil];
    }
}
- (void)place:(const yc_page_box *)excluded count:(int)n blocked:(BOOL)blocked {
    NSView *root=mainWindow.contentView;
    NSRect page=self.expanded?root.bounds:self.page;
    NSRect frame=self.expanded?page:NSIntersectionRect(page,self.clip);
    self.hidden=NSIsEmptyRect(frame) || (active && self!=active);
    self.blocked=blocked;
    if(self.hidden)return;
    if(!self.superview)[root addSubview:self];
    if (!NSEqualRects(self.frame,frame))self.frame=frame;
    NSRect web=NSOffsetRect(page,-NSMinX(frame),-NSMinY(frame));
    if(!NSEqualRects(self.view.frame,web))self.view.frame=web;
    if (self.view.pageZoom!=self.zoom)self.view.pageZoom=self.zoom;
    /* 页面顶部已滚出聊天区时，放大按钮仍留在可见部分的右上角。 */
    int offset=(int)round(-web.origin.y/self.zoom);
    if (!self.expanded && self.mounted && self.offset!=offset) {
        self.offset=offset;
        [self.view evaluateJavaScript:[NSString stringWithFormat:@"window.reply?.offset(%d)",offset] completionHandler:nil];
    }
    // 菜单和圆形按钮共用一条裁剪路径，绘制、命中测试与截图保持一致。
    CGPathRef path=NULL;
    for (int i=0;i<n && !self.expanded;i++) {
        NSRect cut=area(excluded[i],self.zoom);
        if (!NSIntersectsRect(frame,cut)) continue;
        cut=NSOffsetRect(cut,-frame.origin.x,-frame.origin.y);
        if (!path) path=CGPathCreateWithRect(self.bounds,NULL);
        CGPathRef shape=excluded[i].circle ? CGPathCreateWithEllipseInRect(cut,NULL) : CGPathCreateWithRect(cut,NULL);
        CGPathRef visible=CGPathCreateCopyBySubtractingPath(path,shape,false);
        CGPathRelease(shape);
        CGPathRelease(path);
        path=visible ?: CGPathCreateMutable();
    }
    if (!path) { self.layer.mask=nil;return; }
    CAShapeLayer *mask=(CAShapeLayer *)self.layer.mask ?: [CAShapeLayer layer];
    mask.frame=self.bounds;
    mask.path=path;
    self.layer.mask=mask;
    CGPathRelease(path);
}
@end

void yc_html_view_start(void *window) {
    mainWindow=(__bridge NSWindow *)window;
    views=[NSMutableDictionary dictionary];
    monitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskScrollWheel|NSEventMaskLeftMouseDown handler:^NSEvent *(NSEvent *e) {
        if (e.window!=mainWindow || !views.count) return e;
        NSView *root=mainWindow.contentView;
        NSPoint point=[root convertPoint:e.locationInWindow fromView:nil];
        for(RCVisualSlot *slot in views.objectEnumerator){
            if (slot.hidden || ![slot hitTest:point]) continue;
            if (e.type==NSEventTypeScrollWheel && !slot.expanded) {
                CGFloat x=e.scrollingDeltaX,y=e.scrollingDeltaY;
                int direction=fabs(x)>fabs(y)?(x>0?4:8):(y>0?1:2);
                if (slot.nested & direction) return e;
                [root mouseMoved:e];[root scrollWheel:e];
                return nil;
            }
            return e;
        }
        if(e.type==NSEventTypeLeftMouseDown && !active && [mainWindow.firstResponder isKindOfClass:NSView.class]) {
            for(RCVisualSlot *slot in views.objectEnumerator)
                if ([(NSView *)mainWindow.firstResponder isDescendantOf:slot]) [mainWindow makeFirstResponder:root];
        }
        return e;
    }];
}
void yc_html_view_stop(void) {
    if(monitor)[NSEvent removeMonitor:monitor];
    for(RCVisualSlot *slot in views.objectEnumerator)[slot detach];
    views=nil;active=nil;monitor=nil;mainWindow=nil;
}
void yc_html_view_theme(bool dark,const char *variables) {
    night=dark;
    theme=[NSString stringWithFormat:@"{\"appearance\":\"%s\",\"variables\":%@}",night?"dark":"light",utf8(variables)];
    for(RCVisualSlot *slot in views.objectEnumerator)[slot updateTheme];
}
int yc_html_view_height(const char *id) {
    return views[utf8(id)].height;
}
void yc_html_view_place(const char *id,const char *ref,const char *source,size_t n,
                        yc_page_box rect,yc_page_box clip,float zoom) {
    if (!mainWindow || !theme || !id || !ref || !source || !n) return;
    NSString *key=utf8(id);
    RCVisualSlot *slot=views[key];
    if (!slot) {
        slot=[[RCVisualSlot alloc] initWithFrame:NSZeroRect];
        [slot attach:key ref:ref bytes:source length:n];
        views[key]=slot;
    }
    slot.page=area(rect,zoom);slot.clip=area(clip,zoom);
    slot.seen=YES;slot.used=tick;slot.zoom=zoom;
}
void yc_html_view_finish(const yc_page_box *holes,int count,bool blocked) {
    if(!views.count)return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    tick++;
    for (RCVisualSlot *slot in views.allValues) {
        if (slot.seen) [slot place:holes count:count blocked:blocked];
        else {
            slot.hidden=YES;
            if(active==slot) {active=nil;slot.expanded=NO;[slot.view evaluateJavaScript:@"window.reply?.close()" completionHandler:nil];}
            if(views.count>5 || tick-slot.used>120) {
                [slot detach];
                [views removeObjectForKey:slot.pageID];
            }
        }
        slot.seen=NO;
    }
    [CATransaction commit];
}

/* 自测点击的是真实外框按钮。仅接收固定动作，不开放任意脚本入口。 */
bool yc_html_view_test(int step) {
    RCVisualSlot *slot=active;
    if (!step || step==4) {
        for (RCVisualSlot *v in views.objectEnumerator) if (!v.hidden && v.ready) { slot=v; break; }
    }
    if (step==3) return active==nil;
    if (!slot || slot.hidden || !slot.ready) return false;
    if (step==4) {
        /* 单击测试页左上角的按钮，经过主窗口命中测试，不能直接调用页面的脚本。 */
        NSPoint point=[slot.view convertPoint:NSMakePoint(24,18) toView:nil];
        NSView *hit=[mainWindow.contentView hitTest:point];
        if (![hit isDescendantOf:slot]) return false;
        for (int i=0;i<2;i++) {
            NSEvent *e=[NSEvent mouseEventWithType:i?NSEventTypeLeftMouseUp:NSEventTypeLeftMouseDown
                location:point modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                windowNumber:mainWindow.windowNumber context:nil eventNumber:1+i clickCount:1 pressure:i?0:1];
            /* 隐藏的自测窗口不是键盘主窗口。交给实际命中的原生视图处理鼠标按下和抬起。 */
            if (i) [hit mouseUp:e]; else [hit mouseDown:e];
        }
        return true;
    }
    NSString *scripts[]={
        @"document.querySelector('.rv-expand').click()",
        @"document.querySelector('.rv-foot button:last-child').click()",
        @"if(document.querySelector('.rv-foot button:nth-last-child(2)').innerText==='125%')document.querySelector('.rv-close').click()"
    };
    [slot.view evaluateJavaScript:scripts[step] completionHandler:nil];
    return true;
}
/* 仅由工作台自测调用。CUI 截图只含底层画布，在同一坐标补上可见的系统子视图。 */
bool yc_html_view_capture(unsigned char *rgba,int width,int height) {
    if (!views.count || !mainWindow) return false;
    CGFloat scale=width/mainWindow.contentView.bounds.size.width;
    CGColorSpaceRef color=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef out=CGBitmapContextCreate(rgba,width,height,8,width*4,color,(CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(color);
    if (!out) return false;
    bool got=false;
    for (RCVisualSlot *slot in views.allValues) {
        if (slot.hidden || !slot.ready) continue;
        WKSnapshotConfiguration *cfg=[WKSnapshotConfiguration new];
        cfg.rect=[slot.view convertRect:slot.bounds fromView:slot];
        __block NSImage *snap=nil;
        __block BOOL done=NO;
        [slot.view takeSnapshotWithConfiguration:cfg completionHandler:^(NSImage *img,NSError *err){snap=img;done=YES;}];
        NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:1.5];
        while (!done && limit.timeIntervalSinceNow>0)
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:limit];
        if (!snap) continue;
        NSRect b=slot.frame;
        CGContextSaveGState(out);
        CGContextScaleCTM(out,scale,scale);
        CGFloat h=height/scale;
        CGPathRef mask=((CAShapeLayer *)slot.layer.mask).path;
        if (mask) {
            CGAffineTransform transform=CGAffineTransformMake(1,0,0,-1,b.origin.x,h-b.origin.y);
            CGPathRef path=CGPathCreateCopyByTransformingPath(mask,&transform);
            CGContextAddPath(out,path);
            CGContextClip(out);
            CGPathRelease(path);
        }
        CGContextDrawImage(out,CGRectMake(b.origin.x,h-NSMaxY(b),b.size.width,b.size.height),
                           [snap CGImageForProposedRect:NULL context:nil hints:nil]);
        CGContextRestoreGState(out);
        fprintf(stderr,"selftest: 交互页 %s；内容高 %d，显示区域 %s\n",slot.expanded?"全屏":"内嵌",slot.height,NSStringFromRect(b).UTF8String);
        got=true;
    }
    CGContextRelease(out);
    return got;
}
