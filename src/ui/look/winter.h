/* 冬日图形只负责绘制。坐标和会话状态由调用者提供。 */
#ifndef RCODE_UI_WINTER_ART_H
#define RCODE_UI_WINTER_ART_H
#include <cui/cui.h>

enum { WINTER_REST, WINTER_THINK, WINTER_WORK, WINTER_ASK, WINTER_QUESTION, WINTER_DONE, WINTER_ERROR };
void winter_mark(cui_ctx *ui, int pose, float x, float y, float size);
void winter_penguin(cui_ctx *ui, int pose, float x, float bottom, float h, float time, bool lifted);
void winter_snowcap(cui_ctx *ui, float x, float y, float w, float h);
void winter_truck(cui_ctx *ui, float x, float bottom);
void winter_lights(cui_ctx *ui, float x, float y, float width, float time);
#endif
