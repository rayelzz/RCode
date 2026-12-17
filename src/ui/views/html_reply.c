/* 仅在最终布局的可见部分放置系统网页；滚出视口只保留占位高度。 */
#include "ui/views/html_reply.h"
#include "ui/ui_internal.h"
#include "ui/res.h"
#include "os/html_view.h"
#include <yyjson.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#if defined(__APPLE__) || defined(RCODE_WEBVIEW2)
/* 仅此处读取 CUI 已计算的裁剪栈及浮层矩形，不复制布局算法。 */
#include "cui_internal.h"
#endif

static float page_width(float available) {
    int width=ui_pref(PREF_HTML_WIDTH);
    return fmaxf(1, width==2 ? available : fminf(width ? 1144 : 728,available));
}

static int measured(yyjson_val *pairs,int width) {
    size_t i,n;
    yyjson_val *v;
    int lower=0;
    yyjson_arr_foreach(pairs,i,n,v) {
        int w=(int)yyjson_get_int(yyjson_arr_get(v,0)),h=(int)yyjson_get_int(yyjson_arr_get(v,1));
        if (w>=width) return w==width || h>=lower ? h : lower;
        lower=h;
    }
    return lower;
}

float ui_html_estimate(const ui_item *it,float width) {
#if defined(__APPLE__) || defined(RCODE_WEBVIEW2)
    int h=it->input ? yc_html_view_height(it->input) : 0;
    if (h>0) return (float)h;
#endif
    if (!it->detail) return 300;
    yyjson_doc *d=yyjson_read(it->detail,strlen(it->detail),0);
    yyjson_val *ref=yyjson_doc_get_root(d),*pairs=yyjson_obj_get(ref,"heights");
    int initial=(int)yyjson_get_int(yyjson_obj_get(ref,"height"));
    int px=measured(pairs,(int)page_width(width));
    if (!px || (measured(pairs,728)>initial && px>initial)) px=initial;
    yyjson_doc_free(d);
    return fminf(2000,fmaxf(80,(float)px));
}

#if defined(__APPLE__) || defined(RCODE_WEBVIEW2)
static yc_page_box holes[64];
static int nholes;
void ui_html_exclude_circle(cui_rect r) {
    if (nholes<64 && r.w>0 && r.h>0) holes[nholes++]=(yc_page_box){r.x,r.y,r.w,r.h,true};
}

typedef struct {
    const char *id,*detail,*source;
    size_t bytes;
    float width;
} page_paint;

static void paint(cui_ctx *ui,cui_rect r,void *data) {
    const page_paint *p=data;
    const cui_draw_list *d=&ui->dl;
    if (!d->clip_depth) return;
    cui_rect c=d->clip_stack[d->clip_depth-1];
    float scale=cui_dpi_scale(ui);
    c=(cui_rect){c.x/scale,c.y/scale,c.w/scale,c.h/scale};
    if (r.y+r.h<=c.y || r.y>=c.y+c.h || c.h<=0 || c.w<=0) return;
    float w=fminf(p->width,c.w);
    float x=fmaxf(c.x,fminf(r.x+(r.w-w)/2,c.x+c.w-w));
    yc_html_view_place(p->id,p->detail,p->source,p->bytes,
                       (yc_page_box){x,r.y,w,r.h},(yc_page_box){c.x,c.y,c.w,c.h},cui_zoom(ui));
}

static void sync_views(cui_ctx *ui,cui_rect r,void *data) {
    for (int i=0;i<ui->float_count;i++) {
        const cui_node *node=&ui->nodes[ui->float_roots[i]];
        cui_rect box=node->rect;
        if (node->opacity>.01f && nholes<64 && box.w>0 && box.h>0)
            holes[nholes++]=(yc_page_box){box.x,box.y,box.w,box.h,false};
    }
    yc_html_view_finish(holes,nholes,ui->modal.id!=0);
    nholes=0;
}

static int rgb(yc_color c) {
    return ((int)roundf(c.r*255)<<16) | ((int)roundf(c.g*255)<<8) | (int)roundf(c.b*255);
}

void ui_html_frame(cui_ctx *ui) {
    const yc_palette *p=ui_pal();
    const struct { const char *key; yc_color value; } vars[]={
        {"background",p->editor_bg},{"foreground",p->text},{"card",p->group_bg},{"popover",p->popup_bg},
        {"secondary",p->sidebar_bg},{"muted",p->sidebar_bg},{"muted-foreground",p->text_muted},{"border",p->border},
        {"primary",p->accent},{"primary-foreground",p->text_on_accent},{"accent",p->accent},{"accent-foreground",p->text_on_accent},
        {"destructive",p->error},{"warning",p->warning},{"success",p->git[YC_GIT_ADDED]},{"ring",p->accent},
        {"code-background",p->group_bg},{"chart-1",p->accent}
    };
    static int last[sizeof vars/sizeof vars[0]],scheme=-1;
    static uint64_t epoch;
    bool changed=scheme!=p->dark || epoch!=ui_res_epoch();
    for (size_t i=0;i<sizeof vars/sizeof vars[0];i++) {
        int color=rgb(vars[i].value);
        if (color!=last[i]) { last[i]=color; changed=true; }
    }
    if (changed) {
        scheme=p->dark;
        epoch=ui_res_epoch();
        char json[1024]="{";
        size_t n=1;
        for (size_t i=0;i<sizeof vars/sizeof vars[0];i++)
            n+=(size_t)yc_snprintf(json+n,sizeof json-n,"%s\"--%s\":\"#%06x\"", i?",":"",vars[i].key,last[i]);
        yc_snprintf(json+n,sizeof json-n,"}");
        yc_html_view_theme(p->dark,json);
        if (epoch) ui_cmd(CMD_HTML_THEME,0,0,json,NULL,p->dark,0);
    }
    cui_paint_overlay(ui,sync_views,NULL,0);
}
#else
void ui_html_exclude_circle(cui_rect r) { (void)r; }
void ui_html_frame(cui_ctx *ui) { (void)ui; }
#endif

void ui_html_reply(cui_ctx *ui,const ui_thread *t,const ui_item *it) {
#if defined(__APPLE__) || defined(RCODE_WEBVIEW2)
#ifdef RCODE_WEBVIEW2
    if (!yc_html_view_enabled(it->input)) {
        kit_text(ui,it->text.p,.tone=KIT_TONE_MUTED,.fill=true);
        return;
    }
#endif
    if (!it->input || !it->detail) return;
    yc_rkey key={RK_HTML,t->id,it->seq,it->input};
    const ui_res *r=ui_res_use(key,YC_PRIO_VISIBLE);
    if (r->state==RS_ERROR) {
        cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER,.gap=8) {
            kit_text(ui,TR(chat_visual_failed),.fill=true,.tone=KIT_TONE_WARNING);
            if (kit_button(ui,"retry",TR(chat_visual_retry),KIT_BUTTON_NEUTRAL,true)) ui_res_refresh(key);
        }
        return;
    }
    float available=t->view_w>48 ? t->view_w-48 : UI_CONTENT_WIDTH;
    float h=ui_html_estimate(it,available);
    if (r->state==RS_READY && r->blob) {
        page_paint args={it->input,it->detail,r->blob,r->n,page_width(available)};
        cui_canvas_ex(ui,"visual",CUI_FILL,CUI_PX(h),paint,&args,sizeof args,&(cui_canvas_opts){.unclipped=true,.no_input=true});
    } else {
        cui_box(ui,.width=CUI_FILL,.height=CUI_PX(h)) {
            kit_skeleton_box(ui,"visual-loading",CUI_FILL,CUI_FILL,KIT_SKELETON_TEXT,21,r->loading_since);
        }
    }
#else
    kit_text(ui,it->text.p,.tone=KIT_TONE_MUTED,.fill=true);
#endif
}
