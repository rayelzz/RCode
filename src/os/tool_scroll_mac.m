/* 在独立的 RCode 采集进程选择区域。采集时鼠标事件仍交给被截的应用。 */
#import <Cocoa/Cocoa.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "os/tool_scroll.h"
#include "os/tool_region.h"

@interface RCodeScrollCapture : NSObject<SCStreamOutput,SCStreamDelegate>
@property(nonatomic) void *data;
@property(nonatomic) yc_scroll_add_fn add;
@property(nonatomic,strong) SCStream *stream;
@property(nonatomic,strong) NSTextField *status;
@property(nonatomic) BOOL done,ok;
@property(nonatomic) int rows;
- (void)cancel:(id)sender;
- (void)complete:(id)sender;
@end

@implementation RCodeScrollCapture
- (void)cancel:(id)sender { self.done=YES; self.ok=NO; }
- (void)complete:(id)sender { if (self.rows) self.ok=self.done=YES; }
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error {
    dispatch_async(dispatch_get_main_queue(),^{ if (!self.done) [self cancel:nil]; });
}
- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type {
    if (self.done || type!=SCStreamOutputTypeScreen || !CMSampleBufferDataIsReady(sample)) return;
    NSArray *attachments=(__bridge NSArray *)CMSampleBufferGetSampleAttachmentsArray(sample,false);
    if ([attachments.firstObject[SCStreamFrameInfoStatus] intValue]!=SCFrameStatusComplete) return;
    CVPixelBufferRef image=CMSampleBufferGetImageBuffer(sample);
    if (!image || CVPixelBufferLockBaseAddress(image,kCVPixelBufferLock_ReadOnly)!=kCVReturnSuccess) return;
    int value=self.add(self.data,CVPixelBufferGetBaseAddress(image),(int)CVPixelBufferGetWidth(image),(int)CVPixelBufferGetHeight(image),(int)CVPixelBufferGetBytesPerRow(image));
    CVPixelBufferUnlockBaseAddress(image,kCVPixelBufferLock_ReadOnly);
    if (value>0) self.rows=value;
    self.status.stringValue=value==-2 ? @"已到尺寸上限，可完成" : value<0 ? @"未匹配，请慢慢往回滚动" :
        [NSString stringWithFormat:@"向下滚动  ·  %d px",self.rows];
}
@end

int yc_tools_scroll(const char *path,void *data,yc_scroll_add_fn add,yc_scroll_finish_fn finish) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        if (!CGPreflightScreenCaptureAccess() && !CGRequestScreenCaptureAccess()) return 1;
        NSScreen *screen=NSScreen.mainScreen;
        for (NSScreen *s in NSScreen.screens) if (NSPointInRect(NSEvent.mouseLocation,s.frame)) screen=s;
        if (!screen) return 1;
        NSRect area;
        if (!yc_pick_region(screen,&area,@"拖动框选滚动区域     Esc 取消")) return 2;
        area.origin.y=screen.frame.size.height-NSMaxY(area);
        CGDirectDisplayID screenID=[screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
        NSRect bounds=screen.visibleFrame;
        NSPanel *bar=[[NSPanel alloc] initWithContentRect:NSMakeRect(NSMidX(bounds)-166,NSMaxY(bounds)-62,332,46)
            styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskFullSizeContentView|NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
        bar.releasedWhenClosed=NO;
        bar.hidesOnDeactivate=NO;
        bar.titleVisibility=NSWindowTitleHidden;
        bar.titlebarAppearsTransparent=YES;
        bar.movableByWindowBackground=YES;
        bar.level=NSFloatingWindowLevel;
        for (int i=0;i<3;i++) [bar standardWindowButton:i].hidden=YES;
        RCodeScrollCapture *job=[RCodeScrollCapture new];
        job.add=add; job.data=data;
        job.status=[NSTextField labelWithString:@"正在准备长截图…"];
        job.status.frame=NSMakeRect(12,12,174,21);
        [bar.contentView addSubview:job.status];
        NSButton *cancel=[NSButton buttonWithTitle:@"取消" target:job action:@selector(cancel:)];
        NSButton *done=[NSButton buttonWithTitle:@"完成" target:job action:@selector(complete:)];
        cancel.frame=NSMakeRect(184,7,68,32); done.frame=NSMakeRect(251,7,71,32);
        [bar.contentView addSubview:cancel]; [bar.contentView addSubview:done];
        [bar orderFrontRegardless];
        CGFloat scale=MIN(1.5,screen.backingScaleFactor);
        CGWindowID barID=(CGWindowID)bar.windowNumber;
        [SCShareableContent getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:NO completionHandler:^(SCShareableContent *content,NSError *error) {
            dispatch_async(dispatch_get_main_queue(),^{
                if (job.done) return;
                SCDisplay *selected=nil;
                for (SCDisplay *s in content.displays) if (s.displayID==screenID) selected=s;
                if (!selected) { [job cancel:nil]; return; }
                NSMutableArray *omit=[NSMutableArray array];
                for (SCWindow *w in content.windows) if (w.windowID==barID) [omit addObject:w];
                SCContentFilter *filter=[[SCContentFilter alloc] initWithDisplay:selected excludingWindows:omit];
                SCStreamConfiguration *config=[SCStreamConfiguration new];
                config.sourceRect=area;
                config.width=(NSUInteger)round(area.size.width*scale); config.height=(NSUInteger)round(area.size.height*scale);
                config.minimumFrameInterval=CMTimeMake(1,6);
                config.pixelFormat=kCVPixelFormatType_32BGRA;
                config.showsCursor=NO;
                job.stream=[[SCStream alloc] initWithFilter:filter configuration:config delegate:job];
                if (![job.stream addStreamOutput:job type:SCStreamOutputTypeScreen sampleHandlerQueue:dispatch_get_main_queue() error:NULL]) {
                    [job cancel:nil]; return;
                }
                [job.stream startCaptureWithCompletionHandler:^(NSError *failure) {
                    if (failure) dispatch_async(dispatch_get_main_queue(),^{ [job cancel:nil]; });
                }];
            });
        }];
        NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:14];
        while (!job.done) @autoreleasepool {
            NSEvent *event=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.08] inMode:NSDefaultRunLoopMode dequeue:YES];
            if (event.type==NSEventTypeKeyDown && event.keyCode==53) [job cancel:nil];
            else if (event) [NSApp sendEvent:event];
            if (!job.rows && deadline.timeIntervalSinceNow<0) [job cancel:nil];
        }
        [job.stream stopCaptureWithCompletionHandler:nil];
        job.stream=nil;
        [bar orderOut:nil];
        if (!job.ok) return job.rows ? 2 : 1;
        size_t count=0;
        uint8_t *bytes=finish(data,&count);
        if (!bytes || !count) { free(bytes); return 1; }
        NSData *png=[NSData dataWithBytesNoCopy:bytes length:count freeWhenDone:YES];
        return [png writeToFile:[NSString stringWithUTF8String:path] options:NSDataWritingWithoutOverwriting error:NULL] ? 0 : 1;
    }
}
