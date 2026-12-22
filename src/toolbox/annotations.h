#ifndef RCODE_TOOL_ANNOTATIONS_H
#define RCODE_TOOL_ANNOTATIONS_H
#include "os/tool_markup.h"

/* 每条记录只交换一个标注，不为撤销复制整张图片。 */
typedef struct { int index,op; yc_mark previous; } yc_mark_change;
typedef struct {
    yc_mark marks[YC_MARKS];
    yc_mark_change history[200];
    int count,position,end;
} yc_annotations;
typedef struct { int left,top,right,bottom; } yc_mark_box;
void yc_edit_mark(yc_annotations *doc,int index,const yc_mark *replacement);
void yc_step_mark(yc_annotations *doc,bool redo);
yc_mark_box yc_mark_extent(const yc_mark *v,int width,int height);
void yc_resize_mark(yc_mark *v,int corner,int dx,int dy,int width,int height);
void yc_shift_mark(yc_mark *v,int dx,int dy,int width,int height);
int yc_pick_mark(const yc_annotations *doc,int x,int y,int width,int height,double tolerance);
#endif
