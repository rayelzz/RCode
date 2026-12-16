#ifndef RCODE_GIT_TREE_H
#define RCODE_GIT_TREE_H

#include <stdbool.h>

/* 排序只作用于路径索引。文件点击、勾选与提交仍用原始改动列表。 */
typedef struct { const char *path; int file; } ui_change_path;
typedef struct {
    char *dir;                      /* 目录持有完整相对路径，文件为 NULL */
    int file, parent, depth, end;   /* [当前行, end) 是整棵子树 */
    int count, ticked;
    bool closed;
} ui_change_row;
typedef struct { ui_change_row *rows; int count; } ui_change_tree;

void ui_change_tree_build(ui_change_tree *tree, ui_change_path *paths, int n, bool keep_folds);
void ui_change_tree_free(ui_change_tree *tree);

#endif
