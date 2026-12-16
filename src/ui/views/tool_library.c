/* 原版资料库保留各自的选中、查询、排序和编辑方式。 */
#include "ui/views/toolpanel.h"
#include <math.h>
#include <stdlib.h>
#include <time.h>

void tool_list(void) {
    yc_msg *m=tool_cmd(TP.versions ? "versions" : TP.name,TP.versions ? TP.id : TP.query,TP.scope);
    m->seq=++TP.seq; m->i1=TP.filter; m->i2=TP.page ? TP.offsets[TP.page] : 0;
    m->s4=yc_strdup(TP.category); m->i3=TP.sort;
    yc_core_send(m);
}
static void edit(const char *id,const char *title,const char *body,uint64_t version) {
    if (TP.dirty) { tool_notice(TR(tools_dirty)); return; }
    if (strlen(body)>=sizeof TP.note || strlen(title)>=sizeof TP.title) { tool_notice(TR(core_tools_save)); return; }
    TP.edit=true;
    TP.version=version;
    TP.saveAfter=0;
    TP.delivered=false;
    yc_snprintf(TP.id,sizeof TP.id,"%s",id);
    yc_snprintf(TP.title,sizeof TP.title,"%s",title);
    yc_snprintf(TP.note,sizeof TP.note,"%s",body);
}


static yyjson_val *entries(void) { return yyjson_doc_get_root(TP.entries); }
static yyjson_val *counts(void) { return yyjson_doc_get_root(TP.counts); }
static bool pinned(yyjson_val *v) { return !strcmp(tool_field(v,"pin"),"1"); }
static void act(const char *action,const char *value) { yc_core_send(tool_cmd(action,value,NULL)); }
static bool zh(void) { return yc_tr_locale()==YC_TR_ZH_CN; }
static bool notes(void) { return tool_is("notes"); }
static const char *scope(void) { return *TP.scope ? TP.scope : "all"; }
static cui_color paper(void) { return ui_c(ui_pal()->editor_bg); }
static cui_color canvas(void) { return ui_c(ui_pal()->sidebar_bg); }
static cui_color border(void) { return ui_c(ui_pal()->border); }
static cui_color ink(void) { return ui_c(ui_pal()->text); }
static cui_color sub(void) { return ui_c(ui_pal()->text_muted); }
static cui_color blue(void) { return ui_c(ui_pal()->accent); }
static int kind(const char *name) {
    const char *keys[]={"manual","chat","screenshot","import","command",NULL};
    for (int i=0;keys[i];i++) if (!strcmp(name,keys[i])) return i;
    return 0;
}
static const char *source_name(int n) {
    int names[]={TR_desk_manual,TR_desk_chat,TR_toolbox_ocr,TR_desk_import,TR_desk_command};
    return yc_tr(names[n]);
}
static const char *source_icon(int n) {
    const char *icons[]={CUI_ICON_PENCIL,CUI_ICON_MESSAGE_SQUARE,CUI_ICON_CAMERA,CUI_ICON_DOWNLOAD,CUI_ICON_SPARKLES};
    return icons[n];
}
static cui_color source_color(int n) {
    cui_color colors[]={{45,178,90,255},{60,130,255,255},{15,182,195,255},{248,136,47,255},{194,77,225,255}};
    return colors[n%5];
}
static const char *clip_name(const char *type) {
    if (!strcmp(type,"files")) return TR(desk_clip_files);
    if (!strcmp(type,"image")) return TR(desk_clip_image);
    return TR(desk_clip_text);
}
static const char *scope_label(cui_ctx *ui,const char *s,const char *v) {
    if (!strcmp(s,"pin")) return notes() ? TR(desk_pin) : TR(desk_clip_pin);
    if (!strcmp(s,"recent")) return TR(desk_days);
    if (!strcmp(s,"trash")) return TR(desk_trash);
    if (!strcmp(s,"kind")) return source_name(kind(v));
    if (!strcmp(s,"tag")) {
        char *label=cui_frame_alloc(ui,260);
        yc_snprintf(label,260,"#%s",v); return label;
    }
    if (!strcmp(s,"type")) return clip_name(v);
    return notes() ? TR(desk_all_notes) : TR(tools_all);
}
static int total(const char *scopeName,const char *value) {
    size_t i,n; yyjson_val *v;
    yyjson_arr_foreach(counts(),i,n,v) {
        if (!strcmp(scopeName,tool_field(v,"scope")) && !strcmp(value,tool_field(v,"value")))
            return (int)yyjson_get_sint(yyjson_obj_get(v,"count"));
    }
    return 0;
}
static const char *stamp(cui_ctx *ui,double when,const char *pattern) {
    if (when<1 || !isfinite(when) || when>253402300799.) return "—";
    char *s=cui_frame_alloc(ui,64);
    time_t time=(time_t)when;
    struct tm t;
    if (!localtime_r(&time,&t) || !strftime(s,64,pattern,&t)) return "—";
    return s;
}
static double updated(yyjson_val *v) {
    double t=strtod(tool_field(v,"time"),NULL);
    return notes() && !TP.versions ? t/1e6 : t;
}
static time_t midnight(int days) {
    time_t now=time(NULL);
    struct tm t;
    localtime_r(&now,&t);
    t.tm_hour=t.tm_min=t.tm_sec=0; t.tm_mday+=days; t.tm_isdst=-1;
    return mktime(&t);
}
static void line(cui_ctx *ui,cui_rect r,const char *s,float size,bool bold,cui_color color) {
    if (!s || !*s || r.w<=0) return;
    cui_font f=size>=20 ? CUI_FONT_DISPLAY : bold ? CUI_FONT_MEDIUM : CUI_FONT_BODY;
    char out[1024];
    ui_fit_text(ui,f,size,s,r.w,false,out,sizeof out);
    cui_draw_text(ui,f,size,(cui_vec2){r.x,ui_text_top(ui,f,size,r.y,r.h)},color,out,-1);
}
typedef struct {
    const char *title,*desc,*icon,*info,*caption;
    const ui_clip_image *pic;
    cui_color tone;
    bool active,hover,primary;
    float size;
} label_data;
static void paint_label(cui_ctx *ui,cui_rect r,void *data) {
    label_data *d=data;
    if (d->size) { line(ui,r,d->title,d->size,true,ink()); return; }
    if (d->primary || d->active || d->hover)
        cui_draw_rect(ui,r,CUI_CORNERS(r.h/2),ui_c(d->primary ? ui_pal()->accent_fill : d->active ? ui_pal()->selected : ui_pal()->group_bg));
    cui_color color=d->primary ? (cui_color){255,255,255,255} : d->tone;
    if (d->icon) cui_draw_icon(ui,d->icon,(cui_rect){r.x+8,r.y,20,r.h},15,color);
    float tail=d->info && *d->info ? cui_measure_text(ui,CUI_FONT_BODY,12,d->info,-1).width+10 : 0;
    line(ui,(cui_rect){r.x+35,r.y,r.w-40-tail,r.h},d->title,13,d->active || d->primary,d->primary ? color : ink());
    if (tail>0) line(ui,(cui_rect){r.x+r.w-tail,r.y,tail,r.h},d->info,12,false,d->primary ? color : sub());
}
static void headline(cui_ctx *ui,const char *s,float size,cui_size width) {
    label_data data={.title=cui_frame_strdup(ui,s),.size=size};
    cui_canvas(ui,"heading",width,CUI_PX(size+10),paint_label,&data,sizeof data);
}
static bool nav(cui_ctx *ui,const char *s,const char *title,const char *icon,const char *info,cui_color color,bool selected,bool primary) {
    label_data data={.title=title,.icon=icon,.info=cui_frame_strdup(ui,info),.tone=color,.active=selected,
                     .hover=ui_hovering(ui,s),.primary=primary};
    return ui_painted(ui,s,CUI_FILL,CUI_PX(28),paint_label,&data,sizeof data).clicked;
}
static bool switchable(void) {
    if (TP.dirty || TP.waiting) { tool_notice(TR(tools_dirty)); return false; }
    return true;
}
static void reset_page(void) {
    TP.page=0; TP.edit=TP.versions=TP.removing=TP.delivered=false;
    TP.id[0]=TP.notice[0]=0; TP.mode=0; TP.clip=0;
    tool_list();
}
static void filter_by(const char *s,const char *v) {
    if (!switchable()) return;
    yc_snprintf(TP.scope,sizeof TP.scope,"%s",s);
    yc_snprintf(TP.category,sizeof TP.category,"%s",v);
    TP.filter=!strcmp(s,"trash") || (!notes() && !strcmp(s,"pin"));
    reset_page();
}
void tool_new_note(const char *body,const char *origin) {
    if (!switchable()) return;
    TP.versions=TP.filter=TP.tagEdit=false;
    TP.tags[0]=TP.notice[0]=0; TP.mode=1;
    TP.origin=origin && !strcmp(origin,"ocr") ? 1 : origin && !strcmp(origin,"import") ? 2 : 0;
    edit("","",body ? body : "",0);
    TP.dirty=body && *body;
}
static void side(cui_ctx *ui,float width) {
    cui_column(ui,.width=CUI_PX(width),.height=CUI_FILL,.glass=true,.bg=canvas(),.pad_x=10,.gap=6) {
        cui_row(ui,.height=CUI_PX(46),.width=CUI_FILL) { ui_drag_area(ui,"move",CUI_FILL); }
        if (notes()) {
            if (nav(ui,"new",TR(desk_new),CUI_ICON_SQUARE_PEN,"⌘N",blue(),false,true)) tool_new_note(NULL,NULL);
        } else kit_text(ui,TR(desk_library),.small=true,.tone=KIT_TONE_MUTED,.medium=true);
        cui_scroll(ui,.id="sidebar",.width=CUI_FILL,.height=CUI_FILL,.gap=1) {
            size_t i,n; yyjson_val *v;
            const char *prev="";
            yyjson_arr_foreach(counts(),i,n,v) {
                const char *s=tool_field(v,"scope"),*key=tool_field(v,"value");
                bool group=!strcmp(s,"tag") || !strcmp(s,"kind");
                if (group && strcmp(prev,s)) {
                    cui_gap(ui,12);
                    kit_text(ui,!strcmp(s,"tag") ? TR(desk_tags) : TR(desk_source),.small=true,.tone=KIT_TONE_MUTED);
                    cui_gap(ui,3);
                }
                prev=s;
                const char *icon=!strcmp(s,"all") ? CUI_ICON_INBOX : !strcmp(s,"pin") ? CUI_ICON_BOOKMARK :
                    !strcmp(s,"kind") ? source_icon(kind(key)) : !strcmp(s,"tag") ? CUI_ICON_CIRCLE_DOT :
                    !strcmp(s,"trash") ? CUI_ICON_TRASH_2 : CUI_ICON_CLOCK;
                char count[32];
                yc_snprintf(count,sizeof count,"%lld",(long long)yyjson_get_sint(yyjson_obj_get(v,"count")));
                cui_push_id_int(ui,(int)i);
                if (nav(ui,"scope",scope_label(ui,s,key),icon,count,!strcmp(s,"kind") ? source_color(kind(key)) :
                       !strcmp(s,"tag") ? source_color((int)i) : sub(),!strcmp(scope(),s) && !strcmp(TP.category,key),false)) filter_by(s,key);
                cui_pop_id(ui);
            }
        }
        kit_separator(ui);
        cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER,.height=CUI_PX(36),.gap=4) {
            kit_text(ui,TR(desk_local),.small=true,.tone=KIT_TONE_MUTED,.fill=true);
            kit_dropdown(ui,"import",.icon=CUI_ICON_DOWNLOAD,.tip=TR(desk_import),.width=214) {
                if (notes() && kit_menu_item(ui,TR(desk_import_markdown)) && switchable()) {
                    char *files=yc_tools_pick_documents();
                    if (files) {
                        TP.waiting=true;
                        act("importMarkdown",files);
                        free(files);
                    }
                }
                if (kit_menu_item(ui,TR(desk_import_database)) && switchable()) {
                    char *path=yc_tools_pick("sqlite");
                    if (path) { act("importNotes",path); free(path); }
                }
            }
            kit_dropdown(ui,"export",.icon=CUI_ICON_SHARE_2,.tip=TR(desk_export),.width=214) {
                if (kit_menu_item(ui,TR(desk_export_markdown)) && switchable()) {
                    char *folder=yc_tools_pick(NULL);
                    if (folder) {
                        TP.waiting=true;
                        yc_core_send(tool_cmd("exportNotes",folder,"md"));
                        free(folder);
                    }
                }
            }
            if (kit_icon_button(ui,CUI_ICON_REFRESH_CW,TR(common_refresh)) && switchable()) reset_page();
        }
    }
}

static yyjson_val *picked(void) {
    if (TP.versions || (notes() && TP.edit && !*TP.id)) return NULL;
    yyjson_val *v; size_t i,n;
    yyjson_arr_foreach(entries(),i,n,v) if (!strcmp(TP.id,tool_field(v,"id"))) return v;
    return TP.edit ? NULL : yyjson_arr_get_first(entries());
}
static const char *first_tag(cui_ctx *ui,yyjson_val *v) {
    const char *raw=tool_field(v,"tags");
    yyjson_doc *doc=yyjson_read(raw,strlen(raw),0);
    const char *tag=yyjson_get_str(yyjson_arr_get_first(yyjson_doc_get_root(doc)));
    const char *text=tag ? cui_frame_strdup(ui,tag) : "";
    yyjson_doc_free(doc);
    return text;
}
static void paint_item(cui_ctx *ui,cui_rect r,void *data) {
    label_data *item=data;
    if (item->hover || item->active) kit_glass_band(ui,r,9,item->active ? ui_pal()->selected : ui_pal()->sidebar_bg,item->active);
    float x=r.x+9,y=r.y+6;
    if (notes()) {
        cui_color tint=item->tone; tint.a=38;
        cui_rect badge={x,y+1,22,22};
        cui_draw_rect(ui,badge,CUI_CORNERS(6),tint);
        cui_draw_icon(ui,item->icon,badge,14,item->tone);
        x+=31;
    }
    float end=r.x+r.w-9;
    float info=cui_measure_text(ui,CUI_FONT_BODY,11,item->info,-1).width;
    line(ui,(cui_rect){x,y,end-x-info-7,20},item->title,13,true,ink());
    line(ui,(cui_rect){end-info-2,y,info+3,19},item->info,11,false,sub());
    const char *s=item->desc;
    for (int j=0;j<2 && *s;j++) {
        char text[512];
        ui_fit_text(ui,CUI_FONT_BODY,12,s,end-x,false,text,sizeof text);
        line(ui,(cui_rect){x,y+21+16*j,end-x,16},text,12,false,sub());
        size_t k=0;
        while (text[k] && text[k]==s[k]) k++;
        while (k && (s[k]&0xc0)==0x80) k--;
        if (!k) break;
        s+=k;
    }
}
static void page_buttons(cui_ctx *ui) {
    if (!TP.page && !TP.more) return;
    cui_row(ui,.gap=6) {
        if (TP.page && kit_link(ui,"prev",TR(tools_previous))) { TP.page--; tool_list(); }
        if (TP.more && kit_link(ui,"more",TR(tools_next))) {
            int *offsets=realloc(TP.offsets,(TP.page+2)*sizeof(int));
            if (offsets) {
                TP.offsets=offsets;
                offsets[0]=0;
                offsets[TP.page+1]=offsets[TP.page]+(int)yyjson_arr_size(entries());
                TP.page++; tool_list();
            }
        }
    }
}
static void search(cui_ctx *ui,const char *placeholder) {
    bool focus=cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_F);
    if (kit_input(ui,"query",TP.query,sizeof TP.query,.framed=true,.autofocus=focus,.placeholder=placeholder)&CUI_CHANGED) {
        if (switchable()) reset_page();
    }
}
static void order(cui_ctx *ui) {
    const char *items[]={TR(desk_latest),TR(desk_created_sort),TR(desk_alphabet)};
    cui_box(ui,.width=CUI_PX(96)) {
        kit_select_field(ui,"sort",items[TP.sort]) {
            for (int i=0;i<3;i++) if (kit_menu_item(ui,items[i],.checked=i==TP.sort) && switchable()) { TP.sort=i; reset_page(); }
        }
    }
}
static void index_list(cui_ctx *ui,float width) {
    cui_column(ui,.width=CUI_PX(width),.height=CUI_FILL,.glass=true,.bg=paper(),.pad_x=9,.gap=7,.pad_bottom=8) {
        if (notes()) {
            cui_row(ui,.width=CUI_FILL,.height=CUI_PX(46),.align=CUI_ALIGN_CENTER,.pad_x=6,.gap=6) {
                headline(ui,scope_label(ui,scope(),TP.category),15,CUI_PX(115));
                char *number=cui_frame_alloc(ui,32);
                yc_snprintf(number,32,zh() ? "%d 条" : "%d",total(scope(),TP.category));
                kit_text(ui,number,.tone=KIT_TONE_MUTED,.small=true);
                ui_drag_area(ui,"move-list",CUI_FILL);
                order(ui);
            }
            search(ui,TR(desk_note_search));
        }
        cui_scroll(ui,.id="items",.width=CUI_FILL,.height=CUI_FILL,.gap=3) {
            yyjson_val *current=picked(),*v;
            size_t i,n;
            int last=-1;
            yyjson_arr_foreach(entries(),i,n,v) {
                cui_push_id_int(ui,(int)i);
                double t=updated(v);
                int group=notes() && pinned(v) ? TR_desk_pin : t>=midnight(0) ? TR_desk_today : t>=midnight(-1) ?
                    TR_desk_yesterday : t>=midnight(-6) ? TR_desk_week : TR_desk_earlier;
                if (!TP.sort && group!=last) {
                    cui_gap(ui,7);
                    cui_row(ui,.pad_x=8) { kit_text(ui,yc_tr(group),.small=true,.tone=KIT_TONE_MUTED,.medium=true); }
                    last=group;
                }
                const char *title=tool_field(v,"title"), *desc=tool_field(v,"body");
                int k=kind(tool_field(v,"kind"));
                char *flat=cui_frame_alloc(ui,520);
                yc_snprintf(flat,520,"%s",desc);
                for (char *p=flat;*p;p++) if (*p=='\n' || *p=='\r' || *p=='\t') *p=' ';
                const char *info=stamp(ui,t,t>=midnight(0) ? "%H:%M" : "%m/%d");
                label_data row={.title=title,.desc=flat,.icon=source_icon(k),.info=info,
                    .tone=source_color(k),.active=current==v,.hover=ui_hovering(ui,"item")};
                const char *tag=notes() ? first_tag(ui,v) : "";
                cui_canvas_result hit=ui_painted(ui,"item",CUI_FILL,CUI_PX(65),paint_item,&row,sizeof row);
                if (*tag) cui_row(ui,.pad_left=40,.width=CUI_FILL) { kit_badge(ui,tag,CUI_ICON_TAG); }
                if (hit.clicked && switchable()) {
                    yc_snprintf(TP.id,sizeof TP.id,"%s",tool_field(v,"id"));
                    TP.mode=0; TP.edit=TP.removing=TP.delivered=TP.tagEdit=false; TP.notice[0]=0;
                }
                cui_pop_id(ui);
            }
            if (!yyjson_arr_size(entries())) kit_text(ui,TR(tools_empty),.tone=KIT_TONE_MUTED,.fill=true,.center=true);
            page_buttons(ui);
        }
    }
}

static void load_note(yyjson_val *v) {
    if (!v || TP.edit) return;
    edit(tool_field(v,"id"),tool_field(v,"title"),tool_field(v,"body"),strtoull(tool_field(v,"time"),NULL,10));
    TP.origin=0;
    TP.tags[0]=0;
    const char *raw=tool_field(v,"tags");
    yyjson_doc *doc=yyjson_read(raw,strlen(raw),0);
    yyjson_val *a=yyjson_doc_get_root(doc),*item;
    size_t i,n;
    yyjson_arr_foreach(a,i,n,item) {
        const char *s=yyjson_get_str(item);
        if (!s) continue;
        size_t pos=strlen(TP.tags);
        yc_snprintf(TP.tags+pos,sizeof TP.tags-pos,"%s%s",pos ? ", " : "",s);
    }
    yyjson_doc_free(doc);
    TP.tagEdit=false;
}
static void note_changed(cui_ctx *ui) {
    TP.dirty=true;
    TP.saveAfter=yc_now()+.60;
    cui_request_wakeup(ui,.60f);
}
void tool_save_note(bool automatic) {
    if (TP.waiting || !TP.edit || !*TP.note) return;
    if (!TP.dirty && *TP.id) { TP.edit=false; TP.mode=0; return; }
    TP.saveAfter=0;
    TP.autosaving=automatic;
    TP.dirty=false;
    yc_msg *m=tool_cmd("saveNote",TP.note,TP.title);
    m->ver=TP.version; m->s4=yc_strdup(TP.id); m->i1=TP.origin;
    if (TP.tagEdit) {
        yyjson_mut_doc *doc=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *a=yyjson_mut_arr(doc);
        yyjson_mut_doc_set_root(doc,a);
        char *buf=yc_strdup(TP.tags),*s=buf,*token;
        while ((token=strsep(&s,","))) {
            token+=strspn(token," #\t");
            size_t n=strlen(token);
            while (n && token[n-1]==' ') token[--n]=0;
            if (n) yyjson_mut_arr_add_strcpy(doc,a,token);
        }
        m->blob=yyjson_mut_write(doc,0,&m->nblob);
        yyjson_mut_doc_free(doc); free(buf);
    }
    TP.waiting=true;
    yc_core_send(m);
}
static void revisions(cui_ctx *ui) {
    cui_row(ui,.height=CUI_PX(46),.align=CUI_ALIGN_CENTER) {
        kit_text(ui,TR(tools_versions),.medium=true);
        ui_drag_area(ui,"revs",CUI_FILL);
        if (kit_button(ui,"back",TR(common_cancel),KIT_BUTTON_NEUTRAL,true)) {
            TP.versions=false; TP.page=0; tool_list();
        }
    }
    cui_scroll(ui,.id="revision-list",.width=CUI_FILL,.height=CUI_FILL,.gap=14) {
        size_t i,n; yyjson_val *v;
        yyjson_arr_foreach(entries(),i,n,v) {
            cui_push_id_int(ui,(int)i);
            const char *title=tool_field(v,"title"),*body=tool_field(v,"body");
            cui_row(ui,.width=CUI_FILL,.gap=6,.align=CUI_ALIGN_CENTER) {
                kit_text(ui,title,.fill=true,.medium=true);
                kit_text(ui,stamp(ui,updated(v),"%Y-%m-%d %H:%M"),.tone=KIT_TONE_MUTED);
                if (kit_button(ui,"use",TR(tools_use),KIT_BUTTON_TINTED,strlen(body)<sizeof TP.note && strlen(title)<sizeof TP.title)) {
                    yc_snprintf(TP.note,sizeof TP.note,"%s",body);
                    yc_snprintf(TP.title,sizeof TP.title,"%s",title);
                    TP.dirty=true; TP.versions=false; TP.mode=1; TP.page=0; tool_list();
                }
            }
            cui_markdown(ui,"revision",body,.length=(int)strlen(body));
            kit_separator(ui);
            cui_pop_id(ui);
        }
        if (!yyjson_arr_size(entries())) kit_text(ui,TR(tools_empty),.tone=KIT_TONE_MUTED);
        page_buttons(ui);
    }
}

static void note_body(cui_ctx *ui,const char *body,bool outline) {
    cui_markdown_block blocks[256];
    int count=0;
    cui_scroll(ui,.id="markdown",.width=CUI_FILL,.height=CUI_FILL,.pad=3) {
        cui_markdown_result r=cui_markdown(ui,"text",body,.size=15,.color=ink());
        if (r.task_offset>=0 && !TP.filter && *TP.id && !TP.waiting && !TP.edit) {
            load_note(picked());
            if (TP.edit && cui_markdown_apply_task(TP.note,&r)) { TP.dirty=true; tool_save_note(false); }
        }
        if (outline) count=cui_markdown_blocks(ui,"text",blocks,256);
    }
    if (outline && count) {
        cui_column(ui,.width=CUI_PX(124),.height=CUI_FILL,.gap=5) {
            kit_text(ui,TR(desk_outline),.small=true,.tone=KIT_TONE_MUTED,.medium=true);
            size_t length=strlen(body);
            cui_scroll(ui,.id="outline",.width=CUI_FILL,.height=CUI_FILL,.gap=4) {
                for (int i=0;i<count;i++) {
                    if ((size_t)blocks[i].offset>=length) continue;
                    const char *p=body+blocks[i].offset;
                    size_t n=strspn(p,"#");
                    if (!n || p[n]!=' ') continue;
                    p+=n+1;
                    char *title=cui_frame_alloc(ui,128);
                    yc_snprintf(title,128,"%.*s",(int)strcspn(p,"\r\n"),p);
                    char *shortTitle=cui_frame_alloc(ui,128);
                    ui_fit_text(ui,CUI_FONT_BODY,13,title,107,false,shortTitle,128);
                    cui_push_id_int(ui,i);
                    if (kit_link(ui,"go",shortTitle)) cui_scroll_to(ui,"markdown",blocks[i].y);
                    cui_pop_id(ui);
                }
            }
            int chars=0;
            for (const char *p=body;*p;p++) if ((*p&0xc0)!=0x80) chars++;
            char *lengthLabel=cui_frame_alloc(ui,64);
            yc_snprintf(lengthLabel,64,zh() ? "%d 字" : "%d characters",chars);
            kit_text(ui,lengthLabel,.small=true,.tone=KIT_TONE_MUTED);
        }
    }
}
static void note_detail(cui_ctx *ui) {
    yyjson_val *v=picked();
    bool trash=TP.filter && !TP.edit;
    const char *id=tool_field(v,"id"),*source=tool_field(v,"source"),*model=tool_field(v,"model");
    int type=v ? kind(tool_field(v,"kind")) : TP.origin==1 ? 2 : TP.origin==2 ? 3 : 0;
    cui_row(ui,.width=CUI_FILL,.height=CUI_PX(46),.align=CUI_ALIGN_CENTER,.gap=5) {
        kit_badge(ui,source_name(type),source_icon(type));
        ui_drag_area(ui,"move-detail",CUI_FILL);
        if (!trash && (v || TP.edit)) {
            int mode=TP.mode;
            const char *labels[]={TR(desk_read),TR(desk_edit),TR(desk_split)};
            if (kit_segmented_in(ui,"mode",labels,3,&mode,154) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_E)) {
                if (mode==TP.mode) mode=TP.mode ? 0 : 1;
                if (mode) load_note(v);
                if (TP.edit || !mode) TP.mode=mode;
            }
            if (v && kit_icon_button_on(ui,CUI_ICON_BOOKMARK,TR(tools_toggle_pin),!TP.dirty && !TP.waiting)) act("pinNote",id);
            if (v && kit_icon_button_on(ui,CUI_ICON_HISTORY,TR(tools_versions),!TP.dirty && !TP.waiting)) {
                load_note(v); TP.versions=true; TP.page=0; tool_list();
            }
        }
        if (kit_icon_button_on(ui,CUI_ICON_SHARE_2,TR(desk_export),v || TP.edit) || ((v || TP.edit) && cui_shortcut(ui,CUI_MOD_PRIMARY|CUI_MOD_SHIFT,CUI_KEY_E))) {
            const char *title=TP.edit ? TP.title : tool_field(v,"title");
            if (!yc_tools_export(*title ? title : TR(desk_untitled),TP.edit ? TP.note : tool_field(v,"body"))) tool_notice(TR(desk_write_error));
        }
    }
    if (!v && !TP.edit) {
        cui_box(ui,.height=CUI_FILL) {}
        kit_text(ui,TR(tools_empty),.fill=true,.center=true,.tone=KIT_TONE_MUTED);
        cui_box(ui,.height=CUI_FILL) {}
        return;
    }
    const char *body=TP.edit ? TP.note : tool_field(v,"body");
    const char *title=TP.edit ? TP.title : tool_field(v,"title");
    if (TP.mode && TP.edit) {
        if (kit_input(ui,"title",TP.title,sizeof TP.title,.height=34,.placeholder=TR(tools_note_title),
                      .autofocus=!*TP.id && !TP.dirty,.disabled=TP.waiting && !TP.autosaving)&CUI_CHANGED) note_changed(ui);
    } else headline(ui,*title ? title : TR(desk_untitled),25,CUI_FILL);
    cui_row(ui,.width=CUI_FILL,.gap=10,.align=CUI_ALIGN_CENTER) {
        kit_text(ui,TR(desk_source),.tone=KIT_TONE_MUTED,.small=true);
        kit_badge(ui,source_name(type),source_icon(type));
        if (*source) kit_text(ui,source,.small=true,.tone=KIT_TONE_MUTED);
        if (*model) kit_text(ui,model,.small=true,.tone=KIT_TONE_MUTED);
        if (pinned(v)) kit_badge(ui,TR(desk_pin),CUI_ICON_BOOKMARK);
    }
    if (v) cui_row(ui,.width=CUI_FILL,.gap=8,.align=CUI_ALIGN_CENTER) {
        kit_text(ui,TR(desk_time),.tone=KIT_TONE_MUTED,.small=true);
        kit_text(ui,TR(desk_created),.small=true);
        kit_text(ui,stamp(ui,atof(tool_field(v,"created")),"%Y-%m-%d %H:%M"),.small=true);
        kit_text(ui,TR(desk_updated),.small=true);
        kit_text(ui,stamp(ui,updated(v),"%Y-%m-%d %H:%M"),.small=true);
        const char *original=tool_field(v,"original");
        if (!trash && *original && !TP.dirty && !TP.waiting && strcmp(original,body) && strlen(original)<sizeof TP.note &&
            kit_link(ui,"restore",TR(desk_note_original))) {
            load_note(v); yc_snprintf(TP.note,sizeof TP.note,"%s",original);
            TP.dirty=true; TP.mode=1;
        }
    }
    cui_row(ui,.width=CUI_FILL,.gap=9,.align=CUI_ALIGN_CENTER) {
        kit_text(ui,TR(desk_tags),.tone=KIT_TONE_MUTED,.small=true);
        if (TP.mode && TP.edit) {
            if (kit_input(ui,"tags",TP.tags,sizeof TP.tags,.placeholder=TR(desk_tag_hint),.disabled=TP.waiting && !TP.autosaving)&CUI_CHANGED) {
                TP.tagEdit=true; note_changed(ui);
            }
        } else {
            const char *raw=tool_field(v,"tags");
            yyjson_doc *doc=yyjson_read(raw,strlen(raw),0);
            yyjson_val *tag; size_t i,n;
            yyjson_arr_foreach(yyjson_doc_get_root(doc),i,n,tag) {
                if (i<4 && yyjson_is_str(tag)) kit_badge(ui,cui_frame_strdup(ui,yyjson_get_str(tag)),CUI_ICON_TAG);
            }
            yyjson_doc_free(doc);
            if (!trash && kit_icon_button(ui,CUI_ICON_PLUS,TR(desk_tags))) { load_note(v); TP.mode=1; }
        }
    }
    const char *input=tool_field(v,"input");
    if (*input && !TP.mode) cui_column(ui,.width=CUI_FILL,.bg=canvas(),.pad=10,.radius=10,.gap=3) {
        kit_text(ui,TR(desk_question),.small=true,.tone=KIT_TONE_MUTED);
        kit_text(ui,input,.fill=true,.nowrap=true);
    }
    kit_separator(ui);
    cui_row(ui,.width=CUI_FILL,.height=CUI_FILL,.gap=14) {
        if (TP.mode && TP.edit) cui_box(ui,.width=CUI_FILL,.height=CUI_FILL) {
            if (kit_textarea(ui,"body",TP.note,sizeof TP.note,.framed=true,.height=fmaxf(138,cui_viewport_size(ui).y-295),
                .disabled=TP.waiting && !TP.autosaving,.placeholder=TR(tools_note_body))&CUI_CHANGED) { note_changed(ui); TP.delivered=false; }
        }
        if (TP.mode!=1 || !TP.edit) note_body(ui,body,!TP.mode && cui_viewport_size(ui).x>1140 && strstr(body,"# "));
    }
    if (*TP.notice) kit_text(ui,TP.notice,.small=true,.tone=KIT_TONE_MUTED,.fill=true);
    cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER) {
        cui_box(ui,.width=CUI_FILL) {}
        cui_row(ui,.bg=paper(),.border=1,.border_color=border(),.radius=10,.pad=5,.gap=4,.align=CUI_ALIGN_CENTER) {
            if (kit_button(ui,"copy",TR(tools_copy),KIT_BUTTON_GHOST,*body)) { yc_tools_copy(body); tool_notice(TR(common_copied)); }
            if (kit_button(ui,"rich",TR(desk_rich),KIT_BUTTON_GHOST,*body) || cui_shortcut(ui,CUI_MOD_PRIMARY|CUI_MOD_SHIFT,CUI_KEY_C)) {
                yc_tools_copy_rich(body); tool_notice(TR(common_copied));
            }
            if (kit_button(ui,"ask",TR(desk_ask),KIT_BUTTON_GHOST,*body && !TP.delivered)) tool_draft(body,NULL);
            if (trash) {
                if (kit_button(ui,"restore",TR(toolbox_restore),KIT_BUTTON_TINTED,true)) act("restoreNote",id);
            } else if (TP.edit && (TP.mode || TP.dirty || !v)) {
                if (kit_button(ui,"cancel",TP.dirty ? TR(common_discard) : TR(common_cancel),KIT_BUTTON_GHOST,!TP.waiting)) {
                    TP.edit=TP.dirty=false; TP.mode=0; tool_list();
                }
                if (kit_button(ui,"save",TR(provider_save),KIT_BUTTON_PRIMARY,*TP.note && !TP.waiting) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_S)) tool_save_note(false);
            } else {
                if (kit_button(ui,"edit",TR(desk_edit),KIT_BUTTON_GHOST,true)) { load_note(v); TP.mode=1; }
                if (kit_icon_button(ui,CUI_ICON_TRASH_2,TR(tools_remove))) { TP.edit=false; act("trashNote",id); }
            }
        }
    }
}
static void notebook(cui_ctx *ui) {
    if (TP.dirty && TP.edit && TP.saveAfter>0 && !TP.waiting && *TP.note) {
        double delay=TP.saveAfter-yc_now();
        if (delay<=0) tool_save_note(true);
        else cui_request_wakeup(ui,(float)delay);
    }
    if (cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_N)) tool_new_note(NULL,NULL);
    bool narrow=cui_viewport_size(ui).x<1120;
    cui_row(ui,.width=CUI_FILL,.height=CUI_FILL,.gap=1,.bg=border()) {
        side(ui,narrow ? 184 : 232);
        index_list(ui,narrow ? 268 : 320);
        cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.bg=paper(),.pad_x=narrow ? 13 : 30,.pad_bottom=16,.gap=8) {
            if (TP.versions) revisions(ui); else note_detail(ui);
        }
    }
}

static const char *clip_description(cui_ctx *ui,yyjson_val *v,bool paths) {
    const char *raw=tool_field(v,"body");
    if (strcmp(tool_field(v,"tags"),"files")) return raw;
    yyjson_doc *doc=yyjson_read(raw,strlen(raw),0);
    yyjson_val *item; size_t i,n;
    yc_buf buf={0};
    yyjson_arr_foreach(yyjson_doc_get_root(doc),i,n,item) {
        const char *path=yyjson_get_str(item);
        if (!path) continue;
        if (buf.len) yc_buf_puts(&buf,"\n");
        yc_buf_puts(&buf,paths ? path : yc_basename(path));
    }
    const char *value=cui_frame_strdup(ui,buf.p ? buf.p : "");
    yyjson_doc_free(doc);
    yc_buf_free(&buf);
    return value;
}
static void clip_finish(bool copied,bool paste) {
    if (!copied) tool_notice(TR(desk_clip_failed));
    else if (!paste) tool_notice(TR(common_copied));
    else if (!TP.canInsert || !yc_tools_paste()) tool_notice(TR(desk_clip_unavailable));
    else TP.visible=TP.canInsert=false;
}
static void clip_action(yyjson_val *v,bool paste) {
    const char *type=tool_field(v,"tags");
    bool copied=!strcmp(type,"files") ? yc_tools_copy_files(tool_field(v,"files")) :
        !strcmp(type,"image") ? yc_tools_copy_image(tool_field(v,"image")) : yc_tools_copy(tool_field(v,"body"));
    clip_finish(copied,paste);
}
static void draw_thumbnail(cui_ctx *ui,cui_rect r,void *data) {
    const ui_clip_image *pic=data;
    if (!pic->texture) return;
    float f=fminf(r.w/pic->w,r.h/pic->h);
    float w=pic->w*f,h=pic->h*f;
    cui_draw_image(ui,pic->texture,(cui_rect){r.x+(r.w-w)/2,r.y+(r.h-h)/2,w,h},(cui_rect){0,0,1,1},CUI_CORNERS(6),(cui_color){255,255,255,255});
}
static void paint_clip(cui_ctx *ui,cui_rect r,void *data) {
    label_data *item=data;
    cui_draw_rect_border(ui,r,CUI_CORNERS(13),paper(),item->active ? blue() : border(),item->active ? 2 : 1);
    cui_rect top={r.x+2,r.y+2,r.w-4,48};
    cui_draw_rect(ui,top,CUI_CORNERS(11),item->tone);
    cui_draw_rect(ui,(cui_rect){top.x,top.y+23,top.w,25},CUI_CORNERS(0),item->tone);
    cui_color white={255,255,255,255};
    line(ui,(cui_rect){r.x+13,r.y+6,r.w-50,19},item->title,13,true,white);
    line(ui,(cui_rect){r.x+13,r.y+24,r.w-52,19},item->info,11,false,white);
    cui_rect badge={r.x+r.w-40,r.y+9,30,30};
    cui_draw_rect(ui,badge,CUI_CORNERS(7),white);
    cui_draw_icon(ui,item->icon,badge,18,item->tone);
    if (item->caption) {
        cui_draw_line(ui,(cui_vec2){r.x+4,r.y+r.h-27},(cui_vec2){r.x+r.w-4,r.y+r.h-27},1,border());
        float width=cui_measure_text(ui,CUI_FONT_BODY,11,item->caption,-1).width;
        float x=fmaxf(10,(r.w-width)/2);
        line(ui,(cui_rect){r.x+x,r.y+r.h-26,r.w-x-8,24},item->caption,11,false,sub());
    }
    if (item->pic && item->pic->texture) {
        draw_thumbnail(ui,(cui_rect){r.x+7,r.y+55,r.w-14,r.h-88},(void *)item->pic);
        return;
    }
    const char *s=item->desc;
    float y=r.y+60;
    while (*s && y<r.y+r.h-45) {
        size_t length=strcspn(s,"\n");
        char piece[520],fitted[520];
        yc_snprintf(piece,sizeof piece,"%.*s",(int)length,s);
        ui_fit_text(ui,CUI_FONT_BODY,13,piece,r.w-28,false,fitted,sizeof fitted);
        size_t consumed=0;
        while (fitted[consumed] && fitted[consumed]==s[consumed]) consumed++;
        while (consumed && (s[consumed]&0xc0)==0x80) consumed--;
        if (!consumed && length) break;
        cui_draw_text(ui,CUI_FONT_BODY,13,(cui_vec2){r.x+14,y},ink(),s,(int)consumed);
        s+=consumed;
        if (*s=='\n') s++;
        y+=19;
    }
}
static struct {
    bool active,uniform,overlap;
    char files[12][4096];
    int n,arrangement,gap,cols;
} join={.gap=2,.uniform=true,.overlap=true};
static int tile_index(const char *path) {
    for (int i=0;i<join.n;i++) if (!strcmp(join.files[i],path)) return i;
    return -1;
}
static void select_tile(yyjson_val *v) {
    const char *path=tool_field(v,"image");
    if (!*path || strlen(path)>=sizeof join.files[0]) return;
    int i=tile_index(path);
    if (i>=0) {
        join.n--;
        if (i<join.n) memmove(join.files[i],join.files[i+1],(size_t)(join.n-i)*sizeof join.files[0]);
    } else if (join.n<12) strcpy(join.files[join.n++],path);
}
static void join_bar(cui_ctx *ui) {
    const int gaps[]={0,8,16,32,64};
    const char *arrange[]={TR(desk_join_vertical),TR(desk_join_horizontal),TR(desk_join_grid)};
    const char *padding[]={TR(desk_seamless),"8 px","16 px","32 px","64 px"};
    cui_row(ui,.width=CUI_FILL,.gap=7,.align=CUI_ALIGN_CENTER) {
        char *s=cui_frame_alloc(ui,96);
        yc_snprintf(s,96,"%s   %d / 12",TR(desk_join),join.n);
        kit_text(ui,s,.medium=true);
        kit_segmented_in(ui,"direction",arrange,3,&join.arrangement,174);
        if (join.arrangement==2) cui_box(ui,.width=CUI_PX(66)) {
            const char *cols[]={"2","3","4","5","6"};
            kit_select_field(ui,"columns",cols[join.cols]) {
                for (int i=0;i<5;i++) if (kit_menu_item(ui,cols[i],.checked=join.cols==i)) join.cols=i;
            }
        }
        cui_box(ui,.width=CUI_PX(99)) {
            kit_select_field(ui,"gaps",padding[join.gap]) {
                for (int i=0;i<5;i++) if (kit_menu_item(ui,padding[i],.checked=join.gap==i)) join.gap=i;
            }
        }
        if (kit_switch(ui,"uniform",join.uniform)) join.uniform=!join.uniform;
        kit_text(ui,TR(desk_join_size),.small=true);
        if (!join.gap && !join.arrangement) {
            if (kit_switch(ui,"overlap",join.overlap)) join.overlap=!join.overlap;
            kit_text(ui,TR(desk_join_cut),.small=true);
        }
        cui_box(ui,.width=CUI_FILL) {}
        if (kit_link(ui,"cancel",TR(common_cancel))) { join.active=false; join.n=0; }
        if (kit_button(ui,"stitch",TR(desk_edit),KIT_BUTTON_PRIMARY,join.n>=2)) {
            yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
            yyjson_mut_val *paths=yyjson_mut_arr(d);
            yyjson_mut_doc_set_root(d,paths);
            for (int i=0;i<join.n;i++) yyjson_mut_arr_add_str(d,paths,join.files[i]);
            yc_msg *m=tool_cmd("stitch",NULL,join.uniform ? NULL : "original");
            m->s2=yyjson_mut_write(d,0,NULL);
            m->i1=join.arrangement; m->i2=gaps[join.gap]; m->i3=join.cols+2;
            if (join.overlap) m->s4=yc_strdup("overlap");
            yyjson_mut_doc_free(d);
            yc_core_send(m);
            join.active=false; join.n=0;
        }
    }
}
static void edit_clip(cui_ctx *ui) {
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.gap=6) {
        kit_text(ui,TR(desk_edit_paste),.medium=true);
        kit_textarea(ui,"plain",TP.note,sizeof TP.note,.height=fmaxf(95,cui_viewport_size(ui).y-120),.framed=true,.autofocus=true);
        cui_row(ui,.align=CUI_ALIGN_CENTER,.gap=6) {
            cui_box(ui,.width=CUI_FILL) {}
            if (kit_link(ui,"cancel",TR(common_cancel))) TP.edit=false;
            if (kit_button(ui,"copy",TR(tools_copy),KIT_BUTTON_NEUTRAL,*TP.note)) {
                clip_finish(yc_tools_copy(TP.note),false); TP.edit=false;
            }
            if (kit_button(ui,"paste",TR(tools_paste),KIT_BUTTON_PRIMARY,*TP.note) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_ENTER)) {
                clip_finish(yc_tools_copy(TP.note),true);
                TP.edit=false;
            }
        }
    }
}
bool tool_clip_escape(void) {
    if (TP.edit) TP.edit=false;
    else if (TP.preview) TP.preview=false;
    else if (join.active) { join.active=false; join.n=0; }
    else if (*TP.query) { TP.query[0]=0; reset_page(); }
    else return false;
    return true;
}
static bool pick_clip(cui_ctx *ui,yyjson_val *v,size_t i,bool clicked) {
    bool quick=i<9 && cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_1+(int)i);
    if (!clicked && !quick) return false;
    TP.clip=(int)i;
    /* 搜索或刷新可能改变排列，双击要认同一条记录。拼图仍按单击逐张选取。 */
    if (join.active) select_tile(v);
    else if (quick || TP.paste || ui_double_click(ui,tool_field(v,"id"))) clip_action(v,true);
    return true;
}
static void clips(cui_ctx *ui) {
    static char snippet[201],snippet_id[80],alias[161];
    const char *types[]={"text","image","files"};
    int count=(int)yyjson_arr_size(entries());
    if (TP.clip>=count) TP.clip=0;
    if (TP.edit) { edit_clip(ui); return; }

    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.glass=true,.bg=canvas(),.pad_x=16,.gap=7) {
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(51),.align=CUI_ALIGN_CENTER,.gap=6) {
            cui_gap(ui,70);
            cui_box(ui,.width=CUI_PX(cui_viewport_size(ui).x>930 ? 220 : 150)) { search(ui,TR(desk_clips_search)); }
            char *history=cui_frame_alloc(ui,96);
            yc_snprintf(history,96,"%s  %d",TR(toolbox_clipboard),total("all",""));
            if (kit_button(ui,"all",history,!strcmp(scope(),"all") ? KIT_BUTTON_NEUTRAL : KIT_BUTTON_GHOST,true)) filter_by("all","");
            if (kit_button(ui,"pinned",TR(desk_clip_pin),TP.filter ? KIT_BUTTON_NEUTRAL : KIT_BUTTON_GHOST,true)) filter_by("pin","");
            if (kit_button(ui,"snippets",TR(desk_snippets),!strcmp(scope(),"snippets") ? KIT_BUTTON_NEUTRAL : KIT_BUTTON_GHOST,true)) filter_by("snippets","");
            for (int i=0;i<3;i++) if (total("type",types[i]) && cui_viewport_size(ui).x>995) {
                if (kit_button(ui,types[i],clip_name(types[i]),!strcmp(TP.category,types[i]) ? KIT_BUTTON_TINTED : KIT_BUTTON_GHOST,true)) filter_by("type",types[i]);
            }
            if (cui_viewport_size(ui).x>770) cui_box(ui,.width=CUI_PX(155)) {
                kit_select_field(ui,"app",!strcmp(scope(),"app") ? TP.category : TR(desk_clip_app)) {
                    if (kit_menu_item(ui,TR(tools_all),.checked=strcmp(scope(),"app")!=0)) filter_by("all","");
                    size_t k,n; yyjson_val *a;
                    yyjson_arr_foreach(counts(),k,n,a) if (!strcmp(tool_field(a,"scope"),"app")) {
                        const char *bundle=tool_field(a,"value");
                        if (kit_menu_item(ui,bundle,.checked=!strcmp(TP.category,bundle))) filter_by("app",bundle);
                    }
                }
            }
            ui_drag_area(ui,"clip-move",CUI_FILL);
            if (kit_icon_button(ui,TP.clipList ? CUI_ICON_GRID_3X3 : CUI_ICON_LIST,TP.clipList ? TR(desk_clip_shelf) : TR(desk_clip_list))) {
                yc_msg *change=tool_cmd("clipView",NULL,NULL); change->i1=!TP.clipList; yc_core_send(change);
            }
            if (kit_icon_button(ui,TP.clipPaused ? CUI_ICON_PLAY : CUI_ICON_PAUSE,TP.clipPaused ? TR(desk_clip_continue) : TR(desk_clip_pause)) || cui_shortcut(ui,CUI_MOD_PRIMARY|CUI_MOD_SHIFT,CUI_KEY_P)) {
                yc_msg *change=tool_cmd("clipPause",NULL,NULL); change->i1=!TP.clipPaused; yc_core_send(change);
            }
            if (kit_icon_button(ui,CUI_ICON_REFRESH_CW,TR(common_refresh))) tool_list();
        }
        if (join.active) join_bar(ui);
        if (*snippet_id) cui_row(ui,.width=CUI_FILL,.gap=6,.align=CUI_ALIGN_CENTER) {
            int event=0;
            cui_box(ui,.width=CUI_PX(242)) { event=kit_input(ui,"snippet-name",snippet,sizeof snippet,.framed=true,.autofocus=true,.placeholder=TR(desk_snippet_name)); }
            cui_box(ui,.width=CUI_PX(180)) { event|=kit_input(ui,"alias",alias,sizeof alias,.framed=true,.placeholder=TR(desk_clip_alias)); }
            if (kit_button(ui,"add",TR(provider_save),KIT_BUTTON_PRIMARY,*snippet) || ((event&CUI_SUBMITTED) && *snippet)) {
                yc_msg *save=tool_cmd("snippet",snippet_id,snippet); save->s4=yc_strdup(alias); yc_core_send(save);
                snippet_id[0]=0;
            }
            if (!strcmp(scope(),"snippets") && kit_link(ui,"delete",TR(desk_delete))) {
                yc_core_send(tool_cmd("snippet",snippet_id,"")); snippet_id[0]=0;
            }
            if (kit_link(ui,"close",TR(common_cancel))) snippet_id[0]=0;
        }
        bool keys=!cui_wants_keyboard(ui);
        bool right=keys && cui_key_pressed(ui,TP.clipList ? CUI_KEY_DOWN : CUI_KEY_RIGHT);
        bool left=keys && cui_key_pressed(ui,TP.clipList ? CUI_KEY_UP : CUI_KEY_LEFT);
        if (right && TP.clip+1<count) TP.clip++;
        if (left && TP.clip>0) TP.clip--;
        if ((right || left) && TP.clipList) cui_scroll_to(ui,"clip-list",fmaxf(0,TP.clip*50-cui_viewport_size(ui).y/2+70));
        else if (right || left) cui_scroll_to_x(ui,"shelf",fmaxf(0,TP.clip*247-cui_viewport_size(ui).x/2+116));
        if (keys && count>0) {
            if (cui_shortcut(ui,CUI_MOD_PRIMARY,TP.clipList ? CUI_KEY_DOWN : CUI_KEY_RIGHT)) {
                TP.clip=count-1;
                if (TP.clipList) cui_scroll_to(ui,"clip-list",TP.clip*50); else cui_scroll_to_x(ui,"shelf",TP.clip*247);
            }
            if (cui_shortcut(ui,CUI_MOD_PRIMARY,TP.clipList ? CUI_KEY_UP : CUI_KEY_LEFT)) {
                TP.clip=0;
                if (TP.clipList) cui_scroll_to(ui,"clip-list",0); else cui_scroll_to_x(ui,"shelf",0);
            }
            if (cui_shortcut(ui,0,CUI_KEY_SPACE) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_BACKSLASH)) TP.preview=!TP.preview;
            if (cui_shortcut(ui,0,TP.clipList ? CUI_KEY_RIGHT : CUI_KEY_UP)) TP.preview=true;
            if (cui_shortcut(ui,0,TP.clipList ? CUI_KEY_LEFT : CUI_KEY_DOWN)) TP.preview=false;
            int step=cui_shortcut(ui,0,CUI_KEY_TAB) ? 1 : cui_shortcut(ui,CUI_MOD_SHIFT,CUI_KEY_TAB) ? -1 : 0;
            if (step && !join.active) {
                const char *scopes[]={"all","pin","snippets"};
                int at=TP.filter ? 1 : !strcmp(scope(),"snippets") ? 2 : 0;
                filter_by(scopes[(at+step+3)%3],"");
            }
        }
        yyjson_val *current=yyjson_arr_get(entries(),TP.clip);
        if (TP.preview && current && !strcmp(tool_field(current,"tags"),"image") && !TP.thumbs[TP.clip].requested) {
            yc_msg *request=tool_cmd("clipPreview",tool_field(current,"image"),NULL);
            request->seq=TP.seq; request->i3=TP.clip; TP.thumbs[TP.clip].requested=true; yc_core_send(request);
        }
        if (TP.preview && current) {
            if (TP.thumbs[TP.clip].texture)
                cui_canvas(ui,"full-image",CUI_FILL,CUI_FILL,draw_thumbnail,&TP.thumbs[TP.clip],sizeof(ui_clip_image));
            else cui_scroll(ui,.id="preview",.width=CUI_FILL,.height=CUI_FILL,.pad=13) {
                kit_text(ui,clip_description(ui,current,true),.fill=true,.anywhere=true);
            }
        } else if (!count) {
            cui_box(ui,.height=CUI_FILL) {}
            kit_text(ui,TR(tools_empty),.tone=KIT_TONE_MUTED,.fill=true,.center=true);
            cui_box(ui,.height=CUI_FILL) {}
        } else if (TP.clipList) {
            cui_scroll(ui,.id="clip-list",.width=CUI_FILL,.height=CUI_FILL,.gap=2) {
                size_t i,n; yyjson_val *v;
                yyjson_arr_foreach(entries(),i,n,v) {
                    cui_push_id_int(ui,(int)i);
                    char *rightText=cui_frame_alloc(ui,288);
                    yc_snprintf(rightText,288,"%s    %s",tool_field(v,"source"),stamp(ui,updated(v),"%m/%d %H:%M"));
                    label_data item={.title=*tool_field(v,"alias") ? tool_field(v,"alias") : tool_field(v,"title"),
                        .desc=clip_description(ui,v,false),.info=rightText,.active=TP.clip==(int)i,.hover=ui_hovering(ui,"clip")};
                    bool hit=ui_painted(ui,"clip",CUI_FILL,CUI_PX(48),paint_item,&item,sizeof item).clicked;
                    if (pick_clip(ui,v,i,hit)) current=v;
                    cui_pop_id(ui);
                }
            }
        } else cui_scroll(ui,.id="shelf",.width=CUI_FILL,.height=CUI_FILL,.horizontal=true,.strip=true) {
            cui_row(ui,.height=CUI_PX(fmaxf(140,cui_viewport_size(ui).y-114-(*snippet_id || join.active ? 38 : 0))),.gap=15) {
                size_t i,n; yyjson_val *v;
                yyjson_arr_foreach(entries(),i,n,v) {
                    if (i>=80) break;
                    cui_push_id_int(ui,(int)i);
                    const char *type=tool_field(v,"tags"),*body=tool_field(v,"body"),*app=tool_field(v,"source");
                    bool isImage=!strcmp(type,"image"),file=!strcmp(type,"files"),url=!strncmp(body,"https://",8) || !strncmp(body,"http://",7);
                    char *info=cui_frame_alloc(ui,200),*caption=cui_frame_alloc(ui,136);
                    const char *shortName=strrchr(app,'.');
                    yc_snprintf(info,200,"%s  %s",stamp(ui,updated(v),"%m/%d %H:%M"),shortName ? shortName+1 : app);
                    int letters=0,lines=1;
                    if (isImage) yc_snprintf(caption,136,"%s × %s  ·  %.1f KB",tool_field(v,"width"),tool_field(v,"height"),atof(tool_field(v,"count"))/1024.);
                    else if (file) {
                        const char *names=clip_description(ui,v,false);
                        for (const char *p=names;*p;p++) if (*p=='\n') lines++;
                        yc_snprintf(caption,136,zh() ? "%d 个文件" : "%d files",lines);
                    } else if (url) {
                        const char *host=strstr(body,"://")+3;
                        yc_snprintf(caption,136,"%.*s",(int)strcspn(host,"/?#"),host);
                    } else if (*tool_field(v,"alias")) yc_snprintf(caption,136,"%s",tool_field(v,"alias"));
                    else {
                        for (const char *p=body;*p;p++) { if ((*p&0xc0)!=0x80) letters++; if (*p=='\n') lines++; }
                        if (lines>1) yc_snprintf(caption,136,zh() ? "%d 行" : "%d lines",lines);
                        else yc_snprintf(caption,136,zh() ? "%d 字" : "%d characters",letters);
                    }
                    ui_clip_image *pic=&TP.thumbs[i];
                    cui_scroll_info view=cui_scroll_get(ui,"shelf");
                    if (isImage && !pic->requested && i*247+247>view.x && i*247<view.x+cui_viewport_size(ui).x+247) {
                        yc_msg *request=tool_cmd("clipPreview",tool_field(v,"image"),NULL);
                        request->seq=TP.seq; request->i3=(int)i; pic->requested=true;
                        yc_core_send(request);
                    }
                    label_data item={.pic=pic,.caption=caption,.title=!strcmp(scope(),"snippets") ? tool_field(v,"title") : url ? TR(desk_clip_link) : clip_name(type),.desc=isImage ? yc_basename(body) : clip_description(ui,v,false),
                        .info=info,.active=TP.clip==(int)i,.tone=source_color(pinned(v) ? 3 : isImage ? 4 : file ? 0 : url ? 1 : 2),
                        .icon=pinned(v) ? CUI_ICON_BOOKMARK : isImage ? CUI_ICON_IMAGE : file ? CUI_ICON_FILE : url ? CUI_ICON_LINK : CUI_ICON_FILE_TEXT};
                    if (join.active && isImage) {
                        int pos=tile_index(tool_field(v,"image"));
                        char *label=cui_frame_alloc(ui,112);
                        yc_snprintf(label,112,"%s  %s%d",TR(desk_join),pos>=0 ? "#" : "＋ ",pos>=0 ? pos+1 : join.n+1);
                        item.title=label; item.active=pos>=0;
                    }
                    bool hit=ui_painted(ui,"clip",CUI_PX(232),CUI_FILL,paint_clip,&item,sizeof item).clicked;
                    if (pick_clip(ui,v,i,hit)) current=v;
                    cui_pop_id(ui);
                }
            }
        }
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(36),.align=CUI_ALIGN_CENTER,.gap=4) {
            if (current && !join.active) {
                if (kit_link(ui,"copy",TR(tools_copy)) || (keys && cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_C))) clip_action(current,false);
                if (kit_link(ui,"paste",TR(tools_paste)) || (keys && cui_shortcut(ui,0,CUI_KEY_ENTER))) clip_action(current,true);
                if (keys && cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_ENTER)) {
                    const char *plain=clip_description(ui,current,true);
                    clip_finish(yc_tools_copy(plain),true);
                }
                if (kit_link(ui,"view",TR(desk_clip_preview))) TP.preview=!TP.preview;
                if (kit_icon_button(ui,CUI_ICON_BOOKMARK,TR(tools_toggle_pin)) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_P)) act("pinClip",tool_field(current,"id"));
                if (kit_icon_button(ui,CUI_ICON_TRASH_2,TR(desk_delete)) || (keys && !*TP.query && cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_BACKSPACE))) act("deleteClip",tool_field(current,"id"));
                if (!strcmp(tool_field(current,"tags"),"image")) {
                    if (kit_link(ui,"join",TR(desk_join)) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_J)) {
                        join.active=true; join.n=0; TP.preview=false;
                        select_tile(current); filter_by("type","image");
                    }
                    if (kit_link(ui,"edit-image",TR(desk_edit)) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_E)) act("editClip",tool_field(current,"image"));
                    if (kit_link(ui,"read-image",TR(toolbox_ocr))) act("ocrClip",tool_field(current,"image"));
                }
                if (!strcmp(tool_field(current,"tags"),"text")) {
                    if (kit_link(ui,"edit-clip",TR(desk_edit_paste)) || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_E)) {
                        yc_snprintf(TP.note,sizeof TP.note,"%s",tool_field(current,"body"));
                        TP.edit=true;
                    }
                    if (kit_icon_button(ui,CUI_ICON_STAR,TR(desk_snippets))) {
                        yc_snprintf(snippet,sizeof snippet,"%s",!strcmp(scope(),"snippets") ? tool_field(current,"title") : "");
                        yc_snprintf(alias,sizeof alias,"%s",tool_field(current,"alias"));
                        yc_snprintf(snippet_id,sizeof snippet_id,"%s",tool_field(current,"id"));
                    }
                    if (kit_link(ui,"tr",TR(tools_run))) act("translate",tool_field(current,"body"));
                    if (kit_link(ui,"note",TR(toolbox_save_note))) act("newNote",tool_field(current,"body"));
                }
            }
            kit_text(ui,*TP.notice ? TP.notice : TR(desk_clip_keys),.tone=KIT_TONE_MUTED,.small=true,.fill=true,.nowrap=true);
            page_buttons(ui);
        }
    }
}
static void history(cui_ctx *ui) {
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad=18,.gap=10,.glass=true,.bg=paper()) {
        cui_row(ui,.width=CUI_FILL,.gap=12,.align=CUI_ALIGN_CENTER) {
            headline(ui,TR(toolbox_history),20,CUI_PX(158));
            cui_box(ui,.width=CUI_FILL) { search(ui,TR(tools_search)); }
            if (kit_button(ui,"filter",TP.filter ? TR(tools_all) : TR(tools_failed),KIT_BUTTON_NEUTRAL,true)) filter_by(TP.filter ? "all" : "pin","");
        }
        if (*TP.notice) kit_text(ui,TP.notice,.tone=KIT_TONE_MUTED);
        cui_scroll(ui,.id="history",.width=CUI_FILL,.height=CUI_FILL,.gap=12) {
            size_t i,n; yyjson_val *v;
            yyjson_arr_foreach(entries(),i,n,v) {
                cui_push_id_int(ui,(int)i);
                const char *text=tool_field(v,"body"),*path=tool_field(v,"source");
                cui_column(ui,.width=CUI_FILL,.pad=14,.bg=canvas(),.radius=12,.gap=8) {
                    kit_text(ui,tool_field(v,"title"),.tone=KIT_TONE_MUTED,.small=true);
                    bool failed=!strcmp(tool_field(v,"count"),"failed");
                    kit_text(ui,failed ? yc_tr_core_rot(text) : text,.fill=true,.tone=failed ? KIT_TONE_WARNING : KIT_TONE_TEXT);
                    cui_row(ui,.gap=8) {
                        if (*path && kit_link(ui,"retry",TR(tools_retry))) yc_core_send(tool_cmd("reviewAudio",path,failed ? NULL : text));
                        if (kit_link(ui,"copy",TR(tools_copy))) yc_tools_copy(text);
                        if (kit_link(ui,"tr",TR(tools_run))) act("translate",text);
                        if (kit_link(ui,"note",TR(toolbox_save_note))) act("newNote",text);
                        if (*path && kit_link(ui,"file",TR(tools_details))) yc_tools_reveal(path);
                    }
                }
                cui_pop_id(ui);
            }
            if (!yyjson_arr_size(entries())) kit_text(ui,TR(tools_empty),.tone=KIT_TONE_MUTED);
            page_buttons(ui);
        }
    }
}
void tool_library(cui_ctx *ui) {
    if (notes()) notebook(ui);
    else if (tool_is("clipboard")) clips(ui);
    else history(ui);
}
