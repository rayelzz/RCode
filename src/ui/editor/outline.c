/* 大纲跟随文档一起切换。单独记录收起的分支，不改变编辑器正文的折叠状态。 */
#include "ui/editor/editor_internal.h"
#include <stdlib.h>
#include <string.h>

bool ui_outline_branch(const ui_outline *tree, int i) {
    return i + 1 < tree->count && tree->symbols[i + 1].depth > tree->symbols[i].depth;
}

static void visible_rows(ui_outline *tree) {
    tree->nrows = 0;
    tree->nested = tree->expanded = false;
    int hidden_below = -1;
    for (int i = 0; i < tree->count; ++i) {
        int depth = tree->symbols[i].depth;
        if (hidden_below >= 0 && depth > hidden_below) continue;
        hidden_below = -1;
        tree->rows[tree->nrows++] = i;
        if (!ui_outline_branch(tree, i)) continue;
        tree->nested = true;
        if (tree->closed[i]) hidden_below = depth;
        else tree->expanded = true;
    }
}

static bool same_symbol(const yc_symbol *a, const yc_symbol *b) {
    return a->kind == b->kind && a->depth == b->depth && !strcmp(a->name, b->name) &&
           !strcmp(a->container ? a->container : "", b->container ? b->container : "");
}

void ed_outline_set(yc_symbol *symbols, int count) {
    ui_outline old = D.outline;
    D.outline = (ui_outline){ .symbols = symbols, .count = count };
    /* 编辑后可能整体移行。只继承本次改动前后仍对应的分支，不把状态套在新标题上。 */
    if (old.closed && count) {
        bool *closed = D.outline.closed = calloc((size_t)count, sizeof *closed);
        int lo = 0;
        while (lo < old.count && lo < count && same_symbol(&old.symbols[lo], &symbols[lo])) {
            closed[lo] = old.closed[lo];
            ++lo;
        }
        for (int i = old.count - 1, j = count - 1; i >= lo && j >= lo && same_symbol(&old.symbols[i], &symbols[j]); --i, --j)
            closed[j] = old.closed[i];
    }
    free(old.rows);
    free(old.closed);
    yc_symbols_free(old.symbols, old.count);
}

/* 目录路径和文档路径共同标识，保存标题和层级的指纹，不存源文件正文。 */
static uint64_t fold_key(uint64_t key,const char *str) {
    for (const unsigned char *s=(const unsigned char *)str;s && *s;s++) key=(key^*s)*1099511628211ull;
    return key?key:1;
}
static void remember(ui_outline *tree,bool save) {
    const char *root=model_root_path(D.root);
    if (!root || !D.path || tree!=&D.outline) return;
    uint64_t file=fold_key(fold_key(1469598103934665603ull,root)^255u,D.path);
    int slot=0;
    while (slot<48 && M.outline_files[slot]!=file) slot++;
    if (!save && slot==48) return;
    if (save) {
        if (slot==48) slot=47;
        memmove(M.outline_files+1,M.outline_files,(size_t)slot*sizeof M.outline_files[0]);
        memmove(M.outline_hidden+1,M.outline_hidden,(size_t)slot*sizeof M.outline_hidden[0]);
        M.outline_files[0]=file;
        memset(M.outline_hidden[0],0,sizeof M.outline_hidden[0]);
        slot=0;
    }
    int n=0;
    for (int i=0;i<tree->count;i++) {
        if (!ui_outline_branch(tree,i)) continue;
        const yc_symbol *s=&tree->symbols[i];
        uint64_t key=fold_key(fold_key((uint64_t)i+1,s->container)^(unsigned)s->depth,s->name);
        if (save) { if (tree->closed[i] && n<64) M.outline_hidden[0][n++]=key; }
        else for (int j=0;j<64 && M.outline_hidden[slot][j];j++) if (M.outline_hidden[slot][j]==key) { tree->closed[i]=true; break; }
    }
}

ui_outline *ui_editor_outline(void) {
    const ui_tab *tab = ui_tab_active();
    if (!tab || tab->kind != TAB_FILE || !D.path || D.root != tab->root || strcmp(D.path, tab->path)) return NULL;
    int count;
    if (!ui_editor_symbols(&count) || !count) return NULL;
    ui_outline *tree = &D.outline;
    if (!tree->rows) {
        if (!tree->closed) { tree->closed=calloc((size_t)count,sizeof *tree->closed); remember(tree,false); }
        tree->rows = malloc((size_t)count * sizeof *tree->rows);
        visible_rows(tree);
    }
    return tree;
}

void ui_outline_toggle(ui_outline *tree, int i) {
    if (i < 0) {
        for (int j = 0; j < tree->count; ++j) tree->closed[j] = tree->expanded && ui_outline_branch(tree, j);
    } else if (ui_outline_branch(tree, i)) {
        tree->closed[i] = !tree->closed[i];
    }
    visible_rows(tree);
    remember(tree,true);
}
