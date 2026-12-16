/* 从 Git 给出的改动路径建立目录，不遍历磁盘，已删除的文件也能显示。 */
#include "ui/views/git_tree.h"
#include "base/util.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* 同层目录排在文件前面。按数字比较文件名，但不能把大小写不同的目录合并。 */
static int compare_name(const char *a, const char *ae, const char *b, const char *be) {
    const char *x = a, *y = b;
    while (x < ae && y < be) {
        if (isdigit((unsigned char)*x) && isdigit((unsigned char)*y)) {
            while (x < ae && *x == '0') x++;
            while (y < be && *y == '0') y++;
            const char *u = x, *v = y;
            while (x < ae && isdigit((unsigned char)*x)) x++;
            while (y < be && isdigit((unsigned char)*y)) y++;
            if (x - u != y - v) return x - u < y - v ? -1 : 1;
            int cmp = memcmp(u, v, (size_t)(x - u));
            if (cmp) return cmp;
        } else {
            int cmp = tolower((unsigned char)*x++) - tolower((unsigned char)*y++);
            if (cmp) return cmp;
        }
    }
    if (x < ae || y < be) return x < ae ? 1 : -1;
    if (ae - a != be - b) return ae - a < be - b ? -1 : 1;
    return memcmp(a, b, (size_t)(ae - a));
}

static int compare_path(const void *left, const void *right) {
    const char *a = ((const ui_change_path *)left)->path, *b = ((const ui_change_path *)right)->path;
    for (;;) {
        const char *as = strchr(a, '/'), *bs = strchr(b, '/');
        if ((as == NULL) != (bs == NULL)) return as ? -1 : 1;
        int cmp = compare_name(a, as ? as : a + strlen(a), b, bs ? bs : b + strlen(b));
        if (cmp || !as) return cmp;
        a = as + 1;
        b = bs + 1;
    }
}

void ui_change_tree_free(ui_change_tree *tree) {
    for (int i = 0; i < tree->count; i++) free(tree->rows[i].dir);
    free(tree->rows);
    *tree = (ui_change_tree){ 0 };
}

void ui_change_tree_build(ui_change_tree *tree, ui_change_path *paths, int n, bool keep_folds) {
    yc_qsort(paths, (size_t)n, sizeof *paths, compare_path);
    ui_change_tree next = { 0 };
    int parent = -1, capacity = 0;
    for (int i = 0; i < n; i++) {
        const char *path = paths[i].path, *part = path;
        /* 已排序，连续文件共享的目录只需创建一次。 */
        while (parent >= 0) {
            ui_change_row *dir = &next.rows[parent];
            size_t len = strlen(dir->dir);
            if (!strncmp(dir->dir, path, len) && path[len] == '/') { part += len + 1; break; }
            parent = dir->parent;
        }
        for (;;) {
            if (next.count == capacity) {
                capacity = capacity ? 2 * capacity : 32;
                next.rows = realloc(next.rows, (size_t)capacity * sizeof *next.rows);
                if (!next.rows) abort();
            }
            const char *slash = strchr(part, '/');
            int at = next.count++;
            ui_change_row *row = &next.rows[at];
            *row = (ui_change_row){ .parent = parent, .depth = parent < 0 ? 0 : next.rows[parent].depth + 1,
                                    .end = at + 1, .file = paths[i].file };
            if (!slash || !slash[1]) { row->count = 1; break; }
            row->dir = yc_strndup(path, (size_t)(slash - path));
            parent = at;
            part = slash + 1;
        }
    }
    for (int i = next.count - 1; i >= 0; i--) {
        ui_change_row *row = &next.rows[i];
        if (row->parent < 0) continue;
        ui_change_row *dir = &next.rows[row->parent];
        dir->count += row->count;
        if (dir->end < row->end) dir->end = row->end;
    }
    /* 只按同仓库、同分组的完整路径恢复折叠，行号会随新增和删除变化。 */
    if (keep_folds) for (int i = 0; i < tree->count; i++) {
        if (!tree->rows[i].closed) continue;
        for (int j = 0; j < next.count; j++) {
            if (next.rows[j].dir && !strcmp(tree->rows[i].dir, next.rows[j].dir)) {
                next.rows[j].closed = true;
                break;
            }
        }
    }
    ui_change_tree_free(tree);
    *tree = next;
}
