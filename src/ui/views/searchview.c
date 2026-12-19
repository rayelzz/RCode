/* The sidebar's search view, after Winc's (crates/winc-app/src/view/workspace/panel.rs and
 * layout/workspace/panel.rs, Apache-2.0): a query over every file of the thread's folder
 * (core/fs/search.c). The query's field holds, from the left, the arrow that opens the replacement,
 * the text, the toggles for case, whole words and regular expressions, and the filter that opens
 * Include and Exclude (globs, text/searchmatch.h yc_search_path_ok) with the files git ignores as a toggle.
 * Under them the count, then the hits by file: a row for the file (its name, its folder in the dim
 * color, the count in a pill) and one for each match (the text around it, the match marked, the
 * line number at the right). A hovered row trades its number for a button that drops it from the
 * list; a file row too long for the sidebar shows whole (ui_reveal).
 *
 * The hits are a resource (RK_SEARCH, model_search): they come in batches as the core finds them; a
 * new query is a new key, and letting go of the old one stops its search.
 * Typing searches again 250 ms after the last key; Enter at once. A click opens the file (a preview
 * tab) at the line with the match selected. Replace all (CMD_SEARCH_REPLACE): every match of every
 * file the search covers, $0..$9 for a regex's groups; files open in the editor take the change from
 * the disk like any other. */
#include "ui/ui_internal.h"
#include "proto/link.h"
#include "text/searchmatch.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEARCH_DELAY 0.25

static struct {
    char query[256];
    char repl[256];
    int flags;
    double changed_at;              /* a search is due after SEARCH_DELAY; 0 none */
    char asked[256];                /* the query of key */
    int asked_flags;
    ui_search_key key;              /* the search asked last */
    bool focus;
    int *rows;                      /* >= 0 a hit; -1 - i: the file header before hit i */
    int nrows, cap, shown_files, shown_hits;
    int rows_for;                   /* the hit count rows were built for (-1: build them again) */
    const ui_search *rows_of;       /* and the hits */
    bool *fold;                     /* by a file's first hit: toggled from all_folded (B5: as many files as there are hits) */
    int fold_cap, nfolded;          /* nfolded: how many are toggled */
    int last_replaced;              /* matches the last Replace all changed, for the self test */
    char include[256], exclude[256];
    char asked_filters[520];
    bool replace_open, details_open;
    bool open_only, zoom, tree;
    int64_t zoom_root;
    char *closed_dir[128];
    int nclosed;
    unsigned tabs;
    bool focused[4];                /* the query, the replacement, Include, Exclude had the keyboard last frame */
    bool *gone;                     /* hits dropped from the list (by index), for the hits of key */
    int gone_cap;
    int all_folded;                 /* Collapse all: 1 every file folded */
    int anim_first;                 /* the file opening or closing (its first hit), -1 none: its rows stay listed */
    double anim_until;              /* while it moves (Winc's TREE_ANIMATION, 160 ms) */
    float second_head_y;            /* self test: the second file's row, its top last frame */
} V = { .anim_first = -1 };

enum { F_QUERY, F_REPLACE, F_INCLUDE, F_EXCLUDE };
#define FIELD_H 24.0f               /* Winc's PANEL_FIELD: as high as the header's buttons */
#define TOGGLE 20.0f                /* PANEL_FIELD - 4: the toggles and buttons in a field */
#define PANEL_LEFT 32.0f            /* the text in the fields, the count, the files' icons: from the sidebar's left */
#define PANEL_TEXT (PANEL_LEFT + 18.0f)
#define PANEL_CHEVRON 20.0f

/* the hits of key, used this frame (S) and whether more may come */
static const ui_search *S;
static bool S_running;
static const char *S_error;   /* the search failed: why (model_search), NULL none */

static void use_hits(void) { S = model_search(&V.key, YC_PRIO_VISIBLE, &S_running, &S_error); }

void ui_search_focus(void) {
    M.bench_files_closed = false;
    V.focus = true;
}

static void ask(int64_t root) {
    yc_snprintf(V.asked, sizeof V.asked, "%s", V.query);
    V.asked_flags = V.flags;
    yc_snprintf(V.asked_filters, sizeof V.asked_filters, "%s\t%s", V.include, V.exclude);
    char *before = V.key.spec ? yc_strdup(V.key.spec) : NULL;
    int64_t was_root = V.key.root;
    int flags = V.key.flags;
    model_search_set(&V.key, root, V.flags, V.include, V.exclude, NULL, V.query);
    /* the same search again (Search again, after Replace all): over the files as they are now */
    if (before && V.key.spec && was_root == V.key.root && flags == V.key.flags && !strcmp(before, V.key.spec)) model_search_again(&V.key);
    free(before);
    use_hits();
    V.changed_at = 0;
    V.rows_for = -1;
    V.nfolded = 0;
    V.all_folded = 0;
    if (V.fold) memset(V.fold, 0, (size_t)V.fold_cap);
    if (V.gone) memset(V.gone, 0, (size_t)V.gone_cap);
}

static bool hit_gone(int i) { return V.gone && i < V.gone_cap && V.gone[i]; }

static void drop_hit(int i) {
    if (i >= V.gone_cap) {
        int cap = S->nhits > i + 1 ? S->nhits : i + 1;
        bool *g = realloc(V.gone, (size_t)cap);
        if (!g) return;
        memset(g + V.gone_cap, 0, (size_t)(cap - V.gone_cap));
        V.gone = g;
        V.gone_cap = cap;
    }
    V.gone[i] = true;
    V.rows_for = -1;
}

static bool folded(int first) {
    bool listed = V.fold && first >= 0 && first < V.fold_cap && V.fold[first];
    return V.all_folded ? !listed : listed;   /* with every file folded, the list holds the ones opened */
}

static void fold_toggle(int first) {
    V.anim_first = first;
    V.anim_until = yc_now() + 0.2;
    if (first < 0) return;
    if (first >= V.fold_cap) {   /* grown to the hits: at most SEARCH_HITS_MAX of them */
        int cap = S->nhits > first + 1 ? S->nhits : first + 1;
        bool *f = realloc(V.fold, (size_t)cap);
        if (!f) return;
        memset(f + V.fold_cap, 0, (size_t)(cap - V.fold_cap));
        V.fold = f;
        V.fold_cap = cap;
    }
    V.fold[first] = !V.fold[first];
    V.nfolded += V.fold[first] ? 1 : -1;
    V.rows_for = -1;
}

#define L SIDE_LABEL
static void open_hit(int64_t root,const ui_search_hit *h,bool keep);
static bool visible_file(const char *path) {
    if (!V.open_only) return true;
    for (int i=0;i<M.ntabs;i++) if (M.tabs[i].kind==TAB_FILE && M.tabs[i].root==V.key.root && !strcmp(path,M.tabs[i].path)) return true;
    return false;
}

static int dir_index(const char *dir) {
    for (int i=0;i<V.nclosed;i++) if (!strcmp(dir,V.closed_dir[i])) return i;
    return -1;
}

static void clear_dirs(void) {
    while (V.nclosed) free(V.closed_dir[--V.nclosed]);
}

void ui_search_folder(cui_ctx *ui,const char *path) {
    if (strlen(path)>=sizeof V.include || strpbrk(path,",*?")) { yc_replace(&M.toast_text,L("目录名无法作为搜索条件","Unsupported folder filter")); return; }
    ui_set_view(ui,VIEW_SEARCH);
    yc_snprintf(V.include,sizeof V.include,"%s",path);
    V.details_open=true; V.changed_at=1e-9;
    ui_search_focus();
}

static char confirm_query[256],confirm_repl[256];
static int confirm_flags;
static void apply_selected(int64_t root,const char *value) {
    for (const char *s=value;s && *s;) {
        const char *end=strchr(s,'\t');
        if (!end) return;
        char *path=yc_strndup(s,(size_t)(end-s));
        bool dirty=ui_editor_dirty(root,path);
        free(path);
        if (dirty) { yc_replace(&M.toast_text,L("有未保存编辑，已停止替换","Unsaved edits, stopped")); return; }
        s=strchr(end,'\n'); if (s) s++;
    }
    yc_msg *m=yc_msg_new(CMD_SEARCH_REPLACE);
    m->thread=root; m->i1=confirm_flags;
    m->s1=yc_strdup(confirm_query); m->s2=yc_strdup(confirm_repl); m->s4=yc_strdup(value);
    yc_core_send(m);
}

/* 记录每个保留命中的字节位置和原文件版本，禁止重新搜索扩大替换范围。 */
static void preview(int64_t root,int chosen,bool file) {
    if (root!=V.key.root || S_running || S_error || V.changed_at || !S->done || !S->nhits || (chosen<0 && S->nhits>=5000)) {
        yc_replace(&M.toast_text,L("请先等搜索完成或缩小搜索范围","Wait for complete search results")); return;
    }
    yc_buf selection={0},summary={0};
    int count=0,files=0;
    const char *previous=NULL;
    for (int i=0;i<S->nhits;i++) {
        const ui_search_hit *h=&S->hits[i];
        if (hit_gone(i) || !visible_file(h->path) || (chosen>=0 && (file?strcmp(S->hits[chosen].path,h->path)!=0:i!=chosen))) continue;
        char pos[64];
        if (!previous || strcmp(previous,h->path)) {
            if (!h->version || ui_editor_dirty(root,h->path) || strpbrk(h->path,"\t\r\n")) {
                yc_replace(&M.toast_text,L("文件未保存或版本不可确认，请刷新","Save files and refresh before replacing"));
                yc_buf_free(&selection); yc_buf_free(&summary); return;
            }
            if (selection.len) yc_buf_puts(&selection,"\n");
            yc_buf_puts(&selection,h->path);
            yc_snprintf(pos,sizeof pos,"\t%u",h->version);
            yc_buf_puts(&selection,pos);
            previous=h->path; files++;
        }
        yc_snprintf(pos,sizeof pos,":%d,%d",h->line,h->at);
        yc_buf_puts(&selection,pos);
        if (++count<=36) {
            char *line=yc_printf("%s · %d\n%s\n",h->path,h->line,h->text);
            yc_buf_puts(&summary,line); free(line);
            if (!(V.flags&YC_SEARCH_REGEX) && h->len>0) {
                line=yc_printf("→ %.*s%s%s\n",h->col,h->text,V.repl,h->text+h->col+h->len);
                yc_buf_puts(&summary,line); free(line);
            }
        }
    }
    if (count) {
        yc_snprintf(confirm_query,sizeof confirm_query,"%s",V.asked);
        yc_snprintf(confirm_repl,sizeof confirm_repl,"%s",V.repl);
        confirm_flags=V.asked_flags;
        char *head=yc_printf(L("替换 %d 个文件中的 %d 处？","Replace matches across %d files (%d)?"),files,count);
        char *detail=yc_printf("%s → %s\n%s%s",V.asked,V.repl,count>36?L("预览前 36 处\n","First 36 matches\n"):"",summary.p);
        V.zoom=false;
        ui_side_confirm(root,head,detail,apply_selected,selection.p);
        free(detail); free(head);
    }
    yc_buf_free(&selection); yc_buf_free(&summary);
}

static void result_menu(cui_ctx *ui,int64_t root,int index,bool file) {
    kit_context_menu(ui,"search-menu") {
        const ui_search_hit *h=&S->hits[index];
        if (kit_menu_item(ui,TR(git_open_file))) { V.zoom=false; open_hit(root,h,true); }
        if (kit_menu_item(ui,TR(sidebar_locate))) { V.zoom=false; ui_files_show_path(ui,root,h->path); }
        if (!file && kit_menu_item(ui,L("复制匹配行","Copy matching line"))) cui_set_clipboard_text(ui,h->text);
        if (V.replace_open && kit_menu_item(ui,file?L("替换此文件…","Replace in file…"):L("替换此处…","Replace match…"))) preview(root,index,file);
        if (kit_menu_item(ui,L("移除结果","Dismiss result"))) {
            for (int i=index;i<S->nhits && !strcmp(S->hits[i].path,h->path);i++) { drop_hit(i); if (!file) break; }
        }
        ui_side_copy(ui,root,h->path);
    }
}

static void build_rows(void) {
    unsigned tabs=0;
    if (V.open_only) for (int i=0;i<M.ntabs;i++) tabs=tabs*31+M.tabs[i].uid;
    if (V.tabs!=tabs) { V.tabs=tabs; V.rows_for=-1; }
    if (V.rows_for == S->nhits && V.rows_of == S) return;
    V.rows_for = S->nhits;
    V.rows_of = S;
    V.nrows = 0;
    int first = 0;
    V.shown_files=V.shown_hits=0;
    bool skip=false;
    char *last_dir=NULL;
    for (int i = 0; i < S->nhits; i++) {
        if (V.nrows + 67 > V.cap) { V.cap = V.cap ? V.cap * 2 : 256; V.rows = realloc(V.rows, sizeof *V.rows * (size_t)V.cap); }
        bool head = !i || strcmp(S->hits[i - 1].path, S->hits[i].path);
        if (head) {
            first = i;
            int left = 0;   /* the file's hits not dropped: none, no row for it */
            for (int k = i; k < S->nhits && !strcmp(S->hits[k].path, S->hits[i].path); k++) left += !hit_gone(k);
            skip=!left || !visible_file(S->hits[i].path);
            if (skip) continue;
            V.shown_files++; V.shown_hits+=left;
            const char *p=S->hits[i].path, *slash=strrchr(p,'/');
            if (V.tree && slash) {
                const char *part=p;
                for (int depth=0;part && depth<64;depth++) {
                    const char *end=depth==63?slash:strchr(part,'/');
                    if (!end) break;
                    size_t n=(size_t)(end-p);
                    char *dir=yc_strndup(p,n);
                    if (!last_dir || strncmp(last_dir,dir,n) || (last_dir[n] && last_dir[n]!='/'))
                        V.rows[V.nrows++]=-10001-i*64-depth;
                    skip=dir_index(dir)>=0;
                    free(dir);
                    if (skip || end==slash) break;
                    part=end+1;
                }
                free(last_dir); last_dir=yc_strndup(p,(size_t)(slash-p));
                if (skip) continue;
            } else { free(last_dir); last_dir=NULL; }
            V.rows[V.nrows++] = -1 - i;
        }
        if (!skip && (!folded(first) || first == V.anim_first) && !hit_gone(i)) V.rows[V.nrows++] = i;   /* a closing file's, until it has closed */
    }
    free(last_dir);
}

static int count_in_file(int first) {
    int n = 0;
    for (int k = first; k < S->nhits && !strcmp(S->hits[k].path, S->hits[first].path); k++) n += !hit_gone(k);
    return n;
}

static void open_hit(int64_t root, const ui_search_hit *h, bool keep) {
    ui_files *F = &M.files;
    free(F->reveal_path);
    F->reveal_path = yc_strdup(h->path);
    F->reveal_line = h->line;
    F->reveal_at = h->at;
    F->reveal_len = h->len;
    ui_tab_open_file(root, h->path, !keep);   /* a preview tab; a double click, one that stays */
}

/* ---- the rows ---- */

/* the row's right end (Winc's RowEnd and row_actions): a 20 square 9 from the right, where the
 * count and the line number end and the button that drops the row shows on hover */
static cui_rect end_slot(cui_rect row) { return (cui_rect){ row.x + row.w - 9 - TOGGLE, row.y + (row.h - TOGGLE) / 2, TOGGLE, TOGGLE }; }

static void paint_dismiss(cui_ctx *ui, cui_rect slot, bool hovered) {
    const yc_palette *p = ui_pal();
    if (hovered) cui_draw_rect(ui, slot, CUI_CORNERS(UI_RADIUS_ROW), ui_c(p->hover));
    ui_icon_close(ui, slot.x + slot.w / 2, slot.y + slot.h / 2, 8, ui_c(hovered ? p->text : p->text_muted));
}

typedef struct {
    char name[256], dir[512], count[16];
    int depth;
    bool open, hovered, on_end, whole;   /* whole: drawn by ui_reveal, nothing at the right end */
    float turn;                          /* the chevron: 0 folded .. 1 open, turning */
} head_paint;

static int path_depth(const char *p) {
    int depth=0;
    if (V.tree) for (;*p && depth<8;p++) if (*p=='/') depth++;
    return depth;
}
static void indent_path(cui_ctx *ui,cui_rect *r,int depth) {
    for (int i=0;i<depth;i++) cui_draw_rect(ui,(cui_rect){r->x+12+i*12,r->y,1,r->h},CUI_CORNERS(0),ui_c(ui_pal()->indent_guide));
    r->x+=depth*12; r->w-=depth*12;
}
static void paint_head(cui_ctx *ui, cui_rect row, void *user) {
    const head_paint *h = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, row, false, false, h->hovered);
    float cy = row.y + row.h / 2;
    indent_path(ui,&row,h->depth);
    ui_icon_chevron(ui, row.x + PANEL_CHEVRON, cy, 6, h->turn * 1.57079633f, ui_c(p->text_dim));
    ui_icon_file(ui, row.x + PANEL_LEFT, cy, h->name, p->dark);
    float x = row.x + PANEL_TEXT, right = row.x + row.w - 12;
    if (!h->whole) {
        cui_rect slot = end_slot(row);
        float digit = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, "0", -1).width, pad = (slot.w - digit) / 2;
        if (h->hovered) { paint_dismiss(ui, slot, h->on_end); right = slot.x - 4; }
        else {   /* the count in a pill as high as the button, its right edge on the button's */
            float cw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, h->count, -1).width, bw = cw + 2 * pad > slot.w ? cw + 2 * pad : slot.w;
            cui_rect badge = { slot.x + slot.w - bw, slot.y, bw, slot.h };
            cui_draw_rect(ui, badge, CUI_CORNERS(slot.h / 2), ui_c(p->hover));
            cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ badge.x + badge.w - pad - cw, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, badge.y, badge.h) },
                          ui_c(p->text_muted), h->count, -1);
            right = badge.x - pad;
        }
    }
    char name[256], dir[512];
    ui_fit_text(ui, CUI_FONT_BODY, UI_FONT, h->name, right - x, true, name, sizeof name);
    float end = x + cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, name, -1).width;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ui_text_top(ui, CUI_FONT_BODY, UI_FONT, row.y, row.h) }, ui_c(p->text), name, -1);
    /* the folder after the name, in the dim color; cut when it does not fit, left out when not 24 */
    if (h->dir[0] && right - end - 8 > 24) {
        ui_fit_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, h->dir, right - end - 8, true, dir, sizeof dir);
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ end + 8, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, row.y, row.h) }, ui_c(p->text_dim), dir, -1);
    }
}

typedef struct {
    char text[256], number[16];
    int col, len, depth;
    float numbers;               /* the line numbers' column: as wide as the widest */
    bool hovered, on_end;
} hit_paint;

static void paint_hit(cui_ctx *ui, cui_rect row, void *user) {
    const hit_paint *h = user;
    const yc_palette *p = ui_pal();
    kit_row_band(ui, row, false, false, h->hovered);
    cui_rect slot = end_slot(row);
    indent_path(ui,&row,h->depth);
    float digit = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, "0", -1).width, pad = (slot.w - digit) / 2;
    float numbers_right = slot.x + slot.w - pad;
    if (h->hovered) paint_dismiss(ui, slot, h->on_end);
    else {
        float nw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, h->number, -1).width;
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, (cui_vec2){ numbers_right - nw, ui_text_top(ui, CUI_FONT_BODY, UI_FONT_SMALL, row.y, row.h) },
                      ui_c(p->text_muted), h->number, -1);
    }
    float right = (h->hovered ? slot.x - 4 : numbers_right - h->numbers - pad), x0 = row.x + PANEL_TEXT, x = x0;
    float ty = ui_text_top(ui, CUI_FONT_BODY, UI_FONT, row.y, row.h);
    const char *before = h->text;
    int nbefore = h->col;
    float bw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, before, nbefore).width;
    float mw = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, h->text + h->col, h->len).width;
    /* the match far into a long line: the text before it cut from the left behind an ellipsis, so
     * the match shows whole (Winc's draw_match_row) */
    float overflow = bw + mw + 8 - (right - x0);
    if (overflow > 0 && nbefore > 0) {
        cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x0, ty }, ui_c(p->text_dim), "\xe2\x80\xa6", -1);
        x = x0 + cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, "\xe2\x80\xa6", -1).width + 1;
        float need = overflow + (x - x0), dropped = 0;
        int k = 0;
        while (k < nbefore && dropped < need) {
            int step = 1;
            while (k + step < nbefore && ((unsigned char)before[k + step] & 0xC0) == 0x80) step++;
            dropped += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, before + k, step).width;
            k += step;
        }
        before += k;
        nbefore -= k;
    }
    cui_push_clip(ui, (cui_rect){ row.x, row.y, right - row.x > 0 ? right - row.x : 0, row.h });
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text_muted), before, nbefore);
    x += cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, before, nbefore).width;
    if (h->len > 0) cui_draw_rect(ui, (cui_rect){ x - 1, row.y + 5, mw + 2, row.h - 10 }, CUI_CORNERS(3), ui_c(p->search_match));
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text), h->text + h->col, h->len);
    x += mw;
    const char *after = h->text + h->col + h->len;
    cui_draw_text(ui, CUI_FONT_BODY, UI_FONT, (cui_vec2){ x, ty }, ui_c(p->text_muted), after, -1);
    cui_pop_clip(ui);
}

/* ---- the fields ---- */

/* a field's box and text: the kit's (Winc's field_box) */
static void field_begin(cui_ctx *ui, const char *id, bool focused) { kit_field_begin(ui, id, focused, FIELD_H); }

static bool tool(cui_ctx *ui, const char *id, int kind, bool on, bool enabled, float turn, const char *tip) {
    return kit_tool(ui, id, kind, on, enabled, turn, tip, TOGGLE, TOGGLE);
}

/* a field's text: Winc's text area, from the panel's left line (PANEL_LEFT) */
static int field_text(cui_ctx *ui, const char *id, char *buf, size_t cap, const char *placeholder, int which, bool autofocus) {
    return kit_field_text(ui, id, buf, cap, placeholder, autofocus, TOGGLE, &V.focused[which]);
}

static void due_now(cui_ctx *ui) { V.changed_at = cui_time(ui) - SEARCH_DELAY; }

static void fields(cui_ctx *ui, int64_t root) {
    float replace_turn = cui_animate(ui, cui_make_id(ui, "replace-turn"), V.replace_open ? 1.0f : 0.0f);
    field_begin(ui, "query-box", V.focused[F_QUERY]);
    {
        if (tool(ui, "expand", KIT_TOOL_CHEVRON, false, true, replace_turn, V.replace_open ? TR(search_hide_replace) : TR(search_replace))) V.replace_open = !V.replace_open;
        int r = field_text(ui, "search-query", V.query, sizeof V.query, TR(search_placeholder), F_QUERY, V.focus);
        V.focus = false;
        if (r & CUI_CHANGED) V.changed_at = cui_time(ui);
        if (r & CUI_SUBMITTED) due_now(ui);
        static const struct { int kind, flag, tip; } toggles[3] = {
            { KIT_TOOL_CASE, YC_SEARCH_CASE, TR_search_case }, { KIT_TOOL_WORD, YC_SEARCH_WORD, TR_search_word }, { KIT_TOOL_REGEX, YC_SEARCH_REGEX, TR_search_regex } };
        for (int k = 0; k < 3; k++) {
            char id[16];
            yc_snprintf(id, sizeof id, "opt-%d", k);
            if (tool(ui, id, toggles[k].kind, (V.flags & toggles[k].flag) != 0, true, 0, yc_tr(toggles[k].tip))) { V.flags ^= toggles[k].flag; due_now(ui); }
        }
        bool filtering = V.details_open || V.include[0] || V.exclude[0] || (V.flags & YC_SEARCH_IGNORED);
        if (tool(ui, "details", KIT_TOOL_FILTER, filtering, true, 0, TR(search_filters))) V.details_open = !V.details_open;
    }
    kit_field_end(ui);
    if (V.replace_open) {
        cui_gap(ui, UI_SIDEBAR_GAP);
        field_begin(ui, "replace-box", V.focused[F_REPLACE]);
        {
            cui_gap(ui, 20);
            int r = field_text(ui, "search-replace", V.repl, sizeof V.repl, TR(search_replace), F_REPLACE, false);
            bool can = V.query[0] && V.key.root == root && S->nhits && !S_running;
            if (tool(ui, "replace-all", KIT_TOOL_REPLACE_ALL, false, can, 0, V.flags & YC_SEARCH_REGEX ? TR(search_replace_all_regex) : TR(search_replace_all)) ||
                (can && (r & CUI_SUBMITTED)))
                preview(root,-1,false);
        }
        kit_field_end(ui);
    }
    if (V.details_open) {
        static const struct { const char *id, *box; int label, example, which; } rows[2] = {
            { "search-include", "include-box", TR_search_include, TR_search_include_example, F_INCLUDE },
            { "search-exclude", "exclude-box", TR_search_exclude, TR_search_exclude_example, F_EXCLUDE } };
        for (int k = 0; k < 2; k++) {
            cui_gap(ui, UI_SIDEBAR_GAP);
            field_begin(ui, rows[k].box, V.focused[rows[k].which]);
            {
                cui_gap(ui, 20);
                kit_text(ui, yc_tr(rows[k].label), .small = true, .tone = KIT_TONE_MUTED, .nowrap = true);
                cui_gap(ui, 6);
                char *buf = k ? V.exclude : V.include;
                int r = field_text(ui, rows[k].id, buf, sizeof V.include, yc_tr(rows[k].example), rows[k].which, false);
                if (r & CUI_CHANGED) V.changed_at = cui_time(ui);
                if (r & CUI_SUBMITTED) due_now(ui);
                if (k == 1 && tool(ui, "ignored", KIT_TOOL_IGNORED, (V.flags & YC_SEARCH_IGNORED) != 0, true, 0, TR(search_ignored))) {
                    V.flags ^= YC_SEARCH_IGNORED;
                    due_now(ui);
                }
            }
            kit_field_end(ui);
        }
    }
}

/* the header's buttons (Winc's PanelTool): search again, clear, collapse or expand every file */
void ui_search_tools(cui_ctx *ui, int64_t root) {
    use_hits();
    bool has = V.key.root == root && S->nhits > 0;
    if (ui_sidebar_tool(ui, "search-refresh", ICON_REFRESH, TR(search_again), false) && V.query[0]) V.changed_at = 1e-9;
    if (ui_sidebar_tool(ui, "search-clear", ICON_CLEAR_RESULTS, TR(search_clear), false) && has) {
        V.query[0] = 0;
        V.changed_at = 1e-9;
    }
    if (ui_sidebar_tool(ui,"search-mode",ICON_MORE,TR(common_more),V.tree || V.open_only)) cui_popover_toggle(ui,"search-options");
    kit_menu(ui,"search-options",.width=216) {
        if (kit_menu_item(ui,TR(git_file_list),.checked=!V.tree)) { V.tree=false; V.rows_for=-1; }
        if (kit_menu_item(ui,TR(git_file_tree),.checked=V.tree)) { V.tree=true; V.rows_for=-1; }
        if (kit_menu_item(ui,L("仅打开的文件","Open files only"),.checked=V.open_only)) { V.open_only=!V.open_only; V.rows_for=-1; }
        if (kit_menu_item(ui,L("放大搜索","Expand search"))) { V.zoom=true; V.zoom_root=root; V.focus=true; }
    }
    bool all = V.all_folded && !V.nfolded;
    if (ui_sidebar_tool(ui, "search-fold", all ? ICON_EXPAND_ALL : ICON_COLLAPSE_ALL, all ? TR(search_expand_all) : TR(search_collapse_all), false) && has) {
        V.all_folded = !all;
        clear_dirs();
        V.nfolded = 0;
        if (V.fold) memset(V.fold, 0, (size_t)V.fold_cap);
        V.rows_for = -1;
    }
}
/* a hit's row */
static void hit_row(cui_ctx *ui, int64_t root, int v, float numbers, float rh, cui_vec2 mouse) {
    char id[32];
    yc_snprintf(id, sizeof id, "sh-%d", v);
        const ui_search_hit *h = &S->hits[v];
        hit_paint hp;
        memset(&hp, 0, sizeof hp);
        hp.depth=path_depth(h->path);
        yc_snprintf(hp.text, sizeof hp.text, "%s", h->text);
        yc_snprintf(hp.number, sizeof hp.number, "%d", h->line);   /* from 1 already */
        hp.col = h->col < (int)strlen(hp.text) ? h->col : (int)strlen(hp.text);
        hp.len = hp.col + h->len <= (int)strlen(hp.text) ? h->len : (int)strlen(hp.text) - hp.col;
        hp.numbers = numbers;
        hp.hovered = ui_hovering(ui, id);
        cui_rect slot = end_slot(cui_get_rect(ui, cui_make_id(ui, id)));
        hp.on_end = hp.hovered && mouse.x >= slot.x && mouse.x < slot.x + slot.w && mouse.y >= slot.y && mouse.y < slot.y + slot.h;
        cui_canvas_result res = ui_painted(ui, id, CUI_FILL, CUI_PX(rh), paint_hit, &hp, sizeof hp);
        result_menu(ui,root,v,false);
        if (res.clicked) { if (hp.on_end) drop_hit(v); else { V.zoom=false; open_hit(root,h,ui_double_click(ui,id)); } }
        if (hp.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
}

static void search_body(cui_ctx *ui) {
    int64_t root = model_current_root();
    if (!root) {
        cui_box(ui, .width = CUI_FILL, .pad = 12) {
            kit_text(ui, TR(search_select_thread), .small = true, .tone = KIT_TONE_MUTED, .fill = true);
        }
        return;
    }
    use_hits();
    cui_column(ui, .width = CUI_FILL, .pad_x = 8, .pad_top = UI_SIDEBAR_GAP / 2) {
        fields(ui, root);
        if (V.key.root==root) build_rows();
        /* the count, its text on the fields' left line (Winc's draw_summary) */
        char sum[96] = "";
        if (V.asked[0] && V.key.root == root) {
            if (V.shown_hits) {
                char shown[24];
                yc_snprintf(shown, sizeof shown, "%d%s", V.shown_hits, S->nhits >= 5000 ? "+" : "");
                TRF(sum, sizeof sum, search_summary, TN("results", V.shown_hits), TS("shown", shown), TN("files", V.shown_files), TS("more", S_running ? "\xe2\x80\xa6" : ""));
            } else if (S_error) {   /* it failed (git could not list the files): why, not "no results" (A4) */
                char why[80];
                yc_snprintf(sum, sizeof sum, "%s", yc_tr_core(S_error, why, sizeof why));
            } else yc_snprintf(sum, sizeof sum, "%s", S_running ? TR(search_running) : TR(search_none));

        }
        if (sum[0])
            cui_row(ui, .width = CUI_FILL, .height = CUI_PX(UI_TREE_ROW), .align = CUI_ALIGN_CENTER, .pad_left = PANEL_LEFT - 8, .pad_top = UI_SIDEBAR_GAP / 2) {
                kit_text(ui, sum, .small = true, .tone = KIT_TONE_MUTED, .nowrap = true);
            }
        else cui_gap(ui, UI_SIDEBAR_GAP / 2);
    }
    /* a different thread, other filters, or the query changed and settled */
    bool due = V.changed_at > 0 && cui_time(ui) - V.changed_at >= SEARCH_DELAY;
    if (V.changed_at > 0 && !due) cui_request_wakeup(ui, (float)(SEARCH_DELAY - (cui_time(ui) - V.changed_at)));
    if (due || (V.asked[0] && V.key.root != root)) {
        char filters[520];
        yc_snprintf(filters, sizeof filters, "%s\t%s", V.include, V.exclude);
        if (strcmp(V.asked, V.query) || V.asked_flags != V.flags || V.key.root != root || strcmp(filters, V.asked_filters) || due) ask(root);
    }
    if (V.key.root != root) return;
    build_rows();
    /* the line numbers' column: as wide as the widest number among the hits */
    int widest = 0;
    for (int i = 0; i < S->nhits; i++) if (S->hits[i].line > widest) widest = S->hits[i].line;
    char wn[16];
    yc_snprintf(wn, sizeof wn, "%d", widest);
    float numbers = cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, wn, -1).width;
    float rh = UI_TREE_ROW;
    static double wait_since;   /* searching, no hit yet: placeholder rows where the hits will be, at once */
    if (S_running && !S->nhits && V.asked[0]) {
        if (!wait_since) wait_since = cui_time(ui);
        kit_skeleton(ui, "search-wait", 6, UI_TREE_ROW, PANEL_TEXT, KIT_AT_ONCE(wait_since));
        return;
    }
    wait_since = 0;
    int first = 0, last = 0;
    cui_vec2 mouse = cui_mouse_pos(ui);
    int heads_seen = 0;   /* self test: the second file row drawn (the list at its top) */
    cui_virtual_list(ui, "search-hits", V.nrows, rh, CUI_FILL, &first, &last) {
        for (int k = first; k < last; k++) {
            int v = V.rows[k];
            char id[32];
            yc_snprintf(id, sizeof id, "sh-%d", v);
            if (v<=-10001) {
                int key=-10001-v,depth=key%64;
                const char *p=S->hits[key/64].path,*end=p;
                for (int i=0;i<=depth;i++) end=strchr(end+(i?1:0),'/');
                if (depth==63) end=strrchr(p,'/');
                char *dir=yc_strndup(p,(size_t)(end-p));
                int slot=dir_index(dir);
                float fold;
                if (kit_group(ui,id,slot<0,&fold,.title=yc_basename(dir),.box=KIT_NO_BOX,.chevron_x=12+12*fminf(depth,8),.height=rh)==KIT_HIT_ROW) {
                    if (slot>=0) { free(V.closed_dir[slot]); V.closed_dir[slot]=V.closed_dir[--V.nclosed]; }
                    else if (V.nclosed<128) V.closed_dir[V.nclosed++]=yc_strdup(dir);
                    V.rows_for=-1;
                }
                free(dir);
            } else if (v < 0) {
                int i = -1 - v;
                const ui_search_hit *h = &S->hits[i];
                head_paint hp;
                memset(&hp, 0, sizeof hp);
                hp.depth=path_depth(h->path);
                const char *slash = strrchr(h->path, '/');
                yc_snprintf(hp.name, sizeof hp.name, "%s", slash ? slash + 1 : h->path);
                if (slash && !V.tree) yc_snprintf(hp.dir, sizeof hp.dir, "%.*s", (int)(slash - h->path), h->path);
                yc_snprintf(hp.count, sizeof hp.count, "%d", count_in_file(i));
                hp.open = !folded(i);
                char fid[32];
                yc_snprintf(fid, sizeof fid, "sh-fold-%d", i);
                hp.turn = kit_fold_progress(ui, fid, hp.open);
                hp.hovered = ui_hovering(ui, id);
                cui_rect last_rect = cui_get_rect(ui, cui_make_id(ui, id));
                if (heads_seen++ == 1) V.second_head_y = last_rect.y;
                cui_rect slot = end_slot(last_rect);
                hp.on_end = hp.hovered && mouse.x >= slot.x && mouse.x < slot.x + slot.w && mouse.y >= slot.y && mouse.y < slot.y + slot.h;
                cui_canvas_result res = ui_painted(ui, id, CUI_FILL, CUI_PX(rh), paint_head, &hp, sizeof hp);
                result_menu(ui,root,i,true);
                if (res.clicked) {
                    if (hp.on_end) { for (int g = i; g < S->nhits && !strcmp(S->hits[g].path, h->path); g++) drop_hit(g); }
                    else fold_toggle(i);
                }
                if (hp.hovered) {   /* a name and folder that do not fit show whole */
                    head_paint whole = hp;
                    whole.whole = true;
                    float need = PANEL_TEXT + cui_measure_text(ui, CUI_FONT_BODY, UI_FONT, hp.name, -1).width + 8 +
                                 cui_measure_text(ui, CUI_FONT_BODY, UI_FONT_SMALL, hp.dir, -1).width + 12;
                    float shown = slot.x - 4 - last_rect.x;
                    if (need > last_rect.w || need - 12 > shown) ui_reveal(ui, id, last_rect, 8, need > last_rect.w ? need : last_rect.w + 1, true, paint_head, &whole, sizeof whole);
                }
                if (i == V.anim_first) {   /* its rows open or close: in a column as high as they are so far */
                    int m = 0;
                    while (k + 1 + m < last && V.rows[k + 1 + m] >= 0) m++;
                    if (kit_fold_begin(ui, hp.turn, hp.open, (float)m * rh)) {
                        for (int j = 0; j < m; j++) hit_row(ui, root, V.rows[k + 1 + j], numbers, rh, mouse);
                        kit_fold_end(ui);
                    }
                    k += m;
                }
            } else hit_row(ui, root, v, numbers, rh, mouse);
        }
    }
    if (V.anim_first >= 0 && yc_now() >= V.anim_until) { V.anim_first = -1; V.rows_for = -1; }   /* it has closed: its rows go */
    else if (V.anim_first >= 0) cui_request_wakeup(ui, 0);
}

void ui_search_view(cui_ctx *ui) {
    if (!V.zoom) search_body(ui);
}

void ui_search_dialog(cui_ctx *ui) {
    if (!V.zoom) return;
    if (V.zoom_root!=model_current_root() || M.sidebar_view!=VIEW_SEARCH) { V.zoom=false; return; }
    kit_dialog(ui,TR(search_placeholder),&V.zoom,.width=800) {
        cui_column(ui,.width=CUI_FILL,.height=CUI_PX(fminf(620,cui_viewport_size(ui).y*.7f))) { search_body(ui); }
        kit_dialog_footer(ui) { if (kit_button(ui,"close-search",L("返回侧栏","Back to sidebar"),KIT_BUTTON_NEUTRAL,true)) V.zoom=false; }
    }
}

void ui_search_replace_all(int64_t root) {
    if (!root || !V.query[0]) return;
    yc_msg *m = yc_msg_new(CMD_SEARCH_REPLACE);
    m->thread = root;
    m->s1 = yc_strdup(V.query);
    m->s2 = yc_strdup(V.repl);
    m->s3 = yc_printf("%s\t%s", V.include, V.exclude);
    m->i1 = V.flags;
    yc_core_send(m);
}

/* EV_REPLACED: what changed, and the search again over the files as they are now */
void ui_search_replaced(const yc_msg *m) {
    char text[160];
    if (m->s1) {
        char why[256];
        yc_snprintf(text,sizeof text,L("已写入 %d 个文件，已停止。%s","Stopped after %d files. %s"),m->i2,yc_tr_core(m->s1,why,sizeof why));
    }
    else TRF(text, sizeof text, search_replaced, TN("n", m->i1), TN("files", m->i2));

    yc_replace(&M.toast_text, text);   /* as EV_TOAST shows one */
    M.toast_tone = m->s1 ? 2 : 1;
    V.changed_at = 1e-9;   /* due at once */
    V.last_replaced = m->i1;
}

int ui_search_test_replaced(void) { return V.last_replaced; }
void ui_search_test_replace(int64_t root, const char *repl) { yc_snprintf(V.repl, sizeof V.repl, "%s", repl); V.last_replaced = -1; ui_search_replace_all(root); }

/* self test: search for q now */
void ui_search_test(cui_ctx *ui, const char *q) {
    yc_snprintf(V.query, sizeof V.query, "%s", q);
    V.changed_at = cui_time(ui) - SEARCH_DELAY;
}

/* self test: open the first hit */
bool ui_search_test_open(void) {
    int64_t root = model_current_root();
    use_hits();
    if (!root || !S->nhits) return false;
    open_hit(root, &S->hits[0], false);
    return true;
}

/* self test: the hits so far, their files, and whether more may come */
int ui_search_test_hits(int *files, bool *running) {
    use_hits();
    if (files) *files = S->files;
    if (running) *running = S_running;
    return S->nhits;
}

/* self test: the fields shown and Include and Exclude set, searched at once */
void ui_search_test_filters(cui_ctx *ui, const char *include, const char *exclude, bool replace_open, bool details_open) {
    yc_snprintf(V.include, sizeof V.include, "%s", include ? include : "");
    yc_snprintf(V.exclude, sizeof V.exclude, "%s", exclude ? exclude : "");
    V.replace_open = replace_open;
    V.details_open = details_open;
    due_now(ui);
}
/* self test: rows in the list now (files and hits); drop the first hit */
int ui_search_test_rows(void) { use_hits(); build_rows(); return V.nrows; }
void ui_search_test_drop_first(void) { use_hits(); if (S->nhits) drop_hit(0); }
void ui_search_test_fold_first(void) { use_hits(); if (S->nhits) fold_toggle(0); }
/* the second file's row, where it was drawn last frame (its top) */
float ui_search_test_second_head(cui_ctx *ui) { (void)ui; return V.second_head_y; }
