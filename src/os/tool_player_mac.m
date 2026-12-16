/* 播放器和 CUI 共用主线程。缩略图、波形从同一份原片在后台解码。 */
#import <Cocoa/Cocoa.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreImage/CoreImage.h>
#include "os/tool_player.h"

static AVPlayer *player;
static NSArray<AVAssetTrack *> *audioTracks;
AVAudioMix *yc_track_mix(NSArray *tracks,float first,float second) {
    if (!tracks.count) return nil;
    AVMutableAudioMix *mix=[AVMutableAudioMix audioMix];
    NSMutableArray *params=[NSMutableArray array];
    for (AVAssetTrack *track in tracks) {
        AVMutableAudioMixInputParameters *input=[AVMutableAudioMixInputParameters audioMixInputParametersWithTrack:track];
        [input setVolume:params.count ? second : first atTime:kCMTimeZero];
        [params addObject:input];
    }
    mix.inputParameters=params;
    return mix;
}
void yc_player_gain(float first,float second) {
    player.muted=first<=0 && (audioTracks.count<2 || second<=0);
    player.currentItem.audioMix=yc_track_mix(audioTracks,first,second);
}
static AVPlayerItemVideoOutput *video;
static CIContext *context;
static NSData *frames[YC_FILM_FRAMES],*pixels;
static int widths[YC_FILM_FRAMES],heights[YC_FILM_FRAMES];

static NSData *rgba(CGImageRef image) {
    size_t w=CGImageGetWidth(image),h=CGImageGetHeight(image);
    if (!w || !h || w*h>1920*1080) return nil;
    NSMutableData *data=[NSMutableData dataWithLength:w*h*4];
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx=CGBitmapContextCreate(data.mutableBytes,w,h,8,4*w,space,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!ctx) return nil;
    CGContextDrawImage(ctx,CGRectMake(0,0,w,h),image);
    CGContextRelease(ctx);
    return data;
}
static void peaks(AVAsset *asset,AVAssetTrack *track,double duration,float *out) {
    AVAssetReader *reader=[AVAssetReader assetReaderWithAsset:asset error:NULL];
    NSDictionary *format=@{AVFormatIDKey:@(kAudioFormatLinearPCM),AVLinearPCMIsFloatKey:@YES,AVLinearPCMBitDepthKey:@32,
                            AVLinearPCMIsNonInterleaved:@NO,AVLinearPCMIsBigEndianKey:@NO};
    AVAssetReaderTrackOutput *audio=[AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:track outputSettings:format];
    if (![reader canAddOutput:audio]) return;
    [reader addOutput:audio];
    if (![reader startReading]) return;
    NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:20];
    while (deadline.timeIntervalSinceNow>0 && reader.status==AVAssetReaderStatusReading) @autoreleasepool {
        CMSampleBufferRef sample=[audio copyNextSampleBuffer];
        if (!sample) break;
        double t=CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sample));
        CMBlockBufferRef block=CMSampleBufferGetDataBuffer(sample);
        if (block && t>=0 && t<duration) {
            int at=MIN(YC_FILM_PEAKS-1,(int)(t/duration*YC_FILM_PEAKS));
            size_t n=CMBlockBufferGetDataLength(block);
            float buf[2048];
            for (size_t p=0;p<n;p+=sizeof buf) {
                size_t len=MIN(sizeof buf,n-p);
                if (CMBlockBufferCopyDataBytes(block,p,len,buf)!=noErr) break;
                for (size_t i=0;i<len/sizeof(float);i++) out[at]=fmaxf(out[at],fabsf(buf[i]));
            }
        }
        CFRelease(sample);
    }
    [reader cancelReading];
}
void yc_player_close(void) {
    [player pause]; audioTracks=nil; player=nil; video=nil; context=nil; pixels=nil;
    for (int i=0;i<YC_FILM_FRAMES;i++) frames[i]=nil;
}
void yc_player_open(const char *path,double duration,yc_film *info) {
    yc_player_close();
    *info=(yc_film){0};
    NSURL *file=[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    info->bytes=[NSFileManager.defaultManager attributesOfItemAtPath:file.path error:NULL].fileSize;
    AVURLAsset *asset=[AVURLAsset URLAssetWithURL:file options:nil];
    AVPlayerItem *item=[AVPlayerItem playerItemWithAsset:asset];
    video=[[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:@{(id)kCVPixelBufferPixelFormatTypeKey:@(kCVPixelFormatType_32BGRA)}];
    video.suppressesPlayerRendering=YES;
    [item addOutput:video];
    player=[AVPlayer playerWithPlayerItem:item];
    context=[CIContext contextWithOptions:@{kCIContextCacheIntermediates:@NO}];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        AVAssetImageGenerator *reader=[[AVAssetImageGenerator alloc] initWithAsset:asset];
        reader.maximumSize=CGSizeMake(200,120);
        reader.appliesPreferredTrackTransform=YES;
        reader.requestedTimeToleranceBefore=kCMTimeZero;
        reader.requestedTimeToleranceAfter=kCMTimeZero;
        NSMutableArray *times=[NSMutableArray array];
        for (int i=0;i<YC_FILM_FRAMES;i++) [times addObject:[NSValue valueWithCMTime:CMTimeMakeWithSeconds(i*duration/YC_FILM_FRAMES,60000)]];
        [reader generateCGImagesAsynchronouslyForTimes:times completionHandler:^(CMTime requested,CGImageRef img,CMTime actual,AVAssetImageGeneratorResult status,NSError *err) {
            int i=(int)lround(CMTimeGetSeconds(requested)/duration*YC_FILM_FRAMES);
            if (i<0 || i>=YC_FILM_FRAMES || !img) return;
            NSData *data=rgba(img);
            int w=(int)CGImageGetWidth(img),h=(int)CGImageGetHeight(img);
            dispatch_async(dispatch_get_main_queue(),^{
                if (player.currentItem!=item) return;
                widths[i]=w; heights[i]=h; frames[i]=data;
            });
        }];
        yc_film result={0};
        /* 这里读的是已写完的本地 MOV，所有同步读取都在后台线程。 */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        CGSize size=[asset tracksWithMediaType:AVMediaTypeVideo].firstObject.naturalSize;
        result.width=(int)size.width;
        result.height=(int)size.height;
        NSArray *tracks=[asset tracksWithMediaType:AVMediaTypeAudio];
        dispatch_async(dispatch_get_main_queue(),^{
            if (player.currentItem!=item) return;
            audioTracks=tracks; info->tracks=(int)tracks.count;
        });
        for (AVAssetTrack *track in tracks) peaks(asset,track,duration,result.peaks);
#pragma clang diagnostic pop
        dispatch_async(dispatch_get_main_queue(),^{
            if (player.currentItem!=item) return;
            info->width=result.width; info->height=result.height;
            memcpy(info->peaks,result.peaks,sizeof result.peaks);
            info->loaded=true;
        });
    });
}
double yc_player_time(bool *playing) {
    *playing=player.rate>0;
    double time=CMTimeGetSeconds(player.currentTime);
    return isfinite(time) ? time : 0;
}
void yc_player_move(double time,double until,double speed) {
    [player pause];
    player.currentItem.forwardPlaybackEndTime=speed>0 ? CMTimeMakeWithSeconds(until,60000) : kCMTimeInvalid;
    [player seekToTime:CMTimeMakeWithSeconds(time,60000) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
    if (speed>0) player.rate=(float)speed;
}
const void *yc_player_pixels(int index,int *w,int *h) {
    if (index>=0 && index<YC_FILM_FRAMES) {
        *w=widths[index]; *h=heights[index];
        return frames[index].bytes;
    }
    CMTime time=player.currentTime;
    if (![video hasNewPixelBufferForItemTime:time]) return NULL;
    CVPixelBufferRef buffer=[video copyPixelBufferForItemTime:time itemTimeForDisplay:NULL];
    if (!buffer) return NULL;
    CIImage *image=[CIImage imageWithCVPixelBuffer:buffer];
    double ratio=MIN(1,MIN(1600.0/image.extent.size.width,900.0/image.extent.size.height));
    if (ratio<1) image=[image imageByApplyingTransform:CGAffineTransformMakeScale(ratio,ratio)];
    CGImageRef frame=[context createCGImage:image fromRect:image.extent];
    CVPixelBufferRelease(buffer);
    if (!frame) return NULL;
    pixels=rgba(frame);
    *w=(int)CGImageGetWidth(frame); *h=(int)CGImageGetHeight(frame);
    CGImageRelease(frame);
    return pixels.bytes;
}
int yc_player_save(const char *path,const char *name) {
    NSSavePanel *panel=NSSavePanel.savePanel;
    panel.nameFieldStringValue=[NSString stringWithUTF8String:name];
    if ([panel runModal]!=NSModalResponseOK) return 0;
    NSURL *src=[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    if ([panel.URL isEqual:src]) return 1;
    NSFileManager *files=NSFileManager.defaultManager;
    if (![files fileExistsAtPath:panel.URL.path]) return [files copyItemAtURL:src toURL:panel.URL error:NULL] ? 1 : -1;
    NSURL *tmp=[panel.URL.URLByDeletingLastPathComponent URLByAppendingPathComponent:NSUUID.UUID.UUIDString];
    if (![files copyItemAtURL:src toURL:tmp error:NULL]) return -1;
    if ([files replaceItemAtURL:panel.URL withItemAtURL:tmp backupItemName:nil options:0 resultingItemURL:NULL error:NULL]) return 1;
    [files removeItemAtURL:tmp error:NULL];
    return -1;
}
bool yc_player_copy(const char *path) {
    NSURL *src=[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    [NSPasteboard.generalPasteboard clearContents];
    return [NSPasteboard.generalPasteboard writeObjects:@[src]];
}
