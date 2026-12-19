/* The files panel: the thread's folder as a tree, folders listed on demand by
 * the core, and a preview of the chosen file (source, rendered Markdown,
 * JSON or an image). Text files over 1 MB open in the editor too, read on a thread of their own. */
#include "ui/res.h"
#include "ui/ui_internal.h"
#include "ui/look/bench_style.h"
#include "text/csv.h"
#include <cui/cui_app.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define L SIDE_LABEL
typedef struct { char *path,*name; int depth,parent,end; bool dir,open; } flat_row;
static flat_row *FL;
static int nfl, capfl;
static struct {
    int64_t root;
    char *selected[512], *pivot, *clipboard, *source, *dest, *recursive;
    int n;
    bool move, drag, filter_open, focus, row_hot;
    cui_vec2 down;
    char filter[180];
} Fsel;
static bool hidden_entry(const ui_dir *d,int i) {
    if (M.tree_hide_ignored && d->ignored && d->ignored[i]) return true;
    if (!Fsel.filter[0] || d->dirs[i]) return false;
    size_t n=strlen(Fsel.filter);
    for (const char *s=d->names[i];*s;s++) if (!strncasecmp(s,Fsel.filter,n)) return false;
    return true;
}
static void file_options(cui_ctx *ui,int64_t root);


/* 文件树与大纲共用行高和缩进。 */
static float tree_row_height(void) { return BENCH_TREE_ROW; }
float ui_tree_indent(void) { return BENCH_INDENT; }
static float tree_text_offset(int depth) {
    float first = 28 + BENCH_FILE_ICON + BENCH_FILE_GAP;
    return first + depth * ui_tree_indent();
}

float ui_tree_guides(cui_ctx *ui, cui_rect row, int depth) {
    float left = row.x + 14, step = ui_tree_indent();
    for (int i = 0; i < depth; i++)
        cui_draw_rect(ui, (cui_rect){roundf(left + i * step + 4), row.y, 1, row.h}, CUI_CORNERS(0), ui_c(ui_pal()->indent_guide));
    return left + depth * step;
}

static void tree_icon(cui_ctx *ui, float x, float cy, const char *name, bool dir, bool open, float alpha) {
    const yc_palette *p = ui_pal();
    float size = BENCH_FILE_ICON;
    if (dir) {
        cui_color ink = ui_c(p->folder);
        ink.a = (uint8_t)roundf(ink.a * alpha);
        ui_icon_folder(ui, x + (size ? (size - 15) / 2 : 0), roundf(cy - 6), open, ink);
    } else ui_icon_file_faded(ui, x + (size ? 0 : 1.5f), cy, name, p->dark, alpha, size);
}

static struct {
    char *path;                 /* the picture shown (its view's zoom kept while it is) */
    cui_image_view view;
} IMG;

/* a folder of the tree: its RK_DIR, used while the tree shows it (watched: it follows the disk); NULL
 * until it is listed */
static yc_rkey dir_key(const char *path) {
    yc_rkey k = { RK_DIR, M.files.root, M.tree_modified, path };
    return k;
}

static const ui_dir *find_dir(const char *path) {
    if (!M.files.root) return NULL;
    return ui_res_use(dir_key(path), YC_PRIO_VISIBLE)->data;
}

/* every folder the tree shows, asked again (the Refresh button) */
void ui_files_refresh(void) {
    if (M.files.root) ui_res_refresh(ui_rkey(RK_GITSTATUS, M.files.root));   /* the Refresh button: the letters too */
    ui_res_refresh(dir_key(""));
    for (int i = 0; i < M.files.nopen; i++) ui_res_refresh(dir_key(M.files.open[i]));
}

bool ui_files_test_has(const char *path) {   /* self test: the tree lists path (its folder as listed now) */
    const char *slash = strrchr(path, '/');
    char parent[512];
    yc_snprintf(parent, sizeof parent, "%.*s", slash ? (int)(slash - path) : 0, path);
    const ui_res *r = M.files.root ? ui_res_peek(dir_key(parent)) : NULL;
    const ui_dir *d = r ? r->data : NULL;
    for (int i = 0; d && i < d->n; i++) if (!strcmp(d->names[i], slash ? slash + 1 : path)) return true;
    return false;
}

int ui_files_test_ignored(const char *path) {   /* self test: the tree has path as ignored by git (1) or not (0); -1 not listed yet */
    const char *slash = strrchr(path, '/');
    char parent[512];
    yc_snprintf(parent, sizeof parent, "%.*s", slash ? (int)(slash - path) : 0, path);
    const ui_dir *d = find_dir(parent);
    for (int i = 0; d && i < d->n; i++) if (!strcmp(d->names[i], slash ? slash + 1 : path)) return d->ignored[i];
    return -1;
}

int ui_files_test_more(const char *path, int *listed) {   /* self test (B6): a folder's entries listed and those past the limit */
    const ui_dir *d = find_dir(path);
    if (listed) *listed = d ? d->n : 0;
    return d ? d->more : -1;
}

bool ui_files_test_listed(void) {   /* self test: the tree's root is listed */
    const ui_res *r = M.files.root ? ui_res_peek(dir_key("")) : NULL;
    return r && r->state == RS_READY;
}

static int open_index(const char *path) {
    for (int i = 0; i < M.files.nopen; i++) if (!strcmp(M.files.open[i], path)) return i;
    return -1;
}

static void toggle_open(int64_t root, const char *path) {
    ui_files *F = &M.files;
    int i = open_index(path);
    if (i >= 0) {
        free(F->open[i]);
        F->open[i] = F->open[--F->nopen];
        return;
    }
    F->open = realloc(F->open, sizeof(char *) * (size_t)(F->nopen + 1));
    F->open[F->nopen++] = yc_strdup(path);   /* listed as the tree uses it (find_dir) */
    (void)root;
}

/* the file the files view and the focused pane show: its content is a resource (model_file), used
 * by whoever draws it */
void ui_files_open(int64_t root, const char *path) {
    ui_files *F = &M.files;
    yc_replace(&F->path, path);
    F->goto_line = F->goto_at = F->goto_len = 0;
    F->markdown_source = false;
    if (M.tree_auto && M.sidebar_view==VIEW_FILES && root==F->root) ui_files_locate(root);
}

/* the text of a file as on disk: its copy's, or the editor's base once the editor took the copy's;
 * NULL until it is here (taken and gone: asked for again) */
static const char *shown_text(int64_t root, const char *path, const ui_file_state *fs) {
    if (fs->kind != FILE_TEXT) return NULL;
    if (fs->body) return fs->body;
    const char *base = ui_editor_base(root, path);
    if (base) return base;
    if (fs->taken) model_file_refetch(root, path);
    return NULL;
}

/* The tab's file while it is on its way: for 150 ms the pane keeps showing the document it had (the
 * new one, read in a frame or two, takes its place with no empty frame between); after that, code
 * placeholders where the editor will be, and the text fades in over them when it comes */
#define FILE_FADE 0.12
#define FILE_HOLD 0.15
static struct { int64_t root; char *path; bool waited, held; double shown_at, since; } FV;

static char fv_drew;   /* self test: what the file tab drew last: h held, e empty, s placeholders, c content */
char ui_files_test_drew(void) { return fv_drew; }
void ui_files_test_reset(void) { fv_drew = 0; }

static void file_wait(cui_ctx *ui, const ui_file_state *fs) {
    double now = cui_time(ui);
    if (!FV.since) FV.since = fs->since > 0 ? fs->since : now;
    if (now - FV.since < FILE_HOLD && ui_editor_view_held(ui)) { FV.held = true; fv_drew = 'h'; cui_request_wakeup(ui, (float)(FILE_HOLD - (now - FV.since))); return; }
    /* nothing to hold (the first file of the pane, a restored session): placeholders at once; after a hold,
     * from its end. The text fades in over them */
    FV.waited = true;
    fv_drew = 's';
    kit_skeleton_box(ui, "file-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_CODE, UI_CODE_LINE, FV.held ? FV.since : KIT_AT_ONCE(FV.since));
}

/* the content's opacity this frame: 1, or fading in after a wait */
static float file_shown(cui_ctx *ui) {
    double now = cui_time(ui);
    if (FV.waited) { FV.waited = false; FV.shown_at = now; }
    if (FV.shown_at <= 0 || now - FV.shown_at >= FILE_FADE) { FV.shown_at = 0; return 1; }
    cui_request_wakeup(ui, 0);
    float k = (float)((now - FV.shown_at) / FILE_FADE);
    return k < 0.02f ? 0.02f : k;
}

/* the read only view's colors, worked out once per version of the text */
static struct { char *path; uint64_t ver, syn; const char *text; cui_syntax_span *spans; int n; } PV;

static void preview_spans(const char *path, uint64_t ver, const char *text) {
    uint64_t syn = yc_syn_set_version(ui_syn_set());   /* Y5: a new language set colors it again */
    if (PV.path && !strcmp(PV.path, path) && PV.ver == ver && PV.text == text && PV.syn == syn) return;
    PV.syn = syn;
    free(PV.spans);
    PV.spans = NULL;
    PV.n = 0;
    yc_replace(&PV.path, path);
    PV.ver = ver;
    PV.text = text;
    if (text) PV.spans = ui_syntax_spans(ui_syntax_for_path(path, text), text, strlen(text), &PV.n);
}

/* the tree shows a root's folder: kept as it is (open folders, scroll, git letters) while it is that
 * root's, as for every thread on the folder; listed afresh for another root */
static void files_follow(int64_t root) {
    if (M.files.root != root) model_files_reset(root);
}

/* 从搜索或 Git 点文件操作时，先切回同一个工作目录的树。 */
static bool tree_tool(cui_ctx *ui, int64_t root, const char *id, int icon, const char *tip) {
    if (!ui_sidebar_tool(ui, id, icon, tip, false)) return false;
    ui_set_view(ui, VIEW_FILES);
    files_follow(root);
    return true;
}

void ui_tree_tools(cui_ctx *ui, int64_t root) {
    if (tree_tool(ui, root, "new-file", ICON_ADD_FILE, TR(sidebar_new_file))) ui_files_new(root, false);
    if (tree_tool(ui, root, "new-folder", ICON_ADD_FOLDER, TR(sidebar_new_folder))) ui_files_new(root, true);
    if (tree_tool(ui, root, "refresh", ICON_REFRESH, TR(common_refresh))) ui_files_refresh();
    if (tree_tool(ui, root, "collapse", ICON_COLLAPSE_ALL, TR(sidebar_collapse))) model_files_collapse();
    if (tree_tool(ui, root, "locate", ICON_LOCATE, TR(sidebar_locate))) ui_files_locate(root);
    if (M.sidebar_view==VIEW_FILES) file_options(ui,root);
}

void ui_show_files(int64_t root) {
    if (!root) return;
    M.bench_files_closed = false;
    files_follow(root);
}

/* 普通行、固定在顶部的目录和新建/重命名输入行使用相同的缩进与图标位置。 */
typedef struct {
    char name[256];
    int depth;
    bool dir, open, selected, hovered, focused, keyboard;
    float turn;              /* the chevron: 0 closed, 1 open, between while it turns */
    char git;                /* the git letter, 0 none: a folder shows a dot */
    bool agent;              /* the agent changed it this turn: a spark after the name */
    bool ignored;            /* git ignores it: its icon faded, its name dim */
    unsigned char link;      /* UI_LINK_*: a symbolic link, a small arrow on its icon's corner; broken: in red, its name dim */
} tree_row_paint;

#define IGNORED_ICON_ALPHA 0.45f

static yc_color git_color(const yc_palette *p, char letter) {
    switch (letter) {
    case 'M': case 'R': return p->git[YC_GIT_MODIFIED];
    case 'A': case 'U': return p->git[YC_GIT_ADDED];
    case 'D': return p->git[YC_GIT_DELETED];
    default: return p->git[YC_GIT_CONFLICT];
    }
}

static void paint_tree_row(cui_ctx *ui, cui_rect row, void *user) {
    const tree_row_paint *r = user;
    const yc_palette *p = ui_pal();
    ui_bench_band(ui, row, r->selected, r->hovered, r->keyboard);
    float x = ui_tree_guides(ui, row, r->depth), cy = row.y + row.h / 2;
    if (r->dir) ui_icon_chevron(ui, x + 4, cy, 6, r->turn * 1.57079633f, ui_c(p->text_dim));
    x += 14;
    tree_icon(ui, x, cy, r->name, r->dir, r->open, r->ignored ? IGNORED_ICON_ALPHA : 1);
    if (r->link) {   /* a link: an arrow out of the icon's lower left corner */
        float bx = roundf(x - 2), by = roundf(cy + 1);
        yc_stroke a[3] = { { YC_STROKE_LINE, { bx + 0.5f, by + 6.5f, bx + 6, by + 1, 0 } }, { YC_STROKE_LINE, { bx + 2.5f, by + 1, bx + 6, by + 1, 0 } },
                           { YC_STROKE_LINE, { bx + 6, by + 1, bx + 6, by + 4.5f, 0 } } };
        ui_stroke(ui, a, 3, YC_STROKE_W, ui_c(r->link == UI_LINK_BROKEN ? p->git[YC_GIT_DELETED] : p->text));
    }
    float lx = row.x + tree_text_offset(r->depth), text_right = row.x + row.w - 12;
    /* Winc's git mark at the right end: a file's letter, a dot on a folder with changes in it */
    if (r->git) {
        char letter[2] = { r->git, 0 };
        float mw = r->dir ? 6 : cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, letter, -1).width, mx = row.x + row.w - 16 - mw;
        cui_color gc = ui_c(git_color(p, r->git));
        if (r->dir) cui_draw_rect(ui, (cui_rect){ mx, cy - 3, 6, 6 }, CUI_CORNERS(3), gc);
        else cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ mx, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, row.y, row.h) }, gc, letter, -1);
        text_right = mx - 6;
    }
    if (text_right <= lx) return;
    cui_push_clip(ui, (cui_rect){lx, row.y, text_right - lx, row.h});
    float name_width = 0;
    bool dim = r->ignored || r->link == UI_LINK_BROKEN;
    cui_color ink = ui_bench_ink(r->selected, r->hovered, r->keyboard);
    if (dim && !r->selected && !r->hovered && !r->keyboard) ink = ui_c(p->text_dim);
    name_width = ui_bench_text(ui, BENCH_ENTRY, r->name, (cui_rect){lx, row.y, text_right - lx - (r->agent ? 16 : 0), row.h}, ink);
    if (r->agent) {   /* Agent 改动标记独立于文字明暗。 */
        float sx = lx + name_width + 8, a = 3.5f, b = 1.0f;
        yc_stroke s[4] = { { YC_STROKE_LINE, { sx, cy - a, sx + b, cy - b, 0 } }, { YC_STROKE_LINE, { sx + b, cy - b, sx + a, cy, 0 } },
                           { YC_STROKE_LINE, { sx + a, cy, sx + b, cy + b, 0 } }, { YC_STROKE_LINE, { sx + b, cy + b, sx, cy + a, 0 } } };
        yc_stroke t[4] = { { YC_STROKE_LINE, { sx, cy - a, sx - b, cy - b, 0 } }, { YC_STROKE_LINE, { sx - b, cy - b, sx - a, cy, 0 } },
                           { YC_STROKE_LINE, { sx - a, cy, sx - b, cy + b, 0 } }, { YC_STROKE_LINE, { sx - b, cy + b, sx, cy + a, 0 } } };
        ui_stroke(ui, s, 4, YC_STROKE_W, ui_c(p->accent));
        ui_stroke(ui, t, 4, YC_STROKE_W, ui_c(p->accent));
    }
    cui_pop_clip(ui);
}

/* ---- a new file or folder: a field in the tree, at the top of its folder (Winc's tree entry) ---- */

static struct {
    bool on, dir, focus;
    char parent[512];      /* the folder it goes in, "" the root */
    char name[256];
} NEW;

static void parent_of(const char *path, char *out, size_t cap) {
    const char *slash = path ? strrchr(path, '/') : NULL;
    yc_snprintf(out, cap, "%.*s", slash ? (int)(slash - path) : 0, slash ? path : "");
}

/* a name field for a new file or folder in `parent` ("" the root; NULL: beside the file shown,
 * or in the folder clicked last) */
static void new_in(int64_t root, bool dir, const char *parent) {
    if (!root) return;
    memset(&NEW, 0, sizeof NEW);
    NEW.on = NEW.focus = true;
    NEW.dir = dir;
    if (parent) yc_snprintf(NEW.parent, sizeof NEW.parent, "%s", parent);
    else if (M.files.folder_pick && *M.files.folder_pick) yc_snprintf(NEW.parent, sizeof NEW.parent, "%s", M.files.folder_pick);
    else parent_of(M.files.path, NEW.parent, sizeof NEW.parent);
    /* the folders above it open, so the field shows */
    char at[512] = "";
    for (const char *p = NEW.parent; *p;) {
        const char *s = strchr(p, '/');
        size_t n = s ? (size_t)(s - NEW.parent) : strlen(NEW.parent);
        yc_snprintf(at, sizeof at, "%.*s", (int)n, NEW.parent);
        if (open_index(at) < 0) toggle_open(root, at);
        if (!s) break;
        p = s + 1;
    }
}

void ui_files_new(int64_t root, bool dir) { new_in(root, dir, NULL); }

/* A name typed in the tree (a new entry, a rename), as Winc's draw_name_input: no box of its own,
 * the row's pill in the hover color under it, so the line reads as the row it becomes; the
 * indent guides, the icon (the file's kind follows the name as it is typed) and the text where
 * a row's are. */
typedef struct { bool dir, open; int depth; char name[256]; } entry_paint;

static void paint_entry(cui_ctx *ui, cui_rect row, void *user) {
    const entry_paint *e = user;
    ui_bench_band(ui, row, false, true, true);
    float x = ui_tree_guides(ui, row, e->depth) + 14;
    tree_icon(ui, x, row.y + row.h / 2, e->name, e->dir, e->open, 1);
}

static int name_field(cui_ctx *ui, const char *id, int depth, bool dir, char *buf, size_t cap, const char *placeholder, bool autofocus) {
    int r = 0;
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_PX(tree_row_height())) {
        entry_paint e;
        memset(&e, 0, sizeof e);
        e.dir = dir;
        e.depth = depth;
        yc_snprintf(e.name, sizeof e.name, "%s", buf);
        cui_canvas(ui, "entry-pill", CUI_FILL, CUI_FILL, paint_entry, &e, sizeof e);
        cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_left = tree_text_offset(depth), .pad_right = 12) {
            r = kit_input(ui, id, buf, cap, .placeholder = placeholder, .autofocus = autofocus, .height = tree_row_height() - 4);
        }
    }
    return r;
}

/* a rename in place: the row's name becomes a field */
static struct {
    bool on, focus;
    char path[512];        /* what is renamed */
    char name[256];
    char pending[512];     /* sent, the reply not back yet: the old path */
} REN;

/* the reply: the folder listed again; a new file opens; tabs follow a rename and close for the trash */
void ui_files_op_done(int64_t root, int op, bool ok, const char *path, const char *error) {
    if (!ok) {
        if (error) { yc_replace(&M.toast_text, error); M.toast_tone = 2; }
        if (op == FILE_OP_RENAME) REN.pending[0] = 0;   /* only the rename's own reply ends it */
        return;
    }
    if (!path) return;
    if (op == FILE_OP_RENAME && REN.pending[0]) { ui_tabs_renamed(root, REN.pending, path); REN.pending[0] = 0; }
    if (op == FILE_OP_TRASH) ui_tabs_removed(root, path);
    if (root != M.files.root) return;
    char parent[512];
    parent_of(path, parent, sizeof parent);
    ui_res_refresh(dir_key(parent));   /* at once, not when the folder's watch tells */
    if (op == FILE_OP_NEW_FILE) ui_tab_open_file(root, path, false);
}

static void rename_entry(cui_ctx *ui, int64_t root, int depth, bool dir) {
    {
        int r = name_field(ui, "ren-name", depth, dir, REN.name, sizeof REN.name, TR(files_new_name), REN.focus);
        REN.focus = false;
        if (cui_key_pressed(ui, CUI_KEY_ESCAPE)) REN.on = false;
        if (r & CUI_SUBMITTED) {
            REN.on = false;
            const char *slash = strrchr(REN.path, '/'), *old = slash ? slash + 1 : REN.path;
            if (REN.name[0] && strcmp(REN.name, old) && !strchr(REN.name, '/') && strcmp(REN.name, ".") && strcmp(REN.name, "..")) {
                char *to = slash ? yc_printf("%.*s/%s", (int)(slash - REN.path), REN.path, REN.name) : yc_strdup(REN.name);
                yc_snprintf(REN.pending, sizeof REN.pending, "%s", REN.path);
                ui_cmd(CMD_FILE_OP, 0, root, REN.path, to, FILE_OP_RENAME, 0);
                free(to);
            }
        }
    }
}

static void new_in(int64_t root, bool dir, const char *parent);

static int chosen(const char *p) {
    for (int i=0;i<Fsel.n;i++) if (!strcmp(Fsel.selected[i],p)) return i;
    return -1;
}
static void unselect(void) { while (Fsel.n) free(Fsel.selected[--Fsel.n]); }
static void select_one(const char *p) {
    if (p && Fsel.n<512 && chosen(p)<0) Fsel.selected[Fsel.n++]=yc_strdup(p);
}
static void select_row(const char *p,int mods) {
    if (!(mods&CUI_MOD_PRIMARY)) unselect();
    int idx=chosen(p);
    if ((mods&CUI_MOD_SHIFT) && Fsel.pivot) {
        int a=-1,b=-1;
        for (int i=0;i<nfl;i++) if (FL[i].path) {
            if (!strcmp(FL[i].path,p)) a=i;
            if (!strcmp(FL[i].path,Fsel.pivot)) b=i;
        }
        if (a>=0 && b>=0) {
            for (int i=a<b?a:b;i<=(a>b?a:b);i++) select_one(FL[i].path);
            return;
        }
    }
    yc_replace(&Fsel.pivot,p);
    if (idx>=0) { free(Fsel.selected[idx]); Fsel.selected[idx]=Fsel.selected[--Fsel.n]; }
    else select_one(p);
}
static char *selected_paths(const char *p) {
    if (chosen(p)<0) return yc_strdup(p);
    yc_buf b={0};
    for (int i=0;i<nfl;i++) {
        if (!FL[i].path || chosen(FL[i].path)<0) continue;
        if (b.len) yc_buf_puts(&b,"\n");
        yc_buf_puts(&b,FL[i].path);
        if (FL[i].dir) i=FL[i].end-1;
    }
    return yc_buf_take(&b);
}
static bool closed_paths(int64_t root,const char *paths) {
    for (int i=0;i<M.ntabs;i++) {
        ui_tab *tab=&M.tabs[i];
        if (tab->kind!=TAB_FILE || tab->root!=root) continue;
        for (const char *s=paths;*s;) {
            size_t n=strcspn(s,"\n");
            if (!strncmp(tab->path,s,n) && (!tab->path[n] || tab->path[n]=='/')) {
                yc_replace(&M.toast_text,L("请先关闭要移动或删除的文件标签","Close affected tabs first")); return false;
            }
            s+=n; if (*s) ++s;
        }
    }
    return true;
}
static void paste_to(int64_t root,const char *paths,const char *dir,bool move) {
    if (!paths || !*paths || (move && !closed_paths(root,paths))) return;
    char *title=yc_printf("%s → %s",move?L("移动","Move"):L("复制","Copy"),*dir?dir:L("根目录","Root"));
    ui_side_action(root,move?SIDE_MOVE:SIDE_COPY,title,paths,dir,NULL);
    free(title);
}
static void trash_all(int64_t root,const char *paths) {
    if (!closed_paths(root,paths)) return;
    char *s=yc_strdup(paths);
    for (char *p=s; p && *p;) {
        char *next=strchr(p,'\n'); if (next) *next++=0;
        ui_cmd(CMD_FILE_OP,0,root,p,NULL,FILE_OP_TRASH,0);
        p=next;
    }
    free(s); unselect();
}
static void root_menu(cui_ctx *ui,int64_t root,const char *unused) {
    if (kit_menu_item(ui,TR(files_new_file))) new_in(root,false,"");
    if (kit_menu_item(ui,TR(files_new_folder))) new_in(root,true,"");
    if (kit_menu_item(ui,L("粘贴","Paste"),.disabled=!Fsel.clipboard)) paste_to(root,Fsel.clipboard,"",Fsel.move);
    if (kit_menu_item(ui,L("在终端中打开","Open terminal"))) ui_term_at_folder(root,"");
    if (kit_menu_item(ui,L("在目录中查找","Find in folder"))) ui_search_folder(ui,"");
    if (kit_menu_item(ui,TR(files_copy_path))) cui_set_clipboard_text(ui,model_root_path(root));
    if (kit_menu_item(ui,TR(branch_history))) ui_history_open(root);
}
static void file_options(cui_ctx *ui,int64_t root) {
    if (ui_sidebar_tool(ui,"tree-more",ICON_MORE,TR(common_more),Fsel.filter_open)) cui_popover_toggle(ui,"tree-options");
    kit_menu(ui,"tree-options",.width=224) {
        if (kit_menu_item(ui,L("按名称筛选…","Filter names…"),.checked=Fsel.filter_open)) { Fsel.filter_open=!Fsel.filter_open; Fsel.filter[0]=0; Fsel.focus=true; }
        if (kit_menu_item(ui,L("按修改时间排序","Sort by modification"),.checked=M.tree_modified)) M.tree_modified=!M.tree_modified;
        if (kit_menu_item(ui,L("隐藏忽略项","Hide ignored"),.checked=M.tree_hide_ignored)) M.tree_hide_ignored=!M.tree_hide_ignored;
        if (kit_menu_item(ui,L("固定上级目录","Sticky folders"),.checked=!M.tree_no_sticky)) M.tree_no_sticky=!M.tree_no_sticky;
        if (kit_menu_item(ui,L("自动定位当前文件","Auto reveal"),.checked=M.tree_auto)) M.tree_auto=!M.tree_auto;
        if (kit_menu_item(ui,L("根目录","Root"),.shortcut="›")) ui_side_more(ui,root,"",root_menu);
    }
}
static void git_menu(cui_ctx *ui,int64_t root,const char *p) { ui_side_git(ui,root,p,true); }

/* a row's menu, in the order of Winc's tree menu: new, reveal, copy, rename and trash */
static void row_menu(cui_ctx *ui, int64_t root, const char *child, const char *name, bool dir) {
    if (!kit_context_menu_begin(ui, "row-menu")) return;
    char parent[512];
    if (dir) yc_snprintf(parent,sizeof parent,"%s",child);
    else parent_of(child,parent,sizeof parent);
    char *paths=selected_paths(child);
    bool multi=strchr(paths,'\n')!=NULL;
    bool dirs=false;
    for (int i=0;multi && i<nfl;i++) if (FL[i].dir && chosen(FL[i].path)>=0) dirs=true;
    if (!multi) {
        if (kit_menu_item(ui,TR(files_new_file))) new_in(root,false,parent);
        if (kit_menu_item(ui,TR(files_new_folder))) new_in(root,true,parent);
        kit_menu_separator(ui);
        if (!dir && kit_menu_item(ui,TR(git_open_file))) ui_tab_open_file(root,child,false);
        if (!ui_remote() && kit_menu_item(ui,TR(files_reveal))) ui_cmd(CMD_FILE_OP,0,root,child,NULL,FILE_OP_REVEAL,0);
        if (kit_menu_item(ui,L("在终端中打开","Open terminal"))) ui_term_at_folder(root,parent);
        if (dir && kit_menu_item(ui,L("在目录中查找","Find in folder"))) ui_search_folder(ui,child);
        ui_side_item(ui,root,SIDE_DETAILS,L("文件详情","Details"),child,NULL,NULL);
    } else if (!dirs) {
        if (kit_menu_item(ui,L("打开所选文件","Open selected"))) {
            for (int i=0;i<Fsel.n;i++) ui_tab_open_file(root,Fsel.selected[i],false);
        }
        if (Fsel.n==2) ui_side_item(ui,root,SIDE_COMPARE,L("比较所选文件","Compare files"),paths,NULL,NULL);
    }
    kit_menu_separator(ui);
    bool cut=kit_menu_item(ui,L("剪切","Cut"));
    bool copy=kit_menu_item(ui,L("复制","Copy"));
    if (cut || copy) { yc_replace(&Fsel.clipboard,paths); Fsel.move=cut; }
    if (!multi && kit_menu_item(ui,L("粘贴","Paste"),.disabled=!Fsel.clipboard)) paste_to(root,Fsel.clipboard,parent,Fsel.move);
    ui_side_copy(ui,root,paths);
    ui_side_item(ui,root,SIDE_PROMPT,L("复制为提示词…","Copy as prompt…"),paths,NULL,NULL);
    if (!dir && !dirs && kit_menu_item(ui,"Git",.shortcut="›")) ui_side_more(ui,root,paths,git_menu);
    kit_menu_separator(ui);
    if (!multi && kit_menu_item(ui,TR(files_rename))) {
        REN.on=REN.focus=true;
        yc_snprintf(REN.path,sizeof REN.path,"%s",child);
        yc_snprintf(REN.name,sizeof REN.name,"%s",name);
    }
    if (kit_menu_item(ui,TR(common_trash),.danger=true)) ui_side_confirm(root,TR(common_trash),paths,trash_all,paths);
    free(paths);
    kit_menu_end(ui);
}

/* self test: rename and trash, as the menu would */
void ui_files_test_rename(int64_t root, const char *from, const char *to) {
    yc_snprintf(REN.pending, sizeof REN.pending, "%s", from);
    ui_cmd(CMD_FILE_OP, 0, root, from, to, FILE_OP_RENAME, 0);
}
void ui_files_test_trash(int64_t root, const char *path) { ui_cmd(CMD_FILE_OP, 0, root, path, NULL, FILE_OP_TRASH, 0); }

/* self test: a new file in folder, named name, as the field's Enter would */
void ui_files_test_new(int64_t root, const char *folder, const char *name) {
    char *rel = *folder ? yc_printf("%s/%s", folder, name) : yc_strdup(name);
    ui_cmd(CMD_FILE_OP, 0, root, rel, NULL, FILE_OP_NEW_FILE, 0);
    free(rel);
}

/* a name with "/" makes the folders before it too (Winc's placeholder says so); no part "." or "..",
 * none empty */
static bool name_ok(const char *name) {
    if (!*name || *name == '/') return false;
    for (const char *at = name; *at;) {
        const char *slash = strchr(at, '/');
        size_t n = slash ? (size_t)(slash - at) : strlen(at);
        if (!n || (n == 1 && at[0] == '.') || (n == 2 && at[0] == '.' && at[1] == '.')) return false;
        if (!slash) break;
        at = slash + 1;
    }
    return true;
}

static void new_entry(cui_ctx *ui, int64_t root, int depth) {
    {
        int r = name_field(ui, "new-name", depth, NEW.dir, NEW.name, sizeof NEW.name, TR(files_name_hint), NEW.focus);
        NEW.focus = false;
        if (cui_key_pressed(ui, CUI_KEY_ESCAPE)) NEW.on = false;
        if (r & CUI_SUBMITTED) {
            NEW.on = false;
            if (name_ok(NEW.name)) {
                char *rel = *NEW.parent ? yc_printf("%s/%s", NEW.parent, NEW.name) : yc_strdup(NEW.name);
                ui_cmd(CMD_FILE_OP, 0, root, rel, NULL, NEW.dir ? FILE_OP_NEW_DIR : FILE_OP_NEW_FILE, 0);
                free(rel);
            }
        }
    }
}

/* ---- locate the file shown ---- */

static bool locating;

/* the row of target among the visible rows from path down, or -1; *row counts as it goes */
static int row_of(const char *path, const char *target, int *row) {
    const ui_dir *d = find_dir(path);
    if (!d) return -1;
    for (int i = 0; i < d->n; i++) {
        if (hidden_entry(d,i)) continue;
        char *child = *path ? yc_printf("%s/%s", path, d->names[i]) : yc_strdup(d->names[i]);
        int at = (*row)++;
        if (!strcmp(child, target)) { free(child); return at; }
        int found = d->dirs[i] && open_index(child) >= 0 ? row_of(child, target, row) : -1;
        free(child);
        if (found >= 0) return found;
    }
    return -1;
}

void ui_files_locate(int64_t root) {
    if (!root || !M.files.path) return;
    char at[512];
    for (const char *s = strchr(M.files.path, '/'); s; s = strchr(s + 1, '/')) {
        yc_snprintf(at, sizeof at, "%.*s", (int)(s - M.files.path), M.files.path);
        if (open_index(at) < 0) toggle_open(root, at);
    }
    M.sidebar_view = VIEW_FILES;
    M.sidebar_shown = true;
    M.bench_files_closed = false;
    locating = true;   /* scrolled once the folders are listed */
}

void ui_files_show_path(cui_ctx *ui,int64_t root,const char *path) {
    ui_set_view(ui,VIEW_FILES);
    files_follow(root);
    Fsel.filter[0]=0;
    ui_tab_open_file(root,path,false);
    ui_files_open(root,path);
    ui_files_locate(root);
}

int ui_files_test_open(void) { return M.files.nopen; }   /* self test: folders open in the tree */
static char fold_probe[256];        /* self test: the folder whose opening to follow */
static float fold_probed = -1;
static const char *test_row_path;   /* self test: whose row's place to keep */
static cui_rect test_row_rect;
static int hovered_rows, hovered_rows_last;   /* tree rows painted hovered this frame and last (self test) */
static cui_scroll_info tree_si;                /* the tree's scroll, last frame */

/* the rows under a folder as if it were open: its entries, and theirs where open */
static int rows_under(const char *path) {
    const ui_dir *d = find_dir(path);
    if (!d) return 0;
    int n = d->n + (NEW.on && !strcmp(NEW.parent, path)) + (d->more > 0);
    for (int i = 0; i < d->n; i++) {
        if (hidden_entry(d,i)) { n--; continue; }
        if (!d->dirs[i]) continue;
        char *child = *path ? yc_printf("%s/%s", path, d->names[i]) : yc_strdup(d->names[i]);
        if (open_index(child) >= 0) n += rows_under(child);
        free(child);
    }
    return n;
}

static const ui_gitstatus *tree_git;   /* this frame's git letters and agent's changes (ui_files_tree) */
static const ui_paths *tree_agent;
static const ui_thread *tree_agent_of;   /* whose turn they are: the selected thread, when it is on the tree's folder */

/* what the agent changed this turn: the selected thread's (a thread's, not the folder's), if it is on the folder */
static const ui_paths *agent_changes(int64_t root) {
    ui_thread *sel = model_thread(M.selected);
    tree_agent_of = sel && sel->root == root ? sel : NULL;
    return model_agent_changes(tree_agent_of, YC_PRIO_VISIBLE);   /* none: an empty list */
}

/* U1: only the rows in view are built (and VT_MARGIN more each side); the rows above and below, whole open folders
 * among them, are a box of their height. Off while a folder opens or closes (its rows' heights move), and for a tree
 * not in a scroll area yet (its first frame) */
#define VT_MARGIN 10
static struct { bool on, folding, folding_last; int row, first, last; float pending; } VT;

static void vt_flush(cui_ctx *ui) {
    if (VT.pending <= 0) return;
    cui_box(ui, .width = CUI_FILL, .height = CUI_PX(VT.pending)) {}
    VT.pending = 0;
}

static void vt_begin(const cui_scroll_info *si) {
    float row_h = tree_row_height();
    VT.folding_last = VT.folding;
    VT.folding = false;
    VT.row = 0;
    VT.pending = 0;
    VT.on = !VT.folding_last && si->view_h > 0;
    VT.first = (int)(si->y / row_h) - VT_MARGIN;
    VT.last = (int)((si->y + si->view_h) / row_h) + VT_MARGIN;
}

/* this row (and, for an open folder, the n under it) out of view: skipped, its height kept */
static bool vt_skip(int n) {
    if (!VT.on || (VT.row + n >= VT.first && VT.row <= VT.last)) return false;
    VT.row += 1 + n;
    VT.pending += (float)(1 + n) * tree_row_height();
    return true;
}

static void tree(cui_ctx *ui, int64_t root, const char *path, int depth) {
    float row_h = tree_row_height();
    const ui_dir *d = find_dir(path);
    if (NEW.on && !strcmp(NEW.parent, path)) { vt_flush(ui); new_entry(ui, root, depth); VT.row++; }
    if (!d) {   /* being listed: the root's rows at once (the tree is empty); an opened folder's after 150 ms */
        const ui_res *r = ui_res_peek(dir_key(path));
        ui_thread *sel = model_thread(M.selected);
        bool making = sel && sel->root == root && sel->worktree && sel->wt_state == YC_WT_PREPARING;   /* its folder not there yet: listed once made */
        static double making_since;   /* when the wait for its folder began (the skeleton's fade from there) */
        if (!making) making_since = 0;
        else if (!making_since) making_since = cui_time(ui);
        if (making && !*path) kit_skeleton(ui, "tree-wait", 8, row_h, tree_text_offset(0), KIT_AT_ONCE(making_since));
        else if (r && (r->state == RS_LOADING || r->state == RS_IDLE)) {
            double since = r->state == RS_LOADING ? r->loading_since : cui_time(ui);
            float indent = tree_text_offset(depth);
            if (!*path) kit_skeleton(ui, "tree-wait", 8, row_h, indent, KIT_AT_ONCE(since));
            else if (cui_time(ui) - since >= 0.15) kit_skeleton(ui, "tree-wait", 1, row_h, indent, since);
            else cui_request_wakeup(ui, (float)(0.15 - (cui_time(ui) - since)));
        } else if (r && r->state == RS_ERROR && !*path) {   /* the root not listed: why, and asked again on a click (never a blank tree) */
            cui_column(ui, .width = CUI_FILL, .pad = 8, .gap = 6) {
                kit_text(ui, r->error ? r->error : "", .small = true, .tone = KIT_TONE_MUTED, .fill = true);
                if (kit_link(ui, "tree-retry", TR(common_refresh))) ui_files_refresh();
            }
        }
        return;
    }
    for (int i = 0; i < d->n; i++) {
        if (hidden_entry(d,i)) continue;
        char *child = *path ? yc_printf("%s/%s", path, d->names[i]) : yc_strdup(d->names[i]);
        bool open = d->dirs[i] && open_index(child) >= 0;
        if (VT.on && !(REN.on && !strcmp(REN.path, child)) && vt_skip(open ? rows_under(child) : 0)) { free(child); continue; }
        vt_flush(ui);
        VT.row++;
        cui_push_id(ui, child);
        tree_row_paint r;
        memset(&r, 0, sizeof r);
        yc_snprintf(r.name, sizeof r.name, "%s", d->names[i]);
        r.depth = depth;
        r.dir = d->dirs[i];
        r.ignored = d->ignored && d->ignored[i];
        r.link = d->links ? d->links[i] : UI_LINK_NONE;
        r.open = open;
        float fold = d->dirs[i] ? kit_fold_progress(ui, "fold", open) : 0;   /* opening or closing: 160 ms */
        if (fold > 0 && fold < 1) VT.folding = true;   /* moving: the next frame builds every row */
        if (fold_probe[0] && !strcmp(fold_probe, child)) fold_probed = fold;
        r.turn = fold;
        r.selected = Fsel.n>1?chosen(child)>=0:(!d->dirs[i] && M.files.path && !strcmp(M.files.path,child));
        if (Fsel.drag) {
            cui_vec2 pt=cui_mouse_pos(ui);
            cui_rect rect=cui_get_rect(ui,cui_make_id(ui,"row"));
            r.selected=d->dirs[i] && pt.y>=rect.y && pt.y<rect.y+rect.h && pt.x>=rect.x && pt.x<rect.x+rect.w;
        }
        r.git = model_git_letter(tree_git, child);
        r.agent = !d->dirs[i] && model_agent_changed(tree_agent, child);
        r.hovered = ui_hovering(ui, "row");
        hovered_rows += r.hovered;
        r.focused = M.files.tree_focused && !ui_editor_focused();
        r.keyboard = cui_focus_visible(ui, cui_make_id(ui, "row"));
        if (REN.on && !strcmp(REN.path, child)) {
            rename_entry(ui, root, depth, d->dirs[i]);
            if (d->dirs[i] && kit_fold_begin(ui, fold, open, (open || fold > 0 ? (float)rows_under(child) : 0) * row_h)) { tree(ui, root, child, depth + 1); kit_fold_end(ui); }
            cui_pop_id(ui);
            free(child);
            continue;
        }
        cui_canvas_result res = ui_bench_item(ui, "row", row_h, paint_tree_row, &r, sizeof r);
        if (res.pressed && cui_mouse_clicked(ui,CUI_MOUSE_LEFT)) {
            Fsel.down=cui_mouse_pos(ui);
            free(Fsel.source); Fsel.source=selected_paths(child);
        }
        cui_vec2 cursor=cui_mouse_pos(ui);
        bool over=cursor.x>=res.rect.x && cursor.x<res.rect.x+res.rect.w && cursor.y>=res.rect.y && cursor.y<res.rect.y+res.rect.h;
        if (res.hovered || (Fsel.drag && over)) {
            Fsel.row_hot=true;
            if (Fsel.drag) {
                yc_replace(&Fsel.dest,d->dirs[i]?child:path);
                kit_tooltip(ui,cui_key_mods(ui)&CUI_MOD_ALT?L("复制到此处","Copy here"):L("移动到此处","Move here"),UI_K_NONE);
            }
        }
        if (test_row_path && !strcmp(test_row_path, child)) test_row_rect = res.rect;
        if (r.hovered) {   /* a name that is cut shows whole */
            float width = ui_bench_width(ui, BENCH_ENTRY, r.name);
            float need = tree_text_offset(depth) + width + (r.agent ? 16 : 0) + (r.git ? 30 : 12);
            ui_reveal(ui, "row", res.rect, 8, need, true, paint_tree_row, &r, sizeof r);
        }
        if (cui_focused_id(ui)==cui_make_id(ui,"row") && !REN.on && !NEW.on) {
            if (cui_shortcut(ui,0,CUI_KEY_F2)) {
                REN.on=REN.focus=true;
                yc_snprintf(REN.path,sizeof REN.path,"%s",child);
                yc_snprintf(REN.name,sizeof REN.name,"%s",d->names[i]);
            }
            if (cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_A)) {
                unselect();
                for (int j=0;j<nfl;j++) select_one(FL[j].path);
            }
            bool cut=cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_X);
            if (cut || cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_C)) {
                free(Fsel.clipboard); Fsel.clipboard=selected_paths(child); Fsel.move=cut;
            }
            if (Fsel.clipboard && cui_shortcut(ui,CUI_MOD_PRIMARY,CUI_KEY_V))
                paste_to(root,Fsel.clipboard,d->dirs[i]?child:path,Fsel.move);
        }
        row_menu(ui, root, child, d->names[i], d->dirs[i]);
        if (r.agent && res.hovered) {
            char tip[300];
            TRF(tip, sizeof tip, files_agent_changed, TS("thread", tree_agent_of && tree_agent_of->title ? tree_agent_of->title : TR(files_this_thread)));
            kit_tooltip(ui, tip, UI_K_NONE);
        } else if (r.link && res.hovered) kit_tooltip(ui, r.link == UI_LINK_BROKEN ? TR(files_symlink_broken) : TR(files_symlink), UI_K_NONE);
        if (res.clicked && !Fsel.drag) {
            M.files.tree_focused = true;
            int mods=cui_key_mods(ui);
            select_row(child,mods);
            if (!(mods&(CUI_MOD_PRIMARY|CUI_MOD_SHIFT))) {
                yc_replace(&M.files.folder_pick,d->dirs[i]?child:path);
                if (d->dirs[i]) {
                    toggle_open(root,child);
                    yc_replace(&Fsel.recursive,NULL);
                    if ((mods&CUI_MOD_ALT) && !r.link) {
                        if (!open) yc_replace(&Fsel.recursive,child);
                        else for (int k=M.files.nopen-1;k>=0;k--) {
                            const char *sub=M.files.open[k];
                            if (!strncmp(sub,child,strlen(child)) && sub[strlen(child)]=='/') toggle_open(root,sub);
                        }
                    }
                } else {
                    ui_tab_open_file(root,child,ui_pref(PREF_PREVIEW_TABS) && !ui_double_click(ui,child));
                    if (ui_sidebar_floats(ui,ui_dock_rail_width(ui))) M.sidebar_shown=false;
                }
            }
        }
        if (d->dirs[i] && kit_fold_begin(ui, fold, open, (open || fold > 0 ? (float)rows_under(child) : 0) * row_h)) { tree(ui, root, child, depth + 1); kit_fold_end(ui); }
        cui_pop_id(ui);
        free(child);
    }
    if (d->more > 0 && !vt_skip(0)) {   /* B6: the core listed 4096; the rest said, not hidden */
        vt_flush(ui);
        VT.row++;
        char line[96];
        TRF(line, sizeof line, files_more_not_listed, TN("n", d->more));
        cui_row(ui, .width = CUI_FILL, .height = CUI_PX(row_h), .align = CUI_ALIGN_CENTER, .pad_left = tree_text_offset(depth)) {
            kit_text(ui, line, .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
        }
    }    vt_flush(ui);   /* this folder's rows skipped at its end: inside its own fold box */
}

/* self test: a folder opened or closed, as a click does */
void ui_files_test_toggle(int64_t root, const char *path) { toggle_open(root, path); }

/* opens a folder of the tree (self test) */
void ui_files_expand(int64_t root, const char *path) {
    if (root && open_index(path) < 0) toggle_open(root, path);
}

static bool ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && !strcmp(s + n - m, suffix);
}

/* U19: decoded by the core (RK_IMAGE, its longer side at most 2048 pixels), not on the UI thread; the texture is the
 * picture cache's (look/pictures.c). Waiting: a placeholder; it cannot be read: the reason */
static void image_preview(cui_ctx *ui, int64_t root, const char *rel) {
    if (!IMG.path || strcmp(IMG.path, rel)) { yc_replace(&IMG.path, rel); memset(&IMG.view, 0, sizeof IMG.view); }
    ui_picture pic = ui_picture_use(ui, root, rel, 2048, YC_PRIO_VISIBLE);
    if (pic.state == UI_PIC_LOADING) {
        kit_skeleton_box(ui, "image-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_CODE, UI_CODE_LINE, KIT_AT_ONCE(pic.since > 0 ? pic.since : cui_time(ui)));
        return;
    }
    if (pic.state != UI_PIC_READY || !pic.tex) {
        char buf[256];
        kit_alert(ui, TR(files_image_failed), pic.error ? yc_tr_core(pic.error, buf, sizeof buf) : NULL, KIT_TONE_WARNING);
        return;
    }
    kit_image_view(ui, "image", pic.tex, pic.w, pic.h, &IMG.view);
}

static bool is_csv(const char *path) { return path && (ends_with(path, ".csv") || ends_with(path, ".tsv")); }

bool ui_file_markdown(const char *path) {
    return path && (ends_with(path, ".md") || ends_with(path, ".markdown") || ends_with(path, ".mdx"));
}

bool ui_file_previews(const char *path) {
    return path && (ends_with(path, ".md") || ends_with(path, ".markdown") || ends_with(path, ".mdx") || is_csv(path));
}

/* ---- F14: a CSV or TSV file as a table: the first row its header (kept on top), the others built only in view
 * (cui_virtual_list), the columns as wide as their cells in the first CSV_MEASURE rows (CSV_COL_MIN..MAX), the whole
 * scrolled sideways when wider than the view. The rows are indexed on the UI thread, so only for texts up to
 * CSV_TABLE_MAX bytes (a larger one: its source); again when its version changes ---- */
#define CSV_TABLE_MAX (2u << 20)
#define CSV_MEASURE 200
#define CSV_SHOWN_COLS 48      /* columns shown: past them left out (said in the header) */
#define CSV_CELL 64            /* a cell's text shown: its start */
#define CSV_COL_MIN 48.0f
#define CSV_COL_MAX 320.0f
#define CSV_ROW 26.0f

static struct { int64_t root; char *path; uint64_t ver; size_t n; uint32_t *rows; int nrows; bool more; int ncols; float w[CSV_SHOWN_COLS]; char sep; } CSV;

typedef struct { int ncols; bool head, odd; float w[CSV_SHOWN_COLS]; char text[CSV_SHOWN_COLS][CSV_CELL]; } csv_paint;

static void paint_csv_row(cui_ctx *ui, cui_rect r, void *user) {
    const csv_paint *c = user;
    const yc_palette *p = ui_pal();
    if (c->head) cui_draw_rect(ui, r, CUI_CORNERS(0), ui_c(p->group_bg));
    else if (c->odd) cui_draw_rect(ui, r, CUI_CORNERS(0), ui_c(yc_alpha(p->text, 0.035f)));   /* (a faint stripe) */
    float x = r.x;
    for (int i = 0; i < c->ncols; i++) {
        cui_push_clip(ui, (cui_rect){ x + 8, r.y, c->w[i] - 12, r.h });
        cui_draw_text(ui, c->head ? CUI_FONT_MEDIUM : CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ x + 8, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, r.y, r.h) },
                      ui_c(c->head ? p->text : p->text_muted), c->text[i], -1);
        cui_pop_clip(ui);
        x += c->w[i];
        cui_draw_rect(ui, (cui_rect){ x - 1, r.y + 4, 1, r.h - 8 }, CUI_CORNERS(0), ui_c(p->separator));
    }
}

static void csv_row(cui_ctx *ui, const char *text, int i, bool head) {
    csv_paint *c = cui_frame_alloc(ui, sizeof *c);
    memset(c, 0, sizeof *c);
    c->ncols = CSV.ncols;
    c->head = head;
    c->odd = i % 2;
    memcpy(c->w, CSV.w, sizeof c->w);
    size_t end = i + 1 < CSV.nrows ? CSV.rows[i + 1] : CSV.n;
    for (int k = 0; k < CSV.ncols; k++) yc_csv_cell(text, CSV.rows[i], end, CSV.sep, k, c->text[k], CSV_CELL);
    float total = 0;
    for (int k = 0; k < CSV.ncols; k++) total += CSV.w[k];
    ui_painted(ui, "csv-row", CUI_PX(total), CUI_PX(CSV_ROW), paint_csv_row, c, sizeof *c);
}

static int csv_test_rows = -1, csv_test_cols = -1;   /* self test */
void ui_files_test_csv(int *rows, int *cols) { *rows = csv_test_rows; *cols = csv_test_cols; }

static void csv_preview(cui_ctx *ui, int64_t root, const char *path) {
    ui_file_state fs = model_file(root, path, YC_PRIO_VISIBLE);
    const char *text = fs.body;
    if (!text || fs.kind != FILE_TEXT) { cui_box(ui, .width = CUI_FILL, .pad = 12) { kit_skeleton(ui, "csv-wait", 8, CSV_ROW, 0, KIT_AT_ONCE(cui_time(ui))); } return; }
    if (fs.n > CSV_TABLE_MAX) { cui_box(ui, .width = CUI_FILL, .pad = 16) { kit_alert(ui, TR(files_csv_too_large), NULL, KIT_TONE_WARNING); } return; }
    if (CSV.root != root || !CSV.path || strcmp(CSV.path, path) || CSV.ver != fs.ver || CSV.n != fs.n) {   /* indexed again */
        CSV.root = root;
        yc_replace(&CSV.path, path);
        CSV.ver = fs.ver;
        CSV.n = fs.n;
        CSV.sep = yc_csv_sep(path);
        if (!CSV.rows) CSV.rows = malloc(sizeof(uint32_t) * YC_CSV_ROWS);
        if (!CSV.rows) abort();
        CSV.nrows = yc_csv_rows(text, fs.n, CSV.sep, CSV.rows, YC_CSV_ROWS, &CSV.more);
        CSV.ncols = 0;
        for (int i = 0; i < CSV.nrows && i < CSV_MEASURE; i++) {
            size_t end = i + 1 < CSV.nrows ? CSV.rows[i + 1] : CSV.n;
            int nc = yc_csv_cell(text, CSV.rows[i], end, CSV.sep, -1, NULL, 0);
            if (nc > CSV.ncols) CSV.ncols = nc > CSV_SHOWN_COLS ? CSV_SHOWN_COLS : nc;
        }
        for (int k = 0; k < CSV.ncols; k++) {
            float w = CSV_COL_MIN;
            for (int i = 0; i < CSV.nrows && i < CSV_MEASURE; i++) {
                char cell[CSV_CELL];
                size_t end = i + 1 < CSV.nrows ? CSV.rows[i + 1] : CSV.n;
                yc_csv_cell(text, CSV.rows[i], end, CSV.sep, k, cell, sizeof cell);
                float cw = cui_measure_text(ui, i ? CUI_FONT_BODY : CUI_FONT_MEDIUM, UI_FONT_SMALL, cell, -1).width + 20;
                if (cw > w) w = cw;
            }
            CSV.w[k] = w > CSV_COL_MAX ? CSV_COL_MAX : w;
        }
    }
    csv_test_rows = CSV.nrows;
    csv_test_cols = CSV.ncols;
    if (!CSV.nrows) { cui_box(ui, .width = CUI_FILL, .pad = 16) { kit_text(ui, TR(files_csv_empty), .tone = KIT_TONE_DIM); } return; }
    float total = 0;
    for (int k = 0; k < CSV.ncols; k++) total += CSV.w[k];
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) {
        if (CSV.more) cui_box(ui, .width = CUI_FILL, .pad_x = 12, .pad_y = 4) { kit_text(ui, TRS(files_csv_first, TN("n", CSV.nrows)), .small = true, .tone = KIT_TONE_DIM); }
        cui_scroll(ui, .id = "csv-x", .width = CUI_FILL, .height = CUI_FILL, .horizontal = true) {
            cui_column(ui, .width = CUI_PX(total), .height = CUI_FILL) {
                csv_row(ui, text, 0, true);   /* the header, kept on top */
                int first = 0, last = 0;
                cui_virtual_list(ui, "csv-rows", CSV.nrows - 1, CSV_ROW, CUI_FILL, &first, &last) {
                    for (int i = first; i < last; i++) { cui_push_id_int(ui, i); csv_row(ui, text, i + 1, false); cui_pop_id(ui); }
                }
            }
        }
    }
}

/* mdpreview.c: the document's text as it is now when an editor has it (unsaved edits too), else the
 * file's copy. Both asked here, after the editor of the pane was built: a file state read before it
 * may point to text the editor has taken and freed since (a change on disk merged in, in split view).
 * The text not here yet (the editor took it, it is sent again): lines of placeholders */
static uint64_t path_mix(const char *path) {
    uint64_t h = 1469598103934665603ull;
    for (; *path; path++) h = (h ^ (uint8_t)*path) * 1099511628211ull;
    return h;
}

static void markdown_preview(cui_ctx *ui, int64_t root, const char *path, bool follow) {
    static double since;   /* the wait's start, 0 none */
    size_t n = 0;
    uint64_t key = 0;
    const char *text = ui_editor_live_text(root, path, &n, &key);
    if (!text) {
        ui_file_state fs = model_file(root, path, YC_PRIO_VISIBLE);
        text = shown_text(root, path, &fs);
        if (text) {
            n = fs.body == text ? fs.n : strlen(text);
            key = fs.body == text && fs.ver ? (fs.ver ^ path_mix(path) ^ (uint64_t)root) & ~(1ull << 62) : 0;   /* (0: hashed) */
        }
    }
    if (text) { since = 0; ui_markdown_preview(ui, text, n, key, follow, root, path); return; }
    if (!since) since = cui_time(ui);
    cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 32) { kit_skeleton_box(ui, "md-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_TEXT, 24, KIT_AT_ONCE(since)); }
}

static void preview(cui_ctx *ui, int64_t root) {
    ui_files *F = &M.files;
    if (!F->path) {
        kit_empty(ui, TR(files_none_open), CUI_ICON_FILE, TR(files_none_open_desc), NULL);
        return;
    }
    bool json = ends_with(F->path, ".json");
    cui_row(ui, .width = CUI_FILL, .pad_x = 10, .pad_y = 6, .gap = 8, .align = CUI_ALIGN_CENTER) {
        kit_text(ui, F->path, .small = true, .medium = true, .fill = true, .nowrap = true);
        if (kit_icon_button(ui, CUI_ICON_FOLDER_OPEN, ui_remote() ? TR(files_copy_path) : TR(files_open_system))) {
            char *path = yc_printf("%s/%s", model_root_path(root), F->path);
            if (ui_remote()) cui_set_clipboard_text(ui,path);
            else { char *full = yc_file_url(path); cui_app_open_url(full); free(full); }
            free(path);
        }
    }
    kit_separator(ui);
    ui_file_state fs = model_file(root, F->path, YC_PRIO_VISIBLE);
    cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 8) {
        if (fs.error) { kit_alert(ui, fs.error, NULL, KIT_TONE_WARNING); continue; }
        if (fs.loading) { kit_skeleton_box(ui, "preview-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_CODE, UI_CODE_LINE, KIT_AT_ONCE(fs.since > 0 ? fs.since : cui_time(ui))); continue; }
        if (fs.kind == FILE_IMAGE) { image_preview(ui, root, F->path); continue; }
        if (fs.kind == FILE_BINARY) { kit_empty(ui, TR(files_binary), CUI_ICON_FILE, TR(files_binary_desc), NULL); continue; }
        if (fs.kind == FILE_LARGE) { ui_editor_view(ui, root); continue; }
        const char *text = shown_text(root, F->path, &fs);
        if (!text) { kit_skeleton_box(ui, "preview-wait", CUI_FILL, CUI_FILL, KIT_SKELETON_CODE, UI_CODE_LINE, KIT_AT_ONCE(cui_time(ui))); continue; }
        if (json) {
            cui_scroll(ui, .id = "json-preview", .width = CUI_FILL, .height = CUI_FILL) { kit_json_view(ui, "json", text); }
        } else {
            /* read only: the buffer is never written */
            preview_spans(F->path, fs.ver, text);
            cui_code_editor(ui, "source", (char *)text, strlen(text) + 1, .lang = ui_lang_for(F->path), .size = UI_CODE_FONT, .read_only = true, .height = -1,
                            .line_marks = model_marks(F->root, F->path, YC_PRIO_VISIBLE)->m,
                            .line_mark_count = model_marks(F->root, F->path, YC_PRIO_VISIBLE)->n, .spans = PV.spans, .span_count = PV.n);
        }
    }
}

/* The sidebar's files view: the selected thread's folder (its worktree when it has one). */
/* ---- folders that stay at the top while their contents scroll (Winc's tree_sticky,
 * crates/winc-app/src/app/workspace/tree.rs, Apache-2.0) ---- */

#define STICKY_MAX 7

/* the visible rows in order, as tree() draws them; end: one past the last row inside a folder */
static void flatten(const char *path, int depth, int parent) {
    if (NEW.on && !strcmp(NEW.parent, path)) {   /* the new name's field is a row too */
        if (nfl == capfl) { capfl = capfl ? capfl * 2 : 256; FL = realloc(FL, sizeof *FL * (size_t)capfl); }
        int at = nfl++;
        FL[at] = (flat_row){ NULL, NULL, depth, parent, at + 1, false, false };
    }
    const ui_dir *d = find_dir(path);
    if (!d) return;
    for (int i = 0; i < d->n; i++) {
        if (nfl == capfl) { capfl = capfl ? capfl * 2 : 256; FL = realloc(FL, sizeof *FL * (size_t)capfl); }
        if (hidden_entry(d,i)) continue;
        int at = nfl++;
        char *child = *path ? yc_printf("%s/%s", path, d->names[i]) : yc_strdup(d->names[i]);
        bool open = d->dirs[i] && open_index(child) >= 0;
        FL[at] = (flat_row){ child, d->names[i], depth, parent, 0, d->dirs[i], open };
        if (open) flatten(child, depth + 1, at);
        FL[at].end = nfl;
    }
}

static void flat_clear(void) {
    for (int i = 0; i < nfl; i++) free(FL[i].path);
    nfl = 0;
}

/* U1: the flat rows made again only when what they are made of changed: the folders open, each listed folder's version,
 * the new name's field; worked out from those (the open folders, not every row) */
static void flat_update(void) {
    static uint64_t made;
    static int64_t made_root;
    uint64_t g = 1469598103934665603ull;
    g^=(unsigned)M.tree_modified+2u*(unsigned)M.tree_hide_ignored;
    for (const char *s=Fsel.filter;*s;s++) g=(g^(unsigned char)*s)*1099511628211ull;
    const ui_res *r = M.files.root ? ui_res_peek(dir_key("")) : NULL;
    g = (g ^ (r ? r->ver : 0)) * 1099511628211ull;
    for (int i = 0; i < M.files.nopen; i++) {
        for (const char *p = M.files.open[i]; *p; p++) g = (g ^ (unsigned char)*p) * 1099511628211ull;
        const ui_res *o = ui_res_peek(dir_key(M.files.open[i]));
        g = (g ^ (o ? o->ver + 1 : 0)) * 1099511628211ull;
    }
    if (NEW.on) for (const char *p = NEW.parent; *p; p++) g = (g ^ (unsigned char)*p) * 1099511628211ull;
    g = (g ^ (uint64_t)NEW.on) * 1099511628211ull;
    if (g == made && made_root == M.files.root && nfl) return;
    made = g;
    made_root = M.files.root;
    flat_clear();
    flatten("", 0, -1);
}

typedef struct { int index; float y; } sticky_row;

/* pinned folders, outer first: under the n pinned, the row showing next; its folder at level n
 * is pinned next, or itself if it is an open folder whose top went under; a folder whose last
 * row passes its slot is pushed up, and nothing is pinned under it */
static int sticky_rows(float scroll, float view_h, sticky_row *out) {
    float row_h = tree_row_height();
    int n = 0, max = (int)(view_h * 0.4f / row_h);
    if (max > STICKY_MAX) max = STICKY_MAX;
    while (n < max) {
        float top = (float)n * row_h;
        int first = (int)((scroll + top) / row_h);
        if (first < 0 || first >= nfl) break;
        int index = first;
        if (FL[first].depth > n) {
            while (FL[index].depth > n && FL[index].parent >= 0) index = FL[index].parent;
            if (FL[index].depth != n) break;
        } else if (!(FL[first].depth == n && FL[first].dir && FL[first].open && (float)first * row_h - scroll < top - 0.5f)) break;
        if (FL[index].end - index - 1 <= 0) break;
        float bottom = (float)FL[index].end * row_h - scroll, y = top < bottom - row_h ? top : bottom - row_h;
        out[n++] = (sticky_row){ index, y };
        if (y < top) break;
    }
    return n;
}

typedef struct {
    tree_row_paint rows[STICKY_MAX];
    float y[STICKY_MAX];
    int n;
    float bottom;
} sticky_paint;

static void paint_sticky(cui_ctx *ui, cui_rect r, void *user) {
    const sticky_paint *s = user;
    const yc_palette *p = ui_pal();
    /* a soft shadow under the pinned rows, 6 deep */
    for (int k = 0; k < 6; k++)
        cui_draw_rect(ui, (cui_rect){ r.x, r.y + s->bottom + (float)k, r.w, 1 }, CUI_CORNERS(0), ui_c(yc_alpha(p->shadow, p->shadow.a * (1 - (float)k / 6) * 0.5f)));
    for (int i = s->n - 1; i >= 0; i--) {   /* the inner ones first: an outer one pushed up covers them */
        cui_rect row = { r.x, r.y + s->y[i], r.w, tree_row_height() };
        cui_draw_glass(ui, row, 0, ui_c(p->sidebar_bg), (cui_color){0});
        paint_tree_row(ui, row, (void *)&s->rows[i]);
    }
}

/* ---- the outline under the tree (Winc's view/workspace/outline.rs, app/workspace/outline.rs,
 * Apache-2.0): a header of 29 (a separator above, a chevron, "Outline"), and open, ten rows of
 * the open file's symbols in the tree's geometry; the one holding the caret marked; a click goes
 * to the symbol ---- */

typedef struct {
    char label[200];
    int kind, depth, line;
    bool current, hovered, focused, branch, closed;
} outline_row_paint;

static void paint_outline_row(cui_ctx *ui, cui_rect row, void *user) {
    const outline_row_paint *o = user;
    const yc_palette *p = ui_pal();
    ui_bench_band(ui, row, o->current, o->hovered, o->focused);
    float x = ui_tree_guides(ui, row, o->depth), cy = row.y + row.h / 2;
    if (o->branch) ui_icon_chevron(ui, x + 4, cy, 6, o->closed ? 0 : 1.57079633f, ui_c(p->text_muted));
    /* Winc's symbol_look: the syntax color of names of that kind; headings and sections muted */
    yc_color c = o->kind == YC_SYM_FUNCTION || o->kind == YC_SYM_METHOD ? p->syntax[YC_SC_FUNCTION]
               : o->kind == YC_SYM_TYPE ? p->syntax[YC_SC_BUILTIN] : o->kind == YC_SYM_MODULE ? p->syntax[YC_SC_KEYWORD]
               : o->kind == YC_SYM_VARIABLE ? p->syntax[YC_SC_PROPERTY] : p->text_muted;
    float lx = row.x + tree_text_offset(o->depth);
    char number[16];
    yc_snprintf(number, sizeof number, "%d", o->line);
    float width = ceilf(ui_bench_width(ui, BENCH_NUMBER, number));
    float right = row.x + row.w - 16 - width;
    ui_bench_text(ui, BENCH_NUMBER, number, (cui_rect){right, row.y, width, row.h}, ui_c(p->text_muted));
    float icon = lx - BENCH_SYMBOL_GAP - BENCH_SYMBOL;
    if (icon + BENCH_SYMBOL <= right - 8)
        ui_icon_symbol(ui, icon + (BENCH_SYMBOL - 12) / 2, cy - BENCH_SYMBOL / 2, o->kind, ui_c(c));
    ui_bench_text(ui, BENCH_ENTRY, o->label, (cui_rect){lx, row.y, right - 8 - lx, row.h},
                  ui_bench_ink(o->current, o->hovered, o->focused));
}

void ui_outline_tools(cui_ctx *ui) {
    ui_outline *tree = ui_editor_outline();
    if (!tree || !tree->nested) return;
    bool fold = tree->expanded;
    if (ui_sidebar_tool(ui, "outline-fold-all", fold ? ICON_COLLAPSE_ALL : ICON_EXPAND_ALL,
                        fold ? TR(search_collapse_all) : TR(search_expand_all), false)) {
        ui_outline_toggle(tree, -1);
        cui_scroll_jump(ui, "outline", 0);
    }
}

/* 工作台使用分区的可用高度，其他布局仍占十行。 */
void ui_outline_rows(cui_ctx *ui, cui_size height) {
    ui_tab *tab = ui_tab_active();
    ui_outline *tree = ui_editor_outline();
    if (!tree) {
        cui_box(ui, .width = CUI_FILL, .height = height, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
            kit_text(ui, tab && tab->kind == TAB_FILE ? TR(files_no_symbols) : TR(files_open_for_symbols), .small = true, .tone = KIT_TONE_DIM, .nowrap = true);
        }
        return;
    }
    /* 光标位于收起的分支内时，选中最近的可见父项。跳转仍取原始符号行号。 */
    const yc_symbol *s = tree->symbols;
    int caret = ui_editor_caret_line(), lo = 0, hi = tree->nrows;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (s[tree->rows[mid]].line <= caret) lo = mid + 1;
        else hi = mid;
    }
    int first, last, toggle = -1;
    cui_virtual_list(ui, "outline", tree->nrows, tree_row_height(), height, &first, &last) {
        for (int j = first; j < last; j++) {
            int i = tree->rows[j];
            outline_row_paint o;
            memset(&o, 0, sizeof o);
            if (s[i].heading) {   /* Markdown headings as written: their #s show the level */
                char marks[8] = "######";
                marks[s[i].heading > 6 ? 6 : s[i].heading] = 0;
                yc_snprintf(o.label, sizeof o.label, "%s %s", marks, s[i].name);
            } else yc_snprintf(o.label, sizeof o.label, "%s", s[i].name);
            o.kind = s[i].kind;
            o.depth = s[i].depth;
            o.line = s[i].line + 1;
            o.current = j == lo - 1;
            o.branch = ui_outline_branch(tree, i);
            o.closed = tree->closed[i];
            char id[24];
            yc_snprintf(id, sizeof id, "sym-%d", i);
            o.hovered = ui_hovering(ui, id);
            o.focused = cui_focus_visible(ui, cui_make_id(ui, id));
            cui_canvas_result row = ui_bench_item(ui, id, tree_row_height(), paint_outline_row, &o, sizeof o);
            bool arrow = o.branch && row.hovered && fabsf(row.mouse.x - (18 + o.depth * ui_tree_indent())) <= 9;
            if (arrow) cui_set_cursor(ui, CUI_CURSOR_HAND);
            if (o.branch && o.focused && cui_key_pressed(ui, o.closed ? CUI_KEY_RIGHT : CUI_KEY_LEFT)) toggle = i;
            if (row.clicked && arrow && !o.focused) toggle = i;
            else if (row.clicked) {
                if ((!M.panel_open || M.panel_term))
                    ui_tab_open_file(tab->root, tab->path, tab->preview);
                M.files.goto_line = o.line;
                M.files.goto_at = s[i].col;
                M.files.goto_len = (int)strlen(s[i].name);
                ui_editor_focus_next();
            }
            if (o.hovered && !arrow) kit_tooltip(ui, yc_symbol_kind_name(s[i].kind), UI_K_NONE);
        }
    }
    if (toggle >= 0) {
        ui_outline_toggle(tree, toggle);
        cui_request_wakeup(ui, 0);
    }
}

static int last_sticky;   /* how many were pinned last frame (self test) */
static const char *last_sticky_top;
int ui_files_test_sticky(const char **top) { if (top) *top = last_sticky_top; return last_sticky; }
void ui_files_test_scroll(cui_ctx *ui, float y) { cui_scroll_to(ui, "tree", y); }
/* self test: the tree scrolled so its last row in view is cut in half by the Outline header,
 * and a point on the header over that row's hidden half */
bool ui_files_test_cut_row(cui_ctx *ui, float *x, float *y) {
    float row_h = tree_row_height();
    cui_rect head_rect = cui_get_rect(ui, cui_make_id(ui, "outline-head"));
    if (tree_si.view_h <= 0 || head_rect.h <= 0) return false;
    float rest = fmodf(tree_si.view_h, row_h);   /* the bottom row shows this much at offset 0 */
    float off = row_h * 10 + (row_h / 2 - rest);
    if (off < 0) off += row_h;
    cui_scroll_to(ui, "tree", off);
    *x = head_rect.x + head_rect.w / 2;
    *y = head_rect.y + 6;
    return true;
}
/* self test: the middle of a path's row in the tree, last frame (asked for once first) */
bool ui_files_test_row_point(const char *path, float *x, float *y) {
    if (!test_row_path || strcmp(test_row_path, path)) { test_row_path = path; test_row_rect = (cui_rect){ 0 }; return false; }
    if (test_row_rect.h <= 0) return false;
    *x = test_row_rect.x + 60;
    *y = test_row_rect.y + test_row_rect.h / 2;
    return true;
}
float ui_files_test_fold(const char *path) { yc_snprintf(fold_probe, sizeof fold_probe, "%s", path); return fold_probed; }
void ui_files_test_hovers(cui_ctx *ui, int *rows, bool *head) { *rows = hovered_rows_last; *head = ui_hovering(ui, "outline-head"); }

/* 用已经订阅的目录逐批展开，不在绘制线程做磁盘遍历。 */
static void expand_descendants(int64_t root) {
    if (!Fsel.recursive) return;
    size_t prefix=strlen(Fsel.recursive);
    bool loading=false;
    for (int i=0;i<M.files.nopen && M.files.nopen<100;i++) {
        const char *p=M.files.open[i];
        if (strncmp(p,Fsel.recursive,prefix) || (p[prefix] && p[prefix]!='/')) continue;
        const ui_dir *d=find_dir(p);
        if (!d) {
            const ui_res *r=ui_res_peek(dir_key(p));
            if (r && r->state!=RS_ERROR) loading=true;
            continue;
        }
        for (int j=0;j<d->n && M.files.nopen<100;j++) {
            if (!d->dirs[j] || (d->links && d->links[j]) || (d->ignored && d->ignored[j])) continue;
            char *child=yc_printf("%s/%s",p,d->names[j]);
            if (open_index(child)<0) toggle_open(root,child);
            free(child);
        }
    }
    if (!loading || M.files.nopen>=100) yc_replace(&Fsel.recursive,NULL);
}

void ui_files_tree(cui_ctx *ui) {
    int64_t root = model_current_root();   /* the selected thread's folder, else the current project's */
    if (!root) {
        cui_box(ui, .width = CUI_FILL, .pad = 12) {
            kit_text(ui, TR(files_select_thread), .small = true, .tone = KIT_TONE_MUTED, .fill = true);
        }
        return;
    }
    files_follow(root);
    if (Fsel.root!=root) {
        unselect();
        free(Fsel.pivot); free(Fsel.clipboard); free(Fsel.source); free(Fsel.dest); free(Fsel.recursive);
        memset(&Fsel,0,sizeof Fsel);
        Fsel.root=root;
    }
    if (Fsel.filter_open) {
        bool focused=false;
        cui_row(ui,.width=CUI_FILL,.height=CUI_PX(28),.pad_x=6) {
            kit_search_field(ui,"filter-files",Fsel.filter,sizeof Fsel.filter,L("按名称筛选","Filter names"),Fsel.focus,&focused);
            Fsel.focus=false;
            if (ui_sidebar_tool(ui,"filter-off",ICON_CLEAR_RESULTS,TR(search_clear),false) || (focused && cui_key_pressed(ui,CUI_KEY_ESCAPE))) {
                Fsel.filter[0]=0; Fsel.filter_open=false;
            }
        }
    }
    expand_descendants(root);
    Fsel.row_hot=false;
    Fsel.row_hot=false;
    cui_vec2 mouse=cui_mouse_pos(ui);
    if (Fsel.source && (!cui_window_focused(ui) || cui_key_pressed(ui,CUI_KEY_ESCAPE))) {
        yc_replace(&Fsel.source,NULL); Fsel.drag=false;
    }
    if (Fsel.source && (fabsf(mouse.x-Fsel.down.x)>6 || fabsf(mouse.y-Fsel.down.y)>6)) Fsel.drag=true;
    if (Fsel.drag) yc_replace(&Fsel.dest,"");
    /* the git letters, and what the agent changed this turn: the core sends them again when the folder changes */
    tree_git = model_git_status(root, YC_PRIO_VISIBLE);
    tree_agent = agent_changes(root);
    float row_h = tree_row_height();
    cui_scroll_info si = cui_scroll_get(ui, "tree");
    if (locating && M.files.path) {
        int row = 0, at = row_of("", M.files.path, &row);
        if (at >= 0) {
            float y = (float)at * row_h, view = si.view_h > 0 ? si.view_h : 400;
            /* 嵌套目录还在展开时，上一帧的可滚动范围会把目标截回顶部。 */
            if ((VT.folding || si.content_h + 0.5f < y + row_h)) cui_request_redraw(ui);
            else {
                if (y < si.y || y + row_h > si.y + view) cui_scroll_to(ui, "tree", fmaxf(0, y - view / 3));
                locating = false;
            }
        }
    }
    flat_update();
    tree_si = si;
    hovered_rows_last = hovered_rows;
    hovered_rows = 0;
    sticky_row st[STICKY_MAX];
    int nst = !M.tree_no_sticky && si.view_h > 0 ? sticky_rows(si.y, si.view_h, st) : 0;
    last_sticky = nst;
    last_sticky_top = nst ? FL[st[0].index].path : NULL;
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) {
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL) {
        cui_scroll(ui, .id = "tree", .width = CUI_FILL, .height = CUI_FILL) {
            vt_begin(&si);
            tree(ui, root, "", 0);
            vt_flush(ui);
        }
        cui_rect zone=cui_get_rect(ui,cui_make_id(ui,"tree"));
        bool inside=mouse.x>=zone.x && mouse.x<zone.x+zone.w && mouse.y>=zone.y && mouse.y<zone.y+zone.h;
        if (inside && !Fsel.row_hot && cui_mouse_clicked(ui,CUI_MOUSE_RIGHT)) ui_side_more(ui,root,"",root_menu);
        if (inside && !Fsel.row_hot && !nfl && cui_mouse_clicked(ui,CUI_MOUSE_LEFT) && ui_double_click(ui,"tree-background"))
            new_in(root,false,"");
        if (Fsel.source && !cui_mouse_down(ui,CUI_MOUSE_LEFT)) {
            if (Fsel.drag && inside) paste_to(root,Fsel.source,Fsel.dest,!(cui_key_mods(ui)&CUI_MOD_ALT));
            Fsel.drag=false;
            yc_replace(&Fsel.source,NULL);
        }
        if (nst) {
            sticky_paint sp;
            memset(&sp, 0, sizeof sp);
            sp.n = nst;
            bool hot = ui_hovering(ui, "sticky");
            float pointer = hot ? cui_mouse_pos(ui).y - cui_get_rect(ui, cui_make_id(ui, "sticky")).y : -1;
            for (int i = 0; i < nst; i++) {
                const flat_row *f = &FL[st[i].index];
                tree_row_paint *r = &sp.rows[i];
                yc_snprintf(r->name, sizeof r->name, "%s", f->name ? f->name : "");
                r->depth = f->depth;
                r->dir = true;
                r->open = true;
                r->turn = 1;
                r->git = f->path ? model_git_letter(tree_git, f->path) : 0;
                sp.y[i] = st[i].y;
                r->hovered = hot && pointer >= st[i].y && pointer < st[i].y + row_h;
                if (r->hovered) hot = false;
                if (st[i].y + row_h > sp.bottom) sp.bottom = st[i].y + row_h;
            }
            cui_canvas_result c = ui_painted(ui, "sticky", CUI_FILL, CUI_PX(sp.bottom + 6), paint_sticky, &sp, sizeof sp);
            if (c.clicked) {   /* the folder's own row to where it was pinned, then closed */
                float my = c.mouse.y;   /* CUI 已提供相对吸顶区域的坐标。 */
                for (int i = 0; i < nst; i++)
                    if (my >= st[i].y && my < st[i].y + row_h) {
                        const flat_row *f = &FL[st[i].index];
                        cui_scroll_to(ui, "tree", fmaxf(0, (float)st[i].index * row_h - st[i].y));
                        if (f->path) toggle_open(root, f->path);
                        break;
                    }
            }
        }
    }
    }
}

void ui_file_view(cui_ctx *ui) {
    ui_tab *tab = ui_tab_active();
    int64_t root = tab ? tab->root : 0;
    if (!root) return;
    files_follow(root);
    if (!M.files.path || strcmp(M.files.path, tab->path)) ui_files_open(root, tab->path);
    ui_files *F = &M.files;
    int mode = ui_file_previews(tab->path) ? tab->mode : FILE_MODE_SOURCE;
    ui_file_state fs = model_file(root, tab->path, YC_PRIO_VISIBLE);
    if (FV.root != root || !FV.path || strcmp(FV.path, tab->path)) {   /* another file: its own wait and fade */
        FV.root = root;
        yc_replace(&FV.path, tab->path);
        FV.waited = FV.held = false;
        FV.shown_at = FV.since = 0;
    }
    if (F->reveal_path && !fs.loading && F->path && !strcmp(F->reveal_path, F->path)) {   /* a search hit: its line, and the match selected */
        F->goto_line = F->reveal_line;
        F->goto_at = F->reveal_at;
        F->goto_len = F->reveal_len;
        free(F->reveal_path);
        F->reveal_path = NULL;
    }
    bool md = ends_with(F->path, ".md") || ends_with(F->path, ".markdown"), json = ends_with(F->path, ".json");
    (void)md; (void)json;
    bool text = !fs.loading && !fs.error && fs.kind == FILE_TEXT;
    bool code = (text && mode != FILE_MODE_PREVIEW) || (!fs.loading && !fs.error && fs.kind == FILE_LARGE) ||
                (fs.loading && mode != FILE_MODE_PREVIEW && ui_editor_has(root, tab->path));   /* parked: the editor shows it at once */
    if (fs.loading && !code) {   /* on its way: the editor's place keeps its layout, placeholders after 150 ms */
        cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) { file_wait(ui, &fs); }
        return;
    }
    FV.since = 0;
    FV.held = false;
    fv_drew = 'c';
    float shown = file_shown(ui);
    if (text && mode == FILE_MODE_SPLIT) {   /* the source and the preview side by side */
        cui_row(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_STRETCH, .opacity = shown) {
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) { ui_editor_view(ui, root); }
            cui_box(ui, .width = CUI_PX(1), .height = CUI_FILL, .bg = ui_c(ui_pal()->separator)) {}
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL) {
                tab = ui_tab_active();   /* again: a link followed in the editor opens a tab, and M.tabs may move (realloc) */
                if (tab && tab->root == root && tab->path) {
                    if (is_csv(tab->path)) csv_preview(ui, root, tab->path);
                    else markdown_preview(ui, root, tab->path, true);   /* scrolled with the source */
                }
            }
        }
        return;
    }
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .opacity = shown) {
        if (code) ui_editor_view(ui, root);   /* Winc's editor: the text right under the tabs */
        else if (text && is_csv(tab->path)) csv_preview(ui, root, tab->path);   /* F14 */
        else if (text) markdown_preview(ui, root, tab->path, false);
        else preview(ui, root);
    }
}
