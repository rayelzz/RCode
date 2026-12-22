#ifndef RCODE_TOOLBOX_LANGUAGES_H
#define RCODE_TOOLBOX_LANGUAGES_H
#include "base/tool_languages.h"
#include "ui/lang/tr.h"
#include <string.h>
static const char *const tool_languages[YC_LANGUAGES]={"简体中文","English","日本語","한국어","Français","Deutsch","Español","繁體中文","Русский","Português","Italiano"};
static const int tool_selection_titles[]={TR_tools_run,TR_tools_explain,TR_tools_polish,TR_tools_summary,TR_tools_copy};
static inline const char *tool_order(const char *order) {
    static const char fallback[]="40123"; /* 复制、翻译、解释、润色、总结 */
    if (!order || strlen(order)!=5) return fallback;
    for (int i=0;i<5;i++) if (!strchr(order,'0'+i)) return fallback;
    return order;
}
#endif
