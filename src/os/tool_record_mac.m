/* 每个采集会话一条串行写入队列。所有音视频轨减去同一段暂停时间，收尾等到最后一帧落盘。 */
#import <Cocoa/Cocoa.h>
#import <AVFoundation/AVFoundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreImage/CoreImage.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "os/tool_record.h"
#include "os/tool_player.h"
#include "os/tool_region.h"
#include "base/util.h"
#include <unistd.h>

static CMTime now(void) { return CMClockGetTime(CMClockGetHostTimeClock()); }

@interface RCodeMovie : NSObject<SCStreamOutput,SCStreamDelegate,AVCaptureVideoDataOutputSampleBufferDelegate> {
    CMTime first,paused,offset,last,resumed;
    CMSampleBufferRef recent;
}
@property(nonatomic,strong) dispatch_queue_t queue;
@property(nonatomic,strong) AVAssetWriter *writer;
@property(nonatomic,strong) AVAssetWriterInput *video,*audio,*microphone;
@property(nonatomic,strong) SCStream *stream;
@property(nonatomic,strong) AVCaptureSession *camera;
@property(nonatomic,strong) CIContext *renderer;
@property(nonatomic,strong) CIImage *face;
@property(nonatomic) int corner;
@property(nonatomic,strong) NSURL *url;
@property(atomic) int state;
@property(atomic) BOOL ending;
@property(atomic) double started,removed,frozen,duration;
@property(atomic) int converting;
@property(atomic) float progress,level;
@property(atomic,strong) NSURL *output;
- (void)finish;
- (void)writeSample:(CMSampleBufferRef)sample type:(SCStreamOutputType)type;
- (void)toggle;
@end

static BOOL append(AVAssetWriterInput *input,CMSampleBufferRef sample,CMTime time) {
    if (!input.readyForMoreMediaData) return YES;
    CMSampleTimingInfo timing={CMSampleBufferGetDuration(sample),time,kCMTimeInvalid};
    CMItemCount count=CMSampleBufferGetNumSamples(sample);
    if (count>1 && CMTIME_IS_NUMERIC(timing.duration)) timing.duration=CMTimeMultiplyByRatio(timing.duration,1,(int32_t)count);
    CMSampleBufferRef adjusted=NULL;
    if (CMSampleBufferCreateCopyWithNewTiming(NULL,sample,1,&timing,&adjusted)!=noErr) return NO;
    BOOL ok=[input appendSampleBuffer:adjusted];
    CFRelease(adjusted);
    return ok;
}

@implementation RCodeMovie
- (void)dealloc { if (recent) CFRelease(recent); }
- (void)toggle {
    if (self.state==YC_MOVIE_RUNNING) {
        paused=now();
        self.frozen=CMTimeGetSeconds(paused)-self.started-self.removed;
        self.state=YC_MOVIE_PAUSED;
    } else if (self.state==YC_MOVIE_PAUSED) {
        resumed=now();
        offset=CMTimeAdd(offset,CMTimeSubtract(resumed,paused));
        self.removed=CMTimeGetSeconds(offset);
        self.state=YC_MOVIE_RUNNING;
    }
}
- (void)finish {
    if (self.state>=YC_MOVIE_ENDING) return;
    self.ending=YES;
    CMTime end=CMTimeSubtract(self.state==YC_MOVIE_PAUSED ? paused : now(),offset);
    [self.camera stopRunning];
    self.camera=nil;
    self.face=nil;
    if (CMTIME_IS_NUMERIC(first)) self.duration=CMTimeGetSeconds(CMTimeSubtract(end,first));
    self.state=YC_MOVIE_ENDING;
    SCStream *stream=self.stream;
    self.stream=nil;
    [stream stopCaptureWithCompletionHandler:nil];
    if (!recent || self.writer.status!=AVAssetWriterStatusWriting) {
        if (self.writer.status==AVAssetWriterStatusWriting) [self.writer cancelWriting];
        self.state=YC_MOVIE_FAILED;
        return;
    }
    /* 静止画面没有连续帧。用最后一帧覆盖空白，并明确截断末帧的推算时长。 */
    if (CMTimeCompare(end,last)>0) {
        append(self.video,recent,end);
        [self.writer endSessionAtSourceTime:end];
    }
    [self.video markAsFinished];
    [self.audio markAsFinished];
    [self.microphone markAsFinished];
    [self.writer finishWritingWithCompletionHandler:^{
        self.state=self.writer.status==AVAssetWriterStatusCompleted ? YC_MOVIE_SAVED : YC_MOVIE_FAILED;
    }];
}
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error {
    if (error) NSLog(@"录屏中止 %ld",(long)error.code);
    dispatch_async(self.queue,^{ [self finish]; });
}
- (void)captureOutput:(AVCaptureOutput *)output didOutputSampleBuffer:(CMSampleBufferRef)sample fromConnection:(AVCaptureConnection *)connection {
    CVImageBufferRef image=CMSampleBufferGetImageBuffer(sample);
    if (!self.ending && image) self.face=[CIImage imageWithCVPixelBuffer:image];
}
- (CMSampleBufferRef)composite:(CMSampleBufferRef)input CF_RETURNS_RETAINED {
    CVPixelBufferRef original=CMSampleBufferGetImageBuffer(input);
    if (!original || !self.face || !self.corner) return NULL;
    size_t w=CVPixelBufferGetWidth(original),h=CVPixelBufferGetHeight(original);
    CGFloat side=round(MIN(w,h)*.23),pad=MAX(4,round(side*.12));
    CGRect source=self.face.extent;
    if (CGRectIsEmpty(source)) return NULL;
    CGFloat crop=MIN(source.size.width,source.size.height),scale=side/crop;
    CGFloat x=self.corner%2 ? w-side-pad : pad,y=self.corner<=2 ? pad : h-side-pad;
    CGAffineTransform transform=CGAffineTransformMake(-scale,0,0,scale,
        x+side/2+CGRectGetMidX(source)*scale,y+side/2-CGRectGetMidY(source)*scale);
    CIImage *face=[[self.face imageByApplyingTransform:transform] imageByCroppingToRect:CGRectMake(x,y,side,side)];
    CIImage *frame=[face imageByCompositingOverImage:[CIImage imageWithCVPixelBuffer:original]];
    CVPixelBufferRef dest=NULL;
    NSDictionary *opts=@{(id)kCVPixelBufferIOSurfacePropertiesKey:@{}};
    if (CVPixelBufferCreate(NULL,w,h,kCVPixelFormatType_32BGRA,(__bridge CFDictionaryRef)opts,&dest)!=kCVReturnSuccess) return NULL;
    if (!self.renderer) self.renderer=[CIContext contextWithOptions:@{kCIContextCacheIntermediates:@NO}];
    [self.renderer render:frame toCVPixelBuffer:dest];
    CMSampleBufferRef buffer=NULL;
    CMVideoFormatDescriptionRef desc=NULL;
    CMSampleTimingInfo timing={CMSampleBufferGetDuration(input),CMSampleBufferGetPresentationTimeStamp(input),kCMTimeInvalid};
    if (CMVideoFormatDescriptionCreateForImageBuffer(NULL,dest,&desc)==noErr) {
        CMSampleBufferCreateReadyWithImageBuffer(NULL,dest,desc,&timing,&buffer);
        CFRelease(desc);
    }
    CFRelease(dest);
    return buffer;
}
- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type {
    [self writeSample:sample type:type];
}
- (void)writeSample:(CMSampleBufferRef)sample type:(SCStreamOutputType)type {
    if (self.ending || self.state==YC_MOVIE_PAUSED || !CMSampleBufferDataIsReady(sample)) return;
    BOOL screen=type==SCStreamOutputTypeScreen;
    if (screen) {
        NSArray *attachments=(__bridge NSArray *)CMSampleBufferGetSampleAttachmentsArray(sample,false);
        NSNumber *status=attachments.firstObject[SCStreamFrameInfoStatus];
        if (!status || status.intValue!=SCFrameStatusComplete || !CMSampleBufferGetImageBuffer(sample)) return;
    }
    CMTime pts=CMSampleBufferGetPresentationTimeStamp(sample);
    if (!CMTIME_IS_NUMERIC(pts) || (CMTIME_IS_VALID(resumed) && CMTimeCompare(pts,resumed)<0)) return;
    if (!CMTIME_IS_VALID(first)) {
        if (!screen) return;
        if (![self.writer startWriting]) { NSLog(@"无法写入 %ld",(long)self.writer.error.code); [self finish]; return; }
        first=pts; offset=kCMTimeZero;
        [self.writer startSessionAtSourceTime:first];
        self.started=CMTimeGetSeconds(first);
        self.state=YC_MOVIE_RUNNING;
    }
    pts=CMTimeSubtract(pts,offset);
    if (CMTimeCompare(pts,first)<0) return;
    AVAssetWriterInput *input=screen ? self.video : (type==SCStreamOutputTypeAudio ? self.audio : self.microphone);
    if (!input || !input.readyForMoreMediaData) return;
    if (screen && recent && CMTimeCompare(pts,last)<=0) return;
    if (!screen) {
        const AudioStreamBasicDescription *fmt=CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(sample));
        CMBlockBufferRef data=CMSampleBufferGetDataBuffer(sample);
        if (data && fmt && fmt->mBitsPerChannel==32 && (fmt->mFormatFlags & kAudioFormatFlagIsFloat)) {
            float samples[512],peak=0;
            size_t n=MIN(sizeof samples,CMBlockBufferGetDataLength(data));
            if (CMBlockBufferCopyDataBytes(data,0,n,samples)==noErr) {
                for (size_t i=0;i<n/sizeof(float);i++) peak=fmaxf(peak,fabsf(samples[i]));
                self.level=fminf(1,sqrtf(peak));
            }
        }
    }
    CMSampleBufferRef mixed=screen && self.face ? [self composite:sample] : NULL;
    if (mixed) sample=mixed;
    if (!append(input,sample,pts)) {
        if (mixed) CFRelease(mixed);
        NSLog(@"无法追加帧 %ld",(long)self.writer.error.code);
        [self finish]; return;
    }
    if (screen) {
        if (recent) CFRelease(recent);
        recent=mixed ?: (CMSampleBufferRef)CFRetain(sample);
        last=pts;
    }
}
@end

static RCodeMovie *movie;
static AVAssetWriterInput *track(RCodeMovie *j,AVMediaType media,NSDictionary *settings) {
    AVAssetWriterInput *input=[AVAssetWriterInput assetWriterInputWithMediaType:media outputSettings:settings];
    input.expectsMediaDataInRealTime=YES;
    if (![j.writer canAddInput:input]) return nil;
    [j.writer addInput:input];
    return input;
}
static NSArray<SCWindow *> *windows;
static int rate=30,pixels=1920,position;
static CGWindowID target;
static NSRect selectedRegion;
static CGDirectDisplayID selectedDisplay;
bool yc_movie_select_region(void *window,const char *hint) {
    NSWindow *w=(__bridge NSWindow *)window;
    NSScreen *screen=w.screen;
    if (!screen) return false;
    [w orderOut:nil];
    NSRect area;
    bool selected=yc_pick_region(screen,&area,[NSString stringWithUTF8String:hint]);
    [w makeKeyAndOrderFront:nil];
    if (!selected) return false;
    selectedRegion=NSOffsetRect(area,NSMinX(screen.frame),NSMinY(screen.frame));
    selectedDisplay=[screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    return true;
}
void yc_movie_windows(void) {
    windows=nil;
    if (!CGPreflightScreenCaptureAccess() && !CGRequestScreenCaptureAccess()) { windows=@[]; return; }
    [SCShareableContent getShareableContentExcludingDesktopWindows:YES onScreenWindowsOnly:YES completionHandler:^(SCShareableContent *content,NSError *error) {
        NSMutableArray *result=[NSMutableArray array];
        for (SCWindow *w in content.windows) if (w.windowLayer==0 && w.owningApplication.processID!=getpid() &&
            w.frame.size.width>=80 && w.frame.size.height>=60 && (w.title.length || w.owningApplication.applicationName.length)) [result addObject:w];
        dispatch_async(dispatch_get_main_queue(),^{ windows=result; });
    }];
}
int yc_movie_window_count(void) { return windows ? (int)windows.count : -1; }
unsigned yc_movie_window(int index,char *title,int cap) {
    if (index<0 || index>=(int)windows.count) return 0;
    SCWindow *item=windows[index];
    yc_snprintf(title,(size_t)cap,"%s  %s",item.owningApplication.applicationName.UTF8String ?: "",item.title.UTF8String ?: "");
    return item.windowID;
}
void yc_movie_options(int fps,int dimension,unsigned window_id,int camera) {
    target=window_id;
    position=camera;
    rate=fps==60 || fps==24 || fps==10 ? fps : 30;
    pixels=MAX(320,MIN(3840,dimension));
}
void yc_movie_start(void *window,const char *root,bool microphone,bool pointer,bool region,bool sound) {
    if (movie.converting==1 || (movie.state>YC_MOVIE_IDLE && movie.state<YC_MOVIE_SAVED)) return;
    RCodeMovie *j=[RCodeMovie new];
    movie=j;
    j.state=YC_MOVIE_FAILED;
    if (!CGPreflightScreenCaptureAccess() && !CGRequestScreenCaptureAccess()) return;
    if (microphone && [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]!=AVAuthorizationStatusAuthorized) {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL ok) {}];
        return;
    }
    j.corner=position;
    if (j.corner && [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo]!=AVAuthorizationStatusAuthorized) {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL granted) {}];
        return;
    }
    CGWindowID windowID=target;
    NSWindow *w=(__bridge NSWindow *)window;
    CGDirectDisplayID screenID=[w.screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    if (!screenID) return;
    NSRect frame=w.screen.frame, area=region ? NSIntersectionRect(w.frame,frame) : frame;
    if (region && selectedDisplay) {
        if (selectedDisplay!=screenID) return;
        area=NSIntersectionRect(selectedRegion,frame);
    }
    if (windowID) {
        area=NSZeroRect;
        for (SCWindow *item in windows) if (item.windowID==windowID) area=item.frame;
    }
    if (NSIsEmptyRect(area)) return;
    area.origin.x-=frame.origin.x;
    area.origin.y=NSMaxY(frame)-NSMaxY(area);
    CGWindowID omit=w.styleMask&NSWindowStyleMaskTitled ? (CGWindowID)w.windowNumber : 0;
    int fps=rate;
    CGFloat scale=MIN(w.screen.backingScaleFactor,pixels/MAX(area.size.width,area.size.height));
    NSInteger width=(NSInteger)floor(area.size.width*scale/2)*2,height=(NSInteger)floor(area.size.height*scale/2)*2;
    if (width<16 || height<16) return;
    NSString *folder=[[NSString stringWithUTF8String:root] stringByAppendingPathComponent:@"toolbox/data/movies"];
    if (![NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:YES
        attributes:@{NSFilePosixPermissions:@0700} error:NULL]) return;
    NSString *name=[NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"mov"];
    j.url=[NSURL fileURLWithPath:[folder stringByAppendingPathComponent:name]];
    j.queue=dispatch_queue_create("com.rayelzz.rcode.record",DISPATCH_QUEUE_SERIAL);
    j.state=YC_MOVIE_STARTING;
    [SCShareableContent getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:YES completionHandler:^(SCShareableContent *content,NSError *err) {
        dispatch_async(j.queue,^{
            SCDisplay *display=nil;
            for (SCDisplay *candidate in content.displays) if (candidate.displayID==screenID) display=candidate;
            SCWindow *subject=nil;
            for (SCWindow *item in content.windows) if (windowID && item.windowID==windowID && item.isOnScreen) subject=item;
            if ((windowID ? !subject : !display) || j.ending) { NSLog(@"未找到显示器 %ld",(long)err.code); j.state=YC_MOVIE_FAILED; return; }
            NSMutableArray *excluded=[NSMutableArray array];
            for (SCWindow *item in content.windows) if (omit && item.windowID==omit) [excluded addObject:item];
            SCContentFilter *filter=subject ? [[SCContentFilter alloc] initWithDesktopIndependentWindow:subject] :
                [[SCContentFilter alloc] initWithDisplay:display excludingWindows:excluded];
            SCStreamConfiguration *cfg=[SCStreamConfiguration new];
            cfg.width=width; cfg.height=height;
            if (region && !subject) cfg.sourceRect=area;
            cfg.minimumFrameInterval=CMTimeMake(1,fps);
            cfg.showsCursor=pointer;
            cfg.queueDepth=5;
            cfg.pixelFormat=kCVPixelFormatType_32BGRA;
            cfg.capturesAudio=sound;
            cfg.excludesCurrentProcessAudio=YES;
            if (@available(macOS 15.0,*)) { cfg.captureMicrophone=microphone; cfg.showMouseClicks=pointer; }
            else if (microphone) { j.state=YC_MOVIE_FAILED; return; }
            j.writer=[AVAssetWriter assetWriterWithURL:j.url fileType:AVFileTypeQuickTimeMovie error:NULL];
            j.writer.movieFragmentInterval=CMTimeMake(2,1);
            j.video=track(j,AVMediaTypeVideo,@{AVVideoCodecKey:AVVideoCodecTypeH264,AVVideoWidthKey:@(width),AVVideoHeightKey:@(height)});
            NSDictionary *audio=@{AVFormatIDKey:@(kAudioFormatMPEG4AAC),AVSampleRateKey:@48000,AVNumberOfChannelsKey:@2,AVEncoderBitRateKey:@128000};
            if (sound) j.audio=track(j,AVMediaTypeAudio,audio);
            if (microphone) j.microphone=track(j,AVMediaTypeAudio,audio);
            j.stream=[[SCStream alloc] initWithFilter:filter configuration:cfg delegate:j];
            BOOL ok=j.video && [j.stream addStreamOutput:j type:SCStreamOutputTypeScreen sampleHandlerQueue:j.queue error:NULL];
            if (sound) ok=ok && j.audio && [j.stream addStreamOutput:j type:SCStreamOutputTypeAudio sampleHandlerQueue:j.queue error:NULL];
            if (@available(macOS 15.0,*)) if (microphone)
                ok=ok && j.microphone && [j.stream addStreamOutput:j type:SCStreamOutputTypeMicrophone sampleHandlerQueue:j.queue error:NULL];
            if (!ok) { NSLog(@"无法添加录制轨道 %ld",(long)j.writer.error.code); j.stream=nil; j.state=YC_MOVIE_FAILED; return; }
            if (j.corner) {
                AVCaptureDevice *device=[AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
                AVCaptureDeviceInput *camera=device ? [AVCaptureDeviceInput deviceInputWithDevice:device error:NULL] : nil;
                AVCaptureVideoDataOutput *frames=[AVCaptureVideoDataOutput new];
                frames.alwaysDiscardsLateVideoFrames=YES;
                frames.videoSettings=@{(id)kCVPixelBufferPixelFormatTypeKey:@(kCVPixelFormatType_32BGRA)};
                j.camera=[AVCaptureSession new];
                if (!camera || ![j.camera canAddInput:camera]) { [j finish]; return; }
                [j.camera addInput:camera];
                if (![j.camera canAddOutput:frames]) { [j finish]; return; }
                [j.camera addOutput:frames];
                [frames setSampleBufferDelegate:j queue:j.queue];
                [j.camera startRunning];
                if (!j.camera.running) { [j finish]; return; }
            }
            [j.stream startCaptureWithCompletionHandler:^(NSError *error) {
                if (error) { NSLog(@"无法开始采集 %ld",(long)error.code); dispatch_async(j.queue,^{ [j finish]; }); }
            }];
        });
    }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,12*NSEC_PER_SEC),j.queue,^{
        if (j.state==YC_MOVIE_STARTING) [j finish];
    });
}
void yc_movie_toggle(void) {
    RCodeMovie *j=movie;
    if (j.queue) dispatch_sync(j.queue,^{ [j toggle]; });
}
void yc_movie_stop(void) {
    RCodeMovie *j=movie;
    if (j.queue) dispatch_async(j.queue,^{ [j finish]; });
}
int yc_movie_state(char *file,int cap,double *elapsed) {
    if (!movie && getenv("YCODE_SELFTEST") && getenv("RCODE_C99_MOVIE")) {
        movie=[RCodeMovie new];
        movie.url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:getenv("RCODE_C99_MOVIE")]];
        movie.queue=dispatch_queue_create("rcode.test.movie",DISPATCH_QUEUE_SERIAL);
        movie.duration=2;
        movie.state=YC_MOVIE_SAVED;
    }
    int state=movie.state;
    *elapsed=state==YC_MOVIE_PAUSED ? movie.frozen : 0;
    if (state==YC_MOVIE_RUNNING) *elapsed=CMTimeGetSeconds(now())-movie.started-movie.removed;
    if (state==YC_MOVIE_SAVED) yc_snprintf(file,(size_t)cap,"%s",movie.url.path.fileSystemRepresentation);
    return state;
}

float yc_movie_level(void) { return movie.state==YC_MOVIE_RUNNING ? movie.level : 0; }
double yc_movie_duration(void) { return movie.duration; }

static void completed(RCodeMovie *j,NSURL *output,BOOL ok) {
    if (ok) {
        j.output=output;
        j.progress=1;
    } else [NSFileManager.defaultManager removeItemAtURL:output error:NULL];
    j.converting=ok ? 2 : -1;
}

/* 本地录制原件保持不变。导出使用独立文件，失败时仍可打开原件。 */
void yc_movie_export(bool gif,double begin,double end,double speed,float first,float second) {
    RCodeMovie *j=movie;
    if (j.state!=YC_MOVIE_SAVED || j.converting==1) return;
    if ((gif && end-begin>30*speed+.01) || speed<.5 || speed>4 || !isfinite(speed) || !isfinite(begin) || !isfinite(end) || begin<0 || end<=begin || end>j.duration+.05) { j.converting=-1; return; }
    j.converting=1; j.progress=0; j.output=nil;
    dispatch_async(j.queue,^{
        NSURL *dest=[[j.url.URLByDeletingLastPathComponent URLByAppendingPathComponent:NSUUID.UUID.UUIDString] URLByAppendingPathExtension:gif ? @"gif" : @"mp4"];
        AVURLAsset *asset=[AVURLAsset URLAssetWithURL:j.url options:nil];
        if (!gif) {
            CMTimeRange range=CMTimeRangeFromTimeToTime(CMTimeMakeWithSeconds(begin,60000),CMTimeMakeWithSeconds(end,60000));
            AVMutableComposition *composition=[AVMutableComposition composition];
            [composition insertTimeRange:range ofAsset:asset atTime:kCMTimeZero completionHandler:^(NSError *error) {
                if (error) { completed(j,dest,NO); return; }
                if (speed!=1) [composition scaleTimeRange:CMTimeRangeMake(kCMTimeZero,range.duration)
                                              toDuration:CMTimeMultiplyByFloat64(range.duration,1/speed)];
                AVAudioMix *mix=nil;
                NSMutableArray *tracks=[NSMutableArray array];
                for (AVMutableCompositionTrack *track in composition.tracks) if ([track.mediaType isEqual:AVMediaTypeAudio]) [tracks addObject:track];
                if (first==0 && (tracks.count<2 || second==0)) {
                    for (AVMutableCompositionTrack *track in tracks) [composition removeTrack:track];
                } else mix=yc_track_mix(tracks,first,second);
                AVAssetExportSession *session=[AVAssetExportSession exportSessionWithAsset:composition presetName:AVAssetExportPresetHighestQuality];
                if (!session || ![session.supportedFileTypes containsObject:AVFileTypeMPEG4]) { completed(j,dest,NO); return; }
                session.audioMix=mix;
                session.outputURL=dest;
                session.outputFileType=AVFileTypeMPEG4;
                session.audioTimePitchAlgorithm=AVAudioTimePitchAlgorithmTimeDomain;
                [session exportAsynchronouslyWithCompletionHandler:^{ completed(j,dest,session.status==AVAssetExportSessionStatusCompleted); }];
            }];
            return;
        }
        double seconds=(end-begin)/speed;
        NSUInteger frames=MAX(1,(NSUInteger)ceil(seconds*10));
        CGImageDestinationRef output=CGImageDestinationCreateWithURL((__bridge CFURLRef)dest,CFSTR("com.compuserve.gif"),frames,NULL);
        if (!output) { completed(j,dest,NO); return; }
        NSDictionary *global=@{(id)kCGImagePropertyGIFDictionary:@{(id)kCGImagePropertyGIFLoopCount:@0}};
        NSDictionary *frameOptions=@{(id)kCGImagePropertyGIFDictionary:@{(id)kCGImagePropertyGIFDelayTime:@(seconds/frames)}};
        CGImageDestinationSetProperties(output,(__bridge CFDictionaryRef)global);
        AVAssetImageGenerator *reader=[[AVAssetImageGenerator alloc] initWithAsset:asset];
        reader.maximumSize=CGSizeMake(960,960);
        reader.appliesPreferredTrackTransform=YES;
        reader.requestedTimeToleranceBefore=kCMTimeZero;
        reader.requestedTimeToleranceAfter=kCMTimeZero;
        BOOL ok=YES;
        for (NSUInteger i=0;i<frames;i++) @autoreleasepool {
            CMTime time=CMTimeMakeWithSeconds(begin+i*(end-begin)/frames,600);
            __block CGImageRef image=NULL;
            dispatch_semaphore_t ready=dispatch_semaphore_create(0);
            [reader generateCGImageAsynchronouslyForTime:time completionHandler:^(CGImageRef result,CMTime at,NSError *err) {
                if (result) image=CGImageRetain(result);
                dispatch_semaphore_signal(ready);
            }];
            dispatch_semaphore_wait(ready,DISPATCH_TIME_FOREVER);
            if (!image) { ok=NO; break; }
            CGImageDestinationAddImage(output,image,(__bridge CFDictionaryRef)frameOptions);
            CGImageRelease(image);
            j.progress=(float)i/frames;
        }
        ok=ok && CGImageDestinationFinalize(output);
        CFRelease(output);
        completed(j,dest,ok);
    });
}
int yc_movie_progress(char *file,int cap,float *progress) {
    int result=movie.converting;
    *progress=movie.progress;
    if (result==2) yc_snprintf(file,(size_t)cap,"%s",movie.output.path.fileSystemRepresentation);
    return result;
}
bool yc_movie_discard(void) {
    if (movie.state!=YC_MOVIE_SAVED || movie.converting==1) return false;
    if (![NSFileManager.defaultManager trashItemAtURL:movie.url resultingItemURL:nil error:NULL]) return false;
    movie=nil;
    return true;
}
