/* 正好压在两处分块边界上的文字都只能出现一次，同一行从左到右。 */
#import <Cocoa/Cocoa.h>
#include "os/tools.h"
#include "ui/views/tool_annotations.h"
#include <assert.h>
int main(int argc,char **argv) {
    @autoreleasepool {
        assert(argc==2);
        NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:1000 pixelsHigh:5120
            bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
        [NSColor.whiteColor setFill];
        NSRectFill(NSMakeRect(0,0,1000,5120));
        NSDictionary *style=@{NSFontAttributeName:[NSFont systemFontOfSize:40],NSForegroundColorAttributeName:NSColor.blackColor};
        NSArray *lines=@[@"Morning coffee",@"Blue notebook",@"Evening sunlight",@"Winter garden",@"Summer holiday"];
        int top[]={80,2304,2304,4608,5020};
        for (int i=0;i<5;i++) [lines[i] drawAtPoint:NSMakePoint(i==2 ? 550 : 50,5120-top[i]-24) withAttributes:style];
        [NSGraphicsContext restoreGraphicsState];
        NSData *png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        assert([png writeToFile:[NSString stringWithUTF8String:argv[1]] atomically:YES]);
        char *value=yc_tools_ocr(argv[1],"en-US",true);
        assert(value);
        NSString *text=[NSString stringWithUTF8String:value];
        NSLog(@"长图识别结果 %@",text);
        NSUInteger start=0;
        for (NSString *line in lines) {
            NSRange found=[text rangeOfString:line options:NSCaseInsensitiveSearch];
            assert(found.location!=NSNotFound && found.location>=start);
            assert([text.lowercaseString componentsSeparatedByString:line.lowercaseString].count==2);
            start=NSMaxRange(found);
        }
        assert([text containsString:@"\t"]);
        assert(!yc_tools_ocr(argv[1],"unknown",true));
        free(value);
        uint32_t w=1000,h=160;
        unsigned char *px=malloc(w*h*4);
        for (int i=0;i<h;i++) memcpy(px+i*w*4,rep.bitmapData+i*rep.bytesPerRow,w*4);
        yc_mark cover={.type=YC_MOSAIC,.effect=2,.stroke=3,.x2=10000,.y2=10000};
        assert(yc_mark_text_boxes(px,w,h,&cover));
        assert(yc_tools_paint(px,w,h,&cover,1,1));
        assert(px[(w*80+110)*4+1]<128 && px[(w*80+800)*4+1]>248);
        unsigned char *framed=yc_shot_frame(px,&w,&h,(yc_frame_style){4,48,12,30},1);
        assert(framed && w==1096 && h==256 && framed[1]>210 && framed[2]<170);
        assert(framed[((48+80)*w+48+110)*4+1]<128);
        free(framed); free(px);
        unsigned char grid[96*96*4];
        memset(grid,255,sizeof grid);
        yc_mark oval={.type=YC_MOSAIC,.shape=1,.effect=2,.stroke=3,.color=5,.x2=10000,.y2=10000};
        assert(yc_tools_paint(grid,96,96,&oval,1,1));
        assert(grid[0]==255 && grid[(48*96+48)*4]<40);
        yc_mark brush={.type=YC_MOSAIC,.shape=2,.effect=2,.stroke=3,.color=2,.x=9000,.x2=700,.y=5000,.y2=5000};
        assert(yc_tools_paint(grid,96,96,&brush,1,1));
        assert(grid[(48*96+48)*4+1]>150 && grid[(20*96+48)*4+1]<50);
        yc_mark blur={.type=YC_MOSAIC,.effect=1,.stroke=3,.x2=10000,.y2=10000};
        assert(yc_tools_paint(grid,96,96,&blur,1,1));
        int edge=grid[(36*96+48)*4+1];
        assert(edge>40 && edge<180);
        puts("文字区域、椭圆、画笔、模糊、渐变背景和成品位置通过");
        yc_annotations *doc=calloc(1,sizeof *doc);
        yc_mark caption={.type=YC_CALLOUT,.x=500,.y=500,.shape=2,.stroke=14,.text="甲\n乙"};
        yc_edit_mark(doc,0,&caption);
        memset(grid,255,sizeof grid);
        assert(yc_tools_paint(grid,96,96,doc->marks,doc->count,1));
        assert(grid[4*(28*96+6)+1]<100 && grid[4*(6*96+80)+1]==255);
        assert(yc_pick_mark(doc,1000,3200,96,96,2)==0);
        yc_mark line={.type=YC_PEN,.x=1000,.y=2000,.x2=4000,.y2=3000,.count=1,.points={{7000,7500}},.stroke=2};
        yc_edit_mark(doc,1,&line);
        yc_shift_mark(&line,9000,-6000,96,96);
        assert(line.x==4000 && !line.y && line.points[0][0]==10000 && line.points[0][1]==5500);
        yc_edit_mark(doc,1,&line);
        yc_resize_mark(&line,3,-3000,-2750,96,96);
        assert(line.x==4000 && !line.y && line.points[0][0]==7000 && line.points[0][1]==2750);
        assert(yc_pick_mark(doc,10000,5500,96,96,3)==1);
        yc_edit_mark(doc,0,NULL);
        yc_step_mark(doc,false);
        assert(doc->count==2 && doc->marks[0].type==YC_CALLOUT && doc->marks[1].x==4000);
        yc_step_mark(doc,false);
        assert(doc->marks[1].x==1000);
        yc_edit_mark(doc,1,NULL);
        yc_step_mark(doc,true);
        assert(doc->count==1);
        for (int i=1;i<=205;i++) { caption.x=i; yc_edit_mark(doc,0,&caption); }
        for (int i=0;i<201;i++) yc_step_mark(doc,false);
        assert(doc->marks[0].x==5);
        for (int i=0;i<200;i++) yc_step_mark(doc,true);
        assert(doc->marks[0].x==205);
        free(doc);
        puts("多行气泡、画笔边界、删除还原、撤销后分支和 200 步重做通过");
    }
    return 0;
}
