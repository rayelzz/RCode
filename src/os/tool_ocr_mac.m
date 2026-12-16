/* 在隔离进程中分块识别。每个分块留出上下文，只收中心落在本块内的文本行。 */
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <Vision/Vision.h>
#include "os/tools.h"

@interface RCodeLine : NSObject
@property(nonatomic) CGRect box;
@property(nonatomic,copy) NSString *text;
@end
@implementation RCodeLine
@end

static NSString *layout(NSMutableArray<RCodeLine *> *items,bool preserve) {
    [items sortUsingComparator:^NSComparisonResult(RCodeLine *a,RCodeLine *b) {
        return [@(CGRectGetMidY(a.box)) compare:@(CGRectGetMidY(b.box))];
    }];
    NSMutableString *result=[NSMutableString string];
    CGRect previous=CGRectZero;
    for (NSUInteger i=0;i<items.count;) {
        RCodeLine *first=items[i++];
        NSMutableArray<RCodeLine *> *row=[NSMutableArray arrayWithObject:first];
        while (i<items.count && CGRectGetMidY(items[i].box)-CGRectGetMidY(first.box)<.48*MIN(first.box.size.height,items[i].box.size.height))
            [row addObject:items[i++]];
        [row sortUsingComparator:^NSComparisonResult(RCodeLine *a,RCodeLine *b) {
            return [@(a.box.origin.x) compare:@(b.box.origin.x)];
        }];
        if (result.length) {
            [result appendString:@"\n"];
            if (preserve && first.box.origin.y-CGRectGetMaxY(previous)>first.box.size.height) [result appendString:@"\n"];
        }
        for (RCodeLine *line in row) {
            if (line!=row.firstObject) {
                BOOL columns=line.box.origin.x-CGRectGetMaxX(previous)>2*line.box.size.height;
                [result appendString:preserve && columns ? @"\t" : @" "];
            }
            [result appendString:line.text];
            previous=line.box;
        }
    }
    return result.length && [result lengthOfBytesUsingEncoding:NSUTF8StringEncoding]<=128u*1024 ? result : nil;
}
char *yc_tools_ocr(const char *path,const char *language,bool preserve) {
    @autoreleasepool {
        NSURL *url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        CGImageSourceRef source=CGImageSourceCreateWithURL((__bridge CFURLRef)url,NULL);
        if (!source) return NULL;
        CGImageRef full=CGImageSourceCreateImageAtIndex(source,0,NULL);
        CFRelease(source);
        if (!full) return NULL;
        size_t w=CGImageGetWidth(full),h=CGImageGetHeight(full);
        NSString *lang=language ? [NSString stringWithUTF8String:language] : @"auto";
        BOOL ok=w && h && w<=16384 && h<=65536 && w<=64000000/h;
        NSMutableArray *lines=[NSMutableArray array];
        const size_t step=2304,margin=160;
        for (size_t y=0;ok && y<h;y+=step) @autoreleasepool {
            size_t top=y>margin ? y-margin : 0,bottom=MIN(h,y+step+margin);
            CGImageRef image=CGImageCreateWithImageInRect(full,CGRectMake(0,top,w,bottom-top));
            if (!image) { ok=NO; break; }
            VNRecognizeTextRequest *request=[VNRecognizeTextRequest new];
            request.recognitionLevel=VNRequestTextRecognitionLevelAccurate;
            request.usesLanguageCorrection=YES;
            if ([lang isEqual:@"auto"] || !lang.length) request.automaticallyDetectsLanguage=YES;
            else {
                NSArray *supported=[request supportedRecognitionLanguagesAndReturnError:NULL];
                if (![supported containsObject:lang]) { CGImageRelease(image); ok=NO; break; }
                request.recognitionLanguages=[lang isEqual:@"en-US"] ? @[lang] : @[lang,@"en-US"];
            }
            VNImageRequestHandler *handler=[[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
            ok=[handler performRequests:@[request] error:NULL];
            CGImageRelease(image);
            for (VNRecognizedTextObservation *result in request.results) {
                CGRect b=result.boundingBox;
                CGRect box=CGRectMake(b.origin.x*w,top+(1-CGRectGetMaxY(b))*(bottom-top),b.size.width*w,b.size.height*(bottom-top));
                if (CGRectGetMidY(box)<y || CGRectGetMidY(box)>=y+step) continue;
                NSString *s=[result topCandidates:1].firstObject.string;
                if (s.length) {
                    RCodeLine *line=[RCodeLine new];
                    line.box=box; line.text=s;
                    [lines addObject:line];
                }
            }
            if (lines.count>8192) ok=NO;
        }
        CGImageRelease(full);
        NSString *result=ok ? layout(lines,preserve) : nil;
        return result ? strdup(result.UTF8String) : NULL;
    }
}
