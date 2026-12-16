/* 和预览共用同一套像素坐标。原件只读，复制、保存、贴图和识别只使用合成结果。 */
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#import <Vision/Vision.h>
#import <CoreImage/CoreImage.h>
#import <ImageIO/ImageIO.h>
#include "os/tool_markup.h"

static void mosaic(uint8_t *px,int w,int h,CGRect rect,int step) {
    int x0=MAX(0,(int)floor(CGRectGetMinX(rect))),y0=MAX(0,(int)floor(CGRectGetMinY(rect)));
    int x1=MIN(w,(int)ceil(CGRectGetMaxX(rect))),y1=MIN(h,(int)ceil(CGRectGetMaxY(rect)));
    for (int y=y0;y<y1;y+=step) for (int x=x0;x<x1;x+=step) {
        int right=MIN(x+step,x1),bottom=MIN(y+step,y1),n=(right-x)*(bottom-y);
        int sum[3]={0};
        for (int j=y;j<bottom;j++) for (int i=x;i<right;i++) {
            uint8_t *a=px+((size_t)j*w+i)*4;
            for (int k=0;k<3;k++) sum[k]+=a[k];
        }
        for (int j=y;j<bottom;j++) for (int i=x;i<right;i++) {
            uint8_t *a=px+((size_t)j*w+i)*4;
            for (int k=0;k<3;k++) a[k]=(uint8_t)(sum[k]/n);
            a[3]=255;
        }
    }
}

static CGContextRef bitmap(uint8_t *data,int width,int height) {
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx=CGBitmapContextCreate(data,width,height,8,width*4,space,kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    return ctx;
}
static void draw(CGContextRef ctx,CGImageRef image,CGRect frame) {
    CGContextSaveGState(ctx);
    CGContextTranslateCTM(ctx,frame.origin.x,CGRectGetMaxY(frame));
    CGContextScaleCTM(ctx,1,-1);
    CGContextDrawImage(ctx,CGRectMake(0,0,frame.size.width,frame.size.height),image);
    CGContextRestoreGState(ctx);
}
bool yc_mark_text_boxes(uint8_t *data,int w,int h,yc_mark *v) {
    @autoreleasepool {
        if (!data || w<1 || h<1 || v->shape==2) return false;
        CGContextRef ctx=bitmap(data,w,h);
        if (!ctx) return false;
        CGImageRef full=CGBitmapContextCreateImage(ctx);
        CGContextRelease(ctx);
        if (!full) return false;
        CGRect area=CGRectIntegral(CGRectMake(v->x*w/10000.,v->y*h/10000.,(v->x2-v->x)*w/10000.,(v->y2-v->y)*h/10000.));
        CGImageRef crop=CGImageCreateWithImageInRect(full,area);
        CGImageRelease(full);
        if (!crop) return false;
        VNImageRequestHandler *handler=[[VNImageRequestHandler alloc] initWithCGImage:crop options:@{}];
        CGImageRelease(crop);
        VNDetectTextRectanglesRequest *request=[VNDetectTextRectanglesRequest new];
        if (![handler performRequests:@[request] error:NULL] || !request.results.count || request.results.count>YC_POINTS/2) return false;
        v->count=0;
        for (VNTextObservation *item in request.results) {
            CGRect box=item.boundingBox;
            CGRect text=CGRectMake(area.origin.x+area.size.width*box.origin.x,area.origin.y+area.size.height*(1-CGRectGetMaxY(box)),
                                   area.size.width*box.size.width,area.size.height*box.size.height);
            text=CGRectIntersection(area,CGRectInset(text,-2,-2));
            if (CGRectIsEmpty(text)) continue;
            v->points[v->count][0]=MAX(0,(int)floor(CGRectGetMinX(text)*10000/w));
            v->points[v->count++][1]=MAX(0,(int)floor(CGRectGetMinY(text)*10000/h));
            v->points[v->count][0]=MIN(10000,(int)ceil(CGRectGetMaxX(text)*10000/w));
            v->points[v->count++][1]=MIN(10000,(int)ceil(CGRectGetMaxY(text)*10000/h));
        }
        return v->count>0;
    }
}
static bool mask(CGContextRef ctx,uint8_t *pixels,int w,int h,const yc_mark *v,CGPoint a,CGPoint z,CGRect rect,double width) {
    CGContextSaveGState(ctx);
    if (v->shape==2) {
        CGContextSetLineWidth(ctx,MAX(10,width*8));
        CGContextMoveToPoint(ctx,a.x,a.y);
        for (int i=0;i<v->count;i++) CGContextAddLineToPoint(ctx,v->points[i][0]*w/10000.,v->points[i][1]*h/10000.);
        CGContextAddLineToPoint(ctx,z.x,z.y);
        CGContextReplacePathWithStrokedPath(ctx);
    } else if (v->shape==1) CGContextAddEllipseInRect(ctx,rect);
    else CGContextAddRect(ctx,CGRectIntegral(rect));
    CGContextClip(ctx);
    double tallest=0;
    if (v->shape!=2 && v->count) {
        for (int i=0;i+1<v->count;i+=2) {
            CGRect box=CGRectMake(v->points[i][0]*w/10000.,v->points[i][1]*h/10000.,
                (v->points[i+1][0]-v->points[i][0])*w/10000.,(v->points[i+1][1]-v->points[i][1])*h/10000.);
            tallest=MAX(tallest,box.size.height);
            CGContextAddRect(ctx,CGRectIntegral(box));
        }
        CGContextClip(ctx);
    }
    CGRect bounds=CGRectIntersection(CGRectIntegral(CGContextGetClipBoundingBox(ctx)),CGRectMake(0,0,w,h));
    if (CGRectIsEmpty(bounds)) { CGContextRestoreGState(ctx); return true; }
    if (v->effect==2) {
        CGContextFillRect(ctx,bounds);
        CGContextRestoreGState(ctx);
        return true;
    }
    CGContextFlush(ctx);
    int bw=(int)bounds.size.width,bh=(int)bounds.size.height;
    size_t stride=bw*4;
    uint8_t *region=malloc(stride*bh);
    if (!region) { CGContextRestoreGState(ctx); return false; }
    for (int i=0;i<bh;i++) memcpy(region+i*stride,pixels+((size_t)((int)bounds.origin.y+i)*w+(int)bounds.origin.x)*4,stride);
    int strength=width<=2 ? 0 : width<5 ? 1 : 2;
    int radius=strength==0 ? 3 : (int)MAX(12,tallest*(strength==1 ? .4 : .7));
    int step=strength==0 ? 5 : (int)MAX(strength==1 ? 12 : 14,tallest*(strength==1 ? .5 : .8));
    if (!v->effect) mosaic(region,bw,bh,CGRectMake(0,0,bw,bh),MIN(step,180));
    CGContextRef part=bitmap(region,bw,bh);
    CGImageRef image=part ? CGBitmapContextCreateImage(part) : NULL;
    if (image && v->effect==1) {
        static CIContext *renderer;
        static dispatch_once_t once;
        dispatch_once(&once,^{ renderer=[CIContext contextWithOptions:@{kCIContextCacheIntermediates:@NO}]; });
        CIImage *original=[CIImage imageWithCGImage:image];
        CIImage *blur=[[original imageByClampingToExtent] imageByApplyingGaussianBlurWithSigma:MIN(radius,80)];
        CGImageRelease(image);
        image=[renderer createCGImage:blur fromRect:original.extent];
    }
    bool ok=image!=NULL;
    if (image) { draw(ctx,image,bounds); CGImageRelease(image); }
    if (part) CGContextRelease(part);
    free(region);
    CGContextRestoreGState(ctx);
    return ok;
}

/* 排版和鼠标命中共用相同的行宽、字高和边距。 */
static CGSize mark_text(CGContextRef ctx,const yc_mark *v,CGPoint p,CGFloat scale) {
    const CFStringRef fonts[]={CFSTR("Helvetica-Bold"),CFSTR("Helvetica"),CFSTR("Menlo-Bold"),CFSTR("TimesNewRomanPS-BoldMT")};
    bool number=v->type==YC_NUMBER,bubble=v->type==YC_CALLOUT;
    bool filled=bubble || v->effect==1;
    CGFloat size=number || v->stroke<8 ? MAX(11,6*v->stroke)*scale : v->stroke*scale;
    CTFontRef font=CTFontCreateWithName(fonts[v->shape>=0 && v->shape<4 ? v->shape : 0],size,NULL);
    NSDictionary *attributes=@{(id)kCTFontAttributeName:(__bridge id)font,(id)kCTForegroundColorFromContextAttributeName:@YES};
    NSString *s=[NSString stringWithUTF8String:v->text] ?: @"";
    NSArray *rows=[s componentsSeparatedByString:@"\n"];
    NSMutableArray *lines=[NSMutableArray array];
    CGFloat lineHeight=ceil(size*1.22),pad=filled ? ceil(4*scale) : 0;
    CGFloat width=0;
    for (NSString *str in rows) {
        NSAttributedString *a=[[NSAttributedString alloc] initWithString:str attributes:attributes];
        CTLineRef line=CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)a);
        width=MAX(width,ceil(CTLineGetTypographicBounds(line,NULL,NULL,NULL)));
        [lines addObject:CFBridgingRelease(line)];
    }
    CFRelease(font);
    CGFloat r=MAX(size*.91,width*.5+size*.3);
    CGSize box=number ? CGSizeMake(2*r,2*r) : CGSizeMake(width+2*pad,rows.count*lineHeight+pad);
    if (!ctx) return box;
    CGContextSaveGState(ctx);
    CGContextSetTextMatrix(ctx,CGAffineTransformMakeScale(1,-1));
    if (number) {
        CGContextFillEllipseInRect(ctx,CGRectMake(p.x-r,p.y-r,2*r,2*r));
        p.x-=width/2; p.y-=lineHeight*.5;
    } else if (filled) {
        CGPathRef path=CGPathCreateWithRoundedRect((CGRect){p,box},pad,pad,NULL);
        CGContextAddPath(ctx,path);
        CGPathRelease(path);
        if (bubble) {
            CGFloat d=MIN(box.width*.3,12*scale);
            CGContextMoveToPoint(ctx,p.x+d,p.y+box.height-1);
            CGContextAddLineToPoint(ctx,p.x+d*.6,p.y+box.height+d*.82);
            CGContextAddLineToPoint(ctx,p.x+d*2,p.y+box.height-1);
            CGContextClosePath(ctx);
        }
        CGContextFillPath(ctx);
        p.x+=pad; p.y+=pad*.5;
    }
    if (number || filled) {
        CGFloat ink=v->color==4 || v->color==1 ? 0 : 1;
        CGContextSetRGBFillColor(ctx,ink,ink,ink,1);
    } else if (v->effect==2) {
        CGFloat edge=v->color==4 ? 0 : 1;
        CGContextSetRGBStrokeColor(ctx,edge,edge,edge,1);
        CGContextSetLineWidth(ctx,scale*1.2);
        CGContextSetTextDrawingMode(ctx,kCGTextFillStroke);
    }
    for (id entry in lines) {
        CTLineRef line=(__bridge CTLineRef)entry;
        CGFloat asc=0,desc=0;
        CTLineGetTypographicBounds(line,&asc,&desc,NULL);
        CGContextSetTextPosition(ctx,p.x,p.y+(lineHeight+asc-desc)/2);
        CTLineDraw(line,ctx);
        p.y+=lineHeight;
    }
    CGContextRestoreGState(ctx);
    return box;
}
void yc_caption_size(const yc_mark *v,double *w,double *h) {
    @autoreleasepool {
        CGSize size=mark_text(NULL,v,CGPointZero,1);
        *w=size.width; *h=size.height;
    }
}

bool yc_tools_paint(uint8_t *pixels,int w,int h,const yc_mark *marks,int count,double scale) {
    if (!count) return true;
    if (!pixels || !marks || count<0 || count>YC_MARKS || w<=0 || h<=0) return false;
    @autoreleasepool {
        const int colors[]={0xef3636,0xffb300,0x36bf66,0x297aff,0xfafafa,0x151515};
        CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx=CGBitmapContextCreate(pixels,w,h,8,w*4,space,kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(space);
        if (!ctx) return false;
        CGContextTranslateCTM(ctx,0,h);
        CGContextScaleCTM(ctx,1,-1);
        CGContextSetLineJoin(ctx,kCGLineJoinRound);
        CGContextSetLineCap(ctx,kCGLineCapRound);
        for (int i=0;i<count;i++) {
            const yc_mark *v=&marks[i];
            if (v->color<0 || v->color>=YC_INKS || v->type<0 || v->type>=YC_MARK_TYPES || v->count>YC_POINTS) { CGContextRelease(ctx); return false; }
            int color=colors[v->color];
            double r=((color>>16)&255)/255.,g=((color>>8)&255)/255.,b=(color&255)/255.;
            double width=MAX(1,v->stroke*scale);
            CGPoint a=CGPointMake(v->x*w/10000.,v->y*h/10000.),z=CGPointMake(v->x2*w/10000.,v->y2*h/10000.);
            CGRect rect=CGRectMake(MIN(a.x,z.x),MIN(a.y,z.y),fabs(z.x-a.x),fabs(z.y-a.y));
            CGContextSetRGBStrokeColor(ctx,r,g,b,v->type==YC_HIGHLIGHT ? .4 : 1);
            CGContextSetRGBFillColor(ctx,r,g,b,1);
            CGContextSetLineWidth(ctx,width);
            switch (v->type) {
                case YC_BOX: CGContextStrokeRect(ctx,rect); break;
                case YC_BLOCK:
                    CGContextSetRGBFillColor(ctx,0,0,0,1);
                    CGContextFillRect(ctx,CGRectIntegral(rect));
                    break;
                case YC_MOSAIC:
                    if (!mask(ctx,pixels,w,h,v,a,z,rect,width)) { CGContextRelease(ctx); return false; }
                    break;
                case YC_OVAL: CGContextStrokeEllipseInRect(ctx,rect); break;
                case YC_LINE:
                    CGContextMoveToPoint(ctx,a.x,a.y);
                    CGContextAddLineToPoint(ctx,z.x,z.y);
                    CGContextStrokePath(ctx);
                    break;
                case YC_ARROW: {
                    double length=hypot(z.x-a.x,z.y-a.y);
                    if (!length) break;
                    CGFloat tip=MIN(width*5,length*.58),wing=tip*.46;
                    CGContextSaveGState(ctx);
                    CGContextTranslateCTM(ctx,a.x,a.y);
                    CGContextRotateCTM(ctx,atan2(z.y-a.y,z.x-a.x));
                    CGPoint polygon[]={{0,-width*.5},{length-tip,-width*.5},{length-tip,-wing},
                        {length,0},{length-tip,wing},{length-tip,width*.5},{0,width*.5}};
                    CGContextAddLines(ctx,polygon,7);
                    CGContextClosePath(ctx);
                    CGContextSetRGBStrokeColor(ctx,1,1,1,1);
                    CGContextSetLineWidth(ctx,1.5*scale);
                    CGContextDrawPath(ctx,kCGPathFillStroke);
                    CGContextRestoreGState(ctx);
                    break;
                }
                case YC_PEN:
                case YC_HIGHLIGHT:
                    if (v->type==YC_HIGHLIGHT) CGContextSetLineWidth(ctx,width*5);
                    CGContextMoveToPoint(ctx,a.x,a.y);
                    for (int p=0;p<v->count;p++) CGContextAddLineToPoint(ctx,v->points[p][0]*w/10000.,v->points[p][1]*h/10000.);
                    CGContextAddLineToPoint(ctx,z.x,z.y);
                    CGContextStrokePath(ctx);
                    break;
                case YC_NUMBER: case YC_LABEL: case YC_CALLOUT:
                    mark_text(ctx,v,a,scale);
                    break;
            }
        }
        CGContextRelease(ctx);
        return true;
    }
}
int yc_tools_save_image(void *window,const char *file) {
    NSWindow *w=(__bridge NSWindow *)window;
    NSSavePanel *panel=NSSavePanel.savePanel;
    panel.level=w.level+1;
    panel.nameFieldStringValue=@"RCode.png";
    if ([panel runModal]!=NSModalResponseOK) return 0;
    NSData *data=[NSData dataWithContentsOfFile:[NSString stringWithUTF8String:file]];
    return [data writeToURL:panel.URL options:NSDataWritingAtomic error:NULL] ? 1 : -1;
}

/* 贴图由菜单栏常驻进程持有，关闭编辑器后仍可移动或缩放。 */
@interface RCodePin : NSPanel
@end
static NSMutableSet *pins;
@implementation RCodePin
- (void)close {
    [super close];
    [pins removeObject:self];
}
- (void)scrollWheel:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagOption) {
        self.alphaValue=MAX(.15,MIN(1,self.alphaValue+event.scrollingDeltaY/200));
        return;
    }
    NSRect f=self.frame;
    CGFloat zoom=MAX(.7,MIN(1.4,1+event.scrollingDeltaY/150));
    if (f.size.width*zoom>32 && f.size.width*zoom<self.screen.frame.size.width*2)
        [self setFrame:NSInsetRect(f,(1-zoom)*f.size.width/2,(1-zoom)*f.size.height/2) display:YES];
}
- (void)rightMouseDown:(NSEvent *)event { [self close]; }
@end
void yc_tools_pin(const char *file) {
    if (!file) return;
    NSImage *image=[[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:file]];
    if (!image.isValid || image.size.width<=0 || image.size.height<=0) return;
    NSRect screen=NSScreen.mainScreen.visibleFrame;
    CGFloat scale=MIN(1,MIN(screen.size.width*.7/image.size.width,screen.size.height*.7/image.size.height));
    NSRect frame=NSMakeRect(0,0,image.size.width*scale,image.size.height*scale);
    RCodePin *panel=[[RCodePin alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    panel.releasedWhenClosed=NO;
    panel.hidesOnDeactivate=NO;
    panel.level=NSFloatingWindowLevel;
    panel.movableByWindowBackground=YES;
    panel.hasShadow=YES;
    panel.collectionBehavior=NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    NSImageView *view=[NSImageView imageViewWithImage:image];
    view.imageScaling=NSImageScaleProportionallyUpOrDown;
    panel.contentView=view;
    [panel center];
    if (!pins) pins=[NSMutableSet set];
    [pins addObject:panel];
    [panel orderFrontRegardless];
}

static NSString *wallpaper(int index) {
    if (index<10 || index>12) return nil;
    NSString *name=@[@"Sonoma.heic",@"Mac Blue.heic",@"Radial Sky Blue.heic"][index-10];
    return [@"/System/Library/Desktop Pictures" stringByAppendingPathComponent:name];
}
bool yc_shot_wallpaper(int index) {
    return index<10 || [NSFileManager.defaultManager isReadableFileAtPath:wallpaper(index)];
}
uint8_t *yc_shot_frame(uint8_t *data,uint32_t *width,uint32_t *height,yc_frame_style style,double scale) {
    if (!data || style.background<0 || style.background>12 || scale<=0 || scale>4 ||
        style.padding<0 || style.padding>160 || style.radius<0 || style.radius>80 || style.shadow<0 || style.shadow>100) return NULL;
    @autoreleasepool {
        int w=(int)*width,h=(int)*height,pad=(int)round(style.padding*scale);
        int x=w+pad*2,y=h+pad*2;
        if (x<1 || y<1 || (size_t)x*y>40000000) return NULL;
        uint8_t *bytes=calloc((size_t)x*y,4);
        if (!bytes) return NULL;
        CGContextRef ctx=bitmap(bytes,x,y),source=bitmap(data,w,h);
        CGImageRef image=source ? CGBitmapContextCreateImage(source) : NULL;
        if (source) CGContextRelease(source);
        if (!image || !ctx) {
            if (image) CGImageRelease(image);
            if (ctx) CGContextRelease(ctx);
            free(bytes); return NULL;
        }
        CGContextTranslateCTM(ctx,0,y); CGContextScaleCTM(ctx,1,-1);
        CGRect area=CGRectMake(0,0,x,y),rect=CGRectMake(pad,pad,w,h);
        const int colors[][2]={{0,0},{0xffffff,0xffffff},{0x1f1f1f,0x1f1f1f},{0x5368ed,0x74ddf0},{0xc3ef96,0x66d3f6},
            {0xff737d,0xffd18b},{0x9267d9,0xeabdeb},{0x0a284f,0x2596a6},{0xf7b99a,0xf4dbb8},{0x202633,0x677383},
            {0x5a7891,0xc59c76},{0x112b70,0x69a8e5},{0x183b78,0x78c8f0}};
        CGImageRef wall=NULL;
        if (style.background>=10) {
            NSURL *file=[NSURL fileURLWithPath:wallpaper(style.background)];
            CGImageSourceRef src=CGImageSourceCreateWithURL((__bridge CFURLRef)file,NULL);
            if (src) {
                NSDictionary *opts=@{(id)kCGImageSourceCreateThumbnailFromImageAlways:@YES,(id)kCGImageSourceThumbnailMaxPixelSize:@(MAX(x,y))};
                wall=CGImageSourceCreateThumbnailAtIndex(src,0,(__bridge CFDictionaryRef)opts);
                CFRelease(src);
            }
        }
        if (wall) {
            double ratio=MAX((double)x/CGImageGetWidth(wall),(double)y/CGImageGetHeight(wall));
            double sw=CGImageGetWidth(wall)*ratio,sh=CGImageGetHeight(wall)*ratio;
            draw(ctx,wall,CGRectMake((x-sw)/2,(y-sh)/2,sw,sh));
            CGImageRelease(wall);
        } else if (style.background) {
            CGFloat rgba[8];
            for (int i=0;i<2;i++) {
                int rgb=colors[style.background][i];
                rgba[i*4]=(rgb>>16)/255.; rgba[i*4+1]=((rgb>>8)&255)/255.; rgba[i*4+2]=(rgb&255)/255.; rgba[i*4+3]=1;
            }
            CGGradientRef gradient=CGGradientCreateWithColorComponents(CGBitmapContextGetColorSpace(ctx),rgba,NULL,2);
            CGContextDrawLinearGradient(ctx,gradient,CGPointZero,CGPointMake(x,y),0);
            CGGradientRelease(gradient);
        }
        CGFloat radius=MIN(style.radius*scale,MIN(w,h)/2.);
        CGPathRef path=CGPathCreateWithRoundedRect(rect,radius,radius,NULL);
        if (pad && style.shadow) {
            CGContextSaveGState(ctx);
            CGContextAddRect(ctx,area); CGContextAddPath(ctx,path); CGContextEOClip(ctx);
            CGColorRef black=CGColorCreateGenericGray(0,style.shadow*.0065);
            CGContextSetShadowWithColor(ctx,CGSizeMake(0,-6*scale),18*scale,black);
            CGColorRelease(black);
            CGContextAddPath(ctx,path); CGContextFillPath(ctx);
            CGContextRestoreGState(ctx);
        }
        CGContextAddPath(ctx,path); CGContextClip(ctx);
        draw(ctx,image,rect);
        CGPathRelease(path); CGImageRelease(image); CGContextRelease(ctx);
        *width=x; *height=y;
        return bytes;
    }
}
