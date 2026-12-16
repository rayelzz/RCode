/* 导入窗口只返回路径。文件读取和解析在资料库任务中完成。 */
#import <Cocoa/Cocoa.h>
#include "os/tools.h"

static char *encoded(id obj) {
    NSData *data=[NSJSONSerialization dataWithJSONObject:obj options:0 error:NULL];
    return data ? strdup([[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String) : NULL;
}
char *yc_tools_pick_documents(void) {
    NSOpenPanel *picker=NSOpenPanel.openPanel;
    picker.allowsMultipleSelection=YES;
    if ([picker runModal]!=NSModalResponseOK) return NULL;
    return encoded([picker.URLs valueForKey:@"path"]);
}

static NSString *trim(NSString *s) {
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
static NSString *scalar(NSString *s) {
    s=trim(s);
    if ([s hasPrefix:@"\""]) {
        id value=[NSJSONSerialization JSONObjectWithData:[s dataUsingEncoding:NSUTF8StringEncoding] options:NSJSONReadingFragmentsAllowed error:NULL];
        if ([value isKindOfClass:NSString.class]) return value;
    }
    return s;
}
char *yc_tools_document(const char *path) {
    @autoreleasepool {
        NSString *file=[NSString stringWithUTF8String:path];
        if (!file.isAbsolutePath || ![@[@"md",@"markdown",@"mdown",@"txt",@"text"] containsObject:file.pathExtension.lowercaseString]) return NULL;
        NSDictionary *attrs=[NSFileManager.defaultManager attributesOfItemAtPath:file error:NULL];
        if (![attrs.fileType isEqual:NSFileTypeRegular] || attrs.fileSize>1000000) return NULL;
        NSString *body=[NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:NULL];
        if (!body.length || [body containsString:@"\0"]) return NULL;
        body=[body stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"];
        NSMutableDictionary *fields=[NSMutableDictionary dictionary];
        if ([body hasPrefix:@"---\n"]) {
            NSRange end=[body rangeOfString:@"\n---\n" options:0 range:NSMakeRange(3,body.length-3)];
            if (end.location!=NSNotFound && end.location>=4) {
                for (NSString *line in [[body substringWithRange:NSMakeRange(4,end.location-4)] componentsSeparatedByString:@"\n"]) {
                    NSRange colon=[line rangeOfString:@":"];
                    if (colon.location!=NSNotFound) fields[trim([line substringToIndex:colon.location])]=scalar([line substringFromIndex:NSMaxRange(colon)]);
                }
                body=[body substringFromIndex:NSMaxRange(end)];
                if ([body hasPrefix:@"\n"]) body=[body substringFromIndex:1];
            }
        }
        NSString *title=fields[@"title"];
        if (!title.length) {
            NSRegularExpression *heading=[NSRegularExpression regularExpressionWithPattern:@"^#{1,6}[ \\t]+(.+)$"
                options:NSRegularExpressionAnchorsMatchLines error:NULL];
            NSTextCheckingResult *match=[heading firstMatchInString:body options:0 range:NSMakeRange(0,body.length)];
            title=match ? trim([body substringWithRange:[match rangeAtIndex:1]]) : file.lastPathComponent.stringByDeletingPathExtension;
        }
        if (title.length>200) title=[title substringWithRange:[title rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,200)]];
        NSString *raw=fields[@"tags"] ?: @"[]";
        id tags=[NSJSONSerialization JSONObjectWithData:[raw dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
        if (![tags isKindOfClass:NSArray.class]) tags=[[raw stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"[]"]] componentsSeparatedByString:@","];
        NSMutableArray *values=[NSMutableArray array];
        for (id t in tags) if ([t isKindOfClass:NSString.class]) {
            NSString *tag=trim(t);
            if ([tag hasPrefix:@"#"]) tag=trim([tag substringFromIndex:1]);
            if (tag.length && ![values containsObject:tag]) [values addObject:tag];
        }
        NSISO8601DateFormatter *iso=[NSISO8601DateFormatter new];
        NSDate *created=[iso dateFromString:fields[@"created"] ?: @""] ?: NSDate.date;
        NSDate *modified=[iso dateFromString:fields[@"updated"] ?: @""] ?: created;
        return encoded(@{@"title":title,@"body":body,@"tags":values,@"command":fields[@"command"] ?: @"",
            @"model":fields[@"model"] ?: @"",@"created":@(created.timeIntervalSince1970),@"updated":@(MAX(created.timeIntervalSince1970,modified.timeIntervalSince1970))});
    }
}
