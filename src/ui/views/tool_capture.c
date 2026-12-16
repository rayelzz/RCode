/* 标注使用万分比坐标，缩放窗口不会改变原图中的落点。 */
#include "ui/views/toolpanel.h"
#include "ui/views/tool_annotations.h"
#include "ui/test/selftest.h"
#include <math.h>
#include <stdlib.h>

static struct {
    yc_frame_style style;
    double scale;
    int shape,effect,scope,strength;
    bool frame;
} look={.style={4,48,12,30},.strength=1,.scale=1};
static struct {
    unsigned char *pixels;
    cui_texture texture;
    int w,h,drag;
    cui_rect area,initial,bar;
    cui_id textButton,boxButton,frameButton,styleButton;
    cui_vec2 origin;
    bool window,move;
    enum { STYLE_NONE, STYLE_MARK, STYLE_FRAME } panel;
    char action[24];
} desk;
static yc_annotations doc;
static struct {
    int selected,dx,dy,corner,style,font,size;
    bool dragging,typing,focus,copied,editOnClick;
    yc_mark start,copy;
    cui_rect input;
} edit;
static void deselect(void) {
    edit.selected=-1;
    edit.dragging=edit.typing=false;
}
void tool_capture_reset(void) {
    doc.position=doc.end=doc.count=0;
    desk.move=true;
    desk.panel=STYLE_NONE;
    look.frame=false; look.scale=1;
    edit.size=14; edit.style=1; edit.font=0;
    edit.copied=false;
    deselect();
}
/* 二级工具栏是编辑器的一部分。只有正在选择的下拉列表需要拦截画布操作。 */
static bool dropdown_open(cui_ctx *ui) {
    if (desk.panel==STYLE_MARK)
        return cui_popover_is_open(ui,"color-menu") || cui_popover_is_open(ui,"stroke-menu") ||
               cui_popover_is_open(ui,"font-menu") || cui_popover_is_open(ui,"font-size-menu");
    if (desk.panel==STYLE_FRAME) {
        if (cui_popover_is_open(ui,"background-menu")) return true;
        for (int i=0;i<3;i++) {
            cui_push_id_int(ui,i);
            bool open=cui_popover_is_open(ui,"value-menu");
            cui_pop_id(ui);
            if (open) return true;
        }
    }
    return false;
}
bool tool_capture_escape(cui_ctx *ui) {
    if (dropdown_open(ui)) return true;
    if (desk.panel!=STYLE_NONE) { desk.panel=STYLE_NONE; return true; }
    if (edit.typing) {
        edit.typing=false;
        deselect();
        return true;
    }
    if (edit.selected<0 || edit.dragging) return false;
    deselect();
    return true;
}
static int original_height(void) {
    return (int)lround(TP.h*(double)TP.originalWidth/TP.w);
}
static void selection(cui_ctx *ui,cui_rect image) {
    if (edit.selected<0 || edit.typing || look.frame || TP.drawing) return;
    yc_mark_box b=yc_mark_extent(doc.marks+edit.selected,TP.originalWidth,original_height());
    cui_rect r={image.x+b.left*image.w/10000-3,image.y+b.top*image.h/10000-3,
                (b.right-b.left)*image.w/10000+6,(b.bottom-b.top)*image.h/10000+6};
    cui_color edge={39,127,255,255},white={255,255,255,255};
    cui_draw_rect_border(ui,r,CUI_CORNERS(0),(cui_color){0},edge,1);
    for (int k=0;k<4;k++) {
        float x=r.x+(k&1)*r.w,y=r.y+(k>>1)*r.h;
        cui_draw_rect_border(ui,(cui_rect){x-4,y-4,8,8},CUI_CORNERS(1),white,edge,1);
    }
}
static void frame_preview(cui_ctx *ui,cui_rect r) {
    ui_clip_image *pic=&TP.thumbs[0];
    if (!pic->texture) return;
    float k=fminf(r.w/pic->w,r.h/pic->h);
    cui_rect dest={r.x+(r.w-k*pic->w)/2,r.y+(r.h-k*pic->h)/2,k*pic->w,k*pic->h};
    cui_draw_rect(ui,r,CUI_CORNERS(0),(cui_color){32,33,39,255});
    cui_draw_image(ui,pic->texture,dest,(cui_rect){0,0,1,1},CUI_CORNERS(0),(cui_color){255,255,255,255});
}
static cui_rect image_bounds(float w,float h) {
    float scale=fminf(w/TP.w,h/TP.h);
    return (cui_rect){(w-TP.w*scale)/2,(h-TP.h*scale)/2,TP.w*scale,TP.h*scale};
}
static void image(cui_ctx *ui,cui_rect rect,void *u) {
    if (!TP.texture) return;
    if (look.frame) { frame_preview(ui,rect); return; }
    cui_rect r=image_bounds(rect.w,rect.h);
    r.x+=rect.x; r.y+=rect.y;
    cui_draw_image(ui,TP.texture,r,(cui_rect){0,0,1,1},CUI_CORNERS(0),(cui_color){255,255,255,255});
    cui_draw_rect_border(ui,r,CUI_CORNERS(0),(cui_color){0},ui_c(ui_pal()->accent),1);
    selection(ui,r);
}
static void repaint(cui_ctx *ui) {
    size_t n=(size_t)TP.w*TP.h*4;
    unsigned char *px=malloc(n);
    if (!px) return;
    memcpy(px,TP.original,n);
    if (yc_tools_paint(px,TP.w,TP.h,doc.marks,doc.count+(int)TP.drawing,(double)TP.w/TP.originalWidth))
        cui_image_update(ui,TP.texture,0,0,TP.w,TP.h,px,TP.w*4);
    if (look.frame) {
        ui_clip_image *pic=&TP.thumbs[0];
        uint32_t w=TP.w,h=TP.h;
        uint8_t *framed=yc_shot_frame(px,&w,&h,look.style,look.scale*TP.w/TP.originalWidth);
        if (framed) {
            if (pic->texture) cui_image_destroy(ui,pic->texture);
            pic->texture=cui_image_create(ui,w,h,framed);
            pic->w=w; pic->h=h;
        }
        if (!framed || !pic->texture) { look.frame=false; tool_notice(TR(desk_write_error)); }
        free(framed);
    }
    free(px);
}
static void pick(int i) {
    deselect();
    edit.selected=i;
    if (i<0) return;
    const yc_mark *v=doc.marks+i;
    TP.shape=v->type; TP.color=v->color;
    if (yc_caption(v->type)) {
        edit.style=v->effect; edit.font=v->shape; edit.size=v->stroke;
    } else if (v->type==YC_MOSAIC) {
        look.strength=v->stroke==2 ? 0 : v->stroke==5 ? 2 : 1;
        look.effect=v->effect; look.shape=v->shape; look.scope=v->shape!=2 && v->count;
    } else TP.stroke=v->stroke;
}
static void changed(cui_ctx *ui) {
    TP.delivered=false;
    repaint(ui);
    cui_request_wakeup(ui,0);
}
static void apply_style(cui_ctx *ui) {
    if (edit.selected<0 || edit.dragging || edit.typing) return;
    yc_mark next=doc.marks[edit.selected];
    next.color=TP.color;
    if (yc_caption(next.type)) {
        next.stroke=edit.size; next.shape=edit.font; next.effect=edit.style;
    } else if (next.type==YC_MOSAIC) {
        next.stroke=look.strength==0 ? 2 : look.strength==1 ? 3 : 5;
        next.effect=look.effect;
    } else next.stroke=TP.stroke;
    if (!memcmp(doc.marks+edit.selected,&next,sizeof next)) return;
    yc_edit_mark(&doc,edit.selected,&next);
    changed(ui);
}
static void start_text(int x,int y) {
    edit.start=edit.selected<0 ? (yc_mark){.x=x,.y=y,.x2=x,.y2=y,.type=TP.shape} : doc.marks[edit.selected];
    yc_snprintf(TP.label,sizeof TP.label,"%s",edit.start.text);
    edit.typing=edit.focus=true;
}
static void end_text(cui_ctx *ui) {
    edit.typing=false;
    if (!*TP.label && edit.selected<0) return;
    yc_mark next=edit.start;
    next.shape=edit.font; next.stroke=edit.size; next.color=TP.color; next.effect=edit.style;
    yc_snprintf(next.text,sizeof next.text,"%s",TP.label);
    int index=edit.selected<0 ? doc.count : edit.selected;
    yc_edit_mark(&doc,index,*TP.label ? &next : NULL);
    pick(*TP.label ? index : -1);
    changed(ui);
}
static void text_field(cui_ctx *ui,cui_rect r) {
    if (!edit.typing) return;
    cui_vec2 screen=cui_viewport_size(ui);
    int lines=1;
    for (char *s=TP.label;*s;s++) if (*s=='\n') lines++;
    float width=fminf(300,screen.x-16),height=fminf(160,32+lines*20);
    float x=fmaxf(5,fminf(screen.x-width-5,r.x+edit.start.x*r.w/10000));
    float y=fmaxf(5,fminf(fmaxf(screen.y,r.y+r.h)-height-5,r.y+edit.start.y*r.h/10000));
    edit.input=(cui_rect){x,y,width,height};
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_left=x,.pad_top=y) {
        cui_box(ui,.width=CUI_PX(width),.height=CUI_PX(height),.pad=3,.radius=6,.bg=ui_c(ui_pal()->popup_bg)) {
            kit_textarea(ui,"mark-text",TP.label,sizeof TP.label,.height=height-6,.autofocus=edit.focus,
                         .framed=true,.placeholder=TR(desk_text_hint));
        }
    }
    edit.focus=false;
    if (cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_ENTER)) end_text(ui);
}
static bool manipulate(cui_ctx *ui,cui_canvas_result hit,int x,int y,float width) {
    if (edit.typing) {
        if (hit.hovered && cui_mouse_clicked(ui,CUI_MOUSE_LEFT)) {
            cui_vec2 p=cui_mouse_pos(ui);
            cui_rect r=edit.input;
            if (p.x<r.x || p.y<r.y || p.x>r.x+r.w || p.y>r.y+r.h) end_text(ui);
        }
        return true;
    }
    int w=TP.originalWidth,h=original_height();
    if (edit.dragging) {
        yc_mark *v=&doc.marks[edit.selected];
        *v=edit.start;
        if (hypot((x-edit.dx)*width/10000.,(y-edit.dy)*width*h/w/10000.)>=3) edit.editOnClick=false;
        if (edit.corner>=0) yc_resize_mark(v,edit.corner,x-edit.dx,y-edit.dy,w,h);
        else if (!edit.editOnClick) yc_shift_mark(v,x-edit.dx,y-edit.dy,w,h);
        if (!cui_mouse_down(ui,CUI_MOUSE_LEFT)) {
            yc_mark next=*v;
            *v=edit.start;
            yc_edit_mark(&doc,edit.selected,&next);
            edit.dragging=false;
            if (edit.editOnClick) start_text(x,y);
            else pick(edit.selected);
        }
        changed(ui);
        return true;
    }
    if (!hit.hovered || !cui_mouse_clicked(ui,CUI_MOUSE_LEFT)) return false;
    edit.corner=-1;
    if (edit.selected>=0) {
        yc_mark_box b=yc_mark_extent(doc.marks+edit.selected,w,h);
        for (int k=0;k<4;k++) {
            float dx=(x-(k&1 ? b.right : b.left))*width/10000.f;
            float dy=(y-(k&2 ? b.bottom : b.top))*width*h/(10000.f*w);
            if (fabsf(dx-(k&1 ? 3 : -3))<=6 && fabsf(dy-(k&2 ? 3 : -3))<=6) edit.corner=k;
        }
    }
    int i=edit.corner>=0 ? edit.selected : yc_pick_mark(&doc,x,y,w,h,5*w/width);
    bool again=i>=0 && i==edit.selected && edit.corner<0;
    pick(i);
    if (i<0) {
        if (doc.count>=YC_MARKS) return true;
        if (!yc_caption(TP.shape)) return false;
        start_text(x,y);
    } else {
        edit.editOnClick=again && yc_caption(TP.shape);
        edit.dragging=true; edit.dx=x; edit.dy=y;
        edit.start=doc.marks[i];
    }
    return true;
}
static bool key(cui_ctx *ui,cui_key k) {
    return cui_shortcut(ui,CUI_MOD_PRIMARY,k) || cui_shortcut(ui,CUI_MOD_CTRL,k);
}
static void mark_keys(cui_ctx *ui) {
    if (!TP.texture || edit.typing || edit.dragging || TP.drawing || TP.waiting || look.frame || cui_wants_keyboard(ui)) return;
    int w=TP.originalWidth,h=original_height();
    if (edit.copied && doc.count<YC_MARKS && key(ui,CUI_KEY_V)) {
        yc_shift_mark(&edit.copy,(int)round(120000./w),(int)round(120000./h),w,h);
        yc_edit_mark(&doc,doc.count,&edit.copy);
        pick(doc.count-1);
        changed(ui);
        return;
    }
    if (edit.selected<0) return;
    yc_mark next=doc.marks[edit.selected];
    bool cut=key(ui,CUI_KEY_X);
    if (cut || key(ui,CUI_KEY_C)) { edit.copy=next; edit.copied=true; }
    if (cut || cui_key_pressed(ui,CUI_KEY_DELETE) || cui_key_pressed(ui,CUI_KEY_BACKSPACE)) {
        yc_edit_mark(&doc,edit.selected,NULL);
        deselect();
        changed(ui);
    } else {
        int dx=cui_key_pressed(ui,CUI_KEY_RIGHT)-cui_key_pressed(ui,CUI_KEY_LEFT);
        int dy=cui_key_pressed(ui,CUI_KEY_DOWN)-cui_key_pressed(ui,CUI_KEY_UP);
        if (!dx && !dy) return;
        double step=(cui_key_mods(ui)&CUI_MOD_SHIFT) ? 100000. : 10000.;
        yc_shift_mark(&next,(int)round(dx*step/w),(int)round(dy*step/h),w,h);
        yc_edit_mark(&doc,edit.selected,&next);
        changed(ui);
    }
}
static void export_image(cui_ctx *ui,const char *action) {
    if (TP.drawing || edit.dragging || TP.waiting || !TP.texture) return;
    if (edit.typing) end_text(ui);
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *array=yyjson_mut_arr(d);
    if (look.frame) {
        yyjson_mut_val *root=yyjson_mut_obj(d),*frame=yyjson_mut_arr(d);
        yyjson_mut_doc_set_root(d,root);
        yyjson_mut_obj_add_val(d,root,"marks",array);
        yyjson_mut_obj_add_val(d,root,"frame",frame);
        int style[]={look.style.background,look.style.padding,look.style.radius,look.style.shadow,(int)lround(look.scale*100)};
        for (int i=0;i<5;i++) yyjson_mut_arr_add_int(d,frame,style[i]);
    } else yyjson_mut_doc_set_root(d,array);
    for (int i=0;i<doc.count;i++) {
        yc_mark *mark=&doc.marks[i];
        yyjson_mut_val *v=yyjson_mut_arr(d);
        int values[]={mark->x,mark->y,mark->x2,mark->y2,mark->type,mark->color,mark->stroke};
        for (int k=0;k<7;k++) yyjson_mut_arr_add_int(d,v,values[k]);
        yyjson_mut_arr_add_str(d,v,mark->text);
        yyjson_mut_val *path=yyjson_mut_arr(d);
        for (int k=0;k<mark->count;k++) {
            yyjson_mut_val *point=yyjson_mut_arr(d);
            yyjson_mut_arr_add_int(d,point,mark->points[k][0]);
            yyjson_mut_arr_add_int(d,point,mark->points[k][1]);
            yyjson_mut_arr_append(path,point);
        }
        yyjson_mut_arr_append(v,path);
        if (mark->type==YC_MOSAIC || yc_caption(mark->type)) { yyjson_mut_arr_add_int(d,v,mark->shape); yyjson_mut_arr_add_int(d,v,mark->effect); }
        yyjson_mut_arr_append(array,v);
    }
    /* 从屏幕裁下来的原图在浮窗里仍按原始像素导出。 */
    bool pixels=TP.frozen || !*TP.file;
    yc_msg *m=tool_cmd("render",pixels ? NULL : TP.file,NULL);
    if (pixels) {
        m->i1=TP.w; m->i2=TP.h; m->nblob=(size_t)TP.w*TP.h*4;
        m->blob=yc_strndup((char *)TP.original,m->nblob);
    }
    m->s3=yyjson_mut_write(d,0,NULL); m->s4=yc_strdup(action);
    yyjson_mut_doc_free(d);
    if (!m->s3 || strlen(m->s3)>YC_MARK_BYTES) { yc_msg_free(m); tool_notice(TR(desk_write_error)); return; }
    m->seq=++TP.seq;
    TP.waiting=true;
    yc_core_send(m);
}
static void pointer(cui_ctx *ui,cui_canvas_result hit) {
    cui_rect box=image_bounds(hit.rect.w,hit.rect.h);
    if (look.frame || box.w<=0 || box.h<=0 || TP.waiting) return;
    float fx=(hit.mouse.x-box.x)/box.w,fy=(hit.mouse.y-box.y)/box.h;
    int x=(int)(fmaxf(0,fminf(1,fx))*10000),y=(int)(fmaxf(0,fminf(1,fy))*10000);
    if (!TP.drawing && manipulate(ui,hit,x,y,box.w)) return;
    if (doc.count>=YC_MARKS) return;
    yc_mark *m=&doc.marks[doc.count];
    if (hit.hovered && cui_mouse_clicked(ui,CUI_MOUSE_LEFT) && fx>=0 && fx<=1 && fy>=0 && fy<=1) {
        TP.drawing=true;
        TP.notice[0]=0;
        *m=(yc_mark){.x=x,.y=y,.x2=x,.y2=y,.type=TP.shape,.color=TP.color,.stroke=TP.stroke};
        if (m->type==YC_MOSAIC) {
            m->shape=look.shape; m->effect=look.effect;
            m->stroke=look.strength==0 ? 2 : look.strength==1 ? 3 : 5;
        }
        if (m->type==YC_LABEL) yc_snprintf(m->text,sizeof m->text,"%s",TP.label);
        if (m->type==YC_NUMBER) {
            int number=1;
            for (int i=0;i<doc.count;i++) if (doc.marks[i].type==YC_NUMBER) number++;
            yc_snprintf(m->text,sizeof m->text,"%d",number);
        }
    }
    if (!TP.drawing) return;
    if ((m->type==YC_PEN || m->type==YC_HIGHLIGHT || (m->type==YC_MOSAIC && m->shape==2)) && (m->x2!=x || m->y2!=y)) {
        if (m->count==YC_POINTS) {
            for (int k=0;k<YC_POINTS/2;k++) memcpy(m->points[k],m->points[k*2+1],sizeof m->points[k]);
            m->count/=2;
        }
        m->points[m->count][0]=m->x2; m->points[m->count++][1]=m->y2;
    }
    if (m->x2==x && m->y2==y && cui_mouse_down(ui,CUI_MOUSE_LEFT)) return;
    m->x2=x; m->y2=y;
    if (!cui_mouse_down(ui,CUI_MOUSE_LEFT)) {
        bool rect=m->type==YC_BOX || m->type==YC_BLOCK || m->type==YC_OVAL || (m->type==YC_MOSAIC && m->shape!=2);
        if (rect) {
            if (m->x>x) { m->x2=m->x; m->x=x; }
            if (m->y>y) { m->y2=m->y; m->y=y; }
        }
        if (rect && m->type==YC_MOSAIC && look.scope && !yc_mark_text_boxes(TP.original,TP.w,TP.h,m)) {
            tool_notice(TR(desk_mask_empty)); TP.drawing=false; repaint(ui); return;
        }
        if ((!rect && (m->type==YC_NUMBER || m->type==YC_LABEL || m->count || m->x!=x || m->y!=y)) ||
            (rect && m->x2>m->x && m->y2>m->y)) yc_edit_mark(&doc,doc.count,m);
        TP.drawing=false; TP.delivered=false;
    }
    repaint(ui);
}
/* 选区以屏幕点为单位。松开鼠标后在原始像素网格裁切，预览和输出共用同一份图。 */
static bool inside(cui_rect r,cui_vec2 p) {
    return p.x>=r.x && p.y>=r.y && p.x<r.x+r.w && p.y<r.y+r.h;
}
static float clamp(float x,float max) { return fmaxf(0,fminf(x,max)); }
static void clear_area(cui_ctx *ui) {
    if (TP.texture) cui_image_destroy(ui,TP.texture);
    free(TP.original);
    TP.original=NULL; TP.texture=0; TP.w=TP.h=0;
    tool_capture_reset();
    TP.delivered=TP.drawing=look.frame=false;
    look.scale=1;
    desk.area=desk.bar=(cui_rect){0};
    desk.drag=0; desk.move=true;
}
void tool_thaw(cui_ctx *ui) {
    clear_area(ui);
    if (desk.texture) cui_image_destroy(ui,desk.texture);
    free(desk.pixels);
    memset(&desk,0,sizeof desk);
    TP.frozen=false;
}
static bool freeze_display(cui_app *app,const char *action,bool next) {
    cui_ctx *ui=cui_app_ui(app);
    char op[24];
    yc_snprintf(op,sizeof op,"%s",action);
    int w,h;
    unsigned char *data=yc_shot_freeze(cui_app_native_window(app),next,!strcmp(op,"full"),&w,&h);
    if (!data) return false;
    tool_thaw(ui);
    desk.texture=cui_image_create(ui,w,h,data);
    if (!desk.texture) { free(data); return false; }
    desk.pixels=data; desk.w=w; desk.h=h; desk.move=true;
    yc_snprintf(desk.action,sizeof desk.action,"%s",op);
    TP.frozen=true;
    cui_request_wakeup(ui,0);
    return true;
}
bool tool_freeze(cui_app *app,const char *action) { return freeze_display(app,action,false); }
static void accept_area(cui_ctx *ui,cui_vec2 screen) {
    cui_rect r=desk.area;
    float sx=desk.w/screen.x,sy=desk.h/screen.y;
    int x=(int)lroundf(r.x*sx),y=(int)lroundf(r.y*sy);
    int w=(int)lroundf((r.x+r.w)*sx)-x,h=(int)lroundf((r.y+r.h)*sy)-y;
    if (w<2 || h<2 || x<0 || y<0 || x+w>desk.w || y+h>desk.h) { clear_area(ui); return; }
    size_t stride=(size_t)w*4;
    unsigned char *data=malloc(stride*h);
    if (!data) { clear_area(ui); tool_notice(TR(desk_write_error)); return; }
    for (int i=0;i<h;i++) memcpy(data+i*stride,desk.pixels+((size_t)(y+i)*desk.w+x)*4,stride);
    if (TP.texture) cui_image_destroy(ui,TP.texture);
    free(TP.original);
    look.scale=fmin(4,fmax(1,sx));
    TP.original=data; TP.w=TP.originalWidth=w; TP.h=h;
    TP.texture=cui_image_create(ui,w,h,data);
    if (!TP.texture) { clear_area(ui); tool_notice(TR(desk_write_error)); return; }
    desk.area=(cui_rect){x/sx,y/sy,w/sx,h/sy};
    if (doc.count) repaint(ui);
    TP.delivered=false;
    if (!strcmp(desk.action,"ocr") || !strcmp(desk.action,"shotTranslate") || !strcmp(desk.action,"shotAsk")) {
        const char *output=!strcmp(desk.action,"ocr") ? "ocr" : !strcmp(desk.action,"shotAsk") ? "draft" : "translate";
        desk.action[0]=0;
        export_image(ui,output);
    }
}
static void paint_desktop(cui_ctx *ui,cui_rect rect,void *data) {
    cui_vec2 screen=cui_viewport_size(ui);
    cui_rect canvas={0,0,screen.x,screen.y},r=desk.area,uv={0,0,1,1};
    cui_color white={255,255,255,255},blue={49,123,252,255},black={12,16,28,196};
    if (desk.texture) cui_draw_image(ui,desk.texture,canvas,uv,CUI_CORNERS(0),white);
    cui_draw_rect(ui,canvas,CUI_CORNERS(0),(cui_color){17,25,48,78});
    if (r.w>0 && r.h>0) {
        if (look.frame) frame_preview(ui,r);
        else if (TP.texture && !desk.drag) cui_draw_image(ui,TP.texture,r,uv,CUI_CORNERS(0),white);
        else if (desk.texture) cui_draw_image(ui,desk.texture,r,(cui_rect){r.x/screen.x,r.y/screen.y,r.w/screen.x,r.h/screen.y},CUI_CORNERS(0),white);
        cui_draw_rect_border(ui,r,CUI_CORNERS(0),(cui_color){0},blue,1);
        for (int i=0;i<9;i++) if (i!=4) {
            float x=r.x+i%3*r.w*.5f,y=r.y+i/3*r.h*.5f;
            cui_draw_rect_border(ui,(cui_rect){x-3.5f,y-3.5f,7,7},CUI_CORNERS(4),white,blue,1);
        }
        if (TP.texture && !desk.drag) selection(ui,r);
        float y=r.y>29 ? r.y-27 : r.y+6,x=clamp(r.x,screen.x-106);
        char label[64];
        int w=TP.texture && !desk.drag ? TP.originalWidth : (int)lroundf(r.w*desk.w/screen.x);
        int h=TP.texture && !desk.drag ? (int)lroundf(TP.h*(float)TP.originalWidth/TP.w) : (int)lroundf(r.h*desk.h/screen.y);
        yc_snprintf(label,sizeof label,"%d × %d",w,h);
        cui_draw_rect(ui,(cui_rect){x,y,103,21},CUI_CORNERS(5),black);
        cui_draw_text(ui,CUI_FONT_MONO,11,(cui_vec2){x+8,ui_text_top(ui,CUI_FONT_MONO,11,y,21)},white,label,-1);
    } else {
        const char *tip=*TP.notice ? TP.notice : TR(desk_freeze_hint);
        float width=yc_tr_locale()==YC_TR_ZH_CN ? 468 : 570;
        float x=(screen.x-width)/2;
        cui_draw_rect(ui,(cui_rect){x,48,width,34},CUI_CORNERS(12),black);
        cui_draw_text(ui,CUI_FONT_MEDIUM,13,(cui_vec2){x+16,ui_text_top(ui,CUI_FONT_MEDIUM,13,48,34)},white,tip,-1);
    }
}
static void select_area(cui_ctx *ui,cui_app *app,cui_vec2 screen) {
    if (look.frame || TP.waiting || screen.x<1 || screen.y<1 || !desk.texture) return;
    cui_vec2 p=cui_mouse_pos(ui);
    p.x=clamp(p.x,screen.x); p.y=clamp(p.y,screen.y);
    if (cui_mouse_clicked(ui,CUI_MOUSE_RIGHT)) {
        if (TP.texture) clear_area(ui);
        else cui_app_quit(app);
        return;
    }
    if (!TP.drawing && !desk.drag && !edit.typing && !edit.dragging && !cui_wants_keyboard(ui)) {
        if (!doc.count && cui_shortcut(ui,0,CUI_KEY_TAB)) {
            if (!freeze_display(app,desk.action,true)) cui_app_quit(app);
            return;
        }
        if (!doc.count && (!strcmp(desk.action,"full") || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_A))) {
            if (!strcmp(desk.action,"full")) desk.action[0]=0;
            desk.area=(cui_rect){0,0,screen.x,screen.y}; accept_area(ui,screen); return;
        }
        if (!TP.texture && cui_shortcut(ui,0,CUI_KEY_SPACE)) { desk.window=!desk.window; desk.area=(cui_rect){0}; }
    }
    if (!TP.texture && !desk.drag && desk.window) {
        float window[4];
        desk.area=yc_shot_window(p.x,p.y,window) ? (cui_rect){window[0],window[1],window[2],window[3]} : (cui_rect){0,0,screen.x,screen.y};
        if (cui_mouse_clicked(ui,CUI_MOUSE_LEFT)) { desk.window=false; accept_area(ui,screen); }
        return;
    }
    cui_rect r=desk.area;
    bool over=inside(desk.bar,p);
    if (edit.typing && !over && !inside(edit.input,p) && cui_mouse_clicked(ui,CUI_MOUSE_LEFT)) { end_text(ui); return; }
    if (!TP.drawing && !edit.typing && !doc.count && cui_mouse_clicked(ui,CUI_MOUSE_LEFT) && !over && !cui_wants_mouse(ui)) {
        desk.origin=p; desk.initial=r;
        if (TP.texture) for (int i=0;i<9;i++) if (i!=4 &&
            fabsf(r.x+i%3*r.w*.5f-p.x)<7 && fabsf(r.y+i/3*r.h*.5f-p.y)<7) desk.drag=i+1;
        if (!desk.drag && TP.texture && inside(r,p) && desk.move) desk.drag=10;
        if (!desk.drag && (!TP.texture || (!doc.count && !inside(r,p)))) {
            clear_area(ui);
            desk.drag=11;
        }
    }
    if (desk.drag) {
        r=desk.initial;
        if (desk.drag==10) {
            r.x=clamp(r.x+p.x-desk.origin.x,screen.x-r.w);
            r.y=clamp(r.y+p.y-desk.origin.y,screen.y-r.h);
        } else {
            int col=(desk.drag-1)%3,row=(desk.drag-1)/3;
            float a=r.x,b=r.y,c=r.x+r.w,d=r.y+r.h;
            if (col==0) a=p.x;
            if (row==0) b=p.y;
            if (col==2) c=p.x;
            if (row==2) d=p.y;
            if (desk.drag==11) { a=desk.origin.x; b=desk.origin.y; c=p.x; d=p.y; }
            r=(cui_rect){fminf(a,c),fminf(b,d),fabsf(a-c),fabsf(b-d)};
        }
        desk.area=r;
        if (!cui_mouse_down(ui,CUI_MOUSE_LEFT)) {
            desk.drag=0;
            if (TP.texture && (r.w<3 || r.h<3)) desk.area=desk.initial;
            else accept_area(ui,screen);
        }
    } else if (TP.texture && !desk.move) {
        pointer(ui,(cui_canvas_result){.rect=r,.hovered=!over && !cui_wants_mouse(ui) && inside(r,p),.mouse={p.x-r.x,p.y-r.y}});
    }
}

/* 用真实按钮和下拉项验证连续选值，截取各阶段画面供专测核对。 */
static void probe_actions(cui_ctx *ui,unsigned frame,bool askFirst) {
    const struct { cui_id button; const char *menu,*label; } clicks[]={
        {desk.frameButton}, {0,NULL,"background"}, {0,"background-menu",TR(desk_sky)},
        {0,NULL,"value"}, {0,"value-menu","24 pt"}, {desk.frameButton},
        {desk.boxButton}, {desk.styleButton}, {0,NULL,"stroke"},
        {0,"stroke-menu","5 px"}, {desk.styleButton},
        {0,NULL,askFirst ? TR(desk_ask_ai) : TR(quick_extract)},
        {0,NULL,askFirst ? TR(quick_extract) : TR(tools_run)},
        {0,NULL,askFirst ? TR(tools_run) : TR(desk_ask_ai)}
    };
    unsigned i=frame/7,step=frame%7;
    if (!TP.frozen && TP.texture && doc.count==1) {
        if (frame==(askFirst ? 84 : 105) && TP.delivered && *TP.notice) selftest_shot("ask-kept");
        if (frame==(askFirst ? 91 : 84)) selftest_shot("ocr-kept");
        if (frame==(askFirst ? 105 : 91)) selftest_shot("translate-kept");
    }
    if (i>=sizeof clicks/sizeof *clicks) return;
    if (!step) {
        if (i==5 && desk.panel==STYLE_FRAME && look.style.background==3 && look.style.padding==24) selftest_shot("frame-kept");
        if (i==10 && desk.panel==STYLE_MARK && TP.stroke==5) selftest_shot("mark-kept");
        if (i==11 && desk.panel==STYLE_NONE) selftest_shot("style-closed");
        if (i==3 || i==4) cui_push_id_int(ui,0);
        if (clicks[i].menu) cui_push_id_int(ui,(int)cui_make_id(ui,clicks[i].menu));
        cui_rect r=cui_get_rect(ui,clicks[i].button ? clicks[i].button : cui_make_id(ui,clicks[i].label));
        if (clicks[i].menu) cui_pop_id(ui);
        if (i==3 || i==4) cui_pop_id(ui);
        if (r.w>0) cui_input_mouse_move(ui,r.x+r.w/2,r.y+r.h/2);
        else { char name[32]; yc_snprintf(name,sizeof name,"missing-%u",i); selftest_shot(name); }
    }
    if (step==1 || step==2) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,step==1);
    if (i==10) {
        if (step==3) cui_input_mouse_move(ui,130,95);
        if (step==4) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,true);
        if (step==5) cui_input_mouse_move(ui,265,154);
        if (step==6) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,false);
    }
}

/* 自测只对隔离目录生成的测试图发送窗口内鼠标事件。 */
void tool_capture_probe(cui_ctx *ui,unsigned frame,const char *probe) {
    if (!frame) {
        desk.texture=TP.texture; desk.pixels=TP.original; desk.w=TP.w; desk.h=TP.h;
        TP.texture=0; TP.original=NULL; TP.frozen=true;
        clear_area(ui);
    }
    if (frame==1) { cui_input_mouse_move(ui,99,68); cui_input_mouse_button(ui,CUI_MOUSE_LEFT,true); }
    if (frame==2) cui_input_mouse_move(ui,792,476);
    if (frame==3 || frame==7) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,false);
    if (frame==5) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,true);
    if (frame==6) cui_input_mouse_move(ui,891,544);
    if (frame>=8 && probe) { probe_actions(ui,frame-8,!strcmp(probe,"capture-ask")); return; }
    if (frame==8) {
        cui_rect r=cui_get_rect(ui,desk.textButton);
        cui_input_mouse_move(ui,r.x+r.w/2,r.y+r.h/2);
    }
    if (frame==9 || frame==10) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,frame==9);
    if (frame==11) cui_input_mouse_move(ui,545,120);
    if (frame==12 || frame==13) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,frame==12);
    if (frame==14) cui_input_text(ui,"核对金额");
    if (frame==15 || frame==16) cui_input_key(ui,CUI_KEY_ENTER,frame==15,0);
    if (frame==17) cui_input_text(ui,"确认后下载");
    if (frame==19 || frame==20) cui_input_key(ui,CUI_KEY_ENTER,frame==19,CUI_MOD_PRIMARY);
    if (edit.selected>=0) {
        if (frame==23 || frame==24) cui_input_key(ui,CUI_KEY_C,frame==23,CUI_MOD_CTRL);
        if (frame==25 || frame==26) cui_input_key(ui,CUI_KEY_V,frame==25,CUI_MOD_CTRL);
        if (frame==27) { edit.size=20; TP.color=3; }
        if (frame==28) cui_input_key(ui,CUI_KEY_DOWN,true,CUI_MOD_SHIFT);
        if (frame==29) cui_input_key(ui,CUI_KEY_DOWN,false,0);
    }
    if (frame==31 && doc.count==2) {
        cui_input_mouse_move(ui,576,155);
        cui_input_mouse_button(ui,CUI_MOUSE_LEFT,true);
    }
    if (frame==32) cui_input_mouse_move(ui,632,263);
    if (frame==33) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,false);
    if (frame==34 || frame==35) cui_input_key(ui,CUI_KEY_Z,frame==34,CUI_MOD_PRIMARY);
    if (frame==36 || frame==37) cui_input_key(ui,CUI_KEY_Z,frame==36,CUI_MOD_PRIMARY|CUI_MOD_SHIFT);
    if (frame==38) { cui_input_mouse_move(ui,632,263); cui_input_mouse_button(ui,CUI_MOUSE_LEFT,true); }
    if (frame==39) cui_input_mouse_button(ui,CUI_MOUSE_LEFT,false);
    if (frame==42 && TP.texture) export_image(ui,"testCrop");
}

static const int titles[]={TR_tools_mark,TR_tools_mask,TR_desk_ellipse,TR_desk_line,TR_desk_arrow,TR_desk_pen,
                        TR_desk_highlight,TR_desk_mosaic,TR_desk_word,TR_desk_number,TR_desk_callout};
static void choose(cui_ctx *ui,int i) {
    if (edit.typing) end_text(ui);
    deselect();
    desk.move=look.frame=false;
    if (desk.panel==STYLE_FRAME || i==YC_BLOCK) desk.panel=STYLE_NONE;
    TP.shape=i;
}
static void decoration(cui_ctx *ui) {
    const char *names[]={TR(desk_transparent),TR(desk_white),TR(desk_charcoal),TR(desk_sky),TR(desk_mint),TR(desk_sunset),
        TR(desk_lavender),TR(desk_ocean),TR(desk_peach),TR(desk_graphite),"Sonoma","Mac Blue","Radial Sky Blue"};
    bool changed=false;
    cui_row(ui,.width=CUI_FIT,.height=CUI_PX(40),.pad_x=8,.align=CUI_ALIGN_CENTER,.gap=8,.radius=UI_RADIUS_ISLAND,.glass=true,.bg=ui_c(ui_pal()->toolbar)) {
        kit_text(ui,TR(desk_background),.small=true);
        int current=look.style.background;
        cui_box(ui,.width=CUI_PX(135)) {
            kit_select_field(ui,"background",names[current]) {
                for (int i=0;i<13;i++) if (yc_shot_wallpaper(i) && kit_menu_item(ui,names[i],.checked=i==current)) {
                    look.style.background=i; changed=true;
                }
            }
        }
        int *fields[]={&look.style.padding,&look.style.radius,&look.style.shadow};
        int values[][7]={{0,12,24,48,80,120,160},{0,4,8,12,24,40,80},{0,10,20,30,50,75,100}};
        const char *titles[]={TR(desk_padding),TR(desk_radius),TR(desk_shadow)};
        for (int i=0;i<3;i++) {
            cui_push_id_int(ui,i);
            kit_text(ui,titles[i],.small=true);
            char *value=cui_frame_alloc(ui,24);
            yc_snprintf(value,24,"%d%s",*fields[i],i==2 ? "%" : " pt");
            cui_box(ui,.width=CUI_PX(84)) {
                kit_select_field(ui,"value",value) {
                    for (int j=0;j<7;j++) {
                        char *s=cui_frame_alloc(ui,24); yc_snprintf(s,24,"%d%s",values[i][j],i==2 ? "%" : " pt");
                        if (kit_menu_item(ui,s,.checked=*fields[i]==values[i][j])) { *fields[i]=values[i][j]; changed=true; }
                    }
                }
            }
            cui_pop_id(ui);
        }
        if (kit_link(ui,"clear",TR(common_cancel))) { look.frame=false; desk.panel=STYLE_NONE; changed=true; }
    }
    if (changed) { TP.delivered=false; repaint(ui); }
}
static void options(cui_ctx *ui) {
    const char *colors[]={TR(desk_red),TR(desk_yellow),TR(desk_green),TR(desk_blue),TR(desk_white),TR(desk_black)};
    const char *widths[]={"2 px","3 px","5 px","8 px"};
    const int sizes[]={2,3,5,8};
    if (TP.shape==YC_MOSAIC) {
        cui_row(ui,.width=CUI_FIT,.height=CUI_PX(40),.pad_x=8,.gap=6,.radius=UI_RADIUS_ISLAND,
                .align=CUI_ALIGN_CENTER,.bg=ui_c(ui_pal()->popup_bg)) {
            const char *shapes[]={TR(tools_mark),TR(desk_ellipse),TR(desk_brush)};
            const char *effects[]={TR(desk_pixelate),TR(desk_blur),TR(desk_solid)};
            const char *scopes[]={TR(tools_all),TR(desk_only_text)};
            const char *strength[]={TR(desk_weak),TR(desk_medium),TR(desk_strong)};
            kit_segmented_in(ui,"shape",shapes,3,&look.shape,162);
            if (look.shape!=2) kit_segmented_in(ui,"scope",scopes,2,&look.scope,128);
            kit_segmented_in(ui,"effect",effects,3,&look.effect,166);
            if (look.effect==2) {
                cui_box(ui,.width=CUI_PX(94)) {
                    kit_select_field(ui,"color",colors[TP.color]) {
                        for (int i=0;i<YC_INKS;i++) if (kit_menu_item(ui,colors[i],.checked=TP.color==i)) TP.color=i;
                    }
                }
            } else {
                kit_text(ui,TR(desk_strength),.small=true);
                kit_segmented_in(ui,"strength",strength,3,&look.strength,138);
            }
        }
        return;
    }
    cui_row(ui,.width=CUI_FIT,.height=CUI_PX(40),.glass=true,.bg=ui_c(ui_pal()->toolbar),.radius=UI_RADIUS_ISLAND,.align=CUI_ALIGN_CENTER,.pad_x=8,.gap=7) {
        kit_text(ui,yc_tr(titles[TP.shape]),.medium=true);
        if (TP.shape!=YC_BLOCK) {
            cui_box(ui,.width=CUI_PX(85)) {
                kit_select_field(ui,"color",colors[TP.color]) {
                    for (int i=0;i<YC_INKS;i++) if (kit_menu_item(ui,colors[i],.checked=TP.color==i)) TP.color=i;
                }
            }
            if (yc_caption(TP.shape)) {
                const char *styles[]={TR(desk_ink_plain),TR(desk_ink_filled),TR(desk_ink_border)};
                const char *fonts[]={"Helvetica Bold","Helvetica","Menlo","Times"};
                cui_box(ui,.width=CUI_PX(135)) {
                    kit_select_field(ui,"font",fonts[edit.font]) {
                        for (int i=0;i<4;i++) if (kit_menu_item(ui,fonts[i],.checked=i==edit.font)) edit.font=i;
                    }
                }
                if (TP.shape==YC_LABEL) kit_segmented_in(ui,"ink",styles,3,&edit.style,174);
                cui_box(ui,.width=CUI_PX(76)) {
                    char *s=cui_frame_alloc(ui,24);
                    yc_snprintf(s,24,"%d pt",edit.size);
                    kit_select_field(ui,"font-size",s) {
                        const int steps[]={10,12,14,16,18,20,24,28,32,36,48,64,72,96};
                        for (int i=0;i<(int)(sizeof steps/sizeof *steps);i++) {
                            char *title=cui_frame_alloc(ui,24);
                            yc_snprintf(title,24,"%d pt",steps[i]);
                            if (kit_menu_item(ui,title,.checked=steps[i]==edit.size)) edit.size=steps[i];
                        }
                    }
                }
            } else {
                int selected=0;
                for (int i=0;i<4;i++) if (TP.stroke==sizes[i]) selected=i;
                cui_box(ui,.width=CUI_PX(73)) {
                    kit_select_field(ui,"stroke",widths[selected]) {
                        for (int i=0;i<4;i++) if (kit_menu_item(ui,widths[i],.checked=i==selected)) TP.stroke=sizes[i];
                    }
                }
            }
        }
    }
}
/* 框选和标注共用一行，切换工具时不改变位置。窄窗口先省去文字旁的图标。 */
static int full_width(void) { return (yc_tr_locale()==YC_TR_ZH_CN ? 840 : 878)-(TP.frozen ? 0 : 26); }
static float bar_width(cui_ctx *ui,bool *compact) {
    float available=cui_viewport_size(ui).x-(TP.frozen ? 8 : 20);
    float full=full_width();
    *compact=available<full;
    return full-(*compact ? 80 : 0);
}
char *tool_capture_review(cui_app *app) {
    cui_ctx *ui=cui_app_ui(app);
    cui_rect area=TP.frozen ? desk.area : (cui_rect){0};
    if (TP.frozen) {
        /* 只释放选框外的桌面，保留原图、标注、撤销栈和美化预览。 */
        if (desk.texture) cui_image_destroy(ui,desk.texture);
        free(desk.pixels);
        desk.texture=0; desk.pixels=NULL;
        TP.frozen=false;
        TP.file[0]=0;
        cui_request_wakeup(ui,0);
    }
    int width=full_width()+20;
    return yc_tools_capture_review(cui_app_native_window(app),area.x,area.y,area.w,area.h,width);
}

static void divider(cui_ctx *ui) {
    cui_box(ui,.width=CUI_FILL) {}
    cui_box(ui,.width=CUI_PX(1),.height=CUI_PX(17),.bg=ui_c(yc_alpha(ui_pal()->text,0.22f))) {}
    cui_box(ui,.width=CUI_FILL) {}
}
static void mark_controls(cui_ctx *ui,bool enabled,bool keys) {
    const char *icons[]={CUI_ICON_SQUARE,CUI_ICON_SHIELD,CUI_ICON_CIRCLE,CUI_ICON_MINUS,CUI_ICON_ARROW_UP_RIGHT,
                         CUI_ICON_PENCIL,CUI_ICON_BOLD,CUI_ICON_GRID_3X3,CUI_ICON_TYPE,CUI_ICON_CIRCLE_DOT,CUI_ICON_MESSAGE_SQUARE};
    const int order[]={YC_BOX,YC_OVAL,YC_LINE,YC_ARROW,YC_PEN,YC_HIGHLIGHT,YC_LABEL,YC_NUMBER,YC_CALLOUT,YC_MOSAIC,YC_BLOCK};
    if (TP.frozen && kit_icon_button_on(ui,CUI_ICON_MOVE,TR(desk_move),enabled && !doc.count && !edit.typing)) {
        desk.move=true; look.frame=false; desk.panel=STYLE_NONE;
    }
    for (int k=0;k<YC_MARK_TYPES;k++) {
        int i=order[k];
        cui_push_id_int(ui,i);
        cui_box(ui,.radius=6,.bg=i==TP.shape && !desk.move && !look.frame ? ui_c(ui_pal()->selected) : (cui_color){0}) {
            if (kit_icon_button_on(ui,icons[i],yc_tr(titles[i]),enabled)) choose(ui,i);
            if (i==YC_LABEL) desk.textButton=cui_last_id(ui);
            if (i==YC_BOX) desk.boxButton=cui_last_id(ui);
        }
        cui_pop_id(ui);
    }
    cui_box(ui,.radius=6,.bg=desk.panel==STYLE_MARK ? ui_c(ui_pal()->selected) : (cui_color){0}) {
        if (kit_icon_button_on(ui,CUI_ICON_SLIDERS_HORIZONTAL,TR(quick_markup),enabled && !desk.move && !look.frame && TP.shape!=YC_BLOCK))
            desk.panel=desk.panel==STYLE_MARK ? STYLE_NONE : STYLE_MARK;
        desk.styleButton=cui_last_id(ui);
    }
    divider(ui);
    if (kit_icon_button_on(ui,CUI_ICON_UNDO_2,TR(tools_undo),enabled && doc.position>0) ||
        (keys && key(ui,CUI_KEY_Z))) {
        deselect(); yc_step_mark(&doc,false); changed(ui);
    }
    if (kit_icon_button_on(ui,CUI_ICON_REDO_2,TR(desk_redo),enabled && doc.position<doc.end) ||
        (keys && cui_shortcut(ui,CUI_MOD_PRIMARY|CUI_MOD_SHIFT,CUI_KEY_Z))) {
        deselect(); yc_step_mark(&doc,true); changed(ui);
    }
    cui_box(ui,.radius=6,.bg=look.frame ? ui_c(ui_pal()->selected) : (cui_color){0}) {
        if (kit_icon_button_on(ui,CUI_ICON_PALETTE,TR(desk_decorate),enabled)) {
            if (edit.typing) end_text(ui);
            if (!look.frame) { look.frame=true; changed(ui); }
            desk.panel=desk.panel==STYLE_FRAME ? STYLE_NONE : STYLE_FRAME;
        }
        desk.frameButton=cui_last_id(ui);
    }
}
static void style_bar(cui_ctx *ui) {
    cui_row(ui,.width=CUI_FILL,.height=CUI_PX(40),.align=CUI_ALIGN_CENTER,.justify=CUI_JUSTIFY_CENTER) {
        if (desk.panel==STYLE_FRAME) decoration(ui);
        else options(ui);
    }
}
static void toolbar(cui_ctx *ui,cui_app *app,float width,bool compact,bool above) {
    bool enabled=!TP.drawing && !edit.dragging && !TP.waiting && TP.texture;
    if (!TP.frozen) {
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(38),.gap=7,.align=CUI_ALIGN_CENTER) {
            ui_drag_area(ui,"move",CUI_FILL);
            if (TP.w) {
                char *label=cui_frame_alloc(ui,80);
                yc_snprintf(label,80,"%d × %d",TP.originalWidth,original_height());
                kit_text(ui,label,.small=true,.tone=KIT_TONE_MUTED);
            }
            if (kit_icon_button_on(ui,CUI_ICON_EXTERNAL_LINK,TR(tools_reveal),enabled)) export_image(ui,"reveal");
        }
        if (TP.texture) {
            cui_vec2 screen=cui_viewport_size(ui);
            float natural=fminf(screen.x-26,TP.originalWidth)*TP.h/TP.w;
            bool scroll=!look.frame && TP.h>TP.w && natural>screen.y-120;
            cui_scroll(ui,.id="capture-canvas",.width=CUI_FILL,.height=CUI_FILL) {
                cui_box(ui,.dir=CUI_STACK,.width=CUI_FILL,.height=scroll ? CUI_PX(natural) : CUI_FILL) {
                    cui_canvas_result hit=cui_canvas(ui,"image",CUI_FILL,CUI_FILL,image,NULL,0);
                    if (!desk.move && !dropdown_open(ui)) pointer(ui,hit);
                    text_field(ui,image_bounds(hit.rect.w,hit.rect.h));
                }
            }
        }
        else if (!*TP.notice) cui_box(ui,.width=CUI_FILL,.height=CUI_FILL) { kit_text(ui,TR(tools_busy)); }
    }
    if (above && desk.panel!=STYLE_NONE) style_bar(ui);
    if (*TP.notice || TP.waiting) cui_box(ui,.bg=ui_c(ui_pal()->popup_bg),.radius=7,.pad=5) {
        if (!TP.waiting && TP.permissionNotice) tool_permission_help(ui,TP.notice);
        else if (TP.frozen && !TP.waiting && !strcmp(TP.notice,TR(quick_failure))) {
            cui_row(ui,.gap=8,.align=CUI_ALIGN_CENTER) {
                kit_text(ui,TP.notice,.small=true);
                if (kit_link(ui,"redraw",TR(quick_redraw))) { clear_area(ui); TP.notice[0]=0; }
            }
        }
        else kit_text(ui,TP.waiting ? TR(tools_busy) : TP.notice,.tone=KIT_TONE_MUTED,.small=true,.nowrap=true);
    }
    bool keys=enabled && !edit.typing && !dropdown_open(ui) && !cui_wants_keyboard(ui);
    cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER) {
        cui_box(ui,.width=CUI_FILL) {}
        cui_row(ui,.width=CUI_PX(width),.height=CUI_PX(41),.align=CUI_ALIGN_CENTER,.gap=2,
                .bg=ui_c(ui_pal()->popup_bg),.border=1,.border_color=ui_c(ui_pal()->border),.radius=11,.pad_x=6) {
            if (cui_button(ui,TR(tools_copy),.icon=compact ? NULL : CUI_ICON_COPY,.variant=CUI_BUTTON_GHOST,.size=CUI_SIZE_SM,.disabled=!enabled) ||
                (keys && ((edit.selected<0 && key(ui,CUI_KEY_C)) || cui_shortcut(ui,0,CUI_KEY_ENTER)))) export_image(ui,"copy");
            divider(ui);
            mark_controls(ui,enabled,keys);
            if (kit_icon_button_on(ui,CUI_ICON_BOOKMARK,TR(desk_pin_image),enabled)) export_image(ui,"pin");
            if (kit_icon_button_on(ui,CUI_ICON_SAVE,TR(provider_save),enabled) || (keys && key(ui,CUI_KEY_S))) export_image(ui,"save");
            divider(ui);
            if (cui_button(ui,TR(quick_extract),.icon=compact ? NULL : CUI_ICON_TYPE,.variant=CUI_BUTTON_GHOST,.size=CUI_SIZE_SM,.disabled=!enabled)) export_image(ui,"ocr");
            if (cui_button(ui,TR(tools_run),.icon=compact ? NULL : CUI_ICON_GLOBE,.variant=CUI_BUTTON_GHOST,.size=CUI_SIZE_SM,.disabled=!enabled)) export_image(ui,"translate");
            if (cui_button(ui,TR(desk_ask_ai),.icon=compact ? NULL : CUI_ICON_SPARKLES,.variant=CUI_BUTTON_GHOST,.size=CUI_SIZE_SM,.disabled=!enabled || TP.delivered)) export_image(ui,"draft");
            if (kit_icon_button_on(ui,CUI_ICON_ELLIPSIS,TR(common_more),enabled)) {
                const char *menu[]={TP.frozen ? TR(quick_redraw) : NULL,TR(toolbox_scroll)};
                int item=yc_tools_popup(menu,2,-1);
                if (item==0) clear_area(ui);
                if (item==1) { yc_core_send(tool_cmd("scroll",NULL,NULL)); cui_app_quit(app); }
            }
            if (kit_icon_button(ui,CUI_ICON_X,TR(desk_close))) cui_app_quit(app);
        }
        cui_box(ui,.width=CUI_FILL) {}
    }
    if (!above && desk.panel!=STYLE_NONE) style_bar(ui);
    if (!desk.move) apply_style(ui);
}
void tool_capture(cui_ctx *ui,cui_app *app) {
    bool compact;
    float ideal=bar_width(ui,&compact);
    bool popup=dropdown_open(ui);
    if (!popup && TP.texture && !TP.waiting && !TP.drawing && !edit.typing && !edit.dragging && !cui_wants_keyboard(ui)) {
        const cui_key keys[]={CUI_KEY_R,CUI_KEY_B,CUI_KEY_O,CUI_KEY_L,CUI_KEY_A,CUI_KEY_P,CUI_KEY_H,CUI_KEY_M,CUI_KEY_T,CUI_KEY_N,CUI_KEY_C};
        for (int i=0;i<YC_MARK_TYPES;i++) if (cui_shortcut(ui,0,keys[i])) choose(ui,i);
    }
    if (!popup) mark_keys(ui);
    if (TP.frozen) {
        cui_vec2 screen=cui_viewport_size(ui);
        if (!popup) select_area(ui,app,screen);
        cui_box(ui,.dir=CUI_STACK,.width=CUI_FILL,.height=CUI_FILL) {
            cui_canvas_ex(ui,"desktop",CUI_FILL,CUI_FILL,paint_desktop,NULL,0,&(cui_canvas_opts){.no_input=true});
            text_field(ui,desk.area);
            if (TP.texture && !desk.drag && ((!TP.drawing && !edit.dragging) || desk.panel!=STYLE_NONE)) {
                float width=fminf(screen.x-8,ideal);
                float height=43+(*TP.notice || TP.waiting ? 31 : 0);
                float x=clamp(desk.area.x+desk.area.w/2-width/2,screen.x-width-4);
                float y=desk.area.y+desk.area.h+10;
                if (y+height>screen.y-4) y=desk.area.y-height-10;
                if (y<4) y=screen.y-height-8;
                /* 展开时保持主栏原位，靠近屏幕底边时将二级栏放在上方。 */
                bool above=y>=49 && (y<desk.area.y || y+height+45>screen.y-4);
                if (desk.panel!=STYLE_NONE) {
                    height+=45;
                    if (above) y-=45;
                }
                desk.bar=(cui_rect){x,y,width,height};
                cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_top=y,.pad_left=x) {
                    if (width<ideal) {
                        cui_scroll(ui,.id="compact-bar",.width=CUI_PX(width),.height=CUI_PX(height),.horizontal=true,.strip=true) {
                            cui_column(ui,.width=CUI_PX(ideal),.gap=5) { toolbar(ui,app,ideal,compact,above); }
                        }
                    } else cui_column(ui,.width=CUI_PX(width),.gap=5) { toolbar(ui,app,ideal,compact,above); }
                }
            }
        }
        return;
    }
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=10,.pad_bottom=12,.gap=8,.bg=ui_c(ui_pal()->frame_bg)) {
        toolbar(ui,app,ideal,compact,false);
    }
}
