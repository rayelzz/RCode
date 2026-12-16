#include "unit.h"
#include "ui/views/git_tree.h"
#include <string.h>

void test_git_tree(void) {
    ui_change_tree t = { 0 };
    ui_change_path input[] = { { "app.ts", 3 }, { "src/ui/v10.ts", 6 }, { "src2/日志.md", 0 },
                               { "src/ui/v2.ts", 7 }, { "src/index.ts", 8 } };
    ui_change_tree_build(&t, input, 5, false);
    /* 文件夹优先，src 和 src2 分开，排序后仍指向原始文件。 */
    CHECK(t.count == 8);
    CHECK(t.rows[0].dir && !strcmp(t.rows[0].dir, "src") && t.rows[0].count == 3 && t.rows[0].end == 5);
    CHECK(t.rows[1].parent == 0 && t.rows[1].end == 4 && t.rows[1].count == 2);
    CHECK(t.rows[2].depth == 2 && t.rows[2].file == 7 && t.rows[3].file == 6);
    CHECK(t.rows[4].parent == 0 && t.rows[5].parent == -1 && t.rows[6].file == 0 && t.rows[7].file == 3);
    t.rows[1].closed = true;
    ui_change_path refresh[] = { { "src/ui/new.ts", 1 }, { "docs/ui/说明.md", 0 } };
    ui_change_tree_build(&t, refresh, 2, true);
    CHECK(t.count == 6 && !t.rows[1].closed && t.rows[4].closed);
    ui_change_tree_build(&t, refresh, 2, false);
    CHECK(!t.rows[4].closed);
    ui_change_tree_build(&t, NULL, 0, true);
    CHECK(!t.rows && t.count == 0);
    ui_change_tree_free(&t);
}
