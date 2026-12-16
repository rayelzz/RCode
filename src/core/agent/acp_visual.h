#ifndef YC_ACP_VISUAL_H
#define YC_ACP_VISUAL_H
#include "base/util.h"

struct yc_thread;
typedef struct {
    char marker[48];
    yc_buf content;
    bool oversized, publishing;
} yc_acp_visual;

char *yc_acp_visual_prompt(yc_acp_visual *page, const char *text);
void yc_acp_visual_chunk(yc_acp_visual *page, struct yc_thread *t, const char *id, const char *text);
bool yc_acp_visual_finish(yc_acp_visual *page, struct yc_thread *t, const char *stop);
#endif
