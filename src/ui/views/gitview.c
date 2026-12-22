/* The sidebar's Git view, after Winc's (crates/winc-app/src/view/git/changes.rs and
 * view/workspace/sidebar.rs draw_context_bar, Apache-2.0), and the diff tab.
 *
 * The view: under the header, the folder and the branch; then the changes in groups (Changes, and
 * Untracked files), each with a check box that ticks or unticks the files in it; a file's row: its
 * box, its icon, its name with the folder after it in the dim color, and its status letter, which
 * gives way on hover to Open and Discard. At the bottom the commit card: "Amend the last commit",
 * the message, and Commit N files (only the ticked ones) and Commit and Push. What one turn
 * changed (the header's menu) shows its files alone, without boxes or the card. A click on a row
 * shows its diff in the main card's diff tab.
 *
 * When the folder holds other git repositories (Winc's multi-repository list, view/git/commit/
 * others.rs), the folder's own changes sit under a row for its repository ("Current", a box for all
 * of them, on a light band), the other repositories with changes follow with their files, and those
 * without any are listed together. Above the commit card, the worktrees (worktrees.rs): each one's
 * name, "Current" or its branch, and at the right its uncommitted changes, or "merged" / how many
 * commits it has that this one does not.
 *
 * Untracked files start unticked (Winc's): a new file goes into a commit only when asked.
 *
 * Rows follow the files tree's (Winc: 24 high, the pill inset 8, radius 6); the status letter
 * uses the theme's git colors. */
#include "ui/res.h"
#include "ui/views/git_tree.h"
#include "ui/ui_internal.h"
#include "proto/link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *ui_lang_for(const char *path) {
    const char *dot = strrchr(path, '.');
    if (!dot) return "text";
    static const char *map[][2] = { { "c", "c" }, { "h", "c" }, { "cc", "cpp" }, { "cpp", "cpp" }, { "hpp", "cpp" }, { "js", "js" },
                                    { "mjs", "js" }, { "ts", "ts" }, { "tsx", "ts" }, { "jsx", "js" }, { "py", "python" },
                                    { "rs", "rust" }, { "go", "go" }, { "json", "json" }, { "sh", "shell" }, { "bash", "shell" }, { "zsh", "shell" },
                                    { "sql", "sql" }, { "java", "java" }, { "kt", "kotlin" }, { "kts", "kotlin" }, { "swift", "swift" },
                                    { "cs", "csharp" }, { "rb", "ruby" }, { "php", "php" }, { "lua", "lua" }, { "zig", "zig" },
                                    { "dart", "dart" }, { "scala", "scala" }, { "css", "css" }, { "scss", "css" }, { "yaml", "yaml" },
                                    { "yml", "yaml" }, { "toml", "toml" }, { "ini", "ini" }, { "m", "c" }, { "mm", "cpp" } };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) if (!strcmp(dot + 1, map[i][0])) return map[i][1];
    return "text";
}

/* ---- which files go in the commit: all but the ones unticked ---- */

static bool skipped(const char *path) {
    for (int i = 0; i < M.ncommit_skip; i++) if (!strcmp(M.commit_skip[i], path)) return true;
    return false;
}

static void set_skip(const char *path, bool skip) {
    for (int i = 0; i < M.ncommit_skip; i++)
        if (!strcmp(M.commit_skip[i], path)) {
            if (!skip) { free(M.commit_skip[i]); M.commit_skip[i] = M.commit_skip[--M.ncommit_skip]; }
            return;
        }
    if (!skip) return;
    M.commit_skip = realloc(M.commit_skip, sizeof *M.commit_skip * (size_t)(M.ncommit_skip + 1));
    M.commit_skip[M.ncommit_skip++] = yc_strdup(path);
}

static bool untracked(const ui_diff_file *f) { return f->status == '?'; }

/* a nested repository (listed under its own row), which git shows here as an untracked folder:
 * not shown among this one's files, and never committed into it */
static bool is_other_repo(const char *path);

/* the untracked files of the list last seen: one not among them starts unticked. B11: made again from the list each
 * time (it only grew: a file committed or deleted stayed in it), so it is never more than the list */
static char **seen_untracked;
static int nseen_untracked;

static void untick_new_untracked(void) {
    static unsigned seen_gen;   /* the list it was made from: made again only when another one came (by M.diff_gen, not
                                 * the address: a new list may get the freed one's) */
    static bool seen_any;
    if (seen_any && M.diff_gen == seen_gen) return;
    seen_any = true;
    seen_gen = M.diff_gen;
    char **now = NULL;
    int nnow = 0;
    for (int i = 0; i < M.ndiff; i++) if (untracked(&M.diff_files[i])) nnow++;
    if (nnow) now = malloc(sizeof *now * (size_t)nnow);
    if (nnow && !now) abort();   /* (small: fatal) */
    nnow = 0;
    for (int i = 0; i < M.ndiff; i++) {
        const ui_diff_file *f = &M.diff_files[i];
        if (!untracked(f)) continue;
        int at = -1;
        for (int k = 0; k < nseen_untracked && at < 0; k++) if (seen_untracked[k] && !strcmp(seen_untracked[k], f->path)) at = k;
        if (at >= 0) { now[nnow++] = seen_untracked[at]; seen_untracked[at] = NULL; }   /* (moved over) */
        else { now[nnow++] = yc_strdup(f->path); set_skip(f->path, true); }
    }
    for (int k = 0; k < nseen_untracked; k++) free(seen_untracked[k]);   /* gone from the list */
    free(seen_untracked);
    seen_untracked = now;
    nseen_untracked = nnow;
}

#define L SIDE_LABEL
static bool in_group(const ui_diff_file *f, int group);
static bool selected(const ui_diff_file *f) { return M.git_index ? f->staged : !skipped(f->path); }

static void stage_paths(int64_t root,const char *paths,bool stage) {
    if (!paths || !*paths) return;
    ui_side_action(root,stage?SIDE_STAGE:SIDE_UNSTAGE,stage?TR(git_stage):TR(git_unstage),paths,NULL,NULL);
}

static char *scope_paths(int group,bool chosen) {
    yc_buf b={0};
    for (int i=0;i<M.ndiff;i++) {
        const ui_diff_file *f=&M.diff_files[i];
        if (!in_group(f,group) || (chosen && !selected(f))) continue;
        if (b.len) yc_buf_puts(&b,"\n");
        yc_buf_puts(&b,f->path);
    }
    return yc_buf_take(&b);
}

static void toggle_scope(int64_t root,int group,bool on) {
    if (M.git_index) {
        char *paths=scope_paths(group,!on);
        stage_paths(root,paths,on); free(paths);
    } else for (int i=0;i<M.ndiff;i++) if (in_group(&M.diff_files[i],group)) set_skip(M.diff_files[i].path,!on);
}

/* the ticked files of a group (-1 every file), and how many it has */
static int group_ticked(int group, int *total) {
    int n = 0, t = 0;
    for (int i = 0; i < M.ndiff; i++) {
        if (!in_group(&M.diff_files[i],group)) continue;
        t++;
        n += selected(&M.diff_files[i]);
    }
    if (total) *total = t;
    return n;
}

/* ---- the rows ---- */

#define BOX_X 37.0f       /* a group's check box, from the sidebar's left (Winc's, measured); a file's is 16 further in */
#define ROW_ACTION 20.0f  /* the hover buttons */

typedef struct {
    char name[256], dir[512];
    char status;
    int depth;
    int state;                 /* the check box: -1 off, 1 on; 2 none (a turn's files) */
    bool selected, hovered, whole;
    int on_action;             /* the hovered button: 1 open, 2 discard, 0 none */
} change_paint;

static yc_color status_color(const yc_palette *p, char status) {
    return status == 'A' || status == '?' ? p->git[YC_GIT_ADDED] : status == 'D' ? p->git[YC_GIT_DELETED]
         : status == 'U' ? p->git[YC_GIT_CONFLICT] : p->git[YC_GIT_MODIFIED];
}

static cui_rect action_rect(cui_rect row, int k) {   /* k 1: open, 2: discard (the rightmost) */
    float x = row.x + row.w - 9 - ROW_ACTION - (k == 1 ? ROW_ACTION + 2 : 0);
    return (cui_rect){ x, row.y + (row.h - ROW_ACTION) / 2, ROW_ACTION, ROW_ACTION };
}

/* 竖线经过父级箭头的中心。窄栏限制缩进，给文件名和右侧操作留位置。 */
static int visible_depth(cui_rect row, int depth) {
    int limit = (int)(row.w * 0.38f / ui_tree_indent());
    return depth < limit ? depth : limit;
}

static float change_box(cui_rect row, int depth) {
    return row.x + BOX_X + visible_depth(row, depth) * ui_tree_indent();
}

static float file_box(cui_rect row, int depth) {
    return depth ? change_box(row, depth) : row.x + BOX_X + 16;
}

static void change_guides(cui_ctx *ui, cui_rect row, int depth) {
    row.x += 4; /* Git 分组箭头在第 22 点，大纲箭头在第 18 点。 */
    ui_tree_guides(ui, row, visible_depth(row, depth));
}

static void paint_change_label(cui_ctx *ui, cui_rect row, float lx, float right, const char *file, const char *folder, bool deleted) {
    const yc_palette *p = ui_pal();
    char name[256], dir[512];
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT, file, right - lx, true, name, sizeof name);
    float end = lx + cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, name, -1).width;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ lx, ui_text_top(ui, CUI_FONT_BODY, UI_FONT, row.y, row.h) },
                  ui_c(deleted ? p->text_dim : p->text), name, -1);
    if (folder[0] && right - end - 6 > 24) {
        ui_fit_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, folder, right - end - 6, true, dir, sizeof dir);
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ end + 6, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, row.y, row.h) },
                      ui_c(p->text_dim), dir, -1);
    }
}

static void paint_change(cui_ctx *ui, cui_rect row, void *user) {
    const change_paint *r = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, row, r->selected, true, r->hovered);
    if (r->depth) change_guides(ui, row, r->depth);
    float cy = row.y + row.h / 2, x = file_box(row, r->depth);
    if (r->state != 2) { ui_icon_checkbox(ui, x, cy, r->state, ui_c(p->accent_fill), ui_c(p->text_dim), ui_c(p->text_on_accent)); x += 14; }
    else x -= 8;
    ui_icon_file(ui, x + 1.5f, cy, r->name, p->dark);
    float lx = x + 20, right = row.x + row.w - 16;
    if (!r->whole) {
        if (r->hovered) {   /* Open and Discard in place of the letter (Winc's change row on hover) */
            for (int k = 1; k <= (r->state == 2 ? 1 : 2); k++) {
                cui_rect b = action_rect(row, k);
                if (r->on_action == k) cui_draw_rect(ui, b, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
                cui_color c = ui_c(r->on_action == k ? p->text : p->text_muted);
                if (k == 1) ui_icon_open_file(ui, b.x + b.w / 2, b.y + b.h / 2, c);
                else ui_icon_discard(ui, b.x + b.w / 2, b.y + b.h / 2, c);
            }
            right = action_rect(row, 1).x - 4;
        } else {
            char letter[2] = { r->status == '?' ? 'U' : r->status, 0 };
            cui_text_metrics lm = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, letter, -1);
            cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ right - lm.width, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, row.y, row.h) },
                          ui_c(status_color(p, r->status)), letter, -1);
            right -= lm.width + 8;
        }
    }
    paint_change_label(ui, row, lx, right, r->name, r->dir, r->status == 'D');
}

/* the changes, opened in the diff tab */
/* the diff tab of what the list shows: a thread's turn, or the folder's working tree */
void ui_git_open_file(int i) {
    if (i < 0 || i >= M.ndiff) return;
    M.diff_selected = i;
    ui_tab_open_diff(M.diff_turn ? M.diff_thread : 0, M.diff_root);
}

static bool group_closed[3];

static bool over(cui_rect r, cui_vec2 m) { return m.x >= r.x && m.x < r.x + r.w && m.y >= r.y && m.y < r.y + r.h; }

/* 行选择单独保存，不影响提交范围。 */
static struct { bool *pick; int count,anchor; unsigned version; int64_t root; } G;
static void select_changes(int i,int mods) {
    if (!(mods&CUI_MOD_PRIMARY)) memset(G.pick,0,(size_t)G.count*sizeof *G.pick);
    if ((mods&CUI_MOD_SHIFT) && G.anchor>=0) {
        int a=G.anchor;
        for (int j=a<i?a:i;j<=(a>i?a:i);j++) if (!is_other_repo(M.diff_files[j].path)) G.pick[j]=true;
    } else {
        G.pick[i]=!G.pick[i]; G.anchor=i;
    }
}
static void change_menu(cui_ctx *ui,int64_t root,int i,const ui_diff_file *f) {
    bool multi=G.pick[i];
    yc_buf b={0};
    int count=0;
    for (int k=0;k<M.ndiff;k++) if (multi?G.pick[k]:k==i) {
        if (count++) yc_buf_puts(&b,"\n");
        yc_buf_puts(&b,M.diff_files[k].path);
    }
    if (count==1 && kit_menu_item(ui,L("查看差异","Show diff"))) ui_git_open_file(i);
    bool open=kit_menu_item(ui,TR(git_open_file));
    if (count==1 && kit_menu_item(ui,TR(sidebar_locate),.disabled=f->status=='D')) ui_files_show_path(ui,root,f->path);
    if (count==1 && !ui_remote() && kit_menu_item(ui,TR(files_reveal))) ui_cmd(CMD_FILE_OP,0,root,f->path,NULL,FILE_OP_REVEAL,0);
    ui_side_copy(ui,root,b.p);
    kit_menu_separator(ui);
    bool check=!M.git_index && kit_menu_item(ui,L("勾选","Check"));
    bool uncheck=!M.git_index && kit_menu_item(ui,L("取消勾选","Uncheck"));
    for (int k=0;k<M.ndiff;k++) if (multi?G.pick[k]:k==i) {
        if (open && M.diff_files[k].status!='D') ui_tab_open_file(root,M.diff_files[k].path,false);
        if (check || uncheck) set_skip(M.diff_files[k].path,uncheck);
    }
    ui_side_git(ui,root,b.p,untracked(f));
    yc_buf_free(&b);
}

static void file_row(cui_ctx *ui, int64_t root, int i, int group, bool diff_shown, int depth) {
    const ui_diff_file *f = &M.diff_files[i];
    cui_vec2 mouse = cui_mouse_pos(ui);
    change_paint r;
    memset(&r, 0, sizeof r);
    const char *sl = strrchr(f->path, '/');
    yc_snprintf(r.name, sizeof r.name, "%s", sl ? sl + 1 : f->path);
    if (!depth && sl) yc_snprintf(r.dir, sizeof r.dir, "%.*s", (int)(sl - f->path), f->path);
    r.depth = depth;
    r.status = f->status;
    r.state = group < 0 ? 2 : selected(f) ? 1 : -1;
    r.selected = (i == M.diff_selected && diff_shown) || (group>=0 && G.pick[i]);
    char id[24];
    yc_snprintf(id, sizeof id, "chg-%d", i);
    r.hovered = ui_hovering(ui, id);
    cui_rect lr = cui_get_rect(ui, cui_make_id(ui, id));
    if (r.hovered) r.on_action = over(action_rect(lr, 1), mouse) ? 1 : group >= 0 && over(action_rect(lr, 2), mouse) ? 2 : 0;
    cui_canvas_result res = ui_painted(ui, id, CUI_FILL, CUI_PX(UI_TREE_ROW), paint_change, &r, sizeof r);
    if (group>=0) {
        char menu[36]; yc_snprintf(menu,sizeof menu,"git-row-menu-%d",i);
        kit_context_menu(ui,menu) { change_menu(ui,root,i,f); }
    }
    if (res.clicked) {
        cui_rect box = { file_box(lr, depth) - 8, lr.y, 16, lr.h };
        if (r.on_action == 1) ui_tab_open_file(root, f->path, false);
        else if (r.on_action==2) ui_side_action(root,SIDE_ROLLBACK,L("回滚并保留储藏","Revert with stash"),f->path,NULL,NULL);
        else if (group>=0 && over(box,mouse)) {
            if (M.git_index) stage_paths(root,f->path,!f->staged);
            else set_skip(f->path,!skipped(f->path));
        }
        else if (group>=0 && (cui_key_mods(ui)&(CUI_MOD_PRIMARY|CUI_MOD_SHIFT))) select_changes(i,cui_key_mods(ui));
        else if (f->status == 'U') { ui_git_open_file(i); ui_conflicts_open(root, f->path); }   /* F7: its conflicts, resolved here */
        else { if (group>=0) select_changes(i,0); ui_git_open_file(i); }
    }
    if (r.hovered) {   /* a name and folder that do not fit show whole */
        change_paint whole = r;
        whole.whole = true;
        float need = file_box(lr, depth) - lr.x + 14 + 20 + cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, r.name, -1).width + 6 +
                     cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.dir, -1).width + 16;
        if (need > action_rect(lr, 1).x - 4 - lr.x + 16) ui_reveal(ui, id, lr, 8, need > lr.w ? need : lr.w + 1, true, paint_change, &whole, sizeof whole);
    }
}

/* ---- the context bar: the folder, then the branch (Winc's draw_context_bar) ---- */

typedef struct { char folder[128], branch[128]; bool hovered; } context_paint;

static void paint_context(cui_ctx *ui, cui_rect r, void *user) {
    const context_paint *c = user;
    const yc_palette *p = ui_pal();
    float cy = r.y + r.h / 2, x = r.x + 20, ty = ui_text_top(ui, CUI_FONT_BODY, UI_FONT, r.y, r.h);
    ui_icon_folder_line(ui, x, cy, ui_c(p->text_muted));
    x += 12;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text_muted), c->folder, -1);
    x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, c->folder, -1).width + 8;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text_dim), "/", -1);
    x += 16;
    if (!c->branch[0]) return;
    ui_icon_branch(ui, x, cy, ui_c(p->text_muted));
    x += 10;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text), c->branch, -1);
    x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, c->branch, -1).width + 8;
    ui_icon_chevron(ui, x, cy, 5, 1.57079633f, ui_c(p->text_dim));
}

/* ---- the commit card (Winc's commit view): Amend, the message, Commit N files and Commit and Push ---- */

static const char *commit_hint(void) {
    static char b[64];
    if (!b[0]) TRF(b, sizeof b, git_message_placeholder, TS("keys", ui_keys(UI_K_COMMIT)));
    return b;
}

static bool cbutton(cui_ctx *ui, const char *id, const char *label, bool primary, bool enabled) {
    return kit_button(ui, id, label, primary ? KIT_BUTTON_TINTED : KIT_BUTTON_NEUTRAL, enabled);
}

/* the ticked files (one a line), NULL when all are */
static char *ticked_paths(void) {
    int total = 0, ticked = group_ticked(-1, &total);
    if (ticked >= total && total==M.ndiff) return NULL;
    yc_buf b = { 0 };
    for (int i = 0; i < M.ndiff; i++)
        if (!is_other_repo(M.diff_files[i].path) && !skipped(M.diff_files[i].path)) { yc_buf_append(&b, M.diff_files[i].path, strlen(M.diff_files[i].path)); yc_buf_append(&b, "\n", 1); }
    return yc_buf_take(&b);
}

/* a commit message for the ticked files, written by an installed agent (core/git/jobs.c) */
static void write_message(int64_t root) {
    M.git_writing = true;
    yc_msg *m = yc_msg_new(CMD_GIT_MESSAGE);
    m->thread = root;
    m->s2 = M.git_index?NULL:ticked_paths();
    yc_core_send(m);
}

void ui_git_test_write_message(int64_t root) { write_message(root); }   /* self test: as "Write it with AI" */

static bool skip_once;
static int64_t skip_root;
static void submit_commit(int64_t root,bool push,bool sync) {
    int total=0,ticked=group_ticked(-1,&total);
    if (M.git_busy || M.diff_loading || (!ticked && (M.git_index || !M.commit_amend))) return;
    char *paths=M.git_index?scope_paths(-1,true):ticked_paths();
    M.git_busy = true;
    yc_msg *m = yc_msg_new(CMD_GIT_COMMIT);
    m->thread = root;   /* the folder's commit (msg.h) */
    m->s1 = M.commit_msg[0] ? yc_strdup(M.commit_msg) : NULL;
    m->s2 = paths;
    m->i1 = (M.commit_amend ? GIT_COMMIT_AMEND : 0) | (push ? GIT_COMMIT_PUSH : 0);
    if (M.git_index) m->i1|=GIT_COMMIT_INDEX;
    if (sync) m->i1|=GIT_COMMIT_SYNC;
    if (skip_once && skip_root==root) m->i1|=GIT_COMMIT_SKIP;
    skip_once=false;
    yc_core_send(m);
}

static void commit(int64_t root,bool push) { submit_commit(root,push,false); }

static void extra_commit(cui_ctx *ui,int64_t root) {
    if (kit_menu_item(ui,L("提交并同步","Commit and sync"),.disabled=M.git_busy || !M.commit_msg[0])) submit_commit(root,true,true);
    ui_side_item(ui,root,SIDE_PREVIOUS,L("复用上次提交信息…","Reuse last message…"),NULL,NULL,NULL);
    ui_side_item(ui,root,SIDE_SIGN,"Signed-off-by…",NULL,NULL,NULL);
    ui_side_item(ui,root,SIDE_CHECK,L("检查空白错误","Check whitespace"),NULL,NULL,NULL);
    if (kit_menu_item(ui,L("本次跳过提交钩子","Skip hooks once"),.checked=skip_once && skip_root==root)) {
        skip_once=!skip_once || skip_root!=root; skip_root=root;
    }
    ui_side_item(ui,root,SIDE_HEAD,L("撤销上次未推送提交…","Undo unpublished commit…"),NULL,NULL,NULL);
}
static void remote_items(cui_ctx *ui,int64_t root,const char *unused) {
    const char *name=L("远程名称","Remote");
    ui_side_item(ui,root,SIDE_REMOTE_LIST,L("列出远程仓库","List remotes"),NULL,NULL,NULL);
    ui_side_item(ui,root,SIDE_PULL_FROM,L("拉取自…","Pull from…"),NULL,NULL,name);
    ui_side_item(ui,root,SIDE_PUSH_TO,L("推送至…","Push to…"),NULL,NULL,name);
    ui_side_item(ui,root,SIDE_ADD_REMOTE,L("添加远程…","Add remote…"),NULL,NULL,name);
    ui_side_item(ui,root,SIDE_EDIT_REMOTE,L("修改远程地址…","Change remote URL…"),NULL,NULL,name);
    ui_side_item(ui,root,SIDE_REMOVE_REMOTE,L("移除远程…","Remove remote…"),NULL,NULL,name);
}
static void display_items(cui_ctx *ui,int64_t root,const char *unused) {
    if (kit_menu_item(ui,L("变更列表","Changes"),.checked=!M.git_index)) M.git_index=false;
    if (kit_menu_item(ui,L("暂存区布局","Staging area"),.checked=M.git_index)) M.git_index=true;
    kit_menu_separator(ui);
    const char *labels[]={L("按路径排序","By path"),L("按名称排序","By name"),L("按状态排序","By status")};
    for (int i=0;i<3;i++) if (kit_menu_item(ui,labels[i],.checked=M.git_order==i)) M.git_order=i;
    if (kit_menu_item(ui,L("显示其他仓库","Show other repositories"),.checked=!M.git_hide_nested)) M.git_hide_nested=!M.git_hide_nested;
    if (kit_menu_item(ui,TR(search_expand_all))) memset(group_closed,0,sizeof group_closed);
    if (kit_menu_item(ui,TR(search_collapse_all))) memset(group_closed,1,sizeof group_closed);
}
static void change_items(cui_ctx *ui,int64_t root,const char *unused) {
    if (kit_menu_item(ui,TR(git_stage_all))) { char *p=scope_paths(-1,false); stage_paths(root,p,true); free(p); }
    if (kit_menu_item(ui,TR(git_unstage_all))) {
        yc_buf b={0};
        for (int i=0;i<M.ndiff;i++) if (M.diff_files[i].staged && !is_other_repo(M.diff_files[i].path)) {
            if (b.len) yc_buf_puts(&b,"\n");
            yc_buf_puts(&b,M.diff_files[i].path);
        }
        stage_paths(root,b.p,false); yc_buf_free(&b);
    }
    char *paths=scope_paths(-1,true);
    if (kit_menu_item(ui,L("储藏已选更改…","Stash selected…"),.disabled=!*paths)) ui_side_action(root,SIDE_STASH,L("储藏已选更改","Stash selected"),paths,NULL,L("说明","Message"));
    if (kit_menu_item(ui,L("回滚已选并保留储藏…","Revert selected…"),.disabled=!*paths,.danger=true))
        ui_side_action(root,SIDE_ROLLBACK,L("回滚并保留储藏","Revert with stash"),paths,NULL,NULL);
    free(paths);
}

static bool commit_focused;

static void commit_card(cui_ctx *ui, int64_t root) {
    const yc_palette *p = ui_pal();
    int total = 0, ticked = group_ticked(-1, &total);
    bool can = (ticked > 0 || M.commit_amend) && !M.git_busy;
    cui_box(ui, .width = CUI_FILL, .pad_x = 8, .pad_bottom = 8, .pad_top = 4) {
        cui_column(ui, .width = CUI_FILL, .bg = ui_over(p->editor_bg, p->hover), .radius = UI_RADIUS_CARD - 4, .border = commit_focused ? 1.0f : 0.0f,
                   .border_color = ui_c(p->accent), .pad = 8, .gap = 6) {
            cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
                kit_checkbox(ui, "check-" "Amend the last commit", TR(git_amend), &M.commit_amend);
                cui_box(ui, .width = CUI_FILL) {}
                if (M.git_writing) kit_loader(ui, KIT_LOADER_DOTS, 10);   /* the message being written by the agent */
                else if (kit_link(ui, "write-message", TR(git_write_message)) && ticked > 0) write_message(root);
            }
            int f = kit_textarea(ui, "commit-msg", M.commit_msg, sizeof M.commit_msg, .placeholder = commit_hint(), .height = 48, .disabled = M.git_busy);
            if (f & CUI_FOCUSED) commit_focused = true;
            if (f & CUI_BLURRED) commit_focused = false;
            bool submit = commit_focused && can && ui_key(ui, UI_K_COMMIT);
            cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
                char label[64];
                if (M.commit_amend && !ticked) yc_snprintf(label, sizeof label, "%s", TR(git_amend_button));
                else TRF(label, sizeof label, git_commit_files, TN("n", ticked));
                if (cbutton(ui, "commit", label, true, can) || submit) commit(root, false);
                if (cbutton(ui, "commit-push", TR(git_commit_push), false, can)) commit(root, true);
                cui_box(ui, .width = CUI_FILL) {}
                if (M.git_busy) kit_loader(ui, M.git_net ? KIT_LOADER_ORBIT : KIT_LOADER_BARS, 12);   /* a network wait, or local steps */
                if (M.git_busy && M.git_net && kit_link(ui, "git-cancel", TR(git_cancel))) ui_cmd(CMD_GIT_CANCEL, 0, root, NULL, NULL, 0, 0);   /* C5 */
                kit_dropdown(ui, "git-more", .icon = CUI_ICON_CHEVRON_DOWN, .tip = TR(common_more)) {
                    extra_commit(ui,root);
                    if (kit_menu_item(ui, TR(git_push))) { M.git_busy = M.git_net = true; ui_cmd(CMD_GIT_PUSH, 0, root, NULL, NULL, 0, 0); }
                    if (kit_menu_item(ui, TR(git_open_pr))) { M.git_busy = true; ui_cmd(CMD_GIT_PR, 0, root, NULL, NULL, 0, 0); }
                    if (kit_menu_item(ui,TR(git_tick_all))) toggle_scope(root,-1,true);
                    if (kit_menu_item(ui,TR(git_untick_all))) toggle_scope(root,-1,false);
                }
            }
            if (M.git_fail && M.git_fail_root == root) {   /* the commit failed (a hook, a conflict): what git said, and the agent to fix it */
                cui_column(ui, .width = CUI_FILL, .gap = 4, .pad = 6, .radius = 6, .bg = ui_c(yc_alpha(p->error, 0.08f))) {
                    char head[400];
                    yc_snprintf(head, sizeof head, "%.390s", M.git_fail);
                    kit_text(ui, head, .small = true, .tone = KIT_TONE_ERROR, .fill = true);
                    cui_row(ui, .width = CUI_FILL, .gap = 8, .justify = CUI_JUSTIFY_END) {
                        if (kit_link(ui, "fail-dismiss", TR(git_dismiss))) yc_replace(&M.git_fail, NULL);
                        ui_thread *to = ui_thread_on_root(root);
                        if (to && kit_button(ui, "fail-fix", TR(git_fix_with_agent), KIT_BUTTON_TINTED, true)) {
                            char *msg = yc_printf("%s\n\n```\n%s\n```", TR(git_fix_prompt), M.git_fail);
                            ui_cmd(CMD_PROMPT, 0, to->id, msg, NULL, 0, 0);
                            free(msg);
                            yc_replace(&M.git_fail, NULL);
                            ui_select_thread(to->id);
                        }
                    }
                }
            }
        }
    }
}

/* 切换显示只改变排版。刷新、查看某轮改动仍沿用当前的数据来源。 */
void ui_git_tools(cui_ctx *ui, int64_t root) {
    ui_thread *t = model_thread(M.selected);   /* the turns: the selected thread's, when it is on the folder */
    if (t && t->root != root) t = NULL;
    if (ui_sidebar_tool(ui, "git-list", ICON_CHANGE_LIST, TR(git_file_list), !M.git_tree)) M.git_tree = false;
    if (ui_sidebar_tool(ui, "git-tree", ICON_CHANGE_TREE, TR(git_file_tree), M.git_tree)) M.git_tree = true;
    if (ui_sidebar_tool(ui, "git-refresh", ICON_REFRESH, TR(common_refresh), false)) {
        if (t && M.diff_turn) ui_load_changes(t, M.diff_turn);
        else ui_load_root_changes(root);
    }
    const char *tip = TR(git_what_to_show);
    bool menu;
    const char *id = "git-source-menu";
    if (ui_sidebar_tool(ui, "git-source", ICON_MORE, tip, cui_popover_is_open(ui, id))) cui_popover_toggle(ui, id);
    menu = kit_menu_begin_ex(ui, id, &(kit_menu_opts){0});
    if (menu) {
        if (kit_menu_item(ui,L("显示与排序","View and sort"),.shortcut="›")) ui_side_more(ui,root,"",display_items);
        if (!M.diff_turn && M.ndiff && kit_menu_item(ui,TR(common_changes),.shortcut="›")) ui_side_more(ui,root,"",change_items);
        if (kit_menu_item(ui,L("历史与储藏","History and stashes"))) ui_history_open(root);
        if (kit_menu_item(ui,TR(forge_title))) ui_tab_open_forge(root);
        if (kit_menu_item(ui,L("远程仓库","Remotes"),.shortcut="›")) ui_side_more(ui,root,"",remote_items);
        ui_side_item(ui,root,SIDE_TAG,L("新建标签…","New tag…"),NULL,NULL,L("标签名","Tag name"));
        ui_side_item(ui,root,SIDE_PRUNE,L("清理失效工作树…","Prune worktrees…"),NULL,NULL,NULL);
        ui_side_item(ui,root,SIDE_STATUS,L("Git 状态","Git status"),NULL,NULL,NULL);
        kit_menu_separator(ui);
        if (kit_menu_item(ui, TR(git_working_tree), .checked = M.diff_turn == 0)) ui_load_root_changes(root);
        if (t && t->turns) kit_menu_separator(ui);
        for (int k = t ? t->turns : 0; k >= 1 && k > t->turns - 20; k--) {
            char label[32];
            TRF(label, sizeof label, git_changed_in_turn, TN("n", k));
            if (kit_menu_item(ui, label, .checked = M.diff_turn == k)) ui_load_changes(t, k);
        }
        kit_menu_end(ui);
    }
}

/* self test: a file's box, a commit with the message, a discard as the dialog would */
void ui_git_test_skip(const char *path, bool skip) { set_skip(path, skip); }
void ui_git_test_commit(int64_t root, const char *message) { yc_snprintf(M.commit_msg, sizeof M.commit_msg, "%s", message); commit(root, false); }

/* ---- the other repositories in the folder, and the worktrees (RK_REPOS) ---- */

#define MAX_OTHER 32
#define MAX_OTHER_FILES 50
#define MAX_TREES 64   /* rows kept; past it "N more" (the core works out the state of the first 12 only, gitrepos.c) */

typedef struct { char letter; char path[256]; } other_file;
typedef struct { char rel[256], branch[96]; int changes, nfiles; other_file files[MAX_OTHER_FILES]; } other_repo;
typedef struct { char path[512], name[128], branch[96]; bool current, main, locked, ours; int ahead, changes; } worktree;   /* main: the repository's own (git lists it first); current: the folder shown */

static other_repo others[MAX_OTHER];
static int nothers;
static worktree trees[MAX_TREES];
static int ntrees, trees_more;   /* more: listed past MAX_TREES */
static int64_t parsed_root = -1;   /* the RK_REPOS parsed into others and trees: its root and version */
static uint64_t parsed_ver;
static bool repo_closed[MAX_OTHER + 2];   /* the current one, each other one, the unchanged ones */
static bool trees_closed;
/* the folds kept across runs (session.c "folds"): the file groups, the current repository, the unchanged ones,
 * the worktrees (the other repositories' are by their place in a list that changes: not kept) */
int ui_git_folds(bool **out, int cap) {
    bool *all[] = { &group_closed[0], &group_closed[1], &group_closed[2], &repo_closed[0], &repo_closed[MAX_OTHER + 1], &trees_closed };
    int n = 0;
    for (int i = 0; i < (int)(sizeof all / sizeof all[0]) && n < cap; i++) out[n++] = all[i];
    return n;
}

static int fields(char *line, char **f, int max) {   /* splits at tabs, in place */
    int n = 0;
    for (char *p = line; n < max;) {
        f[n++] = p;
        char *tab = strchr(p, '\t');
        if (!tab) break;
        *tab = 0;
        p = tab + 1;
    }
    return n;
}

static bool is_other_repo(const char *path) {
    size_t n = strlen(path);
    if (n && path[n - 1] == '/') n--;
    for (int i = 0; i < nothers; i++) if (strlen(others[i].rel) == n && !strncmp(others[i].rel, path, n)) return true;
    return false;
}

/* the folder's RK_REPOS ("R ..." and "F ..." lines, "--", then "W ..." lines), parsed once a version */
static void parse_repos(int64_t root) {
    const ui_res *res = ui_res_use(ui_rkey(RK_REPOS, root), YC_PRIO_VISIBLE);
    if (parsed_root == root && parsed_ver == res->ver) return;
    parsed_root = root;
    parsed_ver = res->ver;
    nothers = ntrees = trees_more = 0;
    if (!res->blob) return;
    const char *split = strstr(res->blob, "--\n");
    char *text = split ? yc_strndup(res->blob, (size_t)(split - res->blob)) : yc_strdup(res->blob);
    for (char *line = text; line && *line;) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *f[4];
        int n = fields(line, f, 4);
        if (n == 4 && f[0][0] == 'R' && nothers < MAX_OTHER) {
            other_repo *r = &others[nothers++];
            memset(r, 0, sizeof *r);
            yc_snprintf(r->rel, sizeof r->rel, "%s", f[1]);
            yc_snprintf(r->branch, sizeof r->branch, "%s", f[2]);
            r->changes = atoi(f[3]);
        } else if (n == 3 && f[0][0] == 'F' && nothers && others[nothers - 1].nfiles < MAX_OTHER_FILES) {
            other_repo *r = &others[nothers - 1];
            r->files[r->nfiles].letter = f[1][0];
            yc_snprintf(r->files[r->nfiles++].path, sizeof r->files[0].path, "%s", f[2]);
        }
        line = nl ? nl + 1 : NULL;
    }
    free(text);
    text = yc_strdup(split ? split + 3 : "");
    for (char *line = text; line && *line;) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *f[9];
        int nf = fields(line, f, 9);
        if (nf >= 8 && f[0][0] == 'W' && ntrees == MAX_TREES) trees_more++;
        else if (nf >= 8 && f[0][0] == 'W') {
            worktree *w = &trees[ntrees++];
            w->main = ntrees == 1;
            w->ours = nf >= 9 && atoi(f[8]) != 0;
            yc_snprintf(w->path, sizeof w->path, "%s", f[1]);
            yc_snprintf(w->name, sizeof w->name, "%s", f[2]);
            yc_snprintf(w->branch, sizeof w->branch, "%s", f[3]);
            w->current = atoi(f[4]) != 0;
            w->ahead = atoi(f[5]);
            w->changes = atoi(f[6]);
            w->locked = atoi(f[7]) != 0;
        }
        line = nl ? nl + 1 : NULL;
    }
    free(text);
}

/* a repository's row (Winc's repository title row): chevron, box (the current one's), its name,
 * "Current" in the accent or its branch, the count */
typedef struct { char name[256], branch[96], count[16]; float turn; int box, depth; bool current, hovered, group; } repo_paint;

static void paint_repo(cui_ctx *ui, cui_rect r, void *user) {
    const repo_paint *g = user;
    const yc_palette *p = ui_pal();
    if (M.git_tree && g->current) cui_draw_rect(ui, r, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    kit_row_band(ui, r, false, false, g->hovered);
    if (g->depth) change_guides(ui, r, g->depth);
    float cy = r.y + r.h / 2, x = change_box(r, g->depth) - 15, ty = ui_text_top(ui, CUI_FONT_BODY, UI_FONT, r.y, r.h);
    ui_icon_chevron(ui, x, cy, 6, g->turn * 1.57079633f, ui_c(p->text_dim));
    x += 15;
    if (g->box != KIT_NO_BOX) { ui_icon_checkbox(ui, x, cy, g->box, ui_c(p->accent_fill), ui_c(p->text_dim), ui_c(p->text_on_accent)); x += 14; }
    if (!g->group) {
        ui_icon_folder_line(ui, x + 2, cy, ui_c(p->text_muted));
        x += 17;
    }
    float cw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, g->count, -1).width;
    float room = r.x + r.w - 24 - cw - x;
    if (g->current) room -= cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, TR(git_current), -1).width + 8;
    char label[256];
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT, g->name, room, true, label, sizeof label);
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(g->group ? p->text_muted : p->text), label, -1);
    x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, label, -1).width + 8;
    if (g->current) cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->accent), TR(git_current), -1);
    else if (g->branch[0]) {
        ui_icon_branch(ui, x + 4, cy, ui_c(p->text_dim));
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x + 12, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) }, ui_c(p->text_dim), g->branch, -1);
    }
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ r.x + r.w - 16 - cw, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) },
                  ui_c(p->text_dim), g->count, -1);
}

static int repo_row(cui_ctx *ui, const char *id, const repo_paint *in, bool open, float *fold) {
    repo_paint g = *in;
    char fid[64];
    yc_snprintf(fid, sizeof fid, "%s-fold", id);
    g.turn = kit_fold_progress(ui, fid, open);
    *fold = g.turn;
    g.hovered = ui_hovering(ui, id);
    cui_rect last = cui_get_rect(ui, cui_make_id(ui, id));
    cui_canvas_result r = ui_painted(ui, id, CUI_FILL, CUI_PX(UI_TREE_ROW), paint_repo, &g, sizeof g);
    if (!r.clicked) return KIT_HIT_NONE;
    cui_vec2 m = cui_mouse_pos(ui);
    float box = change_box(last, g.depth);
    if (g.box != KIT_NO_BOX && m.x >= box - 8 && m.x < box + 8) return KIT_HIT_BOX;
    return KIT_HIT_ROW;
}

static bool in_group(const ui_diff_file *f, int group) {
    return (group<0 || (M.git_index ? !f->staged : untracked(f))==(group==1)) && !is_other_repo(f->path);
}

/* 每次 Git 返回一版改动时才构建索引。更改、未跟踪和单轮改动的折叠状态分别保存。 */
static ui_change_tree *group_tree(int group) {
    typedef struct {
        int64_t root, thread;
        int turn;
        unsigned gen;
        bool staging;
        uint64_t repos;
        ui_change_tree tree;
    } tree_cache;
    static tree_cache cache[3];
    tree_cache *c = &cache[group + 1];
    int64_t thread = M.diff_turn ? M.diff_thread : 0;
    bool same = c->staging==M.git_index && c->root == M.diff_root && c->thread == thread && c->turn == M.diff_turn;
    if (!same || c->gen != M.diff_gen || c->repos != parsed_ver) {
        ui_change_path *paths = malloc((size_t)M.ndiff * sizeof *paths);
        if (!paths && M.ndiff) abort();
        int n = 0;
        for (int i = 0; i < M.ndiff; i++) {
            const ui_diff_file *f = &M.diff_files[i];
            if (in_group(f, group)) paths[n++] = (ui_change_path){ f->path, i };
        }
        ui_change_tree_build(&c->tree, paths, n, same);
        free(paths);
        c->root = M.diff_root;
        c->thread = thread;
        c->turn = M.diff_turn;
        c->gen = M.diff_gen;
        c->staging=M.git_index;
        c->repos = parsed_ver;
    }
    return &c->tree;
}

static int box_state(int group, int ticked, int count) {
    return group < 0 ? KIT_NO_BOX : ticked == count ? 1 : ticked ? 0 : -1;
}

static void tree_rows(cui_ctx *ui, ui_change_tree *tree, int64_t root, int group, bool diff_shown, int depth) {
    /* 从叶子向上累加。折叠只影响绘制，不影响勾选范围和三态。 */
    for (int i = 0; i < tree->count; i++) tree->rows[i].ticked = 0;
    for (int i = tree->count - 1; i >= 0; i--) {
        ui_change_row *row = &tree->rows[i];
        if (!row->dir && group >= 0) row->ticked = selected(&M.diff_files[row->file]);
        if (row->parent >= 0) tree->rows[row->parent].ticked += row->ticked;
    }
    for (int i = 0; i < tree->count;) {
        ui_change_row *row = &tree->rows[i];
        if (!row->dir) {
            file_row(ui, root, row->file, group, diff_shown, depth + row->depth);
            i++;
            continue;
        }
        repo_paint g = { .box = box_state(group, row->ticked, row->count), .depth = depth + row->depth };
        const char *slash = strrchr(row->dir, '/');
        yc_snprintf(g.name, sizeof g.name, "%s", slash ? slash + 1 : row->dir);
        yc_snprintf(g.count, sizeof g.count, "%d", row->count);
        cui_push_id(ui, row->dir);
        float fold;
        int hit = repo_row(ui, "change-folder", &g, !row->closed, &fold);
        if (ui_hovering(ui, "change-folder")) kit_tooltip(ui, row->dir, UI_K_NONE);
        cui_pop_id(ui);
        if (hit == KIT_HIT_BOX) {
            yc_buf b={0};
            for (int j=i+1;j<row->end;j++) {
                const ui_change_row *child=&tree->rows[j];
                if (child->dir) continue;
                const char *path=M.diff_files[child->file].path;
                if (M.git_index) { if (b.len) yc_buf_puts(&b,"\n"); yc_buf_puts(&b,path); }
                else set_skip(path,row->ticked==row->count);
            }
            if (M.git_index) stage_paths(root,b.p,row->ticked!=row->count);
            yc_buf_free(&b);
        } else if (hit == KIT_HIT_ROW) row->closed = !row->closed;
        i = row->closed ? row->end : i + 1;
    }
}

static int sort_change(const void *a,const void *b) {
    const ui_diff_file *x=&M.diff_files[*(const int *)a],*y=&M.diff_files[*(const int *)b];
    int cmp=M.git_order==1?strcasecmp(yc_basename(x->path),yc_basename(y->path)):M.git_order==2?x->status-y->status:0;
    return cmp?cmp:strcmp(x->path,y->path);
}
/* -1 为只读的单轮改动，0 为更改，1 为未跟踪。列表和树共用勾选、冲突处理和差异预览。 */
static void group_rows(cui_ctx *ui, int64_t root, int group, const char *title, bool diff_shown, bool nested) {
    int total = 0, ticked = group >= 0 ? group_ticked(group, &total) : 0;
    if (group < 0) total = M.ndiff;
    if (!total) return;
    int slot = group + 1;
    char gid[16], count[16];
    yc_snprintf(gid, sizeof gid, "grp-%d", group);
    yc_snprintf(count, sizeof count, "%d", total);
    float fold;
    int hit, box = box_state(group, ticked, total);
    if (M.git_tree && nested) {
        repo_paint g = { .box = box, .depth = 1, .group = true };
        yc_snprintf(g.name, sizeof g.name, "%s", title);
        yc_snprintf(g.count, sizeof g.count, "%d", total);
        hit = repo_row(ui, gid, &g, !group_closed[slot], &fold);
    } else {
        hit = kit_group(ui, gid, !group_closed[slot], &fold, .title = title, .count = count,
                        .box = box, .chevron_x = nested ? 37 : 22, .box_x = nested ? BOX_X + 16 : BOX_X);
    }
    if (hit == KIT_HIT_BOX) {
        toggle_scope(root,group,ticked!=total);
    } else if (hit == KIT_HIT_ROW) group_closed[slot] = !group_closed[slot];
    ui_change_tree *tree = M.git_tree ? group_tree(group) : NULL;
    if (!kit_fold_begin(ui, fold, !group_closed[slot], (float)(tree ? tree->count : total) * UI_TREE_ROW)) return;
    if (tree) {
        cui_push_id(ui, gid);
        tree_rows(ui, tree, root, group, diff_shown, nested ? 2 : 1);
        cui_pop_id(ui);
    } else {
        int *order=malloc((size_t)M.ndiff*sizeof *order), n=0;
        for (int i=0;i<M.ndiff;i++) if (in_group(&M.diff_files[i],group)) order[n++]=i;
        if (M.git_order && group>=0) yc_qsort(order,(size_t)n,sizeof *order,sort_change);
        for (int i=0;i<n;i++) file_row(ui,root,order[i],group,diff_shown,0);
        free(order);
    }
    kit_fold_end(ui);
}

/* a file of another repository: its icon, its name and folder, its letter; a click opens it */
typedef struct { char name[256], dir[256]; char letter; bool hovered; } other_file_paint;

static void paint_other_file(cui_ctx *ui, cui_rect r, void *user) {
    const other_file_paint *f = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, r, false, false, f->hovered);
    float cy = r.y + r.h / 2, x = r.x + BOX_X + 16;
    if (M.git_tree) {
        change_guides(ui, r, 1);
        x = change_box(r, 1);
        ui_icon_status_lock(ui, x, cy, false, ui_c(p->text_dim));
        x += 14;
    }
    ui_icon_file(ui, x + 1.5f, cy, f->name, p->dark);
    x += 20;
    float right = r.x + r.w - 35;
    paint_change_label(ui, r, x, right, f->name, f->dir, f->letter == 'D');
    char letter[2] = { f->letter, 0 };
    float lw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, letter, -1).width;
    char st = f->letter == 'U' ? 'A' : f->letter;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ r.x + r.w - 16 - lw, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) },
                  ui_c(status_color(p, st)), letter, -1);
}

/* a repository without changes: its folder and its branch, one level in */
static void paint_clean_repo(cui_ctx *ui, cui_rect r, void *user) {
    const repo_paint *g = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, r, false, false, g->hovered);
    float cy = r.y + r.h / 2, x = r.x + 37, ty = ui_text_top(ui, CUI_FONT_BODY, UI_FONT, r.y, r.h);
    ui_icon_folder_line(ui, x, cy, ui_c(p->text_muted));
    x += 12;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text_muted), g->name, -1);
    x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, g->name, -1).width + 10;
    if (!g->branch[0]) return;
    ui_icon_branch(ui, x + 4, cy, ui_c(p->text_dim));
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x + 12, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) }, ui_c(p->text_dim), g->branch, -1);
}

static void other_repos(cui_ctx *ui, int64_t root) {
    int unchanged = 0;
    for (int i = 0; i < nothers; i++) {
        other_repo *r = &others[i];
        if (!r->changes) { unchanged++; continue; }
        repo_paint g;
        memset(&g, 0, sizeof g);
        yc_snprintf(g.name, sizeof g.name, "%s", r->rel);
        yc_snprintf(g.branch, sizeof g.branch, "%s", r->branch);
        yc_snprintf(g.count, sizeof g.count, "%d", r->changes);
        g.box = KIT_NO_BOX;
        char id[24];
        yc_snprintf(id, sizeof id, "repo-%d", i);
        float fold;
        if (repo_row(ui, id, &g, !repo_closed[i + 1], &fold) == KIT_HIT_ROW) repo_closed[i + 1] = !repo_closed[i + 1];
        if (!kit_fold_begin(ui, fold, !repo_closed[i + 1], (float)r->nfiles * UI_TREE_ROW)) continue;
        for (int k = 0; k < r->nfiles; k++) {
            other_file_paint fp;
            memset(&fp, 0, sizeof fp);
            const char *sl = strrchr(r->files[k].path, '/');
            yc_snprintf(fp.name, sizeof fp.name, "%s", sl ? sl + 1 : r->files[k].path);
            if (sl) yc_snprintf(fp.dir, sizeof fp.dir, "%.*s", (int)(sl - r->files[k].path), r->files[k].path);
            fp.letter = r->files[k].letter;
            char fid[32];
            yc_snprintf(fid, sizeof fid, "repo-%d-%d", i, k);
            fp.hovered = ui_hovering(ui, fid);
            if (ui_painted(ui, fid, CUI_FILL, CUI_PX(UI_TREE_ROW), paint_other_file, &fp, sizeof fp).clicked && fp.letter != 'D') {
                char rel[600];
                yc_snprintf(rel, sizeof rel, "%s/%s", r->rel, r->files[k].path);
                ui_tab_open_file(root, rel, false);
            }
        }
        kit_fold_end(ui);
    }
    if (!unchanged) return;
    char count[16];
    yc_snprintf(count, sizeof count, "%d", unchanged);
    float fold;
    if (kit_group(ui, "repos-clean", !repo_closed[MAX_OTHER + 1], &fold, .title = TR(git_clean_repos), .count = count, .box = KIT_NO_BOX) == KIT_HIT_ROW)
        repo_closed[MAX_OTHER + 1] = !repo_closed[MAX_OTHER + 1];
    if (!kit_fold_begin(ui, fold, !repo_closed[MAX_OTHER + 1], (float)unchanged * UI_TREE_ROW)) return;
    for (int i = 0; i < nothers; i++) {
        if (others[i].changes) continue;
        repo_paint g;
        memset(&g, 0, sizeof g);
        yc_snprintf(g.name, sizeof g.name, "%s", others[i].rel);
        yc_snprintf(g.branch, sizeof g.branch, "%s", others[i].branch);
        g.box = KIT_NO_BOX;
        char id[24];
        yc_snprintf(id, sizeof id, "clean-%d", i);
        g.hovered = ui_hovering(ui, id);
        ui_painted(ui, id, CUI_FILL, CUI_PX(UI_TREE_ROW), paint_clean_repo, &g, sizeof g);
    }
    kit_fold_end(ui);
}

/* the worktrees (Winc's worktrees.rs): a line above, the title with the count, a row each: the icon,
 * the name, "Current" or the branch, at the right the changes, or merged / commits ahead */
typedef struct { char name[128], branch[96], right[48]; bool current, hovered, external; } tree_paint;

static void paint_tree(cui_ctx *ui, cui_rect r, void *user) {
    const tree_paint *w = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, r, false, false, w->hovered);
    float cy = r.y + r.h / 2, x = r.x + 30 + KIT_CHILD_INDENT, ty = ui_text_top(ui, CUI_FONT_BODY, UI_FONT, r.y, r.h);   /* a level in from "Worktrees" */
    ui_icon_worktree(ui, x, cy, ui_c(w->current ? p->accent : p->text_muted));
    x += 14;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text), w->name, -1);
    x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, w->name, -1).width + 8;
    if (w->current) cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->accent), TR(git_current), -1);
    else if (w->branch[0]) {
        ui_icon_branch(ui, x + 4, cy, ui_c(p->text_dim));
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x + 12, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) }, ui_c(p->text_dim), w->branch, -1);
        x += 12 + cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, w->branch, -1).width + 8;
    }
    if (w->external)   /* not made by ycode: no delete */
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) }, ui_c(p->text_dim), TR(git_worktree_external), -1);
    float rw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, w->right, -1).width;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ r.x + r.w - 16 - rw, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) },
                  ui_c(p->text_dim), w->right, -1);
}

/* a worktree row's menu: a thread in it, the folder shown or its path copied, and for one ycode made, delete (its
 * thread's delete dialog: the worktree goes with it) */
static ui_thread *tree_owner(const worktree *w) {   /* the thread ycode made it for (none: the repository's own, another's) */
    if (w->main) return NULL;
    for (int i = 0; i < M.nthreads; i++) if (M.threads[i]->worktree && !strcmp(M.threads[i]->worktree, w->path)) return M.threads[i];
    return NULL;
}

/* "Open" (the row's hover button): its thread; none, a new one there */
static void tree_open(const worktree *w) {
    ui_thread *owner = tree_owner(w);
    ui_project *proj = model_project(M.current_project);
    if (owner) ui_select_thread(owner->id);
    else if (proj) ui_new_thread_in(proj->id, w->main ? NULL : w->path);
}

static int tree_test_open = -1;   /* self test: this row's "Open" pressed */
static int tree_test_back = -1, tree_test_back_what;   /* self test: this row's menu asked to bring its work back */
static bool tree_open_shown;      /* self test: a row's "Open" shown last frame */
void ui_git_test_tree_open(int row) { tree_test_open = row; }
void ui_git_test_tree_back(int row, int what) { tree_test_back = row; tree_test_back_what = what; }
bool ui_git_test_tree_open_shown(void) { return tree_open_shown; }
static int tree_test_hover = -1;
void ui_git_test_tree_hover(int row) { tree_test_hover = row; }
int ui_git_test_tree_row(const char *path) {   /* self test: the row of the worktree at path (-1: not listed) */
    for (int i = 0; i < ntrees; i++) if (!strcmp(trees[i].path, path)) return i;
    return -1;
}

static void tree_menu(cui_ctx *ui, const worktree *w) {
    if (!kit_context_menu_begin(ui, "tree-menu")) return;
    ui_project *proj = model_project(M.current_project);
    ui_thread *owner = tree_owner(w);
    if (owner && kit_menu_item(ui, TR(git_worktree_open_thread))) ui_select_thread(owner->id);
    if (kit_menu_item(ui, TR(git_worktree_new_thread)) && proj) ui_new_thread_in(proj->id, w->main ? NULL : w->path);
    if (owner && owner->wt_state == YC_WT_READY) {   /* worktree step 5: its work brought back (as its chip's menu, the review bar) */
        bool idle = !ui_thread_busy(owner);
        kit_menu_separator(ui);
        if (owner->wt_merging) {
            if (kit_menu_item(ui, TR(composer_wt_resolve), .disabled = !idle)) ui_cmd(CMD_PROMPT, 0, owner->id, TR(composer_wt_resolve_prompt), NULL, 0, 0);
            if (kit_menu_item(ui, TR(composer_wt_abort), .disabled = !idle)) ui_cmd(CMD_WORKTREE, 0, owner->id, NULL, NULL, YC_WT_MERGE_ABORT, 0);
        } else {
            if (kit_menu_item(ui, TR(composer_wt_apply), .disabled = !idle)) ui_cmd(CMD_WORKTREE, 0, owner->id, NULL, NULL, YC_WT_APPLY, 0);
            if (w->changes > 0 && kit_menu_item(ui, TR(composer_wt_apply_all), .disabled = !idle)) ui_cmd(CMD_WORKTREE, 0, owner->id, NULL, NULL, YC_WT_APPLY, 1);
            if (kit_menu_item(ui, TR(composer_wt_update), .disabled = !idle)) ui_cmd(CMD_WORKTREE, 0, owner->id, NULL, NULL, YC_WT_UPDATE, 0);
        }
    }
    kit_menu_separator(ui);
    if (kit_menu_item(ui, TR(files_reveal))) ui_cmd(CMD_REVEAL, 0, 0, w->path, NULL, 0, 0);
    if (kit_menu_item(ui, TR(files_copy_path))) cui_set_clipboard_text(ui, w->path);
    if (w->ours && !w->main) {
        kit_menu_separator(ui);
        if (kit_menu_item(ui, TR(git_worktree_delete), .danger = true, .disabled = !owner) && owner) ui_delete_thread(owner);
    }
    kit_menu_end(ui);
}

static struct { int row; cui_rect r; } tree_hot = { -1 }, tree_hot_next = { -1 };   /* the row hovered while on its button */

static void worktrees(cui_ctx *ui) {
    tree_open_shown = false;
    if (ntrees < 2) return;   /* only the folder itself: nothing to tell */
    kit_separator(ui);
    char count[16];
    yc_snprintf(count, sizeof count, "%d", ntrees);
    float fold;
    if (kit_group(ui, "worktrees", !trees_closed, &fold, .title = TR(git_worktrees), .count = count, .box = KIT_NO_BOX) == KIT_HIT_ROW) trees_closed = !trees_closed;
    if (!kit_fold_begin(ui, fold, !trees_closed, (float)(ntrees + (trees_more > 0)) * UI_TREE_ROW)) return;
    for (int i = 0; i < ntrees; i++) {
        const worktree *w = &trees[i];
        tree_paint tp;
        memset(&tp, 0, sizeof tp);
        yc_snprintf(tp.name, sizeof tp.name, "%s", w->main ? TR(git_main_worktree) : w->name);   /* (seen from inside a worktree, that one is current) */
        yc_snprintf(tp.branch, sizeof tp.branch, "%s", w->branch);
        tp.current = w->current;
        tp.external = !w->main && !w->ours;
        if (w->changes > 0 || (w->current && w->changes >= 0)) yc_snprintf(tp.right, sizeof tp.right, "%d", w->changes);
        else if (w->ahead == 0 && w->changes == 0) yc_snprintf(tp.right, sizeof tp.right, "%s", TR(git_merged));
        else if (w->ahead > 0) TRF(tp.right, sizeof tp.right, git_ahead, TN("n", w->ahead));
        char id[24];
        yc_snprintf(id, sizeof id, "tree-%d", i);
        cui_vec2 m = cui_mouse_pos(ui);   /* hovered: its canvas, or last frame's place (the "Open" button over it takes the hover) */
        bool on_btn = tree_hot.row == i && m.x >= tree_hot.r.x && m.x < tree_hot.r.x + tree_hot.r.w && m.y >= tree_hot.r.y && m.y < tree_hot.r.y + tree_hot.r.h;
        tp.hovered = ui_hovering(ui, id) || on_btn || tree_test_open == i || tree_test_hover == i;
        if (tp.hovered) tp.right[0] = 0;   /* (the button there) */
        ui_thread *owner = tree_owner(w);
        if (tree_test_back == i && owner) { ui_cmd(CMD_WORKTREE, 0, owner->id, NULL, NULL, tree_test_back_what, 0); tree_test_back = -1; }
        cui_push_id_int(ui, i);
        cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_PX(UI_TREE_ROW)) {
            cui_canvas_result r = ui_painted(ui, id, CUI_FILL, CUI_PX(UI_TREE_ROW), paint_tree, &tp, sizeof tp);
            if (tp.hovered) { tree_hot_next.row = i; tree_hot_next.r = r.rect; }
            if (tp.hovered && !on_btn) kit_tooltip(ui, w->path, UI_K_NONE);
            tree_menu(ui, w);
            if (tp.hovered)
                cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .justify = CUI_JUSTIFY_END, .align = CUI_ALIGN_CENTER, .pad_right = 10) {
                    tree_open_shown = true;
                    if (kit_button_ex(ui, "tree-open", TR(git_worktree_open), KIT_BUTTON_GHOST, true, owner ? TR(git_worktree_open_thread) : TR(git_worktree_new_thread))
                        || tree_test_open == i) { tree_test_open = -1; tree_open(w); }
                }
        }
        cui_pop_id(ui);
    }
    tree_hot = tree_hot_next;
    memset(&tree_hot_next, 0, sizeof tree_hot_next);
    if (trees_more > 0) {   /* past MAX_TREES: said, not drawn */
        char more[64];
        TRF(more, sizeof more, git_worktrees_more, TN("n", trees_more));
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(UI_TREE_ROW), .align = CUI_ALIGN_CENTER, .pad_left = 44 + KIT_CHILD_INDENT) {
            kit_text(ui, more, .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
        }
    }
    kit_fold_end(ui);
}

void ui_git_view(cui_ctx *ui) {
    int64_t root = model_current_root();   /* the selected thread's folder, else the project's */
    ui_thread *t = model_thread(M.selected);
    if (t && t->root != root) t = NULL;
    if (!root) {
        cui_box(ui, .width = CUI_FILL, .pad = 12) {
            kit_text(ui, TR(git_select_thread), .small = true, .tone = KIT_TONE_MUTED, .fill = true);
        }
        return;
    }
    /* the folder's working tree, or a turn of the thread selected on it */
    bool shown = M.diff_root == root && (!M.diff_turn || (t && M.diff_thread == t->id));
    if (!shown) ui_load_root_changes(root);
    model_changes_use(YC_PRIO_VISIBLE);
    context_paint cp;
    memset(&cp, 0, sizeof cp);
    const char *folder = model_root_path(root), *branch = model_root_branch(root);
    const char *base = folder ? strrchr(folder, '/') : NULL;
    yc_snprintf(cp.folder, sizeof cp.folder, "%s", base ? base + 1 : folder ? folder : "");
    yc_snprintf(cp.branch, sizeof cp.branch, "%s", branch ? branch : "");
    if (t && t->worktree)
        ui_painted(ui, "git-context", CUI_FILL, CUI_PX(UI_TREE_ROW + 4), paint_context, &cp, sizeof cp);
    if (M.diff_error) {
        cui_box(ui, .pad = 12, .width = CUI_FILL) {
            kit_text(ui, M.diff_error, .small = true, .tone = KIT_TONE_WARNING, .fill = true);
        }
        return;
    }
    ui_tab *active = ui_tab_active();
    bool diff_shown = active && active->kind == TAB_DIFF;
    parse_repos(root);
    untick_new_untracked();
    if (G.root!=root || G.version!=M.diff_gen || G.count!=M.ndiff) {
        free(G.pick); G.pick=calloc((size_t)M.ndiff+1,sizeof *G.pick);
        G.version=M.diff_gen; G.root=root; G.count=M.ndiff; G.anchor=-1;
    }
    if (skip_root!=root) skip_once=false;
    for (int i = 0; i < M.ndiff; i++) if (is_other_repo(M.diff_files[i].path) && !skipped(M.diff_files[i].path)) set_skip(M.diff_files[i].path, true);
    cui_scroll(ui, .id = "changes", .width = CUI_FILL, .height = CUI_FILL) {
        static double loading_since;
        if (M.diff_loading && !M.ndiff) {   /* the first answer not here yet: placeholder rows, from 150 ms on */
            if (!loading_since) loading_since = cui_time(ui);
            kit_skeleton(ui, "git-loading", 4, UI_TREE_ROW, 37, KIT_AT_ONCE(loading_since));   /* the list is empty: at once */
        } else loading_since = 0;
        if (!M.ndiff && !M.diff_loading)
            cui_box(ui, .width = CUI_FILL, .pad_x = 16, .pad_top = 12) {
                kit_text(ui, M.diff_turn ? TR(git_turn_no_files) : TR(git_nothing), .small = true, .tone = KIT_TONE_DIM);
            }
        if (M.diff_turn) {
            char title[48];
            TRF(title, sizeof title, git_changed_in_turn, TN("n", M.diff_turn));
            group_rows(ui, root, -1, title, diff_shown, false);
        } else if (nothers || M.ndiff) {   /* 树形视图以当前仓库为根，普通列表保留原有分组。 */
            int total = 0, ticked = group_ticked(-1, &total);
            repo_paint g;
            memset(&g, 0, sizeof g);
            yc_snprintf(g.name, sizeof g.name, "%s", cp.folder);
            yc_snprintf(g.count, sizeof g.count, "%d", total);
            g.current = true;
            g.box = !total ? KIT_NO_BOX : ticked == total ? 1 : ticked ? 0 : -1;
            const yc_palette *p = ui_pal();
            cui_column(ui, .width = CUI_FILL, .pad_x = 0) {
                cui_column(ui, .width = CUI_FILL, .bg = M.git_tree ? (cui_color){ 0 } : ui_c(yc_alpha(p->selected_inactive, p->selected_inactive.a * 0.6f)), .radius = UI_RADIUS_POPUP) {
                    float fold;
                    int hit = repo_row(ui, "repo-current", &g, !repo_closed[0], &fold);
                    kit_context_menu(ui,"repo-menu") {
                        if (kit_menu_item(ui,TR(files_copy_path))) cui_set_clipboard_text(ui,folder);
                        if (!ui_remote() && kit_menu_item(ui,TR(files_reveal))) ui_cmd(CMD_REVEAL,0,0,folder,NULL,0,0);
                        if (kit_menu_item(ui,L("在终端中打开","Open terminal"))) ui_term_at_folder(root,"");
                        if (kit_menu_item(ui,TR(branch_history))) ui_history_open(root);
                    }
                    if (hit == KIT_HIT_BOX) toggle_scope(root,-1,ticked!=total);
                    else if (hit == KIT_HIT_ROW) repo_closed[0] = !repo_closed[0];
                    if (kit_fold_begin(ui, fold, !repo_closed[0], (float)(M.ndiff + 2) * UI_TREE_ROW)) {
                        group_rows(ui, root, 0, M.git_index?TR(git_staged):TR(common_changes), diff_shown, true);
                        group_rows(ui, root, 1, M.git_index?TR(git_not_staged):TR(git_untracked), diff_shown, true);
                        kit_fold_end(ui);
                    }
                }
            }
            if (!M.git_hide_nested) other_repos(ui, root);
        } else {
            group_rows(ui, root, 0, M.git_index?TR(git_staged):TR(common_changes), diff_shown, false);
            group_rows(ui, root, 1, M.git_index?TR(git_not_staged):TR(git_untracked), diff_shown, false);
        }
    }
    if (!M.diff_turn) worktrees(ui);
    if (!M.diff_turn && M.ndiff) commit_card(ui, root);
}

/* ---- staging a change ----
 * A click writes the staging area's new text for the file (CMD_GIT_STAGE): the old one with that change's lines taken
 * from the other side, so no patch has to apply. */
typedef struct { size_t *at; int n; } line_index;   /* where each line starts, and the end */

static line_index index_lines(const char *s) {
    line_index li = { NULL, 0 };
    size_t n = strlen(s), cap = 64;
    li.at = malloc(sizeof *li.at * cap);
    li.at[li.n++] = 0;
    for (size_t i = 0; i < n; i++)
        if (s[i] == '\n' && i + 1 < n) {
            if ((size_t)li.n + 1 >= cap) { cap *= 2; li.at = realloc(li.at, sizeof *li.at * cap); }
            li.at[li.n++] = i + 1;
        }
    if ((size_t)li.n + 1 >= cap) li.at = realloc(li.at, sizeof *li.at * (cap + 1));
    li.at[li.n] = n;   /* the end */
    return li;
}

static size_t line_at(const line_index *li, int line) { return line < 0 ? 0 : line >= li->n ? li->at[li->n] : li->at[line]; }

/* base with its lines [start, start + count) replaced by src's [from, from + many) */
static char *swap_lines(const char *base, int start, int count, const char *src, int from, int many) {
    line_index b = index_lines(base), s = index_lines(src);
    size_t b0 = line_at(&b, start), b1 = line_at(&b, start + count), s0 = line_at(&s, from), s1 = line_at(&s, from + many);
    yc_buf out = { 0 };
    yc_buf_append(&out, base, b0);
    yc_buf_append(&out, src + s0, s1 - s0);
    if (s1 > s0 && src[s1 - 1] != '\n' && base[b1] != 0) yc_buf_append(&out, "\n", 1);   /* src's last line, now inside */
    yc_buf_append(&out, base + b1, strlen(base + b1));
    free(b.at);
    free(s.at);
    return yc_buf_take(&out);
}

/* the staging area's text for the file with hunk h staged (its working tree lines) or unstaged (HEAD's) */
static void stage_hunk(int64_t root, const ui_diff_file *f, const ui_diff_text *x, const cui_diff_hunk *h, bool staged) {
    const char *index = x->index_text ? x->index_text : x->old_text ? x->old_text : "";
    char *next;
    if (staged) next = swap_lines(index, h->new_start, h->new_count, x->old_text ? x->old_text : "", h->old_start, h->old_count);
    else next = swap_lines(index, h->old_start, h->old_count, x->new_text ? x->new_text : "", h->new_start, h->new_count);
    bool gone = !next[0] && (staged ? f->status == 'A' : f->status == 'D');   /* a deleted file all staged, a new one all unstaged: out of the staging area */
    ui_cmd(CMD_GIT_STAGE, 0, root, f->path, gone ? NULL : next, 0, 0);
    free(next);
}

/* change k of the comparison a to b (the view's changes are cui_diff_compute's blocks of the same texts): staged,
 * or unstaged when a to b is HEAD to the staging area; false when there is no such change */
static bool stage_change(int64_t root, const ui_diff_file *f, const ui_diff_text *x, const char *a, const char *b, int k, bool staged) {
    if (k < 0) return false;
    cui_diff_hunk *h = malloc(sizeof *h * (size_t)(k + 1));
    if (!h) return false;
    int n = cui_diff_compute(a, strlen(a), b, strlen(b), 0, h, k + 1, NULL);
    if (n > k) stage_hunk(root, f, x, &h[k], staged);
    free(h);
    return n > k;
}

/* the whole file staged (the working tree's text into the staging area) or unstaged (HEAD's) */
static void stage_file(int64_t root, const ui_diff_file *f, const ui_diff_text *x, bool staged) {
    const char *to = staged ? (x->old_text ? x->old_text : "") : (x->new_text ? x->new_text : "");
    bool gone = !to[0] && (staged ? f->status == 'A' : f->status == 'D');
    ui_cmd(CMD_GIT_STAGE, 0, root, f->path, gone ? NULL : to, 0, 0);
}

/* ---- staging, in the diff ----
 * The working tree's diff shows one comparison at a time, and the change under the pointer (or the selected one) has a
 * button on its first row (cui_diff_opts.change_action): Stage where it compares the staging area with the working
 * tree, Unstage where HEAD with the staging area. A file with nothing staged compares HEAD (the same as the staging
 * area) with the working tree, a file all staged HEAD with the staging area (the same as the working tree): either is
 * the plain diff, notes and all. A file partly staged has both, and a switch over the diff between them. */
typedef struct { const ui_diff_text *x; const char *a, *b, *c; size_t na, nb, nc; int staged, unstaged; } stage_counts;
static stage_counts SC;   /* U5: worked out once a version of the file's texts (RK_DIFFFILE's decoded copy), not every frame */
static int stage_pick;    /* a partly staged file: 0 what is not staged, 1 what is */
static float test_seen_min = 1;   /* self test: the faintest the diff was since the last pick */
static bool test_mixed;           /* self test: last frame showed a partly staged file */
void ui_git_test_pick(int pick, float *seen_min, bool *mixed) {
    if (pick >= 0) { stage_pick = pick; test_seen_min = 1; }
    *seen_min = test_seen_min;
    *mixed = test_mixed;
}

static void count_staged(const ui_diff_text *x, const char *head, const char *index, const char *work) {
    size_t na = strlen(head), nb = strlen(index), nc = strlen(work);   /* with the pointers: a copy freed and another made at the same place is told apart */
    if (SC.x == x && SC.a == head && SC.b == index && SC.c == work && SC.na == na && SC.nb == nb && SC.nc == nc) return;
    SC = (stage_counts){ x, head, index, work, na, nb, nc, 0, 0 };
    if (index != head) SC.staged = cui_diff_compute(head, na, index, nb, 0, NULL, 0, NULL);
    SC.unstaged = cui_diff_compute(index, nb, work, nc, 0, NULL, 0, NULL);
    if (SC.staged < 0) SC.staged = 0;
    if (SC.unstaged < 0) SC.unstaged = 0;
}

/* self test: change i of the selected file's unstaged (or staged) changes, as a click on its button; false none */
bool ui_git_test_stage(int i, bool staged) {
    int64_t root = M.diff_root;
    if (!root || M.diff_selected < 0 || M.diff_selected >= M.ndiff) return false;
    const ui_diff_file *f = &M.diff_files[M.diff_selected];
    const ui_diff_text *x = model_diff_text(f, YC_PRIO_VISIBLE);
    if (!x || !x->old_text || !x->new_text) return false;
    const char *index = x->index_text ? x->index_text : x->old_text;
    return stage_change(root, f, x, staged ? x->old_text : index, staged ? index : x->new_text, i, staged);
}

static bool diff_last_split;   /* self test: the diff tab showed both sides, with changes */
bool ui_git_test_diff_split(void) { return diff_last_split; }
void ui_git_test_reset(void) { diff_last_split = false; }

/* Over a turn's changes while that turn waits for review (research/ycode-界面形态.html 4.6): what it
 * changed, and Accept (looked at: it waits no more), Undo this turn (back to before it: only when the
 * agent can rewind, capabilities as they are), Continue (the thread, the caret in its message box) */
static bool review_shown, review_revert_shown;   /* self test: last frame */
static int review_test_click = -1;
bool ui_git_test_review(bool *revert_shown) { *revert_shown = review_revert_shown; return review_shown; }
void ui_git_test_review_click(int which) { review_test_click = which; }

static int review_wt_buttons;   /* self test: the worktree's buttons on the bar last frame (1 apply, 2 the merge's two) */
int ui_git_test_review_wt(void) { return review_wt_buttons; }

static void review_bar(cui_ctx *ui, ui_thread *t) {
    review_shown = review_revert_shown = false;
    review_wt_buttons = 0;
    if (!t->review.turn || M.diff_turn != t->review.turn || M.diff_thread != t->id) return;
    const yc_palette *p = ui_pal();
    bool busy = ui_thread_busy(t), revert = !busy && ui_revert_kind(t, t->review.turn - 1);
    review_shown = true;
    review_revert_shown = revert;
    int click = review_test_click;
    review_test_click = -1;
    cui_row(ui, .width = CUI_FILL, .pad_x = 14, .pad_y = 8, .gap = 8, .align = CUI_ALIGN_CENTER, .bg = ui_c(yc_alpha(p->git[YC_GIT_ADDED], 0.08f))) {
        char s[96];
        TRF(s, sizeof s, git_review_summary, TN("turn", t->review.turn), TN("files", t->review.files));
        kit_text(ui, s, .small = true, .nowrap = true);
        char n[32];
        yc_snprintf(n, sizeof n, "+%d", t->review.added);
        kit_text(ui, n, .small = true, .mono = true, .tone = KIT_TONE_ADDED, .nowrap = true);
        yc_snprintf(n, sizeof n, "\xe2\x88\x92%d", t->review.removed);
        kit_text(ui, n, .small = true, .mono = true, .tone = KIT_TONE_DELETED, .nowrap = true);
        cui_box(ui, .width = CUI_FILL) {}
        if (t->review.problems > 0) {   /* lint step 3: what the turn broke, and the agent asked to fix it (into the composer) */
            char np[64];
            TRF(np, sizeof np, git_review_problems, TN("n", t->review.problems));
            kit_text(ui, np, .small = true, .tone = KIT_TONE_WARNING, .nowrap = true);
            if (t->review_list) kit_tooltip(ui, ui_review_problems_text(t->review_list), UI_K_NONE);
            if (kit_button_ex(ui, "review-fix", TR(git_review_fix), KIT_BUTTON_NEUTRAL, true, TR(git_review_fix_tip)) || click == 3) ui_review_fix(t);
        }
        if (t->worktree && t->wt_state == YC_WT_READY) {   /* worktree step 5: its work brought back from here too (the chip's menu has it as well) */
            bool idle = !busy;
            if (t->wt_merging) {   /* a merge of its base left conflicts: two buttons in place of "apply" */
                if (kit_button_ex(ui, "review-resolve", TR(composer_wt_resolve), KIT_BUTTON_NEUTRAL, idle, NULL) || click == 5)
                    ui_cmd(CMD_PROMPT, 0, t->id, TR(composer_wt_resolve_prompt), NULL, 0, 0);
                if (kit_button_ex(ui, "review-abort", TR(composer_wt_abort), KIT_BUTTON_GHOST, idle, NULL) || click == 6)
                    ui_cmd(CMD_WORKTREE, 0, t->id, NULL, NULL, YC_WT_MERGE_ABORT, 0);
                review_wt_buttons = 2;
            } else {
                if (kit_button_ex(ui, "review-apply", TR(composer_wt_apply), KIT_BUTTON_NEUTRAL, idle, TR(git_review_apply_tip)) || click == 4)
                    ui_cmd(CMD_WORKTREE, 0, t->id, NULL, NULL, YC_WT_APPLY, 0);
                review_wt_buttons = 1;
            }
        }
        if (revert && (kit_button_ex(ui, "review-undo", TR(git_review_undo), KIT_BUTTON_GHOST, true, TR(git_review_undo_tip)) || click == 1))
            ui_confirm_revert(t, t->review.turn - 1);
        if (kit_button_ex(ui, "review-continue", TR(git_review_continue), KIT_BUTTON_PRIMARY, true, TR(git_review_continue_tip)) || click == 2) {
            ui_select_thread(t->id);
            t->want_focus = true;
        }
    }
    kit_separator(ui);
}

void ui_diff_tab(cui_ctx *ui) {
    ui_tab *tab = ui_tab_active();
    if (!tab) return;
    ui_thread *t = model_thread(tab->thread);   /* a thread's turns; none: the folder's working tree */
    int64_t root = t ? t->root : tab->root;
    if (t && (M.diff_root != root || (M.diff_turn && M.diff_thread != t->id))) ui_load_changes(t, 0);
    else if (!t && (M.diff_root != root || M.diff_turn)) ui_load_root_changes(root);
    model_changes_use(YC_PRIO_VISIBLE);
    if (t) review_bar(ui, t);
    int64_t note_thread = M.diff_turn ? M.diff_thread : 0;   /* notes on a turn's diff are its thread's; on the working tree, the folder's */
    ui_notes_bar(ui, note_thread, root);
    static double wait_since;   /* the changes or the file's texts on their way: code placeholders, at once */
    if (M.diff_selected < 0 || M.diff_selected >= M.ndiff) {
        if (M.diff_loading) {
            if (!wait_since) wait_since = cui_time(ui);
            kit_skeleton_box(ui, "diff-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_CODE, UI_CODE_LINE, KIT_AT_ONCE(wait_since));
            return;
        }
        wait_since = 0;
        kit_empty(ui, M.diff_turn ? TR(git_clean_title_turn) : TR(git_clean_title), CUI_ICON_CIRCLE_CHECK, TR(git_clean_desc), NULL);
        return;
    }
    const ui_diff_file *f = &M.diff_files[M.diff_selected];
    const ui_diff_text *x = model_diff_text(f, YC_PRIO_VISIBLE);   /* only the file shown: its texts come from the core now */
    if (!x) {
        if (!wait_since) wait_since = cui_time(ui);
        kit_skeleton_box(ui, "diff-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_CODE, UI_CODE_LINE, KIT_AT_ONCE(wait_since));
        return;
    }
    wait_since = 0;
    /* what is compared: a turn's diff, or the working tree's (its changes can be staged; see "staging, in the diff") */
    const char *head = x->old_text ? x->old_text : "", *work = x->new_text ? x->new_text : "";
    const char *va = head, *vb = work;   /* the view's two texts */
    int staging = 0;                     /* the view's changes: 0 not stageable, 1 Stage each, 2 Unstage each */
    bool mixed = false;                  /* partly staged: the view compares through the staging area, without notes */
    static int pick_file = -1;
    if (pick_file != M.diff_selected) { stage_pick = 0; pick_file = M.diff_selected; }
    if (!M.diff_turn && x->old_text && x->new_text && strcmp(x->new_text, "(binary file)")) {
        const char *index = x->index_text ? x->index_text : head;
        count_staged(x, head, index, work);
        mixed = SC.staged > 0 && SC.unstaged > 0;
        if (!SC.staged) staging = 1;                                   /* HEAD = the staging area */
        else if (!SC.unstaged) staging = 2;                            /* the staging area = the working tree */
        else if (stage_pick == 0) { staging = 1; va = index; }
        else { staging = 2; vb = index; }
    }
    /* the toolbar (Winc's diff tab): what is compared, then the change n of N, the lines added and
     * removed, open the file, the previous and next change, the previous and next file, and side by
     * side or inline. The counts are last frame's (the view is built under it). */
    static cui_diff_result last;
    static int current, last_file = -1;
    bool inline_mode = ui_pref(PREF_DIFF_INLINE) != 0;   /* Git > Inline View; the toolbar's toggle changes the setting */
    diff_last_split = last.mode == CUI_DIFF_SPLIT && last.changes > 0;
    if (last_file != M.diff_selected) { current = 0; last_file = M.diff_selected; }
    int back = ui_notes_go_change();   /* a note clicked: its change */
    if (back >= 0) current = back;
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(32), .align = CUI_ALIGN_CENTER, .pad_left = 14, .pad_right = 8, .gap = 4) {
        cui_box(ui, .id = "diff-path", .width = CUI_FILL, .clip = true) { kit_text(ui, f->path, .small = true, .tone = KIT_TONE_MUTED, .nowrap = true); }
        cui_rect pr = cui_get_rect(ui, cui_make_id(ui, "diff-path"));   /* cut off in a narrow tab: the whole path on hover */
        if (pr.w > 0 && cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, f->path, -1).width > pr.w) kit_tooltip_rect(ui, f->path, UI_K_NONE, pr);
        if (mixed) {   /* partly staged: which part the diff shows */
            char l0[64], l1[64];
            TRF(l0, sizeof l0, git_not_staged_n, TN("n", SC.unstaged));
            TRF(l1, sizeof l1, git_staged_n, TN("n", SC.staged));
            const char *labels[2] = { l0, l1 };
            if (kit_segmented_in(ui, "diff-stage-pick", labels, 2, &stage_pick, 220)) current = 0;
            cui_gap(ui, 4);
        } else if (staging == 2) {
            kit_text(ui, TR(git_all_staged), .small = true, .tone = KIT_TONE_ADDED, .nowrap = true);
            cui_gap(ui, 4);
        }
        if (staging && kit_button_ex(ui, "diff-stage-all", staging == 1 ? TR(git_stage_all) : TR(git_unstage_all), KIT_BUTTON_NEUTRAL, true,
                                     staging == 1 ? TR(git_stage_all_tip) : TR(git_unstage_all_tip)))
            stage_file(root, f, x, staging == 2);
        if (staging) cui_gap(ui, 6);
        char n[32];   /* the change n of N (the counts of lines are in the view's header, over each side) */
        if (last.changes) {
            yc_snprintf(n, sizeof n, "%d/%d", last.current >= 0 ? last.current + 1 : 1, last.changes);
            kit_text(ui, n, .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
            cui_gap(ui, 6);
        }
        if (f->status != 'D' && kit_icon_button(ui, CUI_ICON_FILE, TR(git_open_file))) ui_tab_open_file(root, f->path, false);
        if (kit_tool(ui, "diff-prev", KIT_TOOL_UP, false, last.changes > 0, 0, TR(git_prev_change), UI_BUTTON_SMALL, UI_BUTTON_SMALL))
            current = last.current > 0 ? last.current - 1 : last.changes - 1;
        if (kit_tool(ui, "diff-next", KIT_TOOL_DOWN, false, last.changes > 0, 0, TR(git_next_change), UI_BUTTON_SMALL, UI_BUTTON_SMALL))
            current = last.current + 1 < last.changes ? last.current + 1 : 0;
        ui_notes_button(ui, note_thread, root, f, x, last.current, !mixed && last.current >= 0 && x->new_text && strcmp(x->new_text, "(binary file)"));
        if (kit_icon_button(ui, CUI_ICON_CHEVRON_LEFT, TR(git_prev_file)) && M.ndiff) { M.diff_selected = (M.diff_selected + M.ndiff - 1) % M.ndiff; }
        if (kit_icon_button(ui, CUI_ICON_CHEVRON_RIGHT, TR(git_next_file)) && M.ndiff) { M.diff_selected = (M.diff_selected + 1) % M.ndiff; }
        if (ui_icon_toggle(ui, "diff-split", ICON_SPLIT, UI_BUTTON_SMALL, inline_mode ? TR(git_side_by_side) : TR(git_inline)
, !inline_mode)) ui_pref_set(PREF_DIFF_INLINE, !inline_mode);
    }
    if (M.diff_selected < 0 || M.diff_selected >= M.ndiff) return;
    if (&M.diff_files[M.diff_selected] != f) {   /* another file picked in the toolbar: its texts next frame */
        f = &M.diff_files[M.diff_selected];
        x = model_diff_text(f, YC_PRIO_VISIBLE);
        if (!x) return;
    }
    static cui_diff_note inl[64];   /* F8: the notes on this file, under their lines (their lines are HEAD's and the working tree's) */
    int ninl = mixed ? 0 : ui_notes_inline(note_thread, root, f->path, inl, 64);
    bool va_head = va == head, vb_work = vb == work;   /* the spans are HEAD's and the working tree's: the staging area's text has none */
    float seen = 1;   /* a partly staged file's other part picked (the segments above slide): the diff fades in, as the bot page's tabs */
    if (mixed)
        for (int i = 0; i < 2; i++) {
            float k = kit_ease_progress(ui, i ? "diff-pick-1" : "diff-pick-0", stage_pick == i);
            if (i == stage_pick) seen = k;
        }
    test_mixed = mixed;
    if (seen < test_seen_min) test_seen_min = seen;
    cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .opacity = 0.35f + 0.65f * seen) {
        last = cui_diff_view(ui, "diff", va, vb, .language = ui_lang_for(f->path), .size = UI_CODE_FONT,
                             .old_title = !va_head ? TR(git_index) : f->status == 'A' ? TR(git_new_file) : M.diff_turn ? TR(git_before_turn) : "HEAD",
                             .new_title = !vb_work ? TR(git_index) : f->status == 'D' ? TR(git_deleted) : M.diff_turn ? TR(git_after_turn) : TR(git_working_tree),
                             .height = -1, .mode = inline_mode ? CUI_DIFF_INLINE : CUI_DIFF_SPLIT, .current = &current,
                             .old_spans = va_head ? x->spans[0] : NULL, .old_span_count = va_head ? x->nspans[0] : 0,
                             .new_spans = vb_work ? x->spans[1] : NULL, .new_span_count = vb_work ? x->nspans[1] : 0,
                             .notes = inl, .note_count = ninl,
                             .change_action = staging == 1 ? TR(git_stage) : staging == 2 ? TR(git_unstage) : NULL);
    }
    if (staging && last.action >= 0) stage_change(root, f, x, va, vb, last.action, staging == 2);
}

/* self test: the other repositories (with changes, without), the worktrees, and whether a path is ticked */
void ui_git_test_repos(int *changed, int *clean, int *ntree) {
    *changed = *clean = 0;
    for (int i = 0; i < nothers; i++) { if (others[i].changes) (*changed)++; else (*clean)++; }
    *ntree = ntrees;
}
void ui_git_test_trees(int *rows, int *unknown, int *more, int *external) {   /* self test (WTLIST) */
    *unknown = *external = 0;
    for (int i = 0; i < ntrees; i++) { *unknown += !trees[i].current && trees[i].changes < 0; *external += !trees[i].current && !trees[i].ours; }
    *rows = ntrees;
    *more = trees_more;
}
bool ui_git_test_ticked(const char *path) { return !skipped(path); }
int ui_git_test_untracked_ticked(void) {   /* untracked files that would be committed */
    int n = 0;
    for (int i = 0; i < M.ndiff; i++) n += untracked(&M.diff_files[i]) && !is_other_repo(M.diff_files[i].path) && !skipped(M.diff_files[i].path);
    return n;
}
int ui_git_test_nested_ticked(void) {   /* nested repositories' entries among this one's files that would be committed */
    int n = 0;
    for (int i = 0; i < M.ndiff; i++) n += is_other_repo(M.diff_files[i].path) && !skipped(M.diff_files[i].path);
    return n;
}
