/* 工作台会话区、文件区和状态栏共用的分支选择器，源自 Winc (crates/winc-app/src/view/git/picker.rs,
 * app/git/branch/picker.rs, layout/overlays.rs PickerParts::menu, Apache-2.0): over the branch item,
 * a field that finds a branch (or names a new one), then Pull, Push, Fetch, New branch and New
 * worktree, then the branches by kind: Local (open), Remote and Tags (closed), each with its count.
 * The branch checked out has a tick. A click checks a branch out (a remote one: a local branch
 * that tracks it; a tag: detached); with a name typed that no branch has, Enter makes that branch.
 *
 * The list is the folder's RK_BRANCHES (ui/res.h, gitops.c yc_git_branches): used while the card is
 * open (asked again each time it opens), and in the background for a thread whose branch is not
 * known yet (a project's browse thread). */
#include "ui/ui_internal.h"
#include "ui/res.h"
#include "text/fuzzy.h"
#include "proto/link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CARD_W 300.0f
#define ROW 24.0f       /* Winc's card: rows 24, flush */
#define GROUPS 3


static cui_rect test_card, test_list;   /* self test: where the card and its list were last frame */

static struct {
    char query[128];
    bool focus;
    bool open_at_press;       /* the card was open when the press on the item began: the click closes, not reopens */
    bool closed[GROUPS];      /* Remote and Tags start closed */
    bool inited;
    bool focused;             /* the field had the keyboard last frame */
    int64_t bench_root;       /* 从工作台标题打开时绑定当时的工作目录 */
    cui_id bench_button;
    cui_rect bench_anchor;
} BC;

static const char kinds[GROUPS] = { 'l', 'r', 't' };
#define BRANCH_VIRTUAL_AT 200   /* rows past which the list builds only those in view (and folds without motion) */
#define BRANCH_ROWS_MAX 65536   /* rows of that list; more are left out */
static const int group_names[GROUPS] = { TR_branch_local, TR_branch_remote, TR_branch_tags };

static void defaults(void) { if (!BC.inited) { BC.inited = true; BC.closed[1] = BC.closed[2] = true; } }

/* the groups folded, kept across runs (session.c "folds") */
int ui_branch_folds(bool **out, int cap) {
    defaults();
    int n = 0;
    for (int i = 0; i < GROUPS && n < cap; i++) out[n++] = &BC.closed[i];
    return n;
}

bool ui_branch_card_open(cui_ctx *ui) { return !BC.bench_root && cui_popover_is_open(ui, "branches"); }
bool ui_bench_branch_open(cui_ctx *ui, const char *id) {
    return BC.bench_root && (!id || BC.bench_button == cui_make_id(ui, id)) && cui_popover_is_open(ui, "branches");
}

static bool matches(const char *name) {
    if (!BC.query[0]) return true;
    char needle[128];
    size_t nq = yc_fuzzy_normalize(BC.query, needle, sizeof needle);
    return !nq || yc_fuzzy_score(needle, nq, name, NULL) >= 0;
}

/* an action row: its icon, its name (Winc's picker actions) */
enum { ACT_PULL, ACT_PUSH, ACT_FETCH, ACT_NEW_BRANCH, ACT_NEW_WORKTREE, ACT_CREATE, ACT_HISTORY };
typedef struct { int act; char label[160]; bool hovered; } action_paint;

static void paint_action(cui_ctx *ui, cui_rect r, void *user) {
    const action_paint *a = user;
    const yc_palette *p = ui_pal();
    if (a->hovered) cui_draw_rect(ui, (cui_rect){ r.x, r.y + 1, r.w, r.h - 2 }, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    float cx = r.x + 14, cy = r.y + r.h / 2;
    cui_color c = ui_c(p->text_muted);
    switch (a->act) {
    case ACT_PULL: {   /* an arrow to the bottom left */
        yc_stroke s[3] = { { YC_STROKE_LINE, { cx + 4, cy - 4, cx - 4, cy + 4, 0 } }, { YC_STROKE_LINE, { cx - 4, cy + 4, cx - 4, cy - 1, 0 } },
                           { YC_STROKE_LINE, { cx - 4, cy + 4, cx + 1, cy + 4, 0 } } };
        ui_stroke(ui, s, 3, YC_STROKE_W, c);
        break;
    }
    case ACT_PUSH: {   /* an arrow to the top right */
        yc_stroke s[3] = { { YC_STROKE_LINE, { cx - 4, cy + 4, cx + 4, cy - 4, 0 } }, { YC_STROKE_LINE, { cx + 4, cy - 4, cx - 1, cy - 4, 0 } },
                           { YC_STROKE_LINE, { cx + 4, cy - 4, cx + 4, cy + 1, 0 } } };
        ui_stroke(ui, s, 3, YC_STROKE_W, c);
        break;
    }
    case ACT_FETCH: ui_icon_refresh(ui, cx, cy, 0, c); break;
    case ACT_NEW_BRANCH: case ACT_CREATE: ui_icon_plus(ui, cx, cy, 9, c); break;
    case ACT_NEW_WORKTREE: ui_icon_git(ui, cx, cy, 0.8f, c); break;
    case ACT_HISTORY: {   /* a clock */
        yc_stroke s[3] = { { YC_STROKE_CIRCLE, { cx, cy, 5.5f, 0, 0 } }, { YC_STROKE_LINE, { cx, cy - 3, cx, cy, 0 } }, { YC_STROKE_LINE, { cx, cy, cx + 2.5f, cy + 1.5f, 0 } } };
        ui_stroke(ui, s, 3, YC_STROKE_W, c);
        break;
    }
    }
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ r.x + 30, ui_text_top(ui, CUI_FONT_BODY, UI_FONT, r.y, r.h) }, ui_c(p->text), a->label, -1);
}

static bool action(cui_ctx *ui, const char *id, int act, const char *label) {
    action_paint a;
    memset(&a, 0, sizeof a);
    a.act = act;
    yc_snprintf(a.label, sizeof a.label, "%s", label);
    a.hovered = ui_hovering(ui, id);
    if (a.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
    return ui_painted(ui, id, CUI_FILL, CUI_PX(ROW), paint_action, &a, sizeof a).clicked;
}

/* a branch: a tick on the one checked out, its name */
typedef struct { char name[200]; bool current, hovered; } branch_paint;

static void paint_branch(cui_ctx *ui, cui_rect r, void *user) {
    const branch_paint *b = user;
    const yc_palette *p = ui_pal();
    /* a row of its group: its band where the group header's is, its tick and name a level in */
    kit_row_band(ui, r, b->current, false, b->hovered);
    float cy = r.y + r.h / 2, in = KIT_CHILD_INDENT;
    if (b->current) ui_icon_check(ui, r.x + 24 + in, cy, 10, ui_c(p->text));
    if (b->hovered) cui_draw_text(ui,CUI_FONT_BODY,UI_FONT,(cui_vec2){r.x+r.w-22,ui_text_top(ui,CUI_FONT_BODY,UI_FONT,r.y,r.h)},ui_c(p->text),"…",-1);
    char shown[200];
    float nx = r.x + 38 + in;
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT, b->name, r.x + r.w - 16 - nx, true, shown, sizeof shown);
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ nx, ui_text_top(ui, CUI_FONT_BODY, UI_FONT, r.y, r.h) }, ui_c(p->text), shown, -1);
}

static void close_card(cui_ctx *ui) { cui_popover_close(ui, "branches"); }

static void open_card(cui_ctx *ui, int64_t root, cui_id button) {
    BC.bench_button = button;
    BC.bench_root = button ? root : 0;
    BC.query[0] = 0;
    BC.focus = true;
    cui_popover_open(ui, "branches");
    ui_res_refresh(ui_rkey(RK_BRANCHES, root));
}

/* 两个标题共用菜单，只跟随点开的那个入口。 */
void ui_bench_branch_trigger(cui_ctx *ui, int64_t root, const char *id, cui_canvas_result button) {
    cui_id source = cui_make_id(ui, id);
    if (button.hovered && cui_mouse_clicked(ui, CUI_MOUSE_LEFT)) BC.open_at_press = ui_bench_branch_open(ui, id);
    if (button.clicked && !BC.open_at_press) open_card(ui, root, source);
    if (BC.bench_root == root && BC.bench_button == source) BC.bench_anchor = button.rect;
}

static void switch_to(cui_ctx *ui, int64_t root, const struct ui_branch *b) {
    int how = b->kind == 'r' ? YC_SWITCH_TRACK : b->kind == 't' ? YC_SWITCH_DETACH : YC_SWITCH_PLAIN;
    if (!b->current) { M.git_busy = true; ui_cmd(CMD_GIT_SWITCH, 0, root, b->name, NULL, how, 0); }
    close_card(ui);
}

/* the card's field: a magnifier, the text; a one-pixel border inside its box, in the accent while
 * it has the keyboard (drawn as a border, not a filled box under another, so its corners are clean) */
typedef struct { bool focused; } field_paint;
#define L SIDE_LABEL
static void ref_options(cui_ctx *ui,int64_t root,const char *key) {
    const char *name=key+1;
    bool tag=*key=='t', local=*key=='l', current=*key=='*';
    char *ref=tag?yc_printf("refs/tags/%s",name):yc_strdup(name);
    kit_menu_label(ui,name);
    if (kit_menu_item(ui,L("复制名称","Copy name"))) cui_set_clipboard_text(ui,name);
    if (!current) ui_side_item(ui,root,SIDE_COMPARE_REF,L("与工作区比较","Compare working tree"),NULL,ref,NULL);
    ui_side_item(ui,root,SIDE_NEW_BRANCH,L("基于此版本建分支…","Branch from here…"),NULL,ref,L("新分支名","Branch name"));
    if (!current) ui_side_item(ui,root,SIDE_MERGE,L("合并到当前分支…","Merge into current…"),NULL,ref,NULL);
    if (!current && !tag) ui_side_item(ui,root,SIDE_REBASE,L("将当前分支变基到此处…","Rebase onto…"),NULL,name,NULL);
    if (local) ui_side_item(ui,root,SIDE_RENAME_BRANCH,L("重命名分支…","Rename branch…"),NULL,name,L("新分支名","New name"));
    if (local) ui_side_item(ui,root,SIDE_DELETE_BRANCH,L("删除已合并分支…","Delete merged branch…"),NULL,name,NULL);
    if (tag) ui_side_item(ui,root,SIDE_PUSH_TAG,L("推送标签…","Push tag…"),NULL,name,L("远程名称","Remote"));
    if (tag) ui_side_item(ui,root,SIDE_DELETE_TAG,L("删除本地标签…","Delete local tag…"),NULL,name,NULL);
    free(ref);
}

/* 小型分支列表按斜线前缀折叠。搜索时恢复完整名称以便核对。 */
static char *collapsed[3][64];
static int closed_prefix(int g,const char *prefix) {
    for (int i=0;i<64;i++) if (collapsed[g][i] && !strcmp(collapsed[g][i],prefix)) return i;
    return -1;
}
static bool prefix_row(cui_ctx *ui,int g,const char *name,char *last,size_t cap) {
    const char *slash=strrchr(name,'/');
    if (!slash || (size_t)(slash-name)>=cap) { *last=0; return false; }
    char prefix[256];
    yc_snprintf(prefix,sizeof prefix,"%.*s",(int)(slash-name),name);
    int slot=closed_prefix(g,prefix);
    if (strcmp(last,prefix)) {
        yc_snprintf(last,cap,"%s",prefix);
        cui_push_id_int(ui,g);
        float fold;
        if (kit_group(ui,prefix,slot<0,&fold,.title=prefix,.box=KIT_NO_BOX,.chevron_x=28,.height=ROW)==KIT_HIT_ROW) {
            if (slot>=0) yc_replace(&collapsed[g][slot],NULL);
            else for (int i=0;i<64;i++) if (!collapsed[g][i]) { collapsed[g][i]=yc_strdup(prefix); break; }
        }
        cui_pop_id(ui);
    }
    return slot>=0;
}

static int64_t recent_root;
static char recent[4][256];
static void remember_branch(int64_t root,const char *name) {
    if (recent_root!=root) { for (int g=0;g<3;g++) for (int i=0;i<64;i++) yc_replace(&collapsed[g][i],NULL); memset(recent,0,sizeof recent); recent_root=root; }
    if (!name || !*name || strlen(name)>=sizeof recent[0] || !strcmp(name,recent[0])) return;
    int i=1;
    while (i<3 && strcmp(recent[i],name)) i++;
    memmove(recent+1,recent,(size_t)i*sizeof recent[0]);
    yc_snprintf(recent[0],sizeof recent[0],"%s",name);
}
static void reference_row(cui_ctx *ui,int64_t root,const char *id,branch_paint *bp,const struct ui_branch *b,const struct ui_branch **pick,bool *dismiss) {
    cui_canvas_result hit=ui_painted(ui,id,CUI_FILL,CUI_PX(ROW),paint_branch,bp,sizeof *bp);
    if (hit.hovered && (cui_mouse_clicked(ui,CUI_MOUSE_RIGHT) || (hit.clicked && cui_mouse_pos(ui).x>hit.rect.x+hit.rect.w-26))) {
        char *key=yc_printf("%c%s",b->current && b->kind=='l'?'*':b->kind,b->name);
        ui_side_more(ui,root,key,ref_options); free(key); *dismiss=true;
    } else if (hit.clicked) *pick=b;
}
static void recent_menu(cui_ctx *ui,int64_t root,const char *unused) {
    const ui_res *res=ui_res_use(ui_rkey(RK_BRANCHES,root),YC_PRIO_VISIBLE);
    const ui_branches *list=res->data;
    for (int j=0;list && j<4 && recent[j][0];j++)
        for (int i=0;i<list->n;i++) {
            struct ui_branch *b=&list->b[i];
            if (b->kind=='l' && !strcmp(b->name,recent[j]) && kit_menu_item(ui,b->name,.checked=b->current) && !b->current)
                ui_cmd(CMD_GIT_SWITCH,0,root,b->name,NULL,YC_SWITCH_PLAIN,0);
        }
}

static void paint_field(cui_ctx *ui, cui_rect r, void *user) {
    const field_paint *f = user;
    const yc_palette *p = ui_pal();
    cui_draw_rect_border(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->editor_bg), f->focused ? ui_c(p->accent) : ui_over(p->editor_bg, p->border), 1);
    float cx = r.x + 14, cy = r.y + r.h / 2;
    yc_stroke s[2] = { { YC_STROKE_CIRCLE, { cx - 1.5f, cy - 1.5f, 4.75f, 0, 0 } }, { YC_STROKE_LINE, { cx + 2.6f, cy + 2.6f, cx + 6, cy + 6, 0 } } };
    ui_stroke(ui, s, 2, 1.5f, ui_c(p->text_dim));
}

void ui_branch_card(cui_ctx *ui, int64_t root, cui_rect anchor, bool clicked) {
    defaults();
    cui_vec2 m = cui_mouse_pos(ui);
    bool on_item = anchor.w > 0 && m.x >= anchor.x && m.x < anchor.x + anchor.w && m.y >= anchor.y && m.y < anchor.y + anchor.h;
    if (cui_mouse_clicked(ui, CUI_MOUSE_LEFT) && on_item) BC.open_at_press = ui_branch_card_open(ui);
    if (root && clicked && !BC.open_at_press) open_card(ui, root, 0);
    cui_placement placement = CUI_PLACE_TOP_END;
    if (BC.bench_root) {
        if (!M.sidebar_shown || !BC.bench_anchor.w || BC.bench_root != model_current_root()) {
            close_card(ui);
            BC.bench_root = 0;
            return;
        }
        root = BC.bench_root;
        anchor = BC.bench_anchor;
        BC.bench_anchor = (cui_rect){ 0 };
        /* 矮窗口若上下都放不下操作和几行分支，让选择器贴着按钮右侧展开。 */
        bool short_space = anchor.y < 13 * ROW && cui_viewport_size(ui).y - anchor.y - anchor.h < 13 * ROW;
        placement = short_space ? CUI_PLACE_RIGHT : CUI_PLACE_BOTTOM_START;
    }
    if (!root) return;
    yc_rkey key = ui_rkey(RK_BRANCHES, root);
    if (!model_root_branch(root)) ui_res_use(key, YC_PRIO_BACKGROUND);
    cui_rect card_rect = cui_get_rect(ui, cui_make_id(ui, "branches"));
    if (!kit_popover_begin_ex(ui, "branches", &(kit_popover_opts){ .placement = placement, .width = CARD_W, .anchor = anchor, .max_height = 640 })) {
        BC.bench_root = 0;
        return;
    }
    test_card = card_rect;
    test_list = cui_get_rect(ui, cui_make_id(ui, "branch-list"));
    const ui_res *res = ui_res_use(key, YC_PRIO_VISIBLE);
    const ui_branches *list = res->data;
    const struct ui_branch *branches = list ? list->b : NULL;
    int nbranches = list ? list->n : 0;
    const struct ui_branch *pick = NULL;
    bool dismiss = false;
    remember_branch(root,model_root_branch(root));
    int r = 0;
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_PX(26)) {
        field_paint fp = { BC.focused };
        cui_canvas(ui, "branch-field", CUI_FILL, CUI_FILL, paint_field, &fp, sizeof fp);
        cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_left = 28, .pad_right = 8) {
            r = kit_input(ui, "branch-query", BC.query, sizeof BC.query, .placeholder = TR(branch_search), .autofocus = BC.focus, .height = 22);
        }
    }
    BC.focus = false;
    if (r & CUI_FOCUSED) BC.focused = true;
    if (r & CUI_BLURRED) BC.focused = false;
    cui_gap(ui, 6);
    const struct ui_branch *exact = NULL;
    for (int i = 0; i < nbranches; i++) if (!strcmp(branches[i].name, BC.query)) { exact = &branches[i]; break; }
    bool can_make = BC.query[0] && !exact && !strchr(BC.query, ' ');
    if (can_make) {
        char label[160];
        TRF(label, sizeof label, branch_make, TS("name", BC.query));
        if (action(ui, "make", ACT_CREATE, label) || (r & CUI_SUBMITTED)) {
            M.git_busy = true;
            ui_cmd(CMD_GIT_SWITCH, 0, root, BC.query, NULL, YC_SWITCH_CREATE, 0);
            dismiss = true;
        }
    } else if (!BC.query[0]) {
        if (action(ui, "pull", ACT_PULL, TR(branch_pull))) { M.git_busy = M.git_net = true; ui_cmd(CMD_GIT_PULL, 0, root, NULL, NULL, 0, 0); dismiss = true; }
        if (action(ui, "push", ACT_PUSH, TR(branch_push))) { M.git_busy = M.git_net = true; ui_cmd(CMD_GIT_PUSH, 0, root, NULL, NULL, 0, 0); dismiss = true; }
        if (action(ui, "fetch", ACT_FETCH, TR(branch_fetch))) { M.git_busy = M.git_net = true; ui_cmd(CMD_GIT_FETCH, 0, root, NULL, NULL, 0, 0); dismiss = true; }
        if (action(ui, "new-branch", ACT_NEW_BRANCH, TR(branch_new))) { BC.focus = true; }
        if (action(ui, "new-worktree", ACT_NEW_WORKTREE, TR(branch_new_worktree))) { ui_project *pr = model_root_project(root); if (pr) ui_new_thread(pr->id, true); dismiss = true; }
        if (action(ui, "history", ACT_HISTORY, TR(branch_history))) { ui_history_open(root); dismiss = true; }   /* F7 */
        if (recent[1][0] && action(ui,"recent",ACT_HISTORY,L("最近分支","Recent branches"))) { ui_side_more(ui,root,"",recent_menu); dismiss=true; }
    }
    kit_separator(ui);
    if (res->state == RS_LOADING && !list)   /* placeholder rows until the branches come, from 150 ms on */
        kit_skeleton(ui, "branch-loading", 3, ROW, 30, KIT_AT_ONCE(res->loading_since));   /* the list is empty: at once */
    int first_match = -1, rows = 0;   /* the list as high as its rows, at most 480 */
    for (int g = 0; g < GROUPS; g++) {
        int count = 0;
        for (int i = 0; i < nbranches; i++) count += branches[i].kind == kinds[g] && matches(branches[i].name);
        if (!count && BC.query[0]) continue;
        rows += 1 + (!BC.closed[g] || BC.query[0] ? count : 0) + (g > 0);   /* and the line before it */
    }
    bool grouped=!BC.query[0] && nbranches<=BRANCH_VIRTUAL_AT;
    int folders=0;
    if (grouped) for (int g=0;g<GROUPS;g++) if (!BC.closed[g]) {
        char last[256]="";
        for (int i=0;i<nbranches;i++) if (branches[i].kind==kinds[g]) {
            const char *name=branches[i].name, *slash=strrchr(name,'/');
            if (!slash || slash-name>=255) { *last=0; continue; }
            char prefix[256]; yc_snprintf(prefix,sizeof prefix,"%.*s",(int)(slash-name),name);
            if (strcmp(last,prefix)) { folders++; yc_snprintf(last,sizeof last,"%s",prefix); }
            if (closed_prefix(g,prefix)>=0) folders--;
        }
    }
    rows+=folders;
    float list_h = (float)rows * ROW > 480 ? 480 : (float)rows * ROW;   /* it grows with the groups opened, the card with it */
    /* as high as its rows, at most 480, and less when the window has no room for the card: it shrinks
     * first (the card's height is the room on its side) */
    if (!grouped && rows > BRANCH_VIRTUAL_AT) {
        /* many (a large repository): one list of rows, the groups' titles and their branches, only those in view built
         * (cui_virtual_list); the groups fold at once, without the motion of the short list below */
        static struct { short g; int i; } items[BRANCH_ROWS_MAX];   /* i -1: group g's title */
        int ni = 0;
        for (int g = 0; g < GROUPS && ni < BRANCH_ROWS_MAX; g++) {
            int count = 0;
            for (int i = 0; i < nbranches; i++) count += branches[i].kind == kinds[g] && matches(branches[i].name);
            if (!count && BC.query[0]) continue;
            items[ni].g = (short)g; items[ni++].i = -1;
            if (BC.closed[g] && !BC.query[0]) continue;
            for (int i = 0; i < nbranches && ni < BRANCH_ROWS_MAX; i++)
                if (branches[i].kind == kinds[g] && matches(branches[i].name)) {
                    if (first_match < 0) first_match = i;
                    items[ni].g = (short)g; items[ni++].i = i;
                }
        }
        int first = 0, last = 0;
        cui_virtual_list(ui, "branch-list", ni, ROW, CUI_PX(list_h), &first, &last) {
            for (int k = first; k < last; k++) {
                int g = items[k].g, i = items[k].i;
                if (i < 0) {
                    int count = 0;
                    for (int q = 0; q < nbranches; q++) count += branches[q].kind == kinds[g] && matches(branches[q].name);
                    char gid[16], n[16];
                    yc_snprintf(gid, sizeof gid, "bgrp-%d", g);
                    yc_snprintf(n, sizeof n, "%d", count);
                    bool open = !BC.closed[g] || BC.query[0];
                    float fold;
                    if (kit_group(ui, gid, open, &fold, .title = yc_tr(group_names[g]), .count = n, .box = KIT_NO_BOX, .chevron_x = 14, .count_pill = true,
                                  .muted_title = true, .height = ROW) == KIT_HIT_ROW)
                        BC.closed[g] = !BC.closed[g];
                    continue;
                }
                const struct ui_branch *b = &branches[i];
                branch_paint bp;
                memset(&bp, 0, sizeof bp);
                yc_snprintf(bp.name, sizeof bp.name, "%s", b->name);
                bp.current = b->current;
                char id[24];
                yc_snprintf(id, sizeof id, "br-%d", i);
                bp.hovered = ui_hovering(ui, id);
                if (bp.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
                reference_row(ui,root,id,&bp,b,&pick,&dismiss);
            }
        }
    } else {
    cui_column(ui, .width = CUI_FILL, .height = CUI_FIT, .max_height = list_h) {
    cui_scroll(ui, .id = "branch-list", .width = CUI_FILL, .height = CUI_FILL) {
        for (int g = 0; g < GROUPS; g++) {
            int count = 0;
            for (int i = 0; i < nbranches; i++) count += branches[i].kind == kinds[g] && matches(branches[i].name);
            if (!count && BC.query[0]) continue;
            if (g > 0) kit_separator(ui);   /* a line between the groups (Winc's card) */
            bool open = !BC.closed[g] || BC.query[0];
            char gid[16], n[16];
            yc_snprintf(gid, sizeof gid, "bgrp-%d", g);
            yc_snprintf(n, sizeof n, "%d", count);
            float fold;
            if (kit_group(ui, gid, open, &fold, .title = yc_tr(group_names[g]), .count = n, .box = KIT_NO_BOX, .chevron_x = 14, .count_pill = true,
                          .muted_title = true, .height = ROW) == KIT_HIT_ROW)
                BC.closed[g] = !BC.closed[g];
            if (!kit_fold_begin(ui, fold, open, (float)count * ROW)) continue;
            char last[256]="";
            for (int i = 0; i < nbranches; i++) {
                const struct ui_branch *b = &branches[i];
                if (b->kind != kinds[g] || !matches(b->name)) continue;
                if (grouped && prefix_row(ui,g,b->name,last,sizeof last)) continue;
                if (first_match < 0) first_match = i;
                branch_paint bp;
                memset(&bp, 0, sizeof bp);
                yc_snprintf(bp.name, sizeof bp.name, "%s",grouped && *last?yc_basename(b->name):b->name);
                bp.current = b->current;
                char id[24];
                yc_snprintf(id, sizeof id, "br-%d", i);
                bp.hovered = ui_hovering(ui, id);
                if (bp.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
                reference_row(ui,root,id,&bp,b,&pick,&dismiss);
            }
            kit_fold_end(ui);
        }
    }
    }
    }
    /* 输入完整分支名时，排在前面的模糊匹配不能抢走回车。 */
    if ((r & CUI_SUBMITTED) && !can_make && first_match >= 0) pick = exact ? exact : &branches[first_match];
    kit_popover_end(ui);
    /* 退出弹层的 ID 作用域后再关闭，确保鼠标选择和回车都能收起它。 */
    if (pick) switch_to(ui, root, pick);
    else if (dismiss) close_card(ui);
}

/* self test: open the card as a click on the item would */
void ui_branch_test_open(cui_ctx *ui) { cui_popover_open(ui, "branches"); BC.query[0] = 0; BC.focus = true; BC.open_at_press = false; }

/* self test: the card and its list as laid out last frame */
void ui_branch_test_rects(cui_rect *card, cui_rect *list) { *card = test_card; *list = test_list; }
void ui_branch_test_open_groups(void) { for (int g = 0; g < GROUPS; g++) BC.closed[g] = false; }

/* self test: the branches listed for t's folder, -1 while they are on their way */
int ui_branch_test_listed(int64_t root) {
    const ui_res *r = root ? ui_res_peek(ui_rkey(RK_BRANCHES, root)) : NULL;
    if (!r || r->state == RS_LOADING || r->refreshing || !r->data) return -1;
    return ((const ui_branches *)r->data)->n;
}
