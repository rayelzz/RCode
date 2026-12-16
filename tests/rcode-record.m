/* 只为测试创建一个小色块，裁剪范围在色块以内，不采集麦克风。 */
#import <Cocoa/Cocoa.h>
#import <AVFoundation/AVFoundation.h>
/* 生成的每包 PCM 正好是 50 毫秒。音视频时间戳跟着样本走，不能把首帧着色器
 * 编译等耗时也算成录音。真实采集仍用系统时钟。 */
static CMTime sampleTime;
static CMTime recordClock(CMClockRef clock) {
    return CMTIME_IS_VALID(sampleTime) ? sampleTime : CMClockGetTime(clock);
}
#define CMClockGetTime(clock) recordClock(clock)
#include "../src/os/tool_record_mac.m"
#undef CMClockGetTime
#include "../src/os/tool_freeze_mac.m"
#include "os/tool_player.h"
#include <stdio.h>

static char path[4096];
static double elapsed;
static int stage(void) { return yc_movie_state(path,sizeof path,&elapsed); }
static void advance(double seconds) {
    NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:seconds];
    while (deadline.timeIntervalSinceNow>0) {
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    }
}
static bool waitFor(int target) {
    for (int i=0;i<300 && stage()!=target && stage()!=YC_MOVIE_FAILED;i++) advance(.03);
    return stage()==target;
}
@interface FixtureView : NSView
@end
@implementation FixtureView
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)needsPanelToBecomeKey { return YES; }
@end
static NSWindow *block(NSRect area) {
    NSWindow *w=[[NSWindow alloc] initWithContentRect:area styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    w.level=NSStatusWindowLevel;
    w.ignoresMouseEvents=YES;
    w.hasShadow=NO;
    w.releasedWhenClosed=NO;
    w.backgroundColor=NSColor.systemBlueColor;
    return w;
}
/* 独立验证写盘和时间戳。锁屏环境也能用自制帧验证，不触碰屏幕。 */
static void frame(int color) {
    CVPixelBufferRef px=NULL;
    assert(!CVPixelBufferCreate(NULL,168,108,kCVPixelFormatType_32BGRA,NULL,&px));
    CVPixelBufferLockBaseAddress(px,0);
    for (int y=0;y<108;y++) {
        unsigned char *row=(unsigned char *)CVPixelBufferGetBaseAddress(px)+y*CVPixelBufferGetBytesPerRow(px);
        for (int x=0;x<168;x++) {
            row[x*4]=color==0 ? 255 : 0;
            row[x*4+1]=color==1 ? 255 : 0;
            row[x*4+2]=color==2 ? 255 : 0;
            row[x*4+3]=255;
        }
    }
    CVPixelBufferUnlockBaseAddress(px,0);
    CMVideoFormatDescriptionRef desc=NULL;
    assert(!CMVideoFormatDescriptionCreateForImageBuffer(NULL,px,&desc));
    CMSampleBufferRef sample=NULL;
    CMSampleTimingInfo timing={CMTimeMake(1,30),now(),kCMTimeInvalid};
    assert(!CMSampleBufferCreateReadyWithImageBuffer(NULL,px,desc,&timing,&sample));
    NSArray *arr=(__bridge NSArray *)CMSampleBufferGetSampleAttachmentsArray(sample,true);
    [arr.firstObject setObject:@(SCFrameStatusComplete) forKey:SCStreamFrameInfoStatus];
    [movie writeSample:sample type:SCStreamOutputTypeScreen];
    CFRelease(sample); CFRelease(desc); CFRelease(px);
}
/* 在两条音轨写入不同频率，检查暂停区间、预览和导出。 */
static void tone(int frequency,SCStreamOutputType trackType) {
    enum { n=2400 };
    float values[n*2];
    for (int i=0;i<n;i++) values[i*2]=values[i*2+1]=.12*sin(i*2*M_PI*frequency/48000.);
    CMBlockBufferRef block=NULL;
    assert(CMBlockBufferCreateWithMemoryBlock(NULL,NULL,sizeof values,NULL,NULL,0,sizeof values,0,&block)==noErr);
    assert(CMBlockBufferReplaceDataBytes(values,block,0,sizeof values)==noErr);
    AudioStreamBasicDescription format={48000,kAudioFormatLinearPCM,kAudioFormatFlagIsFloat|kAudioFormatFlagIsPacked,8,1,8,2,32,0};
    CMAudioFormatDescriptionRef desc=NULL;
    assert(CMAudioFormatDescriptionCreate(NULL,&format,0,NULL,0,NULL,NULL,&desc)==noErr);
    CMSampleTimingInfo timing={CMTimeMake(1,48000),now(),kCMTimeInvalid};
    size_t bytes=8;
    CMSampleBufferRef sample=NULL;
    assert(CMSampleBufferCreateReady(NULL,block,desc,n,1,&timing,1,&bytes,&sample)==noErr);
    [movie writeSample:sample type:trackType];
    CFRelease(sample); CFRelease(desc); CFRelease(block);
}
static void mediaFrame(int color) {
    frame(color);
    tone(color==2 ? 1200 : 440,SCStreamOutputTypeAudio);
    tone(color==2 ? 1200 : 880,SCStreamOutputTypeMicrophone);
    sampleTime=CMTimeAdd(sampleTime,CMTimeMake(2400,48000));
    advance(.05);
}
static int synthetic(const char *root) {
    movie=[RCodeMovie new];
    movie.queue=dispatch_queue_create("rcode.test.record",DISPATCH_QUEUE_SERIAL);
    movie.state=YC_MOVIE_STARTING;
    movie.corner=1;
    movie.face=[[CIImage imageWithColor:[CIColor colorWithRed:1 green:1 blue:1]] imageByCroppingToRect:CGRectMake(0,0,48,48)];
    movie.url=[NSURL fileURLWithPath:[[NSString stringWithUTF8String:root] stringByAppendingPathComponent:@"fixture.mov"]];
    movie.writer=[AVAssetWriter assetWriterWithURL:movie.url fileType:AVFileTypeQuickTimeMovie error:NULL];
    movie.video=track(movie,AVMediaTypeVideo,@{AVVideoCodecKey:AVVideoCodecTypeH264,AVVideoWidthKey:@168,AVVideoHeightKey:@108});
    NSDictionary *audio=@{AVFormatIDKey:@(kAudioFormatMPEG4AAC),AVSampleRateKey:@48000,AVNumberOfChannelsKey:@2,AVEncoderBitRateKey:@128000};
    movie.audio=track(movie,AVMediaTypeAudio,audio);
    movie.microphone=track(movie,AVMediaTypeAudio,audio);
    sampleTime=CMTimeMake(48000,48000);
    for (int i=0;i<13;i++) mediaFrame(0);
    yc_movie_toggle();
    for (int i=0;i<15;i++) mediaFrame(2);
    yc_movie_toggle();
    for (int i=0;i<13;i++) mediaFrame(1);
    yc_movie_stop();
    if (!waitFor(YC_MOVIE_SAVED)) return 5;
    yc_film info={0};
    yc_player_open(path,yc_movie_duration(),&info);
    int w=0,h=0;
    for (int i=0;i<250 && (!info.loaded || !yc_player_pixels(9,&w,&h));i++) advance(.02);
    assert(info.loaded && info.width==168 && info.height==108 && info.bytes && info.tracks==2);
    float peak=0;
    for (int i=0;i<YC_FILM_PEAKS;i++) peak=fmaxf(peak,info.peaks[i]);
    assert(peak>.07f);
    yc_player_gain(0,0);
    for (int i=0;i<10;i++) {
        const unsigned char *p=yc_player_pixels(i,&w,&h);
        assert(p && w>0 && h>0);
        if (i==0) assert(p[2]>p[1]+100);
        if (i==9) assert(p[1]>p[2]+100);
    }
    yc_player_move(yc_movie_duration()*.8,yc_movie_duration(),0);
    const unsigned char *p=NULL;
    for (int i=0;i<100;i++) {
        advance(.02);
        p=yc_player_pixels(-1,&w,&h);
        if (p && p[1]>p[2]+100) break;
    }
    assert(p && p[1]>p[2]+100);
    yc_player_move(.08,.45,1.5);
    advance(.55);
    bool playing;
    assert(fabs(yc_player_time(&playing)-.45)<.05 && !playing);
    yc_player_close();
    fprintf(stderr,"十帧时间线、跳转、1.5 倍速预览和选区终点通过\n");
    char output[4096];
    float progress=0;
    for (int i=0;i<5;i++) {
        yc_movie_export(i%2,.12,yc_movie_duration()-.12,i==2 || i==3 ? 2 : 1,i==4 ? 0 : 1,i ? 0 : 1);
        for (int k=0;k<500 && yc_movie_progress(output,sizeof output,&progress)==1;k++) advance(.02);
        if (yc_movie_progress(output,sizeof output,&progress)!=2 || progress!=1) return 6;
        NSString *dest=[[NSString stringWithUTF8String:root] stringByAppendingPathComponent:@[@"out.mp4",@"out.gif",@"fast.mp4",@"fast.gif",@"silent.mp4"][i]];
        if (![NSFileManager.defaultManager moveItemAtPath:[NSString stringWithUTF8String:output] toPath:dest error:NULL]) return 7;
    }
    printf("%s\n",path);
    return 0;
}
int main(int argc,char **argv) {
    @autoreleasepool {
        if (argc==2) return synthetic(argv[1]);
        bool window=argc==3 && !strcmp(argv[2],"--window");
        if (argc!=3 || (!window && strcmp(argv[2],"--screen")) || !CGPreflightScreenCaptureAccess()) return 77;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        NSScreen *screen=NSScreen.screens.firstObject;
        NSRect area=NSMakeRect(screen.visibleFrame.origin.x+24,screen.visibleFrame.origin.y+32,200,140);
        NSWindow *outer=block(area),*w=block(NSInsetRect(area,16,16));
        w.level=outer.level+1;
        [outer orderFrontRegardless]; [w orderFrontRegardless]; advance(.25);
        if (w.screen!=screen || !w.isVisible || !outer.isVisible) return 77;
        if (!window && yc_shot_native()) {
            NSPanel *panel=[[NSPanel alloc] initWithContentRect:w.frame styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskNonactivatingPanel
                backing:NSBackingStoreBuffered defer:NO];
            panel.becomesKeyOnlyIfNeeded=YES;
            panel.contentView=[[FixtureView alloc] initWithFrame:panel.contentView.bounds];
            [panel makeFirstResponder:panel.contentView];
            int width=0,height=0;
            uint8_t *capture=freezeScreen((__bridge void *)panel,false,true,&width,&height,w.frame);
            assert(capture && width>=168 && height>=108);
            const uint8_t *center=capture+4*((height/2)*width+width/2);
            assert(center[2]>center[0]+50 && center[2]>center[1]+50);
            fprintf(stderr,"冻结测试区域 %d × %d，可响应按键 %d，当前按键窗口 %d\n",width,height,panel.canBecomeKeyWindow,panel.keyWindow);
            free(capture);
            assert(panel.canBecomeKeyWindow && panel.keyWindow);
            [panel orderOut:nil];
            [panel setFrame:screen.frame display:NO];
            fprintf(stderr,"整屏 %.0fx%.0f，面板 %.0fx%.0f，顶边偏移 %.0f\n",NSWidth(screen.frame),NSHeight(screen.frame),NSWidth(panel.frame),NSHeight(panel.frame),NSMaxY(screen.frame)-NSMaxY(panel.frame));
            assert(NSEqualRects(panel.frame,screen.frame));
            [panel orderOut:nil]; advance(.18);
            for (NSScreen *other in NSScreen.screens) {
                if (other==screen) continue;
                NSRect region=NSMakeRect(floor(NSMidX(other.frame))-100,floor(NSMidY(other.frame))-70,200,140);
                NSWindow *tile=block(region);
                tile.backgroundColor=NSColor.blueColor;
                tile.collectionBehavior=NSWindowCollectionBehaviorCanJoinAllSpaces|NSWindowCollectionBehaviorFullScreenAuxiliary;
                [tile orderFrontRegardless]; advance(.5);
                if (tile.screen!=other || !tile.isVisible || !tile.isOnActiveSpace) return 77;
                int tw=0,th=0;
                uint8_t *piece=freezeScreen((__bridge void *)panel,true,false,&tw,&th,NSInsetRect(tile.frame,16,16));
                assert(piece && tw==168*other.backingScaleFactor && th==108*other.backingScaleFactor);
                const uint8_t *pixel=piece+4*((th/2)*tw+tw/2);
                assert(pixel[2]>pixel[0]+50 && pixel[2]>pixel[1]+50);
                fprintf(stderr,"切换屏幕 %.0f × %.0f，倍率 %.1f，取样 %d × %d\n",
                    other.frame.size.width,other.frame.size.height,other.backingScaleFactor,tw,th);
                free(piece);
                [panel orderOut:nil]; [tile close]; advance(.15);
            }
        }
        if (window) {
            CGWindowID number=(CGWindowID)w.windowNumber;
            [SCShareableContent getShareableContentExcludingDesktopWindows:YES onScreenWindowsOnly:YES completionHandler:^(SCShareableContent *content,NSError *err) {
                dispatch_async(dispatch_get_main_queue(),^{
                    for (SCWindow *candidate in content.windows) if (candidate.windowID==number) windows=@[candidate];
                    if (!windows) windows=@[];
                });
            }];
            for (int i=0;!windows && i<100;i++) advance(.04);
            if (windows.count!=1) return 77;
            yc_movie_options(30,1080,number,0);
        }
        yc_movie_start((__bridge void *)w,argv[1],false,false,!window,false);
        if (!waitFor(YC_MOVIE_RUNNING)) { fprintf(stderr,"无法开始录屏，状态 %d\n",stage()); return 2; }
        double before=CMTimeGetSeconds(now());
        advance(.65);
        yc_movie_toggle();
        if (stage()!=YC_MOVIE_PAUSED) return 3;
        double first=CMTimeGetSeconds(now())-before;
        w.backgroundColor=NSColor.systemRedColor; advance(.75);
        w.backgroundColor=NSColor.systemGreenColor; advance(.1);
        yc_movie_toggle();
        if (stage()!=YC_MOVIE_RUNNING) return 4;
        before=CMTimeGetSeconds(now());
        if (window) [w setFrameOrigin:NSMakePoint(NSMinX(w.frame)+65,NSMinY(w.frame)+25)];
        w.backgroundColor=NSColor.greenColor; advance(.65);
        double expected=first+CMTimeGetSeconds(now())-before;
        yc_movie_stop();
        if (!waitFor(YC_MOVIE_SAVED)) { fprintf(stderr,"未完成写盘，状态 %d\n",stage()); return 5; }
        assert(fabs(yc_movie_duration()-expected)<.20);
        fprintf(stderr,"计时器 %.3f 秒，实际录制 %.3f 秒\n",yc_movie_duration(),expected);
        [w close]; [outer close];
        printf("%s\n",path);
    }
    return 0;
}
