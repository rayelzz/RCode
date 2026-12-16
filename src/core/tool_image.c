/* 编辑器只接收缩略图。标注、遮挡和 OCR 一律使用原图尺寸，外部只拿到已合成的文件。 */
#ifdef __APPLE__
#include "core/tool_image.h"
#include "base/util.h"
#include "media/image.h"
#include "os/daemon.h"
#include "os/tool_markup.h"
#include "os/proc.h"
#include <yyjson.h>
#include <sys/stat.h>
#include <uuid/uuid.h>
#include <stdlib.h>
#include <string.h>

char *yc_tool_ocr(const char *path,const char *language,bool layout) {
    char *exe=yc_self_exe(),*out=NULL;
    char *argv[]={exe,"--tool-ocr",(char *)path,(char *)language,layout ? "layout" : "lines",NULL};
    if (!exe || yc_run(NULL,argv,NULL,&out,128u<<10)!=0) { free(out); out=NULL; }
    free(exe);
    return out;
}

static bool allowed_image(const char *root,const char *path,const char *location) {
    if (!path) return false;
    char *dir=yc_printf("%s/toolbox/data/%s",root,location),rel[4096];
    struct stat s;
    bool valid=yc_path_under(dir,path,rel,sizeof rel) &&
        !strchr(rel,'/') && yc_image_mime(path) &&
        !lstat(path,&s) && S_ISREG(s.st_mode);
    free(dir);
    return valid;
}

bool yc_capture_file(const char *root,const char *path) { return allowed_image(root,path,"captures"); }
bool yc_clip_file(const char *root,const char *path) { return allowed_image(root,path,"clipboard-images"); }

static uint8_t *allocate(void *u,size_t n) { return malloc(n); }
static void release(void *u,uint8_t *p,size_t n) { free(p); }
static bool number(yyjson_val *v,int max,int *out) {
    if (!yyjson_is_uint(v) || yyjson_get_uint(v)>(uint64_t)max) return false;
    *out=(int)yyjson_get_uint(v);
    return true;
}
static bool parse(yyjson_val *box,yc_mark *mark) {
    size_t size=yyjson_arr_size(box);
    if (size!=5 && size!=9 && size!=11) return false;
    int *fields[]={&mark->x,&mark->y,&mark->x2,&mark->y2,&mark->type};
    for (int i=0;i<5;i++) if (!number(yyjson_arr_get(box,i),i==4 ? YC_MARK_TYPES-1 : 10000,fields[i])) return false;
    if (size==11 && ((mark->type!=YC_MOSAIC && !yc_caption(mark->type)) ||
        !number(yyjson_arr_get(box,9),yc_caption(mark->type) ? 3 : 2,&mark->shape) ||
        !number(yyjson_arr_get(box,10),2,&mark->effect))) return false;
    if (mark->type==YC_BOX || mark->type==YC_BLOCK || mark->type==YC_OVAL || (mark->type==YC_MOSAIC && mark->shape!=2))
        if (mark->x>=mark->x2 || mark->y>=mark->y2) return false;
    mark->stroke=3;
    if (size==5) return mark->type!=YC_NUMBER && !yc_caption(mark->type);
    if (!number(yyjson_arr_get(box,5),YC_INKS-1,&mark->color) ||
        !number(yyjson_arr_get(box,6),yc_caption(mark->type) ? 96 : 16,&mark->stroke) || !mark->stroke) return false;
    yyjson_val *label=yyjson_arr_get(box,7),*path=yyjson_arr_get(box,8),*point;
    if (!yyjson_is_str(label) || yyjson_get_len(label)>=sizeof mark->text || !yyjson_is_arr(path) || yyjson_arr_size(path)>YC_POINTS) return false;
    yc_snprintf(mark->text,sizeof mark->text,"%s",yyjson_get_str(label));
    size_t i,n;
    yyjson_arr_foreach(path,i,n,point) {
        if (!number(yyjson_arr_get(point,0),10000,&mark->points[i][0]) || !number(yyjson_arr_get(point,1),10000,&mark->points[i][1])) return false;
        mark->count++;
    }
    if (mark->type==YC_MOSAIC && mark->shape!=2 && mark->count%2) return false;
    return true;
}
static bool paint(yyjson_val *edits,uint8_t *rgba,uint32_t w,uint32_t h) {
    if (!yyjson_is_arr(edits) || yyjson_arr_size(edits)>YC_MARKS) return false;
    size_t i,n=yyjson_arr_size(edits);
    if (!n) return true;
    yc_mark *marks=calloc(n,sizeof *marks);
    if (!marks) return false;
    yyjson_val *box;
    bool ok=true;
    yyjson_arr_foreach(edits,i,n,box) if (!parse(box,marks+i)) { ok=false; break; }
    if (ok) ok=yc_tools_paint(rgba,w,h,marks,(int)n,1);
    free(marks);
    return ok;
}

yc_msg *yc_image_action(const char *root,const yc_msg *m,const char *language,bool layout) {
    bool region=!strcmp(m->s1,"render") && !m->s2 && m->blob;
    if (!m->s2 && !region) return NULL;
    bool clip=!strcmp(m->s1,"clipPreview");
    if (clip) {
        if (!yc_clip_file(root,m->s2)) return NULL;
    } else if (!region && !yc_capture_file(root,m->s2)) return NULL;
    size_t len=0,n=0;
    uint32_t w=0,h=0;
    uint8_t *px=NULL;
    bool ok=false;
    if (region) {
        if (m->i1<=0 || m->i2<=0 || m->i1>16384 || m->i2>16384 ||
            m->nblob!=(size_t)m->i1*m->i2*4 || m->nblob>=(128u<<20)) return NULL;
        w=(uint32_t)m->i1; h=(uint32_t)m->i2;
        px=malloc(m->nblob);
        if (!px) return NULL;
        memcpy(px,m->blob,m->nblob);
        ok=true;
    } else {
        uint8_t *data=(uint8_t *)yc_read_file(m->s2,32u<<20,&len);
        const yc_png_alloc a={allocate,release,NULL};
        ok=data && yc_decode_image(data,len,&a,&w,&h,&px,&n);
        free(data);
    }
    if (!ok) return NULL;
    yc_msg *out=yc_msg_new(EV_TOOLBOX);
    out->seq=m->seq;
    if (clip || !strcmp(m->s1,"preview")) {
        out->s1=yc_strdup(clip ? "clipPreview" : "preview");
        out->i3=clip ? m->i3 : (int)w;
        /* 纵向长图允许向下滚动，在约五百万像素内保留文字细节。 */
        uint32_t side=clip ? 460 : h>2*w ? (h>3*w ? 4096 : 3072) : 1280;
        uint8_t *small=yc_image_shrink(px,w,h,side,&w,&h);
        if (small) { free(px); px=small; }
        out->i1=(int)w; out->i2=(int)h;
        out->blob=(char *)px; out->nblob=(size_t)w*h*4;
        return out;
    }
    yyjson_doc *d=m->s3 ? yyjson_read(m->s3,strlen(m->s3),0) : NULL;
    yyjson_val *edits=yyjson_doc_get_root(d),*frame=NULL;
    if (yyjson_is_obj(edits)) {
        frame=yyjson_obj_get(edits,"frame");
        edits=yyjson_obj_get(edits,"marks");
    }
    ok=paint(edits,px,w,h);
    if (ok && frame) {
        yc_frame_style s={0};
        int scale=0;
        ok=yyjson_arr_size(frame)==5 && number(yyjson_arr_get(frame,0),12,&s.background) &&
            number(yyjson_arr_get(frame,1),160,&s.padding) && number(yyjson_arr_get(frame,2),80,&s.radius) &&
            number(yyjson_arr_get(frame,3),100,&s.shadow) && number(yyjson_arr_get(frame,4),400,&scale) && scale>0;
        uint8_t *framed=ok ? yc_shot_frame(px,&w,&h,s,scale/100.) : NULL;
        if (framed) { free(px); px=framed; } else ok=false;
    }
    if (ok && (region || frame || yyjson_arr_size(edits))) {
        uuid_t uuid;
        uuid_string_t id;
        uuid_generate_random(uuid); uuid_unparse_lower(uuid,id);
        char *dir=yc_printf("%s/toolbox/data/captures",root);
        ok=yc_mkdirs(dir);
        out->s2=yc_printf("%s/%s.png",dir,id);
        free(dir);
        uint8_t *png=yc_png_encode(px,w,h,&n);
        ok=ok && png && yc_write_atomic(out->s2,(char *)png,n);
        if (ok) chmod(out->s2,0600);
        free(png);
    } else if (ok) out->s2=yc_strdup(m->s2);
    yyjson_doc_free(d); free(px);
    if (!ok) { yc_msg_free(out); return NULL; }
    out->i1=(int)w; out->i2=(int)h;
    out->s1=yc_strdup("rendered");
    out->s3=yc_strdup(m->s4);
    if (m->s4 && (!strcmp(m->s4,"ocr") || !strcmp(m->s4,"translate"))) out->s4=yc_tool_ocr(out->s2,language,layout);
    return out;
}
#endif
