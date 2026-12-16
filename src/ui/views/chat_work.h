/* 聊天区工作过程。折叠只改变视图，原始条目仍按序号分页、定位。 */
#ifndef RCODE_CHAT_WORK_H
#define RCODE_CHAT_WORK_H
#include "ui/ui_internal.h"

enum {
    WORK_TITLE = 1, WORK_OPEN = 2, WORK_LIVE = 4, WORK_ERROR = 8,
    WORK_ROW = 16, WORK_LAST = 32, STEP_LAST = 64, WORK_JOIN = 128
};

#define WORK_ROW_H 34.0f
#define WORK_STEP_H 28.0f
#define WORK_INDENT 30.0f

bool ui_work_title(cui_ctx *ui, const ui_thread *t, const ui_item *user);
bool ui_work_group(cui_ctx *ui, const char *label, const char *icon, bool open, bool live, bool failed);
void ui_work_guide(cui_ctx *ui, bool inner, bool branch, bool last);
bool ui_work_step(cui_ctx *ui, const char *verb, const char *arg, const char *meta, const char *line,
                  bool command, bool failed, bool running, bool expandable, bool open);
bool ui_work_commands(cui_ctx *ui, const char *line);
typedef struct { const char *agent, *id, *name; } ui_turn_model;
ui_turn_model ui_work_model(const ui_thread *t, const ui_item *user, bool source);
void ui_chat_handoff(cui_ctx *ui, const ui_thread *t, const ui_item *user, ui_item *note, float space);
cui_rect ui_chat_test_handoff(void);
void ui_chat_test_show_groups(ui_thread *t, double now);
#endif
