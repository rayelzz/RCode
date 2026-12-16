#include "media/scroll.h"
#include "media/scroll/RayTypeScrollMatching.h"
#include "media/image.h"
#include <stdlib.h>
#include <string.h>

/* 每行取 32 段，避开两侧滚动条。先用原版的向量化匹配找出候选，再拒绝歧义过大的位移。 */
static uint8_t *profiles(const uint8_t *data,int w,int h,int stride) {
    uint8_t *out=malloc((size_t)h*32);
    if (!out) return NULL;
    for (int y=0;y<h;y++) for (int i=0;i<32;i++) {
        int begin=w*(i+1)/34,end=w*(i+2)/34,sum=0;
        for (int x=begin;x<end;x++) {
            const uint8_t *p=data+(size_t)y*stride+x*4;
            sum+=p[0]+p[1]*2+p[2];
        }
        out[32*y+i]=(uint8_t)(sum/((end-begin)*4));
    }
    return out;
}
static int match(const uint8_t *before,const uint8_t *after,int h) {
    int32_t rows[320];
    int n=0,limit=h*3/4;
    for (int y=h/14;y<h-h/14 && n<320;y+=h/320+1) rows[n++]=y;
    double *scores=calloc((size_t)(2*limit+1),sizeof(double));
    if (!scores) return -1;
    raytype_scroll_coarse_scores(after,before,rows,n,(RayTypeScrollSearch){32,h/14,h-h/14,limit,n/8,90},scores);
    int best=0;
    for (int i=1;i<=limit;i++) if (scores[limit+i]>=0 && scores[limit+i]<scores[limit+best]) best=i;
    double error=scores[limit+best];
    if (error>7 || (best>0 && scores[limit]<error+1)) best=-1;
    if (best>0) for (int d=1;d<=limit;d++) {
        if (abs(d-best)>2 && scores[limit+d]>=0 && scores[limit+d]<=error+.15) { best=-1; break; }
    }
    free(scores);
    return best;
}
int yc_scroll_append(void *state,const uint8_t *src,int w,int h,int stride) {
    yc_scroll *s=state;
    if (!src || w<68 || h<80 || w>8192 || h>8192 || stride<w*4 || (s->rows && (w!=s->width || h!=s->height))) return -2;
    uint8_t *next=profiles(src,w,h,stride);
    if (!next) return -2;
    int add=s->previous ? match(s->previous,next,h) : h;
    if (add<=0) { free(next); return add; }
    size_t bytes=(size_t)w*(s->rows+add)*4;
    if (s->rows+add>YC_PNG_MAX_SIDE || bytes>YC_PNG_MAX_BYTES) { free(next); return -2; }
    uint8_t *pixels=realloc(s->pixels,bytes);
    if (!pixels) { free(next); return -2; }
    s->pixels=pixels;
    /* 在重叠区中部接缝，滚动前底部固定的按钮不会重复。 */
    int overlap=h-add,first=overlap/2;
    for (int y=first;y<h;y++) {
        const uint8_t *a=src+(size_t)y*stride;
        uint8_t *b=pixels+((size_t)s->rows-overlap+y)*w*4;
        for (int x=0;x<w*4;x+=4) { b[x]=a[x+2]; b[x+1]=a[x+1]; b[x+2]=a[x]; b[x+3]=255; }
    }
    free(s->previous); s->previous=next;
    s->width=w; s->height=h; s->rows+=add; s->frames++;
    return s->rows;
}
uint8_t *yc_scroll_png(void *state,size_t *size) {
    yc_scroll *s=state;
    return s->rows ? yc_png_encode(s->pixels,s->width,s->rows,size) : NULL;
}
void yc_scroll_end(yc_scroll *s) { free(s->pixels); free(s->previous); *s=(yc_scroll){0}; }
