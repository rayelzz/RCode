#ifndef RCODE_TOOL_SELECTION_H
#define RCODE_TOOL_SELECTION_H
#import <Cocoa/Cocoa.h>

/* 只在触发划选的应用和窗口内查询。坐标原点为主屏左上角。 */
NSString *yc_selection_read(pid_t pid,CGPoint point,bool atMouse,id *target);
#endif
