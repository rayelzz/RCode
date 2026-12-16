/* 本地录音和实时输入共用设备选择，只有用户开始录音才打开麦克风。 */
#import <AVFoundation/AVFoundation.h>
#include "os/tools.h"
@interface RCodeMic : NSObject<AVCaptureAudioDataOutputSampleBufferDelegate>
@property(nonatomic,strong) AVCaptureSession *session;
@property(nonatomic,strong) dispatch_queue_t queue;
@property(nonatomic,strong) AVAudioFile *file;
@property(atomic) float level;
@property(atomic) BOOL failed;
@property(nonatomic,assign) void (*send)(const void *,size_t);
@end
static RCodeMic *current;
@implementation RCodeMic
- (void)captureOutput:(AVCaptureOutput *)output didOutputSampleBuffer:(CMSampleBufferRef)buf fromConnection:(AVCaptureConnection *)connection {
    CMBlockBufferRef bytes=CMSampleBufferGetDataBuffer(buf);
    if (!bytes) return;
    size_t length=CMBlockBufferGetDataLength(bytes);
    if (!length || length>65536) return;
    NSMutableData *data=[NSMutableData dataWithLength:length];
    if (CMBlockBufferCopyDataBytes(bytes,0,length,data.mutableBytes)!=noErr) return;
    if (!self.send) {
        if (!self.file || self.failed || length%2) return;
        AVAudioPCMBuffer *pcm=[[AVAudioPCMBuffer alloc] initWithPCMFormat:self.file.processingFormat frameCapacity:(AVAudioFrameCount)(length/2)];
        if (!pcm.int16ChannelData) { self.failed=YES; return; }
        pcm.frameLength=pcm.frameCapacity;
        memcpy(pcm.int16ChannelData[0],data.bytes,length);
        int peak=0;
        for (size_t i=0;i<length/2;i++) peak=MAX(peak,abs(pcm.int16ChannelData[0][i]));
        self.level=sqrtf(peak/32768.f);
        if (![self.file writeFromBuffer:pcm error:NULL]) self.failed=YES;
        return;
    }
    dispatch_async(dispatch_get_main_queue(),^{
        if (current!=self) return;
        for (size_t i=0;i<length;i+=16000) self.send((const char *)data.bytes+i,MIN(16000,length-i));
    });
}
@end
void yc_online_stop(void) {
    RCodeMic *mic=current;
    current=nil;
    if (mic) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{ [mic.session stopRunning]; });
}
char *yc_mic_devices(void) {
    NSArray *types;
    if (@available(macOS 14.0,*)) types=@[AVCaptureDeviceTypeMicrophone,AVCaptureDeviceTypeExternal];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    else types=@[AVCaptureDeviceTypeBuiltInMicrophone,AVCaptureDeviceTypeExternalUnknown];
#pragma clang diagnostic pop
    AVCaptureDeviceDiscoverySession *session=[AVCaptureDeviceDiscoverySession discoverySessionWithDeviceTypes:types
        mediaType:AVMediaTypeAudio position:AVCaptureDevicePositionUnspecified];
    NSMutableArray *items=[NSMutableArray array];
    for (AVCaptureDevice *device in session.devices)
        [items addObject:@{@"id":device.uniqueID,@"name":device.localizedName}];
    NSData *json=[NSJSONSerialization dataWithJSONObject:items options:0 error:NULL];
    return json ? strdup([[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding].UTF8String) : NULL;
}
static bool capture(const char *deviceID,NSURL *file,void (*send)(const void *,size_t)) {
    if (current) return false;
    if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]!=AVAuthorizationStatusAuthorized) {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {}];
        return false;
    }
    AVCaptureDevice *device=deviceID && *deviceID ? [AVCaptureDevice deviceWithUniqueID:[NSString stringWithUTF8String:deviceID]] :
        [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeAudio];
    if (!device || ![device hasMediaType:AVMediaTypeAudio]) return false;
    AVCaptureDeviceInput *input=device ? [AVCaptureDeviceInput deviceInputWithDevice:device error:NULL] : nil;
    AVCaptureAudioDataOutput *output=[AVCaptureAudioDataOutput new];
    output.audioSettings=@{AVFormatIDKey:@(kAudioFormatLinearPCM),AVSampleRateKey:@16000,AVNumberOfChannelsKey:@1,
        AVLinearPCMBitDepthKey:@16,AVLinearPCMIsBigEndianKey:@NO,AVLinearPCMIsFloatKey:@NO,AVLinearPCMIsNonInterleaved:@NO};
    RCodeMic *mic=[RCodeMic new];
    mic.session=[AVCaptureSession new];
    if (!input || ![mic.session canAddInput:input]) return false;
    [mic.session addInput:input];
    if (![mic.session canAddOutput:output]) return false;
    [mic.session addOutput:output];
    mic.send=send;
    if (file) {
        mic.file=[[AVAudioFile alloc] initForWriting:file settings:output.audioSettings commonFormat:AVAudioPCMFormatInt16 interleaved:YES error:NULL];
        if (!mic.file) return false;
    }
    mic.queue=dispatch_queue_create("com.rayelzz.rcode.pcm",DISPATCH_QUEUE_SERIAL);
    [output setSampleBufferDelegate:mic queue:mic.queue];
    current=mic;
    [mic.session startRunning];
    if (mic.session.running) return true;
    yc_online_stop();
    return false;
}

bool yc_online_start(const char *device,void (*send)(const void *,size_t)) {
    return send && capture(device,nil,send);
}
bool yc_mic_start(const char *root,const char *device) {
    if (!device || !*device) return yc_tools_listen(root);
    NSString *dir=[[NSString stringWithUTF8String:root] stringByAppendingPathComponent:@"toolbox/data/recordings"];
    if (![NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES
        attributes:@{NSFilePosixPermissions:@0700} error:NULL]) return false;
    NSURL *file=[NSURL fileURLWithPath:[dir stringByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"wav"]]];
    if (capture(device,file,NULL)) return true;
    [NSFileManager.defaultManager removeItemAtURL:file error:NULL];
    return false;
}
float yc_mic_level(void) { return current ? current.level : yc_tools_meter(); }
char *yc_mic_finish(void) {
    if (!current) return yc_tools_finish_audio();
    RCodeMic *mic=current;
    current=nil;
    [mic.session stopRunning];
    NSURL *file=mic.file.url;
    dispatch_sync(mic.queue,^{ mic.file=nil; });
    if (mic.failed || !file) return NULL;
    return strdup(file.path.fileSystemRepresentation);
}

#import <Speech/Speech.h>
bool yc_apple_speech_allowed(void) {
    SFSpeechRecognizerAuthorizationStatus state=[SFSpeechRecognizer authorizationStatus];
    if (state==SFSpeechRecognizerAuthorizationStatusNotDetermined)
        [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus status) {}];
    return state==SFSpeechRecognizerAuthorizationStatusAuthorized;
}

/* 同一可执行文件的单次离线识别进程，不持有用户凭据。 */
char *yc_apple_speech(const char *path,const char *language) {
    @autoreleasepool {
        if ([SFSpeechRecognizer authorizationStatus]!=SFSpeechRecognizerAuthorizationStatusAuthorized) return NULL;
        SFSpeechRecognizer *recognizer=[[SFSpeechRecognizer alloc] initWithLocale:
            [NSLocale localeWithLocaleIdentifier:[NSString stringWithUTF8String:language]]];
        if (!recognizer.supportsOnDeviceRecognition) return NULL;
        SFSpeechURLRecognitionRequest *request=[[SFSpeechURLRecognitionRequest alloc] initWithURL:
            [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]]];
        request.requiresOnDeviceRecognition=YES;
        request.shouldReportPartialResults=NO;
        recognizer.queue=NSOperationQueue.mainQueue;
        __block BOOL done=NO;
        __block NSString *text=nil;
        SFSpeechRecognitionTask *task=[recognizer recognitionTaskWithRequest:request resultHandler:^(SFSpeechRecognitionResult *result,NSError *err) {
            if (result.isFinal) text=result.bestTranscription.formattedString;
            if (result.isFinal || err) done=YES;
        }];
        NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:115];
        while (!done && deadline.timeIntervalSinceNow>0)
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.1]];
        if (!done) [task cancel];
        return text.length ? strdup(text.UTF8String) : NULL;
    }
}
