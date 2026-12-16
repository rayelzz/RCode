#import <Cocoa/Cocoa.h>
#import <Network/Network.h>
#import <WebKit/WebKit.h>
#include "os/html_preview.h"

extern const char yc_html_measure[];

@interface RCVisualProbe : NSObject <WKScriptMessageHandler>
@property(nonatomic,strong) NSDictionary *result;
@end

@implementation RCVisualProbe
- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)message {
    if (message.frameInfo.mainFrame && [message.body isKindOfClass:NSDictionary.class]) self.result=message.body;
}
@end

static void pump(double seconds) {
    NSDate *until=[NSDate dateWithTimeIntervalSinceNow:seconds];
    while(until.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:until];
}

/* WebKit 对回环地址可能跳过系统代理。先挡住这些地址及本地域名，其他目的地仍由代理解析后检查。 */
static BOOL restrictPreview(WKWebViewConfiguration *cfg) {
    NSMutableArray *rules=[NSMutableArray array];
    for (NSString *host in @[@"localhost",@".*\\.localhost",@".*\\.local[:/]",@"[^.:/]+[:/]",@"0\\.",@"127\\.",
                             @"10\\.",@"169\\.254\\.",@"192\\.168\\.",@"172\\.1[6-9]\\.",@"172\\.2[0-9]\\.",
                             @"172\\.3[01]\\.",@"\\[::",@"\\[f[cde]"]) {
        NSString *pattern=[@"^https?://([^/]*@)?" stringByAppendingString:host];
        [rules addObject:@{@"trigger":@{@"url-filter":pattern},@"action":@{@"type":@"block"}}];
    }
    NSData *data=[NSJSONSerialization dataWithJSONObject:rules options:0 error:nil];
    NSString *json=[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    NSString *dir=[NSTemporaryDirectory() stringByAppendingPathComponent:@"visual-rules"];
    if (![NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil]) return NO;
    WKContentRuleListStore *store=[WKContentRuleListStore storeWithURL:[NSURL fileURLWithPath:dir]];
    __block WKContentRuleList *list=nil;
    __block BOOL done=NO;
    [store compileContentRuleListForIdentifier:@"preview" encodedContentRuleList:json completionHandler:^(WKContentRuleList *value,NSError *error){
        list=value;done=YES;
    }];
    NSDate *until=[NSDate dateWithTimeIntervalSinceNow:1.2];
    while (!done && until.timeIntervalSinceNow>0) pump(.008);
    if (list) [cfg.userContentController addContentRuleList:list];
    return list!=nil;
}

int yc_html_preview(int width,const char *mode,const char *theme) {
    @autoreleasepool {
        if (width && (width<240 || width>1600)) return 2;
        NSData *page=[NSFileHandle.fileHandleWithStandardInput readDataOfLength:(25u<<20)+1];
        if (!page.length || page.length>(25u<<20)) return 2;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        [NSApp finishLaunching];
        BOOL dark=!strcmp(mode,"dark");
        RCVisualProbe *probe=[RCVisualProbe new];
        WKWebViewConfiguration *config=[WKWebViewConfiguration new];
        config.websiteDataStore=WKWebsiteDataStore.nonPersistentDataStore;
        if (!restrictPreview(config)) return 3;
        NSString *policy=@"";
        if (@available(macOS 14.0,*)) {
            int port=yc_html_proxy();
            if (!port) return 3;
            nw_endpoint_t endpoint=nw_endpoint_create_host("127.0.0.1",@(port).stringValue.UTF8String);
            nw_proxy_config_t proxy=nw_proxy_config_create_socksv5(endpoint);
            nw_proxy_config_set_failover_allowed(proxy,false);
            config.websiteDataStore.proxyConfigurations=@[proxy];
        } else {
            /* 较旧的系统没有独立代理，只预览自包含内容。 */
            policy=@"<meta http-equiv='Content-Security-Policy' content=\"default-src 'none'; frame-src about:; style-src 'unsafe-inline'; script-src 'unsafe-inline'; img-src data: blob:; font-src data:; media-src data: blob:\">";
        }
        [config.userContentController addScriptMessageHandler:probe name:@"measured"];
        WKWebView *view=[[WKWebView alloc] initWithFrame:NSMakeRect(0,0,width?:1144,800) configuration:config];
        view.appearance=[NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        NSString *script=[NSString stringWithUTF8String:yc_html_measure];
        NSData *palette=theme ? [[NSString stringWithUTF8String:theme] dataUsingEncoding:NSUTF8StringEncoding] : nil;
        NSString *vars=palette ? [palette base64EncodedStringWithOptions:0] : @"e30=";
        NSString *html=[NSString stringWithFormat:@"<!doctype html><meta charset=utf-8>%@<style>body{margin:0;overflow:hidden}</style><body><script>%@\nmeasurePage('%@',%d,'%s',JSON.parse(atob('%@')))</script>",policy,script,[page base64EncodedStringWithOptions:0],width,dark?"dark":"light",vars];
        [view loadHTMLString:html baseURL:nil];
        NSDate *until=[NSDate dateWithTimeIntervalSinceNow:width?19:5.6];
        while (!probe.result && until.timeIntervalSinceNow>0) pump(.012);
        if (!probe.result) return 3;
        NSMutableDictionary *out=[probe.result mutableCopy];
        if (width) {
            int h=[out[@"capturedHeight"] intValue];
            if (h<1 || h>4000) return 4;
            [view setFrameSize:NSMakeSize(width,h)];
            pump(.06);
            __block BOOL done=NO;
            [view takeSnapshotWithConfiguration:nil completionHandler:^(NSImage *img,NSError *error) {
                if (img && !error) {
                    NSBitmapImageRep *bitmap=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:width pixelsHigh:h bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
                    [NSGraphicsContext saveGraphicsState];
                    [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap]];
                    [img drawInRect:NSMakeRect(0,0,width,h)];
                    [NSGraphicsContext restoreGraphicsState];
                    NSData *png=[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                    out[@"png"]=[png base64EncodedStringWithOptions:0];
                }
                done=YES;
            }];
            while (!done && until.timeIntervalSinceNow>0) pump(.012);
            if (!out[@"png"]) return 4;
        }
        NSData *bytes=[NSJSONSerialization dataWithJSONObject:out options:0 error:nil];
        return bytes && fwrite(bytes.bytes,1,bytes.length,stdout)==bytes.length ? 0 : 5;
    }
}
