/* 只读剪贴板中选中的图片，先统一尺寸，再拼接成新图交给截图编辑器。 */
#include "core/tool_image.h"
#include "base/util.h"
#include "media/image.h"
#include "media/scroll.h"
#include <yyjson.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t w,h; uint8_t *bytes; } tile;
static uint8_t *alloc_tile(void *u,size_t size) { return malloc(size); }
static void free_tile(void *u,uint8_t *data,size_t size) { free(data); }
static uint8_t *joined(tile *images,int count,int columns,int gap,size_t *length) {
    uint32_t widths[12]={0},heights[12]={0};
    int rows=(count+columns-1)/columns;
    for (int i=0;i<count;i++) {
        if (images[i].w>widths[i%columns]) widths[i%columns]=images[i].w;
        if (images[i].h>heights[i/columns]) heights[i/columns]=images[i].h;
    }
    uint32_t w=gap,h=gap;
    for (int i=0;i<columns;i++) w+=widths[i]+gap;
    for (int i=0;i<rows;i++) h+=heights[i]+gap;
    if (w>YC_PNG_MAX_SIDE || h>YC_PNG_MAX_SIDE || (size_t)w*h*4>YC_PNG_MAX_BYTES) return NULL;
    uint8_t *result=malloc((size_t)w*h*4);
    if (!result) return NULL;
    memset(result,255,(size_t)w*h*4);
    uint32_t x=gap,y=gap;
    for (int i=0;i<count;i++) {
        tile a=images[i];
        int left=x+(widths[i%columns]-a.w)/2,top=y+(heights[i/columns]-a.h)/2;
        for (uint32_t j=0;j<a.h;j++) memcpy(result+((size_t)(top+j)*w+left)*4,a.bytes+(size_t)j*a.w*4,a.w*4);
        x+=widths[i%columns]+gap;
        if (i%columns==columns-1) { x=gap; y+=heights[i/columns]+gap; }
    }
    uint8_t *png=yc_png_encode(result,w,h,length);
    free(result);
    return png;
}
static uint8_t *seamless(tile *images,int count,size_t *length) {
    yc_scroll scroll={0};
    bool ok=true;
    for (int i=0;i<count && ok;i++) {
        tile a=images[i];
        ok=yc_scroll_append(&scroll,a.bytes,a.w,a.h,a.w*4)>0;
    }
    /* 匹配使用对称的红蓝权重，拼接后一次性恢复 RGBA 通道顺序。 */
    if (ok) for (size_t k=0;k<(size_t)scroll.width*scroll.rows*4;k+=4) {
        uint8_t c=scroll.pixels[k];
        scroll.pixels[k]=scroll.pixels[k+2]; scroll.pixels[k+2]=c;
    }
    uint8_t *png=ok ? yc_scroll_png(&scroll,length) : NULL;
    yc_scroll_end(&scroll);
    return png;
}
bool yc_tool_stitch(const char *root,const yc_msg *m,const char *output) {
    if (!m->s2 || m->i1<0 || m->i1>2 || m->i2<0 || m->i2>64 || m->i3<2 || m->i3>6) return false;
    yyjson_doc *doc=yyjson_read(m->s2,strlen(m->s2),0);
    yyjson_val *paths=yyjson_doc_get_root(doc);
    size_t count=yyjson_arr_size(paths),total=0,length=0;
    tile images[12]={0};
    const yc_png_alloc allocator={alloc_tile,free_tile,NULL};
    bool ok=count>=2 && count<=12;
    uint32_t standard=YC_PNG_MAX_SIDE;
    for (size_t i=0;i<count && ok;i++) {
        const char *path=yyjson_get_str(yyjson_arr_get(paths,i));
        if (!yc_clip_file(root,path)) { ok=false; break; }
        tile *a=&images[i];
        size_t n=0,bytes=0;
        uint8_t *src=(uint8_t *)yc_read_file(path,24u<<20,&n);
        ok=src && yc_decode_image(src,n,&allocator,&a->w,&a->h,&a->bytes,&bytes);
        free(src);
        total+=bytes;
        if (total>128u<<20) ok=false;
        uint32_t edge=m->i1==1 ? a->h : a->w;
        if (edge<standard) standard=edge;
    }
    if (ok && (!m->s3 || strcmp(m->s3,"original"))) for (int i=0;i<(int)count;i++) {
        tile *a=&images[i];
        uint32_t edge=m->i1==1 ? a->h : a->w;
        if (edge==standard) continue;
        uint32_t longest=a->w>a->h ? a->w : a->h;
        uint8_t *scaled=yc_image_shrink(a->bytes,a->w,a->h,(longest*standard+edge-1)/edge,&a->w,&a->h);
        if (scaled) { free(a->bytes); a->bytes=scaled; }
    }
    uint8_t *png=NULL;
    if (ok && !m->i1 && !m->i2 && m->s4 && !strcmp(m->s4,"overlap")) png=seamless(images,(int)count,&length);
    int cols=!m->i1 ? 1 : m->i1==1 || (int)count<m->i3 ? (int)count : m->i3;
    if (ok && !png) png=joined(images,(int)count,cols,m->i2,&length);
    ok=png && length<=32u<<20 && yc_write_atomic(output,(char *)png,length);
    for (int i=0;i<12;i++) free(images[i].bytes);
    yyjson_doc_free(doc); free(png);
    return ok;
}
