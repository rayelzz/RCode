/* The project Dock (batch 14, docs/design/product/project-dock.md): the projects as tiles (kit_tile) showing what their
 * threads are at (EV_PROJECT_SUMMARY), beside the sidebar or floating at the top, bottom or chat input.
 * A click on a tile goes to the project's thread waiting longest
 * for the person, else as its row in the thread list does; the hover card lists individual conversations. Bots'
 * folders are not in it (they are the Bots section's). */
#include "ui/ui_internal.h"
#include "ui/res.h"
#include "ui/kit/tilefx.h"
#include "proto/link.h"
#include <cui/cui_app.h>
#include <ctype.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RAIL_W 52.0f        /* the rail's column */
#define RAIL_ROW 46.0f      /* a tile's row in it */
#define RAIL_TILE 34.0f
#define RAIL_TOP (UI_TOP_INSET + UI_TOP_BAR)   /* under the sidebar's top bar (the window's buttons are up there) */
#define GLASS_HOLD 0.32f
#define DRAG_HOLD 0.20f
#define DRAG_AFTER 4.0f     /* 也可以直接按住拖走 */
#define DOCK_TILE 40.0f
#define UI_DOCK_PROJECTS TILE_KEYS   /* projects shown; past it they are not (the thread list has them all) */

/* ---- which Dock, if any ---- */
/* 侧栏和 Dock 共用工作台的窄窗阈值。 */
bool ui_sidebar_floats(cui_ctx *ui, float rail) {
    return cui_viewport_size(ui).x - rail - 2 * UI_MARGIN < UI_SIDEBAR_FLOAT_BELOW;
}

int ui_dock_mode(cui_ctx *ui) {
    (void)ui;
    return ui_pref(PREF_DOCK_POSITION) + UI_DOCK_RAIL;
}

/* ---- the projects in it, their tiles ---- */

static int ui_dock_projects(const ui_project **list, int cap) {
    int n = 0;
    for (int i = 0; i < M.nprojects && n < cap && n < UI_DOCK_PROJECTS; i++)
        if (!M.projects[i].bot) list[n++] = &M.projects[i];
    return n;
}

/* letters that tell it apart (PREF_DOCK_TILES plain, gradient): when another project's name starts with the same word
 * ("sx-api", "sx-web"), the next word's first two ("Ap", "We"); else two words' first letters ("agent-platform": "AP");
 * else its first letter and the next ("ycode": "Yc") */
static void initials_apart(const ui_project *p, char out[8]) {
    const char *name = p->name ? p->name : "";
    const char *w[3];
    size_t wl[3];
    int nw = 0;
    for (const char *s = name; *s && nw < 3;) {
        while (*s && !isalnum((unsigned char)*s)) s++;
        if (!*s) break;
        const char *e = s;
        while (*e && isalnum((unsigned char)*e)) e++;
        w[nw] = s; wl[nw] = (size_t)(e - s); nw++;
        s = e;
    }
    if (!nw) {
        /* 中文名保留前两个完整字符。 */
        size_t len = strlen(name), n = 0;
        for (int i = 0; i < 2 && n < len; i++) n = yc_utf8_ceil(name, len, n + 1);
        if (n > 0 && n < 8) { memcpy(out, name, n); out[n] = 0; }
        else { out[0] = '#'; out[1] = 0; }
        return;
    }
    bool shared = false;
    for (int i = 0; i < M.nprojects && nw > 1 && !shared; i++) {
        const ui_project *o = &M.projects[i];
        if (o == p || o->bot || !o->name) continue;
        shared = !strncasecmp(o->name, w[0], wl[0]) && !isalnum((unsigned char)o->name[wl[0]]);
    }
    const char *a = nw > 1 && shared ? w[1] : w[0];
    size_t al = nw > 1 && shared ? wl[1] : wl[0];
    out[0] = (char)toupper((unsigned char)a[0]);
    if (nw > 1 && !shared) out[1] = (char)toupper((unsigned char)w[1][0]);
    else out[1] = al > 1 ? (char)tolower((unsigned char)a[1]) : 0;
    out[2] = 0;
}

static void initials(const char *name, char out[8]) {
    int n = 0;
    for (const char *s = name ? name : ""; *s && n < 2; s++)
        if (isalnum((unsigned char)*s)) out[n++] = (char)toupper((unsigned char)*s);
    if (!n) out[n++] = '#';
    out[n] = 0;
}

void ui_project_tile(cui_ctx *ui, const ui_project *p, kit_tile *t, bool hovered, cui_color under) {
    memset(t, 0, sizeof *t);
    t->key = p->id;
    t->parts = tile_parts(p->sum_running, p->sum_waiting, p->sum_review, p->sum_error);
    t->count = p->sum_waiting;
    t->marks = p->sum_marks;
    t->color = ui_badge_color(p);
    t->look = ui_pref(PREF_DOCK_TILES);
    if (p->label && *p->label) yc_snprintf(t->initials, sizeof t->initials, "%s", p->label);   /* the person's name for it (12-10) */
    else if (t->look == KIT_TILE_SOLID) initials(p->name, t->initials);   /* (as it always was) */
    else {
        initials_apart(p, t->initials);
        if (t->look == KIT_TILE_GRADIENT || t->look == KIT_TILE_GLASS)
            for (char *c = t->initials; *c; c++) *c = (char)toupper((unsigned char)*c);
    }
    const ui_project *cur = model_current_project();
    t->active = cur && cur->id == p->id;
    t->hovered = hovered;
    t->under = under;
    ui_picture pic = ui_project_picture(ui, p->id, 64, YC_PRIO_VISIBLE);   /* (64: sharp at 2x for the rail's 34, the Dock's 40) */
    t->has_picture = pic.state == UI_PIC_READY;
    t->picture = pic.tex;
    kit_tile_prepare(ui, t);
}

/* the hover card's second line: "1 waiting · 2 running", or that nothing goes on */
/* a tile's menu (right click, the rail's and the bottom Dock's): a thread, its picture or name, removed from the list.
 * What was picked: nothing, an item, or one that opened a dialog (the bottom Dock stays while it is up) */
enum { TILE_PICK_NONE, TILE_PICK_ITEM, TILE_PICK_DIALOG };
static int tile_menu(cui_ctx *ui, const ui_project *mp, bool header) {
    int picked = TILE_PICK_NONE;
    if (!header && kit_menu_item(ui, TR(cmd_new_thread), .icon = CUI_ICON_PLUS)) { ui_new_thread(mp->id, false); picked = TILE_PICK_ITEM; }
    kit_menu_separator(ui);
    if (kit_menu_item(ui, TR(dock_label_set), .icon = CUI_ICON_PENCIL)) { ui_start_tile_label(mp->id); picked = TILE_PICK_DIALOG; }   /* 12-10: its name */
    if (kit_menu_item(ui, TR(dock_picture_choose), .icon = CUI_ICON_IMAGE)) {   /* D6: its picture */
        char path[4096];
        if (cui_app_file_dialog(NULL, &(cui_file_dialog_opts){ .kind = CUI_FILE_OPEN, .title = TR(dock_picture_choose),
                                                               .filter_name = TR(dock_picture_kinds), .filter = "png;jpg;jpeg;gif;bmp;webp" }, path, sizeof path))
            ui_cmd(CMD_PROJECT_ICON, mp->id, 0, path, NULL, 0, 0);
        picked = TILE_PICK_ITEM;
    }
    if (kit_menu_item(ui, TR(dock_picture_initials), .icon = CUI_ICON_TYPE)) { ui_cmd(CMD_PROJECT_ICON, mp->id, 0, "-", NULL, 0, 0); picked = TILE_PICK_ITEM; }
    if (kit_menu_item(ui, TR(dock_picture_folder), .icon = CUI_ICON_FOLDER_OPEN)) { ui_cmd(CMD_PROJECT_ICON, mp->id, 0, NULL, NULL, 0, 0); picked = TILE_PICK_ITEM; }
    kit_menu_separator(ui);
    if (kit_menu_item(ui, TR(sidebar_remove_project), .icon = CUI_ICON_X, .danger = true)) { ui_confirm_remove_project(mp->id); picked = TILE_PICK_DIALOG; }
    return picked;
}

#define L SIDE_LABEL
static void recent_menu(cui_ctx *ui,int64_t root,const char *ignored) {
    for (int i=0;i<12 && M.recent_projects[i];i++) {
        ui_project *p=model_project(M.recent_projects[i]);
        if (!p || p->bot) continue;
        cui_push_id_int(ui,i);
        if (kit_menu_item(ui,p->name,.checked=root==p->root,.badge=ui_badge_color(p)+1)) ui_open_project(p->id);
        cui_pop_id(ui);
    }
    kit_menu_separator(ui);
    if (kit_menu_item(ui,L("清空最近记录","Clear recent"))) memset(M.recent_projects,0,sizeof M.recent_projects);
}

/* 只复用通过信任确认的项目。附加只是侧栏引用，浏览时保留当前的会话和仓库。 */
static int64_t attached_project;
static void folder_view(cui_ctx *ui,int64_t root,const char *dir) {
    ui_project *p=model_project(attached_project);
    if (!p) return;
    kit_menu_label(ui,*dir?dir:p->name);
    if (kit_menu_item(ui,L("切换至此项目","Switch to project"))) { ui_open_project(p->id); return; }
    if (*dir && kit_menu_item(ui,L("返回上一级","Parent folder"))) {
        char *path=yc_strdup(dir),*s=strrchr(path,'/');
        if (s) *s=0; else *path=0;
        ui_side_more(ui,root,path,folder_view);
        free(path); return;
    }
    kit_menu_separator(ui);
    const ui_res *r=ui_res_use((yc_rkey){RK_DIR,p->root,0,dir},YC_PRIO_VISIBLE);
    const ui_dir *d=r?r->data:NULL;
    if (!d) { kit_menu_label(ui,r && r->state==RS_ERROR?L("无法读取","Unavailable"):TR(search_running)); return; }
    for (int i=0;i<d->n;i++) {
        cui_push_id_int(ui,i);
        bool hit=kit_menu_item(ui,d->names[i],.shortcut=d->dirs[i]?"›":NULL);
        cui_pop_id(ui);
        if (!hit) continue;
        char *path=*dir?yc_printf("%s/%s",dir,d->names[i]):yc_strdup(d->names[i]);
        if (d->dirs[i]) ui_side_more(ui,root,path,folder_view);
        else {
            char *full=yc_printf("%s/%s",p->path,path);
            if (!ui_remote()) ui_cmd(CMD_FILE_OP,0,p->root,path,NULL,FILE_OP_REVEAL,0);
            else cui_set_clipboard_text(ui,full);
            free(full);
        }
        free(path); return;
    }
}

static int folder_slot(int64_t id,int64_t target) {
    for (int i=0;i<48;i++) if (M.attached[i][0]==id && M.attached[i][1]==target) return i;
    return -1;
}
static void folder_menu(cui_ctx *ui,int64_t root,const char *unused) {
    const ui_project *cur=model_current_project();
    if (!cur) return;
    for (int i=0;i<48;i++) if (M.attached[i][0]==cur->id) {
        ui_project *p=model_project(M.attached[i][1]);
        if (!p) continue;
        cui_push_id_int(ui,i);
        if (kit_menu_item(ui,p->name,.shortcut="›",.badge=ui_badge_color(p)+1)) {
            attached_project=p->id;
            ui_side_more(ui,root,"",folder_view);
        }
        cui_pop_id(ui);
    }
    kit_menu_label(ui,L("勾选附加目录，取消仅移除引用","Toggle linked folders"));
    for (int i=0;i<M.nprojects;i++) {
        const ui_project *p=&M.projects[i];
        if (p->bot || p->id==cur->id) continue;
        int slot=folder_slot(cur->id,p->id);
        cui_push_id_int(ui,i+48);
        if (kit_menu_item(ui,p->name,.checked=slot>=0)) {
            if (slot>=0) M.attached[slot][0]=M.attached[slot][1]=0;
            else for (int j=0;j<48;j++) if (!M.attached[j][0] || !model_project(M.attached[j][1]) || !model_project(M.attached[j][0])) {
                M.attached[j][0]=cur->id; M.attached[j][1]=p->id; break;
            }
        }
        cui_pop_id(ui);
    }
    if (kit_menu_item(ui,TR(sidebar_add_project))) ui_add_project();
    if (kit_menu_item(ui,L("管理远程连接…","Manage connections…"))) ui_remote_open("manage");
}

void ui_dock_project_items(cui_ctx *ui, const ui_project *cur) {
    const ui_project *list[UI_DOCK_PROJECTS];
    int n = ui_dock_projects(list, UI_DOCK_PROJECTS);
    for (int i = 0; i < n; i++) {
        const ui_project *p = list[i];
        cui_push_id_int(ui, (int)p->id);
        if (kit_menu_item(ui, p->name, .checked = p == cur, .badge = ui_badge_color(p) + 1,
                          .keys = i < 9 ? UI_K_PROJECT_1 + i : UI_K_NONE)) ui_open_project(p->id);
        cui_pop_id(ui);
    }
    if (n) kit_menu_separator(ui);
    if (kit_menu_item(ui, TR(sidebar_add_project), .icon = CUI_ICON_FOLDER_OPEN)) ui_add_project();
    if (kit_menu_item(ui,L("最近项目","Recent projects"),.shortcut="›")) ui_side_more(ui,model_current_root(),"",recent_menu);
    if (cur && kit_menu_item(ui,L("项目目录","Project folders"),.shortcut="›")) ui_side_more(ui,model_current_root(),"",folder_menu);
    if (ui_bots_on() && kit_menu_item(ui, TR(sidebar_new_bot), .icon = CUI_ICON_SPARKLES)) ui_new_bot();
    if (cur && cur->bot && ui_bot_shown(model_bot(cur->bot)) &&
        kit_menu_item(ui, TR(sidebar_bot_automations), .icon = CUI_ICON_CLOCK)) ui_bot_automations(cur->bot);
    if (cur && !cur->bot) tile_menu(ui, cur, true);
}

/* 四种位置共用一次按下到松手的状态。预览只移动图块，项目顺序由 core 在松手后统一更新。 */
static struct {
    int mode, from, to;
    int64_t project;
    double since;
    cui_vec2 down;
    float grip;                    /* 按下的位置相对图标中心的比例，放大还原后仍抓在同一处 */
    bool active, moved, cancelled, glass, sliding;
    int64_t target;
    float last, stretch;
    cui_rect target_box;
    float shift[UI_DOCK_PROJECTS];
} D;

static void drag_press(cui_ctx *ui, int mode, int64_t project, int i, int n, cui_rect tile) {
    if (n < 2 || D.mode || tile.w <= 0 || tile.h <= 0 || !cui_mouse_clicked(ui, CUI_MOUSE_LEFT) || !cui_mouse_down(ui, CUI_MOUSE_LEFT)) return;
    D.mode = mode;
    D.from = D.to = i;
    D.project = project;
    D.since = cui_time(ui);
    D.down = cui_mouse_pos(ui);
    D.grip = mode == UI_DOCK_RAIL ? (D.down.y - tile.y) / tile.h - 0.5f : (D.down.x - tile.x) / tile.w - 0.5f;
    D.glass = ui_pref(PREF_DOCK_TILES) == KIT_TILE_GLASS;
    D.last = mode == UI_DOCK_RAIL ? D.down.y : D.down.x;
    cui_request_wakeup(ui, D.glass ? GLASS_HOLD : DRAG_HOLD);
}

static bool drag_step(cui_ctx *ui, int mode, const ui_project **list, int n) {
    if (D.mode != mode) return false;
    D.target = 0;
    if (cui_key_pressed(ui, CUI_KEY_ESCAPE) || !cui_window_focused(ui) || n < 2 || D.from >= n || list[D.from]->id != D.project)
        D.cancelled = true;   /* 等这次松手，不能再当作点击 */
    if (D.cancelled) return false;
    if (!D.active && !D.sliding) {
        cui_vec2 m = cui_mouse_pos(ui);
        double left = (D.glass ? GLASS_HOLD : DRAG_HOLD) - (cui_time(ui) - D.since);
        float delta = mode == UI_DOCK_RAIL ? m.y - D.down.y : m.x - D.down.x;
        /* 轻扫只选择，必须原地长按后才进入排序。选定手势后不随停留时间改变。 */
        if (D.glass && left > 0 && fabsf(delta) >= DRAG_AFTER) D.sliding = true;
        else if (left <= 0 || (!D.glass && hypotf(m.x - D.down.x, m.y - D.down.y) >= DRAG_AFTER)) D.active = true;
        else cui_request_wakeup(ui, (float)left);
    }
    return D.active;
}

typedef struct { kit_tile tile; cui_rect r; } lifted_tile;

static void paint_lifted(cui_ctx *ui, cui_rect full, void *user) {
    (void)full;
    const lifted_tile *p = user;
    cui_corners corners = CUI_CORNERS(p->r.w * 0.28f);
    cui_draw_shadow(ui, p->r, corners, 10, 0, (cui_vec2){ 0, 2 }, ui_c(ui_pal()->shadow));
    if (p->tile.look == KIT_TILE_GLASS)
        cui_draw_rect(ui, p->r, corners, cui_alpha(p->tile.under, .68f));
    kit_tile_paint(ui, &p->tile, p->r);
}

/* 用未放大的等距格子命中。指针停在滚动区边缘时继续滚动，静止长按不会把列表带走。 */
static void drag_place(cui_ctx *ui, int n, const kit_tile *tile, cui_rect first, float pitch, cui_rect view, cui_scroll_info si) {
    if (pitch <= 0 || first.w <= 0) { D.cancelled = true; return; }
    bool rail = D.mode == UI_DOCK_RAIL;
    cui_vec2 m = cui_mouse_pos(ui);
    float pos = rail ? m.y : m.x, size = first.w;
    float start = rail ? view.y : view.x, span = rail ? view.h : view.w;
    float origin = (rail ? first.y : first.x) + size / 2;
    float center = pos - D.grip * size;
    if (fabsf(pos - (rail ? D.down.y : D.down.x)) >= DRAG_AFTER) D.moved = true;
    if (span > 0) {
        float edge = fminf(36, span / 3);
        float speed = 0;
        if (pos < start + edge) speed = fmaxf(-1, (pos - start) / edge - 1);
        if (pos > start + span - edge) speed = fminf(1, 1 - (start + span - pos) / edge);
        float scroll = rail ? si.y : si.x;
        float limit = rail ? si.content_h - si.view_h : si.content_w - si.view_w;
        if (D.moved && limit > 0 && speed && cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
            float next = fmaxf(0, fminf(limit, scroll + speed * 30));
            if (rail) cui_scroll_to(ui, "dock-rail-scroll", next);
            else cui_scroll_to_x(ui, "dock-scroll", next);
            if (next != scroll) cui_request_wakeup(ui, 0);
        }
        center = fmaxf(start + size / 2, fminf(start + span - size / 2, center));
    }
    center = fmaxf(origin, fminf(origin + (n - 1) * pitch, center));
    D.to = D.moved ? (int)roundf((center - origin) / pitch) : D.from;
    float side = roundf(size * (D.glass ? 1.5f : 1.1f));
    float x = rail ? first.x + size / 2 : center, y = rail ? center : first.y + size / 2;
    lifted_tile lift = { *tile, { roundf(x - side / 2), roundf(y - side / 2), side, side } };
    cui_paint_overlay(ui, paint_lifted, &lift, sizeof lift);
}

static float drag_shift(cui_ctx *ui, int i, float pitch) {
    float dest = i > D.from && i <= D.to ? -pitch : i < D.from && i >= D.to ? pitch : 0;
    float *x = &D.shift[i];
    if (!ui_motion_on() || fabsf(dest - *x) < 0.5f) *x = dest;
    else {
        *x += (dest - *x) * fminf(1, 24 * cui_delta_time(ui));
        cui_request_wakeup(ui, 0);
    }
    return roundf(*x);
}

/* 滑动时让原生玻璃沿指针移动，底下的项目仍由 Dock 自己放大。 */
static void paint_slide(cui_ctx *ui, cui_rect full, void *user) {
    (void)full;
    kit_project_glass(ui, *(const cui_rect *)user, D.project, cui_time(ui));
}

static void slide_over(cui_ctx *ui, int64_t id, cui_rect tile) {
    if (!D.sliding || D.cancelled || !id || tile.w <= 0 || tile.h <= 0) return;
    if (D.mode != UI_DOCK_RAIL) {
        cui_vec2 m = cui_mouse_pos(ui);
        float gap = fabsf(m.x - tile.x - tile.w * .5f);
        if (gap > tile.w * .5f + 4 || m.y < tile.y - 4 || m.y > tile.y + tile.h + 4) return;
        if (D.target && gap >= fabsf(m.x - D.target_box.x - D.target_box.w * .5f)) return;
    }
    D.target = id;
    D.target_box = tile;
}

static void slide_lens(cui_ctx *ui) {
    bool rail = D.mode == UI_DOCK_RAIL;
    cui_rect tile = D.target_box;
    cui_vec2 m = cui_mouse_pos(ui);
    float pos = rail ? m.y : m.x;
    float dt = cui_delta_time(ui);
    float speed = fminf(1, fabsf(pos - D.last) / fmaxf(8, dt * 1000));
    D.last = pos;
    D.stretch = fmaxf(speed, D.stretch * expf(-dt / .055f));
    float size = fminf(tile.w, tile.h);
    float extra = size * (.08f + .18f * D.stretch);
    float w = size + (rail ? 4 : extra), h = size + (rail ? extra : 4);
    float x = rail ? tile.x + tile.w / 2 : m.x, y = rail ? m.y : tile.y + tile.h / 2;
    cui_rect lens = { x - w / 2, y - h / 2, w, h };
    cui_paint_overlay(ui, paint_slide, &lens, sizeof lens);
    if (D.stretch > .02f) cui_request_wakeup(ui, 0);
}

static bool drag_end(cui_ctx *ui) {
    if (D.active && !D.cancelled) cui_set_cursor(ui, CUI_CURSOR_MOVE);
    if (cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
        if (D.target && !D.cancelled && ui_motion_on()) slide_lens(ui);
        return false;
    }
    const ui_project *cur = model_current_project();
    bool pick = D.sliding && !D.cancelled && D.target && (!cur || cur->id != D.target) && model_project(D.target);
    if (pick) ui_open_project(D.target);
    if (D.active && !D.cancelled && D.to != D.from) {
        const ui_project *list[UI_DOCK_PROJECTS];
        int n = ui_dock_projects(list, UI_DOCK_PROJECTS);
        int before = D.to > D.from ? D.to + 1 : D.to;  /* 往后拖时先扣掉原来的格子 */
        yc_msg *mv = yc_msg_new(CMD_PROJECT_MOVE);
        mv->project = D.project;
        mv->ver = before < n ? (uint64_t)list[before]->id : 0;
        yc_core_send(mv);
    }
    memset(&D, 0, sizeof D);
    cui_request_wakeup(ui, 0);
    return pick;
}

/* ---- the rail ---- */

static struct {
    int64_t hot, card_for, menu_for;   /* the tile under the pointer, the card's, the menu's (project ids) */
    double hot_since;
    cui_rect card_anchor;
    float shift[UI_DOCK_PROJECTS + 1];
    cui_rect hovered;
    struct { cui_rect box; cui_id id; int index; } wings[UI_DOCK_PROJECTS];
    int nwing, index, count;
    int drawn;                         /* self test: tiles prepared the last frame it was built in */
    uint64_t built;                    /* ...that frame */
    bool card_seen;                    /* self test: its card open, as its build saw it (ids hash the scope they are asked in) */
} R;

typedef struct {
    int lo, hi, drag;
    float dy[UI_DOCK_PROJECTS], side[UI_DOCK_PROJECTS];
    kit_tile t[UI_DOCK_PROJECTS];      /* (lo..hi only) */
} rail_paint;

typedef struct { kit_tile tile; cui_rect box, view; } rail_zoom;

/* 只有放大的项目画出 52 点的项目列，仍然服从滚动区域的上下边界。 */
static void paint_rail_zoom(cui_ctx *ui, cui_rect full, void *user) {
    (void)full;
    const rail_zoom *z = user;
    cui_push_clip(ui, z->view);
    kit_tile_paint(ui, &z->tile, z->box);
    cui_pop_clip(ui);
}

static void paint_rail(cui_ctx *ui, cui_rect r, void *user) {
    const rail_paint *p = user;
    for (int i = p->lo; i < p->hi; i++) {
        if (i == p->drag || p->side[i] > RAIL_TILE) continue;
        float y = r.y + i * RAIL_ROW + p->dy[i] + (RAIL_ROW - RAIL_TILE) / 2;
        kit_tile_paint(ui, &p->t[i], (cui_rect){ r.x + (RAIL_W - RAIL_TILE) / 2, y, p->side[i], p->side[i] });
    }
}

/* 以静止格子计算放大，按变形后的边界命中。拖动排序时回到固定行距。 */
static int rail_zoom_rows(cui_ctx *ui, rail_paint *rp, cui_rect area, int n, int slots, bool over, bool dragging) {
    float y = cui_mouse_pos(ui).y - area.y;
    float focus = fmaxf(.5f, fminf(n - .5f, y / RAIL_ROW));
    float step = dragging || !ui_motion_on() ? 1 : fminf(1, 38 * cui_delta_time(ui));
    for (int i = rp->lo; i <= rp->hi; ++i) {
        float wanted = over && !dragging ? (KIT_DOCK_MAGNIFY - 1) * RAIL_TILE * cui_dock_shift(i, slots, focus) : 0;
        float *shift = &R.shift[i];
        if (fabsf(wanted - *shift) < .05f || step == 1) *shift = wanted;
        else { *shift += step * (wanted - *shift); cui_request_wakeup(ui, 0); }
    }
    int hot = -1;
    for (int i = rp->lo; i < rp->hi; ++i) {
        float a = R.shift[i], b = R.shift[i + 1];
        rp->dy[i] = dragging ? drag_shift(ui, i, RAIL_ROW) : a;
        rp->side[i] = RAIL_TILE + b - a;
        if (over && y >= i * RAIL_ROW + a && y < (i + 1) * RAIL_ROW + b) hot = i;
    }
    return hot;
}

static void rail_click(cui_ctx *ui, cui_canvas_result hit, int64_t id) {
    if (!id) return;
    if (hit.pressed) drag_press(ui, UI_DOCK_RAIL, id, R.index, R.count, R.hovered);
    if (hit.clicked && !D.active && !D.sliding && !D.cancelled && (!D.mode || D.project == id)) {
        const ui_project *p = model_project(id);
        if (p && !ui_winter_pick(p, R.hovered, cui_mouse_pos(ui))) ui_open_project(id);
    }
}

float ui_dock_rail_width(cui_ctx *ui) {
    float k = kit_fold_progress(ui, "dock-rail", ui_dock_mode(ui) == UI_DOCK_RAIL);
    return k > 0.002f ? roundf(RAIL_W * k) : 0;
}

void ui_dock_rail(cui_ctx *ui) {
    R.drawn = 0;
    float w = ui_dock_rail_width(ui);
    if (w <= 0) return;
    bool rail = ui_dock_mode(ui) == UI_DOCK_RAIL;
    if (R.built + 1 < cui_frame_count(ui)) {
        cui_popover_close(ui, "dock-card");
        R.hot = 0;
        R.nwing = 0;
        memset(R.shift, 0, sizeof R.shift);
    }
    R.built = cui_frame_count(ui);
    const ui_project *list[UI_DOCK_PROJECTS];
    int n = ui_dock_projects(list, UI_DOCK_PROJECTS);
    cui_color under = ui_c(ui_pal()->sidebar_bg);
    cui_column(ui, .id = "dock-rail", .glass = true, .width = CUI_PX(w), .height = CUI_FILL, .clip = true, .bg = under) {
        cui_column(ui, .width = CUI_PX(RAIL_W), .height = CUI_FILL) {
            cui_box(ui, .width = CUI_FILL, .height = CUI_PX(RAIL_TOP - UI_TOP_INSET)) { ui_drag_area(ui, "dock-rail-drag", CUI_FILL); }
            /* the tiles, scrolling: as high as they are, at most what is left above the "+" */
            cui_scroll_info si = cui_scroll_get(ui, "dock-rail-scroll");
            float content = n * RAIL_ROW, view = si.view_h > 0 ? si.view_h : content;
            int lo = (int)floorf(si.y / RAIL_ROW) - 1, hi = (int)ceilf((si.y + view) / RAIL_ROW) + 1;
            if (lo < 0) lo = 0;
            if (hi > n) hi = n;
            static rail_paint paint_buf;   /* (one rail: no allocation a frame; ui_painted copies it) */
            rail_paint *rp = &paint_buf;
            rp->lo = lo; rp->hi = hi; rp->drag = -1;
            cui_rect area = cui_get_rect(ui, cui_make_id(ui, "dock-rail-tiles"));
            cui_rect clip = cui_get_rect(ui, cui_make_id(ui, "dock-rail-scroll"));
            clip.w += 28;
            bool wing = false;
            for (int i = 0; i < R.nwing; i++) if (R.wings[i].id == cui_hovered_id(ui)) wing = true;
            bool over = rail && area.w > 0 && (wing || ui_hovering(ui, "dock-rail-tiles"));
            bool dragging = rail && drag_step(ui, UI_DOCK_RAIL, list, n);
            /* 下方有空位时允许末尾向下延展，项目多到要滚动时固定首尾。 */
            float limit = fmaxf(RAIL_ROW, cui_viewport_size(ui).y - RAIL_TOP - UI_STATUS - 2 * RAIL_ROW);
            int slots = (int)(limit / RAIL_ROW);
            if (slots < n) slots = n;
            int hot = rail_zoom_rows(ui, rp, area, n, slots, over, dragging);
            R.index = hot;
            R.count = n;
            R.nwing = 0;
            R.hovered = (cui_rect){ 0 };
            cui_rect tile = { area.x + (RAIL_W - RAIL_TILE) / 2, area.y + (RAIL_ROW - RAIL_TILE) / 2, RAIL_TILE, RAIL_TILE };
            if (dragging) {
                rp->drag = D.from;
                ui_project_tile(ui, list[D.from], &rp->t[D.from], false, under);
                drag_place(ui, n, &rp->t[D.from], tile, RAIL_ROW, cui_get_rect(ui, cui_make_id(ui, "dock-rail-scroll")), si);
                R.drawn++;
            }
            for (int i = lo; i < hi; i++) {
                if (i == rp->drag) continue;
                ui_project_tile(ui, list[i], &rp->t[i], i == hot && !dragging, under);
                cui_rect box = { tile.x, tile.y + i * RAIL_ROW + rp->dy[i], rp->side[i], rp->side[i] };
                if (box.w > RAIL_TILE) {
                    rail_zoom z = { rp->t[i], box, clip };
                    cui_paint_overlay(ui, paint_rail_zoom, &z, sizeof z);
                    float x = area.x + RAIL_W, y = fmaxf(clip.y, box.y);
                    float right = box.x + box.w, bottom = fminf(clip.y + clip.h, box.y + box.h);
                    if (rail && right > x && bottom > y) {
                        R.wings[R.nwing].box = (cui_rect){ x, y, right - x, bottom - y };
                        R.wings[R.nwing++].index = i;
                    }
                }
                if (i == hot) R.hovered = box;
                R.drawn++;
            }
            if (slots > n) content += R.shift[n];
            cui_box(ui, .id = "dock-rail-scroll", .width = CUI_FILL, .height = CUI_PX(content), .max_height = limit, .scroll_y = true) {
                cui_canvas_result r = ui_painted(ui, "dock-rail-tiles", CUI_PX(RAIL_W), CUI_PX(content), paint_rail, rp, sizeof *rp);
                tile = R.hovered;
                int64_t hid = hot >= 0 ? list[hot]->id : 0;
                if (rail) {
                    rail_click(ui, r, hid);
                    slide_over(ui, hid, R.hovered);
                }
                if (!D.mode && hot >= 0 && cui_mouse_clicked(ui, CUI_MOUSE_RIGHT)) {
                    R.menu_for = list[hot]->id;
                    if (wing) cui_popover_open(ui, "dock-rail-menu");
                }
                if (!D.mode) kit_context_menu(ui, "dock-rail-menu") { const ui_project *mp = model_project(R.menu_for); if (mp) tile_menu(ui, mp, false); }
                if (hot >= 0) cui_set_cursor(ui, CUI_CURSOR_HAND);
                /* the hover card: after resting on a tile; from one to the next at once while it is open */
                if (D.mode) cui_popover_close(ui, "dock-card");
                bool card_open = cui_popover_is_open(ui, "dock-card");
                R.card_seen = card_open;
                if (hid != R.hot) { R.hot = hid; R.hot_since = cui_time(ui); }
                if (hid && !D.mode && (card_open || cui_time(ui) - R.hot_since >= UI_DOCK_CARD_DELAY)) {
                    R.card_for = hid;
                    R.card_anchor = tile;
                    if (!card_open) cui_popover_open(ui, "dock-card");
                } else if (hid && !D.mode && !card_open) cui_request_wakeup(ui, (float)(UI_DOCK_CARD_DELAY - (cui_time(ui) - R.hot_since)));
                const ui_project *cp = model_project(R.card_for);
                kit_popover(ui, "dock-card", .hover = true, .anchor = R.card_anchor, .placement = CUI_PLACE_RIGHT_START, .width = fminf(352, cui_viewport_size(ui).x - 16), .pad = 6, .gap = 5) {
                    if (cp && ui_dock_card(ui, cp)) cui_popover_close(ui, "dock-card");
                }
            }
            cui_row(ui, .width = CUI_FILL, .height = CUI_PX(RAIL_ROW), .justify = CUI_JUSTIFY_CENTER, .align = CUI_ALIGN_CENTER) {
                if (ui_icon_button(ui, "dock-add", ICON_PLUS, UI_BUTTON, TR(sidebar_add_project))) ui_add_project();
            }
            ui_drag_area(ui, "dock-rail-rest", CUI_FILL);
        }
    }
}

int ui_dock_test_rail(cui_ctx *ui) { return R.built + 1 >= cui_frame_count(ui) ? R.drawn : 0; }   /* (built this frame or the last) */
bool ui_dock_test_card(void) { return R.card_seen; }

/* 只接管伸出项目列的可见部分，不遮住旁边的会话按钮。 */
static void rail_wing(cui_ctx *ui) {
    if (R.built != cui_frame_count(ui)) return;
    for (int i = 0; i < R.nwing; i++) {
        cui_rect r = R.wings[i].box;
        cui_push_id_int(ui, R.wings[i].index);
        cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .pad_left = r.x, .pad_top = r.y) {
            R.wings[i].id = cui_make_id(ui, "dock-rail-wing");
            cui_canvas_result hit = ui_painted(ui, "dock-rail-wing", CUI_PX(r.w), CUI_PX(r.h), NULL, NULL, 0);
            if (R.index == R.wings[i].index) rail_click(ui, hit, R.hot);
        }
        cui_pop_id(ui);
    }
}

/* ---- the bottom Dock (D5): a handle in the status bar's middle, the Dock coming up over it ----
 *
 * 12-10: the Dock is a layer of the window (ui_dock_layer, over the layout in a CUI_STACK), not a popover: CUI closes
 * every popover when a menu opens or an item in one is picked, so a tile's right-click menu took the Dock with it. As a
 * layer it stays while its menu is open, after an item is picked and while a dialog the menu opened is up; menus and
 * cards stay popovers, over it. When it comes and goes is this file's: open on the handle (resting, a click, ⌘⌥0),
 * kept while the pointer is on the handle, the Dock or its card, or a menu or dialog from it is up; shut DOCK_LEAVE
 * after all that ends, at once on Esc, a click elsewhere, a tile, a thread in the card or "+". */

#define HANDLE_DWELL 0.12      /* resting on the handle this long opens it (crossing the bar does not) */
#define HANDLE_FAST 0.6f       /* points a millisecond: faster than this over the handle, crossing it */
#define HANDLE_DOTS 16         /* a dot a project, in the Dock's order (the Nth dot is the Nth tile); past it "+N" */
#define HANDLE_DOTS_NARROW 6   /* a status bar narrower than 600 */
#define HANDLE_DOT_R 3.5f      /* a dot (12-11: 7 across, was 5: hard to see) */
#define HANDLE_STEP 12.0f      /* from one dot to the next */
#define HANDLE_TURN 6.28318531f
#define HANDLE_H 20.0f
#define DOCK_GROW 28.0f       /* room above the Dock for a tile growing (40 x 1.6 = 64, 24 more, and its ring) */
#define DOCK_LEAVE 0.25        /* the pointer off the handle, the Dock and its card this long: it goes */
#define DOCK_RISE 8.0f         /* coming up: from this far below */
#define HANDLE_PING 0.9        /* a project starting to wait while the Dock is shut: a ring going out from the handle */

static struct {
    double on_since, moved_at, ping_at;
    cui_vec2 last;
    int waiting_was;           /* every project's waiting count, last frame: a rise pings the handle */
    bool shown, opened;        /* self tests: the handle painted, the Dock open, last frame */
    int tiles;                 /* self test: tiles in the Dock last frame */
    float dock_w;              /* self test: the Dock's width as laid out */
    cui_rect dock_r;           /* its rectangle, as laid out last frame (the pointer on it keeps it) */
    double build_ms;           /* self test: the longest build of the open Dock since the last call */
    int pings;                 /* self test: the handle's pings since the last call */
    int64_t hot, card_for;     /* the tile under the pointer, the card's (project ids) */
    double hot_since;
    cui_rect card_anchor;      /* the card's tile, as laid out (it grows) */
    cui_rect card_r;           /* the card, as laid out last frame (zero when shut) */
    bool open;                 /* wanted open: the layer comes up, or goes down when false */
    bool live, top, wait_leave;
    int mode;
    cui_rect input;
    float inset;               /* 从对应窗沿到展开层的距离 */
    bool sticky;               /* opened by ⌘⌥0, or a menu item picked or its dialog closed: it stays until the pointer has
                                  been on it and left (or Esc, a click elsewhere) */
    bool met;                  /* the pointer has been on the handle, the Dock or the card since then */
    double out_since;          /* the pointer off all of it since (0: on it, or held) */
    bool menu, menu_was;       /* a tile's menu built this frame, last frame */
    int64_t menu_for;          /* its project */
    float hold_x;              /* the pointer's x as the menu opened: the tiles stay grown about it */
    bool dialog;               /* a dialog opened from the menu (a name, the removal) is up: it stays */
    bool add;                  /* "+" clicked: add a project once it is shut */
    bool card_seen;            /* self test: its card open, as its build saw it */
    int menu_kept;             /* self test: frames the Dock stayed open with its menu open, since the last call */
} B;

/* a dot: the color of its project's most pressing state (tile_state: error > waiting > review > running) */
typedef struct {
    cui_rect r;
    int n, more, more_state, state[HANDLE_DOTS];
    bool lit, pulsing;
    float fade, ping, pulse[TILE_STATES];
} handle_paint;

static yc_color dot_color(const yc_palette *p, int st) {
    return st == TILE_WAITING ? p->warning : st == TILE_ERROR ? p->error : st == TILE_REVIEW ? p->git[YC_GIT_ADDED]
         : st == TILE_RUNNING ? p->accent : p->text_dim;
}

static bool dot_pulses(int st) { return st == TILE_WAITING || st == TILE_REVIEW; }

static float dot_phase(double now, double period) {
    return 0.5f - 0.5f * cosf(HANDLE_TURN * (float)(fmod(now, period) / period));
}

/* 同状态共用一个节拍。+N 只随待处理状态改变明暗，隐藏的运行项不要求刷新。 */
static void handle_motion(cui_ctx *ui, handle_paint *h, double now) {
    if (!ui_motion_on() || !cui_window_focused(ui)) return;
    bool spin = false;
    h->pulsing = dot_pulses(h->more_state);
    for (int i = 0; i < h->n; i++) {
        if (h->state[i] == TILE_RUNNING) spin = true;
        if (dot_pulses(h->state[i])) h->pulsing = true;
    }
    if (h->pulsing) {
        h->pulse[TILE_WAITING] = dot_phase(now, 1.6);
        h->pulse[TILE_REVIEW] = dot_phase(now, 2.4);
    }
    if (spin || h->pulsing) cui_request_wakeup(ui, 1.0f / 30.0f);
}

/* 侧聊和项目 Dock 共用状态圆点。负值代表常亮，不做未读呼吸动画。 */
void ui_dock_dot(cui_ctx *ui, cui_vec2 at, int st, float fade, float pulse) {
    cui_color c = cui_alpha(ui_c(dot_color(ui_pal(), st)), fade);
    if (st == TILE_RUNNING) {
        /* 静止时缺口朝上；中心线半径 3.25，外径 8。 */
        float start = -HANDLE_TURN / 8;
        if (ui_motion_on() && cui_window_focused(ui)) start += HANDLE_TURN * (float)fmod(cui_time(ui), 1.0);
        cui_draw_arc(ui, at, 3.25f, 0, HANDLE_TURN, 1.5f, cui_alpha(c, 0.22f));
        cui_draw_arc(ui, at, 3.25f, start, start + 0.75f * HANDLE_TURN, 1.5f, c);
    } else if (pulse >= 0 && dot_pulses(st)) {
        float t = pulse;
        cui_draw_circle(ui, at, HANDLE_DOT_R + 2 * t, cui_alpha(c, 0.18f * t));
        cui_draw_circle(ui, at, 3 + 0.75f * t, cui_alpha(c, 0.6f + 0.4f * t));
    } else {
        cui_draw_circle(ui, at, HANDLE_DOT_R, st == TILE_IDLE ? cui_alpha(c, 0.55f) : c);
    }
}

static void paint_handle(cui_ctx *ui, cui_rect window, void *user) {
    (void)window;
    const handle_paint *h = user;
    const yc_palette *p = ui_pal();
    cui_color bg = ui_c(p->hover);
    bg.a = (uint8_t)(bg.a * h->fade * (h->lit ? 1 : 0));
    if (h->lit) cui_draw_rect(ui, h->r, CUI_CORNERS(h->r.h / 2), bg);
    if (h->ping > 0 && h->ping < 1) {   /* the ring going out, in the warning color */
        cui_color c = ui_c(p->warning);
        c.a = (uint8_t)(c.a * 0.7f * (1 - h->ping) * h->fade);
        float e = 10 * h->ping;
        cui_draw_rect_border(ui, (cui_rect){ h->r.x - e, h->r.y - e, h->r.w + 2 * e, h->r.h + 2 * e }, CUI_CORNERS(h->r.h / 2 + e), (cui_color){ 0 }, c, 1.5f);
    }
    float x = h->r.x + 10, cy = h->r.y + h->r.h / 2;
    if (!h->n) ui_icon_plus(ui, x, cy, 8, ui_c(p->text_dim));
    for (int i = 0; i < h->n; i++) {
        cui_vec2 at = { x + HANDLE_STEP / 2 - 1, cy };
        int st = h->state[i];
        ui_dock_dot(ui, at, st, h->fade, h->pulsing ? h->pulse[st] : -1);
        x += HANDLE_STEP;
    }
    if (h->more) {
        char n[16];
        yc_snprintf(n, sizeof n, "+%d", h->more);
        cui_color c = ui_c(dot_color(p, h->more_state));   /* (colored as the most pressing of the ones it stands for) */
        if (h->pulsing && dot_pulses(h->more_state)) c = cui_alpha(c, 0.6f + 0.4f * h->pulse[h->more_state]);
        c.a = (uint8_t)(c.a * h->fade);
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x + 2, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, h->r.y, h->r.h) }, c, n, -1);
    }
}

/* 圆点跟输入框在同一列排版。绘制用本帧坐标，输入命中和弹层沿用 CUI 的上一帧布局。 */
static struct {
    bool built, hovered;
    cui_rect slot, handle;
    handle_paint paint;
} input_dock;

static void paint_input_handle(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    handle_paint h = input_dock.paint;
    if (h.r.w <= 0) return;
    h.r.x = roundf(r.x + (r.w - h.r.w) / 2);
    h.r.y = r.y;
    h.r.h = r.h;
    input_dock.handle = h.r;
    paint_handle(ui, r, &h);
}

bool ui_dock_composer_begin(cui_ctx *ui) {
    if (ui_dock_mode(ui) != UI_DOCK_COMPOSER || input_dock.built) return false;
    cui_column_begin(ui, &(cui_box){ .width = CUI_FILL });
    cui_canvas_result slot = ui_painted(ui, "dock-input-handle", CUI_FILL, CUI_PX(18), paint_input_handle, NULL, 0);
    input_dock.slot = slot.rect;
    input_dock.hovered = slot.hovered;
    input_dock.built = true;
    return true;
}

cui_rect ui_dock_test_composer(void) { return input_dock.handle; }

static bool in_rect(cui_vec2 m, cui_rect r) { return r.w > 0 && m.x >= r.x && m.x < r.x + r.w && m.y >= r.y && m.y < r.y + r.h; }

static void dock_shut(void) { B.wait_leave = B.open; B.open = false; B.sticky = false; B.out_since = 0; }

/* 排序期间 Esc 归 Dock，避免同时操作聊天里的审批或问题。 */
bool ui_dock_visible(void) { return B.open || D.mode == UI_DOCK_RAIL; }

static void dock_stick(void) { B.sticky = true; B.met = false; B.out_since = 0; }

static void dock_show(bool by_key) {
    if (!B.open) { B.met = false; B.out_since = 0; }
    B.open = true;
    B.sticky = by_key;
}

/* the handle, and whether the Dock is up: the layer (ui_dock_layer) builds what this decides */
cui_rect ui_dock_handle(cui_ctx *ui, cui_rect bar) {
    B.shown = false;
    B.live = false;
    int mode = ui_dock_mode(ui);
    bool input = mode == UI_DOCK_COMPOSER && input_dock.built;
    input_dock.built = false;
    input_dock.paint.r = (cui_rect){ 0 };
    if (!input) input_dock.handle = (cui_rect){ 0 };
    if (input) {
        bar = input_dock.slot;
        if (bar.w <= 0) cui_request_wakeup(ui, 0);
    } else if (mode == UI_DOCK_COMPOSER) mode = UI_DOCK_BOTTOM;
    B.input = input ? bar : (cui_rect){ 0 };
    bool on = mode == UI_DOCK_BOTTOM || mode == UI_DOCK_TOP || input;
    if (D.mode && D.mode != mode) memset(&D, 0, sizeof D);
    if (mode == UI_DOCK_RAIL) rail_wing(ui);
    if (D.mode == UI_DOCK_RAIL) drag_end(ui);   /* 布局构建完再释放，Esc 和松手同一帧时也能拦住快捷键 */
    if (on && B.mode != mode) {
        B.top = mode == UI_DOCK_TOP;
        B.hot = 0;
        B.on_since = 0;
        B.dock_r = (cui_rect){ 0 };
        dock_shut();
    }
    B.mode = mode;
    float fade = kit_fold_progress(ui, "dock-handle", on);
    if (fade <= 0.002f || bar.w <= 0) { if (!on) dock_shut(); return (cui_rect){ 0 }; }
    if (!on) dock_shut();
    /* its dots: the projects in the Dock's order, so a dot sits where its tile will (12-10: sorting the busy ones first
     * put their dots under other tiles) */
    const ui_project *list[UI_DOCK_PROJECTS];
    int waiting = 0, n = ui_dock_projects(list, UI_DOCK_PROJECTS);
    handle_paint h;
    memset(&h, 0, sizeof h);
    int most = bar.w < (input ? 260 : 600) ? HANDLE_DOTS_NARROW : HANDLE_DOTS;
    for (int i = 0; i < n; i++) {
        const ui_project *p = list[i];
        waiting += p->sum_waiting;
        int st = tile_state(p->sum_running, p->sum_waiting, p->sum_review, p->sum_error);
        if (h.n < most) h.state[h.n++] = st;
        else if (st > h.more_state) h.more_state = st;   /* (TILE_* rise with how pressing they are) */
    }
    h.more = n - h.n;
    float w = 20 + h.n * HANDLE_STEP + (h.more ? 28 : 0);
    h.r = (cui_rect){ roundf(bar.x + (bar.w - w) / 2), roundf(bar.y + (bar.h - HANDLE_H) / 2), w, HANDLE_H };
    h.fade = fade;
    if (input) {
        h.r.y = bar.y;
        h.r.h = bar.h;
    } else if (B.top) {
        h.r.y = 0;
        h.r.h = 12;
        /* 单独命中上沿，圆点下方仍可拖动窗口或操作标题栏。 */
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(h.r.h), .justify = CUI_JUSTIFY_CENTER) {
            ui_painted(ui, "dock-top-handle", CUI_PX(w), CUI_FILL, NULL, NULL, 0);
        }
    }
    /* 上沿的触发区较矮，按圆点中心对齐，两端到图标的距离一致。 */
    float center = h.r.y + h.r.h / 2;
    B.inset = input ? cui_viewport_size(ui).y - bar.y : (B.top ? center : cui_viewport_size(ui).y - center) + HANDLE_H / 2;
    /* opening: a click; or resting on it HANDLE_DWELL, not crossing it fast */
    double now = cui_time(ui);
    if (on) handle_motion(ui, &h, now);
    cui_vec2 m = cui_mouse_pos(ui);
    bool over = in_rect(m, h.r) && (!B.top || ui_hovering(ui, "dock-top-handle")) && (!input || input_dock.hovered);
    float speed = now > B.moved_at ? hypotf(m.x - B.last.x, m.y - B.last.y) / (float)((now - B.moved_at) * 1000) : 0;
    if (m.x != B.last.x || m.y != B.last.y) { B.last = m; B.moved_at = now; }
    if (!over) { B.on_since = 0; B.wait_leave = false; }
    else if (!B.on_since || speed > HANDLE_FAST) B.on_since = now;
    if (on && over && cui_mouse_clicked(ui, CUI_MOUSE_LEFT)) { if (B.open) dock_shut(); else dock_show(false); }
    else if (on && over && !B.open && !B.wait_leave && B.on_since) {
        if (now - B.on_since >= HANDLE_DWELL) dock_show(false);
        else cui_request_wakeup(ui, (float)(HANDLE_DWELL - (now - B.on_since)));
    }
    if (over) cui_set_cursor(ui, CUI_CURSOR_HAND);
    /* staying: the pointer on the handle, the Dock (and the room above it a tile grows into) or its card; a menu or a
     * dialog from it up. Going: DOCK_LEAVE after the last of them ends; Esc, a click elsewhere at once */
    if (B.open) {
        cui_rect d = B.dock_r;
        if (d.w > 0) d = (cui_rect){ d.x - 8, d.y - (B.top ? 0 : DOCK_GROW), d.w + 16, d.h + DOCK_GROW };
        bool bridge = B.top && m.y >= h.r.h && m.y < B.inset && m.x >= d.x && m.x < d.x + d.w;
        bool pointer_on = over || in_rect(m, d) || in_rect(m, B.card_r) || (bridge && !cui_mouse_clicked(ui, CUI_MOUSE_LEFT));
        bool released = B.dialog && !ui_project_dialog_open();   /* (its button's click, its Esc: not the Dock's) */
        if (released) { B.dialog = false; dock_stick(); }
        bool held = B.menu_was || B.dialog || released || D.mode == mode;
        if (pointer_on) B.met = true;
        if (pointer_on || held || (B.sticky && !B.met)) B.out_since = 0;
        else if (B.out_since <= 0) B.out_since = now;
        else if (now - B.out_since > DOCK_LEAVE) dock_shut();
        if (B.open && B.out_since > 0) cui_request_wakeup(ui, (float)(DOCK_LEAVE - (now - B.out_since)) + 0.01f);
        if (B.open && !held && cui_key_pressed(ui, CUI_KEY_ESCAPE)) dock_shut();
        if (B.open && !held && !pointer_on && cui_mouse_clicked(ui, CUI_MOUSE_LEFT)) dock_shut();
    }
    /* a project starting to wait while it is shut: the handle pings once */
    if (waiting > B.waiting_was && !B.open && ui_motion_on()) { B.ping_at = now; B.pings++; }
    B.waiting_was = waiting;
    if (B.ping_at > 0 && now - B.ping_at < HANDLE_PING) { h.ping = (float)((now - B.ping_at) / HANDLE_PING); cui_request_wakeup(ui, 0); }
    h.lit = over || B.open;
    if (input) input_dock.paint = h;
    else cui_paint_overlay(ui, paint_handle, &h, sizeof h);
    B.shown = true;
    B.live = on;
    return B.top || input ? (cui_rect){ 0 } : h.r;
}

static void paint_nothing(cui_ctx *ui, cui_rect r, void *user) { (void)ui; (void)r; (void)user; }

/* the Dock: the tiles, growing under the pointer, within the window; over the layout, its last part (ui_window). The
 * room it takes (and the room above it a tile grows into) takes the clicks; the rest of the layer lets them through */
void ui_dock_layer(cui_ctx *ui) {
    B.opened = false;
    B.tiles = 0;
    int mode = B.mode;
    if (mode != UI_DOCK_RAIL && D.mode == mode && (!B.open || !B.live)) memset(&D, 0, sizeof D);
    bool was_menu = B.menu;
    B.menu_was = B.menu;
    B.menu = false;
    float t = kit_ease_progress(ui, "dock-bottom-open", B.live && B.open);
    if (t <= 0.002f || !B.live) {
        if (t <= 0.002f) { B.dock_r = (cui_rect){ 0 }; B.card_r = (cui_rect){ 0 }; B.menu_was = false; }
        if (B.card_for) cui_popover_close(ui, "dock-bottom-card");
        B.card_for = 0;
        return;
    }
    const ui_project *list[UI_DOCK_PROJECTS];
    int n = ui_dock_projects(list, UI_DOCK_PROJECTS);
    double now = cui_time(ui);
    float vw = cui_viewport_size(ui).x;
    cui_color under = ui_c(ui_pal()->popup_bg);
    bool shut = false, add = false;   /* a tile clicked, a thread in the card picked, "+": the Dock goes */
    int64_t hid = 0;
    cui_rect hr = { 0 };
    double t0 = yc_now();
    float inset = roundf(B.inset - DOCK_RISE * (1 - t));
    float width = vw - 40;
    float left_pad = 0, right_pad = 0;
    if (B.input.w > 0) {
        left_pad = fmaxf(0, B.input.x);
        right_pad = fmaxf(0, vw - B.input.x - B.input.w);
        width = B.input.w;
    } else if (B.top) {
        /* 展开层进入标题栏，两侧给窗控和导航留位。项目多时沿用横向滚动。 */
        cui_rect drag = cui_get_rect(ui, cui_make_id(ui, "win-drag"));
        float edge;
        if (drag.w > 0) edge = fmaxf(drag.x, vw - drag.x - drag.w);
        else {
            cui_rect nav = cui_get_rect(ui, cui_make_id(ui, M.sidebar_shown ? "drag-m" : "drag-r"));
            cui_rect title = cui_get_rect(ui, cui_make_id(ui, "drag-page"));
            edge = fmaxf(cui_app_titlebar_buttons_end(NULL), nav.x);
            if (!M.panel_open && title.w > 1) edge = fmaxf(edge, vw - title.x - title.w);
        }
        width = fmaxf(68, fminf(width, vw - 2 * (edge + UI_MARGIN)));
    }
    cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = B.top ? CUI_JUSTIFY_START : CUI_JUSTIFY_END,
            .pad_left = left_pad, .pad_right = right_pad, .pad_top = B.top ? inset : 0, .pad_bottom = B.top ? 0 : inset, .opacity = t) {
        cui_push_disabled(ui, !B.open);   /* (going down: nothing in it answers) */
        cui_box(ui, .dir = CUI_STACK) {
            /* the floor: the Dock's rectangle and the room above it, so a click there is not the editor's under it */
            ui_painted(ui, "dock-floor", CUI_PX(B.dock_r.w), CUI_PX(B.dock_r.h > 0 ? B.dock_r.h + DOCK_GROW : 0), paint_nothing, NULL, 0);
            cui_column(ui) {
                if (!B.top) cui_gap(ui, DOCK_GROW);
                B.opened = B.open;
                B.dock_r = cui_get_rect(ui, cui_make_id(ui, "dock"));   /* (as laid out last frame) */
                B.dock_w = B.dock_r.w;
                bool dragging = drag_step(ui, mode, list, n);
                kit_dock_begin(ui, "dock", &(kit_dock_opts){ .size = DOCK_TILE, .max_width = width, .scroll = true, .hold = was_menu,
                                                           .hold_x = B.hold_x, .top = B.top, .sorting = dragging });
                float pitch = 0;
                if (dragging) {
                    /* 取未放大的格子。滚动时也不能用正在变大的图标推算落点。 */
                    cui_rect first = cui_dock_rest(ui, 0);
                    cui_rect view = cui_get_rect(ui, cui_make_id(ui, "dock-scroll"));
                    pitch = cui_dock_rest(ui, 1).x - first.x;
                    kit_tile lifted;
                    ui_project_tile(ui, list[D.from], &lifted, false, under);
                    drag_place(ui, n, &lifted, first, pitch, view, cui_scroll_get(ui, "dock-scroll"));
                }
                for (int i = 0; i < n; i++) {
                    kit_tile t1;
                    bool lifted = dragging && i == D.from;
                    if (!lifted) ui_project_tile(ui, list[i], &t1, false, under);
                    cui_push_id_int(ui, (int)list[i]->id);
                    bool clicked = kit_dock_tile(ui, lifted ? NULL : &t1, dragging ? drag_shift(ui, i, pitch) : 0);
                    if (B.open && !was_menu && cui_last_hovered(ui)) drag_press(ui, mode, list[i]->id, i, n, cui_last_rect(ui));
                    if (D.sliding) slide_over(ui, list[i]->id, cui_last_rect(ui));
                    if (clicked && !dragging && !D.sliding && !D.cancelled) {
                        if (!ui_winter_pick(list[i], cui_last_rect(ui), cui_mouse_pos(ui))) ui_open_project(list[i]->id);
                        shut = true;
                    }   /* (no tooltip: the card names it) */
                    if (cui_last_hovered(ui)) { hid = list[i]->id; hr = cui_last_rect(ui); }
                    /* its menu (12-10: as the rail's): the Dock stays while it is open, and after an item is picked */
                    if (!D.mode && B.top && cui_last_hovered(ui) && cui_mouse_clicked(ui, CUI_MOUSE_RIGHT)) cui_popover_open(ui, "tile-menu");
                    if (!D.mode && (B.top ? kit_menu_begin_ex(ui, "tile-menu", &(kit_menu_opts){ .placement = CUI_PLACE_BOTTOM, .width = 220 })
                              : kit_context_menu_begin(ui, "tile-menu"))) {
                        if (!was_menu || B.menu_for != list[i]->id) B.hold_x = cui_mouse_pos(ui).x;   /* (just opened, on this tile) */
                        B.menu = true;
                        B.menu_for = list[i]->id;
                        int picked = tile_menu(ui, list[i], false);
                        if (picked != TILE_PICK_NONE) dock_stick();   /* (the pointer is on the menu, off the Dock) */
                        if (picked == TILE_PICK_DIALOG) B.dialog = true;
                        kit_menu_end(ui);
                    }
                    cui_pop_id(ui);
                    B.tiles++;
                }
                if (kit_dock_add(ui, D.mode ? NULL : TR(sidebar_add_project)) && !D.mode) { shut = true; add = true; }   /* a project added: after the Dock goes */
                kit_dock_end(ui);
                if (B.top) cui_gap(ui, DOCK_GROW);
            }
        }
        cui_pop_disabled(ui);
    }
    /* the hover card over a tile, as the rail's: after resting on it, from one to the next at once while it is open;
     * none while a menu is open */
    bool card_open = cui_popover_is_open(ui, "dock-bottom-card");
    if (B.menu || !B.open || D.mode) { hid = 0; if (card_open) { cui_popover_close(ui, "dock-bottom-card"); card_open = false; } }
    if (D.mode == mode && drag_end(ui)) shut = true;
    B.card_seen = card_open;
    if (hid != B.hot) { B.hot = hid; B.hot_since = now; }
    if (hid && (card_open || now - B.hot_since >= UI_DOCK_CARD_DELAY)) {
        B.card_for = hid;
        B.card_anchor = hr;
        if (!card_open) cui_popover_open(ui, "dock-bottom-card");
    } else if (hid && !card_open) cui_request_wakeup(ui, (float)(UI_DOCK_CARD_DELAY - (now - B.hot_since)));
    B.card_r = card_open ? cui_get_rect(ui, cui_make_id(ui, "dock-bottom-card")) : (cui_rect){ 0 };
    const ui_project *cp = model_project(B.card_for);
    kit_popover(ui, "dock-bottom-card", .hover = true, .anchor = B.card_anchor, .placement = B.top ? CUI_PLACE_BOTTOM : CUI_PLACE_TOP, .width = fminf(352, cui_viewport_size(ui).x - 16), .pad = 6, .gap = 5) {
        if (cp && ui_dock_card(ui, cp)) shut = true;
    }
    if (B.menu && B.open) B.menu_kept++;
    if (shut) { cui_popover_close(ui, "dock-bottom-card"); dock_shut(); }
    double ms = (yc_now() - t0) * 1000;
    if (B.open && ms > B.build_ms) B.build_ms = ms;
    if (add) ui_add_project();   /* (the folder picker: the Dock going) */
}

bool ui_dock_test_bottom(int *tiles, float *width, bool *handle) { *tiles = B.tiles; *width = B.dock_w; *handle = B.shown; return B.opened; }
cui_rect ui_dock_test_rect(void) { return B.dock_r; }
cui_rect ui_dock_test_hover(bool rail) { return rail ? R.hovered : B.card_anchor; }
bool ui_dock_test_bottom_card(void) { return B.card_seen; }
double ui_dock_test_build_ms(void) { double v = B.build_ms; B.build_ms = 0; return v; }
int ui_dock_test_pings(void) { int n = B.pings; B.pings = 0; return n; }
int ui_dock_test_menu_kept(void) { int n = B.menu_kept; B.menu_kept = 0; return n; }

/* ---- keys: the Dock, the next thread waiting, a project by its place ---- */

void ui_dock_key_open(cui_ctx *ui) {
    int mode = ui_dock_mode(ui);
    if (mode == UI_DOCK_BOTTOM || mode == UI_DOCK_TOP || mode == UI_DOCK_COMPOSER) { if (B.open) dock_shut(); else dock_show(true); }
}

/* the next thread waiting for the person, across the projects (their summaries' lists, in the projects' order), after the
 * one shown; around to the first */
void ui_dock_next_waiting(void) {
    int64_t ids[UI_DOCK_PROJECTS];
    int n = 0;
    for (int i = 0; i < M.nprojects && n < UI_DOCK_PROJECTS; i++) {
        const char *s = M.projects[i].sum_list;
        while (s && *s && n < UI_DOCK_PROJECTS) {
            long long th = 0;
            char kind = 0;
            if (sscanf(s, "%lld\t%c\t", &th, &kind) == 2 && kind == 'w' && model_thread(th)) ids[n++] = th;
            const char *e = strchr(s, '\n');
            s = e ? e + 1 : NULL;
        }
    }
    if (!n) return;
    int at = -1;
    for (int i = 0; i < n; i++) if (ids[i] == M.selected) at = i;
    ui_select_thread(ids[(at + 1) % n]);
}

void ui_dock_project(int place) {   /* 1..9: the docked project at that place */
    const ui_project *list[9];
    if (place > 0 && place <= ui_dock_projects(list, 9)) ui_open_project(list[place - 1]->id);
}
