#import <Foundation/Foundation.h>
#include "os/tool_socket.h"

/* 每次只保留一条待读消息。等待时检查发送队列，避免麦克风采集被网络阻塞。 */
@interface RCodeSocket : NSObject<NSURLSessionTaskDelegate>
@property(nonatomic,strong) NSURLSessionWebSocketTask *task;
@property(nonatomic,strong) NSURLSession *session;
@property(nonatomic,strong) dispatch_semaphore_t signal;
@property(atomic,strong) NSData *data;
@property(nonatomic) BOOL pending;
@end
@implementation RCodeSocket
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task willPerformHTTPRedirection:(NSHTTPURLResponse *)response
    newRequest:(NSURLRequest *)request completionHandler:(void (^)(NSURLRequest *))completionHandler {
    completionHandler(nil);
}
@end

void *yc_ws_connect(const char *url,const char **headers) {
    @autoreleasepool {
        NSURL *endpoint=[NSURL URLWithString:[NSString stringWithUTF8String:url]];
        if (!endpoint) return NULL;
        NSMutableURLRequest *request=[NSMutableURLRequest requestWithURL:endpoint];
        for (int i=0;headers[i];i+=2) {
            NSString *key=[NSString stringWithUTF8String:headers[i]],*value=[NSString stringWithUTF8String:headers[i+1]];
            if (!key.length || !value.length || [value rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location!=NSNotFound) return NULL;
            [request setValue:value forHTTPHeaderField:key];
        }
        NSURLSessionConfiguration *config=NSURLSessionConfiguration.ephemeralSessionConfiguration;
        config.timeoutIntervalForRequest=20;
        config.timeoutIntervalForResource=300;
        RCodeSocket *s=[RCodeSocket new];
        s.signal=dispatch_semaphore_create(0);
        s.session=[NSURLSession sessionWithConfiguration:config delegate:s delegateQueue:nil];
        s.task=[s.session webSocketTaskWithRequest:request];
        s.task.maximumMessageSize=1<<20;
        [s.task resume];
        return (__bridge_retained void *)s;
    }
}
bool yc_ws_put(void *socket,const void *bytes,size_t count,bool binary) {
    @autoreleasepool {
        RCodeSocket *s=(__bridge RCodeSocket *)socket;
        NSData *data=[NSData dataWithBytes:bytes length:count];
        NSURLSessionWebSocketMessage *msg=binary ? [[NSURLSessionWebSocketMessage alloc] initWithData:data] :
            [[NSURLSessionWebSocketMessage alloc] initWithString:[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]];
        dispatch_semaphore_t done=dispatch_semaphore_create(0);
        __block BOOL sent=NO;
        [s.task sendMessage:msg completionHandler:^(NSError *e) { sent=e==nil; dispatch_semaphore_signal(done); }];
        return !dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC)) && sent;
    }
}
int yc_ws_read(void *socket,char **bytes,size_t *count) {
    @autoreleasepool {
        RCodeSocket *s=(__bridge RCodeSocket *)socket;
        if (!s.pending) {
            s.pending=YES;
            [s.task receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage *msg,NSError *e) {
                s.data=e ? nil : msg.data ?: [msg.string dataUsingEncoding:NSUTF8StringEncoding];
                dispatch_semaphore_signal(s.signal);
            }];
        }
        if (dispatch_semaphore_wait(s.signal,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_MSEC))) return 0;
        s.pending=NO;
        NSData *data=s.data;
        s.data=nil;
        if (!data) return -1;
        *bytes=malloc(data.length+1);
        if (!*bytes) return -1;
        *count=data.length;
        [data getBytes:*bytes length:*count];
        (*bytes)[*count]=0;
        return 1;
    }
}
void yc_ws_close(void *socket) {
    @autoreleasepool {
        RCodeSocket *s=(__bridge_transfer RCodeSocket *)socket;
        [s.task cancelWithCloseCode:NSURLSessionWebSocketCloseCodeNormalClosure reason:nil];
        [s.session invalidateAndCancel];
    }
}
