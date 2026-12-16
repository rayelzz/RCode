/* 编辑坐标与最终图片共用万分比，选中容差按屏幕像素折算。 */
#include "ui/views/tool_annotations.h"
#include <math.h>
#include "base/util.h"
#include <string.h>

static void exchange(yc_annotations *doc,yc_mark_change *change) {
    int i=change->index;
    yc_mark *v=doc->marks+i;
    if (change->op>0) {
        memmove(v+1,v,(doc->count-i)*sizeof *v);
        *v=change->previous;
        doc->count++;
    } else if (change->op<0) {
        change->previous=*v;
        doc->count--;
        memmove(v,v+1,(doc->count-i)*sizeof *v);
    } else {
        yc_mark old=*v;
        *v=change->previous;
        change->previous=old;
    }
    change->op=-change->op;
    int number=0;
    for (int k=0;k<doc->count;k++) if (doc->marks[k].type==YC_NUMBER)
        yc_snprintf(doc->marks[k].text,sizeof doc->marks[k].text,"%d",++number);
}
void yc_edit_mark(yc_annotations *doc,int i,const yc_mark *replacement) {
    if (i<0 || i>doc->count || (i==doc->count && (!replacement || i>=YC_MARKS))) return;
    if (i<doc->count && replacement && !memcmp(replacement,doc->marks+i,sizeof *replacement)) return;
    if (doc->position==(int)(sizeof doc->history/sizeof *doc->history)) {
        doc->position--;
        memmove(doc->history,doc->history+1,doc->position*sizeof *doc->history);
    }
    yc_mark_change *c=&doc->history[doc->position++];
    c->index=i;
    c->op=i==doc->count ? 1 : replacement ? 0 : -1;
    if (replacement) c->previous=*replacement;
    doc->end=doc->position;
    exchange(doc,c);
}
void yc_step_mark(yc_annotations *doc,bool redo) {
    if (redo && doc->position<doc->end) exchange(doc,&doc->history[doc->position++]);
    else if (!redo && doc->position) exchange(doc,&doc->history[--doc->position]);
}

yc_mark_box yc_mark_extent(const yc_mark *v,int w,int h) {
    yc_mark_box box={v->x,v->y,v->x,v->y};
    if (yc_caption(v->type) || v->type==YC_NUMBER) {
        double width,height;
        yc_caption_size(v,&width,&height);
        if (v->type==YC_NUMBER) {
            box.left-=(int)round(width*5000/w);
            box.top-=(int)round(height*5000/h);
        }
        box.right=box.left+(int)ceil(width*10000/w);
        box.bottom=box.top+(int)ceil(height*10000/h);
    } else for (int i=-1;i<v->count;i++) {
        int x=i<0 ? v->x2 : v->points[i][0], y=i<0 ? v->y2 : v->points[i][1];
        if (x<box.left) box.left=x;
        if (x>box.right) box.right=x;
        if (y<box.top) box.top=y;
        if (y>box.bottom) box.bottom=y;
    }
    return box;
}
void yc_shift_mark(yc_mark *v,int dx,int dy,int w,int h) {
    yc_mark_box b=yc_mark_extent(v,w,h);
    dx=(int)fmax(fmin(0,-b.left),fmin(dx,fmax(0,10000-b.right)));
    dy=(int)fmax(fmin(0,-b.top),fmin(dy,fmax(0,10000-b.bottom)));
    v->x+=dx; v->y+=dy;
    if (yc_caption(v->type) || v->type==YC_NUMBER) { v->x2=v->x; v->y2=v->y; }
    else { v->x2+=dx; v->y2+=dy; }
    for (int i=0;i<v->count;i++) { v->points[i][0]+=dx; v->points[i][1]+=dy; }
}

static int scale_value(int point,int fixed,int span,int new_span) {
    if (!span) return point;
    return (int)round(fixed+(point-fixed)*(double)new_span/span);
}
void yc_resize_mark(yc_mark *v,int corner,int dx,int dy,int w,int h) {
    yc_mark_box b=yc_mark_extent(v,w,h);
    int width=b.right-b.left,height=b.bottom-b.top;
    int x=corner&1 ? b.left : b.right,y=corner&2 ? b.top : b.bottom;
    int sw=(int)fmax(1,fmin(corner&1 ? 10000-x : x,width+(corner&1 ? dx : -dx)));
    int sh=(int)fmax(1,fmin(corner&2 ? 10000-y : y,height+(corner&2 ? dy : -dy)));
    if (yc_caption(v->type) || v->type==YC_NUMBER) {
        bool label=yc_caption(v->type);
        double ratio=hypot(sw*(double)w,sh*(double)h)/fmax(1,hypot(width*(double)w,height*(double)h));
        v->stroke=(int)fmin(label ? 96 : 16,fmax(label ? 8 : 2,round(v->stroke*ratio)));
        yc_mark_box next=yc_mark_extent(v,w,h);
        yc_shift_mark(v,corner&1 ? b.left-next.left : b.right-next.right,
                      corner&2 ? b.top-next.top : b.bottom-next.bottom,w,h);
        return;
    }
    v->x=scale_value(v->x,x,width,sw);
    v->y=scale_value(v->y,y,height,sh);
    v->x2=scale_value(v->x2,x,width,sw);
    v->y2=scale_value(v->y2,y,height,sh);
    for (int k=0;k<v->count;k++) {
        v->points[k][0]=scale_value(v->points[k][0],x,width,sw);
        v->points[k][1]=scale_value(v->points[k][1],y,height,sh);
    }
}

static double distance_to_line(double x,double y,double a,double b,double c,double d) {
    double dx=c-a,dy=d-b,len=dx*dx+dy*dy;
    double t=len>0 ? fmax(0,fmin(1,((x-a)*dx+(y-b)*dy)/len)) : 0;
    return hypot(x-a-dx*t,y-b-dy*t);
}
int yc_pick_mark(const yc_annotations *doc,int x,int y,int w,int h,double tolerance) {
    double sx=w/10000.,sy=h/10000.;
    for (int i=doc->count-1;i>=0;i--) {
        const yc_mark *v=doc->marks+i;
        yc_mark_box b=yc_mark_extent(v,w,h);
        double t=tolerance+v->stroke*(v->type==YC_HIGHLIGHT ? 2.5 : yc_caption(v->type) ? 0 : .5);
        double dx=fmin(x-b.left,b.right-x)*sx,dy=fmin(y-b.top,b.bottom-y)*sy;
        if (dx < -t || dy < -t) continue;
        if (v->type==YC_BOX) {
            if (dx<=t || dy<=t) return i;
        } else if (v->type==YC_OVAL) {
            double a=(b.right-b.left)*sx/2,bh=(b.bottom-b.top)*sy/2;
            if (a>0 && bh>0 && fabs(hypot(1-dx/a,1-dy/bh)-1)*fmin(a,bh)<=t) return i;
        } else if (v->type==YC_PEN || v->type==YC_HIGHLIGHT || v->type==YC_LINE || v->type==YC_ARROW ||
                (v->type==YC_MOSAIC && v->shape==2)) {
            int px=v->x,py=v->y;
            for (int k=0;k<=v->count;k++) {
                int a=k==v->count ? v->x2 : v->points[k][0],b2=k==v->count ? v->y2 : v->points[k][1];
                if (distance_to_line(x*sx,y*sy,px*sx,py*sy,a*sx,b2*sy)<=t) return i;
                px=a; py=b2;
            }
        } else return i;
    }
    return -1;
}
