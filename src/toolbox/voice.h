#ifndef RCODE_TOOL_VOICE_H
#define RCODE_TOOL_VOICE_H
#include <stdbool.h>
/* 仅在工作线程运行。读取状态不会安装或联网。 */
bool yc_voice_ready(const char *root,const char *model);
bool yc_voice_prepare(const char *root,const char *model,const char *folder);
bool yc_voice_remove(const char *root,const char *model);
char *yc_voice_decode(const char *root,const char *model,const char *wave);
#endif
