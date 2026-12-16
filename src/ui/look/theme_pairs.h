#ifndef UI_THEME_PAIRS_H
#define UI_THEME_PAIRS_H

#include "ui/look/theme.h"
#include <yyjson.h>

/* 与手机端交换的顺序固定为名称、浅底、深底、浅色强调色、深色强调色。 */
typedef struct {
    char id[48], name[160];
    uint32_t colors[4];
    int label;
} ui_theme_pair;

int ui_pair_count(void);
const ui_theme_pair *ui_pair_at(int i);
const ui_theme_pair *ui_pair_find(const char *id);
bool ui_pair_custom(const ui_theme_pair *p);
const char *ui_pair_label(const ui_theme_pair *p);
void ui_pairs_load(yyjson_val *root);
void ui_pair_apply(const ui_theme_pair *p);
void ui_pair_remove(const ui_theme_pair *p);
char *ui_pair_copy(const ui_theme_pair *p);
const char *ui_pair_add(ui_theme_pair *p, const char *pasted);

#endif
