#ifndef RCODE_THREAD_AGENTS_H
#define RCODE_THREAD_AGENTS_H
#include "ui/ui_internal.h"

/* 图标名称来自静态品牌表。画布保存这份快照，不引用随时会更新的会话数据。 */
typedef struct {
    const char *brand[3];
    ui_role role;
    int count;
    float width;
} ui_thread_agents;

ui_thread_agents ui_thread_agent_icons(const ui_thread *t);
void ui_paint_thread_agents(cui_ctx *ui, const ui_thread_agents *icons, float left, float cy);

#endif
