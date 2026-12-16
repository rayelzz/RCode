/* 设置时用窗口框定区域。开始采集后只保留悬浮控制条，收尾后恢复原来的位置。 */
#include "ui/views/toolpanel.h"
#include "os/tool_record.h"
#include <math.h>
#include <stdlib.h>
#include "os/tool_player.h"
#include <time.h>

static struct {
    int fps,resolution,region,corner,height,delay,gifSize;
    double deadline;
    unsigned destination;
    char window[256];
    bool camera;
    bool options,again,discard,editing;
    char name[64],output[4096];
    int drag,action,rate,speed,volume[2];
    double from,to,duration,pos,refresh;
    bool playing;
    yc_film info;
} rec={.volume={4,4},.speed=2,.delay=1,.resolution=1,.fps=1,.gifSize=1};
static const int fps[]={24,30,60},lengths[]={1280,1920,2560,3840},delays[]={0,3,5,10};
static const double speeds[]={.5,.75,1,1.25,1.5,2,3,4};
static const char *rates[]={"0.5×","0.75×","1×","1.25×","1.5×","2×","3×","4×"};
static void record_option(const char *name,bool value) {
    yc_msg *m=tool_cmd("recordOption",name,NULL);
    m->i1=value;
    yc_core_send(m);
}

static void start(void) {
    if (rec.region==1 && !rec.destination) { tool_notice(TR(desk_pick_window)); return; }
    if (rec.region==0 && !rec.again && !yc_movie_select_region(cui_app_native_window(NULL),TR(desk_drag_record))) return;
    rec.rate=TP.gif ? 10 : fps[rec.fps];
    yc_movie_options(rec.rate,TP.gif ? (rec.gifSize ? 960 : 640) : lengths[rec.resolution],rec.region==1 ? rec.destination : 0,rec.camera ? rec.corner+1 : 0);
    rec.editing=rec.discard=rec.again=false;
    rec.output[0]=TP.file[0]=TP.notice[0]=0;
    rec.deadline=yc_now()+delays[rec.delay];
}
static void begin_capture(void) {
    rec.deadline=0;
    char *root=yc_data_dir();
    yc_movie_start(cui_app_native_window(NULL),root,!TP.gif && TP.mic,TP.cursor,rec.region==0,!TP.gif && TP.sound);
    free(root);
}
static void paint_record(cui_ctx *ui,cui_rect r,void *data) {
    bool stop=*(bool *)data;
    const char *text=stop ? TR(desk_end) : TR(desk_start);
    cui_color white={255,255,255,255};
    cui_draw_rect(ui,r,CUI_CORNERS(8),(cui_color){246,63,54,255});
    cui_draw_rect(ui,(cui_rect){r.x+10,r.y+r.h/2-5,10,10},CUI_CORNERS(stop ? 2 : 5),white);
    cui_draw_text(ui,CUI_FONT_MEDIUM,13,(cui_vec2){r.x+28,ui_text_top(ui,CUI_FONT_MEDIUM,13,r.y,r.h)},white,text,-1);
}
static bool record_button(cui_ctx *ui,bool stop) {
    return ui_painted(ui,"record",CUI_PX(stop ? 95 : 100),CUI_PX(31),paint_record,&stop,sizeof stop).clicked;
}
static void levels(cui_ctx *ui,cui_rect r,void *data) {
    bool paused=*(bool *)data;
    cui_draw_rect(ui,(cui_rect){r.x,r.y+r.h/2-5,10,10},CUI_CORNERS(5),paused ? (cui_color){248,166,45,255} : (cui_color){245,58,50,255});
    float level=yc_movie_level();
    for (int i=0;i<5;i++) {
        float height=4+i*3;
        cui_draw_rect(ui,(cui_rect){r.x+83+5*i,r.y+r.h/2-height/2,3,height},CUI_CORNERS(2),
                      level>.01f+i*.20f ? (cui_color){48,186,81,255} : (cui_color){170,170,180,123});
    }
}
static void capsule(cui_ctx *ui,int state,double elapsed) {
    bool paused=state==YC_MOVIE_PAUSED;
    cui_row(ui,.height=CUI_FILL,.width=CUI_FILL,.align=CUI_ALIGN_CENTER,.pad_x=8,.gap=4,.bg=ui_c(ui_pal()->popup_bg),.glass=true) {
        if (state==YC_MOVIE_ENDING || state==YC_MOVIE_STARTING) {
            kit_text(ui,state==YC_MOVIE_ENDING ? TR(tools_finishing) : TR(tools_busy),.fill=true,.center=true);
            if (state==YC_MOVIE_STARTING && kit_link(ui,"stop",TR(common_cancel))) yc_movie_stop();
        } else {
            int sec=isfinite(elapsed) && elapsed>0 ? (int)elapsed : 0;
            char *duration=cui_frame_alloc(ui,64);
            yc_snprintf(duration,64,"%02d:%02d",sec/60,sec%60);
            cui_row(ui,.width=CUI_PX(115),.align=CUI_ALIGN_CENTER) {
                cui_paint_overlay(ui,levels,&paused,sizeof paused);
                cui_gap(ui,19);
                kit_text(ui,duration,.medium=true,.mono=true);
                ui_drag_area(ui,"move",CUI_FILL);
            }
            if (kit_icon_button(ui,paused ? CUI_ICON_PLAY : CUI_ICON_PAUSE,paused ? TR(desk_resume) : TR(desk_pause))) yc_movie_toggle();
            if (kit_icon_button(ui,CUI_ICON_ROTATE_CCW,TR(desk_record_again))) { rec.again=true; yc_movie_stop(); }
            if (kit_icon_button(ui,CUI_ICON_TRASH_2,TR(desk_discard_clip))) { rec.discard=true; yc_movie_stop(); }
            cui_box(ui,.width=CUI_FILL) {}
            if (record_button(ui,true)) yc_movie_stop();
        }
    }
}
static const cui_color white={255,255,255,255},blue={38,99,246,255};
static void load_frame(cui_ctx *ui,int index,ui_clip_image *pic) {
    int w,h;
    const void *data=yc_player_pixels(index,&w,&h);
    if (!data) return;
    if (pic->texture && (w!=pic->w || h!=pic->h)) { cui_image_destroy(ui,pic->texture); pic->texture=0; }
    pic->w=w; pic->h=h;
    if (pic->texture) cui_image_update(ui,pic->texture,0,0,w,h,data,w*4);
    else pic->texture=cui_image_create(ui,w,h,data);
}
static void preview(cui_ctx *ui,cui_rect r,void *arg) {
    cui_draw_rect(ui,r,CUI_CORNERS(9),(cui_color){0,0,0,255});
    ui_clip_image img=TP.thumbs[YC_FILM_FRAMES];
    if (!img.texture) img=TP.thumbs[0];
    if (img.texture) {
        float s=fminf(r.w/img.w,r.h/img.h);
        cui_draw_image(ui,img.texture,(cui_rect){r.x+(r.w-img.w*s)/2,r.y+(r.h-img.h*s)/2,img.w*s,img.h*s},
                       (cui_rect){0,0,1,1},CUI_CORNERS(8),white);
    }
    if (!rec.playing) {
        cui_rect mid={r.x+r.w/2-26,r.y+r.h/2-26,52,52};
        cui_draw_rect(ui,mid,CUI_CORNERS(26),(cui_color){0,0,0,161});
        cui_draw_icon(ui,CUI_ICON_PLAY,mid,22,white);
    }
}
static const char *stamp(cui_ctx *ui,double seconds,bool precise) {
    int n=(int)lround(seconds*10);
    char *s=cui_frame_alloc(ui,32);
    if (precise) yc_snprintf(s,32,"%02d:%02d.%d",n/600,n/10%60,n%10);
    else yc_snprintf(s,32,"%02d:%02d",n/600,n/10%60);
    return s;
}
static void strip(cui_ctx *ui,cui_rect r,void *arg) {
    float left=r.x+5,width=r.w-10,y=r.y+20;
    bool precise=rec.duration<4;
    for (int i=0;i<=4;i++) {
        cui_draw_text(ui,CUI_FONT_MONO,11,(cui_vec2){left+i*(width-(precise ? 48 : 34))/4,r.y+1},ui_c(ui_pal()->text_muted),stamp(ui,rec.duration*i/4,precise),-1);
    }
    float cell=width/YC_FILM_FRAMES;
    cui_draw_rect(ui,(cui_rect){left,y,width,52},CUI_CORNERS(5),(cui_color){20,20,23,255});
    for (int i=0;i<YC_FILM_FRAMES;i++) if (TP.thumbs[i].texture) {
        cui_draw_image(ui,TP.thumbs[i].texture,(cui_rect){left+i*cell,y,cell,52},(cui_rect){0,0,1,1},CUI_CORNERS(3),white);
    }
    for (int i=0;i<YC_FILM_PEAKS;i++) {
        float step=width/YC_FILM_PEAKS,h=2+17*fminf(1,sqrtf(rec.info.peaks[i]));
        cui_draw_rect(ui,(cui_rect){left+i*step,y+64-h/2,step-1,h},CUI_CORNERS(1),(cui_color){106,152,255,206});
    }
    float a=left+width*rec.from/rec.duration,b=left+width*rec.to/rec.duration,x=left+width*rec.pos/rec.duration;
    cui_color dim={0,0,7,134};
    cui_draw_rect(ui,(cui_rect){left,y,a-left,76},CUI_CORNERS(0),dim);
    cui_draw_rect(ui,(cui_rect){b,y,left+width-b,76},CUI_CORNERS(0),dim);
    cui_draw_rect_border(ui,(cui_rect){a,y-2,b-a,80},CUI_CORNERS(3),(cui_color){0},blue,2);
    for (int i=0;i<2;i++) {
        float edge=i ? b : a;
        cui_draw_rect(ui,(cui_rect){edge-5,y-3,10,82},CUI_CORNERS(5),blue);
        cui_draw_rect(ui,(cui_rect){edge-1,y+30,2,17},CUI_CORNERS(1),white);
    }
    cui_draw_rect(ui,(cui_rect){x-1,y-6,2,83},CUI_CORNERS(1),white);
    cui_draw_rect(ui,(cui_rect){x-5,y-8,10,10},CUI_CORNERS(3),white);
}
static void seek(double pos) {
    rec.pos=fmax(0,fmin(pos,rec.duration));
    rec.playing=false;
    yc_player_move(fmin(rec.pos,fmax(0,rec.duration-.002)),rec.to,0);
    rec.refresh=yc_now()+.35;
}
static void scrub(cui_ctx *ui,cui_canvas_result hit) {
    if (hit.rect.w<=10) return;
    double ratio=rec.duration/(hit.rect.w-10);
    double pos=fmax(0,fmin(rec.duration,(hit.mouse.x-5)*ratio));
    if (hit.hovered && cui_mouse_clicked(ui,CUI_MOUSE_LEFT)) {
        double a=fabs(pos-rec.from),b=fabs(pos-rec.to);
        rec.drag=fmin(a,b)<10*ratio && hit.mouse.y>14 ? (a<=b ? 1 : 2) : 3;
    }
    if (!rec.drag && !cui_wants_keyboard(ui)) {
        if (cui_shortcut(ui,0,CUI_KEY_I)) { rec.drag=1; pos=rec.pos; }
        if (cui_shortcut(ui,0,CUI_KEY_O)) { rec.drag=2; pos=rec.pos; }
        if (cui_shortcut(ui,CUI_MOD_SHIFT,CUI_KEY_LEFT)) seek(rec.pos-1);
        if (cui_shortcut(ui,CUI_MOD_SHIFT,CUI_KEY_RIGHT)) seek(rec.pos+1);
        if (cui_shortcut(ui,0,CUI_KEY_LEFT)) seek(rec.pos-1./rec.rate);
        if (cui_shortcut(ui,0,CUI_KEY_RIGHT)) seek(rec.pos+1./rec.rate);
    }
    if (rec.drag) {
        double gap=fmin(rec.duration,1./rec.rate);
        if (rec.drag==1) pos=rec.from=fmin(pos,rec.to-gap);
        if (rec.drag==2) pos=rec.to=fmax(pos,rec.from+gap);
        seek(pos);
        if (!cui_mouse_down(ui,CUI_MOUSE_LEFT)) rec.drag=0;
    }
}
static void editor(cui_ctx *ui,cui_app *app) {
    if (!rec.editing) {
        rec.editing=true;
        rec.to=rec.duration=yc_movie_duration();
        if (!rec.rate) rec.rate=30;
        yc_tools_controls(cui_app_native_window(app),true);
        rec.from=rec.pos=0;
        struct tm tm;
        yc_localtime((int64_t)yc_now(),&tm);
        strftime(rec.name,sizeof rec.name,"%Y-%m-%d %H.%M.%S",&tm);
        yc_player_open(TP.file,rec.duration,&rec.info);
        if (TP.gif) yc_player_gain(0,0);
        seek(0);
        rec.refresh=yc_now()+8;
        cui_app_set_size(app,960,660);
    }
    float progress=0;
    int result=yc_movie_progress(rec.output,sizeof rec.output,&progress);
    bool busy=result==1;
    double now=yc_now();
    bool playing;
    double pos=yc_player_time(&playing);
    if (playing || rec.playing) rec.pos=fmin(pos,rec.duration);
    rec.playing=playing;
    for (int i=0;i<YC_FILM_FRAMES;i++) if (!TP.thumbs[i].texture) load_frame(ui,i,&TP.thumbs[i]);
    load_frame(ui,-1,&TP.thumbs[YC_FILM_FRAMES]);
    if (getenv("YCODE_SELFTEST")) TP.waiting=rec.refresh-now>4 && (!rec.info.loaded || !TP.thumbs[9].texture);
    if (playing || rec.refresh>now || !rec.info.loaded || busy) cui_request_wakeup(ui,playing ? .016f : .05f);
    char *name=cui_frame_alloc(ui,160);
    yc_snprintf(name,160,"%s %s.%s",TR(toolbox_record),rec.name,TP.gif ? "gif" : "mp4");
    if (rec.action && !busy) {
        if (result==2) {
            if (rec.action==2) tool_notice(yc_player_copy(rec.output) ? TR(common_copied) : TR(desk_write_error));
            if (rec.action==3) {
                int saved=yc_player_save(rec.output,name);
                tool_notice(saved<0 ? TR(desk_write_error) : saved ? TR(tools_saved) : NULL);
            }
            if (rec.action==1) { tool_notice(TR(tools_saved)); yc_tools_reveal(rec.output); }
        } else tool_notice(TR(desk_trim_failed));
        rec.action=0;
    }
    const char *formats[]={"MP4","GIF"};
    const char *modes[]={TR(desk_region),TR(desk_window),TR(desk_display)};
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=16,.gap=6,.bg=ui_c(ui_pal()->popup_bg),.glass=true) {
        cui_row(ui,.height=CUI_PX(44),.width=CUI_FILL,.align=CUI_ALIGN_CENTER,.gap=7) {
            cui_gap(ui,74);
            kit_text(ui,name,.medium=true);
            ui_drag_area(ui,"title",CUI_FILL);
            int fmt=TP.gif;
            if (kit_segmented_in(ui,"format",formats,2,&fmt,106) && !busy) {
                TP.gif=fmt;
                record_option("gif",TP.gif);
                yc_player_gain(TP.gif ? 0 : rec.volume[0]/4.f,TP.gif ? 0 : rec.volume[1]/4.f);
            }
        }
        kit_separator(ui);
        bool toggle=cui_canvas(ui,"player",CUI_FILL,CUI_FILL,preview,NULL,0).clicked;
        cui_row(ui,.width=CUI_FILL,.gap=8,.align=CUI_ALIGN_CENTER) {
            if (kit_icon_button(ui,playing ? CUI_ICON_PAUSE : CUI_ICON_PLAY,playing ? TR(desk_pause) : TR(desk_clip_preview)) ||
                toggle || (!cui_wants_keyboard(ui) && cui_shortcut(ui,0,CUI_KEY_SPACE))) {
                if (!playing && (rec.pos<rec.from || rec.pos>=rec.to-.01)) rec.pos=rec.from;
                yc_player_move(rec.pos,rec.to,playing ? 0 : speeds[rec.speed]);
                rec.refresh=now+.45;
                cui_request_wakeup(ui,0);
            }
            kit_text(ui,stamp(ui,rec.pos,true),.mono=true);
            kit_text(ui,"/",.tone=KIT_TONE_DIM);
            kit_text(ui,stamp(ui,rec.duration,true),.mono=true);
            cui_box(ui,.width=CUI_FILL) {}
            int speed=rec.speed;
            if (!busy && cui_shortcut(ui,0,CUI_KEY_LEFT_BRACKET) && speed>0) speed--;
            if (!busy && cui_shortcut(ui,0,CUI_KEY_RIGHT_BRACKET) && speed<7) speed++;
            cui_box(ui,.width=CUI_PX(84)) {
                kit_select_field(ui,"speed",rates[speed]) {
                    for (int i=0;i<8;i++) if (kit_menu_item(ui,rates[i],.checked=i==speed) && !busy) speed=i;
                }
            }
            if (speed!=rec.speed) {
                rec.speed=speed;
                if (playing) yc_player_move(rec.pos,rec.to,speeds[speed]);
            }
            kit_text(ui,modes[rec.region],.tone=KIT_TONE_MUTED,.small=true);
            if (TP.gif || !rec.info.tracks) kit_text(ui,TR(desk_movie_silent),.tone=KIT_TONE_MUTED,.small=true);
            else for (int i=0;i<rec.info.tracks && i<2;i++) {
                cui_push_id_int(ui,i);
                const char *volume[]={"0%","25%","50%","75%","100%"};
                bool mic=i || (TP.mic && !TP.sound);
                kit_text(ui,mic ? TR(desk_screen_mic) : TR(tools_sound),.small=true,.tone=KIT_TONE_MUTED);
                cui_box(ui,.width=CUI_PX(82)) {
                    kit_select_field(ui,"gain",volume[rec.volume[i]]) {
                        for (int k=0;k<5;k++) if (kit_menu_item(ui,volume[k],.checked=k==rec.volume[i]) && !busy) {
                            rec.volume[i]=k; yc_player_gain(rec.volume[0]/4.f,rec.volume[1]/4.f);
                        }
                    }
                }
                cui_pop_id(ui);
            }
        }
        cui_canvas_result track=cui_canvas(ui,"film",CUI_FILL,CUI_PX(100),strip,NULL,0);
        if (!busy) scrub(ui,track);
        cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER,.gap=7) {
            kit_badge(ui,TR(desk_trim_range),CUI_ICON_SCISSORS);
            char *range=cui_frame_alloc(ui,140);
            yc_snprintf(range,140,"%s – %s  ·  %.1f s",stamp(ui,rec.from,true),stamp(ui,rec.to,true),(rec.to-rec.from)/speeds[rec.speed]);
            kit_text(ui,range,.medium=true);
            if (kit_link(ui,"reset",TR(desk_trim_reset)) && !busy) { rec.from=0; rec.to=rec.duration; }
            cui_box(ui,.width=CUI_FILL) {}
            if (cui_viewport_size(ui).x>790) kit_text(ui,TR(desk_trim_keys),.tone=KIT_TONE_MUTED,.small=true);
        }
        kit_separator(ui);
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(48),.gap=8,.align=CUI_ALIGN_CENTER) {
            if (kit_icon_button_on(ui,CUI_ICON_TRASH_2,TR(desk_discard_clip),!busy)) {
                if (yc_movie_discard()) cui_app_quit(app); else tool_notice(TR(desk_write_error));
            }
            char *detail=cui_frame_alloc(ui,128);
            yc_snprintf(detail,128,"%s · %d × %d · %d FPS · %.1f MB","MOV",rec.info.width,rec.info.height,rec.rate,rec.info.bytes/1000000.);
            if (!rec.info.loaded || busy) yc_snprintf(detail,128,"%s",TR(tools_busy));
            if (busy && progress>0) yc_snprintf(detail,128,"%s  %.0f%%",TR(tools_busy),progress*100);
            kit_text(ui,*TP.notice ? TP.notice : detail,.fill=true,.nowrap=true,.tone=KIT_TONE_MUTED,.small=true);
            if (kit_icon_button(ui,CUI_ICON_FOLDER,TR(desk_capture_original))) yc_tools_reveal(TP.file);
            if (kit_button(ui,"copy",TR(tools_copy),KIT_BUTTON_NEUTRAL,!busy)) rec.action=2;
            if (kit_button(ui,"save-as",TR(desk_save_as),KIT_BUTTON_NEUTRAL,!busy) || (!busy && cui_shortcut(ui,CUI_MOD_PRIMARY|CUI_MOD_SHIFT,CUI_KEY_S))) rec.action=3;
            char *save=cui_frame_alloc(ui,96);
            yc_snprintf(save,96,"%s %s  ⌘S",TR(provider_save),formats[TP.gif]);
            if (kit_button(ui,"export",save,KIT_BUTTON_PRIMARY,!busy) || (!busy && cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_S))) rec.action=1;
            if (!busy && rec.action) {
                tool_notice(NULL); yc_movie_export(TP.gif,rec.from,rec.to,speeds[rec.speed],rec.volume[0]/4.f,rec.volume[1]/4.f); cui_request_wakeup(ui,.05f);
            }
        }
    }
}
void tool_movie(cui_ctx *ui,cui_app *app) {
    double elapsed=0;
    int state=yc_movie_state(TP.file,sizeof TP.file,&elapsed);
    if (rec.deadline && yc_now()>=rec.deadline) {
        begin_capture();
        state=yc_movie_state(TP.file,sizeof TP.file,&elapsed);
    }
    if (TP.gif && state==YC_MOVIE_RUNNING && elapsed>=30) yc_movie_stop();
    bool active=rec.deadline || (state>YC_MOVIE_IDLE && state<YC_MOVIE_SAVED);
    if (TP.compact!=active) {
        TP.compact=active;
        yc_tools_compact(cui_app_native_window(app),active ? 3 : 0,338,42);
    }
    if (rec.deadline) {
        cui_request_wakeup(ui,.05f);
        cui_row(ui,.width=CUI_FILL,.height=CUI_FILL,.align=CUI_ALIGN_CENTER,.gap=10,.pad_x=14,.bg=ui_c(ui_pal()->popup_bg),.glass=true) {
            char *s=cui_frame_alloc(ui,96);
            yc_snprintf(s,96,"%s   %d",TR(desk_countdown),(int)ceil(rec.deadline-yc_now()));
            kit_text(ui,s,.medium=true,.fill=true,.center=true);
            if (kit_link(ui,"cancel",TR(common_cancel))) { rec.deadline=0; rec.height=0; }
        }
        return;
    }
    if (active) { cui_request_wakeup(ui,.1f); capsule(ui,state,elapsed); return; }
    float progress;
    int exporting=yc_movie_progress(rec.output,sizeof rec.output,&progress);
    if (TP.closing && exporting!=1) { cui_app_quit(app); return; }
    if (state==YC_MOVIE_SAVED && rec.discard) {
        rec.discard=false;
        if (yc_movie_discard()) { cui_app_quit(app); return; }
        tool_notice(TR(desk_write_error));
    }
    if (state==YC_MOVIE_SAVED && rec.again) { start(); cui_request_wakeup(ui,.1f); return; }
    if (state==YC_MOVIE_SAVED) { editor(ui,app); return; }
    int height=81+(rec.camera ? 40 : 0)+(rec.options ? 80 : 0)+(TP.gif ? 26 : 0)+
               (state==YC_MOVIE_FAILED ? 28 : 0)+(*TP.notice ? 28 : 0);
    if (rec.height!=height) {
        yc_tools_controls(cui_app_native_window(app),false);
        rec.height=height;
        cui_app_set_size(app,(int)cui_viewport_size(ui).x,height);
    }
    const yc_palette *p=ui_pal();
    cui_column(ui,.width=CUI_FILL,.height=CUI_FILL,.pad_x=9,.pad_y=4,.gap=5,.bg=ui_c(p->popup_bg),.glass=true) {
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(38),.align=CUI_ALIGN_CENTER,.gap=6) {
            ui_drag_area(ui,"grip",CUI_PX(14));
            const char *modes[]={TR(desk_region),TR(desk_window),TR(desk_display)},*formats[]={"MP4","GIF"};
            int old=rec.region;
            kit_segmented_in(ui,"region",modes,3,&rec.region,194);
            if (!cui_wants_keyboard(ui) && cui_shortcut(ui,0,CUI_KEY_TAB)) rec.region=(rec.region+1)%3;
            if (old!=rec.region && rec.region==1) {
                rec.destination=0;
                yc_movie_windows();
            }
            int format=TP.gif;
            if (kit_segmented_in(ui,"format",formats,2,&format,120)) {
                TP.gif=format!=0;
                record_option("gif",TP.gif);
            }
            const char *icons[]={TP.sound ? CUI_ICON_VOLUME_2 : CUI_ICON_VOLUME_X,CUI_ICON_MIC,CUI_ICON_VIDEO};
            const char *tips[]={TR(tools_sound),TR(desk_screen_mic),TR(toolbox_camera)};
            bool *toggles[]={&TP.sound,&TP.mic,&rec.camera};
            for (int i=0;i<3;i++) {
                bool enabled=i==2 || !TP.gif;
                cui_box(ui,.bg=*toggles[i] && enabled ? ui_c(p->selected) : (cui_color){0},.radius=7) {
                    if (kit_icon_button_on(ui,icons[i],tips[i],enabled)) {
                        *toggles[i]=!*toggles[i];
                        if (i<2) record_option(i ? "mic" : "audio",*toggles[i]);
                    }
                }
            }
            if (kit_button(ui,"options",TR(desk_screen_options),rec.options ? KIT_BUTTON_TINTED : KIT_BUTTON_GHOST,true)) rec.options=!rec.options;
            if (kit_icon_button(ui,CUI_ICON_X,TR(desk_close))) cui_app_quit(app);
            ui_drag_area(ui,"drag",CUI_FILL);
            if (exporting!=1 && (record_button(ui,false) || (!cui_wants_keyboard(ui) && cui_shortcut(ui,0,CUI_KEY_ENTER)))) {
                start(); cui_request_wakeup(ui,.1f);
            }
        }
        cui_row(ui,.width=CUI_FILL,.align=CUI_ALIGN_CENTER,.gap=8) {
            if (rec.region==1) {
                int count=yc_movie_window_count();
                if (count<0) cui_request_wakeup(ui,.1f);
                cui_box(ui,.width=CUI_PX(310)) {
                    const char *name=rec.destination ? rec.window : count<0 ? TR(tools_busy) : count ? TR(desk_pick_window) : TR(desk_no_window);
                    kit_select_field(ui,"source",name) {
                        for (int i=0;i<count;i++) {
                            char *title=cui_frame_alloc(ui,256);
                            unsigned id=yc_movie_window(i,title,256);
                            cui_push_id_int(ui,i);
                            if (kit_menu_item(ui,title,.checked=id==rec.destination)) {
                                rec.destination=id; yc_snprintf(rec.window,sizeof rec.window,"%s",title);
                            }
                            cui_pop_id(ui);
                        }
                    }
                }
                if (kit_icon_button(ui,CUI_ICON_REFRESH_CW,TR(common_refresh))) { rec.destination=0; yc_movie_windows(); }
            } else {
                char *s=cui_frame_alloc(ui,144);
                yc_snprintf(s,144,"%d px  ·  %s  ·  %d FPS  ·  %s %d s",TP.gif ? (rec.gifSize ? 960 : 640) : lengths[rec.resolution],
                            TP.gif ? "GIF" : "MP4",TP.gif ? 10 : fps[rec.fps],TR(desk_countdown),delays[rec.delay]);
                kit_text(ui,s,.small=true,.medium=true,.fill=true,.center=true);
            }
            kit_text(ui,TR(desk_movie_hint),.small=true,.tone=KIT_TONE_MUTED,.fill=true,.center=true);
        }
        if (rec.camera) cui_row(ui,.gap=7,.align=CUI_ALIGN_CENTER) {
            const char *corners[]={TR(desk_bottom_right),TR(desk_bottom_left),TR(desk_top_right),TR(desk_top_left)};
            kit_text(ui,TR(toolbox_camera),.small=true);
            kit_segmented_in(ui,"corner",corners,4,&rec.corner,355);
        }
        if (rec.options) {
            cui_row(ui,.gap=9,.align=CUI_ALIGN_CENTER) {
                if (TP.gif) kit_segmented(ui,"gif-size",((const char *[]){"640 px","960 px"}),2,&rec.gifSize);
                else {
                    kit_segmented(ui,"fps",((const char *[]){"24 FPS","30 FPS","60 FPS"}),3,&rec.fps);
                    kit_segmented(ui,"pixels",((const char *[]){"720p","1080p","1440p","4K"}),4,&rec.resolution);
                }
            }
            cui_row(ui,.gap=9,.align=CUI_ALIGN_CENTER) {
                kit_text(ui,TR(desk_countdown),.small=true);
                kit_segmented(ui,"delay",((const char *[]){"0","3 s","5 s","10 s"}),4,&rec.delay);
                if (kit_switch(ui,"cursor",TP.cursor)) {
                    TP.cursor=!TP.cursor;
                    record_option("cursor",TP.cursor);
                }
                kit_text(ui,TR(tools_cursor),.small=true);
            }
        }
        if (TP.gif) kit_text(ui,TR(desk_gif_silent),.small=true,.tone=KIT_TONE_MUTED);
        if (state==YC_MOVIE_FAILED) tool_permission_help(ui,TR(tools_denied));
        if (*TP.notice) kit_text(ui,TP.notice,.tone=KIT_TONE_WARNING,.fill=true);
        cui_box(ui,.height=CUI_FILL) {}
    }
}
