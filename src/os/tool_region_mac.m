/* 返回所选屏幕内的点坐标。录屏和长截图分别换算成自己的像素尺寸。 */
#include "os/tool_region.h"
@interface RCodeScreenPanel : NSPanel
@end
@implementation RCodeScreenPanel
- (BOOL)canBecomeKeyWindow { return YES; }
@end

@interface RCodeRegion : NSView
@property(nonatomic) NSPoint origin;
@property(nonatomic,copy) NSString *hint;
@property(nonatomic) NSRect area;
@end
@implementation RCodeRegion
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (void)mouseDown:(NSEvent *)event {
    self.origin=event.locationInWindow;
    self.area=NSZeroRect; self.needsDisplay=YES;
}
- (void)mouseDragged:(NSEvent *)event {
    NSPoint a=self.origin,b=event.locationInWindow;
    self.area=NSIntersectionRect(self.bounds,NSMakeRect(MIN(a.x,b.x),MIN(a.y,b.y),fabs(a.x-b.x),fabs(a.y-b.y)));
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)event {
    [self mouseDragged:event];
    if (NSWidth(self.area)>=70 && NSHeight(self.area)>=82) [NSApp stopModalWithCode:NSModalResponseOK];
}
- (void)cancelOperation:(id)sender { [NSApp stopModalWithCode:NSModalResponseCancel]; }
- (void)rightMouseDown:(NSEvent *)event { [self cancelOperation:nil]; }
- (void)drawRect:(NSRect)dirty {
    [[NSColor.blackColor colorWithAlphaComponent:.36] setFill];
    NSRectFillUsingOperation(self.bounds,NSCompositingOperationCopy);
    [NSColor.clearColor setFill];
    NSRectFillUsingOperation(self.area,NSCompositingOperationCopy);
    [NSColor.systemBlueColor setStroke];
    [NSBezierPath strokeRect:self.area];
    if (!NSIsEmptyRect(self.area)) {
        [NSColor.systemBlueColor setFill];
        for (int x=0;x<3;x++) for (int y=0;y<3;y++) if (x!=1 || y!=1) {
            NSPoint pos=NSMakePoint(NSMinX(self.area)+x*NSWidth(self.area)/2,NSMinY(self.area)+y*NSHeight(self.area)/2);
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(pos.x-3,pos.y-3,6,6)] fill];
        }
    }
    NSString *text=NSIsEmptyRect(self.area) ? self.hint :
        [NSString stringWithFormat:@"%.0f × %.0f",NSWidth(self.area),NSHeight(self.area)];
    [text drawAtPoint:NSMakePoint(24,NSHeight(self.bounds)-56) withAttributes:@{NSFontAttributeName:[NSFont boldSystemFontOfSize:18],NSForegroundColorAttributeName:NSColor.whiteColor}];
}
@end

bool yc_pick_region(NSScreen *screen,NSRect *area,NSString *hint) {
    if (!screen || !area) return false;
    RCodeScreenPanel *picker=[[RCodeScreenPanel alloc] initWithContentRect:screen.frame styleMask:NSWindowStyleMaskBorderless|NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    picker.releasedWhenClosed=NO;
    picker.opaque=NO;
    picker.backgroundColor=NSColor.clearColor;
    picker.level=NSStatusWindowLevel;
    picker.hidesOnDeactivate=NO;
    RCodeRegion *region=[[RCodeRegion alloc] initWithFrame:NSMakeRect(0,0,screen.frame.size.width,screen.frame.size.height)];
    region.hint=hint;
    picker.contentView=region;
    [picker makeFirstResponder:region];
    [picker makeKeyAndOrderFront:nil];
    NSInteger code=[NSApp runModalForWindow:picker];
    [picker orderOut:nil];
    if (code!=NSModalResponseOK) return false;
    *area=region.area;
    return true;
}
