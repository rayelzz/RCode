#ifndef RCODE_TOOL_LANGUAGES_H
#define RCODE_TOOL_LANGUAGES_H
#include <string.h>

/* 前两项也是中文、英文界面默认的互译方向。 */
static const char *const yc_languages[]={"zh-Hans","en","ja","ko","fr","de","es","zh-Hant","ru","pt","it"};
enum { YC_LANGUAGES=sizeof yc_languages/sizeof *yc_languages };
static inline int yc_language_index(const char *code) {
    if (code) for (int i=0;i<YC_LANGUAGES;i++) if (!strcmp(yc_languages[i],code)) return i;
    return -1;
}
#endif
